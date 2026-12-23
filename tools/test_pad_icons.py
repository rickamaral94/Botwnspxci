#!/usr/bin/env python3
# (fase9-icones-xbox) texpatch_generation() follows Settings.pad_icons, so toggling Switch/Xbox in
# Controls re-uploads identified prompt textures; identify() stays -1 until the glyph atlas is known
# from the discovery log ([texpatch] lines in vulkan/textures.c).
import pathlib, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
main = r'''
#include <assert.h>
#include <stdio.h>
#include "settings.h"
#include "nvn/texpatch.h"
Settings g_settings;
int main(void) {
    g_settings.pad_icons = PAD_ICONS_SWITCH;
    assert(texpatch_generation() == 0);
    g_settings.pad_icons = PAD_ICONS_XBOX;
    assert(texpatch_generation() == 1);
    assert(texpatch_identify(0) == -1);  // (no atlas identified yet: discovery build)
    // (fase11) discovery by use: UI-shaped sampled texture in, dynamic 47x47 / targets out
    NvnTexture t = {0};
    t.format = 0x25; t.target = 1; t.width = 1024; t.height = 512; t.levels = 1; t.samples = 1;
    assert(texpatch_use_candidate(&t, 0, 0, 0));
    assert(!texpatch_use_candidate(&t, 1, 0, 0));   // dynamic
    assert(!texpatch_use_candidate(&t, 0, 1, 0));   // gpu_owned (render target / scene)
    assert(!texpatch_use_candidate(&t, 0, 0, 1));   // presented
    t.width = t.height = 47;
    assert(!texpatch_use_candidate(&t, 0, 0, 0));   // the amaral.38 flood
    t.width = 1024; t.height = 512; t.format = 0x42;
    assert(!texpatch_use_candidate(&t, 0, 0, 0));   // compressed scenery format
    assert(!texpatch_use_candidate(0, 0, 0, 0));
    puts("pad_icons: PASS");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    src = pathlib.Path(d) / "main.c"; src.write_text(main)
    exe = pathlib.Path(d) / "t"
    subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-I", str(ROOT / "runtime"),
                    str(src), str(ROOT / "runtime/nvn/texpatch.c"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
