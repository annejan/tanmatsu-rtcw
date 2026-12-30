// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Draws pictures that host/dump.c wrote, with the badge's drawing code: on the PC to compare the pixels, in the simulator of
// the badge's processor to price them. replay <x.frame>... [-o <folder>]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pack4.h"
#include "softgl_int.h"

int sgl_w, sgl_h;
void sgl_paths(int frames) __attribute__((weak));
static uint16_t* unpacked[4096];
static uint32_t  units;
const uint16_t* sgl_level(tex_t* t, int level) {
    if (level >= t->packed) return t->data + sgl_offset(t, level);
    return unpacked[t->at[level] - 1];
}
#ifdef __riscv
static long call(long n, long a, long b, long c) {
    register long a0 __asm__("a0") = a; register long a1 __asm__("a1") = b; register long a2 __asm__("a2") = c; register long a7 __asm__("a7") = n;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
    return a0;
}
#endif
static uint16_t colour[2 * SGL_BAND_ROWS * SGL_MAX_W] __attribute__((aligned(64)));
static uint16_t* const depth = colour + SGL_BAND_ROWS * SGL_MAX_W;
static uint16_t keep[SGL_BAND_ROWS * SGL_MAX_W] __attribute__((aligned(64)));

static void* get(FILE* f, size_t bytes) {
    void* p = aligned_alloc(128, (bytes + 127) & ~127u);
    if (!p || fread(p, 1, bytes, f) != bytes) exit(3);
    return p;
}
int main(int argc, char** argv) {
#ifdef __riscv
    void sgl_vec_light_test(void);
    sgl_vec_light_test();
#endif
    const char* out = NULL;
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "-o")) out = argv[i + 1], argc = i;
    for (int i = 1; i < argc; i++) {
        FILE* in = fopen(argv[i], "rb");
        uint32_t head[9];
        frame_t f = {0};
        if (!in || fread(head, sizeof head, 1, in) != 1) return 2;
        sgl_w = head[0], sgl_h = head[1], f.ntris = head[2], f.nverts = head[3], f.nattr1 = head[4], f.nstates = head[5], f.nrefs = head[6];
        const int bands = (sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS;
        if (fread(f.first, sizeof f.first, 1, in) != 1) return 2;
        f.fogs = get(in, MAX_FOGS * sizeof(fog_t));
        f.tris = get(in, f.ntris * sizeof(tri_t)), f.pos = get(in, f.nverts * sizeof(pos_t)), f.attr = get(in, f.nverts * sizeof(attr_t));
        f.attr1 = get(in, f.nattr1 * sizeof(attr1_t)), f.states = get(in, f.nstates * sizeof(state_t)), f.refs = get(in, f.first[bands] * 2);
        f.picture = aligned_alloc(128, sgl_w * sgl_h * 2);
        memset(f.picture, 0, sgl_w * sgl_h * 2);
        tex_t* tex = calloc(head[7] + 1, sizeof *tex);
        units = 0;
        for (uint32_t t = 1; t <= head[7]; t++) {
            uint32_t bytes;
            if (fread(&tex[t], sizeof(tex_t), 1, in) != 1 || fread(&bytes, 4, 1, in) != 1) return 2;
            tex[t].data = get(in, bytes), tex[t].edge = sgl_edge(&tex[t]);
            for (int l = 0; l < tex[t].packed; l++) {
                const int w = 1 << (tex[t].lw > l ? tex[t].lw - l : 0), h = 1 << (tex[t].lh > l ? tex[t].lh - l : 0);
                unpacked[units] = aligned_alloc(128, (w * h * 2 + 127) & ~127);
                p4_unpack((const uint8_t*)(tex[t].data + sgl_offset(&tex[t], l)), w, h, tex[t].fmt == FMT_4444, unpacked[units]);
                tex[t].at[l] = ++units;
            }
        }
        for (uint32_t s = 0; s < f.nstates; s++) {
            state_t* st = &f.states[s];
            const uint32_t a = (uint32_t)(uintptr_t)st->tex0, b = (uint32_t)(uintptr_t)st->tex1;
            st->tex0 = a ? &tex[a] : NULL, st->tex1 = b ? &tex[b] : NULL;
            if (a) st->t0.data = tex[a].data, st->t0.edge = tex[a].edge;
            if (b) st->t1.data = tex[b].data;
            // As state_of() in softgl.c has it: the pictures may be older.
            if (st->src == 1 && st->dst == 3 || st->src == 5 && st->dst == 1) st->blend = BL_SCREEN;
            if (st->src == 6 && st->dst == 3) st->blend = BL_MIST;
            if (st->src == 6 && st->dst == 1) st->blend = BL_SHINE;
            if (st->src == 1 && st->dst == 6) st->blend = BL_COAT;
            if (st->src == 6 && st->dst == 6 || st->src == 1 && st->dst == 2 || st->src == 6 && st->dst == 2 || st->src == 1 && st->dst == 7) st->blend = BL_GENERIC;
            if (st->atest == AT_GT0 && st->blend == BL_ALPHA && !st->zwrite) st->atest = AT_NONE;
            st->kind = sgl_kind_of(st);  // as the code of today has it
        }
        fclose(in);
        const band_t band = {colour, depth, keep};
#ifdef __riscv
        call(140, (long)colour, (long)colour + sizeof colour, 0);  // the two bands lie side by side
        call(130, 0, 0, 0);
#endif
        uint32_t pixels = 0;
        for (int b = 0; b < bands; b++) pixels += sgl_draw_band(&f, b, &band);
#ifdef __riscv
        call(131, i, pixels, 0);
#endif
        if (out) {
            char name[300];
            const char* base = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
            snprintf(name, sizeof name, "%s/%.*s.ppm", out, (int)strcspn(base, "."), base);
            FILE* o = fopen(name, "wb");
            fprintf(o, "P6\n%d %d\n255\n", sgl_w, sgl_h);
            static uint8_t row[SGL_MAX_W * 3];
            for (int y = 0; y < sgl_h; y++) {
                for (int x = 0; x < sgl_w; x++) {
                    const uint16_t c = f.picture[y * sgl_w + x];
                    row[x * 3] = c >> 8 & 0xf8, row[x * 3 + 1] = c >> 3 & 0xfc, row[x * 3 + 2] = c << 3 & 0xf8;
                }
                fwrite(row, 3, sgl_w, o);
            }
            fclose(o);
        }
        printf("%s: %u triangles, %u pixels\n", argv[i], (unsigned)f.ntris, (unsigned)pixels);
        for (uint32_t t = 1; t <= head[7]; t++) free(tex[t].data);
        for (uint32_t u = 0; u < units; u++) free(unpacked[u]);
        free(tex), free(f.tris), free(f.pos), free(f.attr), free(f.attr1), free(f.states), free(f.refs), free(f.picture), free(f.fogs);
        if (sgl_paths) sgl_paths(1);
    }
    return 0;
}
