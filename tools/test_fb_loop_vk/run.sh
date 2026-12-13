#!/bin/bash
# LARECOMP_FB_LOOP's Vulkan usage on lavapipe + the validation layer (test_fb_loop_vk.c). Exit 0: passed, 2: skipped.
set -u
D="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-${TMPDIR:-/tmp}/botw-host-tests}/fb_loop_vk"
mkdir -p "$OUT"
command -v glslangValidator >/dev/null || { echo "skip: glslangValidator (glslang-tools)"; exit 2; }
ls /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json >/dev/null 2>&1 || { echo "skip: validation layer (vulkan-validationlayers)"; exit 2; }
ls /usr/share/vulkan/icd.d/lvp_icd*.json >/dev/null 2>&1 || { echo "skip: lavapipe (mesa-vulkan-drivers)"; exit 2; }
for s in vs.vert fs_write.frag fs_read.frag; do glslangValidator -V "$D/$s" -o "$OUT/$s.spv" >/dev/null || exit 1; done
# FB_LOOP_VK_HEADERS=<Vulkan-Headers/include>, VK_LAYER_PATH=<a newer validation layer's json folder>: the barrier mode
# (VK_KHR_dynamic_rendering_local_read, Vulkan-Headers 1.3.276+, the layer too); without them it is skipped
HI=${FB_LOOP_VK_HEADERS:+-I$FB_LOOP_VK_HEADERS}
"${CC:-cc}" -std=gnu11 -O1 -Wall -Werror $HI "$D/test_fb_loop_vk.c" -o "$OUT/test_fb_loop_vk" -lvulkan || exit 1
export VK_DRIVER_FILES="$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -1)"
ok=0
for m in split loop loop_usage; do "$OUT/test_fb_loop_vk" $m "$OUT" || ok=1; done
STATIC_MID=1 "$OUT/test_fb_loop_vk" loop "$OUT" || ok=1
lb=$("$OUT/test_fb_loop_vk" loop_barrier "$OUT" 2>&1); rc=$?; echo "$lb" | tail -1; [ $rc = 0 ] || ok=1
modes="split, loop, loop_usage, static pipeline between, missing set reported"
if ! echo "$lb" | grep -q "^skip"; then
    STATIC_MID=1 "$OUT/test_fb_loop_vk" loop_barrier "$OUT" || ok=1
    # the layer checks barriers inside the pass: without dynamicRenderingLocalRead the same one must be reported
    if NOLR=1 "$OUT/test_fb_loop_vk" loop_barrier "$OUT" 2>&1 | grep -q "VUID-vkCmdPipelineBarrier2-None-09553"; then
        echo "NOLR: reported (VUID-vkCmdPipelineBarrier2-None-09553)"
    else echo "NOLR: not reported"; ok=1; fi
    modes="$modes, loop_barrier, barrier without local read reported"
fi
# the layer's check is live: a draw without the state set must be reported
if NOSET=1 "$OUT/test_fb_loop_vk" loop "$OUT" 2>&1 | grep -q "VUID-vkCmdDraw-None-08877"; then echo "NOSET: reported (VUID-vkCmdDraw-None-08877)"
else echo "NOSET: not reported"; ok=1; fi
[ $ok = 0 ] && echo "PASS: feedback loop usage on lavapipe ($modes)"
exit $ok
