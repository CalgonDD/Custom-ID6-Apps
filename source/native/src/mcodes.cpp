// MCodes: reads and clears the engine's fault codes, reads every other module's (OPTION), shows the
// battery voltage, and holds the exhaust flap open/closed on cars without MHD.
// The car work is done by mcodes-qnx (collector.c, DIAG_ONLY); this app only
// starts it and shows its output. Layout: tools/make_drive_apps.py fault_app().
//   state 100 "MCodes": the menu - Fault Codes (30), Battery & service (32),
//             Exhaust flap (33). Positioned on purpose: an unpositioned root
//             page squeezes its child pages into the list's preview pane
//             (see ID6_PLUGIN_DEVELOPMENT_NOTES.md).
//   state 101 "Fault Codes": laid out as an Engine Fault Codes
//             app - header 50, then four rows of code+status (60-63) and
//             module+description (64-67); Read Fault Codes (21), Clear Fault
//             Codes (31 -> 102); OPTION: Next page (23), Previous page (24),
//             both wrapping round, Clear (31) and Read all modules (29, read only).
//   state 102 "Clear Fault Codes?": notes 74/75, Confirm (22), status 70
//   state 103 "Battery & service": lines 71-73, Read again (25)
//   state 104 "Exhaust flap": tiles (26-28, image model 80), status 77, note 78
// Screen writes follow the freeze rules (Diagnostics/Crash_analysis_work/
// FINDINGS_HMI_freeze): never in a button or page event, only from this app's
// own tick, only to the page on screen while it has the focus, only text that
// differs from what is shown, and at most two per tick.
#ifndef HMI_RESCUE_APP   // freeze rescue trace tag (host tests may have set it already)
#define HMI_RESCUE_APP "MCodes"
#endif
#include "plugin_factory.h"
#include "diagnostic_worker.h"
#include "debug_trace.h"
#include "cds_subscribe.h"
#include "hmi_deadline.h"
#include "dme_descriptions.h"
#include "dash_models_MCodes.h"
#include "dash_ctl.h"
#include "flap_settings.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>

namespace {
const unsigned kTick = 0x46434f44u;      // the app's single timer
const unsigned kTickMs = 150u;
// Full-screen (2026-11-27, owner-approved Previews/Fullscreen_four_2026-11-27, exhaust valve tiles from
// tools/exhaust_art.py): pages 100-104 are plain pictures with the real buttons at the tiles' places
// (tools/make_mcodes_fullscreen.py); src/dash_screen.c draws everything over the whole screen, the knob ring
// follows each button's selectAction (640-651). Nothing is written to iDrive while it is available. Moving between
// MCodes' own pages keeps the picture up; it steps aside like the other full-screen apps.
const unsigned kDashTickMs = 100u;
const unsigned kPageGoneMs = 200u, kFocusGoneMs = 200u;   // short: the picture must not linger after BACK
#ifndef MCODES_DASH_PROGRAM   // host tests point these at files that exist
#define MCODES_DASH_PROGRAM "/var/opt/hmi/data/ID5/Plugins/MCodes/dash-screen-qnx"
#define MCODES_DASH_PACK "/var/opt/hmi/data/ID5/Plugins/MCodes/MCodes_screen.pak"
#endif
const DashConfig kDash = {"MCodes", MCODES_DASH_PROGRAM, MCODES_DASH_PACK, MCODES_SCREEN_CONTROL_PORT,
                          MCODES_SCREEN_STATUS_PORT, MCODES_SCREEN_SURFACE};
const unsigned kQuietMs = 400u;          // no screen writes this long after a button press
const unsigned kSettleMs = 1500u;        // after a page opens or gets the focus back
const unsigned kWritesPerTick = 2u;
const unsigned kReleaseRetryMs = 1000u; // pace between automatic flap-release retries
// The car can drop a forced flap, so the command is re-sent every 15 s by default.
// A failed re-send never waits longer than this, even with an advanced override.
const unsigned kFlapRetryMs = 15000u;
#ifndef MCODES_DATA_DIR
#define MCODES_DATA_DIR "/var/opt/hmi/data/ID5"
#endif
const char kWorker[] = "/var/opt/hmi/data/ID5/Plugins/MCodes/mcodes-qnx";
const unsigned kFirstText = 50u, kLastText = 95u;
// Room for the longest official DME fault title (181 bytes) - the screen may
// still clip a long one, but the HMI gets the whole text. 40 used to cut
// summaries off mid-word.
const unsigned kTextSize = 192u;
const char kMhdNote[] = "MHD cars: use MHDLive instead";
const unsigned kFlapModel = 80u, kFlapTiles = 57010u;   // 57010 + mode: that tile Active
// Fault Codes page (state 101): a header and six text lines in two columns. Each fault takes the code
// and its status on the left (two lines) and its description word-wrapped on the right, so nothing is
// cut off: half the official DME titles are over 71 characters, and one line holds about 40.
// Faults are never split across pages. (Was: four one-line rows, which clipped almost every title.)
const unsigned kFaultLines = 6u;
const unsigned kHeader = 50u, kLeftColumn = 84u, kRightColumn = 90u;   // 84-89 code/status, 90-95 text
// Characters per right-column line. The label is 880 px; the HMI's text matches Arial ~38 px (measured
// on the car's photos). Wrapped at 40, every line of all 3,798 DME titles measures at most 830 px in
// Arial 38 (at 46, 23 all-caps message-name lines would overflow), and none needs more than 5 lines.
const unsigned kWrapChars = 40u;
const unsigned kMaxModules = 64u, kMaxCodes = 160u;
// Rows listing the modules with no codes and those not read: 64 names of at most 24 characters, kNoteChars a row.
const unsigned kMaxNotes = 14u, kNoteChars = 150u;
// MHDLive's own exhaust mode (1 OEM, 2 Force Open, 3 Force Closed) fights our
// own flap override on the same physical flap if both apps are used one after
// the other without going back to neutral (one owner's car kept whining).
// kFlapModeFile is ours for MHDLive to check the same way: 0 Disabled,
// 1 Force Open, 2 Force Closed. The worker publishes this while holding the
// diagnostic lease; startup retains it until a release is confirmed.
const char kMhdExhaustFile[] = MCODES_DATA_DIR "/MHDLive-exhaust";
const char kFlapModeFile[] = MCODES_DATA_DIR "/MCodes-flap-mode";
const char kFlapResendFile[] = MCODES_DATA_DIR "/MCodes-flap-resend";
const char kFlapRestartFile[] = MCODES_DATA_DIR "/MCodes-flap-restart";
// The steering-wheel button (docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md): the taught button,
// one line "fb inst fkt op len idle" (empty or missing: off). The listener starts kWheelStartMs after iDrive starts.
const char kWheelFile[] = MCODES_DATA_DIR "/MCodes-wheel";
const unsigned kWheelStartMs = 5000u, kWheelRestartMs = 10000u;
// "Opens with revs" (docs/superpowers/specs/2026-12-16-flap-with-revs-design.md, issue 62): "1" = chosen.
const char kRevsFile[] = MCODES_DATA_DIR "/MCodes-flap-revs";
const int kRevsOpen = 2800, kRevsClose = 2300;
const unsigned kRevsCloseMs = 3000u;   // this long under kRevsClose before closing
const unsigned kRevsStaleMs = 5000u;   // no believable engine speed for this long: back to the car
const unsigned kRevsRetryMs = 2000u;   // a job that could not run; a refusal waits kFlapRetryMs

unsigned loadDigit(const char* path, unsigned maximum) {
    int fd=open(path,O_RDONLY);
    if (fd<0) return 0;
    char c=0;
    unsigned value=0;
    if (read(fd,&c,1)==1 && c>='1' && c<=static_cast<char>('0'+maximum)) value=static_cast<unsigned>(c-'0');
    close(fd);
    return value;
}

flap_settings loadFlapSettings(const char* path) {
    char text[128];
    ssize_t n=-1;
    int fd=open(path,O_RDONLY);
    if (fd>=0) { n=read(fd,text,sizeof text-1); close(fd); }
    text[n>0 && n<static_cast<ssize_t>(sizeof text-1) ? n : 0]=0;
    flap_settings settings;
    flap_settings_parse(&settings,text);
    return settings;
}

bool saveFlapRestart(bool release) {
    char tmp[] = MCODES_DATA_DIR "/MCodes-flap-restart.XXXXXX";
    int fd=mkstemp(tmp);
    if (fd<0) return false;
    const char* text=release ? "restart=release\n" : "restart=keep\n";
    const size_t len=strlen(text);
    const bool written=write(fd,text,len)==static_cast<ssize_t>(len);
    const bool closed=close(fd)==0;
    if (written && closed && rename(tmp,kFlapRestartFile)==0) return true;
    unlink(tmp);
    return false;
}

enum Job { kNone, kScan, kScanAll, kClear, kBattery, kFlap };

struct Module { unsigned addr; int faults, info; bool answered; };
struct Note { const char* label; char text[kTextSize]; };
struct Code { unsigned addr; char dtc[7]; unsigned status; long km; bool info; };

// An address that means different modules on F and G cars (20, 22, 2A, 3F) has no name here: a wrong one is worse.
const char* moduleName(unsigned addr) {
    switch (addr) {
    case 0x01: return "Airbag";   case 0x10: return "Gateway";  case 0x12: return "DME";
    case 0x13: return "DME 2";    case 0x18: return "Gearbox";  case 0x1c: return "ICM";
    case 0x0d: return "Tailgate"; case 0x19: return "Transfer case";
    case 0x21: return "ACC";      case 0x29: return "DSC";
    case 0x30: return "Steering"; case 0x35: return "Amplifier";
    case 0x37: return "Amplifier"; case 0x38: return "Suspension"; case 0x39: return "EDC";
    case 0x40: return "FEM/BDC";  case 0x56: return "Roof";
    case 0x6d: return "Driver seat"; case 0x6e: return "Passenger seat";
    case 0x5e: return "Selector"; case 0x60: return "Cluster";  
    case 0x63: return "Head unit"; case 0x64: return "PDC";     case 0x67: return "iDrive knob";
    case 0x72: return "Footwell"; case 0x78: return "Climate";
    }
    return 0;
}
// Official BMW English title for a DME (0x12) code, already starting with
// "DME" (see tools/make_dme_descriptions.py), or 0. The table is sorted.
const char* dmeDescription(const char* dtc) {
    char* end=0;
    const unsigned long code=strtoul(dtc,&end,16);
    if (!end || *end) return 0;
    unsigned low=0, high=sizeof kDmeDescriptions/sizeof kDmeDescriptions[0];
    while (low<high) {
        const unsigned mid=low+(high-low)/2;
        if (kDmeDescriptions[mid].code<code) low=mid+1;
        else high=mid;
    }
    return low<sizeof kDmeDescriptions/sizeof kDmeDescriptions[0] && kDmeDescriptions[low].code==code
           ? kDmeDescriptions[low].text : 0;
}
}

