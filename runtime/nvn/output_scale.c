// Output resolution, shared by the Metal and Vulkan backends (each calls output_scale() once per presented frame).
// BOTW draws its 3D scene into targets of 1600x900 (docked; its own dynamic resolution goes down to 1280x720) and
// composes it into its final 1920x1080 image with the HUD. The final image's targets are allocated at (sx, sy) times
// their size - the window's resolution, so the HUD is sharp - and the scene's at (scene_sx, scene_sy) times theirs
// (vulkan/textures.c RS_OUT / RS_SCENE); the image is then drawn into (vx, vy, vw, vh) of the window. Video tab
// "Internal resolution" (g_settings.res_mode) sets the scene's, "Output resolution" (g_settings.out_lines) caps the
// final image's (else the window's):
//   Match display  the scene at the size it takes in the final image
//   1x .. 4x       N times the Switch's docked scene: 900 lines x N; capped to the GPU's 16384-pixel texture limit
//   .80x / .75x / .50x / .25x  of Match display (80%: fase8-odin-60, the measured useful floor on the Odin)
//   Dynamic        Match display, lowered in steps while the GPU can't hold the frame rate and raised again when it
//                  can (each change reallocates the render targets: a short hitch, so it changes rarely, with hysteresis)
// Test overrides: LARECOMP_SCALE=<f> (the scene's height = 900 x f), LARECOMP_WIDE_TEST=<f> (a window of that shape -
// its aspect over 16:9 - in the middle of the real one, as if the screen were that).
// (fase7-odin-60) The scale collection's forced scene share (output_scale_set_scene_share_override) sits over
// Internal resolution, Dynamic and LARECOMP_SCALE while set, and Dynamic can aim at an opt-in GPU budget
// (LARECOMP_DYN_BUDGET_MS, output_scale_dyn_budget_ms) instead of the frame-rate mode's: neither changes any
// default.
#include <math.h>
#include <stdlib.h>

#include "../hle.h"
#include "../settings.h"
#include "output_scale.h"
#include "../framepace.h"

#define MAX_TEX 16384.0
#define SCENE_LINES 900.0  // (BOTW's docked 3D scene: 1600x900)

// Dynamic resolution: a factor on the Match display scale, 0.5 .. 1 in 0.05 steps.
static double g_dyn = 1.0;
static double g_dyn_gpu_sum, g_dyn_dt_sum, g_last_t;
static int g_dyn_n, g_dyn_gpu_n, g_dyn_good;
static double g_dyn_cool_until, g_dyn_probe_wait = 5.0, g_dyn_probe_at;
static double g_dyn_last_raise = -100;
#ifdef __ANDROID__
// The GPU's time per frame over the whole window: its busy total (vulkan/exec.c) at the window's start and end over
// the frames in it. The per-frame value comes in bursts (a submission's timestamps are read when its ring slot is
// reused): frames that read 0 were left out of the average, which doubled it - 23 ms "a frame" where the GPU worked
// ~13 (Odin 2, 2026-10-30) - and windows that read only 0s had no GPU time at all; the scale fell to its floor in a
// scene the CPU held, the image softer for nothing
extern uint64_t diag_gpu_busy_total_ns(void);
static uint64_t g_dyn_gpu_t0;
#endif

double output_scale_dyn_budget_ms(void) {
    const char *e = getenv("LARECOMP_DYN_BUDGET_MS");
    if (!e || !*e) return 0;
    char *end = NULL;
    double v = strtod(e, &end);
    if (end == e || (end && *end) || !isfinite(v) || v < 5.0 || v > 50.0) return 0;  // (invalid: no budget)
    return v;
}

// (fase7) the collection's forced share of the Match-display scene size; 0: none. Written and read on the
// render thread (diag_present applies it, output_scale runs per presented frame).
static double g_scene_share_override;
void output_scale_set_scene_share_override(double share) {
    g_scene_share_override = isfinite(share) && share > 0 ? fmin(fmax(share, 0.25), 1.0) : 0;
}
double output_scale_scene_share_override(void) { return g_scene_share_override; }

