#!/usr/bin/env python3
# cb_window_decide (settings.h): env forces on/off, else the default (Mali copy mode only). There is no
# menu setting: on the Odin/Turnip (placed heap) the window measured +2.58 ms GPU (amaral.41), so it
# stays off there unless LARECOMP_CB_WINDOW=1 forces it.
import pathlib, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
main = r'''
#include <assert.h>
#include <stdio.h>
#include "settings.h"
int main(void) {
    // Odin/Turnip: placed heap, not copy mode, not Mali - off by default, env can force it
    assert(!cb_window_decide(-1, true, false, false));
    assert(!cb_window_decide(0, true, false, false));
    assert(cb_window_decide(1, true, false, false));
    // Mali copy mode: the default stays on without env
    assert(cb_window_decide(-1, false, true, true));
    assert(!cb_window_decide(0, false, true, true));
    assert(cb_window_decide(1, false, true, true));
    // neither heap path: never on, whatever asks
    assert(!cb_window_decide(1, false, false, false));
    assert(!cb_window_decide(-1, false, false, true));
    puts("cb_window: PASS");
    return 0;
}
'''
# No setting, no session capture: the env is read where cbwin_wanted runs, and a stale cb_window/pad_icons
# key in the ini falls through to bind_settings_load, which ignores unknown keys.
exec_c = (ROOT / "runtime/nvn/vulkan/exec.c").read_text()
settings_h = (ROOT / "runtime/settings.h").read_text()
assert "cbwin_capture_session" not in exec_c
assert "g_settings.cb_window" not in exec_c
assert "cb_window;" not in settings_h and "pad_icons" not in settings_h

with tempfile.TemporaryDirectory() as d:
    src = pathlib.Path(d) / "main.c"; src.write_text(main)
    exe = pathlib.Path(d) / "t"
    subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-I", str(ROOT / "runtime"),
                    str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
