#!/usr/bin/env python3
"""Host test of fase2 item 5's intra-list store DONT_CARE proof (exec.c store_dontcare_proof), cut from the source
and built against small stand-ins; nothing of Vulkan runs. Run: python3 tools/test_store_dontcare.py"""
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = (ROOT / 'runtime/nvn/vulkan/exec.c').read_text()
i = SRC.index('static bool store_dontcare_proof(')
fn = SRC[i:SRC.index('static bool store_dontcare_on(', i)]

harness = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t target, format, flags, width, height, depth, levels, samples; } NvnTexture;
typedef struct { uint16_t min_layer, num_layers, format; uint8_t setmask, target, ds_mode, base_level, num_levels;
                 uint8_t swizzle[4]; } NvnTextureView;
typedef struct { uint32_t op, size; uint64_t x[7]; float f[4]; uint8_t extra[]; } CmdRec;
enum {
    CMD_END = 0, CMD_JUMP, CMD_CALL,
    CMD_BIND_PROGRAM, CMD_BIND_BLEND, CMD_BIND_CHANNEL_MASK, CMD_BIND_COLOR, CMD_BIND_DEPTH_STENCIL,
    CMD_BIND_MULTISAMPLE, CMD_BIND_POLYGON, CMD_BIND_VERTEX_ATTRIB, CMD_BIND_VERTEX_STREAM,
    CMD_BIND_VERTEX_BUFFERS, CMD_BIND_UNIFORM_BUFFERS, CMD_BIND_STORAGE_BUFFERS, CMD_BIND_TEXTURES,
    CMD_BIND_IMAGES, CMD_SET_TEXTURE_POOL, CMD_SET_SAMPLER_POOL, CMD_SET_RENDER_TARGETS,
    CMD_SET_VIEWPORTS, CMD_SET_SCISSORS, CMD_SET_DEPTH_RANGES, CMD_SET_BLEND_COLOR, CMD_SET_STENCIL,
    CMD_SET_PRIMITIVE_RESTART, CMD_SET_ALPHA_REF, CMD_SET_DEPTH_BOUNDS, CMD_SET_POLYGON_OFFSET,
    CMD_SET_LINE_WIDTH, CMD_SET_POINT_SIZE, CMD_SET_SAMPLE_MASK, CMD_SET_RENDER_ENABLE,
    CMD_CLEAR_COLOR, CMD_CLEAR_DEPTH_STENCIL, CMD_CLEAR_TEXTURE, CMD_CLEAR_BUFFER,
    CMD_DRAW_ARRAYS, CMD_DRAW_ELEMENTS, CMD_DRAW_ARRAYS_INDIRECT, CMD_DRAW_ELEMENTS_INDIRECT,
    CMD_DISPATCH, CMD_DISPATCH_INDIRECT,
    CMD_COPY_BUFFER_TO_BUFFER, CMD_COPY_BUFFER_TO_TEXTURE, CMD_COPY_TEXTURE_TO_BUFFER,
    CMD_COPY_TEXTURE_TO_TEXTURE, CMD_DOWNSAMPLE, CMD_UPDATE_UNIFORM_BUFFER, CMD_FENCE_SYNC, CMD_WAIT_SYNC,
    CMD_BARRIER, CMD_SIGNAL_EVENT, CMD_WAIT_EVENT, CMD_REPORT_COUNTER, CMD_DISCARD_COLOR,
    CMD_DISCARD_DEPTH_STENCIL, CMD_SET_COPY_STRIDES, CMD_DRAW_TEXTURE, CMD_RESOLVE_DEPTH, CMD_SET_DEPTH_CLAMP,
    CMD_BIND_TEXTURES_DEFERRED,
    CMD_COUNT
};
static const void *g_cur_rec;
''' + fn + r'''
typedef struct { uint64_t tex[8]; NvnTextureView views[8]; uint8_t has_view[8]; uint64_t depth;
                 NvnTextureView dview; uint8_t has_dview; } RtRec;
