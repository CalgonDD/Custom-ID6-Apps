/* PC test of how mtools-picture-qnx finds the "My vehicle" picture (src/hero_path.h). Since 2026-12-13 it looks the
 * car up in iDrive's own picture list (resources.ptr), as iDrive does, instead of building a path from the model:
 * M cars (F80 M3 etc.) use their base model's picture and several pictures have other file names.
 *   cc -I../src test_hero_path.c -o test_hero_path && ./test_hero_path [bmw_resources.ptr bmwm_resources.ptr]
 * With the two real lists (private BMW files, never in git) it also checks the models from the findings. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hero_path.h"

static int ok = 1;
static void expect(const char* what, const char* got, const char* want) {
    const int same = (!got && !want) || (got && want && !strcmp(got, want));
    printf("%-64s %s\n", what, same ? "ok" : "WRONG");
    if (!same) { ok = 0; printf("   got %s, want %s\n", got ? got : "(none)", want ? want : "(none)"); }
}

#define HERO "Domains/Main/Heroes/hero_myvehicle_"
#define GID "    gid {\n      id: \"START_MAIN_PADS_MYV_SIMPLEBC_GRAPHIC\"\n      numericId: 1928\n    }\n"
#define PIC(f) "  resources {\n    type: TEResourceType_Auto\n    file: \"" f "\"\n    alias: \"x.png\"\n  }\n"
#define ONE(n) "  variantFlag {\n    value: " #n "\n  }\n"
#define OR2(tag, a, b) "  " tag " {\n    operation: TEVariantFlagOperation_Or\n    operand1 {\n      value: " #a \
    "\n    }\n    operand2 {\n      value: " #b "\n    }\n  }\n"
#define BUNDLE(dir, body) "resourcebundle {\n  contextresource {\n    type: TEResourceType_Auto\n    file: \"" dir \
    "/widget.pbw\"\n" GID "  }\n" body "}\n"

/* Shaped like the real list: another picture type first, then car pictures. */
static const char kBmw[] =
    "resourcebundle {\n  contextresource {\n    file: \"common/x/widget.pbw\"\n    gid {\n"
    "      id: \"START_MAIN_SELECTION_MYVEHICLE\"\n    }\n  }\n" PIC("common/x/hero_meinfahrzeug_f6.png") ONE(1347) "}\n"
    BUNDLE("bmw/id6l/assetDB/" HERO "F30", PIC("bmw/id6l/assetDB/" HERO "F30/id6hero_f30.png")
           "  variantFlag {\n    operation: TEVariantFlagOperation_Or\n    operand1 {\n      value: 1360\n    }\n"
           "    operand2 {\n      operation: TEVariantFlagOperation_Or\n      operand1 {\n        value: 1377\n      }\n"
           "      operand2 {\n        value: 1365\n      }\n    }\n  }\n")
    BUNDLE("bmw/id6l/assetDB/" HERO "F22", PIC("bmw/id6l/assetDB/" HERO "F22/id6hero_f22.png") OR2("variantFlag", 1356, 3227))
    BUNDLE("bmw/id6l/assetDB/" HERO "G30", PIC("bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png")
           OR2("variantFlag", 2959, 2961) OR2("orNotVariantFlag", 1360, 1356));
static const char kBmwm[] =
    BUNDLE("bmwm/id6l/assetDB/" HERO "F90", PIC("bmwm/id6l/assetDB/" HERO "F90/id6hero_f90.png") ONE(3515))
    BUNDLE("bmw/id6l/assetDB/" HERO "G30", PIC("bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png")
           OR2("variantFlag", 2959, 2961) OR2("orNotVariantFlag", 1360, 3515));

static void put(const char* root, const char* theme, const char* text) {
    char path[600];
    FILE* f;
    snprintf(path, sizeof path, "mkdir -p '%s/opt/hmi/ID5/data/ro/%s/id6l/assetDB'", root, theme);
    if (system(path) != 0) { puts("setup failed"); exit(2); }
    snprintf(path, sizeof path, "%s/opt/hmi/ID5/data/ro/%s/id6l/assetDB/resources.ptr", root, theme);
    f = fopen(path, "wb");
    if (!f || fputs(text, f) < 0) { puts("setup failed"); exit(2); }
    fclose(f);
}

static const char* pick(const char* root, const char* brand, const char* series, char* rel, size_t cap) {
    return hero_pick(root, brand, hero_flag(series), rel, cap) == 0 ? rel : 0;
}

