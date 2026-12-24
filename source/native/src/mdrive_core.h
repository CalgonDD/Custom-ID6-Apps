/* MDrive's pure logic (docs/superpowers/specs/2026-12-15-mdrive-design.md). No I/O, no clocks. */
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

/* Engine Health (docs/superpowers/specs/2026-12-19-mdrive-engine-health-design.md): the lines of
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

#ifdef __cplusplus
}
#endif
#endif
