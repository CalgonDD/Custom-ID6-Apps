/* src/cbs_read.h: the module-family table and the 12-byte item decode (service intervals probe, 2026-12-10).
 * The item bytes here are made up; the layout is from SERVICE_RESET_FACTS_2026-12-10.md, not yet seen on a car. */
#include "cbs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void contains(const char *text, const char *part) {
    if (!strstr(text, part)) { printf("FAIL: \"%s\" not in \"%s\"\n", part, text); ++failures; }
}

/* MService resets (2026-12-12): table additions, reset bytes, owners, parse, "did it take". */
static void reset_checks(void) {
    static const unsigned dme8ff[] = {0x0F2422, 0x0F2424, 0x0F2426, 0x0F2428, 0x0F2429, 0x0F242A, 0x0F242C,
                                      0x0F242E, 0x0F25A0, 0x0F25A2, 0x0F26B4, 0x0F26E0};
    unsigned char f150[6] = {0x62, 0xF1, 0x50, 0, 0, 0}, r[15];
    struct cbs_item it[4], b = {1, 300, 1, 0, 3, 0x50, 6, 2026}, a;
    const unsigned char rep[3 + 24 + 5] = {0x62, 0x10, 0x01,
        0x01, 0x01, 0x2C, 0x31, 0x03, 0x50, 0, 0x06, 0x1A, 0, 0, 0,
        0x03, 0x00, 0x00, 0x02, 0x01, 0x64, 0, 0x0F, 0x3F, 0, 0, 0,
        9, 9, 9, 9, 9};
    const unsigned char bad[] = {0x62, 0x10, 0x02};
    size_t i;
    for (i = 0; i < sizeof dme8ff / sizeof dme8ff[0]; ++i) {
        const struct cbs_family *f;
        f150[3] = (unsigned char)(dme8ff[i] >> 16); f150[4] = (unsigned char)(dme8ff[i] >> 8);
        f150[5] = (unsigned char)dme8ff[i];
        f = cbs_family_of(f150, 6);
        CHECK(f && f->version == 6);
    }
    {   /* 2026-12-15: BMW's reset job is the same in these files as in the ones above (diesels, N55, S63, N63, DSC_10) */
        static const struct { unsigned index; int version; } more[] = {
            {0x0F1910, 5}, {0x0F13F0, 5}, {0x0F1A10, 5}, {0x0F1A20, 5}, {0x0F1BD0, 5}, {0x0F1740, 5}, {0x0F18A0, 5},
            {0x0F1920, 5}, {0x0F10A0, 5}, {0x0F17B0, 5}, {0x0F17B4, 5}, {0x0F17B8, 5}, {0x0F17BC, 5}, {0x0F1EF0, 5},
            {0x0F1F70, 5}, {0x0F1F80, 5}, {0x0F1F90, 5}, {0x0F1FA0, 5}, {0x0F1FE8, 6}, {0x0F1FF0, 6}, {0x0F1FF4, 6},
            {0x0F1FF8, 6}, {0x0F2670, 6}, {0x0F2674, 6}, {0x0F2678, 6}, {0x0F267C, 6}, {0x0F2850, 0}};
        for (i = 0; i < sizeof more / sizeof more[0]; ++i) {
            const struct cbs_family *f;
            f150[3] = (unsigned char)(more[i].index >> 16); f150[4] = (unsigned char)(more[i].index >> 8);
            f150[5] = (unsigned char)more[i].index;
            f = cbs_family_of(f150, 6);
            CHECK(f && f->version == more[i].version);
        }
    }
    CHECK(cbs_reset_request(0x01, 6, r) == 15 &&
          !memcmp(r, "\x2E\x10\x01\x01\x01\x64\x1F\x80\x00\x0F\xFF\x0F\x3F\xFF\x00", 15));
    CHECK(cbs_reset_request(0x02, 5, r) == 15 &&
          !memcmp(r, "\x2E\x10\x01\x01\x02\x64\x1F\x80\x00\x0F\xFF\xFF\xFF\xFF\x00", 15));
    CHECK(cbs_reset_request(0x01, 0, r) == 0);
    CHECK(cbs_reset_request(0x20, 6, r) == 0);
    CHECK(cbs_reset_request(0xFF, 6, r) == 0);
    CHECK(cbs_owner(0x01) == 0x12 && cbs_owner(0x0D) == 0x12 && cbs_owner(0x02) == 0x29 &&
          cbs_owner(0x06) == 0x29 && cbs_owner(0x03) == 0x60 && cbs_owner(0x64) == 0x60);
    CHECK(cbs_offered(0x23) && cbs_offered(0x0A) && !cbs_offered(0x05) && !cbs_offered(0x14) &&
          !cbs_offered(0xFF));
    CHECK(cbs_parse(rep, sizeof rep, it, 4) == 2);
    CHECK(it[0].id == 1 && it[0].value == 0x012C && it[0].unit == 1 && it[0].status == 3 && it[0].count == 3 &&
          it[0].avail == 0x50 && it[0].month == 6 && it[0].year == 2026);
    CHECK(it[1].id == 3 && it[1].month == 0 && it[1].year == 0);
    CHECK(cbs_parse(rep, sizeof rep, it, 1) == 1);
    CHECK(cbs_parse(bad, sizeof bad, it, 4) == 0);
    a = b; CHECK(!cbs_reset_took(&b, &a));
    a.avail = 0x64; CHECK(cbs_reset_took(&b, &a)); a = b;
    a.count = 4; CHECK(cbs_reset_took(&b, &a)); a = b;
    a.value = 1500; CHECK(cbs_reset_took(&b, &a));
}

