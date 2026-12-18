/* MStrobe lamp roles (spec docs/superpowers/specs/2026-12-12-mstrobe-patterns-design.md, "Lamp roles"): patterns are
 * written with roles, and each lighting family maps a role to its own output. The map is the allow-list: a family
 * never switches an output that is not in it.
 *
 * Output codes (what role_output returns; 0 = this family has none):
 *   0x01-0x7F            FEM / BDC front output, 2F 45 01 03 <id> <0|1> at 0x40
 *   REAR_BIT | id        rear output: REM 2E 45 01 <id> (family A) or the BDC's 2F 45 01 03 (family B)
 *   ROLE_FRM | id        FRM3 output at 0x72, 2F 01 <id> 03 64 / 00 (BMW's LAMPEN_AUSGANG "ID" column)
 *   ROLE_D542 | fn       FEM / BDC timed D542 function (cornering 09/0A), on for the step's on time
 * Not car-tested beyond family A's 0D/0E/10/11/12/13 and the REM's 18/19/20/21/1E/1F. */
#ifndef MSTROBE_ROLES_H
#define MSTROBE_ROLES_H

#include <stdint.h>

enum role { R_HB_L, R_HB_R, R_IND_FL, R_IND_FR, R_MIR_L, R_MIR_R, R_DRL_L, R_DRL_R, R_ANGEL_L, R_ANGEL_R, R_SIDE_L,
            R_SIDE_R, R_MARK_L, R_MARK_R, R_DESIGN_L, R_DESIGN_R, R_PARK_L, R_PARK_R, R_FOG_L, R_FOG_R, R_TAIL_L,
            R_TAIL_R, R_BOOT_L, R_BOOT_R, R_BRAKE_L, R_BRAKE_R, R_BFL_L, R_BFL_R, R_RFOG_L, R_RFOG_R, R_REV_L, R_REV_R,
            R_IND_RL, R_IND_RR, R_PLATE, R_CHMSL, R_CORNER_L, R_CORNER_R, R_COUNT };
#define RB(r) (1ull << (r))

/* One step: every role in on is lit for on_ms, then all dark for gap_ms. */
struct role_step { uint64_t on; unsigned short on_ms, gap_ms; };

enum { ROLE_REAR = 0x80, ROLE_FRM = 0x100, ROLE_D542 = 0x200, ROLE_LED = 0x400, ROLE_NONE = 0xFF };

/* LED headlight modules (spec "LED headlight modules"; not car-tested), tried when a role's own output is missing,
 * and before it for the high beam (issue 20: the body module accepts its high beam outputs but nothing lights): ROLE_LED | module << 8 | function. Modules 0/1 TMS left/right (0x41/0x42, 2E DF 0B <ch>), 2/3 FLM02
 * left/right (0x43/0x44, 2E D6 DC 00 <fn>). */
enum { LED_TMS_L, LED_TMS_R, LED_FLM_L, LED_FLM_R };
static const struct { unsigned char role, module, fn; } role_led[] = {
    {R_HB_L, LED_FLM_L, 0x0F}, {R_HB_R, LED_FLM_R, 0x0F}, {R_DRL_L, LED_FLM_L, 0x33}, {R_DRL_R, LED_FLM_R, 0x33},
    {R_DRL_L, LED_TMS_L, 0x09}, {R_DRL_R, LED_TMS_R, 0x09}, {R_SIDE_L, LED_FLM_L, 0x35}, {R_SIDE_R, LED_FLM_R, 0x35},
    {R_CORNER_L, LED_FLM_L, 0x34}, {R_CORNER_R, LED_FLM_R, 0x34}, {R_IND_FL, LED_FLM_L, 0x49},
    {R_IND_FR, LED_FLM_R, 0x49}, {R_MARK_L, LED_TMS_L, 0x06}, {R_MARK_R, LED_TMS_R, 0x06}};

/* Family A (FEM + REM) and B (BDC): the same ids. */
static const unsigned short role_ab[R_COUNT] = {
    0x12, 0x13, 0x0D, 0x0E, 0x10, 0x11, 0x03, 0x04, 0x30, 0x31, 0x05,
    0x06, 0x32, 0x33, 0x34, 0x35, 0x09, 0x0A, 0x0B, 0x0C, ROLE_REAR | 0x14,
    ROLE_REAR | 0x15, ROLE_REAR | 0x16, ROLE_REAR | 0x17, ROLE_REAR | 0x18, ROLE_REAR | 0x19, ROLE_REAR | 0x1A,
    ROLE_REAR | 0x1B, ROLE_REAR | 0x1C, ROLE_REAR | 0x1D, ROLE_REAR | 0x1E, ROLE_REAR | 0x1F,
    ROLE_REAR | 0x20, ROLE_REAR | 0x21, ROLE_REAR | 0x22, ROLE_REAR | 0x23, ROLE_D542 | 0x09, ROLE_D542 | 0x0A };
/* Family D (FRM3 0x72), the spec's "Calls made after the builder check": no mirror indicator, angel eyes, design,
 * parking or brake-force light (their fallbacks are used). */
