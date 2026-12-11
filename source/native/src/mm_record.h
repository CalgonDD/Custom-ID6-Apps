/* M Memory's recorder (docs/superpowers/specs/2026-12-11-mmemory-design.md, Phase 1): read-only. */
#ifndef MM_RECORD_H
#define MM_RECORD_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* One status line for the worker's stdout: "M up", "M none", "A <FKT> <HEX>", "L <seconds left>", "E <text>". */
typedef void (*mm_line_fn)(void *u, const char *line);

/* Gets of 05.00 C72, CF3, C73, C74, C79, CF2, D05, one Notification Set for them, then logs every 05.00 message
   until seconds pass or *stop, and always sends the Notification Clear it set. 0 when it ran (even if nothing
   answered), -1 when MOST is not available. */
int mm_record(unsigned seconds, FILE *log, mm_line_fn out, void *u, const volatile sig_atomic_t *stop);

/* M1/M2 setup from a C72 (11 bytes) or CF3 (12 bytes) Status; the 1/2/3 meanings are not confirmed. */
struct mm_setup { int index, engine, chassis, steering; };
static inline int mm_setup_decode(unsigned fkt, const uint8_t *p, size_t n, struct mm_setup *s)
{
    if (fkt == 0xC72 && n >= 11) { s->index = p[3]; s->engine = p[5]; s->chassis = p[6]; s->steering = p[7]; return 1; }
    if (fkt == 0xCF3 && n >= 12) { s->index = p[0]; s->engine = p[3]; s->chassis = p[4]; s->steering = p[5]; return 1; }
    return 0;
}

#endif
