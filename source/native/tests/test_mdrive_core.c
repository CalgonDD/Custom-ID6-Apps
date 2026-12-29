/* MDrive's pure logic (src/mdrive_core.c): numbers out of the car-data JSON text, G peaks and the dyno bands. */
#include "../src/mdrive_core.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int near(double a, double b) { return fabs(a - b) < 1e-6; }

int main(void) {
    double v = 0;
    /* cds_number: the key's number anywhere in the text, nested or not; missing or not a number -> 0 */
    assert(cds_number("{\"gear\":7}", "gear", &v) && near(v, 7));
    assert(cds_number("{\"acceleration\":{\"lateral\":-3.5,\"longitudinal\":1.25}}", "longitudinal", &v) && near(v, 1.25));
    assert(cds_number("{\"acceleration\":{\"lateral\":-3.5,\"longitudinal\":1.25}}", "lateral", &v) && near(v, -3.5));
    assert(cds_number("{ \"torque\" : 312 }", "torque", &v) && near(v, 312));
    assert(!cds_number("{\"torque\":\"n/a\"}", "torque", &v));
    assert(!cds_number("{\"rpm\":3}", "torque", &v));
    assert(!cds_number("{\"maxtorque\":3}", "torque", &v));   /* whole key only */
    assert(!cds_number("", "torque", &v) && !cds_number(0, "torque", &v));

    /* G: the shown value is the newest sample; a peak is the middle of the last three samples, so one odd sample
     * (a pothole) never becomes a peak */
    md_gforce g;
    memset(&g, 0, sizeof g);
    md_g_sample(&g, 4.903325, -9.80665);   /* 0.5 g right, 1 g braking */
    assert(near(g.lat, 0.5) && near(g.lon, -1.0) && g.peak_right == 0 && g.peak_brake == 0);
    md_g_sample(&g, 4.903325, -9.80665);
    md_g_sample(&g, 4.903325, -9.80665);
    assert(near(g.peak_right, 0.5) && near(g.peak_brake, 1.0) && near(g.peak_total, sqrt(0.25 + 1.0)));
    md_g_sample(&g, -40.0, 30.0);           /* one spike: shown, but no peak */
    assert(near(g.lat, -40.0 / MD_G) && g.peak_left == 0 && g.peak_accel == 0);
    md_g_sample(&g, -2.0, 3.0);
    md_g_sample(&g, -2.0, 3.0);
    assert(near(g.peak_left, 2.0 / MD_G) && near(g.peak_accel, 3.0 / MD_G) && near(g.peak_right, 0.5));
    md_g_reset(&g);
    assert(g.peak_right == 0 && g.peak_brake == 0);
    md_g_sample(&g, 9.80665, 0);            /* a reset also forgets the samples before it */
    md_g_sample(&g, 9.80665, 0);
    assert(g.peak_right == 0);

    /* standing still zeroes the car's resting offset (car 2026-12-19: parked showed 0.03 g / 0.06 g from lateral
     * 0.25, longitudinal 0.58 m/s2); the offset stays when driving off and survives a peak reset */
    md_g_reset(&g);
    for (int i = 0; i < 30; ++i) { md_g_stopped(&g, 0.25, 0.58); md_g_sample(&g, 0.25, 0.58); }
    assert(fabs(g.lat) < 0.002 && fabs(g.lon) < 0.002 && g.peak_total < 0.03);
    md_g_reset(&g);
    for (int i = 0; i < 3; ++i) md_g_sample(&g, 0.25 + 4.903325, 0.58);   /* driving: 0.5 g right on top of the offset */
    assert(near(g.lat, 0.5) && fabs(g.lon) < 0.002 && near(g.peak_right, 0.5));

    /* dyno: power kW = Nm * rpm / 9549; peaks keep their rpm and come from the middle of three samples */
    md_dyno d;
    md_dyno_reset(&d);
    md_dyno_sample(&d, 3000, 500, 0);
    md_dyno_sample(&d, 3000, 500, 0);
    assert(d.peak_torque == 0);             /* two samples are not enough */
    md_dyno_sample(&d, 3000, 500, 0);
    assert(near(md_power_kw(500, 3000), 500.0 * 3000 / 9549));
    assert(near(d.peak_torque, 500) && d.peak_torque_rpm == 3000);
    md_dyno_sample(&d, 3100, 1900, 0);      /* one odd sample: no peak from it */
    assert(near(d.peak_torque, 500));
    for (int i = 0; i < 3; ++i) md_dyno_sample(&d, 6000, 400, 0);
    md_dyno_sample(&d, 20000, 999, 0);      /* out of range: ignored */
    md_dyno_sample(&d, 6100, -5, 0);        /* negative torque (overrun): never a peak */
    md_dyno_sample(&d, 6100, -5, 0);
    assert(near(d.peak_torque, 500) && d.peak_torque_rpm == 3000);
    assert(near(d.peak_kw, md_power_kw(400, 6000)) && d.peak_kw_rpm == 6000);
    /* idle (below MD_IDLE_RPM) never sets a peak: car 2026-12-19 showed "Peak 192 Nm at 734 rpm" from idle noise */
    md_dyno_reset(&d);
    for (int i = 0; i < 3; ++i) md_dyno_sample(&d, 734, 192, 0);
    assert(d.peak_torque == 0 && d.peak_kw == 0);
    for (int i = 0; i < 3; ++i) md_dyno_sample(&d, 1933, 168, 0);
    assert(near(d.peak_torque, 168) && d.peak_torque_rpm == 1933);

    /* a run: the revs climb at least MD_RUN_RPM in one gear with the engine pulling. It counts when it ends. */
    md_dyno_reset(&d);
    for (int rpm = 2000; rpm <= 6000; rpm += 100) md_dyno_sample(&d, rpm, 400, rpm / 50.0);   /* one gear: 50 rpm per km/h */
    assert(d.runs == 0 && d.last.peak_kw == 0);          /* still going */
    md_dyno_sample(&d, 4200, 400, 6000 / 50.0);           /* the upshift: revs fall */
    assert(d.runs == 1 && d.last.rpm0 <= 2200 && d.last.rpm1 == 6000);
    assert(near(d.last.peak_kw, md_power_kw(400, 6000)) && near(d.best.peak_kw, d.last.peak_kw));
    for (int rpm = 4300; rpm <= 5000; rpm += 100) md_dyno_sample(&d, rpm, 400, rpm / 35.0);
    md_dyno_sample(&d, 5000, -20, 5000 / 35.0);           /* lifting off after only 800 rpm: not a run */
    md_dyno_sample(&d, 5000, -20, 5000 / 35.0);
    assert(d.runs == 1);
    for (int rpm = 2000; rpm <= 4000; rpm += 100) md_dyno_sample(&d, rpm, 300, rpm / 50.0);
    for (int i = 0; i < 2; ++i) md_dyno_sample(&d, 4000, -20, 80);
    assert(d.runs == 2 && near(d.last.peak_kw, md_power_kw(300, 4000)));
    assert(near(d.best.peak_kw, md_power_kw(400, 6000)));   /* the best stays */
    /* a kickdown (another gear: the revs jump against the road speed) ends the run where it was */
    md_dyno_reset(&d);
    for (int rpm = 2000; rpm <= 3000; rpm += 100) md_dyno_sample(&d, rpm, 300, rpm / 30.0);
    for (int rpm = 4500; rpm <= 6500; rpm += 100) md_dyno_sample(&d, rpm, 300, rpm / 50.0);
    for (int i = 0; i < 2; ++i) md_dyno_sample(&d, 6500, -20, 130);
    assert(d.runs == 1 && d.last.rpm0 >= 4500 && d.last.rpm1 == 6500);
    assert(near(md_kw_to_hp(100), 134.102208956));

    /* Engine Health (2026-12-19): the helper's lines (src/mdrive_health_worker.c) */
    {
        static const char *const lines[] = {
            "V misfire 1 0", "V misfire 2 2", "V misfire 3 0", "V misfire 4 -", "V misfire 5 0", "V misfire 6 0",
            "V mil 12.34", "V band coolant 0 91.0", "V band coolant 1 8.0", "V band coolant 2 1.0",
            "V band coolant 3 0.0", "V band coolant 4 0.0", "V band oil 0 18.0", "V band oil 1 79.0", "V band oil 2 3.0",
            "V band oil 3 -", "V band gearbox 0 20.0", "V band gearbox 1 10.0", "V band gearbox 2 5.0",
            "V band gearbox 3 3.0", "V band gearbox 4 2.0", "nonsense", "V band oil 9 5.0", "OK"};
        md_health h;
        unsigned i;
        md_health_clear(&h);
        assert(!h.ok && !h.any && h.misfire[0] == -1 && h.mil_km < 0 && !h.cylinders && MD_CYL == 12);
        for (i = 0; i < sizeof lines / sizeof *lines; ++i) md_health_line(&h, lines[i]);
        md_health_finish(&h);
        assert(h.ok && h.any);
        assert(h.misfire[1] == 2 && h.misfire[0] == 0 && h.misfire[3] == -1 && h.cylinders == 6);
        assert(near(h.mil_km, 12.34));
        assert(near(h.band[MD_COOLANT][0], 91.0) && h.group_ok[MD_COOLANT]);
        assert(!h.group_ok[MD_OIL]);                        /* one band unknown */
        assert(!h.group_ok[MD_GEARBOX]);                    /* adds up to 40 %: not these bands (a diesel?) */
        assert(md_band_count[MD_COOLANT] == 5 && md_band_count[MD_OIL] == 4 && md_band_count[MD_GEARBOX] == 5);
        assert(md_health_bad_band(MD_COOLANT, 4) && md_health_bad_band(MD_OIL, 3));
        assert(!md_health_bad_band(MD_COOLANT, 3) && !md_health_bad_band(MD_GEARBOX, 4));
        md_health_clear(&h);
        md_health_line(&h, "ERROR no reply");
        md_health_finish(&h);
        assert(!h.ok && !h.any);
        md_health_clear(&h);
        for (i = 0; i < 6; ++i) md_health_line(&h, "V misfire 1 -");
        md_health_line(&h, "OK");
        md_health_finish(&h);
        assert(h.ok && !h.any);                             /* answered, but nothing to show */
        md_health_clear(&h);                                /* a V8: its eighth cylinder's line says how many */
        md_health_line(&h, "V misfire 8 3");
        md_health_line(&h, "V misfire 13 1");               /* never more than 12 */
        md_health_line(&h, "OK");
        md_health_finish(&h);
        assert(h.cylinders == 8 && h.misfire[7] == 3 && h.any);
    }

    /* A recording's summary (2026-12-26): the peaks of its rows, kept while they
     * are written, one short line each in a small file. The recording itself is never read back. */
    {
        md_rec r;
        md_rec_in in;
        md_rec_peaks got[5];
        char line[MD_REC_LINE], file[8 * MD_REC_LINE];
        int i;
        md_rec_start(&r, 7);
        assert(r.p.number == 7 && near(r.p.v[MD_REC_LENGTH], 0) && !md_has(r.p.v[MD_REC_SPEED]) && !md_has(r.p.v[MD_REC_KW]));
        in.seconds = 0.2;                       /* a row with nothing known: only the length moves */
        in.g_lat = in.g_lon = in.nm = in.rpm = in.speed = in.boost = in.oil = MD_NONE;
        in.offset = 0;                          /* where the row is in the file: not known here (Replay, below) */
        md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_LENGTH], 0.2));
        for (i = MD_REC_SPEED; i < MD_REC_VALUES; ++i) assert(!md_has(r.p.v[i]));
        in.seconds = 0.4; in.g_lat = 0.5; in.g_lon = -1.0; in.nm = 350; in.rpm = 4200; in.speed = 120; in.boost = 1.2; in.oil = 104;
        md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_SPEED], 120) && near(r.p.v[MD_REC_RPM], 4200) && near(r.p.v[MD_REC_BOOST], 1.2) && near(r.p.v[MD_REC_OIL], 104));
        assert(near(r.p.v[MD_REC_KW], 0) && near(r.p.v[MD_REC_RIGHT], 0));   /* known, but a peak needs three rows (as the Dyno and G-Force) */
        in.seconds = 0.6; md_rec_row(&r, &in);
        in.seconds = 0.8; md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_RIGHT], 0.5) && near(r.p.v[MD_REC_BRAKE], 1.0) && near(r.p.v[MD_REC_LEFT], 0) && near(r.p.v[MD_REC_ACCEL], 0));
        assert(near(r.p.v[MD_REC_KW], md_power_kw(350, 4200)) && near(r.p.v[MD_REC_NM], 350));
        in.seconds = 1.0; in.nm = 1900; in.g_lat = -4; in.speed = 60; in.oil = 90; in.rpm = 3000;   /* one odd row: no peak; lower values lower nothing */
        md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_NM], 350) && near(r.p.v[MD_REC_LEFT], 0) && near(r.p.v[MD_REC_SPEED], 120) && near(r.p.v[MD_REC_OIL], 104));
        assert(near(r.p.v[MD_REC_RPM], 4200) && near(r.p.v[MD_REC_LENGTH], 1.0));
        in.seconds = 1.2; in.nm = 350; in.g_lat = 0.5; in.oil = MD_NONE; in.boost = MD_NONE;   /* a value that stops coming keeps its peak */
        md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_OIL], 104) && near(r.p.v[MD_REC_BOOST], 1.2));
        /* its line: number, then seconds, km/h, kW, Nm, g left right accel brake, rpm, bar, C, and Replay's start */
        assert(md_rec_line(&r.p, line, sizeof line) == (int)strlen(line));
        assert(!strcmp(line, "7 1.20 120.00 153.94 350.00 0.00 0.50 0.00 1.00 4200.00 1.20 104.00 0\n"));
        assert(md_rec_load(line, got, 5) == 1 && got[0].number == 7 && fabs(got[0].v[MD_REC_KW] - 153.94) < 1e-9 && near(got[0].v[MD_REC_OIL], 104));
        assert(md_rec_line(&r.p, line, 20) == 0);   /* no room: nothing, never half a line */

        /* standing still and overrun are not power (the Dyno's rules); an unknown road speed is not "standing" */
        md_rec_start(&r, 8);
        in.seconds = 1; in.g_lat = in.g_lon = MD_NONE; in.nm = 60; in.rpm = 3000; in.speed = 0; in.boost = -0.6; in.oil = -12;
        for (i = 0; i < 4; ++i) md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_KW], 0) && near(r.p.v[MD_REC_NM], 0) && !md_has(r.p.v[MD_REC_LEFT]));
        assert(near(r.p.v[MD_REC_OIL], -12) && near(r.p.v[MD_REC_BOOST], -0.6));   /* below zero is a value too */
        in.speed = 80; in.nm = -35;
        for (i = 0; i < 4; ++i) md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_KW], 0));
        in.speed = MD_NONE; in.nm = 60;
        for (i = 0; i < 4; ++i) md_rec_row(&r, &in);
        assert(near(r.p.v[MD_REC_NM], 60) && near(r.p.v[MD_REC_KW], md_power_kw(60, 3000)));
        assert(md_rec_line(&r.p, line, sizeof line) && !strcmp(line, "8 1.00 80.00 18.85 60.00 - - - - 3000.00 -0.60 -12.00 0\n"));
        assert(md_rec_load(line, got, 5) == 1 && !md_has(got[0].v[MD_REC_LEFT]) && near(got[0].v[MD_REC_OIL], -12));

        /* the file: every kept recording's line; five of the longest stay under 1 KB */
        file[0] = 0;
        for (i = 0; i < 5; ++i) {
            int k;
            r.p.number = 999995 + i;
            for (k = 0; k < MD_REC_VALUES; ++k) r.p.v[k] = 99999.994;
            r.p.offset = 9999999;
            assert(md_rec_line(&r.p, line, sizeof line) > 0 && strlen(line) < MD_REC_LINE);
            strcat(file, line);
        }
        assert(strlen(file) < 1024 && md_rec_load(file, got, 5) == 5 && got[4].number == 999999 && near(got[4].v[MD_REC_OIL], 99999.99));
        r.p.v[MD_REC_OIL] = 1e7;                /* nothing a car gives: written as not known, the line stays short */
        assert(md_rec_line(&r.p, line, sizeof line) && !strcmp(line + strlen(line) - 11, " - 9999999\n"));
        r.p.offset = 10000000;                  /* nor is a place past any recording (2 MB): from the start */
        assert(md_rec_line(&r.p, line, sizeof line) && !strcmp(line + strlen(line) - 5, " - 0\n"));
        r.p.offset = -1;
        assert(md_rec_line(&r.p, line, sizeof line) && !strcmp(line + strlen(line) - 5, " - 0\n"));
        assert(md_rec_load("", got, 5) == 0);
        /* strict: anything that is not exactly our lines means a damaged file, and nothing of it is used */
        {
            static const char *const bad[] = {
                "7 1 2 3 4 5 6 7 8 9 10 11 0",                     /* cut before the line's end */
                "7 1 2 3 4 5 6 7 8 9 10 0\n",                      /* a value short */
                "7 1 2 3 4 5 6 7 8 9 10 11 0 12\n",                /* one too many */
                "7 1 2 3 4 5 6 7 8 9 10 x 0\n", "7 1 2 3 4 5 6 7 8 9 10 nan 0\n", "7 1 2 3 4 5 6 7 8 9 10 1e3 0\n",
                "7 1 2 3 4 5 6 7 8 9 10 +1 0\n", "7 1 2 3 4 5 6 7 8 9 10 1. 0\n", "7 1 2 3 4 5 6 7 8 9 10 .5 0\n",
                "7 1 2 3 4 5 6 7 8 9 10 -- 0\n", "7 1 2 3 4 5 6 7 8 9 10 100000.00 0\n", "7 1 2 3 4 5 6 7 8 9 10 0.000000001 0\n",
                "7  1 2 3 4 5 6 7 8 9 10 11 0\n", " 7 1 2 3 4 5 6 7 8 9 10 11 0\n", "7 1 2 3 4 5 6 7 8 9 10 11 0 \n",
                "7 1 2 3 4 5 6 7 8 9 10 11 0\r\n", "0 1 2 3 4 5 6 7 8 9 10 11 0\n", "-7 1 2 3 4 5 6 7 8 9 10 11 0\n",
                "1000000 1 2 3 4 5 6 7 8 9 10 11 0\n", "07 1 2 3 4 5 6 7 8 9 10 11 0\n", "- 1 2 3 4 5 6 7 8 9 10 11 0\n",
                "7 1 2 3 4 5 6 7 8 9 10 11 0\n\n",
                "7 1 2 3 4 5 6 7 8 9 10 11 0\n7 1 2 3 4 5 6 7 8 9 10 11 0\n",   /* the same recording twice */
                "7 1 2 3 4 5 6 7 8 9 10 11 0\n8 1 2 3 4 5 6 7 8 9 10 11 0\ngarbage\n",
                "1 - - - - - - - - - - - 0\n2 - - - - - - - - - - - 0\n3 - - - - - - - - - - - 0\n4 - - - - - - - - - - - 0\n"
                "5 - - - - - - - - - - - 0\n6 - - - - - - - - - - - 0\n",   /* more lines than recordings are kept */
                /* Replay's start: whole bytes, nothing else */
                "7 1 2 3 4 5 6 7 8 9 10 11 07\n", "7 1 2 3 4 5 6 7 8 9 10 11 -1\n", "7 1 2 3 4 5 6 7 8 9 10 11 1.5\n",
                "7 1 2 3 4 5 6 7 8 9 10 11 12345678\n", "7 1 2 3 4 5 6 7 8 9 10 11 -\n", "7 1 2 3 4 5 6 7 8 9 10 11 \n",
                "7 1 2 3 4 5 6 7 8 9 10 11 0x10\n",
                /* the lines before Replay had no start (no released version wrote them): not ours, ignored whole */
                "7 1 2 3 4 5 6 7 8 9 10 11\n", "7 1.20 120.00 153.94 350.00 0.00 0.50 0.00 1.00 4200.00 1.20 104.00\n",
                "7 1 2 3 4 5 6 7 8 9 10 11 0\n8 - - - - - - - - - - -\n"};
            unsigned b;
            for (b = 0; b < sizeof bad / sizeof *bad; ++b) assert(md_rec_load(bad[b], got, 5) == -1);
            assert(md_rec_load("7 1 2 3 4 5 6 7 8 9 10 11 0\n8 - - - - - - - - - - - 2097152\n", got, 5) == 2 && got[1].number == 8);
            assert(got[0].offset == 0 && got[1].offset == 2097152);
        }
    }

    /* Replay's start (2026-12-26): each row comes with its place in the file, and the summary keeps the
     * place of the row MD_REC_BACK rows (5 s) before the best finished run's peak power. */
    {
        md_rec r;
        md_rec_in in;
        md_rec_peaks got[5];
        char line[MD_REC_LINE];
        int i;
        md_rec_start(&r, 3);
        assert(r.p.offset == 0);
        in.g_lat = in.g_lon = in.boost = in.oil = MD_NONE;
        in.nm = 100; in.rpm = 2000; in.speed = 40;                       /* gentle driving, rows 0-39: no run, no start */
        for (i = 0; i < 40; ++i) { in.seconds = i * 0.2; in.offset = 100 + i * 50; md_rec_row(&r, &in); }
        assert(r.p.offset == 0);
        in.nm = 300;                                                     /* a pull in one gear, rows 40-52: 2000 to 5000 rpm */
        for (i = 40; i <= 52; ++i) {
            in.seconds = i * 0.2; in.offset = 100 + i * 50; in.rpm = 2000 + (i - 40) * 250; in.speed = in.rpm / 50;
            md_rec_row(&r, &in);
        }
        assert(r.p.offset == 0 && r.d.runs == 0);                        /* not finished yet */
        in.nm = -35;                                                     /* lift off (row 53): the run ends and is the best */
        in.seconds = 53 * 0.2; in.offset = 100 + 53 * 50; md_rec_row(&r, &in);
        assert(r.d.runs == 1 && near(r.d.best.peak_kw, md_power_kw(300, 5000)));
        assert(r.p.offset == 100 + (52 - MD_REC_BACK) * 50);             /* 25 rows before row 52, where its power peaked */
        in.nm = 200;                                                     /* a weaker run moves nothing */
        for (i = 54; i <= 70; ++i) {
            in.seconds = i * 0.2; in.offset = 100 + i * 50; in.rpm = 2000 + (i - 54) * 250; in.speed = in.rpm / 50;
            if (i > 66) in.nm = -35;
            md_rec_row(&r, &in);
        }
        assert(r.d.runs == 2 && r.p.offset == 100 + (52 - MD_REC_BACK) * 50);
        in.nm = 350;                                                     /* a stronger one does; a standing row counts as a row */
        for (i = 71; i <= 90; ++i) {
            in.seconds = i * 0.2; in.offset = 100 + i * 50; in.rpm = 2000 + (i - 71) * 250; in.speed = i == 80 ? 0 : in.rpm / 50;
            if (i > 83) { in.nm = -35; in.rpm = 5000; }
            md_rec_row(&r, &in);
        }
        assert(r.d.runs == 3 && near(r.d.best.peak_kw, md_power_kw(350, 5000)) && r.p.offset == 100 + (83 - MD_REC_BACK) * 50);
        assert(md_rec_line(&r.p, line, sizeof line) && !strcmp(line + strlen(line) - 6, " 3000\n"));
        assert(md_rec_load(line, got, 5) == 1 && got[0].offset == 3000);
        /* a run in a recording's first rows: from its first row */
        md_rec_start(&r, 4);
        in.nm = 300;
        for (i = 0; i <= 14; ++i) {
            in.seconds = i * 0.2; in.offset = 148 + i * 50; in.rpm = 2000 + (i > 12 ? 12 : i) * 250; in.speed = in.rpm / 50;
            if (i > 12) in.nm = -35;
            md_rec_row(&r, &in);
        }
        assert(r.d.runs == 1 && r.p.offset == 148);
        /* rows whose place is not known: no start */
        md_rec_start(&r, 5);
        in.nm = 300; in.offset = 0;
        for (i = 0; i <= 14; ++i) {
            in.seconds = i * 0.2; in.rpm = 2000 + (i > 12 ? 12 : i) * 250; in.speed = in.rpm / 50;
            if (i > 12) in.nm = -35;
            md_rec_row(&r, &in);
        }
        assert(r.d.runs == 1 && r.p.offset == 0);
    }

    /* Replay reads a recording back one row at a time: the first six cells (seconds, G sideways, G forward, torque,
     * engine speed, road speed) of a whole row of sixteen; an empty cell is "not known". Anything else is no row. */
    {
        md_rec_in in;
        unsigned b;
        static const char *const bad[] = {
            "seconds,g_sideways,g_forward,torque_nm,rpm_car,speed_car_kmh,Boost_bar,Engine_RPM_rpm,Speed_km_h,Intake_air_C,"
            "Coolant_C,Oil_temp_C,Throttle_pct,Timing_deg,AFR,Voltage_V",   /* the names' line */
            "", "12.4", "12.4,0.10,-0.20,350.00,42",                       /* cut short (a power cut) */
            "12.4,0.10,-0.20,350.00,4200.00,120.00,,,,,,,,,",               /* a cell short */
            "12.4,0.10,-0.20,350.00,4200.00,120.00,,,,,,,,,,,",             /* a cell too many */
            ",0.10,-0.20,350.00,4200.00,120.00,,,,,,,,,,",                  /* no time */
            "x,0.10,-0.20,350.00,4200.00,120.00,,,,,,,,,,", "12.4,nan,-0.20,350.00,4200.00,120.00,,,,,,,,,,",
            "12.4,0.10,-0.20,1e3,4200.00,120.00,,,,,,,,,,", "12.4,0.10,-0.20,350.00,4200.00 ,120.00,,,,,,,,,,",
            "12.4,0.10,-0.20,350.00,4200.00,-,,,,,,,,,,", "12.4,0.10,-0.20,350.00,123456.00,120.00,,,,,,,,,,",
            "12.4 0.10 -0.20 350.00 4200.00 120.00"};
        assert(md_replay_row("12.4,0.10,-0.20,350.00,4200.00,120.00,1.20,4200.00,120.00,31.00,95.00,104.00,45.00,12.50,12.80,13.90", &in));
        assert(near(in.seconds, 12.4) && near(in.g_lat, 0.1) && near(in.g_lon, -0.2) && near(in.nm, 350) && near(in.rpm, 4200) && near(in.speed, 120));
        assert(md_replay_row("0.2,,,,,,,,,,,,,,,", &in) && near(in.seconds, 0.2));
        assert(!md_has(in.g_lat) && !md_has(in.g_lon) && !md_has(in.nm) && !md_has(in.rpm) && !md_has(in.speed));
        assert(md_replay_row("5400.0,,,-35.00,3000.00,,,,,,,,,,,13.90", &in) && near(in.seconds, 5400) && near(in.nm, -35) && near(in.rpm, 3000) && !md_has(in.speed));
        for (b = 0; b < sizeof bad / sizeof *bad; ++b) assert(!md_replay_row(bad[b], &in));
    }

    puts("mdrive core: ok");
    return 0;
}