static const unsigned short role_d[R_COUNT] = {
    ROLE_FRM | 0x0B, ROLE_FRM | 0x0C, ROLE_FRM | 0x1C, ROLE_FRM | 0x1D, 0, 0, ROLE_FRM | 0x13, ROLE_FRM | 0x14, 0, 0,
    ROLE_FRM | 0x13, ROLE_FRM | 0x14, ROLE_FRM | 0x17, ROLE_FRM | 0x18, 0, 0, 0, 0, ROLE_FRM | 0x11, ROLE_FRM | 0x12,
    ROLE_FRM | 0x02, ROLE_FRM | 0x03, ROLE_FRM | 0x00, ROLE_FRM | 0x01, ROLE_FRM | 0x06, ROLE_FRM | 0x08, 0, 0,
    ROLE_FRM | 0x0F, ROLE_FRM | 0x10, ROLE_FRM | 0x15, ROLE_FRM | 0x16, ROLE_FRM | 0x1A, ROLE_FRM | 0x1B,
    ROLE_FRM | 0x0E, ROLE_FRM | 0x07, ROLE_FRM | 0x0B, ROLE_FRM | 0x0C };

static __attribute__((unused)) unsigned role_output(int family, unsigned role) {
    if (role >= R_COUNT) return 0;
    if (family == 'G') {   /* BDC_G05: B's ids, high beam on FL 07/08 (no flap), no TMS marker or design light */
        if (role == R_HB_L || role == R_HB_R) return role == R_HB_L ? 0x07 : 0x08;
        return role >= R_MARK_L && role <= R_DESIGN_R ? 0 : role_ab[role];
    }
    if (family == 'A' || family == 'B') return role_ab[role];
    if (family == 'D') return role_d[role];
    return 0;
}

/* The roles tried, in order, when a role's own output is missing (map 0, FF in 22 4500, or NRC 31/12). One level
 * only: a fallback's own fallbacks are not followed. Third brake light: every usable one (both brake lights). */
static __attribute__((unused)) const unsigned char *role_fallbacks(unsigned role) {
#define FB(...) { static const unsigned char l[] = {__VA_ARGS__, ROLE_NONE}; return l; }
    switch (role) {
    case R_HB_L: FB(R_ANGEL_L)              case R_HB_R: FB(R_ANGEL_R)
    case R_IND_FL: FB(R_MIR_L)              case R_IND_FR: FB(R_MIR_R)
    case R_MIR_L: FB(R_IND_FL)              case R_MIR_R: FB(R_IND_FR)
    case R_DRL_L: FB(R_ANGEL_L, R_SIDE_L)   case R_DRL_R: FB(R_ANGEL_R, R_SIDE_R)
    case R_ANGEL_L: FB(R_DRL_L)             case R_ANGEL_R: FB(R_DRL_R)
    case R_SIDE_L: FB(R_DRL_L)              case R_SIDE_R: FB(R_DRL_R)
    case R_MARK_L: FB(R_SIDE_L)             case R_MARK_R: FB(R_SIDE_R)
    case R_DESIGN_L: FB(R_DRL_L)            case R_DESIGN_R: FB(R_DRL_R)
    case R_PARK_L: FB(R_SIDE_L)             case R_PARK_R: FB(R_SIDE_R)
    case R_TAIL_L: FB(R_BOOT_L)             case R_TAIL_R: FB(R_BOOT_R)
    case R_BOOT_L: FB(R_TAIL_L)             case R_BOOT_R: FB(R_TAIL_R)
    case R_BRAKE_L: FB(R_BFL_L)             case R_BRAKE_R: FB(R_BFL_R)
    case R_BFL_L: FB(R_BRAKE_L)             case R_BFL_R: FB(R_BRAKE_R)
    case R_CHMSL: FB(R_BRAKE_L, R_BRAKE_R)
    case R_CORNER_L: FB(R_FOG_L)            case R_CORNER_R: FB(R_FOG_R)
    }
#undef FB
    { static const unsigned char none[] = {ROLE_NONE}; return none; }
}

/* The screen's lamp layer for a role (the 16-layer car picture: 1/2 high beam, 3/4 front indicator, 5/6 mirror,
 * 7 fog, 8 angel eyes, 9/10 brake, 11/12 rear indicator, 13/14 reverse, 15 tail). Roles the picture has no layer for
 * use the nearest one (spec: "nearest layer"). */
static __attribute__((unused)) unsigned role_layer(unsigned role) {
    switch (role) {
    case R_HB_L: return 1u << 0;
    case R_HB_R: return 1u << 1;
    case R_IND_FL: return 1u << 2;
    case R_IND_FR: return 1u << 3;
    case R_MIR_L: return 1u << 4;
    case R_MIR_R: return 1u << 5;
    case R_FOG_L: case R_FOG_R: case R_CORNER_L: case R_CORNER_R: return 1u << 6;
    case R_DRL_L: case R_DRL_R: case R_ANGEL_L: case R_ANGEL_R: case R_SIDE_L: case R_SIDE_R: case R_MARK_L:
    case R_MARK_R: case R_DESIGN_L: case R_DESIGN_R: case R_PARK_L: case R_PARK_R: return 1u << 7;
    case R_BRAKE_L: case R_BFL_L: return 1u << 8;
    case R_BRAKE_R: case R_BFL_R: return 1u << 9;
    case R_CHMSL: return (1u << 8) | (1u << 9);
    case R_IND_RL: return 1u << 10;
    case R_IND_RR: return 1u << 11;
    case R_REV_L: return 1u << 12;
    case R_REV_R: return 1u << 13;
    case R_TAIL_L: case R_TAIL_R: case R_BOOT_L: case R_BOOT_R: case R_RFOG_L: case R_RFOG_R: case R_PLATE:
        return 1u << 14;
    }
    return 0;
}

#endif
