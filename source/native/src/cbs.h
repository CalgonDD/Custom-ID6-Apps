/* Copied from Projects/ID6_App_Installer native/src/cbs_read.h (2026-12-10) and extended for MService resets
 * (design docs/superpowers/specs/2026-12-12-mservice-service-reset-design.md).
 * Service intervals (BMW CBS), read-only probe (owner-approved 2026-12-10, design
 * SERVICE_RESET_DESIGN_V2_2026-12-10.md). Pure helpers: no I/O, so tests/test_cbs_read.c can check them.
 *
 * Facts (SERVICE_RESET_FACTS_2026-12-10.md, from BMW's compiled jobs; ids and codes only):
 *   read  22 10 01 at the cluster 0x60, engine 0x12 and DSC 0x29 -> 62 10 01 + 12 bytes per item, no count byte
 *   item  0 number | 1-2 remaining (big-endian) | 3 low nibble unit (0 %, 1 x10 km, 2 days, F invalid), high
 *         nibble status | 4 service count (low 5 bits) | 5 availability % (FF invalid) | 6 forecast x1000 km
 *         (FF none) | 7 due month (low nibble 1-12, F none; CBS 6 bit 4 shown) | 8 due year (low 6 bits, years
 *         after 2000, 3F none) | 9 forecast months (FF none) | 10 unused | 11 reserve
 *   22 10 02 (CBS 6 clusters): why the last reset was refused.
 * The module family comes from 22 F150 (BMW's T_GRTB table: index -> SGBD). Nothing here is proven on a car yet:
 * the probe prints the raw bytes too, so the layout can be checked against iDrive's own service screen. */
#ifndef CBS_H
#define CBS_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "lang.h"

enum { CBS_ITEM_BYTES = 12 };

struct cbs_family { uint32_t index; const char *name; int version; };   /* version 0 = not known */

static const struct cbs_family cbs_families[] = {
    /* instrument clusters, 0x60 */
    {0x0F1630, "KOMB25", 5}, {0x0F1634, "KOMB25", 5}, {0x0F1638, "KOMB25", 5}, {0x0F163C, "KOMB25", 5},
    {0x0F1C30, "KOMB25", 5}, {0x0F2440, "KOMB25", 5}, {0x0F2450, "KOMB25", 5},
    {0x0F1636, "KOMBRDCT", 6}, {0x0F163A, "KOMBRDCT", 6},
    {0x0F1160, "KOMB01", 5}, {0x0F2070, "KOMB01", 5}, {0x0F2080, "KOMB01", 5}, {0x0F25E0, "KOMB01", 5},
    {0x0F2270, "KOMB_G11", 6}, {0x0F2280, "KOMB_G11", 6}, {0x0F2360, "KOMB_G11", 6}, {0x0F24C0, "KOMB_G11", 6},
    {0x0F2540, "KOMB_G11", 6}, {0x0F28A0, "KOMBSP18", 6},
    /* engines, 0x12 */
    {0x0F1810, "MEVD1724", 5}, {0x0F1910, "MEVD172Y", 5}, {0x0F13F0, "MEVD172", 5}, {0x0F1EA0, "S55", 5},
    {0x0F1A10, "S63TU_R0", 5}, {0x0F1A20, "N63TU_R0", 5},
    {0x0F1D20, "DME_BX8", 5}, {0x0F1D22, "DME_BX8", 5}, {0x0F1D26, "DME_BX8", 5},
    {0x0F2422, "DME8FF_R", 6}, {0x0F2424, "DME8FF_R", 6}, {0x0F2426, "DME8FF_R", 6}, {0x0F2429, "DME8FF_R", 6}, {0x0F26B4, "DME8FF_R", 6}, {0x0F2428, "DME8FF_R", 6}, {0x0F242A, "DME8FF_R", 6}, {0x0F242C, "DME8FF_R", 6},
    {0x0F242E, "DME8FF_R", 6}, {0x0F25A0, "DME8FF_R", 6}, {0x0F25A2, "DME8FF_R", 6}, {0x0F26E0, "DME8FF_R", 6},
    /* diesel engines, 0x12 (2026-12-15: BMW's CBS_RESET job is byte for byte the petrol one of the same version) */
    {0x0F1740, "D72N47A0", 5}, {0x0F18A0, "D72N47A0", 5}, {0x0F1920, "D72N47A0", 5}, {0x0F10A0, "D73N57A0", 5},
    {0x0F17B0, "D73N57E0", 5}, {0x0F17B4, "D73N57E0", 5}, {0x0F17B8, "D73N57E0", 5}, {0x0F17BC, "D73N57E0", 5},
    {0x0F1EF0, "D73N57E0", 5}, {0x0F1F70, "D75BX7A0", 5}, {0x0F1F80, "D75BX7A0", 5}, {0x0F1F90, "D70BX7A0", 5},
    {0x0F1FA0, "D70BX7A0", 5}, {0x0F1FE8, "D83BX7C0", 6}, {0x0F1FF0, "D83BX7C0", 6}, {0x0F1FF4, "D83BX7C0", 6},
    {0x0F1FF8, "D83BX7C0", 6}, {0x0F2670, "D83BX7C0", 6}, {0x0F2674, "D83BX7C0", 6}, {0x0F2678, "D83BX7C0", 6},
    {0x0F267C, "D83BX7C0", 6},
    /* DSC, 0x29 */
    {0x0F1620, "DSC_25", 5}, {0x0F1860, "DSC_25", 5}, {0x0F1F30, "DSC_25", 5}, {0x0F18F0, "DSC_25", 5},
    {0x0F1BD0, "DSC_10", 5}, {0x0F1970, "DSC_I1", 6}, {0x0F1C50, "DSC_I1", 6}, {0x0F2100, "DSC_G11", 6},
    {0x0F2850, "DSC_G30N", 0},
};

