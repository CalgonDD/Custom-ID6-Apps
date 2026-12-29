/* MDrive's pure logic. No I/O, no clocks. */
#ifndef MDRIVE_CORE_H
#define MDRIVE_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MD_G 9.80665
enum { MD_MAX_RPM = 9000 };
enum { MD_IDLE_RPM = 1000 };                  /* below: idle, no dyno peaks */

/* The number after "key": in the car-data text (whole key only). 0 when missing or not a number. */
int cds_number(const char *text, const char *key, double *out);

typedef struct { double lat, lon, peak_left, peak_right, peak_accel, peak_brake, peak_total, off_lat, off_lon; int have_off;
                 double h_lat[2], h_lon[2]; int h_n; } md_gforce;   /* h_: the two samples before, for the peaks */
/* Clears the readings, peaks and remembered samples; the learned resting offset stays. */
void md_g_reset(md_gforce *g);
/* The car is standing still: these m/s2 are its resting offset (sensor bias, road slope), taken off every sample. */
void md_g_stopped(md_gforce *g, double lat_ms2, double lon_ms2);
/* m/s2: lateral positive = right, longitudinal positive = accelerating (UNCONFIRMED signs). lat / lon are this
 * sample; a peak needs the middle of the last three samples to reach it too, so one odd sample is never a peak. */
void md_g_sample(md_gforce *g, double lat_ms2, double lon_ms2);

/* A run: the revs climb at least MD_RUN_RPM in one gear with the engine pulling all the way. */
enum { MD_RUN_RPM = 1500 };
typedef struct { int rpm0, rpm1, peak_kw_rpm; double peak_kw, peak_torque; } md_run;
typedef struct { double peak_kw, peak_torque; int peak_kw_rpm, peak_torque_rpm;
                 double h_nm[2]; int h_n;              /* the two torque samples before */
                 md_run run, last, best; int run_on, runs; double run_ratio; } md_dyno;   /* last / best: finished runs */
void md_dyno_reset(md_dyno *d);
/* One torque and engine speed pair; speed_kmh below 10 = not known (the gear check is skipped). Torque counts as
 * the lower of this sample and the middle of the last three, so one odd sample is never a peak. */
void md_dyno_sample(md_dyno *d, int rpm, double torque_nm, double speed_kmh);
double md_power_kw(double torque_nm, int rpm);
double md_kw_to_hp(double kw);

/* Engine Health: the lines of
 * src/mdrive_health_worker.c. Unknown values are -1. */
enum { MD_CYL = 12, MD_GROUPS = 3, MD_BAND_MAX = 5 };
enum { MD_COOLANT, MD_OIL, MD_GEARBOX };
extern const unsigned md_band_count[MD_GROUPS];   /* 5, 4, 5 */
typedef struct { int misfire[MD_CYL]; double mil_km; double band[MD_GROUPS][MD_BAND_MAX];
                 int group_ok[MD_GROUPS]; int ok; int any;
                 unsigned cylinders; } md_health;   /* cylinders: the highest misfire line (the engine's count) */
void md_health_clear(md_health *h);
void md_health_line(md_health *h, const char *line);   /* one line; others ignored; "OK" sets ok */
void md_health_finish(md_health *h);   /* group_ok: every band known and they add up to 95-105 %; any: something to show */
int md_health_bad_band(unsigned group, unsigned band);   /* coolant above 125 C, oil 135-150 C */

/* A recording's summary (2026-12-26): the peaks of its rows, taken as each row
 * is written, so the summary never reads the recording file back. One line per kept recording in a small file.
 * Replay (2026-12-26) does read it, a row at a time (md_replay_row), from just before the best run: where
 * that is in the file is noted here too, while the rows are written. */
#define MD_NONE (-1e9)                        /* a value that is not known */
#define md_has(v) ((v) > MD_NONE / 2)
enum { MD_REC_LENGTH, MD_REC_SPEED, MD_REC_KW, MD_REC_NM, MD_REC_LEFT, MD_REC_RIGHT, MD_REC_ACCEL, MD_REC_BRAKE,
       MD_REC_RPM, MD_REC_BOOST, MD_REC_OIL, MD_REC_VALUES };   /* s, km/h, kW, Nm, g, g, g, g, rpm, bar, C */
enum { MD_REC_LINE = 128 };                   /* room for any line (the longest is 106 bytes) */
enum { MD_REC_BACK = 25 };                    /* Replay starts this many rows (5 s) before the best run's peak power */
/* number: drive-<number>.csv. offset: where in that file Replay starts, 0 from its first row (no finished run, or
 * not known). */
typedef struct { int number; double v[MD_REC_VALUES]; long offset; } md_rec_peaks;
/* A running recording. row: where its last rows are in the file, oldest first; run_at: where Replay would start
 * for the run that is on (its peak power so far is run_kw). */
typedef struct { md_rec_peaks p; md_gforce g; md_dyno d; long row[MD_REC_BACK + 1]; int rows; long run_at; double run_kw; } md_rec;
/* One row; MD_NONE where empty. offset: the byte in the file where the row starts, 0 when not known. */
typedef struct { double seconds, g_lat, g_lon, nm, rpm, speed, boost, oil; long offset; } md_rec_in;
void md_rec_start(md_rec *r, int number);
/* The G peaks by md_g_sample's rule and power / torque by md_dyno_sample's (three rows, never idle or overrun);
 * a car that stands still (speed known and below 0.5 km/h) makes no power, as on the Dyno. */
void md_rec_row(md_rec *r, const md_rec_in *in);
/* "<number> <eleven values, two decimals, - for not known> <offset>\n" into out; its length, 0 when there is no room. */
int md_rec_line(const md_rec_peaks *p, char *out, unsigned room);
/* The whole file's text: how many lines went into out, or -1 when anything is not exactly md_rec_line's (more than
 * room lines and a number twice too): then the file is damaged and nothing of it is used. A file of the lines
 * before Replay (no offset; no released version wrote one) is not ours either. */
int md_rec_load(const char *text, md_rec_peaks *out, int room);
/* One row of a recording file (its line without the line end) for Replay: seconds, the two G values, torque, engine
 * speed and road speed, MD_NONE for an empty cell. 0 when it is not a whole row of ours (the names' line, a row cut
 * short, anything else): then the row is left out. */
int md_replay_row(const char *line, md_rec_in *out);

#ifdef __cplusplus
}
#endif
#endif
