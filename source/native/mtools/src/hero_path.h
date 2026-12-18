/* Which "My vehicle" picture this car shows (2026-12-13; before: issues 29 and 30). iDrive picks it from its picture
 * list, data/ro/<theme>/id6l/assetDB/resources.ptr: each car picture is a "resourcebundle" with the gid
 * START_MAIN_PADS_MYV_SIMPLEBC_GRAPHIC, its png (file:) and the car codes it is for (variantFlag), and one default
 * picture (G30) is shown for every car not in its orNotVariantFlag list. M cars mostly share their base model's
 * picture (F80 M3 -> F30, F82 M4 -> F32, F87 M2 -> F22, ...), F90/F97/F98 have their own in the M list, and several
 * pngs are not named id6hero_<model>.png, so the path can't be built from the model (an M3 found nothing).
 * The model -> car code table is the one iDrive's lists use (checked against the owner's car, NBTevo_V20153I). */
#ifndef MTOOLS_HERO_PATH_H
#define MTOOLS_HERO_PATH_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HERO_LIST_FMT "%s/opt/hmi/ID5/data/ro/%s/id6l/assetDB/resources.ptr"

/* The car code iDrive's picture list uses for a model (F80 -> 1377), or 0 if unknown. */
static int hero_flag(const char* series) {
    static const struct { char model[4]; int flag; } k[] = {
        {"F01", 1341}, {"F02", 1342}, {"F03", 1343}, {"F04", 1344}, {"F06", 1345}, {"F07", 1346}, {"F10", 1347},
        {"F11", 1348}, {"F12", 1349}, {"F13", 1350}, {"F15", 1351}, {"F16", 1352}, {"F18", 1353}, {"F20", 1354},
        {"F21", 1355}, {"F22", 1356}, {"F23", 1357}, {"F25", 1358}, {"F26", 1359}, {"F30", 1360}, {"F31", 1361},
        {"F32", 1362}, {"F33", 1363}, {"F34", 1364}, {"F35", 1365}, {"F36", 1366}, {"F45", 1367}, {"F46", 1368},
        {"F47", 1369}, {"F48", 1370}, {"F49", 1371}, {"F54", 1372}, {"F55", 1373}, {"F56", 1374}, {"F57", 1375},
        {"F60", 1376}, {"F80", 1377}, {"F82", 1378}, {"F83", 1379}, {"F85", 1380}, {"F86", 1381}, {"I01", 1387},
        {"I12", 1388}, {"G11", 2390}, {"G12", 2391}, {"F52", 2642}, {"G30", 2959}, {"G31", 2960}, {"G38", 2961},
        {"F87", 3227}, {"F90", 3515}, {"G05", 3516}, {"G06", 3517}, {"G07", 3518}, {"G08", 3519}, {"G14", 3520},
        {"G15", 3521}, {"G16", 3522}, {"G20", 3523}, {"G21", 3524}, {"G22", 3525}, {"G23", 3526}, {"G24", 3527},
        {"G26", 3528}, {"G28", 3529}, {"G29", 3530}, {"G32", 3532}, {"G01", 3533}, {"G02", 3534}, {"F91", 3600},
        {"F92", 3601}, {"F97", 3602}, {"F98", 3603}, {"F88", 3739}, {"F40", 3740}, {"I15", 3817}, {"F39", 3839},
        {"F44", 3920}};
    unsigned i;
    for (i = 0; i < sizeof k / sizeof k[0]; ++i)
        if (!strcmp(series, k[i].model)) return k[i].flag;
    return 0;
}

/* Is flag one of the "value: N" numbers in text[from, to)? */
static int hero_has_flag(const char* from, const char* to, int flag) {
    const char* p = from;
    while ((p = strstr(p, "value: ")) && p < to) {
        p += 7;
        if (atoi(p) == flag) return 1;
    }
    return 0;
}