static void dyn_window_start(void) {
    g_dyn_dt_sum = g_dyn_gpu_sum = 0;
    g_dyn_n = g_dyn_gpu_n = 0;
#ifdef __ANDROID__
    g_dyn_gpu_t0 = diag_gpu_busy_total_ns();
#endif
}

static void dyn_update(double now, double gpu_ms) {
    if (g_last_t <= 0) { g_last_t = now; dyn_window_start(); return; }
    double dt = (now - g_last_t) * 1000.0;
    g_last_t = now;
    if (dt > 250) { dyn_window_start(); return; }  // (loading, menus, a stall: not the GPU's steady state)
    double want = framepace_on() && framepace_target() > 0 ? 1000.0 / framepace_target() : 1000.0 / 30;  // (ms a frame)
#ifdef __ANDROID__
    // the frame rate it keeps: 60 with Frame rate at 60 fps, else 30 - Auto's 60 comes by itself where the GPU has room.
    // (Aiming at Auto's tries for 60 took the scale to its floor while the game stayed at 30: POCO F7 Ultra, 2026-10-25)
    want = fps_mode_now() == 2 || fps_mode_now() == 4 || fps_mode_now() == 5 ? want : fps_mode_now() == 3 ? 1000.0 / 20 : 1000.0 / 30;  // (45: its 22 ms; 120: 8.3)
#endif
    g_dyn_dt_sum += dt;
    g_dyn_n++;
    if (gpu_ms >= 0) { g_dyn_gpu_sum += gpu_ms; g_dyn_gpu_n++; }
    if (g_dyn_n < 30) return;  // decide every ~half second
    double avg_dt = g_dyn_dt_sum / g_dyn_n, avg_gpu = g_dyn_gpu_n ? g_dyn_gpu_sum / g_dyn_gpu_n : -1;
#ifdef __ANDROID__
    {
        uint64_t total = diag_gpu_busy_total_ns();
        bool measured = total > 0;  // (no GPU timestamps on this device: the frame time alone, below)
        avg_gpu = total > g_dyn_gpu_t0 ? (double)(total - g_dyn_gpu_t0) / 1e6 / g_dyn_n : -1;
        (void)gpu_ms;
        if (measured && avg_gpu < 0) { dyn_window_start(); return; }  // (no submission read back yet: decide next time)
    }
#endif
    dyn_window_start();
    if (now < g_dyn_cool_until) return;
    double prev = g_dyn;
    // The GPU's share of the frame: with the frame generation on, its own work (not in gpu_ms: it submits apart) comes
    // out of the frame's budget too - the real frame has to leave it room, or it misses its slot and the screen shows
    // an image twice (vulkan/framegen.c)
    double want_gpu = want;
    // (fase7) opt-in budget: Dynamic aims at this GPU time instead of the frame-rate mode's (15.5 ms aims at
    // 60 from 40/45). The frame time stops being the criterion - in 40/45 it sits at ~25 ms by pacing, which
    // would lower the scale however little GPU the frame took - so with a budget the GPU time alone decides,
    // with its own hysteresis below. Unset, everything here is exactly as before.
    double budget = output_scale_dyn_budget_ms();
    if (budget > 0) want_gpu = budget;
#ifdef __ANDROID__
    {
        extern double fg_gpu_ms_per_real(void);
        double fg = fg_gpu_ms_per_real();
        if (fg > 0) want_gpu = fmax(want_gpu * 0.5, want_gpu - fg);
    }
#endif
    // With the GPU's time: slow frames lower the scale only while the GPU is busy most of them - else the CPU holds
    // them, and a smaller image doesn't help (on the POCO 36 ms frames with 25 ms of GPU kept lowering it)
    bool slow = budget > 0 ? (avg_gpu >= 0 ? avg_gpu > want_gpu : avg_dt > want_gpu * 1.04)
                : avg_gpu >= 0 ? avg_gpu > want_gpu * 0.87 || (avg_dt > want * 1.08 && avg_gpu > want_gpu * 0.7)
                               : avg_dt > want * 1.04;
    if (slow) {
        bool far = budget > 0 ? avg_gpu > want_gpu * 1.3 : avg_dt > want * 1.3;
        g_dyn = fmax(0.5, g_dyn - (far ? 0.1 : 0.05));
        g_dyn_good = 0;
        if (now - g_dyn_last_raise < 3.0) g_dyn_probe_wait = fmin(g_dyn_probe_wait * 2, 60.0);  // raised too eagerly
    } else if (g_dyn < 1.0) {
        g_dyn_good++;
        // with GPU timing: raise when there is clear headroom; without (Vulkan): probe upwards now and then
        // (with it too, a raise that had to be taken back soon waits longer before the next: g_dyn_probe_wait - the
        // POCO swung 0.55 <-> 0.70 every couple of seconds, each change reallocating the targets)
        // (with a budget the raise band is 85% of it, not 63%: 63% of 15.5 is 9.8 ms, a headroom the scene
        // never shows, so the factor would only ever fall; the good-window and probe gates still apply)
        bool room = avg_gpu >= 0 ? avg_gpu < want_gpu * (budget > 0 ? 0.85 : 0.63) && g_dyn_good >= 4 && now >= g_dyn_probe_at
                                 : now >= g_dyn_probe_at && g_dyn_good >= 2 * (int)g_dyn_probe_wait;
        if (room) { g_dyn = fmin(1.0, g_dyn + 0.05); g_dyn_good = 0; g_dyn_last_raise = now; g_dyn_probe_at = now + g_dyn_probe_wait; }
    }
    g_dyn = round(g_dyn * 20) / 20;
    if (g_dyn != prev) {
        g_dyn_cool_until = now + 1.5;
        LOG("[dynres] %.2f -> %.2f (frame %.1f ms, gpu %.1f ms of %.1f)\n", prev, g_dyn, avg_dt, avg_gpu, want_gpu);
    }
}

