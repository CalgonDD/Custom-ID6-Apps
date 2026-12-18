// MCodes: reads and clears the fault memory of every module, shows the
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
//             both wrapping round, and Clear (31).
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
// MHDLive's own exhaust mode (1 OEM, 2 Force Open, 3 Force Closed) conflicts
// with our flap override if both apps are used without returning to neutral.
// kFlapModeFile is ours for MHDLive to check the same way: 0 Disabled,
// 1 Force Open, 2 Force Closed. The worker publishes this while holding the
// diagnostic lease; startup retains it until a release is confirmed.
const char kMhdExhaustFile[] = MCODES_DATA_DIR "/MHDLive-exhaust";
const char kFlapModeFile[] = MCODES_DATA_DIR "/MCodes-flap-mode";
const char kFlapResendFile[] = MCODES_DATA_DIR "/MCodes-flap-resend";
const char kFlapRestartFile[] = MCODES_DATA_DIR "/MCodes-flap-restart";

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

enum Job { kNone, kScan, kClear, kBattery, kFlap };

struct Module { unsigned addr; int faults, info; bool answered; };
struct Code { unsigned addr; char dtc[7]; unsigned status; long km; bool info; };

const char* moduleName(unsigned addr) {
    switch (addr) {
    case 0x01: return "Airbag";   case 0x10: return "Gateway";  case 0x12: return "DME";
    case 0x13: return "DME 2";    case 0x18: return "Gearbox";  case 0x1c: return "ICM";
    case 0x20: return "RDC";      case 0x21: return "ACC";      case 0x29: return "DSC";
    case 0x2a: return "EMF";      case 0x30: return "Steering"; case 0x35: return "Amplifier";
    case 0x37: return "Amplifier"; case 0x38: return "Suspension"; case 0x39: return "EDC";
    case 0x3f: return "HiFi";     case 0x40: return "FEM";      case 0x56: return "Roof";
    case 0x5e: return "Selector"; case 0x60: return "Cluster";  case 0x61: return "Bus";
    case 0x63: return "iDrive";   case 0x64: return "PDC";      case 0x67: return "Control";
    case 0x72: return "Footwell"; case 0x78: return "Climate";
    }
    return 0;
}
void nameOf(unsigned addr, char (&out)[16]) {
    const char* name=moduleName(addr);
    if (name) snprintf(out,sizeof out,"%s",name);
    else snprintf(out,sizeof out,"ECU %02X",addr);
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
    // restored or released, according to the installer setting (see onInit()). Pending releases are retried.
    // Only cleared once a release is actually *confirmed* (see finish()) -
    // launching the worker is not enough, since the DME can still refuse or
    // the connection can still fail after that.
    bool releaseFlapPending_;
    uint64_t releaseRetryAt_;  // backoff between release attempts once one fails
    uint64_t resendAt_;        // next re-send of the forced flap (0 = none)
    unsigned flapResendMs_;    // MCodes-flap-resend, read at start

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
        if (model==77u || model==78u) return 104u;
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
        static const char* const flap[]={"Disabled (car)","Force open","Force closed"};
        char line[64];
        for (unsigned i=0;i<5;++i) dash_.image(kFsBgModel0+i,100u+i==page ? kFsBgImage0+i : kFsBlank);
        for (unsigned k=0;k<kFsPlaces;++k) {
            const bool here=kFsPlacePage[k]==page;
            unsigned picture=kFsBlank;
            if (here) picture=kFsTileImage0+k+(k>=9u && flapMode_==k-9u ? 3u : 0u);   // exhaust: the Active tile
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
            dash_.text(602u,flap[flapMode_<3u ? flapMode_ : 0u]);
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
        cdsAddPropertyChangedEventHandler(gear,0,d);
        bmw::BasicString<char> pdc("sensors.PDCStatus");
        d.m_exec=&Cds::execImpl<MCodes,&MCodes::onPdc>;
        cdsAddPropertyChangedEventHandler(pdc,0,d);
        bmw::BasicString<char> context("hmi.graphicalContext");
        d.m_exec=&Cds::execImpl<MCodes,&MCodes::onContext>;
        cdsAddPropertyChangedEventHandler(context,0,d);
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
    // Only the DME has a description table; its titles name the DME themselves.
    static void describe(const Code& c, char (&out)[kTextSize]) {
        const char* description=dmeDescription(c.dtc);
        // A V8's second engine computer (issue 40) uses the same titles; say which one it is.
        if (description && c.addr==0x13u && !strncmp(description,"DME: ",5)) {
            const char* suffix=strchr(description,':');
            if (suffix) { snprintf(out,sizeof out,"DME 2%s",suffix); return; }
        }
        if (description) { snprintf(out,sizeof out,"%s",description); return; }
        char name[16];
        nameOf(c.addr,name);
        snprintf(out,sizeof out,"%s: Description unavailable",name);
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
        describe(codes_[i],description);
        const unsigned n=wrap(description,0,kFaultLines);
        return n<2u ? 2u : n;
    }
    // Pages hold whole faults only, packed in order; so a page holds two to three typical faults.
    unsigned pageCount() const {
        unsigned pages=1, line=0;
        for (unsigned i=0;i<codeCount_;++i) {
            const unsigned used=linesFor(i);
            if (line+used>kFaultLines) { ++pages; line=0; }
            line+=used;
        }
        return pages;
    }
    unsigned pageStart(unsigned page) const {
        unsigned current=0, line=0;
        for (unsigned i=0;i<codeCount_;++i) {
            const unsigned used=linesFor(i);
            if (line+used>kFaultLines) { ++current; line=0; }
            if (current==page && line==0) return i;
            line+=used;
        }
        return codeCount_;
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
        else if (!answered) snprintf(buf,sizeof buf,"The engine (DME) did not answer%s",viaMost_ ? " (via MOST)" : "");
        else if (!codeCount_) snprintf(buf,sizeof buf,"No engine fault codes%s",notes);
        else
            snprintf(buf,sizeof buf,"%u engine fault code%s%s%s",codeCount_,codeCount_==1u ? "" : "s",tail,notes);
        text(kHeader,buf);
        unsigned line=0;
        for (unsigned i=problem ? codeCount_ : pageStart(codePage_);i<codeCount_;++i) {
            const Code& c=codes_[i];
            char description[kTextSize];
            describe(c,description);
            char wrapped[kFaultLines][kTextSize];
            const unsigned n=wrap(description,wrapped,kFaultLines);
            const unsigned used=n<2u ? 2u : n;
            if (line+used>kFaultLines) break;
            for (unsigned k=0;k<used;++k) {
                text(kLeftColumn+line+k,k==0 ? c.dtc : k==1 ? statusWord(c) : "");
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
        text(77u,status ? status : resting[flapMode_]);
    }
    unsigned flapRetryMs() const { return flapResendMs_<kFlapRetryMs ? flapResendMs_ : kFlapRetryMs; }

    void finish() {
        char* line=out_;
        const char* problem=0;
        bool incomplete=resultsOverflow_;
        bool gatewayList=false;
        unsigned reportedVerified=0;
        bool sawDone=false;
        if (job_==kScan || job_==kClear) { moduleCount_=0; codeCount_=0; codePage_=0; expectedModules_=0; viaMost_=false; }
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
                       sscanf(line+1,"%x %6s %x %ld",&addr,dtc,&status,&km)>=3 && (addr==0x12u || addr==0x13u)) {
                // Engine (DME) codes only: the owner's choice (2026-11-18).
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
                if (job_==kScan || job_==kClear) viaMost_=true;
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
        if (job_==kScan || job_==kClear) {
            unsigned answered=0,unknownInfo=0;
            for (unsigned i=0;i<moduleCount_;++i) {
                if (modules_[i].answered) ++answered;
                if (modules_[i].answered && modules_[i].info<0) ++unknownInfo;
            }
            incomplete=incomplete || !gatewayList || !expectedModules_ || answered!=expectedModules_ || reportedVerified!=expectedModules_;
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
            }
            else if (sawDone && !resultsOverflow_ && (flapType=='E' || flapType=='P') && !strcmp(flapResult,"OK")) {
                flapMode_=jobArg_;
                resendAt_=flapMode_ ? nowMs()+flapResendMs_ : 0;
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
                resendAt_=flapMode_ ? nowMs()+flapRetryMs() : 0;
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
        if (job==kScan || job==kClear) {
            // Clear the old list right away rather than only once finish()
            // runs - a fresh scan/clear was just requested, so the previous
            // results must not keep sitting on screen while it runs, or
            // linger looking current if starting it fails outright below.
            moduleCount_=0; codeCount_=0; codePage_=0; expectedModules_=0; scanComplete_=false; viaMost_=false;
            // The Fault Codes page's own header too: a clear runs from the
            // confirmation page, but its result lands on this page.
            text(kHeader,job==kScan ? "Reading the engine (DME), please wait..." : "Clearing engine codes, then reading again...");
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
        static const char* const values[]={"0","1","2"};
        if (Mode!=0u) {
            const unsigned mhd=loadDigit(kMhdExhaustFile,3u);
            if (mhd==2u || mhd==3u) {
                quiet();
                showFlap("MHDLive is forcing the exhaust");
                return true;
            }
        }
        if (Mode==0u && busy()) {
            // Disabled pressed while another flap job is still in flight:
            // begin()'s own busy-check would just show "Busy" and discard
            // this press outright, losing the user's intent to release.
            // Queue it instead so tick()'s retry logic picks it up as soon
            // as the current job finishes.
            quiet();
            releaseFlapPending_=true;
            ensureTick();
            showFlap("Will release once the current job finishes");
            return true;
        }
        begin(kFlap,"--flap",values[Mode],77u,"Sending...",Mode);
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
            if (Page==104u) { text(78u,"MHD cars: use MHDLive instead"); if (!busy()) showFlap(0); }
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
        // Keep a forced flap forced, on or off its page: the same command again, no text change.
        if (resendAt_ && now>=resendAt_ && flapMode_ && !releaseFlapPending_ && !busy()) {
            jobArg_=flapMode_;
            resendAt_=now+(startWorker(kFlap,"--flap",flapMode_==1u ? "1" : "2") ? flapResendMs_ : flapRetryMs());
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
        else if (busy() || batteryReadAt_ || releaseFlapPending_ || resendAt_ || (page_ && screenPending())) ensureTick();
    }

public:
    MCodes(bmw::IDispatcher& d,bmw::BasicString<char> name,unsigned maj,unsigned min,
               bmw::RHMIInterfaceVersion version,const bmw::Bundle& cfg,const bmw::Bundle& res)
        : PluginApp(d,name,maj,min,version,cfg,res),child_(-1),pipe_(-1),generation_(0),used_(0),
          job_(kNone),jobArg_(0),moduleCount_(0),codeCount_(0),codePage_(0),codesEverRead_(false),scanComplete_(false),resultsOverflow_(false),viaMost_(false),expectedModules_(0),millivolts_(-2),
          flapMode_(0),flapShown_(0),releaseFlapPending_(false),releaseRetryAt_(0),resendAt_(0),
          flapResendMs_(FLAP_RESEND_DEFAULT_S*1000u),
          page_(0),focused_(true),tickRunning_(false),quietUntil_(0),
          batteryReadAt_(0),cdsRegistered_(false),dashVisible_(false),dashFocused_(true),visibleMask_(0),
          focusMask_(0),openedMask_(0),lastPage_(100u),noPageSince_(0),noFocusSince_(0),knob_(0) {
        memset(wanted_,0,sizeof wanted_);
        memset(shown_,0,sizeof shown_);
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
        stopWorker(); trace_stop();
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
        trace_stop();
        return true;
    }
    virtual bool onInit() {
        trace_start(kWorker);
#ifdef HMI_RESCUE
        rescue_start();
#endif
        stopWorker();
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
        action.m_exec=&Action::execImpl<MCodes,&MCodes::setFlapRestart<false> >;
        addHandler(34u,action);
        action.m_exec=&Action::execImpl<MCodes,&MCodes::setFlapRestart<true> >;
        addHandler(35u,action);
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
        FC_KNOB(10) FC_KNOB(11)
#undef FC_KNOB
        {
            const bool fullscreen=dash_.init(this,kDash);
            trace_event("MCodes",fullscreen ? "build fullscreen=1" : "build fullscreen=0");
            if (fullscreen) ensureTick();   // car data subscriptions from the first tick
        }
        // iDrive starting (the car started): put the saved choice back, retried until the DMEs take it - or, when
        // the saved preference is "restart=release", hand it back to the car instead, retried
        // until a release is confirmed. Not while MHDLive forces the exhaust (same rule as the buttons); the saved
        // file then waits for the next start.
        flapResendMs_=loadFlapSettings(kFlapResendFile).resend_s*1000u;
        const bool releaseOnStart=loadFlapSettings(kFlapRestartFile).release_on_start;
        flapMode_=loadDigit(kFlapModeFile,2u);
        {
            const unsigned mhd=loadDigit(kMhdExhaustFile,3u);
            if (mhd==2u || mhd==3u) flapMode_=0;
        }
        if (flapMode_ && releaseOnStart) { releaseFlapPending_=true; ensureTick(); }
        else if (flapMode_) { resendAt_=nowMs(); ensureTick(); }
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