/* The family of a 22 F150 reply (62 F1 50 + 3 index bytes), or 0 when the index is not in the table. */
static inline const struct cbs_family *cbs_family_of(const unsigned char *reply, int n) {
    uint32_t index;
    size_t i;
    if (n < 6 || reply[0] != 0x62 || reply[1] != 0xF1 || reply[2] != 0x50) return 0;
    index = ((uint32_t)reply[3] << 16) | ((uint32_t)reply[4] << 8) | reply[5];
    for (i = 0; i < sizeof cbs_families / sizeof cbs_families[0]; ++i)
        if (cbs_families[i].index == index) return &cbs_families[i];
    return 0;
}

static inline const char *cbs_item_name(unsigned id) {
    switch (id) {
    case 0x01: return N_("Engine oil");            case 0x02: return N_("Front brake pads");
    case 0x03: return N_("Brake fluid");           case 0x05: return N_("Service Inclusive");
    case 0x06: return N_("Rear brake pads");       case 0x07: return N_("Particulate filter");
    case 0x08: return N_("State of health");       case 0x0A: return N_("Spark/glow plugs");
    case 0x0D: return N_("NOx additive");          case 0x11: return N_("Vehicle check");
    case 0x14: return N_("Handover inspection");   case 0x15: return N_("Running-in check");
    case 0x17: return N_("Water filter");          case 0x20: return N_("MOT");
    case 0x21: return N_("Emissions test");        case 0x23: return N_("Gearbox oil");
    case 0x31: return N_("Tyre age");              case 0x32: return N_("Clutch");
    case 0x33: return N_("Bonnet gas strut");      case 0x34: return N_("First-aid kit");
    case 0x35: return N_("Tire Fit");              case 0x36: return N_("Catalyst");
    case 0x37: return N_("Shock absorbers");       case 0x64: return N_("Vehicle check (linked)");
    case 0xFF: return N_("Delivery state");
    }
    return N_("unknown item");
}

static inline const char *cbs_status_text(unsigned status) {
    switch (status) {
    case 0x0: return N_("ok");
    case 0x1: return N_("substitute values");
    case 0x2: return N_("module client");
    case 0x4: return N_("data manipulated");
    }
    return status >= 0x8 ? N_("signal invalid") : N_("status unknown");
}

/* 22 10 02's first data byte: why a reset was refused (CBS 6). */
static inline const char *cbs_refusal_text(unsigned code) {
    switch (code) {
    case 0: return N_("none");
    case 1: return N_("bad odometer");
    case 2: return N_("bad date");
    case 3: return N_("bad coding");
    case 4: return N_("module not ready");
    case 5: return N_("vehicle moving");
    case 6: return N_("reset not allowed for CBR");
    case 7: return N_("substitute value active");
    case 8: return N_("car parked (Wohnen)");
    }
    return N_("unknown reason");
}