static uint8_t buf[65536];
static size_t at;
static CmdRec *rec(uint32_t op, size_t extra) {
    CmdRec *r = (CmdRec *)(buf + at);
    memset(r, 0, sizeof *r + extra);
    r->op = op; r->size = (uint32_t)(sizeof *r + extra);
    at += r->size;
    return r;
}
static void set_rt(NvnTexture *c0, NvnTexture *depth) {
    CmdRec *r = rec(CMD_SET_RENDER_TARGETS, sizeof(RtRec));
    RtRec *rt = (RtRec *)r->extra;
    r->x[0] = c0 ? 1 : 0;
    rt->tex[0] = (uint64_t)(uintptr_t)c0;
    rt->depth = (uint64_t)(uintptr_t)depth;
}
static int fails;
#define CHECK(name, got, want) do { if ((got) != (want)) { printf("FAIL %s: got %d want %d\n", name, got, want); fails++; } } while (0)
int main(void) {
    NvnTexture a = {0}, b = {0}, d = {0};
    // unbound, nothing reads it, rebound and fully cleared: proof
    at = 0; rec(CMD_DRAW_ARRAYS, 0); set_rt(&b, NULL); rec(CMD_BIND_PROGRAM, 0); set_rt(&a, NULL);
    { CmdRec *r = rec(CMD_CLEAR_COLOR, 16); r->x[0] = 0; r->x[2] = 0xF; }
    rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("clear-after-rebind", store_dontcare_proof(&a, false), true);
    // a draw while unbound could sample it: no proof
    at = 0; rec(CMD_DRAW_ARRAYS, 0); set_rt(&b, NULL); rec(CMD_DRAW_ARRAYS, 0); set_rt(&a, NULL);
    { CmdRec *r = rec(CMD_CLEAR_COLOR, 16); r->x[0] = 0; r->x[2] = 0xF; }
    rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("draw-while-unbound", store_dontcare_proof(&a, false), false);
    // rebound but drawn into before any clear: no proof
    at = 0; set_rt(&b, NULL); set_rt(&a, NULL); rec(CMD_DRAW_ARRAYS, 0); rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("draw-before-clear", store_dontcare_proof(&a, false), false);
    // partial channel mask clear: no proof
    at = 0; set_rt(&b, NULL); set_rt(&a, NULL);
    { CmdRec *r = rec(CMD_CLEAR_COLOR, 16); r->x[0] = 0; r->x[2] = 0x3; }
    rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("partial-mask", store_dontcare_proof(&a, false), false);
    // never rebound: no proof (a later list may read it)
    at = 0; set_rt(&b, NULL); rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("never-rebound", store_dontcare_proof(&a, false), false);
    // depth: unbound, rebound, depth cleared
    at = 0; rec(CMD_DRAW_ARRAYS, 0); set_rt(&b, NULL); set_rt(&b, &d);
    { CmdRec *r = rec(CMD_CLEAR_DEPTH_STENCIL, 0); r->x[0] = 1; }
    rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("depth-clear", store_dontcare_proof(&d, true), true);
    // a copy while unbound reads it: no proof
    at = 0; set_rt(&b, NULL); rec(CMD_COPY_TEXTURE_TO_TEXTURE, 0); set_rt(&a, NULL);
    { CmdRec *r = rec(CMD_CLEAR_COLOR, 16); r->x[0] = 0; r->x[2] = 0xF; }
    rec(CMD_END, 0); g_cur_rec = buf;
    CHECK("copy-while-unbound", store_dontcare_proof(&a, false), false);
    printf(fails ? "%d failures\n" : "all ok\n", fails);
    return fails != 0;
}
'''

with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / 't.c'
    src.write_text(harness)
    exe = pathlib.Path(td) / 't'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-o', str(exe), str(src)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