class MCodes : public bmw::PluginApp {
    pid_t child_;
    int pipe_;
    unsigned generation_;
    char out_[16384];
    size_t used_;
    Job job_;
    unsigned jobArg_;

    Module modules_[kMaxModules];
    unsigned moduleCount_;
    Code codes_[kMaxCodes];
    unsigned codeCount_;
    Note notes_[kMaxNotes];  // after the codes: which modules were clean and which were not read (all-module scan)
    unsigned noteCount_;
    bool allModules_;        // the results shown are an all-module scan's
    unsigned codePage_;
    // True once a scan/clear has actually finished at least once, so an
    // empty list can say "no codes found" instead of "read fault codes
    // first" - that message is only true before the first attempt.
    bool codesEverRead_;
    bool scanComplete_;
    bool resultsOverflow_;
    bool viaMost_;           // the last scan/clear ran over the MOST tunnel (worker's "N MOST" line)
    unsigned expectedModules_;
    int millivolts_;
    unsigned flapMode_, flapShown_;
    // A forced flap stays while the app is closed or on another page. At iDrive startup, the saved choice is either
    // restored or released, according to the restart preference. Pending releases are retried.
    // Only cleared once a release is actually *confirmed* (see finish()) -
    // launching the worker is not enough, since the DME can still refuse or
    // the connection can still fail after that.
    bool releaseFlapPending_;
    uint64_t releaseRetryAt_;  // backoff between release attempts once one fails
    uint64_t resendAt_;        // next re-send of the forced flap (0 = none), on or off its page
    unsigned flapResendMs_;    // MCodes-flap-resend, read at start
    // The steering-wheel button: 0 off, 1 learning (mcodes-qnx --wheel-learn), 2 on (mcodes-qnx --wheel <key>, its
    // own child and pipe, running with no page open). A HOLD line toggles Force open <-> car controls.
    unsigned wheelState_;
    pid_t wheelChild_;
    int wheelPipe_;
    char wheelOut_[256];
    size_t wheelUsed_;
    char wheelKey_[40];
    uint64_t wheelStartAt_;    // when to (re)start the listener (0 = not due)
    // "Opens with revs": flapMode_ stays what the flap was last told; revsTick() changes it with the engine speed.
    bool revs_, revsListening_;
    int rpm_;                  // last believable engine speed (0 = none since it was chosen)
    uint64_t rpmAt_, rpmLowAt_, revsRetryAt_;   // last speed; under kRevsClose since (0 = not); next job not before

    unsigned page_;          // page on screen: 100-104, 0 = none
    bool focused_;
    bool tickRunning_;
    uint64_t quietUntil_;
    uint64_t batteryReadAt_;  // read the battery page once it has settled (0 = not due)
    char wanted_[kLastText-kFirstText+1][kTextSize];
    char shown_[kLastText-kFirstText+1][kTextSize];
    // Full-screen.
    DashCtl dash_;
    bool cdsRegistered_, dashVisible_, dashFocused_;
    unsigned visibleMask_, focusMask_;   // bit (page - 100)
    unsigned openedMask_;                // shown and not yet focused: a real open if the focus follows
    unsigned lastPage_;                  // the page the picture shows (the last one opened)
    uint64_t noPageSince_, noFocusSince_;
    unsigned knob_;                      // tile place 0-11
    unsigned pageKnob_[5];               // each page's last knob place (back from a page: the ring where it was)

    static uint64_t nowMs() {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        return static_cast<uint64_t>(t.tv_sec)*1000u+static_cast<uint64_t>(t.tv_nsec)/1000000u;
    }
    // Which page shows a text model; 0 for ids in kFirstText..kLastText that no page has.
    static unsigned pageOf(unsigned model) {
        if (model==kHeader || (model>=kLeftColumn && model<kRightColumn+kFaultLines)) return 101u;
        if (model==70u || model==74u || model==75u) return 102u;
        if (model>=71u && model<=73u) return 103u;
        if (model>=77u && model<=79u) return 104u;
        return 0u;
    }
    void text(unsigned model, const char* value) {
        snprintf(wanted_[model-kFirstText],sizeof wanted_[0],"%s",value);
        ensureTick();
    }
    bool textsPending() const {
        for (unsigned m=kFirstText;m<=kLastText;++m)
            if (pageOf(m)==page_ && strcmp(wanted_[m-kFirstText],shown_[m-kFirstText])) return true;
        return false;
    }
    bool screenPending() const { return textsPending() || (page_==104u && flapShown_!=flapMode_); }

