/* bootmod3 CustomROM requests for BM3: the marker matcher and every request's bytes. Pure: no I/O.
 * The bytes and the marker layouts follow iDriveDeck (MIT, commit 9ded391: native/src/workers/bootmod3_suite_worker.c
 * and entrynav/src/bm3.c), itself from idrive7-apps BM3 Live (MIT, ezl0l) and cauliflowermossgrape (MIT).
 * See THIRD_PARTY_NOTICES. BM3 is not made or supported by bootmod3. */
#ifndef BM3_PROTO_H
#define BM3_PROTO_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { BM3_MARKER_SIZE = 255, BM3_DME = 0x12, BM3_BURBLE_TABLE = 24, BM3_MAX_REQUEST = 7 + BM3_BURBLE_TABLE };

/* The four DME addresses the marker may sit at, tried in this order. */
extern const unsigned char bm3_marker_addresses[4][4];

/* 1 if the 255 bytes carry a bootmod3 marker at all (BM3_ at 0, #DSTBM3_, or the older text form's BM3_R). */
int bm3_has_marker(const unsigned char *marker);
/* The ROM row named by the marker: its index, -1 for none, -2 when it names more than one. */
int bm3_match(const unsigned char *marker);
/* S55 (MEVD17.2.G, issue 71): the four addresses read FF; the marker comes from 31 01 02 05 + one 8-byte software module
 * of the DME's own list, in the reply after 71 01 02 05 FF. Found by iDriveDeck's PR 252 on an F83 and an F82 M4. */
enum { BM3_SOFTWARE_SIZE = 8 };
/* The software modules (class 08) of a whole 62 F1 01 reply, at most max; how many. */
int bm3_s55_software(const unsigned char *reply, size_t n, unsigned char out[][BM3_SOFTWARE_SIZE], int max);
size_t bm3_req_s55_marker(const unsigned char software[BM3_SOFTWARE_SIZE], unsigned char *out);
int bm3_s55_has_marker(const unsigned char *marker);
/* An N55 marker whose ROM is not known: the read of the map byte at place i (0, 1: the N55 rows' two map places),
 * for the log only; 0 when the marker is no N55's or i is past the last. */
size_t bm3_req_n55_probe(const unsigned char *marker, int i, unsigned char *out);
/* The ROM row, -1 for a ROM whose addresses are not known. */
int bm3_s55_match(const unsigned char *marker, const unsigned char software[BM3_SOFTWARE_SIZE]);
unsigned bm3_profile_count(void);
const char *bm3_rom(int profile);

/* Marker reads. Each returns its length. */
size_t bm3_req_plain_read(const unsigned char addr[4], unsigned char *out); /* 23 14 a0..a3 FF */
size_t bm3_req_define(const unsigned char addr[4], unsigned char *out);     /* 2C 02 F3 01 24 a0..a3 00 FF */
size_t bm3_req_clear(unsigned char *out);                                    /* 2C 03 F3 01 */
size_t bm3_req_read_f301(unsigned char *out);                                /* 22 F3 01 */
/* 1 for the NRCs after which the next way (define, then the next address) is tried: 11 12 13 31 7E 7F. */
int bm3_fallthrough_nrc(unsigned nrc);

/* Memory write: sid 14 a0..a3 n bytes. 0 if n is 0 or over BM3_BURBLE_TABLE. */
size_t bm3_req_write(unsigned char sid, const unsigned char addr[4], const unsigned char *bytes, unsigned n,
                     unsigned char *out);
/* Memory read: 23 14 a0..a3 n. */
size_t bm3_req_read(const unsigned char addr[4], unsigned n, unsigned char *out);
/* How many of the positive reply's first bytes to check: 1 (sid+40) for 3D, 2 (7E 3D) for 3E. */
unsigned bm3_write_ack_size(int profile);
/* The positive write reply's first byte: sid + 0x40. */
unsigned char bm3_write_ack(int profile);

/* Map slot 1..4: write {slot-1, 1} at the row's map address. 0 if the row or slot is out of range. */
size_t bm3_req_map(int profile, unsigned slot, unsigned char *out);
size_t bm3_req_map_read(int profile, unsigned char *out); /* 23 14 <map> 01; the reply 63 SS has slot SS+1 */

/* Burbles, preset 0 (off) .. 3 (levels 4, 8, 12). */
int bm3_burbles_ok(int profile); /* the row has burble addresses and a usable factor */
void bm3_burble_table(int profile, unsigned preset, unsigned char table[BM3_BURBLE_TABLE]);
size_t bm3_req_burble_enable(int profile, int on, unsigned char *out);
size_t bm3_req_burble_timing(int profile, unsigned preset, unsigned char *out);
size_t bm3_req_burble_enable_read(int profile, unsigned char *out);
size_t bm3_req_burble_timing_read(int profile, unsigned char *out);

/* Exhaust flap 0 auto, 1 open, 2 closed (positive reply 6F 60 FD <out[3]>), and Active Sound (6E 5F FD).
 * bm3_req_flap_s55: open or closed as bootmod3's own app sends it to an S55 (iDriveDeck issue 42), after an NRC 13. */
size_t bm3_req_flap(unsigned mode, unsigned char *out);
size_t bm3_req_flap_s55(unsigned mode, unsigned char *out);
size_t bm3_req_sound(int on, unsigned char *out);

#ifdef __cplusplus
}
#endif

#endif
