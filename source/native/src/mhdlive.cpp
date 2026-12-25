// MHDLive: three tile groups, each showing its current state read from the
// DME (see collector.c MHDLIVE_ONLY for the protocol), on three pages:
//   page 1 (state 100): Exhaust OEM / Force Open / Force Closed (actions 31-33), status model 50;
//   page 2 (state 105, OPTION menu "Maps"): Map 1-4 (21-24), status model 51;
//   page 3 (state 107, OPTION menu "Cooling"): Max Cooling On / Off (34-35), status model 52.
// Screen updates follow the freeze rules (Diagnostics/Crash_analysis_work/
// FINDINGS_HMI_freeze): none in the show/hide event, and only a few per change.
#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MHDLive"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "car_use.h"
#include "hmi_deadline.h"
#include "screen_control.h"
#include "lang.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x4d48444du;     // the app's single timer (see MHDLive::tick)
const unsigned kTickMs = 150u;          // while a request runs or something waits to be shown
const unsigned kQuietMs = 400u;         // no screen writes this long after a button press
const char kMapWorker[] = "/var/opt/hmi/data/ID5/Plugins/MHDLive/mhdlive-qnx";
// If the DME cannot be read, the last confirmed values are used instead.
// Stored outside the plugin folder so they survive reinstalls; Uninstall removes them.
const char kCurrentMapFile[] = "/var/opt/hmi/data/ID5/MHDLive-current-map";
const char kExhaustFile[] = "/var/opt/hmi/data/ID5/MHDLive-exhaust";
const char kCoolingFile[] = "/var/opt/hmi/data/ID5/MHDLive-cooling";
// Which read-backs proved stale (untrusted_), kept so an iDrive restart does not believe them again (issue 28).
const char kUntrustedFile[] = "/var/opt/hmi/data/ID5/MHDLive-untrusted";
const unsigned kMapTiles = 56001u;      // none current; 56002+map (1..4) = that map current
const unsigned kExhaustTiles = 56007u;  // + mode (1..3) = that mode current; +0 = none
const unsigned kCoolingNone = 56012u;   // 56013 = On tile current, 56014 = Off tile current
const unsigned kSettleMs = 1500u;       // let the page transition finish (as M Gauges / M Shift)
// MCode's Exhaust Flap page takes the DME's own short-term IOCTL override,
// which fights MHD's own exhaust mode for the same physical flap (one owner's
// car kept whining, the two having been used one after the other without
// going back to neutral first). MCode writes its forced state (0 Disabled,
// 1 Force Open, 2 Force Closed) here every time it changes; OEM stays always
// allowed so neither app can lock the other out of its own "neutral" choice.
const char kMCodesFlapFile[] = "/var/opt/hmi/data/ID5/MCodes-flap-mode";
// Full-screen (2026-11-27, owner approved FULLSCREEN_MHD_DESIGN_2026-11-26.md): all nine controls on one page drawn
// by src/mhd_screen.c over the whole panel. Page 100 is now the plain page (tools/make_mhd_fullscreen.py): one
// picture plus nine see-through buttons where the drawn tiles are, so iDrive's knob still moves between them
// (selectAction = action + 400 says where it is; the press is the same action as before). The plugin never writes
// to page 100. The Maps and Cooling pages under OPTION are unchanged. Without the program and pack installed,
// nothing is shown full-screen.
#ifndef MHD_SCREEN_PROGRAM   // host tests point these at files that exist
#define MHD_SCREEN_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MHDLive/mhdlive-screen-qnx"
#define MHD_SCREEN_PACK "/var/opt/hmi/data/ID5/Plugins/MHDLive/MHDLive_screen.pak"
#endif
const char kScreenProgram[] = MHD_SCREEN_PROGRAM;
const char kScreenPack[] = MHD_SCREEN_PACK;
const unsigned kWarmMs = 150u, kLingerMs = 1000u;   // the list preview (see preview_)
const unsigned kScreenShowMs = 100u;  // 2026-12-13, was 300 (owner: "it needs to be almost instant")    // full-screen comes up this long after page 100 opens or gets the focus back
const unsigned kScreenTickMs = 100u;    // the tick while full-screen is wanted (the program hides after 1 s without "show")
const unsigned kNoteMs = 6000u;         // "Accepted by DME: ..." stays this long on the full-screen status line
const unsigned kFocusNone = 9u;         // no knob position known yet (src/mhd_view.h MV_FOCUS_NONE)
// V2 look (2026-12-11, docs/superpowers/specs/2026-12-11-mhdlive-v2-design.md): the installer swapped in the V2 pack
// (version 2, tools/make_mhd_v2.py). Its status line rests on "VEHICLE CONTROLS", 12 V / oil / coolant go top right
// (the worker's LIVE line), and the DME is read again this often while full-screen is up.
const unsigned kV2RefreshMs = 10000u;
const unsigned kV2RetryMs = 3000u;    // after a failed read, while the last readings are still shown
const unsigned kV2HoldMs = 20000u;    // the last readings stay this long without a new one (owner 2026-12-21)
const int kUnread = -999;
// Full-screen steps aside for these (car data, as MShift: driving.gear 2 = R, sensors.PDCStatus 1 = PDC on).
const int kReverseGear = 2;
const int kPdcActive = 1;

enum Job { kNone, kStatus, kMap, kExhaust, kCooling };

unsigned loadDigit(const char* path, unsigned maximum) {
    int fd=open(path,O_RDONLY);
    if (fd<0) return 0;
    char c=0;
    unsigned value=0;
    if (read(fd,&c,1)==1 && c>='1' && c<=static_cast<char>('0'+maximum)) value=static_cast<unsigned>(c-'0');
    close(fd);
    return value;
}
void saveDigit(const char* path, unsigned value) {
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if (fd<0) return;
    const char text[]={static_cast<char>('0'+value),'\n'};
    ssize_t ignored=write(fd,text,sizeof text);
    (void)ignored;
    close(fd);
}
}

