/* The Vehicle-data probe (owner's request 2026-11-20): what the V850 already puts on MOST from CAN.
 * See most_vehicle.c. */
#ifndef MOST_VEHICLE_H
#define MOST_VEHICLE_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

/* Engine speed from the normal OBD route (rpm), or -1. Called about once a second from the probe's thread. */
typedef int (*vp_rpm_fn)(void *u);

/* Runs the probe and prints its report on stdout. listen_s: seconds to listen (nothing is sent on MOST). rpm may be
   NULL. stop is checked often; the probe ends early once it reads non-zero. Returns 0 when it ran. */
int vehicle_probe(unsigned listen_s, vp_rpm_fn rpm, void *rpm_u, const volatile sig_atomic_t *stop);

#endif