double output_scale_dynamic_factor(void) { return g_dyn; }

void output_scale(double dw, double dh, bool reshape_allowed, double now, double gpu_ms, OutScale *o) {
    if (!(dw > 0 && dh > 0 && isfinite(dw) && isfinite(dh))) {
        *o = (OutScale){.sx = 0.1, .sy = 0.1, .scene_sx = 0.1, .scene_sy = 0.1, .shape = 1.0};
        return;
    }
    double fit = fmin(dw / 1920.0, dh / 1080.0);
    static bool env_init;
    static double forced, wide_test;
    if (!env_init) {
        env_init = true;
        forced = getenv("LARECOMP_SCALE") ? atof(getenv("LARECOMP_SCALE")) : 0;
        if (!isfinite(forced) || forced <= 0) forced = 0;
        wide_test = getenv("LARECOMP_WIDE_TEST") ? atof(getenv("LARECOMP_WIDE_TEST")) : 0;
        if (!isfinite(wide_test) || wide_test <= 0 || wide_test > 16.0) wide_test = 0;
    }
    double ox = 0, oy = 0;  // (LARECOMP_WIDE_TEST: a window of that shape in the middle of the real one, as a screen)
    if (wide_test > 0) {
        double ww = fmin(dw, dh * 16.0 / 9.0 * wide_test), wh = ww / (16.0 / 9.0 * wide_test);
        ox = (dw - ww) / 2, oy = (dh - wh) / 2, dw = ww, dh = wh;
        fit = fmin(dw / 1920.0, dh / 1080.0);
    }
    double shape = (dw / dh) / (16.0 / 9.0);
    // Wider than 16:9 widens the view and HUD; narrow landscape (dw >= dh: 16:10, 3:2, 4:3, unfolded Fold) fills
    // the screen via Vert+ FOV and fitted UI when camera hooks are active. Portrait (dw < dh) and unhooked versions
    // (1.0.0, 1.6.0: reshape_allowed false) keep a centered 16:9 image with bars.
    bool reshape = reshape_allowed && (shape > 1.005 || (shape < 0.995 && dw >= dh));
    if (!reshape) shape = 1.0;
    // the final image: the window's resolution, in units of the Switch's 1080 lines
    double h = fmax(reshape ? dh / 1080.0 : fit, 0.1);
    double sx = h * shape, sy = h, h_screen = h;
    bool out_auto = false;
    {   // Video tab "Output resolution" (g_settings.out_lines): the final image at most that many lines, scaled up to the
        // window when presented - the game's last passes and the scene's upscale over fewer pixels, the HUD softer
        // (LARECOMP_OUT_LINES=<n> for tests: the same, over the setting)
        static double env_lines = -1;
        if (env_lines < 0) env_lines = getenv("LARECOMP_OUT_LINES") ? atof(getenv("LARECOMP_OUT_LINES")) : 0;
        out_auto = env_lines <= 0 && g_settings.out_lines == OUT_AUTO;  // (Auto: 1080 lines at most)
        // Auto with RAM saving on (vulkan/exec.c vk_low_ram - the weak devices): 720. On a Galaxy Tab A9+ (Adreno 619,
        // 1920x1200) the scene's upscale and the final image's passes at 1080 lines took ~23 of the frame's ~74 ms of
        // GPU; 720 lines: 13.2 -> 14.7 fps in the world (2026-11-14)
        extern bool vk_low_ram(void);
        double auto_lines = vk_low_ram() ? 720 : 1080;
        double out_lines = env_lines > 0 ? env_lines : out_auto ? auto_lines : g_settings.out_lines;
        if (out_lines > 0 && sy * 1080.0 > out_lines) { double k = out_lines / (sy * 1080.0); sx *= k; sy *= k; }
    }
    h = sy;  // (Match display below: the final image's size, which is the screen's unless Output resolution is lower)
    double cap = fmin(MAX_TEX / (1920.0 * sx), MAX_TEX / (1080.0 * sy));
    if (cap < 1.0) { sx *= cap; sy *= cap; }
    o->sx = sx; o->sy = sy; o->shape = shape;
    // the 3D scene, in units of its own 900 lines: the size it takes in the final image (Match display), or N times
    // the Switch's
    double hs;
    int mode = g_settings.res_mode;
    if (g_scene_share_override > 0) {
        // (fase7) a share of the Match-display scene size itself, so 90% is 90% of the base window on any
        // screen - the Q shares below are of the display and can cap at Match on a taller one. Dynamic is
        // not updated while this holds: its factor resumes untouched when the override clears.
        hs = h * 1080.0 / SCENE_LINES * g_scene_share_override;
    } else if (forced > 0) hs = forced;
    else if (mode >= 1 && mode <= 8) hs = mode;
    else {
        hs = h * 1080.0 / SCENE_LINES;  // Match display
        // (Auto output: the shares below are of the screen's lines, as they were before it - only the final image is
        // smaller - and at most the scene's size in it: 50% on a 1440-line screen stays 720 lines, 75% is 1080)
        double base = out_auto ? h_screen * 1080.0 / SCENE_LINES : hs, share = 1.0;
        if (mode == RES_DYNAMIC) { dyn_update(now, gpu_ms); share = g_dyn; }
        else if (mode == RES_Q80) share = 0.80;
        else if (mode == RES_Q75) share = 0.75;
        else if (mode == RES_Q25) share = 0.25;
        else if (mode == RES_Q50) share = 0.5;
        if (mode != RES_MATCH) hs = fmin(base * share, hs);
    }
    hs = fmax(hs, 0.1);
    o->scene_sx = hs * shape; o->scene_sy = hs;
    double scap = fmin(MAX_TEX / (1920.0 * o->scene_sx), MAX_TEX / (1080.0 * o->scene_sy));
    if (scap < 1.0) { o->scene_sx *= scap; o->scene_sy *= scap; }
    // where the image goes in the window: fills it when reshaped, else a fitted 16:9 box
    if (reshape) { o->vw = dw; o->vh = dh; }
    else { o->vw = 1920.0 * fit; o->vh = 1080.0 * fit; }
    o->vx = ox + (dw - o->vw) / 2; o->vy = oy + (dh - o->vh) / 2;
}
