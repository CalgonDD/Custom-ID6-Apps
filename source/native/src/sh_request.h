/* NBT EVO service history request (RoutineControl 0xA081 on ECU 0x63).
 * Layout decoded from nbtevo.prg STEUERN_SERVICEHISTORY_ADD; see REQUEST_FORMAT.md. */
#ifndef SH_REQUEST_H
#define SH_REQUEST_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SH_ECU = 0x63,
    SH_MAX_ITEMS = 13,
    SH_DEALER_LEN = 7,
    SH_HEADER_LEN = 23,           /* through the item count */
    SH_ITEM_LEN = 8,
    SH_RECORD_HEAD = SH_HEADER_LEN - 4,   /* a stored record is the request without 31 01 A0 81 */
    SH_MAX_REQUEST = SH_HEADER_LEN + SH_MAX_ITEMS * SH_ITEM_LEN,
    SH_STATUS_DONE = 1,
    SH_STATUS_LATE = 2,
    SH_STATUS_INCOMPLETE = 3
};

typedef struct {
    unsigned char code;           /* service text code, e.g. 1 = engine oil */
    unsigned char status;         /* 1 done, 2 done late, 3 overdue */
    long rest_km;                 /* signed 32-bit on the wire */
    unsigned short rest_time;
} sh_item;

typedef struct {
    unsigned day, month, year;
    unsigned correction;          /* 0, or higher to correct an existing entry */
    unsigned long km;             /* always km */
    int bmw_dealer;               /* 1 BMW dealer, 0 independent */
    const char *dealer;           /* ASCII, first 7 bytes used, may be NULL */
    unsigned status;              /* overall: 1 done, 2 late, 3 incomplete */
    const sh_item *items;
    unsigned count;               /* 1..13 */
} sh_record;

/* One record as stored in /fs/sda1/opt/sys/servicehistory.bin. */
typedef struct {
    unsigned day, month, year, correction;
    unsigned long km;
    int bmw_dealer;
    char dealer[SH_DEALER_LEN + 1];   /* raw bytes, NUL added */
    unsigned status, count;
    sh_item items[SH_MAX_ITEMS];
} sh_entry;

typedef struct {
    unsigned code;
    const char *name;
} sh_item_name;

extern const sh_item_name sh_item_names[];
extern const unsigned sh_item_name_count;

/* Name for a code, or NULL. */
const char *sh_item_label(unsigned code);

/* Writes the UDS request to out (at least SH_MAX_REQUEST bytes).
 * Returns its length, or 0 if a field is out of range. */
size_t sh_build_add(const sh_record *record, unsigned char *out);

/* Checks a positive reply 71 01 A0 81 SS. Returns 1 and sets *status, or 0. */
int sh_parse_add_reply(const unsigned char *reply, size_t length, unsigned *status);

/* Reads one stored record from p (n bytes left). Returns the bytes it used (19 + 8 x items), or 0 when the
 * bytes are too short or the item count is 0 or over 13. */
size_t sh_parse_record(const unsigned char *p, size_t n, sh_entry *entry);

/* Parses "1,4,10" into codes. Returns the count, or 0 on a bad, unknown,
 * duplicate or too-long list. */
unsigned sh_parse_codes(const char *text, unsigned char *codes, unsigned capacity);

#ifdef __cplusplus
}
#endif

#endif
