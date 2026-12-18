/* MHybrid's requests and reply decoders (design docs/superpowers/specs/2026-12-10-mhybrid-design.md 5.3).
 * Pure: no I/O. The battery unit (ECU 0x07) is only ever asked `22 xx xx`, the DME (0x12) `01 05` / `01 42`. */
#ifndef HYBRID_PROTO_H
#define HYBRID_PROTO_H

/* 0-15 can be picked for a tile; HYB_POWER is the dial, computed from VOLT x CURRENT. */
enum hyb_reading {
    HYB_CHARGE, HYB_REAL_CHARGE, HYB_HEALTH, HYB_VOLT, HYB_CURRENT, HYB_BATT_COOL, HYB_ENG_COOL, HYB_12V,
    HYB_CELL_MIN, HYB_CELL_MAX, HYB_CELL_AVG, HYB_CONTACTORS, HYB_HVIL, HYB_INSULATION, HYB_CHG_LIMIT,
    HYB_DIS_LIMIT, HYB_POWER, HYB_COUNT
};
enum { HYB_PICKABLE = HYB_POWER };

struct hyb_request { unsigned ecu; unsigned char uds[3]; unsigned n; };

/* 1 filled, 0 for HYB_POWER. fallback: VOLT as 22 DD 68 (SME_I1 / SME_10 when DD B4 is refused). */
int hyb_request_for(enum hyb_reading r, int fallback, struct hyb_request *out);
int hyb_request_sgbd(struct hyb_request *out);   /* 07 22 F1 50 */
/* sgbd: the battery unit (hyb_sgbd_name), "" or other text when unknown. data: the reply after its echo (62 xx xx / 41 xx). 1 decoded and plausible, 0 not. */
int hyb_decode(enum hyb_reading r, const char *sgbd, const unsigned char *data, unsigned n, double *out);
const char *hyb_sgbd_name(const unsigned char *data, unsigned n);   /* "SME_F15" etc., 0 unknown */
int hyb_needs_dd68(const char *sgbd);

#endif
