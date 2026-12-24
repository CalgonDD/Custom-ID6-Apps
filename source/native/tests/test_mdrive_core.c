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

    puts("mdrive core: ok");
    return 0;
}