/* One item (12 bytes) as one line of text. version: the module's CBS version (6 adds the shown/hidden bit). */
static inline void cbs_format_item(const unsigned char *p, int version, char *out, size_t cap) {
    unsigned remaining = ((unsigned)p[1] << 8) | p[2], unit = p[3] & 0x0F, status = p[3] >> 4;
    unsigned month = p[7] & 0x0F, year = p[8] & 0x3F;
    char left[48], due[32], km[24], months[24], shown[16];
    switch (unit) {
    case 0x0: snprintf(left, sizeof left, "%u %%", remaining); break;
    case 0x1: snprintf(left, sizeof left, "%u km", remaining * 10u); break;
    case 0x2: snprintf(left, sizeof left, "%u days", remaining); break;
    default:  snprintf(left, sizeof left, "invalid (unit %X)", unit); break;
    }
    if (month >= 1 && month <= 12 && year != 0x3F) snprintf(due, sizeof due, "%02u/%u", month, 2000 + year);
    else snprintf(due, sizeof due, "none");
    if (p[6] == 0xFF) snprintf(km, sizeof km, "none"); else snprintf(km, sizeof km, "%u km", p[6] * 1000u);
    if (p[9] == 0xFF) snprintf(months, sizeof months, "none"); else snprintf(months, sizeof months, "%u months", p[9]);
    if (version == 6) snprintf(shown, sizeof shown, ", %s", (p[7] & 0x10) ? "shown" : "hidden");
    else shown[0] = 0;
    snprintf(out, cap, "item %02X %s: %s left, status %X %s, count %u, availability %s%u%s, due %s, "
             "forecast %s / %s%s",
             p[0], cbs_item_name(p[0]), left, status, cbs_status_text(status), p[4] & 0x1F,
             p[5] == 0xFF ? "invalid (" : "", p[5], p[5] == 0xFF ? ")" : " %", due, km, months, shown);
}

/* ---- MService resets (design 2026-12-12-mservice-service-reset-design.md) ---- */
struct cbs_item { unsigned id, value, unit, status, count, avail, month, year; };   /* month/year 0 = none */

/* The whole items of a 62 10 01 reply (a ragged tail is ignored), at most cap; 0 when it is not 62 10 01. */
static inline int cbs_parse(const unsigned char *reply, int n, struct cbs_item *out, int cap) {
    int k = 0;
    if (n < 3 || reply[0] != 0x62 || reply[1] != 0x10 || reply[2] != 0x01) return 0;
    for (reply += 3, n -= 3; n >= CBS_ITEM_BYTES && k < cap; reply += CBS_ITEM_BYTES, n -= CBS_ITEM_BYTES, ++k) {
        unsigned month = reply[7] & 0x0Fu, year = reply[8] & 0x3Fu;
        out[k].id = reply[0];
        out[k].value = ((unsigned)reply[1] << 8) | reply[2];
        out[k].unit = reply[3] & 0x0Fu;
        out[k].status = reply[3] >> 4;
        out[k].count = reply[4] & 0x1Fu;
        out[k].avail = reply[5];
        out[k].month = month >= 1 && month <= 12 ? month : 0;
        out[k].year = year != 0x3F ? 2000 + year : 0;
    }
    return k;
}

/* The module that owns an item: oil and NOx additive the engine, pads the DSC, the rest the cluster. */
static inline unsigned cbs_owner(unsigned id) {
    return id == 0x01 || id == 0x0D ? 0x12u : id == 0x02 || id == 0x06 ? 0x29u : 0x60u;
}

/* 1 for the items MService offers to reset (their default needs no date). */
static inline int cbs_offered(unsigned id) {
    switch (id) {
    case 0x01: case 0x02: case 0x03: case 0x06: case 0x07: case 0x0A: case 0x0D: case 0x11: case 0x64: case 0x23:
        return 1;
    }
    return 0;
}

/* The default reset of an item: 2E 10 01 01 <id> 64 1F 80 00 0F FF <month> <year> FF 00, month/year the owner
 * version's "no change" (CBS 6 0F 3F, CBS 5 FF FF). 15, or 0 when the version is not 5/6 or the item not offered. */
static inline int cbs_reset_request(unsigned id, int version, unsigned char out[15]) {
    static const unsigned char head[] = {0x2E, 0x10, 0x01, 0x01, 0x00, 0x64, 0x1F, 0x80, 0x00, 0x0F, 0xFF};
    if ((version != 5 && version != 6) || !cbs_offered(id)) return 0;
    memcpy(out, head, sizeof head);
    out[4] = (unsigned char)id;
    out[11] = version == 6 ? 0x0F : 0xFF;
    out[12] = version == 6 ? 0x3F : 0xFF;
    out[13] = 0xFF;
    out[14] = 0x00;
    return 15;
}

/* "Done": the re-read shows 100 % availability, a higher service count or more left than before the reset. */
static inline int cbs_reset_took(const struct cbs_item *before, const struct cbs_item *after) {
    return after->avail == 0x64 || after->count > before->count || after->value > before->value;
}

#endif
