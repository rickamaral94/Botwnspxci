// Known game textures edited on upload (texpatch.h). BOTW: none identified yet. LAS Recomp's version recognised
// the game's button prompt glyphs by content and redrew their labels in the controller's style (Xbox /
// PlayStation); a BOTW version does the same with BOTW's own UI archives. Discovery (fase9-icones-xbox): with
// Settings.pad_icons = Xbox (or LARECOMP_TEXPATCH_LOG=1), vulkan/textures.c logs every candidate UI texture on
// upload as [texpatch] hash/dimensions/format/label, deduplicated by content hash. That log, from a session that
// shows the prompts, is what identifies the glyph atlas here - no game files leave the device, only hashes.
#include "texpatch.h"

#include "../settings.h"

int texpatch_identify(const NvnTexture *t) { (void)t; return -1; }

bool texpatch_use_candidate(const NvnTexture *t, bool dynamic, bool gpu_owned, bool presented) {
    if (!t || dynamic || gpu_owned || presented) return false;
    uint32_t tf = t->format;  // uncompressed alpha formats (RGBA8/BGRA8 family), as the upload filter
    bool ui_fmt = (tf >= 0x25 && tf <= 0x28) || tf == 0x37 || tf == 0x38 || (tf >= 0x39 && tf <= 0x3c) ||
                  (tf >= 0x63 && tf <= 0x6c) || (tf >= 0x98 && tf <= 0x9b);
    if (!ui_fmt || t->levels > 1 || t->target != 1 || t->samples > 1 || (t->flags & 9)) return false;
    if (t->width < 32 || t->height < 32 || t->width > 4096 || t->height > 4096) return false;
    if (t->width == 47 && t->height == 47) return false;  // the dynamic texture that flooded amaral.38
    return (t->layout.layers ? t->layout.layers : 1) == 1;
}

uint32_t texpatch_generation(void) { return (uint32_t)g_settings.pad_icons; }  // (toggling the style re-uploads
                                                                               // identified prompt textures)

void texpatch_apply(int id, uint32_t lv, uint8_t *blocks, uint32_t w, uint32_t h, uint32_t row) {
    (void)id, (void)lv, (void)blocks, (void)w, (void)h, (void)row;
}
