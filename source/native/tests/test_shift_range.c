/* MShift's rev range (src/shift_range.h, src/shift_view.h): 8000 draws exactly what it always did; a smaller range
 * uses the whole dial, moves the shift points and the lights' approach with it; the range comes from the file the
 * installer writes beside the screen pack, and anything else in that file leaves 8000. */
#include <assert.h>
#include <stdio.h>
#include "../src/shift_view.h"

static void write_range(const char *text) {
    FILE *f = fopen("build/range_test/MShift-rev-range", "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}

int main(void) {
    uint32_t image[SV_MODELS];
    sv_state st;
    int rpm;
    for (rpm = -1; rpm <= 9000; rpm += 7) {   /* 8000: the old rules, step for step */
        unsigned old_bars = rpm > 0 ? (unsigned)(rpm + 125) / 250u : 0u;
        int approach = rpm - (6500 - 2000);
        unsigned old_lights = approach > 0 ? (unsigned)approach * 12u / 2000u : 0u;
        if (old_bars > 32u) old_bars = 32u;
        if (old_lights > 13u) old_lights = 13u;
        assert(shift_bars(rpm) == old_bars);
        assert(shift_lights(rpm, 6500, 0) == old_lights);
    }
    assert(sv_target_rpm(0) == 5500u && sv_target_rpm(15) == 7000u);
    shift_extended = 1;
    assert(shift_target_count(kShiftTargetCount) == 26u);
    image[SHIFT_REDLINE_MODEL]=56040u;
    shift_redline_model(image,7600u);
    assert(image[SHIFT_REDLINE_MODEL]==56036u);
    shift_redline_model(image,7550u);
    assert(image[SHIFT_REDLINE_MODEL]==56036u);
    for (unsigned point = 16; point < 26; ++point)
        assert(sv_target_rpm(point) == 5500u + point * 100u);
    memset(&st, 0, sizeof st);
    sv_models(image, &st, 7599, 100, 7, 21, SPEED_KMH);
    assert(!st.shift_on && image[55] == kLightBase + 11u);
    assert(image[56] == 56005u && image[68] == 56015u && image[74] == 56025u);
    sv_models(image, &st, 7600, 100, 7, 21, SPEED_KMH);
    assert(st.shift_on && image[55] == kLightBase + 13u && image[69] == kStatusShift);
    sv_models(image, &st, 7500, 100, 7, 21, SPEED_KMH);
    assert(st.shift_on);
    sv_models(image, &st, 7499, 100, 7, 21, SPEED_KMH);
    assert(!st.shift_on);
    sv_models(image, &st, -1, -1, -1, 21, SPEED_KMH);
    assert(image[69] == kStatusNoData && !st.shift_on);


    assert(system("mkdir -p build/range_test") == 0);
    write_range("banana\n");
    shift_range_load("build/range_test/MShift_screen.pak");
    assert(shift_top == 8000u);
    write_range("4321\n");
    shift_range_load("build/range_test/MShift_screen.pak");
    assert(shift_top == 8000u);
    shift_range_load("build/no_such_folder/MShift_screen.pak");
    assert(shift_top == 8000u);
    write_range("5000\n");
    shift_range_load("build/range_test/MShift_screen.pak");
    assert(shift_top == 5000u && shift_target_count(kShiftTargetCount) == 16u);

    assert(sv_target_rpm(0) == 3000u && sv_target_rpm(10) == 4000u && sv_target_rpm(15) == 4500u);
    assert(shift_bars(2500) == 16u && shift_bars(4999) == 32u && shift_bars(5000) == 32u && shift_bars(9000) == 32u);
    assert(shift_lights(2750, 4000, 0) == 0u && shift_lights(3375, 4000, 0) == 6u && shift_lights(3999, 4000, 0) == 11u);
    memset(&st, 0, sizeof st);
    sv_models(image, &st, 4000, 100, 7, 10, SPEED_KMH);   /* at the 4,000 shift point of the 5,000 dial */
    assert(st.shift_on && image[55] == kLightBase + 13u);
    assert(image[54] == SV_TACH_LOW + 16u && image[59] == SV_TACH_HIGH + 10u);   /* 26 of 32 steps: 4000 / 5000 */
    sv_models(image, &st, 3890, 100, 7, 10, SPEED_KMH);   /* 110 below: off again */
    assert(!st.shift_on);

    write_range("6000");
    shift_range_load("build/range_test/MShift_screen.pak");
    assert(shift_top == 6000u && sv_target_rpm(0) == 4000u);
    write_range("7000\r\n");
    shift_range_load("build/range_test/MShift_screen.pak");
    assert(shift_top == 7000u && sv_target_rpm(0) == 5000u);
    puts("MShift rev range: 8000 unchanged; 5000 / 6000 / 7000 use the whole dial, move the shift points and lights; a bad file leaves 8000.");
    return 0;
}