class MHDLive : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char result_[256];
    size_t used_;
    Job job_;
    unsigned jobValue_;  // map 1-4, exhaust 1-3, or cooling 1 off / 2 on, as requested
    // Current state: 0 = not known. cooling_: 1 = off, 2 = on.
    unsigned map_, exhaust_, cooling_;
    unsigned untrusted_; // 1 map, 2 exhaust, 4 cooling: switched fine but MHD's read-back did not follow (issue 28)
    bool readFailed_;    // the last page-open read could not read the DME (showing remembered values)
    bool v2_;            // the V2 pack is installed
    int volt_mv_, coolant_c_, oil_c_;   // the last LIVE readings (kUnread = not known)
    uint64_t liveAt_;                   // when they were read
    // A press that landed while a status read ran: sent when that read ends (kNone = none).
    Job pendingJob_;
    const char* pendingOption_;
    unsigned pendingArg_, pendingValue_;
    unsigned shownMap_, shownExhaust_, shownCooling_;  // tile images last sent
    unsigned page_;      // state shown last: 100 (exhaust), 105 (maps) or 107 (cooling)
    bool focused_;       // false while OPTION (or anything else) has taken focus; see visibility()

    // Screen writes happen only in tick(), never in a button or page event:
    // the 10:54 freeze was updateModel() called from the Map 2 button handler
    // while iDrive was still busy with the press, with this app's own poll
    // falling due during the wait (see FINDINGS_HMI_freeze). Events only record
    // what changed; tick() writes it once things are quiet, then schedules the
    // next tick, so none of this app's own messages is ever due mid-write.
    bool tickRunning_;
    uint64_t quietUntil_;    // no screen writes before this (button press / page change)
    uint64_t statusReadAt_;  // read the DME's state at this time (0 = not due)
    CarUse use_;             // the reads stop in a parked car (src/car_use.h)
    uint64_t clearAt_;       // return the status line to rest at this time (0 = not due)
    // The 11:54 freeze was a write from tick() itself (iDrive sent an event while
    // it waited), so the other rule is: as few writes as possible. Nothing is
    // written unless it differs from what that page already shows, and opening
    // a page with nothing changed writes nothing at all.
    char statusText_[192];       // text wanted on the status line of the page on screen
    char shownStatus_[3][192];   // text last written to model 50 (page 100), 51 (105), 52 (107)
    unsigned pageIndex() const { return page_==105u ? 1u : page_==107u ? 2u : 0u; }
    char* shownStatus() { return shownStatus_[pageIndex()]; }
    // Only the Maps and Cooling pages are drawn by iDrive; page 100 is the plain page (full-screen).
    bool idrivePage() const { return page_==105u || page_==107u; }
    bool statusPending() { return idrivePage() && strcmp(statusText_,shownStatus()) != 0; }

    // ---- full-screen (src/screen_control.h, src/mhd_screen.c) ----
    bool screen_available_;  // program and pack installed
    pid_t screen_child_;
    int screen_socket_;      // sends show/hide/quit
    int status_socket_;      // the program's screen_status reports
    unsigned screen_state_;  // last state the program reported (SCREEN_DOWN / UP / FAILED)
    unsigned screen_seq_;
    bool screen_asked_;      // the last command sent was "show"
    bool screen_quitting_;   // we told the program to quit: its exit is not a crash
    bool screen_blocked_;    // another iDrive screen came up over us: none until page 100 is focused again
    // PDC (owner 2026-11-27, car run 12:48: after reversing the PDC display had gone but full-screen never came
    // back): PDC switching on takes full-screen down at once, as before, but no longer holds it down for as long
    // as the car reports PDC on. It comes back when our page has the focus again (back from the PDC view) or
    // when PDC ends. Reverse gear still holds it down for as long as the car is in R.
    bool pdc_held_;
    uint64_t screen_retry_at_;
    uint64_t screen_at_;     // no "show" before this
    // The app's preview in the iDrive list (state 106, 2026-12-15): the program starts hidden kWarmMs after the knob
    // rests on the app and ends kLingerMs after it moves on without opening it. keep_at_: the next "keep" (any
    // message holds off the program's 5 s idle exit).
    bool preview_;
    uint64_t warm_at_,linger_until_,keep_at_;
    bool cds_registered_;
    int gear_, pdc_, vc_, vc_shown_;
    char gear_raw_[48], pdc_raw_[48];   // the car's last raw values, for screen_wait
    char wait_why_[64];      // the reasons last traced by screenWaitTrace (empty = none)
    unsigned focus_;         // the knob's tile 0-8 (kFocusNone = not known)
    unsigned main_knob_;     // page 100's, while Maps / Cooling (same knob events) is over it
    char note_[160];          // "Accepted by DME: ..." (full-screen only)
    uint64_t note_until_;

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        return static_cast<uint64_t>(t.tv_sec)*1000u+static_cast<uint64_t>(t.tv_nsec)/1000000u;
    }
    void ensureTick(unsigned delay=kTickMs) {
        if (tickRunning_) return;
        tickRunning_=true;
        postEvent(kTick,delay);
    }
    void quiet() { quietUntil_=hmi_defer_until(quietUntil_,nowMs(),kQuietMs); }

    // Records the status text; tick() writes it.
    void status(const char* value) {
        snprintf(statusText_,sizeof statusText_,"%s",tr(value));   // writeStatus() pads it: translate the whole text here
        if (statusPending()) ensureTick();
    }
    // Each page has its own status line; write the one on screen. Labels cannot
    // be centre-aligned (the HMI only implements ALIGNMENT for lists), so the
    // text is centred with leading spaces, estimated from iDrive's label font:
    // about 16.5 px per character and 9 px per space.
    void writeStatus() {
        char text[256];
        unsigned length=0;   // in letters, not bytes (translations are UTF-8); a CJK letter is about two wide
        for (const unsigned char* c=reinterpret_cast<const unsigned char*>(statusText_); *c; ++c)
            length+=(*c&0xC0u)==0x80u ? 0u : *c>=0xE0u ? 2u : 1u;
        static const unsigned widths[3]={632u,852u,412u};   // status label width on each page
        const unsigned width=widths[pageIndex()];
        const unsigned textPx=length*33u/2u;
        unsigned pad=length && textPx<width ? (width-textPx)/2u/9u : 0u;
        if (pad>60u) pad=60u;
        memset(text,' ',pad);
        snprintf(text+pad,sizeof text-pad,"%s",statusText_);
        snprintf(shownStatus(),sizeof shownStatus_[0],"%s",statusText_);
        trace_update(this,"MHDLive",50u+pageIndex(),bmw::BasicString<char>(text));
    }

    unsigned mapImage() const { return map_ ? 56002u+map_ : kMapTiles; }
    unsigned exhaustImage() const { return kExhaustTiles+exhaust_; }
    unsigned coolingImage() const { return cooling_==2 ? 56013u : cooling_==1 ? 56014u : kCoolingNone; }
    // Each tile model lives on only one page - model 61 (map) on 105, 71
    // (exhaust) on 100, 72 (cooling) on 107 - never called while page_==0
    // (no page of this app's is actually visible; see tick()).
    unsigned tileModel() const { return page_==105u ? 61u : page_==107u ? 72u : 71u; }
    unsigned tileImage() const { return page_==105u ? mapImage() : page_==107u ? coolingImage() : exhaustImage(); }
    unsigned shownTile() const { return page_==105u ? shownMap_ : page_==107u ? shownCooling_ : shownExhaust_; }
    bool tilesDirty() const { return idrivePage() && tileImage()!=shownTile(); }
    // Only the current page's own tile (one write, one model) - this used to
    // unconditionally check and potentially write all three tile models
    // every tick, including the two that are not even on the page on
    // screen, with no cap on how many of the three landed in one tick.
    void writeTiles() {
        if (!idrivePage()) return;
        const unsigned want=tileImage();
        if (want==shownTile()) return;
        if (page_==105u) shownMap_=want; else if (page_==107u) shownCooling_=want; else shownExhaust_=want;
        trace_update(this,"MHDLive",tileModel(),bmw::ImageID(want));
    }
    // Resting state: the "Active" tiles say it all, so the status line is blank,
    // unless the last page-open read could not reach the DME.
    void showState() {
        status(readFailed_ ? N_("Remembered settings - live read unavailable") : "");
    }

    void reap() {
        reap_worker(child_);
        // The full-screen program reports DOWN before every clean exit. Gone while its last report said UP: it died
        // with the layer possibly still on top, so take it off. A stop we asked for is no crash (as MShift).
        if (screen_child_>0) {
            reap_worker(screen_child_);
            if (screen_child_<=0) {
                if (screen_quitting_) {
                    screen_quitting_=false;
                    screen_retry_at_=0;
                } else {
                    // Stopped by itself: the 5 s crash pause counts from now (it counted from the start, so a
                    // program warmed up by the list preview could be restarted at once after a crash).
                    screen_retry_at_=nowMs()+5000u;
                    if (screen_state_==SCREEN_UP) {
                        trace_event("MHDLive","screen_died_while_up");
                        const char* args[]={kScreenProgram,"--restore",0};
                        trace_launch("MHDLive",this,args,-1);
                    }
                }
                if (screen_state_!=SCREEN_FAILED) screen_state_=SCREEN_DOWN;
            }
        }
    }
    void stopScreen() {
        if (screen_child_>0) {
            screenCommand("quit");
            kill(screen_child_,SIGTERM);   // it takes the layer off on SIGTERM too
            screen_quitting_=true;
        }
        screen_asked_=false;
    }
    void stopWorker() {
        ++generation_;
        tickRunning_=false;
        statusReadAt_=clearAt_=0;
        pendingJob_=kNone;
        page_=0;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        if (child_>0) kill(child_,SIGTERM);
        job_=kNone;
        stopScreen();
    }
    void closeSockets() {
        if (screen_socket_>=0) { close(screen_socket_); screen_socket_=-1; }
        if (status_socket_>=0) { close(status_socket_); status_socket_=-1; }
    }

    // ---- full-screen control ----
    // A UDP datagram on loopback: never blocks, no updateModel, so it is allowed in every handler (the hide has to
    // be immediate when reverse, park distance control or another screen comes).
    void screenCommand(const char* text) {
        if (screen_socket_<0) return;
        struct sockaddr_in to;
        memset(&to,0,sizeof to);
        to.sin_family=AF_INET;
        to.sin_port=htons(MHD_SCREEN_CONTROL_PORT);
        to.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        sendto(screen_socket_,text,strlen(text),0,reinterpret_cast<struct sockaddr*>(&to),sizeof to);
    }
    void screenHide(const char* why) {
        if (!screen_asked_ && screen_state_!=SCREEN_UP) return;
        char text[32];
        snprintf(text,sizeof text,"hide %u",++screen_seq_);
        screenCommand(text);
        if (screen_asked_) {
            char event[64];   // traced once per step-aside, not for every repeat while waiting for DOWN
            snprintf(event,sizeof event,"screen_hide why=%s",why);
            trace_event("MHDLive",event);
        }
        screen_asked_=false;
        vc_shown_=-1;
    }
    bool screenAllowed(uint64_t now) const {
        return screen_available_ && screen_state_!=SCREEN_FAILED && page_==100u && focused_ && now>=screen_at_ &&
               gear_!=kReverseGear && !pdc_held_ && !screen_blocked_;
    }
    // The full-screen status line: a message if one is showing, else "Accepted by DME: ..." for kNoteMs after a
    // confirmed change, else what the DME last accepted.
    void screenText(char* text,size_t size,uint64_t now) const {
        if (statusText_[0]) { snprintf(text,size,"%s",statusText_); return; }
        if (note_[0] && now<note_until_) { snprintf(text,size,"%s",note_); return; }
        static const char* const exhaust[]={"",N_("Exhaust OEM"),N_("Exhaust Force Open"),N_("Exhaust Force Closed")};
        static const char* const cooling[]={"",N_("Max Cooling Off"),N_("Max Cooling On")};
        char parts[3][64];
        unsigned n=0;
        if (map_>=1u && map_<=4u) snprintf(parts[n++],sizeof parts[0],tr("Map %u"),map_);
        if (exhaust_>=1u && exhaust_<=3u) snprintf(parts[n++],sizeof parts[0],"%s",tr(exhaust[exhaust_]));
        if (cooling_>=1u && cooling_<=2u) snprintf(parts[n++],sizeof parts[0],"%s",tr(cooling[cooling_]));
        if (!n) { snprintf(text,size,"%s",tr("Waiting for the DME")); return; }
        if (v2_) { snprintf(text,size,"%s",tr("VEHICLE CONTROLS")); return; }   // the ACTIVE tags say the rest
        int used=snprintf(text,size,tr("Last accepted by DME: %s"),parts[0]);
        for (unsigned i=1;i<n && used>0 && static_cast<size_t>(used)<size;++i)
            used+=snprintf(text+used,size-static_cast<size_t>(used),"  |  %s",parts[i]);
    }
    // "show <focus> <map> <exhaust> <cooling> <seq> <status line>" (src/mhd_screen.c); cooling 2 = on, 1 = off.
    void screenShow(uint64_t now) {
        char text[360],status_line[160],readings[96]="";
        if (!screen_asked_) {
            vc_shown_=vc_;
            char event[80];
            snprintf(event,sizeof event,"screen_show vc=%d gear=%d pdc=%d focus=%u",vc_,gear_,pdc_,focus_);
            trace_event("MHDLive",event);
        }
        screenText(status_line,sizeof status_line,now);
        if (v2_) {   // "\t14.2 V     OIL: 92\xb0C     COOLANT: 88\xb0C" (0xB0: the pack's degree glyph)
            char volt[16]="--",oil[16]="--",coolant[16]="--";
            if (now-liveAt_>=kV2HoldMs) volt_mv_=coolant_c_=oil_c_=kUnread;   // too old: "--"
            if (volt_mv_!=kUnread) snprintf(volt,sizeof volt,"%d.%d",volt_mv_/1000,(volt_mv_%1000)/100);
            if (oil_c_!=kUnread) snprintf(oil,sizeof oil,"%d\xb0" "C",oil_c_);
            if (coolant_c_!=kUnread) snprintf(coolant,sizeof coolant,"%d\xb0" "C",coolant_c_);
            snprintf(readings,sizeof readings,"\t%s V     OIL: %s     COOLANT: %s",volt,oil,coolant);
        }
        snprintf(text,sizeof text,"show %u %u %u %u %u %s%s",focus_,map_,exhaust_,cooling_,++screen_seq_,status_line,
                 readings);
        screenCommand(text);
        screen_asked_=true;
    }
    // Every tick while full-screen is installed: start the program while page 100 is open (a spawn, not an iDrive
    // write, so its pictures load meanwhile), read its reports, keep saying "show" while allowed.
    void screenTick(uint64_t now) {
        if (!screen_available_ || screen_socket_<0) return;
        for (unsigned i=0;status_socket_>=0 && i<16;++i) {
            screen_status s;
            ssize_t n=recv(status_socket_,&s,sizeof s,0);
            if (n<=0) break;
            if (n!=sizeof s || s.magic!=SCREEN_STATUS_MAGIC || s.state>SCREEN_FAILED || s.state==screen_state_) continue;
            char event[48];
            snprintf(event,sizeof event,"screen_state=%u seq=%u",s.state,s.seq);
            trace_event("MHDLive",event);
            if (s.state==SCREEN_FAILED) screen_asked_=false;
            screen_state_=s.state;
        }
        if (page_!=100u && !preview_ && linger_until_ && now>=linger_until_) {   // moved on without opening it
            linger_until_=0;
            stopScreen();
        }
        if ((page_==100u || (preview_ && now>=warm_at_)) && screen_child_<=0 && screen_state_!=SCREEN_FAILED &&
            now>=screen_retry_at_) {
            const char* args[]={kScreenProgram,0};
            screen_child_=trace_launch("MHDLive",this,args,-1);
            screen_retry_at_=now+5000u;
        }
        screenWaitTrace(now);
        if (screenAllowed(now) && screen_child_>0) screenShow(now);
        else if (screen_asked_ || screen_state_==SCREEN_UP) screenHide(screen_asked_ ? "not_allowed" : "still_up");
        else if ((preview_ || linger_until_) && screen_child_>0 && !screen_quitting_ && now>=keep_at_) {
            screenCommand("keep");
            keep_at_=now+1000u;
        }
    }
    // Car run 2026-11-27 12:48: MHDLive's page was open and focused but full-screen never came up, and the trace
    // could not say which rule held it (the gear / PDC change had rotated out of the trace). Now every time the
    // reason changes while the page is open, one line says which rules hold it back and the car's raw values.
    void screenWaitTrace(uint64_t now) {
        char why[64]="";
        if (screen_available_ && page_==100u && !screenAllowed(now))
            snprintf(why,sizeof why,"%s%s%s%s%s",gear_==kReverseGear ? "reverse " : "",pdc_held_ ? "pdc " : "",
                     !focused_ ? "no_focus " : "",screen_blocked_ ? "other_screen " : "",
                     screen_state_==SCREEN_FAILED ? "failed " : "");
        if (!strcmp(why,wait_why_)) return;
        snprintf(wait_why_,sizeof wait_why_,"%s",why);
        if (!why[0]) return;   // only the 0.3 s show delay (or nothing) left: screen_show says the rest
        char event[220];
        snprintf(event,sizeof event,"screen_wait why=%sgear=%d pdc=%d focus=%d blocked=%d state=%u gear_raw='%s' pdc_raw='%s'",
                 why,gear_,pdc_,focused_ ? 1 : 0,screen_blocked_ ? 1 : 0,screen_state_,gear_raw_,pdc_raw_);
        trace_event("MHDLive",event);
    }
    bool screenWantsTick() const {
        return screen_available_ && (page_==100u || preview_ || screen_child_>0 || screen_asked_ || screen_state_==SCREEN_UP);
    }
    // Reverse and park distance control keep our page focused, so wait the settle once they END.
    void holdScreen() { screen_at_=hmi_defer_until(screen_at_,nowMs(),kSettleMs); }
    static void narrow(const bmw::BasicString<unsigned short>& value,char* text,size_t size) {
        size_t n=0;
        const unsigned short* p=value.raw();
        while (p && p[n] && n<size-1) { text[n]=p[n]<0x80 ? static_cast<char>(p[n]) : '?'; ++n; }
        text[n]=0;
    }
    static int firstNumber(const char* text) {
        for (const char* p=text;*p;++p)
            if (*p>='0' && *p<='9') return atoi(p);
        return -1;
    }
    static int intField(const char* text,const char* key) {   // "key": <int>
        char pattern[40];
        snprintf(pattern,sizeof pattern,"\"%s\"",key);
        const char* p=strstr(text,pattern);
        if (!p) return -1;
        p+=strlen(pattern);
        while (*p==' ' || *p==':') ++p;
        return (*p=='-' || (*p>='0' && *p<='9')) ? atoi(p) : -1;
    }
    bool onGear(const bmw::BasicString<unsigned short>& value) {
        char text[160],event[200];
        narrow(value,text,sizeof text);
        const int gear=firstNumber(text);
        if (gear==gear_) return true;
        const bool was_reverse=gear_==kReverseGear;
        gear_=gear;
        snprintf(gear_raw_,sizeof gear_raw_,"%.40s",text);
        snprintf(event,sizeof event,"cds driving.gear='%.120s' gear=%d",text,gear);
        if (page_ || was_reverse || gear==kReverseGear) trace_event("MHDLive",event);   // as dash_ctl.h
        if (gear==kReverseGear) screenHide("reverse");
        else if (was_reverse) holdScreen();
        return true;
    }
    bool onPdc(const bmw::BasicString<unsigned short>& value) {
        char text[160],event[200];
        narrow(value,text,sizeof text);
        const int pdc=firstNumber(text);
        if (pdc==pdc_) return true;
        const bool was_active=pdc_==kPdcActive;
        pdc_=pdc;
        snprintf(pdc_raw_,sizeof pdc_raw_,"%.40s",text);
        snprintf(event,sizeof event,"cds sensors.PDCStatus='%.120s' pdc=%d",text,pdc);
        trace_event("MHDLive",event);
        if (pdc==kPdcActive) { pdc_held_=true; screenHide("park_distance_control"); }
        else if (was_active) { if (pdc_held_) holdScreen(); pdc_held_=false; }   // only if PDC was still holding it back (no blink)
        return true;
    }
    // Any change of iDrive's visible screen while the layer is up means iDrive put something over our page
    // (camera views, Check Control, a call, a menu): step aside until page 100 has the focus again.
    bool onGraphicalContext(const bmw::BasicString<unsigned short>& value) {
        char text[300],event[220];
        narrow(value,text,sizeof text);
        const int vc=intField(text,"visibleContext");
        if (vc==vc_) return true;
        vc_=vc;
        snprintf(event,sizeof event,"cds hmi.graphicalContext visibleContext=%d text='%.140s'",vc,text);
        trace_event("MHDLive",event);
        if (screen_context_other(vc_shown_,vc)) {
            screen_blocked_=true;
            screenHide("other_idrive_screen");
        } else if (vc_shown_>=0) {
            vc_shown_=vc;
        }
        return true;
    }
    void registerCarData() {
        typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj=this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec=&Cds::execImpl<MHDLive,&MHDLive::onGear>;
        cds_subscribe(this, "MHDLive", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MHDLive,&MHDLive::onPdc>;
        cds_subscribe(this, "MHDLive", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MHDLive,&MHDLive::onGraphicalContext>;
        cds_subscribe(this, "MHDLive", context, d);
        cds_registered_=true;
        trace_event("MHDLive","cds_registered gear pdc graphicalContext");
    }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    void postEvent(unsigned key, unsigned delay) {
        bmw::Parcel data;
        data.writeUInt32(key);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u,data),delay);
    }

    // Starts one worker run: option is "--status", "--map", "--exhaust" or "--cooling".
    bool startWorker(Job job, const char* option, const char* value) {
        if (busy()) return false;
        char host[16];
        if (!installed_gateway(kMapWorker,host)) {
            if (job!=kStatus) status(N_("Missing gateway. Run the installer again."));
            return false;
        }
        int channel[2];
        if (pipe(channel)<0) return false;
        const char* args[]={kMapWorker,"--host",host,option,value,0};
        if (!value) args[4]=0;
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MHDLive",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); return false; }
        pipe_=channel[0];
        used_=0;
        job_=job;
        ensureTick();
        return true;
    }
    // Shared by all tiles: start the request. Nothing is shown while it runs;
    // on success the tile turns Active, and only problems get a message.
    void request(Job job, const char* option, unsigned arg, unsigned value) {
        const char text[]={static_cast<char>('0'+arg),0};
        if (job_==kStatus && busy()) {   // a background read: the press goes out the moment it ends
            pendingJob_=job; pendingOption_=option; pendingArg_=arg; pendingValue_=value;
            return;
        }
        use_.used(nowMs());
        quiet();       // iDrive is busy with the press: write nothing for a moment
        clearAt_=0;    // a new request replaces any message still showing
        statusReadAt_=0;
        status("");
        if (!startWorker(job,option,text)) {
            status(busy() ? N_("Busy. Try again in a moment.") : N_("Could not start the request"));
            clearAt_=nowMs()+6000u;
            return;
        }
        jobValue_=value;
    }

    template <unsigned Slot> bool selectMap(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MHDLive","selectMap",this,0);
        char event[24];
        snprintf(event,sizeof event,"map_button=%u",Slot);
        trace_event("MHDLive", event);
        request(kMap,"--map",Slot,Slot);
        return true;
    }
    template <unsigned Mode> bool selectExhaust(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MHDLive","selectExhaust",this,0);
        char event[24];
        snprintf(event,sizeof event,"exhaust_button=%u",Mode);
        trace_event("MHDLive", event);
        if (Mode!=0u && loadDigit(kMCodesFlapFile,2)!=0u) {
            quiet();
            statusReadAt_=0;
            status(N_("The codes app is holding the flap"));
            clearAt_=nowMs()+6000u;
            return true;
        }
        request(kExhaust,"--exhaust",Mode,Mode+1);
        return true;
    }
    template <unsigned On> bool selectCooling(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MHDLive","selectCooling",this,0);
        char event[24];
        snprintf(event,sizeof event,"cooling_button=%u",On);
        trace_event("MHDLive", event);
        request(kCooling,"--cooling",On,On ? 2u : 1u);
        return true;
    }
    // Knob test for full screen (2026-11-26): each tile button's selectAction (its action + 400) fires when the
    // knob moves iDrive's highlight onto it. Traced only - no state, no screen write - so the car's HMI trace
    // shows whether these events arrive and in which order the knob visits the tiles.
    // Full-screen (2026-11-27): it also moves the blue ring there at once (a "show" datagram, no iDrive write).
    template <unsigned Action> bool knobSelect(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MHDLive","knobSelect",this,0);
        char event[24];
        snprintf(event,sizeof event,"knob_select=%u",Action);
        trace_event("MHDLive", event);
        focus_=Action<=24u ? Action-21u : Action<=33u ? Action-31u+4u : Action-34u+7u;   // knob order 0-8
        use_.used(nowMs());
        if (screen_asked_) screenShow(nowMs());
        return true;
    }
    // A page came to the front: note which one, and read the live state once the transition has settled.
    void openPage(unsigned page) {
        page_=page;
        use_.used(nowMs());
        quietUntil_=hmi_defer_until(quietUntil_,nowMs(),kSettleMs);
        statusReadAt_=quietUntil_;
        // Any message belonged to the other page; this page's line is
        // only written if it differs (normally both are blank: no write).
        statusText_[0]=0;
        clearAt_=0;
        if (page==100u) {
            volt_mv_=coolant_c_=oil_c_=kUnread;   // readings from an earlier visit are old: "--" until this page's read (S8)
            screen_at_=hmi_defer_until(screen_at_,nowMs(),kScreenShowMs);
            linger_until_=0;
            screen_blocked_=false;
            pdc_held_=false;
        } else {
            screenHide("other_page");
        }
        ensureTick(0u);   // the first turn at once, not a poll later (2026-12-21)
    }
    // Page hidden: forget it, too - page_ used to stay at whatever was last
    // shown even after that page (or the whole app) left the screen, so
    // tick() kept writing a tile and status model that were not on screen
    // at all, on nothing more than focused_ still being true.
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MHDLive","pageVisibility",this,0);
        bool visible;
        if (!event.readBool(visible)) return true;
        char trace[24];
        snprintf(trace,sizeof trace,"page%u_%s",Page,visible?"shown":"hidden");
        trace_event("MHDLive", trace);
        if (visible) {
            openPage(Page);
        } else {
            if (page_==Page) {
                page_=0;
                statusReadAt_=clearAt_=0;
            }
            if (Page==100u) {
                screenHide("page_hidden");
                stopScreen();
            }
        }
        return true;
    }
    // The app's preview in the iDrive list (state 106): see preview_.
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MHDLive","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MHDLive", shown ? "preview_shown" : "preview_hidden");
        preview_=shown;
        if (shown) { warm_at_=nowMs()+kWarmMs; linger_until_=0; }
        else linger_until_=nowMs()+kLingerMs;
        if (screen_available_) ensureTick(kScreenTickMs);
        return true;
    }
    // Focus (handler type 1): the page stays "visible" but loses focus when
    // the OPTION panel opens over it; the 2026-11-12 13:12 freeze on M Gauges
    // was a write landing exactly then, which is why every app here pauses
    // writes until kSettleMs after focus returns. State only.
    // Full-screen: page 100 losing the focus (OPTION, a menu) takes it down at once; focus back brings it up
    // kScreenShowMs later.
    template <unsigned Page> bool focus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MHDLive","focus",this,0);
        bool focused;
        if (!event.readBool(focused)) return true;
        char trace[24];
        snprintf(trace,sizeof trace,"page%u_%s",Page,focused ? "focus_in" : "focus_out");
        trace_event("MHDLive", trace);
        focused_=focused;
        if (focused) {
            use_.used(nowMs());
            // BACK from Maps / Cooling: iDrive kept page 100 shown underneath, so this is all it sends
            // (emulator 2026-12-17: the picture stayed away).
            if (page_!=Page) {
                openPage(Page);
                if (Page==100u) focus_=main_knob_;   // its knob is where it was, and iDrive sends no event for it
            }
            quietUntil_=hmi_defer_until(quietUntil_,nowMs(),kSettleMs);
            if (Page==100u) {
                screen_at_=hmi_defer_until(screen_at_,nowMs(),kScreenShowMs);
                screen_blocked_=false;
                pdc_held_=false;
            }
            ensureTick(screenWantsTick() ? kScreenTickMs : kTickMs);
        } else {
            if (Page==100u && page_==100u) main_knob_=focus_;
            screenHide("focus_lost");
        }
        return true;
    }

    // The only place that writes to the screen; see tickRunning_.
    void tick() {
        HmiTraceCall scope("MHDLive","tick",this,generation_,!screen_available_);
        // tickRunning_ stays true while this runs, so nothing below posts a tick
        // (status() and startWorker() only ask for one); it is posted at the end.
        tickRunning_=true;
        if (pipe_>=0) {
            char scratch[256];   // full: the rest is read and dropped, or read() gives 0 and looks like the end
            const bool room=used_<sizeof result_-1;
            ssize_t n=room ? read(pipe_,result_+used_,sizeof result_-1-used_) : read(pipe_,scratch,sizeof scratch);
            if (n>0) { if (room) used_+=static_cast<size_t>(n); }
            else if (n==0 || (errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK)) {
                close(pipe_);
                pipe_=-1;
                finish();
                job_=kNone;
            }
        }
        reap();
        if (pendingJob_!=kNone && !busy()) {
            const Job job=pendingJob_;
            pendingJob_=kNone;
            request(job,pendingOption_,pendingArg_,pendingValue_);
        }
        const uint64_t now=nowMs();
        // Car data subscriptions from a tick, not onInit() (as MShift / NBT-AAD): only needed for full-screen.
        if (!cds_registered_ && screen_available_) registerCarData();
        if (clearAt_ && now>=clearAt_) { clearAt_=0; showState(); }
        if (page_ && focused_ && statusReadAt_ && now>=statusReadAt_ && now>=quietUntil_ && !busy()) {
            if (!use_.inUse(now)) use_.listen(this,"MHDLive");   // parked: read again with the next sign of use
            else {
                statusReadAt_=0;
                startWorker(kStatus,"--status",0);
            }
        }
        if (idrivePage() && focused_ && now>=quietUntil_) {
            writeTiles();
            if (statusPending()) writeStatus();
        }
        screenTick(now);
        // Next tick only after this one's writes are done.
        tickRunning_=false;
        if (screenWantsTick()) ensureTick(kScreenTickMs);
        else if (busy() || statusReadAt_ || clearAt_ || (page_ && (statusPending() || tilesDirty()))) ensureTick();
    }

    // Handles the worker's output: "STATE <map> <exhaust> <cooling>\n<message>".
    void finish() {
        while (used_ && (result_[used_-1]=='\n' || result_[used_-1]=='\r')) --used_;
        result_[used_]=0;
        unsigned liveMap=0, liveExhaust=0, liveCooling=0;
        bool liveRead=false;
        const char* message=result_;
        if (!strncmp(result_,"STATE ",6)) {
            char* end=0;
            liveMap=static_cast<unsigned>(strtoul(result_+6,&end,10));
            liveExhaust=static_cast<unsigned>(strtoul(end,&end,10));
            liveCooling=static_cast<unsigned>(strtoul(end,&end,10));
            if (liveMap>4) liveMap=0;
            if (liveExhaust>3) liveExhaust=0;
            if (liveCooling>2) liveCooling=0;
            const char* newline=strchr(result_,'\n');
            message=newline ? newline+1 : "";
            int v,c,o;
            if (!strncmp(message,"LIVE ",5) && sscanf(message+5,"%d %d %d",&v,&c,&o)==3) {
                volt_mv_=v; coolant_c_=c; oil_c_=o; liveAt_=nowMs(); liveRead=true;
                newline=strchr(message,'\n');
                message=newline ? newline+1 : "";
            }
        }
        const bool confirmed=!strncmp(message,"Confirmed: ",11);
        // GitHub issue 28 (G30, another MHD flash): the switch worked (map and flap changed) but the read-back
        // addresses kept the old value. Once a confirmed switch is not followed, that read is not believed again.
        {
            const unsigned bit=job_==kMap ? 1u : job_==kExhaust ? 2u : job_==kCooling ? 4u : 0u;
            const unsigned read=job_==kMap ? liveMap : job_==kExhaust ? liveExhaust : liveCooling;
            if (bit && confirmed && read && read!=jobValue_ && !(untrusted_&bit)) {
                untrusted_|=bit;
                saveDigit(kUntrustedFile,untrusted_);
            }
            if (untrusted_&1u) liveMap=0;
            if (untrusted_&2u) liveExhaust=0;
            if (untrusted_&4u) liveCooling=0;
        }
        // Each group stands on its own: one slow read never flags the others,
        // and a switch the DME confirmed is trusted even if its read-back is slow.
        const unsigned needed=(untrusted_&1u ? 0u : liveMap ? 0u : 1u)|(untrusted_&2u ? 0u : liveExhaust ? 0u : 2u)|
                              (untrusted_&4u ? 0u : liveCooling ? 0u : 4u);
        if (job_==kStatus) readFailed_=needed!=0;
        else if (!needed) readFailed_=false;
        if (liveMap) map_=liveMap;
        else if (job_==kMap && confirmed) map_=jobValue_;
        if (liveExhaust) exhaust_=liveExhaust;
        else if (job_==kExhaust && confirmed) exhaust_=jobValue_;
        if (liveCooling) cooling_=liveCooling;
        else if (job_==kCooling && confirmed) cooling_=jobValue_;
        if (map_ && loadDigit(kCurrentMapFile,4)!=map_) saveDigit(kCurrentMapFile,map_);
        // The worker publishes exhaust ownership before it releases the lease.
        if (cooling_ && loadDigit(kCoolingFile,2)!=cooling_) saveDigit(kCoolingFile,cooling_);

        if (v2_ && page_==100u)    // keep the readings fresh, after any job
            statusReadAt_=nowMs()+(job_==kStatus && !liveRead && volt_mv_!=kUnread ? kV2RetryMs : kV2RefreshMs);
        if (job_==kStatus) { showState(); return; }
        if (confirmed) {   // the Active tile says it; full-screen also says it for kNoteMs
            snprintf(note_,sizeof note_,tr("Accepted by DME: %s"),message+11);
            note_until_=nowMs()+kNoteMs;
            showState();
            return;
        }
        char text[192];
        snprintf(text,sizeof text,"%s",*message ? message : N_("Result unknown. Check MHD."));
        status(text);
        clearAt_=nowMs()+6000u;
    }

