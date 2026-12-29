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

void md_rec_start(md_rec *r, int number) {
    int i;
    memset(r, 0, sizeof *r);
    r->p.number = number;
    for (i = MD_REC_SPEED; i < MD_REC_VALUES; ++i) r->p.v[i] = MD_NONE;
}
static void top(double *peak, double v) { if (md_has(v) && v > *peak) *peak = v; }   /* MD_NONE is below every value */
void md_rec_row(md_rec *r, const md_rec_in *in) {
    double *v = r->p.v;
    if (r->rows == MD_REC_BACK + 1) memmove(r->row, r->row + 1, MD_REC_BACK * sizeof *r->row);
    else ++r->rows;
    r->row[r->rows - 1] = in->offset;         /* row[0]: MD_REC_BACK rows back, or the recording's first row */
    top(&v[MD_REC_LENGTH], in->seconds);
    top(&v[MD_REC_SPEED], in->speed);
    top(&v[MD_REC_RPM], in->rpm);
    top(&v[MD_REC_BOOST], in->boost);
    top(&v[MD_REC_OIL], in->oil);
    if (md_has(in->g_lat) && md_has(in->g_lon)) {
        md_g_sample(&r->g, in->g_lat * MD_G, in->g_lon * MD_G);
        v[MD_REC_LEFT] = r->g.peak_left; v[MD_REC_RIGHT] = r->g.peak_right;
        v[MD_REC_ACCEL] = r->g.peak_accel; v[MD_REC_BRAKE] = r->g.peak_brake;
    }
    if (md_has(in->nm) && md_has(in->rpm)) {
        if (!md_has(in->speed) || in->speed >= 0.5) {   /* standing still: the engine's few Nm are not power */
            const double best = r->d.best.peak_kw;
            const long at = r->run_at;
            md_dyno_sample(&r->d, (int)(in->rpm + 0.5), in->nm, md_has(in->speed) ? in->speed : 0);
            if (r->d.best.peak_kw != best) r->p.offset = at;   /* a run ended as the best one: Replay starts before its peak */
            if (!r->d.run_on) r->run_kw = 0;
            else if (r->d.run.peak_kw != r->run_kw) { r->run_kw = r->d.run.peak_kw; r->run_at = r->row[0]; }
        }
        v[MD_REC_KW] = r->d.peak_kw; v[MD_REC_NM] = r->d.peak_torque;
    }
}

int md_rec_line(const md_rec_peaks *p, char *out, unsigned room) {
    char line[MD_REC_LINE];
    int n, i;
    if (p->number < 1 || p->number > 999999) return 0;
    n = snprintf(line, sizeof line, "%d", p->number);
    for (i = 0; i < MD_REC_VALUES; ++i) {   /* a value no car gives (or not a number) is written as not known */
        const double v = p->v[i];
        if (v > -999.995 && v < 99999.995) n += snprintf(line + n, sizeof line - n, " %.2f", v);
        else n += snprintf(line + n, sizeof line - n, " -");
    }
    n += snprintf(line + n, sizeof line - n, " %ld\n", p->offset > 0 && p->offset <= 9999999 ? p->offset : 0L);
    if ((unsigned)n >= room) return 0;
    memcpy(out, line, (size_t)n + 1);
    return n;
}

/* One value at s: "-" or digits with an optional minus and decimals, at most 9 bytes; where it ends, 0 when not that. */
static const char *rec_value(const char *s, double *v) {
    const char *t = s;
    int digits = 0, decimals = 0;
    if (s[0] == '-' && (s[1] == ' ' || s[1] == '\n')) { *v = MD_NONE; return s + 1; }
    if (*t == '-') ++t;
    for (; *t >= '0' && *t <= '9'; ++t) ++digits;
    if (*t == '.') {
        for (++t; *t >= '0' && *t <= '9'; ++t) ++decimals;
        if (!decimals) return 0;
    }
    if (!digits || t - s > 9) return 0;
    *v = strtod(s, 0);
    return *v > -1000 && *v < 100000 ? t : 0;
}

int md_rec_load(const char *text, md_rec_peaks *out, int room) {
    const char *s = text;
    int count = 0;
    while (*s) {
        md_rec_peaks p;
        int i, digits = 0;
        if (count == room || *s < '1' || *s > '9') return -1;
        for (p.number = 0; *s >= '0' && *s <= '9'; ++s) {
            if (++digits > 6) return -1;
            p.number = p.number * 10 + (*s - '0');
        }
        for (i = 0; i < MD_REC_VALUES; ++i) {
            if (*s++ != ' ') return -1;
            s = rec_value(s, &p.v[i]);
            if (!s) return -1;
        }
        if (*s++ != ' ' || *s < '0' || *s > '9' || (*s == '0' && s[1] != '\n')) return -1;   /* Replay's start: 0 to 9999999 */
        for (p.offset = 0, digits = 0; *s >= '0' && *s <= '9'; ++s) {
            if (++digits > 7) return -1;
            p.offset = p.offset * 10 + (*s - '0');
        }
        if (*s++ != '\n') return -1;
        for (i = 0; i < count; ++i) if (out[i].number == p.number) return -1;
        out[count++] = p;
    }
    return count;
}

int md_replay_row(const char *line, md_rec_in *out) {
    double v[6];
    const char *s = line;
    int i, commas = 6;
    for (i = 0; i < 6; ++i) {                 /* each: empty, or a number as rec_value takes it, then a comma */
        if (*s == ',') v[i] = MD_NONE;
        else if (!(s = rec_value(s, &v[i]))) return 0;
        if (*s++ != ',') return 0;
    }
    for (; *s; ++s) commas += *s == ',';
    if (commas != 15 || !md_has(v[0])) return 0;   /* sixteen cells, and its time */
    out->seconds = v[0]; out->g_lat = v[1]; out->g_lon = v[2]; out->nm = v[3]; out->rpm = v[4]; out->speed = v[5];
    out->boost = out->oil = MD_NONE;
    out->offset = 0;
    return 1;
}
