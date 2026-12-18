#include "sh_request.h"

#include <stdlib.h>

/* Only the codes iDrive itself has been seen to name (owner's photo of the car's Service History page,
 * 2026-12-08: the car's record holds codes 1, 4, 11 and 16). iDrive's full code-to-name table lives in its
 * text archives, which are not on this PC; add a code only once iDrive has shown its name. */
const sh_item_name sh_item_names[] = {
    {1, "Engine oil"},
    {2, "Front brake pads"},   /* 2, 3, 6: BMW's ARG_WARTUNGSTEXT table (CIC/NBT/NBTEVO/HU_MGU .prg) */
    {3, "Brake fluid"},
    {4, "Microfilter"},
    {6, "Rear brake pads"},
    {11, "Air cleaner element"},
    {16, "Spark plugs"}
};
const unsigned sh_item_name_count = sizeof sh_item_names / sizeof sh_item_names[0];

const char *sh_item_label(unsigned code) {
    unsigned i;
    for (i = 0; i < sh_item_name_count; ++i)
        if (sh_item_names[i].code == code) return sh_item_names[i].name;
    return NULL;
}

static unsigned char *put16(unsigned char *p, unsigned long v) {
    *p++ = (unsigned char)(v >> 8);
    *p++ = (unsigned char)v;
    return p;
}

static unsigned char *put32(unsigned char *p, unsigned long v) {
    *p++ = (unsigned char)(v >> 24);
    *p++ = (unsigned char)(v >> 16);
    return put16(p, v);
}

static int valid_status(unsigned s) { return s >= 1 && s <= 3; }

size_t sh_build_add(const sh_record *r, unsigned char *out) {
    unsigned char *p = out;
    const char *dealer = r->dealer;
    unsigned i;
    if (!r->count || r->count > SH_MAX_ITEMS || !r->items) return 0;
    if (!r->day || r->day > 31 || !r->month || r->month > 12) return 0;
    if (r->year < 2000 || r->year > 0xffff || r->correction > 0xff) return 0;
    if (r->km > 0xfffffffful || !valid_status(r->status)) return 0;
    *p++ = 0x31; *p++ = 0x01; *p++ = 0xa0; *p++ = 0x81;
    *p++ = (unsigned char)r->day;
    *p++ = (unsigned char)r->month;
    p = put16(p, r->year);
    *p++ = (unsigned char)r->correction;
    p = put32(p, r->km);
    *p++ = r->bmw_dealer ? 1 : 0;
    for (i = 0; i < SH_DEALER_LEN; ++i) {
        unsigned char c = (dealer && *dealer) ? (unsigned char)*dealer++ : 0;
        if (c && (c < 0x20 || c > 0x7e)) return 0;
        *p++ = c;
    }
    *p++ = (unsigned char)r->status;
    *p++ = (unsigned char)r->count;
    for (i = 0; i < r->count; ++i) {
        const sh_item *it = &r->items[i];
        if (!it->code || !valid_status(it->status)) return 0;
        *p++ = it->code;
        *p++ = it->status;
        p = put32(p, (unsigned long)it->rest_km);
        p = put16(p, it->rest_time);
    }
    return (size_t)(p - out);
}

int sh_parse_add_reply(const unsigned char *reply, size_t length, unsigned *status) {
    if (length < 5 || reply[0] != 0x71 || reply[1] != 0x01 ||
        reply[2] != 0xa0 || reply[3] != 0x81) return 0;
    *status = reply[4];
    return 1;
}

static unsigned long get32(const unsigned char *p) {
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

size_t sh_parse_record(const unsigned char *p, size_t n, sh_entry *e) {
    size_t need;
    unsigned i;
    if (n < SH_RECORD_HEAD) return 0;
    e->count = p[18];
    if (!e->count || e->count > SH_MAX_ITEMS) return 0;
    need = SH_RECORD_HEAD + (size_t)e->count * SH_ITEM_LEN;
    if (n < need) return 0;
    e->day = p[0];
    e->month = p[1];
    e->year = ((unsigned)p[2] << 8) | p[3];
    e->correction = p[4];
    e->km = get32(p + 5);
    e->bmw_dealer = p[9];
    for (i = 0; i < SH_DEALER_LEN; ++i) e->dealer[i] = (char)p[10 + i];
    e->dealer[SH_DEALER_LEN] = 0;
    e->status = p[17];
    for (i = 0; i < e->count; ++i) {
        const unsigned char *q = p + SH_RECORD_HEAD + i * SH_ITEM_LEN;
        unsigned long v = get32(q + 2);
        e->items[i].code = q[0];
        e->items[i].status = q[1];
        e->items[i].rest_km = v & 0x80000000ul ? -(long)((~v & 0xfffffffful) + 1) : (long)v;
        e->items[i].rest_time = (unsigned short)((q[6] << 8) | q[7]);
    }
    return need;
}

unsigned sh_parse_codes(const char *text, unsigned char *codes, unsigned capacity) {
    unsigned count = 0, i;
    while (text && *text) {
        char *end;
        unsigned long code = strtoul(text, &end, 10);
        if (end == text || code == 0 || code > 255 || !sh_item_label((unsigned)code)) return 0;
        if (count == capacity) return 0;
        for (i = 0; i < count; ++i)
            if (codes[i] == code) return 0;
        codes[count++] = (unsigned char)code;
        if (*end == ',') ++end;
        else if (*end) return 0;
        text = end;
    }
    return count;
}
