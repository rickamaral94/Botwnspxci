#!/usr/bin/env python3
# (fase10-cbwin) cb_window_decide (settings.h): env forces on/off with priority, else the menu setting
# captured at session start, else the old default (Mali copy mode only). Placed heap (Turnip/Odin) is
# the new case: setting on -> window on; setting off -> unchanged from before this phase.
import pathlib, subprocess, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
main = r'''
#include <assert.h>
#include <stdio.h>
#include "settings.h"
int main(void) {
    // Odin/Turnip: placed heap, not copy mode, not Mali
    assert(!cb_window_decide(-1, false, true, false, false));  // default off, as before
    assert(cb_window_decide(-1, true, true, false, false));    // menu setting turns it on
    assert(!cb_window_decide(0, true, true, false, false));    // env 0 wins over the setting
    assert(cb_window_decide(1, false, true, false, false));    // env 1 wins over the setting
    // Mali copy mode: old default stays on without env or setting
    assert(cb_window_decide(-1, false, false, true, true));
    assert(!cb_window_decide(0, false, false, true, true));
    // neither heap path: never on, whatever asks
    assert(!cb_window_decide(1, true, false, false, false));
    assert(!cb_window_decide(-1, true, false, false, true));
    puts("cb_window: PASS");
    return 0;
}
'''
# (fase13-cbwin-capture) The launcher inits Vulkan before the start-screen toggle can be touched, so
# the lazy first-call capture froze the previous ini value. boot() must recapture at game start.
exec_c = (ROOT / "runtime/nvn/vulkan/exec.c").read_text()
main_c = (ROOT / "runtime/main.c").read_text()
assert "void cbwin_capture_session(void)" in exec_c
assert "atomic_store_explicit(&cbwin_session, g_settings.cb_window ? 1 : 0" in exec_c
assert main_c.index("settings_load();") < main_c.index("cbwin_capture_session();") < main_c.index("kernel_init();")

with tempfile.TemporaryDirectory() as d:
    src = pathlib.Path(d) / "main.c"; src.write_text(main)
    exe = pathlib.Path(d) / "t"
    subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-I", str(ROOT / "runtime"),
                    str(src), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
