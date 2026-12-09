/* MG Flasher Custom Code 7.3 - 7.3.4 live settings for MGFlasher: the request bytes and the checks. Pure, apart from
 * reading the profile file. The feature table (DIDs, addresses, ranges, multipliers) is copied from iDriveDeck
 * (MIT, commit 9ded391, native/src/workers/mg_flasher_worker.c); see THIRD_PARTY_NOTICES.
 * MGFlasher is not made or supported by MG Flasher. */
#ifndef MGF_PROTO_H
#define MGF_PROTO_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum mgf_feature { MGF_MAP, MGF_BURBLE, MGF_COOLING, MGF_ANTILAG, MGF_EXHAUST, MGF_VALET, MGF_ETHANOL_ENABLE,
                   MGF_ETHANOL_VALUE, MGF_RADIATOR, MGF_ETHANOL_CONTENT, MGF_FEATURE_COUNT };
enum { MGF_DME = 0x12, MGF_ECHO_CHECKSUM = 0x9696, MGF_ECHO_REJECTED = 0x6969 };

/* 0 Gen 1 (R0/R1), 1 Gen 2 (R4/F4), -1: the file is not exactly "MGF73 GEN1\n" / "MGF73 GEN2\n". */
int mgf_load_profile(const char *path);

/* The feature for a worker option ("--map" ... "--radiator"), or -1 (also for the read-only ethanol content). */
int mgf_feature_for(const char *option);
const char *mgf_name(enum mgf_feature f);   /* "map", "ethanol-value", ... */
unsigned mgf_did(enum mgf_feature f);       /* 0 for read-only features */
int mgf_value_ok(enum mgf_feature f, unsigned value);   /* a value the write may carry (min..max) */

/* 23 14 <address> <size> for the generation; 0 if the feature has no address there (Gen 1 radiator). */
size_t mgf_req_read(int gen, enum mgf_feature f, unsigned char *out);
/* The active-DID echo read: 23 14 <5180F5D4 | 60107F14> 02. */
size_t mgf_req_echo(int gen, unsigned char *out);
/* A positive read reply (63 + size bytes) to the raw value: Gen 1 big-endian, Gen 2 little-endian. 1, or 0. */
int mgf_decode(int gen, enum mgf_feature f, const unsigned char *reply, size_t n, unsigned *raw);
int mgf_decode_echo(int gen, const unsigned char *reply, size_t n, unsigned *raw);
/* 1 if a raw reading is in range (antilag: even, as upstream). */
int mgf_valid(enum mgf_feature f, unsigned raw);
/* 2E hi lo value (hi + lo + value) & FF; 0 for read-only features or a value out of range. */
size_t mgf_req_write(enum mgf_feature f, unsigned value, unsigned char *out);
/* The raw reading that confirms a write of value: value * the read multiplier. */
unsigned mgf_verify_raw(enum mgf_feature f, unsigned value);

#ifdef __cplusplus
}
#endif

#endif
