// Runtime edits of known game textures, made on upload (runtime/nvn/texpatch.c): where controller-style button
// prompts and similar UI edits go. Shared by the Metal and Vulkan backends.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "nvn.h"

#define TEXPATCH_UNKNOWN (-2)  // (backend's cached id before the first identification)

// Which of the known textures `t` is (by its contents), or -1.
int texpatch_identify(const NvnTexture *t);
// (fase11-icones-uso) Discovery by use: is `t`, sampled by a fragment draw into the presented image,
// shaped like a UI/glyph atlas worth logging? Upload-time discovery (amaral.37/.38) never saw the
// atlas - it is resident before the menus open, and 1151 of 1297 upload lines were one dynamic
// 47x47 texture. Peanuts Native instead patches the NinDev-HardKey font archive as the game opens
// it; BOTW reads its RomFS as a raw image here, so the atlas is found by where it is drawn.
// dynamic/gpu_owned/presented are the backend's flags (the scene composite and render targets
// are not atlases; the repeated dynamic 47x47 is excluded by shape too).
bool texpatch_use_candidate(const NvnTexture *t, bool dynamic, bool gpu_owned, bool presented);
// Changes whenever the wanted look of the known textures changes: backends re-upload identified textures when it
// differs from the value they uploaded with.
uint32_t texpatch_generation(void);
// Rewrites level `lv` of known texture `id` in place: `blocks` = its linear data in the texture's own format
// (rows of 4x4 blocks, `row` bytes apart; RGBA8 rows for uncompressed).
void texpatch_apply(int id, uint32_t lv, uint8_t *blocks, uint32_t w, uint32_t h, uint32_t row);
