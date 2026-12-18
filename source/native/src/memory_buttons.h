/* memory_buttons.h: lets iDrive's memory button preview show over our full-screen pictures (GitHub issue 49).
 * iDrive draws the preview in its own picture, which ours covers, and tells no app about it. The touches reach iDrive as
 * MOST 15.0C.C02 (8 bytes, one per button: 1 touched, 2 pressed), so a helper process asks for that (a Get, 5 times a
 * second) while the picture is wanted. A process of its own: without MOST, or if it dies, the picture is as before. */
#ifndef MEMORY_BUTTONS_H
#define MEMORY_BUTTONS_H

#include <stdint.h>

typedef struct { int fd, wanted; uint64_t aside_until; } memory_buttons;

/* Starts the helper: before any socket or thread is made. log: where it says what the car answers. */
void mb_start(memory_buttons *m, void (*log)(const char *text));
/* Every turn of the loop, with whether the picture is wanted: 1 = step aside, a memory button is touched. */
int mb_aside(memory_buttons *m, int wanted, uint64_t now_ms);

#endif