/* In one picture list (its text, writable), the picture for flag: a bundle that names it, else (unless
 * named_only) the default bundle whose orNotVariantFlag list doesn't name it. Copies the png path (relative to
 * data/ro/) to out and returns 1, or returns 0. */
static int hero_find(char* text, int flag, int named_only, char* out, size_t cap) {
    int pass;
    for (pass = 0; pass < (named_only ? 1 : 2); ++pass) {
        char* b = strstr(text, "resourcebundle {");
        while (b) {
            char* next = strstr(b + 16, "\nresourcebundle {");
            char keep = 0, *file, *end, *vf, *nf;
            int hit;
            if (next) { keep = *next; *next = 0; }
            vf = strstr(b, "\n  variantFlag {");
            nf = strstr(b, "\n  orNotVariantFlag {");
            hit = strstr(b, "\"START_MAIN_PADS_MYV_SIMPLEBC_GRAPHIC\"") != 0 &&
                  (pass == 0 ? vf && hero_has_flag(vf, nf && nf > vf ? nf : b + strlen(b), flag)
                             : nf && !hero_has_flag(nf, b + strlen(b), flag));
            file = hit ? strstr(b, "\n  resources {") : 0;
            file = file ? strstr(file, "file: \"") : 0;
            end = file ? strchr(file + 7, '"') : 0;
            if (next) *next = keep;
            if (end && end - (file + 7) > 4 && (size_t)(end - (file + 7)) < cap && !memcmp(end - 4, ".png", 4)) {
                memcpy(out, file + 7, (size_t)(end - (file + 7)));
                out[end - (file + 7)] = 0;
                return 1;
            }
            b = next ? next + 1 : 0;
        }
    }
    return 0;
}

/* Reads root's picture list for theme and looks flag up in it (see hero_find). */
static int hero_find_in(const char* root, const char* theme, int flag, int named_only, char* out, size_t cap) {
    char path[512];
    FILE* f;
    long n;
    char* text;
    int found = 0;
    snprintf(path, sizeof path, HERO_LIST_FMT, root, theme);
    if (!(f = fopen(path, "rb"))) return 0;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < 16L * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0 &&
        (text = (char*)malloc((size_t)n + 1)) != 0) {
        if (fread(text, 1, (size_t)n, f) == (size_t)n) {
            text[n] = 0;
            found = hero_find(text, flag, named_only, out, cap);
        }
        free(text);
    }
    fclose(f);
    return found;
}

/* The picture this car shows, as a path relative to root/opt/hmi/ID5/data/ro/ (e.g. bmw/.../id6hero_f30.png):
 * a picture the M list names for the car first, then (brand 00 BMW or 04 BMW M) the BMW list with its default: an
 * F82 M4 reports 04 and its M list names only F90/F97/F98 (issue 29). Other brands only ever get an M picture named
 * for the car. Returns 0, or -1 if there is none. */
static int hero_pick(const char* root, const char* brand, int flag, char* rel, size_t cap) {
    if (flag <= 0) return -1;
    if (hero_find_in(root, "bmwm", flag, 1, rel, cap)) return 0;
    if ((!strcmp(brand, "00") || !strcmp(brand, "04")) && hero_find_in(root, "bmw", flag, 0, rel, cap)) return 0;
    return -1;
}
/* The car's series (F82, G30, ...) from the Model= line of iDrive's carplay.ini. Returns 1 if found. */
static int hero_series(const char* ini, char out[4]) {
    FILE* f = fopen(ini, "r");
    char line[256];
    int found = 0;
    if (!f) return 0;
    while (!found && fgets(line, sizeof line, f)) {
        if (strncmp(line, "Model=", 6) == 0 && (line[6] == 'F' || line[6] == 'G' || line[6] == 'I') &&
            line[7] >= '0' && line[7] <= '9' && line[8] >= '0' && line[8] <= '9') {
            out[0] = line[6]; out[1] = line[7]; out[2] = line[8]; out[3] = 0;
            found = 1;
        }
    }
    fclose(f);
    return found;
}
#endif
