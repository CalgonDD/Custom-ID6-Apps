// src/sport_gauge.h on the PC: the figures, passing through, the build check and the trial. With arguments
// "<build name> <HmiMain3D file>" (private files, by hand) it checks that this program is exactly that build.
#include "../src/sport_gauge.h"
#include <assert.h>
#include <stdlib.h>
#include <string>
static std::string elf;
static uint32_t u32(size_t o) { uint32_t v; memcpy(&v, elf.data() + o, 4); return v; }
static bool read_elf(uint32_t a, void* out, size_t n) {
    const uint32_t ph = u32(28), count = u32(44) & 0xffffu;
    for (uint32_t i = 0; i < count; ++i) {
        const size_t p = ph + 32u * i;
        if (u32(p) == 1 && a >= u32(p + 8) && a - u32(p + 8) + n <= u32(p + 16)) { memcpy(out, elf.data() + u32(p + 4) + a - u32(p + 8), n); return true; }
    }
    return false;
}
// A made-up iDrive holding one build's table, spoiled in one place.
static int spoil;
static bool fake(uint32_t a, void* out, size_t n) {
    static const char type[] = "25CDevCarInstrumentsOfSport";
    static const uint32_t tell[7] = {0xe92d4830u, 0xe28db00cu, 0xe24dd010u, 0xe1a04000u, 0xe5d03008u, 0xe3530000u, 0x0a000009u};
    const SgBuild& b = kSgBuilds[3];
    uint32_t t[kSgTableWords] = {0u - 24u, 0x500u};
    for (unsigned i = 2; i < kSgTableWords; ++i) t[i] = 0x1000u + 16u * i;
    if (a == b.table - 8u && n == sizeof t) { if (spoil == 1) t[0] = 0; memcpy(out, t, n); return true; }
    if (a == 0x504u) { const uint32_t v = 0x600u; memcpy(out, &v, 4); return true; }
    if (a == 0x600u) { memcpy(out, type, n); if (spoil == 2) static_cast<char*>(out)[5] = 'x'; return true; }
    if (a >= 0x1050u && a <= 0x1080u) { const uint32_t v = spoil == 3 && a == 0x1080u ? 1u : 0xe2400018u; memcpy(out, &v, 4); return true; }
    if (a == b.tell) { memcpy(out, tell, n); if (spoil == 4) static_cast<char*>(out)[24] = 1; return true; }
    return false;
}
// The file is there and starts with this.
static bool holds(const char* file, const char* text) {
    char l[16] = "";
    FILE* f = fopen(file, "r");
    if (!f) return false;
    if (!fgets(l, sizeof l, f)) l[0] = 0;
    fclose(f);
    return strncmp(l, text, strlen(text)) == 0;
}
static void tools_on(const char* file) { FILE* f = fopen(file, "w"); assert(f); fputs("1 0 0\n", f); fclose(f); }   // as mtools_plugin.cpp setDyno

