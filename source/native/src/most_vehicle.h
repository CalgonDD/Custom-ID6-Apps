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

/* MTyres step 1: listen listen_s, then one Get for each of 05.00.C01/C02/C09 not heard yet (never a Notification
   Set, issue 24), listen get_wait_s; prints TYRE lines and a TYRE result line. Returns 0 when it ran. */
int tyre_probe(unsigned listen_s, unsigned get_wait_s, const volatile sig_atomic_t *stop);

struct tyre_frame;
typedef void (*tyre_fn)(const struct tyre_frame *f, void *u);

/* MTyres app (src/mtyres_worker.c): each period_ms, one Get for each of 05.00.C01/C02/C09 that sent no Status in the
   last period, then fn with a frame (src/tyre_frame.h). Never a Notification Set. Returns 0 once stop is set, -1 if
   the DSI library or thread could not start. */
int tyre_watch(unsigned period_ms, tyre_fn fn, void *u, const volatile sig_atomic_t *stop);

/* Steering-wheel button (docs/superpowers/specs/2026-12-16-wheel-button-flap-design.md): every MOST message except
   Vehicle 05.00 goes to fn, under the listener's lock; fn is also called every 100 ms with p == NULL (a tick, for
   holds with no message during them). print: WHEEL registry and message lines on stdout. seconds 0: until stop.
   Sends nothing on MOST. Returns 0 when it ran, -1 if the DSI library, its thread or the MOST client never came. */
typedef void (*wheel_fn)(uint8_t fb, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *p, size_t n, uint64_t ms,
                         void *u);
int wheel_listen(unsigned seconds, wheel_fn fn, void *u, int print, const volatile sig_atomic_t *stop);

/* Big-endian 16-bit words from p (at most 4); returns how many whole words there were. */
size_t vp_tyre_words(const uint8_t *p, size_t n, uint16_t out[4]);


#endif
