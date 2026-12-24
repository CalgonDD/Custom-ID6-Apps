/* MDrive's pure logic; see src/mdrive_core.h. */
#include "mdrive_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int cds_number(const char *text, const char *key, double *out) {
    if (!text || !key || !*key) return 0;
    const size_t n = strlen(key);
    for (const char *p = strchr(text, '"'); p; p = strchr(p + 1, '"')) {
        if (strncmp(p + 1, key, n) || p[1 + n] != '"') continue;
        const char *s = p + 2 + n;
        while (*s == ' ') ++s;
        if (*s++ != ':') continue;
        char *end;
        const double v = strtod(s, &end);
        if (end == s) return 0;
        *out = v;
        return 1;
    }
    return 0;
}

void md_g_reset(md_gforce *g) {
    const double ol = g->off_lat, oo = g->off_lon;
    const int have = g->have_off;
    memset(g, 0, sizeof *g);
    g->off_lat = ol; g->off_lon = oo; g->have_off = have;
}
void md_g_stopped(md_gforce *g, double lat_ms2, double lon_ms2) {
    if (!g->have_off) { g->off_lat = lat_ms2; g->off_lon = lon_ms2; g->have_off = 1; return; }
    g->off_lat += (lat_ms2 - g->off_lat) * 0.2;   /* smoothed: a door shutting does not move it much */
    g->off_lon += (lon_ms2 - g->off_lon) * 0.2;
}
static double mid3(double a, double b, double c) {
    return a > b ? (b > c ? b : a > c ? c : a) : (a > c ? a : b > c ? c : b);
}
/* v pulled towards the middle of the last three samples, never past zero: a lone spike counts for nothing. */
static double steady(double v, double mid) {
    if (v > 0) return mid <= 0 ? 0 : v < mid ? v : mid;
    return mid >= 0 ? 0 : v > mid ? v : mid;
}
void md_g_sample(md_gforce *g, double lat_ms2, double lon_ms2) {
    g->lat = (lat_ms2 - g->off_lat) / MD_G;
    g->lon = (lon_ms2 - g->off_lon) / MD_G;
    if (g->h_n == 2) {
        const double lat = steady(g->lat, mid3(g->h_lat[0], g->h_lat[1], g->lat));
        const double lon = steady(g->lon, mid3(g->h_lon[0], g->h_lon[1], g->lon));
        const double total = sqrt(lat * lat + lon * lon);
        if (lat > g->peak_right) g->peak_right = lat;
        if (-lat > g->peak_left) g->peak_left = -lat;
        if (lon > g->peak_accel) g->peak_accel = lon;
        if (-lon > g->peak_brake) g->peak_brake = -lon;
        if (total > g->peak_total) g->peak_total = total;
    } else ++g->h_n;
    g->h_lat[0] = g->h_lat[1]; g->h_lat[1] = g->lat;
    g->h_lon[0] = g->h_lon[1]; g->h_lon[1] = g->lon;
}