int main(int argc, char** argv) {
    char root[] = "/tmp/hero_path_XXXXXX";
    char rel[512], cmd[600];
    if (!mkdtemp(root)) return 2;

    expect("F80 M3 is flag 1377", hero_flag("F80") == 1377 ? "yes" : "no", "yes");
    expect("F87 M2 is flag 3227", hero_flag("F87") == 3227 ? "yes" : "no", "yes");
    expect("unknown model has no flag", hero_flag("X99") == 0 ? "yes" : "no", "yes");

    put(root, "bmw", kBmw);
    put(root, "bmwm", kBmwm);
    expect("M3 (F80) uses the F30 picture", pick(root, "00", "F80", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "F30/id6hero_f30.png");
    expect("F30 itself", pick(root, "00", "F30", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "F30/id6hero_f30.png");
    expect("M2 (F87) uses the F22 picture", pick(root, "00", "F87", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "F22/id6hero_f22.png");
    expect("M5 (F90) uses its own M picture", pick(root, "00", "F90", rel, sizeof rel), "bmwm/id6l/assetDB/" HERO "F90/id6hero_f90.png");
    expect("G30 picture name comes from the list", pick(root, "00", "G30", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png");
    expect("unlisted model (F10) gets iDrive's default", pick(root, "00", "F10", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png");
    expect("unknown model: no picture", pick(root, "00", "X99", rel, sizeof rel), 0);
    expect("other brand: only an M picture named for the car", pick(root, "01", "F90", rel, sizeof rel), "bmwm/id6l/assetDB/" HERO "F90/id6hero_f90.png");
    expect("other brand never uses the BMW list or the default", pick(root, "01", "F10", rel, sizeof rel), 0);
    /* Issue 29 (2026-12-14): an F82 M4 reports HMI_BRAND 04 (BMW M), its M list names only F90/F97/F98, and iDrive
     * shows the BMW list's picture. So BMW M falls back to the BMW list like BMW does. */
    expect("BMW M (04): M picture first", pick(root, "04", "F90", rel, sizeof rel), "bmwm/id6l/assetDB/" HERO "F90/id6hero_f90.png");
    expect("BMW M (04) not in the M list: the BMW list", pick(root, "04", "F87", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "F22/id6hero_f22.png");
    expect("BMW M (04) unlisted: iDrive's default", pick(root, "04", "F10", rel, sizeof rel), "bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png");
    expect("Mini (02) never uses the BMW list", pick(root, "02", "F10", rel, sizeof rel), 0);
    snprintf(cmd, sizeof cmd, "rm -r '%s/opt'", root);
    if (system(cmd) != 0) return 2;
    expect("no picture list at all: no picture", pick(root, "00", "F30", rel, sizeof rel), 0);

    {
        char ini[600], series[4] = "";
        FILE* f;
        snprintf(ini, sizeof ini, "%s/carplay.ini", root);
        f = fopen(ini, "w");
        fputs("Brand=BMW\nModel=F82\n", f);
        fclose(f);
        expect("series read from carplay.ini", hero_series(ini, series) ? series : 0, "F82");
    }

    if (argc == 3) {   /* the real lists from the owner's car (NBTevo_V20153I) */
        static const char* const want[][2] = {
            {"F80", "bmw/id6l/assetDB/" HERO "F30/id6hero_f30.png"}, {"F82", "bmw/id6l/assetDB/" HERO "F32/id6hero_f32.png"},
            {"F87", "bmw/id6l/assetDB/" HERO "F22/id6hero_f22.png"}, {"F22", "bmw/id6l/assetDB/" HERO "F22/id6hero_f22.png"},
            {"F90", "bmwm/id6l/assetDB/" HERO "F90/id6hero_f90.png"}, {"F98", "bmwm/id6l/assetDB/" HERO "F98/id6hero_f98.png"},
            {"G30", "bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png"}, {"F10", "bmw/id6l/assetDB/" HERO "G30/id6_main_g30_hero.png"},
        };
        unsigned i;
        put(root, "bmw", "");
        put(root, "bmwm", "");
        snprintf(cmd, sizeof cmd, "cp '%s' '%s/opt/hmi/ID5/data/ro/bmw/id6l/assetDB/resources.ptr' && "
                 "cp '%s' '%s/opt/hmi/ID5/data/ro/bmwm/id6l/assetDB/resources.ptr'", argv[1], root, argv[2], root);
        if (system(cmd) != 0) return 2;
        for (i = 0; i < sizeof want / sizeof want[0]; ++i) {
            char what[64];
            snprintf(what, sizeof what, "real list: %s", want[i][0]);
            expect(what, pick(root, "00", want[i][0], rel, sizeof rel), want[i][1]);
        }
    }
    snprintf(cmd, sizeof cmd, "rm -r '%s'", root);
    if (system(cmd) != 0) return 2;
    puts(ok ? "ALL OK" : "FAILED");
    return ok ? 0 : 1;
}