public:
    MHDLive(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
            bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),
          generation_(0),used_(0),job_(kNone),jobValue_(0),map_(0),exhaust_(0),cooling_(0),
          // What the page XML shows before anything is written: "none active" tiles.
          untrusted_(0),readFailed_(false),v2_(false),volt_mv_(kUnread),coolant_c_(kUnread),oil_c_(kUnread),liveAt_(0),pendingJob_(kNone),
          pendingOption_(0),pendingArg_(0),pendingValue_(0),shownMap_(kMapTiles),shownExhaust_(kExhaustTiles),
          shownCooling_(kCoolingNone),page_(0u),focused_(true),
          tickRunning_(false),quietUntil_(0),statusReadAt_(0),clearAt_(0),
          screen_available_(false),screen_child_(-1),screen_socket_(-1),status_socket_(-1),screen_state_(SCREEN_DOWN),
          screen_seq_(0),screen_asked_(false),screen_quitting_(false),screen_blocked_(false),pdc_held_(false),screen_retry_at_(0),
          screen_at_(0),preview_(false),warm_at_(0),linger_until_(0),keep_at_(0),cds_registered_(false),gear_(-1),pdc_(-1),vc_(-1),vc_shown_(-1),focus_(kFocusNone),main_knob_(kFocusNone),
          note_until_(0) {
        statusText_[0]=0;
        gear_raw_[0]=pdc_raw_[0]=wait_why_[0]=0;
        note_[0]=0;
        shownStatus_[0][0]=shownStatus_[1][0]=shownStatus_[2][0]=0;
    }
    // The rescue watcher is stopped (joined) first: the HMI may unload this .so right after.
    virtual ~MHDLive() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        stopWorker(); closeSockets(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        stopWorker(); closeSockets(); trace_stop(); return true;
    }
    virtual bool onInit() {
        trace_start(kMapWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        stopWorker();
        typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
        Action action;
        action.m_obj=this;
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectMap<1> >;
        addHandler(21u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectMap<2> >;
        addHandler(22u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectMap<3> >;
        addHandler(23u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectMap<4> >;
        addHandler(24u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectExhaust<0> >;
        addHandler(31u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectExhaust<1> >;
        addHandler(32u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectExhaust<2> >;
        addHandler(33u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectCooling<1> >;
        addHandler(34u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::selectCooling<0> >;
        addHandler(35u,action);
        // The knob's select events (selectAction = action + 400): traced only.
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<21> >; addHandler(421u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<22> >; addHandler(422u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<23> >; addHandler(423u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<24> >; addHandler(424u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<31> >; addHandler(431u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<32> >; addHandler(432u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<33> >; addHandler(433u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<34> >; addHandler(434u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::knobSelect<35> >; addHandler(435u,action);
        // Event 11 = page shown/hidden, for all three pages.
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::pageVisibility<100u> >;
        addHandler(100u,11u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::pageVisibility<105u> >;
        addHandler(105u,11u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::pageVisibility<107u> >;
        addHandler(107u,11u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::previewVisibility>;
        addHandler(106u,11u,action);
        // Event 1 = focus (lost while OPTION is open, on whichever page is shown).
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::focus<100u> >;
        addHandler(100u,1u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::focus<105u> >;
        addHandler(105u,1u,action);
        action.m_exec=&Action::execImpl<MHDLive,&MHDLive::focus<107u> >;
        addHandler(107u,1u,action);
        map_=loadDigit(kCurrentMapFile,4);
        exhaust_=loadDigit(kExhaustFile,3);
        cooling_=loadDigit(kCoolingFile,2);
        untrusted_=loadDigit(kUntrustedFile,7);
        readFailed_=false;
        closeSockets();
        screen_available_=access(kScreenProgram,X_OK)==0 && access(kScreenPack,R_OK)==0;
        v2_=false;
        if (screen_available_) {   // "MSP1", version: 2 = the V2 look (Classic's pack is version 1)
            int fd=::open(kScreenPack,O_RDONLY);
            uint32_t head[2]={0,0};
            if (fd>=0) { v2_=read(fd,head,sizeof head)==sizeof head && head[0]==0x3150534Du && head[1]==2u; close(fd); }
        }
        if (screen_available_) {
            screen_socket_=socket(AF_INET,SOCK_DGRAM,0);
            if (screen_socket_>=0 && (fcntl(screen_socket_,F_SETFL,O_NONBLOCK)<0 ||
                                      fcntl(screen_socket_,F_SETFD,FD_CLOEXEC)<0)) {
                close(screen_socket_);
                screen_socket_=-1;
            }
            status_socket_=socket(AF_INET,SOCK_DGRAM,0);
            if (status_socket_>=0) {
                struct sockaddr_in address;
                memset(&address,0,sizeof address);
                address.sin_family=AF_INET;
                address.sin_port=htons(MHD_SCREEN_STATUS_PORT);
                address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
                if (fcntl(status_socket_,F_SETFL,O_NONBLOCK)<0 || fcntl(status_socket_,F_SETFD,FD_CLOEXEC)<0 ||
                    bind(status_socket_,reinterpret_cast<struct sockaddr*>(&address),sizeof address)<0) {
                    close(status_socket_);
                    status_socket_=-1;
                }
            }
            ensureTick(200u);   // the car data subscriptions, from a tick after start-up
        }
        {
            char build[64];
            snprintf(build,sizeof build,"build fullscreen=%d v2=%d show_ms=%u",screen_available_ ? 1 : 0,v2_ ? 1 : 0,
                     kScreenShowMs);
            trace_event("MHDLive",build);
        }
        // The page XML already shows the "none active" tiles and an empty status
        // line, so nothing is written at start-up; the first page-open read
        // brings the tiles up to date.
        return true;
    }
    virtual bool invokeDataUpdate(unsigned key,const bmw::Parcel& data) {
        if (key!=kTick) return PluginApp::invokeDataUpdate(key,data);
        unsigned generation;
        if (!data.readUInt32(generation)) return false;
        if (generation!=generation_) return true;
        tick();
        return true;
    }
};

extern "C" {
PluginAppInfo pluginAppInfo={1,"MHDLive","owner-development",1,
                            create_app<MHDLive>,destroy_app};
}