double md_power_kw(double torque_nm, int rpm) { return torque_nm * rpm / 9549.0; }
double md_kw_to_hp(double kw) { return kw / 0.745699872; }
void md_dyno_reset(md_dyno *d) { memset(d, 0, sizeof *d); }
static void run_end(md_dyno *d) {
    if (d->run_on && d->run.rpm1 - d->run.rpm0 >= MD_RUN_RPM) {
        d->last = d->run;
        ++d->runs;
        if (d->run.peak_kw > d->best.peak_kw) d->best = d->run;
    }
    d->run_on = 0;
    d->run_ratio = 0;
}
void md_dyno_sample(md_dyno *d, int rpm, double torque_nm, double speed_kmh) {
    if (rpm < 0 || rpm >= MD_MAX_RPM || torque_nm > 2000) return;
    const int full = d->h_n == 2;
    const double mid = full ? mid3(d->h_nm[0], d->h_nm[1], torque_nm) : 0;
    const double nm = torque_nm < mid ? torque_nm : mid;
    if (!full) ++d->h_n;
    d->h_nm[0] = d->h_nm[1]; d->h_nm[1] = torque_nm;
    if (rpm < MD_IDLE_RPM || nm <= 0) { run_end(d); return; }
    const double kw = md_power_kw(nm, rpm);
    if (nm > d->peak_torque) { d->peak_torque = nm; d->peak_torque_rpm = rpm; }
    if (kw > d->peak_kw) { d->peak_kw = kw; d->peak_kw_rpm = rpm; }
    const double ratio = speed_kmh >= 10 ? rpm / speed_kmh : 0;
    const int other_gear = ratio > 0 && d->run_ratio > 0 && fabs(ratio / d->run_ratio - 1) > 0.08;
    if (d->run_on && (rpm < d->run.rpm1 - 100 || other_gear)) run_end(d);   /* revs falling or a gear change */
    if (!d->run_on) { memset(&d->run, 0, sizeof d->run); d->run.rpm0 = d->run.rpm1 = rpm; d->run_on = 1; }
    if (d->run_ratio <= 0) d->run_ratio = ratio;
    if (rpm > d->run.rpm1) d->run.rpm1 = rpm;
    if (nm > d->run.peak_torque) d->run.peak_torque = nm;
    if (kw > d->run.peak_kw) { d->run.peak_kw = kw; d->run.peak_kw_rpm = rpm; }
}

const unsigned md_band_count[MD_GROUPS] = {5, 4, 5};
static const char *const kGroupName[MD_GROUPS] = {"coolant", "oil", "gearbox"};

void md_health_clear(md_health *h) {
    unsigned g, i;
    memset(h, 0, sizeof *h);
    for (i = 0; i < MD_CYL; ++i) h->misfire[i] = -1;
    h->mil_km = -1;
    for (g = 0; g < MD_GROUPS; ++g)
        for (i = 0; i < MD_BAND_MAX; ++i) h->band[g][i] = -1;
}

/* A number at s, the whole rest of the line; -1 for "-" or anything else. */
static double number(const char *s) {
    char *end;
    const double v = strtod(s, &end);
    return end != s && !*end && v >= 0 ? v : -1;
}

void md_health_line(md_health *h, const char *line) {
    unsigned g, n;
    int used = 0;
    if (!strcmp(line, "OK")) { h->ok = 1; return; }
    if (sscanf(line, "V misfire %u %n", &n, &used) == 1 && used && n >= 1 && n <= MD_CYL) {
        const double v = number(line + used);
        h->misfire[n - 1] = v < 0 ? -1 : (int)v;
        if (n > h->cylinders) h->cylinders = n;
    } else if (!strncmp(line, "V mil ", 6)) {
        h->mil_km = number(line + 6);
    } else if (!strncmp(line, "V band ", 7)) {
        for (g = 0; g < MD_GROUPS; ++g) {
            const size_t k = strlen(kGroupName[g]);
            used = 0;
            if (strncmp(line + 7, kGroupName[g], k) || line[7 + k] != ' ') continue;
            if (sscanf(line + 8 + k, "%u %n", &n, &used) == 1 && used && n < md_band_count[g])
                h->band[g][n] = number(line + 8 + k + used);
        }
    }
}

void md_health_finish(md_health *h) {
    unsigned g, i;
    h->any = h->mil_km >= 0;
    for (i = 0; i < MD_CYL; ++i) if (h->misfire[i] >= 0) h->any = 1;
    for (g = 0; g < MD_GROUPS; ++g) {
        double sum = 0;
        h->group_ok[g] = 1;
        for (i = 0; i < md_band_count[g]; ++i) {
            if (h->band[g][i] < 0) h->group_ok[g] = 0;
            else sum += h->band[g][i];
        }
        if (sum < 95 || sum > 105) h->group_ok[g] = 0;   /* not these bands: another engine using the same ids */
        if (h->group_ok[g]) h->any = 1;
    }
    if (!h->ok) h->any = 0;
}

int md_health_bad_band(unsigned group, unsigned band) {
    return (group == MD_COOLANT && band == 4) || (group == MD_OIL && band == 3);
}