int main(void) {
    char line[320];
    /* the owner's car, 18 Nov scan: cluster, engine, DSC */
    const unsigned char kombi[] = {0x62, 0xF1, 0x50, 0x0F, 0x16, 0x3A};
    const unsigned char dme[] = {0x62, 0xF1, 0x50, 0x0F, 0x24, 0x28};
    const unsigned char dsc[] = {0x62, 0xF1, 0x50, 0x0F, 0x18, 0x60};
    const unsigned char unknown[] = {0x62, 0xF1, 0x50, 0x0A, 0x1B, 0x2C};
    const unsigned char wrong[] = {0x62, 0xF1, 0x51, 0x0F, 0x16, 0x3A};
    const struct cbs_family *f;

    f = cbs_family_of(kombi, sizeof kombi);
    CHECK(f && !strcmp(f->name, "KOMBRDCT") && f->version == 6);
    f = cbs_family_of(dme, sizeof dme);
    CHECK(f && !strcmp(f->name, "DME8FF_R") && f->version == 6);
    f = cbs_family_of(dsc, sizeof dsc);
    CHECK(f && !strcmp(f->name, "DSC_25") && f->version == 5);
    CHECK(cbs_family_of(unknown, sizeof unknown) == 0);
    CHECK(cbs_family_of(wrong, sizeof wrong) == 0);
    CHECK(cbs_family_of(kombi, 5) == 0);

    {   /* oil: 1,234 x 10 km left, ok, count 3, 80 %, no due date, forecast 15,000 km / 24 months, shown (CBS 6) */
        const unsigned char oil[12] = {0x01, 0x04, 0xD2, 0x01, 0x03, 80, 15, 0x1F, 0x3F, 24, 0, 0};
        cbs_format_item(oil, 6, line, sizeof line);
        contains(line, "item 01 Engine oil: 12340 km left");
        contains(line, "status 0 ok");
        contains(line, "count 3");
        contains(line, "availability 80 %");
        contains(line, "due none");
        contains(line, "forecast 15000 km / 24 months, shown");
    }
    {   /* brake fluid: 18 days, due 06/2028, hidden, no forecasts */
        const unsigned char fluid[12] = {0x03, 0x00, 0x12, 0x02, 0x01, 100, 0xFF, 0x06, 28, 0xFF, 0, 0};
        cbs_format_item(fluid, 6, line, sizeof line);
        contains(line, "item 03 Brake fluid: 18 days left");
        contains(line, "due 06/2028");
        contains(line, "forecast none / none, hidden");
    }
    {   /* front pads on a CBS 5 module: % unit, no shown/hidden, data manipulated, availability invalid */
        const unsigned char pads[12] = {0x02, 0x00, 0x2D, 0x40, 0x21, 0xFF, 0xFF, 0x0F, 0x3F, 0xFF, 0, 0};
        cbs_format_item(pads, 5, line, sizeof line);
        contains(line, "item 02 Front brake pads: 45 % left");
        contains(line, "status 4 data manipulated");
        contains(line, "count 1");
        contains(line, "availability invalid (255)");
        CHECK(!strstr(line, "shown") && !strstr(line, "hidden"));
    }
    {   /* invalid unit, signal invalid, an unknown item number */
        const unsigned char odd[12] = {0x99, 0xFF, 0xFF, 0x8F, 0x1F, 0, 0, 0x0D, 5, 0, 0, 0};
        cbs_format_item(odd, 0, line, sizeof line);
        contains(line, "item 99 unknown item: invalid (unit F) left");
        contains(line, "status 8 signal invalid");
        contains(line, "due none");          /* month 13 is not a month */
    }
    CHECK(!strcmp(cbs_refusal_text(5), "vehicle moving"));
    CHECK(!strcmp(cbs_refusal_text(8), "car parked (Wohnen)"));
    CHECK(!strcmp(cbs_refusal_text(42), "unknown reason"));

    reset_checks();
    if (failures) { printf("cbs read: %d failure(s)\n", failures); return 1; }
    printf("cbs read: ok\n");
    return 0;
}
