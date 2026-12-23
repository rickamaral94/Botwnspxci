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
