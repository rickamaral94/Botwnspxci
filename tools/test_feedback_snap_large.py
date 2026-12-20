#!/usr/bin/env python3
"""Host test of the SNAP_LARGE gate (exec.c feedback_snap_large_on), cut from the source and built against
small stand-ins; the Adreno-name parser is device.c's vk_adreno_7xx, stubbed here with the same rule.
Run: python3 tools/test_feedback_snap_large.py"""
import os
import pathlib
import shlex
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = (ROOT / 'runtime/nvn/vulkan/exec.c').read_text()
i = SRC.index('static bool feedback_snap_large_on(void) {')
fn = SRC[i:SRC.index('static uint32_t fb_draw_count;', i)]

harness = r'''
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define __ANDROID__ 1
#define LOG(...) ((void)0)
static int ab_stub = -1;
#define AB(what) (strcmp(what, "fblarge") ? -1 : ab_stub)
static struct { bool is_turnip; struct { const char *deviceName; } props; } g_vk;
bool vk_adreno_7xx(const char *name) {  // (device.c's rule, stubbed)
    const char *a = name ? strstr(name, "Adreno") : NULL;
    if (!a) return false;
    while (*a && (*a < '0' || *a > '9')) a++;
    int n = atoi(a);
    return n >= 700 && n < 800;
}
''' + fn + r'''
int main(int argc, char **argv) {  // turnip device-name ab expected
    if (argc != 5) return 2;
    g_vk.is_turnip = atoi(argv[1]) != 0;
    g_vk.props.deviceName = argv[2];
    ab_stub = atoi(argv[3]);
    int got = feedback_snap_large_on() ? 1 : 0;
    if (got != atoi(argv[4])) {
        printf("FAIL turnip=%s name=%s ab=%s env=%s: got %d want %s\n", argv[1], argv[2], argv[3],
               getenv("LARECOMP_FEEDBACK_SNAP_LARGE") ?: "(unset)", got, argv[4]);
        return 1;
    }
    return 0;
}
'''

# (env, turnip, device name, ab, expected): one process each - the gate caches its base decision.
CASES = [
    (None, 1, "Adreno (TM) 740", -1, 0),   # the Odin: in place again, as on amaral.27 (fbcopy 0)
    (None, 1, "Adreno (TM) 750", -1, 0),   # the whole 7xx carve-out
    (None, 1, "Adreno (TM) 830", -1, 1),   # other Turnip GPUs keep the upstream copies
    (None, 1, "Adreno (TM) 650", -1, 1),
    (None, 0, "Adreno (TM) 740", -1, 0),   # not Turnip: never the default
    (None, 0, "Mali-G720", -1, 0),
    ("1", 1, "Adreno (TM) 740", -1, 1),   # explicit env forces either way
    ("0", 1, "Adreno (TM) 830", -1, 0),
    ("1", 0, "Mali-G720", -1, 1),
    (None, 1, "Adreno (TM) 740", 1, 1),    # LARECOMP_AB=<n>:fblarge odd stretches: copies (amaral.30)
    (None, 1, "Adreno (TM) 740", 0, 0),    # even stretches: in place
    (None, 1, "Adreno (TM) 830", 0, 0),
    ("1", 1, "Adreno (TM) 830", 0, 0),    # the A/B wins over the env, as the fase2 switches
    ("0", 1, "Adreno (TM) 740", 1, 1),
]

with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'test.c'
    binary = pathlib.Path(tmp) / 'test'
    src.write_text(harness)
    compiler = shlex.split(os.getenv('CC', 'cc'))
    subprocess.run([*compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror', str(src), '-o', str(binary)],
                   check=True)
    base_env = {k: v for k, v in os.environ.items() if not k.startswith('LARECOMP_')}
    for env, turnip, name, ab, want in CASES:
        run_env = dict(base_env)
        if env is not None:
            run_env['LARECOMP_FEEDBACK_SNAP_LARGE'] = env
        subprocess.run([str(binary), str(turnip), name, str(ab), str(want)], env=run_env, check=True)
print(f"feedback SNAP_LARGE gate passed in {len(CASES)} configurations.")
