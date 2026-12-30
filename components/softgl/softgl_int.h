// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdatomic.h>
#include "softgl.h"

#define MAX_LEVELS 10
#define PACKED_LEVELS 6
#define MAX_BANDS  ((SGL_MAX_H + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS)

enum { FMT_NONE, FMT_565, FMT_4444, FMT_FOG };  // FMT_FOG: SGL_CURVE + 1 bytes, see sgl_fog_curve()
#define SGL_CURVE 256

typedef struct {
    uint8_t  fmt, lw, lh, levels;  // log2 of the size of level 0
    bool     clamp, mipped, linear;
    uint8_t  skip;  // the largest levels left out, for want of memory
    uint8_t  packed;   // so many levels, from the largest, are in 4 bits a texel (pack4.h); the others follow them
    uint8_t  edge;     // of a clamped texture, all texels at its edges are 0: 1 yes, 2 no, 0 not known yet
    uint16_t at[PACKED_LEVELS];  // where an unpacked copy of each is in the store, plus 1; only in the texture itself, not in a state's copy
    uint32_t bytes;
    uint16_t* data;
} tex_t;
// Where a level begins, in units of 2 bytes.
static inline uint32_t sgl_offset(const tex_t* t, int level) {
    uint32_t o = 0;
    for (int l = 0; l < level; l++) {
        const uint32_t n = (1u << (t->lw > l ? t->lw - l : 0)) << (t->lh > l ? t->lh - l : 0);
        o += l < t->packed ? n >> 2 : n;
    }
    return o;
}
// Clamped and with 0 all around, such as the light of a shot: outside of it nothing is added.
static inline uint8_t sgl_edge(const tex_t* t) {
    if (t->packed || !t->clamp) return 2;
    const int w = 1 << t->lw, h = 1 << t->lh;
    uint32_t  any = 0;
    for (int x = 0; x < w; x++) any |= t->data[x] | t->data[(h - 1) * w + x];
    for (int y = 0; y < h; y++) any |= t->data[y * w] | t->data[y * w + w - 1];
    return any ? 2 : 1;
}
// The texels of a level, unpacked; NULL: no room for them in this picture, take a smaller level.
const uint16_t* sgl_level(tex_t* t, int level);

typedef struct { float x, y, iw; } pos_t;
typedef struct { float s, t; uint32_t rgba; } attr_t;
typedef struct { float s, t; } attr1_t;
// near: how near its nearest corner is, for an opaque triangle, 1 to
// SGL_NEAR; 0: draw it in its turn. In a run of both kinds the opaque ones go
// first, nearest first, so that the depth test saves pixels.
#define SGL_NEAR 63
typedef struct { uint16_t v[3], state; uint8_t band0, band1, near, barrier; } tri_t;

// q the triangle's colour, d the picture's: BL_TWICE 2qd, BL_GLOSS d(q + qa), BL_UNDER q(1 - qa) + d qa,
// BL_SCREEN q + d(1 - q), BL_MIST q qa + d(1 - q), BL_SHINE q qa + d, BL_COAT q + d qa
enum { BL_OPAQUE, BL_ALPHA, BL_ADD, BL_FILTER, BL_DARK, BL_LIGHT, BL_TWICE, BL_GLOSS, BL_UNDER, BL_SCREEN, BL_MIST, BL_SHINE, BL_COAT, BL_GENERIC };
enum { AT_NONE, AT_GT0, AT_LT80, AT_GE80 };
enum { ENV_OFF, ENV_LIGHTMAP, ENV_MODULATE, ENV_ADD, ENV_REPLACE, ENV_DECAL };
enum { CMD_TRIS, CMD_CLEAR, CMD_BEHIND, CMD_FRONT, CMD_FOG, CMD_FILM };  // BEHIND, FRONT: see sgl_behind()

typedef struct {
    uint8_t  cmd, blend, atest, env1;
    uint8_t  kind;      // which loops draw it: sgl_kind_of()
    uint8_t  src, dst;  // blend factors, for BL_GENERIC
    bool     ztest, zequal, zwrite;
    bool     opaque;  // hides what is behind it: may be drawn out of turn
    bool     clear_colour, clear_depth;
    uint8_t  fog;     // CMD_FOG: which of the picture's. CMD_FILM: t0 has the picture, the scissor is its place
    bool     veil;    // the shape of the texture, by its alpha, in the corners' colour: the fog in front of a see-through surface
    int16_t  sx0, sy0, sx1, sy1;  // scissor, y down, x1 and y1 not included
    float    zscale;              // depth = zscale / w; 0: the far end
    const tex_t *tex0, *tex1;
    union {
        struct { tex_t t0, t1; };    // copies: the engine may change a texture's parameters later
        uint16_t clear_value[4][4];  // CMD_CLEAR: dithered, as the fog is that ends in this colour
    };
    uint32_t first, attr1;    // where the batch's vertices begin
} state_t;

#define MAX_TRIS 12000
#define MAX_VERTS 20000
#define MAX_ATTR1 10000
#define MAX_STATES 800
#define MAX_REFS 16000

// Fog by distance: how much of it, 0 to 128, for the depth of a pixel without its last bits.
#define SGL_FOG_SHIFT 6
#define SGL_FOG_STEPS (65536 >> SGL_FOG_SHIFT)
#define MAX_FOGS 4
typedef struct {
    struct { float colour[3], density, start, end, sky; int mode; } of;  // what the table was made of
    int16_t colour[3];  // as vec_fog() wants it
    uint8_t part[SGL_FOG_STEPS];
} fog_t;

typedef struct {
    tri_t*   tris;
    pos_t*   pos;
    attr_t*  attr;
    attr1_t* attr1;
    state_t* states;
    uint16_t* refs;  // triangle numbers, band after band
    fog_t*    fogs;  // MAX_FOGS; they stay from picture to picture
    uint32_t  fogs_used;  // bits: by this picture
    uint16_t* next;  // for the order of the opaque triangles
    uint32_t ntris, nverts, nattr1, nstates, nrefs;
    uint32_t count[MAX_BANDS], first[MAX_BANDS + 1];
    bool     load;  // the bands begin with what the picture has, not black
    bool     thumb;  // keep a small copy of this picture
    uint16_t* picture;
} frame_t;

typedef struct {
    uint16_t* colour;  // SGL_BAND_ROWS rows of the picture's width
    uint16_t* depth;
    uint16_t* keep;    // room for the depth while something is drawn behind it, see sgl_behind()
} band_t;

extern int sgl_w, sgl_h;

void sgl_bin(frame_t* f);
int  sgl_kind_of(const state_t* s);
void sgl_dithered(uint16_t to[4], const int16_t colour[3], int y);  // four pixels of one colour in a row
uint32_t sgl_draw_band(const frame_t* f, int band, const band_t* b);  // returns pixels written
