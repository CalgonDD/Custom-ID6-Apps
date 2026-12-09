/* src/mgf_proto.c: MG Flasher Custom Code 7.3 live-setting requests and checks. Host test, no I/O except the profile
 * file. Values from iDriveDeck's mg_flasher_worker.c (MIT, 9ded391). */
#include "mgf_proto.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x)                                                                                                  \
    do {                                                                                                          \
        if (!(x)) {                                                                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);                                                  \
            ++failures;                                                                                           \
        }                                                                                                         \
    } while (0)
#define SAME(got, n, ...)                                                                                         \
    do {                                                                                                          \
        static const unsigned char want_[] = {__VA_ARGS__};                                                       \
        CHECK((n) == sizeof want_ && !memcmp(got, want_, sizeof want_));                                          \
    } while (0)

static void file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    fputs(text, f);
    fclose(f);
}

int main(void) {
    unsigned char out[16];
    unsigned raw = 0;
    size_t n;
    const char *p = "build/test-mgf-profile";

    /* Writes: 2E hi lo value (hi+lo+value)&FF */
    n = mgf_req_write(MGF_COOLING, 1, out);
    SAME(out, n, 0x2E, 0x69, 0x47, 0x01, 0xB1);
    n = mgf_req_write(MGF_ANTILAG, 30, out);
    SAME(out, n, 0x2E, 0x69, 0x48, 0x1E, 0xCF);
    CHECK(mgf_verify_raw(MGF_ANTILAG, 30) == 6000);
    CHECK(mgf_verify_raw(MGF_ETHANOL_VALUE, 85) == 17000);
    CHECK(mgf_verify_raw(MGF_MAP, 3) == 3);
    CHECK(mgf_req_write(MGF_ETHANOL_CONTENT, 1, out) == 0); /* read only */
    CHECK(mgf_value_ok(MGF_ANTILAG, 15) && mgf_value_ok(MGF_ANTILAG, 60) && !mgf_value_ok(MGF_ANTILAG, 61));
    CHECK(!mgf_value_ok(MGF_MAP, 5) && mgf_value_ok(MGF_BURBLE, 5) && !mgf_value_ok(MGF_EXHAUST, 3));

    /* Reads */
    n = mgf_req_read(1, MGF_MAP, out);
    SAME(out, n, 0x23, 0x14, 0x60, 0x10, 0x7F, 0x32, 0x02);
    n = mgf_req_read(0, MGF_COOLING, out);
    SAME(out, n, 0x23, 0x14, 0x51, 0x80, 0xF6, 0xA1, 0x01);
    CHECK(mgf_req_read(0, MGF_RADIATOR, out) == 0);
    n = mgf_req_read(1, MGF_RADIATOR, out);
    SAME(out, n, 0x23, 0x14, 0xB0, 0x00, 0x73, 0x45, 0x01);
    n = mgf_req_echo(0, out);
    SAME(out, n, 0x23, 0x14, 0x51, 0x80, 0xF5, 0xD4, 0x02);
    n = mgf_req_echo(1, out);
    SAME(out, n, 0x23, 0x14, 0x60, 0x10, 0x7F, 0x14, 0x02);

    /* Decoding: Gen 1 big-endian, Gen 2 little-endian */
    {
        static const unsigned char g1[] = {0x63, 0x00, 0x02}, g2[] = {0x63, 0x02, 0x00}, one[] = {0x63, 0x01};
        CHECK(mgf_decode(0, MGF_MAP, g1, 3, &raw) && raw == 2);
        CHECK(mgf_decode(1, MGF_MAP, g2, 3, &raw) && raw == 2);
        CHECK(mgf_decode(1, MGF_COOLING, one, 2, &raw) && raw == 1);
        CHECK(!mgf_decode(1, MGF_MAP, one, 2, &raw)); /* too short */
        CHECK(mgf_decode_echo(1, g2, 3, &raw) && raw == 2);
    }
    CHECK(mgf_valid(MGF_ANTILAG, 6000) && !mgf_valid(MGF_ANTILAG, 6001) && !mgf_valid(MGF_ANTILAG, 2000));
    CHECK(mgf_valid(MGF_MAP, 4) && !mgf_valid(MGF_MAP, 7));
    CHECK(mgf_valid(MGF_ETHANOL_VALUE, 17000) && !mgf_valid(MGF_ETHANOL_VALUE, 20200));
    CHECK(mgf_did(MGF_VALET) == 0x694A && mgf_did(MGF_ETHANOL_CONTENT) == 0);

    /* Options */
    CHECK(mgf_feature_for("--ethanol-value") == MGF_ETHANOL_VALUE && mgf_feature_for("--radiator") == MGF_RADIATOR);
    CHECK(mgf_feature_for("--ethanol-content") == -1 && mgf_feature_for("--nope") == -1);
    CHECK(!strcmp(mgf_name(MGF_ETHANOL_ENABLE), "ethanol-enable"));

    /* The profile file: exactly MGF73 GEN1\n or MGF73 GEN2\n */
    file(p, "MGF73 GEN1\n");
    CHECK(mgf_load_profile(p) == 0);
    file(p, "MGF73 GEN2\n");
    CHECK(mgf_load_profile(p) == 1);
    file(p, "MGF73 GEN2");
    CHECK(mgf_load_profile(p) == -1);
    file(p, "MGF73 GEN2\nx");
    CHECK(mgf_load_profile(p) == -1);
    file(p, "disabled\n");
    CHECK(mgf_load_profile(p) == -1);
    remove(p);
    CHECK(mgf_load_profile(p) == -1);

    if (failures) {
        fprintf(stderr, "mgf proto: %d failure(s)\n", failures);
        return 1;
    }
    puts("mgf proto: ok");
    return 0;
}
