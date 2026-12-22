// Exercise the port's scene and output scales on a 3120x1440 display without a Vulkan device.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../runtime/settings.h"
#include "../runtime/nvn/output_scale.h"
#include "../runtime/framepace.h"

Settings g_settings;
bool framepace_on(void) { return true; }
static int g_target = 120;
int framepace_target(void) { return g_target; }
int fps_mode_now(void) { return 5; }
bool vk_low_ram(void) { return false; }

static void check(int mode, int output, bool wide, int sw, int sh, int ow, int oh) {
    OutScale o;
    g_settings.res_mode = mode;
    g_settings.out_lines = output;
    output_scale(3120, 1440, wide, 0.0, 0.0, &o);
    assert(lround(o.scene_sx * 1600) == sw && lround(o.scene_sy * 900) == sh);
    assert(lround(o.sx * 1920) == ow && lround(o.sy * 1080) == oh);
}

int main(void) {
    unsetenv("LARECOMP_SCALE");
    unsetenv("LARECOMP_WIDE_TEST");
    unsetenv("LARECOMP_OUT_LINES");
    unsetenv("LARECOMP_DYN_BUDGET_MS");
    check(1, OUT_AUTO, true, 1950, 900, 2340, 1080);
    check(RES_MATCH, 1080, true, 2340, 1080, 2340, 1080);
    check(RES_Q80, 1080, true, 1872, 864, 2340, 1080);  // (fase8) 80% of Match's scene, final image untouched
    check(2, 0, true, 3900, 1800, 3120, 1440);
    check(2, 1080, true, 3900, 1800, 2340, 1080);
    check(2, 0, false, 3200, 1800, 2560, 1440);
    // (fase7) the scale collection's forced share: of the Match scene size, over Internal resolution
    // (Dynamic and 2x alike), the final image untouched; clearing it restores the mode exactly
    output_scale_set_scene_share_override(0.9);
    assert(output_scale_scene_share_override() == 0.9);
    check(RES_DYNAMIC, OUT_AUTO, true, 2106, 972, 2340, 1080);  // 90% of Match's 2340x1080
    output_scale_set_scene_share_override(0.5);
    check(2, OUT_AUTO, true, 1170, 540, 2340, 1080);
    output_scale_set_scene_share_override(2.0);  // clamped to Match
    assert(output_scale_scene_share_override() == 1.0);
    output_scale_set_scene_share_override(0);
    assert(output_scale_scene_share_override() == 0);
    check(RES_MATCH, 1080, true, 2340, 1080, 2340, 1080);
    // (fase7) Dynamic's opt-in GPU budget: unset/invalid is no budget (the default behaviour)
    assert(output_scale_dyn_budget_ms() == 0);
    setenv("LARECOMP_DYN_BUDGET_MS", "abc", 1);
    assert(output_scale_dyn_budget_ms() == 0);
    setenv("LARECOMP_DYN_BUDGET_MS", "100", 1);
    assert(output_scale_dyn_budget_ms() == 0);
    // In 40/45 pacing (a frame every 22.2 ms) with 14 ms of GPU, Dynamic without a budget holds Match:
    // 14 ms is inside the mode's 22.2 ms. With a 15.5 ms budget and 20 ms of GPU it lowers the share;
    // at 10 ms of GPU it probes back up. (The factor's state carries across the three runs, as in play.)
    g_target = 45;
    g_settings.res_mode = RES_DYNAMIC;
    g_settings.out_lines = 0;
    OutScale o;
    double t = 100.0;
    unsetenv("LARECOMP_DYN_BUDGET_MS");
    for (int i = 0; i < 45 * 15; i++) { t += 1.0 / 45; output_scale(1920, 1080, true, t, 14.0, &o); }
    assert(output_scale_dynamic_factor() == 1.0);
    setenv("LARECOMP_DYN_BUDGET_MS", "15.5", 1);
    assert(output_scale_dyn_budget_ms() == 15.5);
    for (int i = 0; i < 45 * 25; i++) { t += 1.0 / 45; output_scale(1920, 1080, true, t, 20.0, &o); }
    double lowered = output_scale_dynamic_factor();
    assert(lowered <= 0.65 && lowered >= 0.5);
    for (int i = 0; i < 45 * 70; i++) { t += 1.0 / 45; output_scale(1920, 1080, true, t, 10.0, &o); }
    assert(output_scale_dynamic_factor() > lowered + 0.1);
    unsetenv("LARECOMP_DYN_BUDGET_MS");
    puts("output scale PASS");
    return 0;
}
