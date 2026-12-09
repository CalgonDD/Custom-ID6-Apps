/* See mgf_proto.h. MIT notice: the feature table is iDriveDeck's (9ded391), see THIRD_PARTY_NOTICES. */
#include "mgf_proto.h"
#include <stdio.h>
#include <string.h>

struct feature {
    const char *name;
    unsigned did, address[2], size, min, max, read_multiplier;
};
/* iDriveDeck mg_flasher_worker.c features[] (the first ten rows). */
static const struct feature features[MGF_FEATURE_COUNT] = {
    {"map", 0x6945, {0x5180F606, 0x60107F32}, 2, 0, 4, 1},
    {"burbles", 0x6946, {0x5180F66A, 0x60107F67}, 1, 0, 5, 1},
    {"cooling", 0x6947, {0x5180F6A1, 0x60107F98}, 1, 0, 1, 1},
    {"antilag", 0x6948, {0x5180F5DA, 0x60107F1A}, 2, 15, 60, 200},
    {"exhaust", 0x6949, {0x5180F675, 0x60107F6F}, 1, 0, 2, 1},
    {"valet", 0x694A, {0x5180F6F5, 0x60107FC7}, 1, 0, 1, 1},
    {"ethanol-enable", 0x694B, {0x5180F691, 0x60107F8B}, 1, 0, 1, 1},
    {"ethanol-value", 0x694C, {0x5180F5FC, 0x60107F26}, 2, 0, 100, 200},
    {"radiator", 0x694E, {0, 0xB0007345}, 1, 0, 2, 1},
    {"ethanol-content", 0, {0x5180F5FE, 0x60107F28}, 2, 0, 100, 1},
};
static const unsigned active_did[2] = {0x5180F5D4, 0x60107F14};

int mgf_load_profile(const char *path) {
    char line[32];
    int valid;
    FILE *file = fopen(path, "rb");
    if (!file) return -1;
    valid = fgets(line, sizeof line, file) != NULL && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!valid) return -1;
    if (!strcmp(line, "MGF73 GEN1\n")) return 0;
    if (!strcmp(line, "MGF73 GEN2\n")) return 1;
    return -1;
}

int mgf_feature_for(const char *option) {
    int i;
    if (strncmp(option, "--", 2)) return -1;
    for (i = 0; i < MGF_FEATURE_COUNT; ++i)
        if (features[i].did && !strcmp(option + 2, features[i].name)) return i;
    return -1;
}
const char *mgf_name(enum mgf_feature f) { return (unsigned)f < MGF_FEATURE_COUNT ? features[f].name : "?"; }
unsigned mgf_did(enum mgf_feature f) { return (unsigned)f < MGF_FEATURE_COUNT ? features[f].did : 0; }
int mgf_value_ok(enum mgf_feature f, unsigned v) {
    return mgf_did(f) && v >= features[f].min && v <= features[f].max;
}

static size_t read_at(unsigned a, unsigned size, unsigned char *out) {
    const unsigned char r[] = {0x23, 0x14, (unsigned char)(a >> 24), (unsigned char)(a >> 16), (unsigned char)(a >> 8),
                               (unsigned char)a, (unsigned char)size};
    memcpy(out, r, sizeof r);
    return sizeof r;
}
size_t mgf_req_read(int gen, enum mgf_feature f, unsigned char *out) {
    if ((unsigned)f >= MGF_FEATURE_COUNT || gen < 0 || gen > 1 || !features[f].address[gen]) return 0;
    return read_at(features[f].address[gen], features[f].size, out);
}
size_t mgf_req_echo(int gen, unsigned char *out) { return gen < 0 || gen > 1 ? 0 : read_at(active_did[gen], 2, out); }

static int decode(int gen, unsigned size, const unsigned char *r, size_t n, unsigned *raw) {
    if (n != size + 1 || r[0] != 0x63) return 0;
    *raw = size == 1 ? r[1] : gen == 0 ? ((unsigned)r[1] << 8) | r[2] : ((unsigned)r[2] << 8) | r[1];
    return 1;
}
int mgf_decode(int gen, enum mgf_feature f, const unsigned char *r, size_t n, unsigned *raw) {
    return (unsigned)f < MGF_FEATURE_COUNT && decode(gen, features[f].size, r, n, raw);
}
int mgf_decode_echo(int gen, const unsigned char *r, size_t n, unsigned *raw) { return decode(gen, 2, r, n, raw); }

int mgf_valid(enum mgf_feature f, unsigned raw) {
    const struct feature *x;
    if ((unsigned)f >= MGF_FEATURE_COUNT) return 0;
    x = &features[f];
    if (f == MGF_ANTILAG && raw % 2) return 0;
    return raw >= x->min * x->read_multiplier && raw <= x->max * x->read_multiplier;
}

size_t mgf_req_write(enum mgf_feature f, unsigned value, unsigned char *out) {
    unsigned hi, lo;
    if (!mgf_value_ok(f, value)) return 0;
    hi = features[f].did >> 8;
    lo = features[f].did & 0xFF;
    out[0] = 0x2E;
    out[1] = (unsigned char)hi;
    out[2] = (unsigned char)lo;
    out[3] = (unsigned char)value;
    out[4] = (unsigned char)(hi + lo + value);
    return 5;
}
unsigned mgf_verify_raw(enum mgf_feature f, unsigned value) {
    return (unsigned)f < MGF_FEATURE_COUNT ? value * features[f].read_multiplier : 0;
}