    // ---- full-screen ----
    // focusIn: called for a page's focus-in (or opening) event - only then may PDC / another screen be undone.
    void dashPages(uint64_t now,bool focusIn=false) {
        if (!dash_.available()) return;
        if (visibleMask_) {
            noPageSince_=0;
            if (!dashVisible_) { dash_.pageShown(); dashVisible_=true; }
        } else if (dashVisible_) {
            if (!noPageSince_) noPageSince_=now;
            if (now-noPageSince_>=kPageGoneMs) { dash_.pageHidden(); dashVisible_=false; noPageSince_=0; }
        }
        if (visibleMask_ & focusMask_) {
            noFocusSince_=0;
            if (focusIn) dash_.focusBack();   // back after PDC / another screen; nothing on a plain page switch
            dashFocused_=true;
        } else if (dashFocused_ && visibleMask_) {
            if (!noFocusSince_) noFocusSince_=now;
            if (now-noFocusSince_>=kFocusGoneMs) { dash_.focus(false); dashFocused_=false; noFocusSince_=0; }
        }
    }
    // Everything the program draws, for the page on screen (sent with every "show").
    void dashValues() {
        const unsigned page=lastPage_;
        static const char* const flap[]={"Disabled (car)","Force open","Force closed","Opens with revs"};
        const unsigned choice=revs_ ? 3u : flapMode_;
        char line[64];
        for (unsigned i=0;i<5;++i) dash_.image(kFsBgModel0+i,100u+i==page ? kFsBgImage0+i : kFsBlank);
        for (unsigned k=0;k<kFsPlaces;++k) {
            const bool here=kFsPlacePage[k]==page;
            unsigned picture=kFsBlank;
            if (here) picture=k==kFsWheelPlace ? kFsWheelImage
                             : k==kFsRevsPlace ? kFsRevsImage+(revs_ ? 1u : 0u)
                             : kFsTileImage0+k+(k>=9u && choice==k-9u ? 3u : 0u);   // exhaust: the Active tile
            dash_.image(kFsTileModel0+k,picture);
            dash_.image(kFsRingModel0+k,here && k==knob_ ? kFsRingImage[k] : kFsBlank);
        }
        for (unsigned m=kFirstText;m<=kLastText;++m)
            if (pageOf(m)) dash_.text(m,pageOf(m)==page ? wanted_[m-kFirstText] : "");
        if (page==100u) {
            if (!codesEverRead_) snprintf(line,sizeof line,"%s","not read yet");
            else snprintf(line,sizeof line,codeCount_==1u ? "%u code" : "%u codes",codeCount_);
            dash_.text(600u,line);
            if (millivolts_>=0) snprintf(line,sizeof line,"%d.%02d V",millivolts_/1000,(millivolts_%1000)/10);
            else snprintf(line,sizeof line,"%s","not read yet");
            dash_.text(601u,line);
            dash_.text(602u,flap[choice<4u ? choice : 0u]);
        } else {
            dash_.text(600u,""); dash_.text(601u,""); dash_.text(602u,"");
        }
        if (page==103u && millivolts_>=0) {
            snprintf(line,sizeof line,"%d.%02d",millivolts_/1000,(millivolts_%1000)/10);
            dash_.text(610u,line);
            dash_.text(611u,"volts");
        } else {
            dash_.text(610u,page==103u ? "--" : "");
            dash_.text(611u,page!=103u ? "" : !strcmp(wanted_[71u-kFirstText],"Reading...") ? "Reading..." : "not read yet");
        }
    }
    // The knob landed on tile place K (that button's selectAction): the ring moves there at once (a datagram).
    template <unsigned K> bool onKnob(const bmw::Parcel&) {
        char event[40];
        snprintf(event,sizeof event,"knob_select=%u page=%u%s",K,lastPage_,kFsPlacePage[K]==lastPage_ ? "" : " ignored");
        trace_event("MCodes",event);
        // A previewed page's buttons report the knob too (car trace 2026-11-27 19:54: knob_select=3 / 8 / 9 while
        // the menu was on screen): only the page on screen moves the ring.
        if (kFsPlacePage[K]!=lastPage_) return true;
        knob_=K;
        pageKnob_[lastPage_-100u]=K;
        if (dash_.available()) { dashValues(); dash_.refresh(); }
        return true;
    }
    // Car data for full-screen's step-aside rules (as MTemps; registered from a tick, not onInit()).
    bool onGear(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value,t,sizeof t); dash_.onGear(t); return true; }
    bool onPdc(const bmw::BasicString<unsigned short>& value) { char t[160]; dash_narrow(value,t,sizeof t); dash_.onPdc(t); return true; }
    bool onContext(const bmw::BasicString<unsigned short>& value) { char t[300]; dash_narrow(value,t,sizeof t); dash_.onContext(t); return true; }
    void registerCarData() {
        typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
        Cds d;
        d.m_obj=this;
        bmw::BasicString<char> gear("driving.gear");
        d.m_exec=&Cds::execImpl<MCodes,&MCodes::onGear>;
        cds_subscribe(this, "MCodes", gear, d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MCodes,&MCodes::onPdc>;
        cds_subscribe(this, "MCodes", pdc, d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MCodes,&MCodes::onContext>;
        cds_subscribe(this, "MCodes", context, d);
        cdsRegistered_=true;
        trace_event("MCodes","cds_registered gear pdc graphicalContext");
    }

    // The app's preview in the iDrive list (state 106): the full-screen program starts hidden while the knob rests
    // on the app, so opening it only has to show the picture (2026-12-15, src/dash_ctl.h preview()).
    bool previewVisibility(const bmw::Parcel& event) {
        HmiTraceCall scope("MCodes","preview",this,0);
        bool shown;
        if (!event.readBool(shown)) return true;
        trace_event("MCodes",shown ? "preview_shown" : "preview_hidden");
        dash_.preview(shown);
        if (dash_.available()) ensureTick(kDashTickMs);
        return true;
    }
    void ensureTick(unsigned delay=kTickMs) {
        if (tickRunning_) return;
        tickRunning_=true;
        bmw::Parcel data;
        data.writeUInt32(kTick);
        data.writeUInt32(generation_);
        post(bmw::Message(0x40000003u,data),delay);
    }
    void quiet(unsigned ms=kQuietMs) { quietUntil_=hmi_defer_until(quietUntil_,nowMs(),ms); }

    // ---- worker ----
    void reap() { reap_worker(child_); }
    void stopWorker() {
        ++generation_;
        tickRunning_=false;
        if (pipe_>=0) { close(pipe_); pipe_=-1; }
        reap();
        if (child_>0) kill(child_,SIGTERM);
        job_=kNone;
    }
    bool busy() { reap(); return pipe_>=0 || child_>0; }
    bool startWorker(Job job, const char* option, const char* value) {
        if (busy()) return false;
        char host[16];
        if (!installed_gateway(kWorker,host)) return false;
        int channel[2];
        if (pipe(channel)<0) return false;
        const char* args[]={kWorker,"--host",host,option,value,0};
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            child_=trace_launch("MCodes",this,args,channel[1]);
        close(channel[1]);
        if (child_<0) { close(channel[0]); return false; }
        pipe_=channel[0];
        used_=0;
        resultsOverflow_=false;
        job_=job;
        ensureTick();
        return true;
    }
    void readPipe() {
        if (pipe_<0) return;
        for (unsigned chunk=0;chunk<8;++chunk) {
            char scratch[512];
            const bool room=used_<sizeof out_-1;
            ssize_t n=room ? read(pipe_,out_+used_,sizeof out_-1-used_) : read(pipe_,scratch,sizeof scratch);
            if (n>0) { if (room) used_+=static_cast<size_t>(n); else resultsOverflow_=true; continue; }
            if (n==0 || (errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK)) {
                close(pipe_);
                pipe_=-1;
                out_[used_]=0;
                finish();
                job_=kNone;
            }
            return;
        }
    }

    // ---- results -> text ----
    static const char* statusWord(const Code& c) {
        // Status bit 0: failing now; bit 2: pending.
        return c.info ? "Info" : (c.status&0x01u) ? "Active" : (c.status&0x04u) ? "Pending" : "Stored";
    }
    static void moduleLabel(unsigned addr, char (&out)[24]) {
        const char* name=moduleName(addr);
        if (name) snprintf(out,sizeof out,"%s (%02X)",name,addr);
        else snprintf(out,sizeof out,"Module %02X",addr);
    }
    // Only the DME has a description table; its titles name the DME themselves.
    static void describe(const Code& c, char (&out)[kTextSize]) {
        const char* description=dmeDescription(c.dtc);
        // A V8's second engine computer (issue 40) uses the same titles; say which one it is.
        if (description && c.addr==0x13u && !strncmp(description,"DME: ",5)) {
            snprintf(out,sizeof out,"DME 2: %s",description+5);
            return;
        }
        if (description) { snprintf(out,sizeof out,"%s",description); return; }
        if (c.addr==0x12u) { snprintf(out,sizeof out,"DME: Description unavailable"); return; }
        char name[24];
        moduleLabel(c.addr,name);
        snprintf(out,sizeof out,"%s: no description available",name);
    }
    // The page's rows are the codes, then the notes.
    unsigned rowCount() const { return codeCount_+noteCount_; }
    void describeRow(unsigned i, char (&out)[kTextSize]) const {
        if (i<codeCount_) describe(codes_[i],out);
        else snprintf(out,sizeof out,"%s",notes_[i-codeCount_].text);
    }
    // Rows naming the modules that had no codes ("OK"), or that gave no reading.
    void addNotes(const char* label, const char* prefix, bool answered) {
        Note* row=0;
        for (unsigned i=0;i<moduleCount_;++i) {
            if (modules_[i].answered!=answered || (answered && modules_[i].faults>0)) continue;
            char name[24];
            moduleLabel(modules_[i].addr,name);
            if (row && strlen(row->text)+2u+strlen(name)>kNoteChars) row=0;
            if (!row) {
                if (noteCount_==kMaxNotes) return;
                row=&notes_[noteCount_++];
                row->label=label;
                snprintf(row->text,sizeof row->text,"%s%s",prefix,name);
                continue;
            }
            const size_t used=strlen(row->text);
            snprintf(row->text+used,sizeof row->text-used,", %s",name);
        }
    }
    // Word-wraps text into at most `max` lines of at most kWrapChars characters (a word longer than a
    // line is split). If it does not fit, the last line ends in "...". Returns the number of lines;
    // with lines==0 it only counts.
    static unsigned wrap(const char* text, char (*lines)[kTextSize], unsigned max) {
        unsigned n=0;
        const char* p=text;
        while (n<max) {
            while (*p==' ') ++p;
            if (!*p) break;
            size_t take=strlen(p);
            if (take>kWrapChars) {
                take=kWrapChars;
                while (take>0 && p[take]!=' ') --take;
                if (!take) take=kWrapChars;
            }
            const char* rest=p+take;
            while (*rest==' ') ++rest;
            const bool cut=n+1==max && *rest;
            if (lines) {
                size_t keep=take;
                if (cut && keep>kWrapChars-3u) {
                    keep=kWrapChars-3u;
                    while (keep>0 && p[keep]!=' ') --keep;
                    if (!keep) keep=kWrapChars-3u;
                }
                while (keep>0 && p[keep-1]==' ') --keep;
                snprintf(lines[n],kTextSize,"%.*s%s",static_cast<int>(keep),p,cut ? "..." : "");
            }
            ++n;
            p=rest;
        }
        return n;
    }
    // Lines fault i takes on the page: its description's, but at least two (code, then status).
    unsigned linesFor(unsigned i) const {
        char description[kTextSize];
        describeRow(i,description);
        const unsigned n=wrap(description,0,kFaultLines);
        return n<2u ? 2u : n;
    }
    // Pages hold whole faults only, packed in order; so a page holds two to three typical faults.
    unsigned pageCount() const {
        unsigned pages=1, line=0;
        for (unsigned i=0;i<rowCount();++i) {
            const unsigned used=linesFor(i);
            if (line+used>kFaultLines) { ++pages; line=0; }
            line+=used;
        }
        return pages;
    }
    unsigned pageStart(unsigned page) const {
        unsigned current=0, line=0;
        for (unsigned i=0;i<rowCount();++i) {
            const unsigned used=linesFor(i);
            if (line+used>kFaultLines) { ++current; line=0; }
            if (current==page && line==0) return i;
            line+=used;
        }
        return rowCount();
    }
    void clearFaultLines(unsigned from=0) {
        for (unsigned line=from;line<kFaultLines;++line) { text(kLeftColumn+line,""); text(kRightColumn+line,""); }
    }
    // The Fault Codes page: a header line, then each fault as its code and status on the left and its
    // description word-wrapped on the right (see kFaultLines). The page number joins the header once
    // there is more than one page; Next page wraps round.
    void showFaultPage(const char* problem=0) {
        char buf[kTextSize];
        const unsigned pages=pageCount();
        codePage_%=pages;
        unsigned answered=0;
        for (unsigned i=0;i<moduleCount_;++i) if (modules_[i].answered) ++answered;
        // Kept short enough for the header's one line (~60 characters) in the worst case.
        char tail[48]="";
        if (pages>1) snprintf(tail,sizeof tail," (%u/%u)",codePage_+1,pages);
        const char* notes=!scanComplete_ && viaMost_ ? " - incomplete, via MOST" : !scanComplete_ ? " - incomplete"
                          : viaMost_ ? " - via MOST" : "";
        if (problem) snprintf(buf,sizeof buf,"%s",problem);
        else if (!codesEverRead_) snprintf(buf,sizeof buf,"Select Read Fault Codes");
        else if (allModules_) {
            if (!answered) snprintf(buf,sizeof buf,"No module answered%s",viaMost_ ? " (via MOST)" : "");
            else {
                char found[16]="No";
                if (codeCount_) snprintf(found,sizeof found,"%u",codeCount_);
                snprintf(buf,sizeof buf,"%s code%s, %u/%u modules%s%s",found,codeCount_==1u ? "" : "s",
                         answered,moduleCount_,tail,notes);
            }
        }
        else if (!answered) snprintf(buf,sizeof buf,"The engine (DME) did not answer%s",viaMost_ ? " (via MOST)" : "");
        else if (!codeCount_) snprintf(buf,sizeof buf,"No engine fault codes%s",notes);
        else
            snprintf(buf,sizeof buf,"%u engine fault code%s%s%s",codeCount_,codeCount_==1u ? "" : "s",tail,notes);
        text(kHeader,buf);
        unsigned line=0;
        for (unsigned i=problem ? rowCount() : pageStart(codePage_);i<rowCount();++i) {
            const bool code=i<codeCount_;
            char description[kTextSize];
            describeRow(i,description);
            char wrapped[kFaultLines][kTextSize];
            const unsigned n=wrap(description,wrapped,kFaultLines);
            const unsigned used=n<2u ? 2u : n;
            if (line+used>kFaultLines) break;
            for (unsigned k=0;k<used;++k) {
                text(kLeftColumn+line+k,k==0 ? (code ? codes_[i].dtc : notes_[i-codeCount_].label) :
                                        k==1 && code ? statusWord(codes_[i]) : "");
                text(kRightColumn+line+k,k<n ? wrapped[k] : "");
            }
            line+=used;
        }
        clearFaultLines(line);
    }
    void showBattery() {
        char buf[kTextSize];
        if (millivolts_<0) text(71u,"Battery voltage: not read");
        else {
            snprintf(buf,sizeof buf,"Battery voltage: %d.%02d V",millivolts_/1000,(millivolts_%1000)/10);
            text(71u,buf);
        }
        text(72u,"Service intervals: coming soon");
        text(73u,"Car's replies saved for checking");
    }
    void showFlap(const char* status) {
        static const char* const resting[]={"Car controls the flap","Flap forced open","Flap forced closed"};
        static const char* const withRevs[]={"The car controls the flap. Opens at 2,800 rpm.",
                                             "Flap open. Closes below 2,300 rpm.","Flap closed. Opens at 2,800 rpm."};
        text(77u,status ? status : (revs_ ? withRevs : resting)[flapMode_]);
    }

    void finish() {
        char* line=out_;
        const char* problem=0;
        bool incomplete=resultsOverflow_;
        bool gatewayList=false;
        unsigned reportedVerified=0;
        bool sawDone=false;
        const bool codesJob=job_==kScan || job_==kScanAll || job_==kClear;
        if (codesJob) { moduleCount_=0; codeCount_=0; noteCount_=0; codePage_=0; expectedModules_=0; viaMost_=false; allModules_=job_==kScanAll; }
        char flapResult[8]="", flapType=0;
        unsigned nrc=0;
        while (line && *line) {
            char* next=strchr(line,'\n');
            if (next) *next++=0;
            unsigned addr=0, status=0;
            int a=0, b=0;
            long km=-1;
            char dtc[8]="";
            if (line[0]=='M' && sscanf(line+1,"%x %d %d",&addr,&a,&b)==3 && moduleCount_<kMaxModules && addr<=255 && a>=0 && b>=-1) {
                Module& m=modules_[moduleCount_++];
                m.addr=addr; m.faults=a; m.info=b; m.answered=true;
            } else if (line[0]=='X' && sscanf(line+1,"%x",&addr)==1 && moduleCount_<kMaxModules) {
                Module& m=modules_[moduleCount_++];
                m.addr=addr; m.faults=m.info=0; m.answered=false;
            } else if ((line[0]=='F' || line[0]=='I') && codeCount_<kMaxCodes &&
                       sscanf(line+1,"%x %6s %x %ld",&addr,dtc,&status,&km)>=3 &&
                       (addr==0x12u || addr==0x13u || (job_==kScanAll && addr<=255u))) {
                // Engine (DME 0x12/0x13) codes only (the owner's choice, 2026-11-18), except for "Read all modules".
                Code& c=codes_[codeCount_++];
                c.addr=addr; c.status=status; c.km=line[0]=='F' ? km : -1; c.info=line[0]=='I';
                snprintf(c.dtc,sizeof c.dtc,"%s",dtc);
            } else if (line[0]=='V' && sscanf(line+1,"%d",&a)==1) {
                millivolts_=a;
            } else if (line[0]=='P') {
                sscanf(line+1," %c %7s %x",&flapType,flapResult,&nrc);
            } else if (line[0]=='E' && line[1]==' ') {
                problem=line+2;
            } else if (line[0]=='R' && sscanf(line+1,"%d %d %x",&a,&b,&addr)==3 && a>0 && a<=64 && b>=0 && b<=a) {
                expectedModules_=static_cast<unsigned>(a);
                reportedVerified=static_cast<unsigned>(b);
                gatewayList=addr!=0;
            } else if (line[0]=='T' && line[1]==0) {
                incomplete=true;
            } else if (!strcmp(line,"N MOST")) {
                if (codesJob) viaMost_=true;
            } else if (!strcmp(line,"DONE")) {
                sawDone=true;
            }
            line=next;
        }
        // The worker dying before it could print DONE at all (killed,
        // crashed, connection dropped outright) is just as unverified as a
        // deadline cutting it short - its partial output must not be able
        // to pass as a clean, complete result either.
        if (!sawDone) incomplete=true;
        if (codesJob) {
            unsigned answered=0,unknownInfo=0;
            for (unsigned i=0;i<moduleCount_;++i) {
                if (modules_[i].answered) ++answered;
                if (modules_[i].answered && modules_[i].info<0) ++unknownInfo;
            }
            // All modules: a silent one is listed as not read; the pass is complete once every module was asked.
            if (allModules_) incomplete=incomplete || !expectedModules_ || moduleCount_!=expectedModules_ || reportedVerified!=answered;
            else incomplete=incomplete || !gatewayList || !expectedModules_ || answered!=expectedModules_ || reportedVerified!=expectedModules_;
            if (allModules_ && !problem) {
                addNotes("OK","",true);
                addNotes("Not read",gatewayList ? "" : "Not fitted or no answer: ",false);
            }
            scanComplete_=!incomplete && !problem;
            codesEverRead_=true;
            showFaultPage(problem);
            char buf[kTextSize];
            if (problem && job_==kClear) text(70u,problem);
            if (job_==kClear) {
                unsigned left=0, answered=0;
                for (unsigned i=0;i<moduleCount_;++i) {
                    left+=static_cast<unsigned>(modules_[i].faults);
                    if (modules_[i].info>0) left+=static_cast<unsigned>(modules_[i].info);
                    if (modules_[i].answered) ++answered;
                }
                if (problem) {
                    // The problem is already shown.
                } else if (!answered) {
                    // None of them actually answered - a silent "all
                    // unreachable" is not a confirmed-clean result either,
                    // even though the loop itself ran to completion.
                    text(70u,"The engine (DME) did not answer. Try again.");
                } else if (incomplete) {
                    // Not every module was re-checked, so "no codes left" is
                    // not established even when left==0 among the ones that
                    // were - this is the one thing never to say here lightly.
                    snprintf(buf,sizeof buf,"Stopped early: %u came back so far",left);
                    text(70u,buf);
                } else if (!left) {
                    // Info memory (22 20 00) is captured in the trace but never decoded,
                    // so it can't be called clean - say so plainly rather than "not verified".
                    text(70u,unknownInfo ? "Fault codes cleared (info memory not checked)" : "Verified: no codes remain.");
                } else {
                    snprintf(buf,sizeof buf,"Done: %u code%s came back",left,left==1 ? "" : "s");
                    text(70u,buf);
                }
            }
        } else if (job_==kBattery) {
            showBattery();
            if (problem) text(71u,problem);
        } else if (job_==kFlap) {
            char buf[kTextSize];
            if (problem) {
                showFlap(problem);
                // A worker-level error (spawn/pipe failure, etc.) is just as
                // unconfirmed as an NRC or no-answer below - if this was a
                // release attempt, tick() must still keep retrying, paced
                // the same way, not spin with no backoff at all.
                if (releaseFlapPending_) releaseRetryAt_=nowMs()+kReleaseRetryMs;
                resendAt_=flapMode_ ? nowMs()+kFlapRetryMs : 0;
                revsRetryAt_=nowMs()+(jobArg_ ? kRevsRetryMs : kFlapRetryMs);
            }
            else if (sawDone && !resultsOverflow_ && (flapType=='E' || flapType=='P') && !strcmp(flapResult,"OK")) {
                flapMode_=jobArg_;
                resendAt_=flapMode_ ? nowMs()+flapResendMs_ : 0;
                revsRetryAt_=0;
                showFlap(0);
                // Confirmed, not just attempted: this is the only place that
                // may clear releaseFlapPending_. Whatever got it to Disabled -
                // our own retry or the user choosing it directly - the
                // override is genuinely gone now.
                if (jobArg_==0u) releaseFlapPending_=false;
            } else {
                // Not confirmed: if this was a release attempt, tick() must
                // keep retrying, paced by releaseRetryAt_ below.
                if (releaseFlapPending_) releaseRetryAt_=nowMs()+kReleaseRetryMs;
                // Still forced as before (a failed re-send or switch): keep re-sending.
                resendAt_=flapMode_ ? nowMs()+kFlapRetryMs : 0;
                revsRetryAt_=nowMs()+(jobArg_ && strcmp(flapResult,"NRC") ? kRevsRetryMs : kFlapRetryMs);
                if (flapType=='-' && revs_) setRevs(false);
                if (flapType=='-') showFlap("No flap control on this car");
                else if (!strcmp(flapResult,"NRC")) {
                    snprintf(buf,sizeof buf,"Refused by the DME (%02X)",nrc);
                    showFlap(buf);
                } else showFlap("No answer from the DME");
            }
        }
    }

    // ---- events (record only; tick() writes) ----
    // arg becomes jobArg_, but only once busy() has already said no other
    // job is running - never before. Setting it any earlier (as selectFlap()
    // used to, before calling this) let a second button press overwrite the
    // first job's own argument while that first job was still in flight, so
    // finish() would record the second press's mode as the result of the
    // first job's (different) command.
    void begin(Job job, const char* option, const char* value, unsigned statusModel, const char* running, unsigned arg=0) {
        quiet();
        if (busy()) { text(statusModel,"Busy. Try again in a moment."); return; }
        jobArg_=arg;
        if (job==kScan || job==kScanAll || job==kClear) {
            // Clear the old list right away rather than only once finish()
            // runs - a fresh scan/clear was just requested, so the previous
            // results must not keep sitting on screen while it runs, or
            // linger looking current if starting it fails outright below.
            moduleCount_=0; codeCount_=0; noteCount_=0; codePage_=0; expectedModules_=0; scanComplete_=false; viaMost_=false;
            allModules_=job==kScanAll;
            // The Fault Codes page's own header too: a clear runs from the
            // confirmation page, but its result lands on this page.
            text(kHeader,job==kClear ? "Clearing engine codes, then reading again..." : running);
            clearFaultLines();
        }
        if (!startWorker(job,option,value)) { text(statusModel,"Could not start. Reinstall?"); return; }
        text(statusModel,running);
    }
    bool readCodes(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","readCodes",this,0);
        trace_event("MCodes", "read_codes_button");
        begin(kScan,"--scan",0,kHeader,"Reading the engine (DME), please wait...");
        return true;
    }
    bool readAllCodes(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","readAllCodes",this,0);
        trace_event("MCodes", "read_all_codes_button");
        begin(kScanAll,"--scan-all",0,kHeader,"Reading all modules, up to 2 minutes...");
        return true;
    }
    bool clearCodes(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","clearCodes",this,0);
        trace_event("MCodes", "clear_codes_button");
        begin(kClear,"--clear",0,70u,"Clearing, then reading again...");
        return true;
    }
    bool readBattery(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","readBattery",this,0);
        trace_event("MCodes", "read_battery_button");
        begin(kBattery,"--battery",0,71u,"Reading...");
        return true;
    }
    // Next page (button on the page, and OPTION) / Previous page (OPTION). Wraps round; does
    // nothing while a read is running (its rows are being replaced) or when
    // everything already fits on one page - the header then shows no page
    // number, so there is nothing to turn to.
    template <int Step> bool turnPage(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","turnPage",this,0);
        trace_event("MCodes", Step>0 ? "page_next_button" : "page_prev_button");
        quiet();
        const unsigned pages=pageCount();
        if (busy() || pages<2) return true;
        codePage_=(codePage_+(Step>0 ? 1u : pages-1u))%pages;
        showFaultPage();
        return true;
    }
    template <bool Release> bool setFlapRestart(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","setFlapRestart",this,0);
        quiet();
        if (!saveFlapRestart(Release)) {
            trace_event("MCodes","flap_restart_save_failed");
            showFlap("Could not save flap restart preference");
            return false;
        }
        trace_event("MCodes",Release ? "flap_restart=release" : "flap_restart=keep");
        showFlap(Release ? "After iDrive restart: release to car" : "After iDrive restart: restore forced flap");
        return true;
    }
    template <unsigned Mode> bool selectFlap(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","selectFlap",this,0);
        char trace_name[24];
        snprintf(trace_name,sizeof trace_name,"flap_button=%u",Mode);
        trace_event("MCodes", trace_name);
        chooseFlap(Mode);
        return true;
    }
    // The flap tiles and the wheel button: one set of rules.
    void chooseFlap(unsigned mode) {
        static const char* const values[]={"0","1","2"};
        if (mode!=0u && mhdForces()) {
            quiet();
            showFlap("MHDLive is forcing the exhaust");
            return;
        }
        if (revs_ && (mode==0u || !busy())) setRevs(false);   // busy: the press is refused below, nothing changes
        if (mode==0u && busy()) {
            // Disabled pressed while another flap job is still in flight:
            // begin()'s own busy-check would just show "Busy" and discard
            // this press outright, losing the user's intent to release.
            // Queue it instead so tick()'s retry logic picks it up as soon
            // as the current job finishes.
            quiet();
            releaseFlapPending_=true;
            ensureTick();
            showFlap("Will release once the current job finishes");
            return;
        }
        begin(kFlap,"--flap",values[mode],77u,"Sending...",mode);
    }

    static bool mhdForces() {
        const unsigned mhd=loadDigit(kMhdExhaustFile,3u);
        return mhd==2u || mhd==3u;
    }

    // ---- "Opens with revs" ----
    void setRevs(bool on) {
        revs_=on;
        rpm_=0;
        rpmLowAt_=0;
        revsRetryAt_=0;
        rpmAt_=nowMs();   // kRevsStaleMs for the first engine speed to arrive
        const int fd=open(kRevsFile,O_WRONLY|O_CREAT|O_TRUNC,0644);
        const bool written=fd>=0 && (!on || ::write(fd,"1\n",2)==2);
        const bool closed=fd>=0 && close(fd)==0;
        if (!written || !closed) trace_event("MCodes","flap_revs_save_failed");
        if (page_==104u) text(78u,kMhdNote);
    }
    bool selectRevs(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","selectRevs",this,0);
        trace_event("MCodes","flap_button=revs");
        quiet();
        if (mhdForces()) { showFlap("MHDLive is forcing the exhaust"); return true; }
        if (!revs_) setRevs(true);
        if (!busy()) showFlap(0);
        ensureTick();
        return true;
    }
    // iDrive's car-data feed, {"RPMSpeed":780}. The name and shape come from the head unit's own files; not seen on a car.
    bool onRpm(const bmw::BasicString<unsigned short>& value) {
        if (!revs_) return true;
        char t[160];
        dash_narrow(value,t,sizeof t);
        const char* p=strstr(t,"\"RPMSpeed\"");
        p=p ? strchr(p,':') : 0;
        const int rpm=p ? atoi(p+1) : 0;
        const uint64_t now=nowMs();
        if (!rpm_) { char event[200]; snprintf(event,sizeof event,"cds engine.RPMSpeed='%s'",t); trace_event("MCodes",event); }
        if (rpm<400 || rpm>10000) return true;
        if (now-rpmAt_>=kRevsStaleMs || rpm>=kRevsClose) rpmLowAt_=0;
        if (rpm<kRevsClose && !rpmLowAt_) rpmLowAt_=now;
        rpm_=rpm;
        rpmAt_=now;
        return true;
    }
    void revsTick(uint64_t now) {
        if (!revsListening_) {
            typedef bmw::Delegate<bool,const bmw::BasicString<unsigned short>&> Cds;
            Cds d;
            d.m_obj=this;
            d.m_exec=&Cds::execImpl<MCodes,&MCodes::onRpm>;
            bmw::BasicString<char> name("engine.RPMSpeed");
            cds_subscribe(this, "MCodes", name, d);
            revsListening_=true;
        }
        const bool live=now-rpmAt_<kRevsStaleMs;
        if (page_==104u) {
            char line[kTextSize];
            if (live && rpm_) snprintf(line,sizeof line,"Engine speed: %d rpm",(rpm_+50)/100*100);
            else snprintf(line,sizeof line,"%s","No engine speed from the car");
            text(78u,line);
        }
        static const char* const values[]={"0","1","2"};
        unsigned want=flapMode_;
        if (!live) want=0u;
        else if (rpm_>=kRevsOpen) want=1u;
        else if (rpmLowAt_ && now-rpmLowAt_>=kRevsCloseMs) want=2u;
        if (want==flapMode_ || busy() || releaseFlapPending_ || now<revsRetryAt_) return;
        revsRetryAt_=now+(want ? kRevsRetryMs : kFlapRetryMs);   // finish() sets it by the answer
        if (want && mhdForces()) return;
        char event[48];
        snprintf(event,sizeof event,"flap_revs rpm=%d flap=%u",live ? rpm_ : 0,want);
        trace_event("MCodes",event);
        jobArg_=want;
        (void)startWorker(kFlap,"--flap",values[want]);
    }

    // ---- the steering-wheel button ----
    void wheelText() {
        static const char* const t[]={"Off. Press to choose a steering-wheel button.",
                                      "Hold the steering-wheel button for 2 s now.",
                                      "On. Hold the button 1.5 s to open or close the flap."};
        text(79u,t[wheelState_<3u ? wheelState_ : 0u]);
    }
    void saveWheel(const char* key) {
        const int fd=open(kWheelFile,O_WRONLY|O_CREAT|O_TRUNC,0644);
        if (fd<0) return;
        char line[48];
        const int n=*key ? snprintf(line,sizeof line,"%s\n",key) : 0;
        if (n>0 && ::write(fd,line,static_cast<size_t>(n))<0) {}
        close(fd);
    }
    bool loadWheel() {
        wheelKey_[0]=0;
        const int fd=open(kWheelFile,O_RDONLY);
        if (fd<0) return false;
        const ssize_t n=read(fd,wheelKey_,sizeof wheelKey_-1);
        close(fd);
        wheelKey_[n>0 ? n : 0]=0;
        wheelKey_[strcspn(wheelKey_,"\r\n")]=0;
        return wheelKey_[0]!=0;
    }
    void stopWheel() {
        if (wheelPipe_>=0) { close(wheelPipe_); wheelPipe_=-1; }
        reap_worker(wheelChild_);
        if (wheelChild_>0) kill(wheelChild_,SIGTERM);
    }
    bool startWheel(const char* option, const char* value) {
        reap_worker(wheelChild_);
        if (wheelPipe_>=0 || wheelChild_>0) return false;
        int channel[2];
        if (pipe(channel)<0) return false;
        const char* args[]={kWorker,option,value,0};
        if (fcntl(channel[0],F_SETFL,O_NONBLOCK)>=0 &&
            fcntl(channel[0],F_SETFD,FD_CLOEXEC)>=0 && fcntl(channel[1],F_SETFD,FD_CLOEXEC)>=0)
            wheelChild_=trace_launch("MCodes",this,args,channel[1]);
        close(channel[1]);
        if (wheelChild_<0) { close(channel[0]); return false; }
        wheelPipe_=channel[0];
        wheelUsed_=0;
        ensureTick();
        return true;
    }
    void wheelLine(const char* line) {
        if (wheelState_==1u && !strncmp(line,"LEARNED ",8)) {
            snprintf(wheelKey_,sizeof wheelKey_,"%s",line+8);
            saveWheel(wheelKey_);
            wheelState_=2u;
            wheelStartAt_=nowMs();
            wheelText();
            ensureTick();
        } else if (wheelState_==2u && !strcmp(line,"HOLD")) {
            trace_event("MCodes","wheel_hold");
            chooseFlap(flapMode_ || revs_ ? 0u : 1u);
        }
    }
    // The listener's pipe closed: a learner that heard nothing, or a listener to start again after a pause.
    void wheelExit() {
        if (wheelState_==1u) { wheelState_=0; text(79u,"No button heard. Press to try again."); }
        else if (wheelState_==2u && !wheelStartAt_) wheelStartAt_=nowMs()+kWheelRestartMs;
    }
    void readWheel() {
        for (unsigned chunk=0;chunk<8 && wheelPipe_>=0;++chunk) {
            if (wheelUsed_>=sizeof wheelOut_-1) wheelUsed_=0;   // a line longer than the buffer: dropped
            const ssize_t n=read(wheelPipe_,wheelOut_+wheelUsed_,sizeof wheelOut_-1-wheelUsed_);
            if (n>0) {
                wheelUsed_+=static_cast<size_t>(n);
                wheelOut_[wheelUsed_]=0;
                char* line=wheelOut_;
                for (char* end;(end=strchr(line,'\n'))!=0;line=end+1) { *end=0; wheelLine(line); }
                wheelUsed_=strlen(line);
                memmove(wheelOut_,line,wheelUsed_+1);
                continue;
            }
            if (n==0 || (errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK)) {
                close(wheelPipe_);
                wheelPipe_=-1;
                wheelExit();
            }
            return;
        }
    }
    // The "Wheel button" tile: off -> learning; learning or on -> off (the button forgotten, a forced flap handed back).
    bool toggleWheel(const bmw::Parcel&) {
        HmiTraceCall callback_scope("MCodes","toggleWheel",this,0);
        trace_event("MCodes","wheel_button");
        quiet();
        if (wheelState_==0u) {
            stopWheel();
            if (startWheel("--wheel-learn",0)) { wheelState_=1u; wheelText(); }
            else text(79u,"Could not start. Reinstall?");
            return true;
        }
        const bool wasOn=wheelState_==2u;
        wheelState_=0;
        wheelStartAt_=0;
        stopWheel();
        wheelText();
        if (wasOn) {
            wheelKey_[0]=0;
            saveWheel("");
            if (flapMode_ && !revs_) chooseFlap(0u);   // "Opens with revs" was chosen on the page: it stays
        }
        return true;
    }
    template <unsigned Page> bool pageVisibility(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MCodes","pageVisibility",this,0);
        bool visible;
        if (!event.readBool(visible)) return true;
        char trace_name[24];
        snprintf(trace_name,sizeof trace_name,"page%u_%s",Page,visible?"shown":"hidden");
        trace_event("MCodes", trace_name);
        if (visible) visibleMask_|=1u<<(Page-100u); else visibleMask_&=~(1u<<(Page-100u));
        // Car 2026-11-27 19:2x (owner: "opens directly into the engine code reader, keeps pressing stuff"): a page can
        // be SHOWN without being opened - iDrive renders a menu tile's target page as a preview while the knob rests
        // on it. Opening a page is "shown" then "focus in" (every app's trace: page_shown, focus_in).
        // So the full-screen picture, the knob ring and the battery read now follow the focus, not "shown".
        if (visible) openedMask_|=1u<<(Page-100u); else openedMask_&=~(1u<<(Page-100u));
        if (visible) {
            page_=Page;
            focused_=true;
            quiet(kSettleMs);
            if (Page==101u && !codesEverRead_ && !busy()) text(kHeader,"Select Read Fault Codes");
            if (Page==102u) {
                text(74u,"Clears the engine (DME) fault memory only");
                text(75u,"Car parked, ignition on, engine off");
                if (!busy()) text(70u,"Select Confirm to clear");
            }
            // (the battery is read once the page has the focus: pageFocus())
            if (Page==104u) { text(78u,kMhdNote); if (!busy()) showFlap(0); }
            ensureTick(0u);   // opened: the full-screen program starts on the next turn, not a poll later (2026-12-13)
        } else {
            if (page_==Page) page_=0;
        }
        dashPages(nowMs(),visible);
        return true;
    }
    template <unsigned Page> bool pageFocus(const bmw::Parcel& event) {
        HmiTraceCall callback_scope("MCodes","pageFocus",this,0);
        bool focused;
        if (!event.readBool(focused)) return true;
        if (focused) focusMask_|=1u<<(Page-100u); else focusMask_&=~(1u<<(Page-100u));
        if (focused) {
            lastPage_=Page;
            dash_.pageSwitched();   // the context change that follows is this page, not another screen
            knob_=pageKnob_[Page-100u];   // iDrive keeps each page's knob, also when it is opened again (car logs)
            if (openedMask_ & (1u<<(Page-100u))) {   // a real open
                openedMask_&=~(1u<<(Page-100u));
                if (Page==103u && millivolts_==-2) { batteryReadAt_=hmi_defer_until(batteryReadAt_,nowMs(),kSettleMs); ensureTick(); }
            }
            char event[48];
            snprintf(event,sizeof event,"fullscreen_page=%u knob=%u",Page,knob_);
            trace_event("MCodes",event);
        }
        dashPages(nowMs(),focused);
        if (focused) page_=Page;   // BACK to a page iDrive kept shown underneath sends only this
        if (page_!=Page) return true;
        char trace_name[24];
        snprintf(trace_name,sizeof trace_name,"page%u_%s",Page,focused?"focus_in":"focus_out");
        trace_event("MCodes", trace_name);
        focused_=focused;
        if (focused) { quiet(kSettleMs); ensureTick(); }
        return true;
    }

    // ---- the only place that writes to the screen ----
    void tick() {
        HmiTraceCall scope("MCodes","tick",this,generation_,!dash_.available());
        tickRunning_=true;
        readPipe();
        reap();
        const uint64_t now=nowMs();
        readWheel();
        if (wheelState_==2u && wheelPipe_<0 && wheelStartAt_ && now>=wheelStartAt_) {
            reap_worker(wheelChild_);
            if (wheelChild_<=0) {   // an old listener still exiting: next tick
                wheelStartAt_=0;
                if (!startWheel("--wheel",wheelKey_)) wheelStartAt_=now+kWheelRestartMs;
            }
        }
        if (batteryReadAt_ && now>=batteryReadAt_ && !busy()) {
            batteryReadAt_=0;
            if (startWorker(kBattery,"--battery",0)) text(71u,"Reading...");
        }
        // Hand the flap back the moment the gateway is free, however long that
        // takes - this is the actual release, not just the intent to release.
        // releaseFlapPending_ is only cleared by finish() confirming the
        // release actually succeeded (see finish()'s kFlap branch); launching
        // the worker here is just another attempt, paced by releaseRetryAt_
        // once one has already failed so a persistently unreachable gateway
        // does not spawn a new worker every tick.
        if (releaseFlapPending_ && !busy() && now>=releaseRetryAt_) {
            jobArg_=0;
            if (!startWorker(kFlap,"--flap","0")) releaseRetryAt_=now+kReleaseRetryMs;
        }
        if (revs_) revsTick(now);
        // Keep a forced flap forced, on or off its page: the same command again, no text change.
        if (resendAt_ && now>=resendAt_ && flapMode_ && !releaseFlapPending_ && !busy()) {
            jobArg_=flapMode_;
            resendAt_=now+(startWorker(kFlap,"--flap",flapMode_==1u ? "1" : "2") ? flapResendMs_ : kFlapRetryMs);
        }
        if (!cdsRegistered_ && dash_.available()) registerCarData();
        dashPages(now);
        if (dash_.available()) {   // full-screen: the pages are plain pictures, nothing is written to iDrive
            dashValues();
            dash_.tick();
        } else if (page_ && focused_ && now>=quietUntil_) {
            unsigned writes=0;
            if (page_==104u && flapShown_!=flapMode_) {
                flapShown_=flapMode_;
                trace_update(this,"MCodes",kFlapModel,bmw::ImageID(kFlapTiles+flapMode_));
                ++writes;
            }
            for (unsigned m=kFirstText;m<=kLastText && writes<kWritesPerTick;++m) {
                char* shown=shown_[m-kFirstText];
                const char* wanted=wanted_[m-kFirstText];
                if (pageOf(m)!=page_ || !strcmp(wanted,shown)) continue;
                snprintf(shown,sizeof shown_[0],"%s",wanted);
                trace_update(this,"MCodes",m,bmw::BasicString<char>(wanted));
                ++writes;
            }
        }
        // Next tick only after this one's writes are done.
        tickRunning_=false;
        if (dashVisible_ || dash_.wantsFastTick()) ensureTick(kDashTickMs);
        else if (busy() || batteryReadAt_ || releaseFlapPending_ || resendAt_ || revs_ || wheelPipe_>=0 || wheelStartAt_ ||
                 (page_ && screenPending())) ensureTick();
    }

public:
    MCodes(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
               bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),
          job_(kNone),jobArg_(0),moduleCount_(0),codeCount_(0),noteCount_(0),allModules_(false),codePage_(0),codesEverRead_(false),scanComplete_(false),resultsOverflow_(false),viaMost_(false),expectedModules_(0),millivolts_(-2),
          flapMode_(0),flapShown_(0),releaseFlapPending_(false),releaseRetryAt_(0),resendAt_(0),
          flapResendMs_(FLAP_RESEND_DEFAULT_S*1000u),
          wheelState_(0),wheelChild_(-1),wheelPipe_(-1),wheelUsed_(0),wheelStartAt_(0),
          revs_(false),revsListening_(false),rpm_(0),rpmAt_(0),rpmLowAt_(0),revsRetryAt_(0),
          page_(0),focused_(true),tickRunning_(false),quietUntil_(0),
          batteryReadAt_(0),cdsRegistered_(false),dashVisible_(false),dashFocused_(true),visibleMask_(0),
          focusMask_(0),openedMask_(0),lastPage_(100u),noPageSince_(0),noFocusSince_(0),knob_(0) {
        memset(wanted_,0,sizeof wanted_);
        memset(shown_,0,sizeof shown_);
        wheelOut_[0]=0;
        wheelKey_[0]=0;
        static const unsigned firstKnob[5]={0u,3u,7u,8u,9u};
        for (unsigned i=0;i<5;++i) pageKnob_[i]=firstKnob[i];
        out_[0]=0;
    }
    // The rescue watcher is stopped (joined) first: the HMI may unload this .so right after.
    virtual ~MCodes() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        dash_.shutdown();
        stopWorker(); stopWheel(); trace_stop();
    }
    virtual bool onFinalize() {
#ifdef HMI_RESCUE
        rescue_stop();
#endif
        page_=0;
        dash_.shutdown();
        // A forced flap stays forced when the app closes (issue 40): nothing is released here.
        stopWorker();
        child_=-1;
        stopWheel();
        wheelChild_=-1;
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        stopWorker();
        stopWheel();
        page_=0;
        focused_=true;
        batteryReadAt_=0;
        releaseRetryAt_=0;
        resendAt_=0;
        typedef bmw::Delegate<bool,const bmw::Parcel&> Action;
        Action action;
        action.m_obj=this;
        action.m_exec=&Action::execImpl<MCodes,&MCodes::readCodes>;
        addHandler(21u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::clearCodes>;
        addHandler(22u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::turnPage<1> >;
        addHandler(23u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::turnPage<-1> >;
        addHandler(24u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::readBattery>;
        addHandler(25u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::selectFlap<0> >;
        addHandler(26u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::selectFlap<1> >;
        addHandler(27u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::selectFlap<2> >;
        addHandler(28u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::readAllCodes>;
        addHandler(29u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::toggleWheel>;
        addHandler(34u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::selectRevs>;
        addHandler(35u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::setFlapRestart<false> >;
        addHandler(36u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::setFlapRestart<true> >;
        addHandler(37u,action);
        // Event 11 = page shown/hidden, event 1 = focus (lost while OPTION is open).
#define FC_PAGE(id) \
        action.m_exec=&Action::execImpl<MCodes,&MCodes::pageVisibility<id> >; addHandler(id,11u,action); \
        action.m_exec=&Action::execImpl<MCodes,&MCodes::pageFocus<id> >; addHandler(id,1u,action);
        FC_PAGE(100u) FC_PAGE(101u) FC_PAGE(102u) FC_PAGE(103u) FC_PAGE(104u)
#undef FC_PAGE
        action.m_exec=&Action::execImpl<MCodes,&MCodes::previewVisibility>; addHandler(106u,11u,action);
        // Full-screen knob: each tile button's selectAction (640 + its tile place).
#define FC_KNOB(k) action.m_exec=&Action::execImpl<MCodes,&MCodes::onKnob<k> >; addHandler(kFsSelect0+k,action);
        FC_KNOB(0) FC_KNOB(1) FC_KNOB(2) FC_KNOB(3) FC_KNOB(4) FC_KNOB(5) FC_KNOB(6) FC_KNOB(7) FC_KNOB(8) FC_KNOB(9)
        FC_KNOB(10) FC_KNOB(11) FC_KNOB(12) FC_KNOB(13)
#undef FC_KNOB
        {
            const bool fullscreen=dash_.init(this,kDash);
            trace_event("MCodes",fullscreen ? "build fullscreen=1" : "build fullscreen=0");
            if (fullscreen) ensureTick();   // car data subscriptions from the first tick
        }
        flapResendMs_=loadFlapSettings(kFlapResendFile).resend_s*1000u;
        const bool releaseOnStart=loadFlapSettings(kFlapRestartFile).release_on_start;
        flapMode_=loadDigit(kFlapModeFile,2u);
        // Leave MHDLive in control if it owns the flap; do not touch the saved forced mode in that case.
        if (mhdForces()) flapMode_=0;
        releaseFlapPending_=releaseOnStart && flapMode_!=0u;
        if (flapMode_) {
            if (!releaseFlapPending_) resendAt_=nowMs();
            ensureTick();
        }
        revs_=loadDigit(kRevsFile,1u)!=0u;
        rpm_=0;
        rpmLowAt_=0;
        revsRetryAt_=0;
        rpmAt_=nowMs();
        // Do not let the RPM listener force the flap again after releasing it at startup.
        if (releaseOnStart && revs_) setRevs(false);
        if (revs_) ensureTick();
        // A taught wheel button listens from iDrive's start, with no page open; a few seconds later, so the start
        // itself is not slowed.
        wheelState_=loadWheel() ? 2u : 0u;
        wheelStartAt_=wheelState_ ? nowMs()+kWheelStartMs : 0;
        wheelText();
        if (wheelStartAt_) ensureTick();
        // The page XML starts with empty lines and the "Disabled" tile Active,
        // so nothing is written at start-up.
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
PluginAppInfo pluginAppInfo={1,"MCodes","owner-development",1,
                            create_app<MCodes>,destroy_app};
}
