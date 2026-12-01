/* The Vehicle-data probe (owner's request 2026-11-20): what the V850 already puts on MOST from CAN.
 * See most_vehicle.c. */
#ifndef MOST_VEHICLE_H
#define MOST_VEHICLE_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

/* Engine speed from the normal OBD route (rpm), or -1. Called about once a second from the probe's thread. */
typedef int (*vp_rpm_fn)(void *u);

/* Runs the probe and prints its report on stdout. listen_s: seconds per phase. subscribe: after listening,
   ask for the functions (Get + Notification Set) and listen again, then clear the notification. rpm may be
   NULL. stop is checked often; the probe ends early once it reads non-zero. Returns 0 when it ran. */
int vehicle_probe(unsigned listen_s, int subscribe, vp_rpm_fn rpm, void *rpm_u, const volatile sig_atomic_t *stop);

/* Packs MOST FktIDs (12 bits each, big-endian, a final half byte padded with 0). Returns the bytes written. */
size_t vp_pack_fktids(const uint16_t *fkt, size_t n, uint8_t *out, size_t cap);

#endif
