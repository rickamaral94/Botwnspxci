// Output resolution (runtime/nvn/output_scale.c), shared by the Metal and Vulkan backends.
#pragma once
#include <stdbool.h>

typedef struct {
    double sx, sy;             // the final image's render-target scale (relative to the game's 1920x1080 sizes)
    double scene_sx, scene_sy; // the 3D scene's render targets' scale (vulkan/textures.c RS_SCENE)
    double shape;              // window aspect / 16:9 when the camera is widened, else 1
    double vx, vy, vw, vh;     // where the image is drawn in the window (pixels)
} OutScale;

// dw x dh: the window's drawable size in pixels; now: seconds; gpu_ms: GPU time of the last frame (< 0: unknown)
void output_scale(double dw, double dh, bool reshape_allowed, double now, double gpu_ms, OutScale *o);
double output_scale_dynamic_factor(void);
// (fase7-odin-60) Forced scene share for the scale collection (runtime/diag.c): share of the Match-display
// scene size (1 = Match, 0.9 = 90% of it), over Internal resolution, Dynamic and LARECOMP_SCALE while set;
// <= 0 (or not finite) clears it. The final image/HUD scale is untouched, and Dynamic's factor stays frozen
// while the override holds, so clearing it resumes exactly where Dynamic was.
void output_scale_set_scene_share_override(double share);
double output_scale_scene_share_override(void);
// (fase7-odin-60) LARECOMP_DYN_BUDGET_MS=<ms>: opt-in GPU budget for Dynamic (e.g. 15.5 to aim at 60 while the
// frame-rate mode is 40/45, whose own budget is 22.2 ms). 0 when unset or invalid (outside 5..50 ms); the
// default Dynamic behaviour is unchanged without it. Read fresh at each decision, so the launcher's
// "Driver variables" field (NAME=value, applied at app start) can carry it.
double output_scale_dyn_budget_ms(void);
