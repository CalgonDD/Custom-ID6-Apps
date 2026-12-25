/* screen_control.h: how an app's iDrive plugin and its full-screen program (2026-11-26, MShift first) talk.
 *
 *   worker  --drive_frame-->  full-screen program   (SCREEN_FRAME_PORT; the worker also sends to the plugin)
 *   plugin  --"show ..."/"hide"/"quit"-->  full-screen program   (SCREEN_CONTROL_PORT, text, one per packet)
 *   full-screen program  --screen_status-->  plugin   (to the plugin's DRIVE_PORT socket; 12 bytes, so it can
 *                                                     never be mistaken for a 16-byte drive_frame)
 *
 * The plugin sends "show <target index> <unit> <seq>" on every tick (10 a second) while showing is allowed, and
 * "hide <seq>" the moment it is not. The program hides by itself when no "show" has arrived for
 * SCREEN_SHOW_TIMEOUT_MS (plugin gone or iDrive busy) and exits after SCREEN_IDLE_EXIT_MS with no message at all.
 * Plain C (the program) and C++ (the plugin) both include it. */
#ifndef SCREEN_CONTROL_H
#define SCREEN_CONTROL_H

#include <stdint.h>

enum {
    SCREEN_FRAME_PORT = 42923,      /* 42921 MShift plugin, 42943 MTemps, 42944 MLaunch. 42920-42926 since 2026-12-09:
                                     * the old 42860-42878 ones are also upstream iDriveDeck's (tests/test_upstream_ports.py) */
    SCREEN_CONTROL_PORT = 42924,
    SCREEN_SURFACE = 1301,          /* 0x515: 256 iDrive, 1280-1282 CarPlay / Android Auto */
    SCREEN_SHOW_TIMEOUT_MS = 1000,
    SCREEN_IDLE_EXIT_MS = 5000,
    SCREEN_STATUS_MAGIC = 0x4D534352u,  /* "MSCR" */
    /* MHDLive full-screen (2026-11-27): its own ports and surface, so it never meets MShift's program. The plugin
     * has no drive socket, so the program reports to MHD_SCREEN_STATUS_PORT. */
    MHD_SCREEN_CONTROL_PORT = 42925,
    MHD_SCREEN_STATUS_PORT = 42926,
    MHD_SCREEN_SURFACE = 1302,
    /* MTemps, MBoost and MLaunch full-screen (2026-11-27, src/dash_screen.c): one program, its own ports and
     * surface per app. */
    MTEMPS_SCREEN_CONTROL_PORT = 42881, MTEMPS_SCREEN_STATUS_PORT = 42882, MTEMPS_SCREEN_SURFACE = 1303,
    MBOOST_SCREEN_CONTROL_PORT = 42883, MBOOST_SCREEN_STATUS_PORT = 42884, MBOOST_SCREEN_SURFACE = 1304,
    MLAUNCH_SCREEN_CONTROL_PORT = 42885, MLAUNCH_SCREEN_STATUS_PORT = 42886, MLAUNCH_SCREEN_SURFACE = 1305,
    /* 2026-11-27 (approved Previews/Fullscreen_four_2026-11-27): MStrobe, the same program */
    MSTROBE_SCREEN_CONTROL_PORT = 42889, MSTROBE_SCREEN_STATUS_PORT = 42890, MSTROBE_SCREEN_SURFACE = 1308,
    MTOOLS_SCREEN_CONTROL_PORT = 42891, MTOOLS_SCREEN_STATUS_PORT = 42892, MTOOLS_SCREEN_SURFACE = 1309,
    MCODES_SCREEN_CONTROL_PORT = 42893, MCODES_SCREEN_STATUS_PORT = 42894, MCODES_SCREEN_SURFACE = 1310,
    /* 2026-12-08 MService (approved design v2). 42897 is mservice-qnx's job lock (127.0.0.1); 1311 and 1306 are
     * Airplay's surfaces. */
    MSERVICE_SCREEN_CONTROL_PORT = 42895, MSERVICE_SCREEN_STATUS_PORT = 42896, MSERVICE_SCREEN_SURFACE = 1312,
    /* 2026-12-09 the tune apps BM3 and MGFlasher (approved Previews/BM3_MGFlasher_2026-12-09/v3). */
    BM3_SCREEN_CONTROL_PORT = 42905, BM3_SCREEN_STATUS_PORT = 42906, BM3_SCREEN_SURFACE = 1313,
    MGF_SCREEN_CONTROL_PORT = 42907, MGF_SCREEN_STATUS_PORT = 42908, MGF_SCREEN_SURFACE = 1314,
    /* 2026-12-10 MHybrid (docs/superpowers/specs/2026-12-10-mhybrid-design.md). 42910-42914 are upstream iDriveDeck's,
     * so its status port is 42915; its worker's frames use 42916 (src/hybrid_frame.h). */
    MHYB_SCREEN_CONTROL_PORT = 42909, MHYB_SCREEN_STATUS_PORT = 42915, MHYB_SCREEN_SURFACE = 1315,
    /* 2026-12-12 Save Diagnostics (docs/superpowers/specs/2026-12-12-save-diagnostics-design.md). */
    SAVEDIAG_SCREEN_CONTROL_PORT = 42927, SAVEDIAG_SCREEN_STATUS_PORT = 42928, SAVEDIAG_SCREEN_SURFACE = 1317,
    /* 2026-12-15 MTyres (docs/superpowers/plans/2026-12-15-mtyres-app.md); an app again since 2026-12-25
     * (src/mtyres.cpp). Its tyre frames use 42938 (src/tyre_frame.h; 42931 is MDrive's Tyres view), its own copy of
     * MBoost's collector sends to 42932. */
    MTYRES_SCREEN_CONTROL_PORT = 42929, MTYRES_SCREEN_STATUS_PORT = 42930, MTYRES_SCREEN_SURFACE = 1318,
    // MDrive (2026-12-15, docs/superpowers/specs/2026-12-15-mdrive-design.md); 42935 is its collector's frames.
    MDRIVE_SCREEN_CONTROL_PORT = 42933, MDRIVE_SCREEN_STATUS_PORT = 42934, MDRIVE_SCREEN_SURFACE = 1319,
    /* MxDrive (2026-12-15, docs/superpowers/specs/2026-12-15-mxdrive-design.md). */
    MXDRIVE_SCREEN_CONTROL_PORT = 42936, MXDRIVE_SCREEN_STATUS_PORT = 42937, MXDRIVE_SCREEN_SURFACE = 1320,
    /* MDPF (2026-12-16, docs/superpowers/specs/2026-12-16-mdpf-design.md). */
    MDPF_SCREEN_CONTROL_PORT = 42940, MDPF_SCREEN_STATUS_PORT = 42941, MDPF_SCREEN_SURFACE = 1322,
    /* M Apps v2 (2026-12-07, src/mapps_screen.c): one window for its five apps, on their own ports above; the plugin
     * names the app in front ("active K") and ends the program ("quit") here. */
    MAPPS_SCREEN_HOST_PORT = 42903
};

#define DASH_MAGIC 0x48534144u   /* "DASH": src/dash_screen.c control packets */

enum screen_state { SCREEN_DOWN = 0, SCREEN_UP = 1, SCREEN_FAILED = 2 };

struct screen_status {
    uint32_t magic;   /* SCREEN_STATUS_MAGIC */
    uint32_t state;   /* enum screen_state */
    uint32_t seq;     /* the seq of the show/hide it answers */
};

/* hmi.graphicalContext "visibleContext" went from shown (its value when the picture went up) to now: another iDrive
 * screen, so the picture steps aside? Plugin pages are 50000 and up in every car log; a lower value at show time is the
 * screen we just came back from (OPTION = 2), named late, and the next 50000+ value is our own page (issues 20, 36). */
static inline int screen_context_other(int shown, int now) {
    return shown >= 0 && now != shown && !(shown < 50000 && now >= 50000);
}

/* The plugin's speed unit setting, as sent in "show". */
enum { SPEED_MPH = 0, SPEED_KMH = 1 };

#endif
