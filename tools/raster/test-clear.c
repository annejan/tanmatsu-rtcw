// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A clear of the depth in the middle of a picture: what is drawn after it must show, though something nearer was there before.
// So it is with sky portals and with the figures in the menus. tools/raster/test-clear.sh builds and runs it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "softgl_int.h"

int sgl_w = 400, sgl_h = 240;
const uint16_t* sgl_level(tex_t* t, int level) { return t->data + sgl_offset(t, level); }

static uint16_t depth_and_colour[2 * SGL_BAND_ROWS * SGL_MAX_W] __attribute__((aligned(128)));
static uint16_t picture[SGL_MAX_W * SGL_MAX_H] __attribute__((aligned(128)));
static tri_t    tris[16];
static pos_t    pos[32];
static attr_t   attr[32];
static state_t  states[16];
static uint16_t refs[16], next[16];
static frame_t  f = {.tris = tris, .pos = pos, .attr = attr, .states = states, .refs = refs, .next = next, .picture = picture};

static void wall(float iw, uint32_t rgba) {  // all over the first band
    state_t* s = &states[f.nstates];
    *s = (state_t){.cmd = CMD_TRIS, .blend = BL_OPAQUE, .ztest = true, .zwrite = true, .opaque = true, .sx1 = sgl_w, .sy1 = sgl_h, .zscale = 1.f, .first = f.nverts};
    s->kind = sgl_kind_of(s);
    const float x[4] = {-10, 500, 500, -10}, y[4] = {-10, -10, 300, 300};
    for (int i = 0; i < 4; i++) pos[f.nverts + i] = (pos_t){x[i], y[i], iw}, attr[f.nverts + i] = (attr_t){0, 0, rgba};
    tris[f.ntris]     = (tri_t){{0, 1, 2}, (uint16_t)f.nstates, 0, 0, 1, 0};
    tris[f.ntris + 1] = (tri_t){{0, 2, 3}, (uint16_t)f.nstates, 0, 0, 1, 0};
    f.ntris += 2, f.nverts += 4, f.nstates++, f.count[0] += 2;
}
static void clear(int x0, int x1, bool depth) {
    states[f.nstates] = (state_t){.cmd = CMD_CLEAR, .clear_depth = depth, .clear_colour = !depth, .sx0 = x0, .sx1 = x1, .sy1 = sgl_h, .clear_value = 0x001f};
    tris[f.ntris++]   = (tri_t){{0, 0, 0}, (uint16_t)f.nstates++, 0, 0, 0, 1};
    f.count[0]++;
}
static int bad;
static void test(const char* name, int x0, int x1, uint16_t inside, uint16_t outside) {
    const band_t band = {depth_and_colour, depth_and_colour + SGL_BAND_ROWS * SGL_MAX_W};
    memset(picture, 0, sizeof picture);
    sgl_bin(&f);
    sgl_draw_band(&f, 0, &band);
    int wrong = 0;
    for (int y = 0; y < SGL_BAND_ROWS; y++)
        for (int x = 0; x < sgl_w; x++) wrong += picture[y * sgl_w + x] != (x >= x0 && x < x1 ? inside : outside);
    printf("%s %s: %d of %d pixels are wrong\n", wrong ? "FAIL" : "ok  ", name, wrong, SGL_BAND_ROWS * sgl_w);
    bad += wrong != 0;
    f.ntris = f.nverts = f.nstates = 0, memset(f.count, 0, sizeof f.count);
}
enum { RED = 0xff0000ffu, GREEN = 0xff00ff00u };  // a b g r

int main(void) {
    // near, nearer things looked at once so that the table knows the depth, then the clear and something far
    wall(.5f, RED), wall(.25f, GREEN), clear(0, sgl_w, true), wall(.01f, GREEN);
    test("all cleared", 0, sgl_w, 0x07e0, 0);
    wall(.5f, RED), wall(.25f, GREEN), clear(100, 210, true), wall(.01f, GREEN);
    test("a part cleared", 100, 210, 0x07e0, 0xf800);
    wall(.5f, RED), wall(.25f, GREEN), clear(100, 210, false), wall(.01f, GREEN);
    test("only the colour cleared", 100, 210, 0x001f, 0xf800);
    wall(.5f, RED), wall(.25f, GREEN);
    test("no clear", 0, 0, 0, 0xf800);
    return bad;
}
