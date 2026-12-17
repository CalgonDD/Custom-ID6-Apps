#ifndef FLAP_SETTINGS_H
#define FLAP_SETTINGS_H

#include <string.h>

/* MCodes-flap-settings, written by the installer beside mcodes-qnx only when a choice differs from the default:
   "resend=<seconds>" (how often a forced flap is sent again, 15-600) and "restart=keep|release" (whether iDrive
   starting puts a forced flap back or hands it to the car). One per line. No file, an unknown line or a value out of
   range keeps the default for that setting: re-send every 15 s, and keep. */
#define FLAP_RESEND_DEFAULT_S 15u
#define FLAP_RESEND_MIN_S 15u
#define FLAP_RESEND_MAX_S 600u

typedef struct {
    unsigned resend_s;
    int release_on_start;
} flap_settings;

static inline int flap_line_is(const char* line, size_t n, const char* want) {
    return n == strlen(want) && !strncmp(line, want, n);
}

static inline void flap_settings_parse(flap_settings* s, const char* text) {
    s->resend_s = FLAP_RESEND_DEFAULT_S;
    s->release_on_start = 0;
    while (text && *text) {
        const char* end = strchr(text, '\n');
        size_t n = end ? (size_t)(end - text) : strlen(text);
        const char* next = end ? end + 1 : text + n;
        if (n && text[n - 1] == '\r') --n;
        if (n > 7 && n <= 10 && !strncmp(text, "resend=", 7)) {
            unsigned value = 0;
            size_t i = 7;
            while (i < n && text[i] >= '0' && text[i] <= '9') value = value * 10u + (unsigned)(text[i++] - '0');
            if (i == n && value >= FLAP_RESEND_MIN_S && value <= FLAP_RESEND_MAX_S) s->resend_s = value;
        } else if (flap_line_is(text, n, "restart=release")) {
            s->release_on_start = 1;
        } else if (flap_line_is(text, n, "restart=keep")) {
            s->release_on_start = 0;
        }
        text = next;
    }
}

#endif