int main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; i += 2) {
        FILE* f = fopen(argv[i + 1], "rb"); assert(f);
        fseek(f, 0, SEEK_END); elf.resize(static_cast<size_t>(ftell(f))); rewind(f);
        assert(fread(&elf[0], 1, elf.size(), f) == elf.size()); fclose(f);
        const SgBuild* b = sg_select_build(read_elf);
        unsigned n = 0;
        for (unsigned k = 0; k < kSgBuildCount; ++k) n += sg_table_ok(read_elf, kSgBuilds[k]) ? 1u : 0u;
        printf("%s -> %s, %u match\n", argv[i], b ? b->name : "none", n);
        assert(b && n == 1 && !strcmp(b->name, argv[i]));
    }
    assert(!sg::live.valid);
    assert(sg_select_build(fake) == &kSgBuilds[3]);
    for (spoil = 1; spoil <= 4; ++spoil) assert(!sg_select_build(fake));

    SgLive live = {500u, 5000u, 1000u, 0u, 0u, 1u, 0u, 0u};   // 500 Nm at 5,000 rpm = 351 hp
    SgShown s = sg_values(400u, 500u, live, 1100u);
    assert(s.ours && s.v[0] == 400u && s.v[1] == 500u && s.v[2] == 88u && s.v[3] == 100u);
    live.nm = 700u; s = sg_values(400u, 500u, live, 1100u); assert(s.v[2] == 100u && s.v[3] == 100u);   // never over the end
    live.topHp = 491u; live.topNm = 700u; s = sg_values(400u, 500u, live, 1100u);   // more than the car's scale: ours is bigger
    assert(s.v[0] == 500u && s.v[1] == 700u && s.v[2] == 98u && s.v[3] == 100u);
    {   // chosen in Tools: exactly that, over or under the car's own; one of the two may stay automatic
        const char* const top = "build/test-sport-top.txt";
        static const struct { const char* text; uint32_t hp, nm; } kSet[] = {
            {"600 0\n", 600u, 700u}, {"300 1200\n", 300u, 1200u}, {"0 0\n", 500u, 700u}, {"600\n", 500u, 700u},
            {"99999 5\n", 500u, 700u}, {"-1 400\n", 500u, 400u}, {"x", 500u, 700u}, {"", 500u, 700u}};
        for (unsigned i = 0; i < sizeof kSet / sizeof kSet[0]; ++i) {
            FILE* f = fopen(top, "w"); assert(f); fputs(kSet[i].text, f); fclose(f);
            sg_read_set(top, &live); s = sg_values(400u, 500u, live, 1100u);
            if (s.v[0] != kSet[i].hp || s.v[1] != kSet[i].nm) { printf("'%s' -> %u %u\n", kSet[i].text, s.v[0], s.v[1]); return 1; }
        }
        live.setHp = 300u; assert(sg_values(400u, 500u, live, 1100u).v[2] == 100u);   // 367 hp of 300: at the end, not over
        remove(top); sg_read_set(top, &live); assert(!live.setHp && !live.setNm);
    }
    live.nm = 0; s = sg_values(400u, 500u, live, 1100u); assert(s.ours && !s.v[2] && !s.v[3]);
    assert(sg_values(400u, 500u, live, 1000u + kSgFreshMs - 1u).ours && !sg_values(400u, 500u, live, 1000u + kSgFreshMs).ours);   // old: BMW's
    assert(!sg_values(0u, 500u, live, 1100u).ours && !sg_values(400u, 0u, live, 1100u).ours && !sg_values(400u, 9999u, live, 1100u).ours);
    live.at = 0xffffff00u; assert(sg_values(400u, 500u, live, 0x10u).ours);   // the clock's low half goes round
    live.valid = 0; assert(!sg_values(400u, 500u, live, 0x10u).ours);

    const char* const file = "build/test-sport-gauge.txt"; remove(file);
    { SgTrial t(file); t.load(); assert(!t.on() && !t.tripped()); t.done(); t.tick(90000, true, true); assert(!holds(file, "")); }   // off: no file, none made
    tools_on(file);
    { SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); t.tick(100, true, false); t.tick(5 + kSgGoodMs - 1, true, false); }   // ended early
    { SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); t.tick(5 + kSgGoodMs, false, false); t.tick(6 + kSgGoodMs, true, false); }   // got through
    { SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); t.done(); }   // iDrive ended in good order
    for (int i = 0; i < 2; ++i) { SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); }   // two crashes while taking over
    { SgTrial t(file); t.load(); assert(!t.on() && t.tripped()); }
    assert(holds(file, "-2\n"));   // Tools' page says why
    { SgTrial t(file); t.load(); assert(!t.on() && !t.tripped()); t.done(); }   // stays off, the reason stays
    assert(holds(file, "-2\n")); tools_on(file);   // can be switched on again
    for (int i = 0; i < 2; ++i) { SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); t.tick(5 + kSgGoodMs, true, false); t.tick(90000, true, true); assert(t.armed()); }   // two as the page opens
    { SgTrial t(file); t.load(); assert(t.tripped()); }
    tools_on(file);
    { SgTrial t(file); t.load(); assert(t.on()); t.switchOff(kSgNotHere); assert(!t.on() && holds(file, "-1\n")); }
    // Tools removed the file while Drive runs: Drive stops, and never makes it again.
    for (int step = 0; step < 3; ++step) {
        tools_on(file);
        SgTrial t(file); t.load(); assert(t.on() && t.begin(kSgTake, 5)); remove(file);
        if (step == 0) t.done(); else if (step == 1) t.tick(5 + kSgGoodMs, true, false); else t.tick(100, true, true);
        assert(!t.on() && !t.armed() && !holds(file, ""));
        t.done(); assert(!holds(file, ""));
    }
    { SgTrial t("build/no/such/folder/x"); t.load(); assert(!t.on() && !t.begin(kSgTake, 5)); }
    puts("sport gauge: ok");
    return 0;
}
