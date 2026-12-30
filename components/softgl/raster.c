// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Draws the triangles of one band: see softgl.h.
//
// Depth is 1/w as a small float of 16 bits (4 of exponent, 12 of mantissa):
// the same relative precision near and far, larger is nearer, 0 is the far
// end. A row is drawn in pieces of up to 16 pixels. At the ends of a piece the
// texture coordinates are exact (one division), and so is the light: the
// vertex colour times the filtered light map. Between them all is linear.

#include <math.h>
#include <string.h>
#include "softgl_int.h"
#include "raster_vec.h"

#define INLINE static inline __attribute__((always_inline))
#define SEG 16

INLINE int ceil_int(float v) {
#if defined(__riscv_flen)
    int i;
    __asm__("fcvt.w.s %0, %1, rup" : "=r"(i) : "f"(v));
    return i;
#else
    return (int)ceilf(v);
#endif
}
INLINE int to_int(float v) {  // saturates on the badge, so here too
#if defined(__riscv_flen)
    int i;
    __asm__("fcvt.w.s %0, %1, rtz" : "=r"(i) : "f"(v));
    return i;
#else
    return v >= 2147483520.f ? 2147483647 : v <= -2147483520.f ? -2147483647 - 1 : (int)v;
#endif
}
INLINE uint32_t float_bits(float f) {
    union { float f; uint32_t u; } c = {f};
    return c.u;
}

// 2^-14 and nearer; everything farther away is 0.
#define DEPTH_BIAS ((127u - 14u) << 23)
INLINE int depth16(float iw) {
    int32_t d = (int32_t)(float_bits(iw) - DEPTH_BIAS) >> 11;
    return d < 0 ? 0 : d > 0xffff ? 0xffff : d;
}

static const float part[SEG + 1] = {0, 1, 1.f / 2, 1.f / 3, 1.f / 4, 1.f / 5, 1.f / 6, 1.f / 7, 1.f / 8,
                                    1.f / 9, 1.f / 10, 1.f / 11, 1.f / 12, 1.f / 13, 1.f / 14, 1.f / 15, 1.f / 16};

// 2^32 / n, for the high half of a product.
static const int32_t recip[SEG] = {0, 0, 0, 0, 1073741824, 858993459, 715827883, 613566757, 536870912, 477218588,
                                   429496730, 390451572, 357913941, 330382100, 306783378, 286331153};

// One texture level, ready to read.
typedef struct {
    const uint16_t* texels;
    int      ushift, vshift;  // u has the texture's width in its top bits
    uint32_t umask, vmask;    // umask: only for fetch4()
} level_t;

typedef struct {
    int32_t u, v, du, dv;  // 16.16 texels of level 0; u for fetch(): 2^32 is the texture's width
    int32_t c[4], dc[4];   // r g b a, 8.16
    int32_t ou, ov, xu, xv;  // dither: added to u and v, changed by xor each pixel
} piece_t;

INLINE uint32_t fetch(const level_t* l, int32_t u, int32_t v) {
    return l->texels[(((uint32_t)v >> l->vshift) & l->vmask) | ((uint32_t)u >> l->ushift)];
}

// Four texels, mixed: the pictures of the menus and the status bar. Gives 5 or
// 6 bits a colour in their places in 0x07e0f81f, or 0..240 in each byte: a, g,
// b, r from the lowest.
INLINE uint32_t fetch4(const level_t* l, int32_t u, int32_t v, const int FMT) {
    const uint32_t  x0 = (uint32_t)u >> 16 & l->umask, x1 = (x0 + 1) & l->umask;
    const uint16_t* r0 = l->texels + (((uint32_t)v >> l->vshift) & l->vmask);
    const uint16_t* r1 = l->texels + (((uint32_t)(v + 0x10000) >> l->vshift) & l->vmask);
    const uint32_t  a = r0[x0], b = r0[x1], c = r1[x0], d = r1[x1];
    if (FMT == FMT_4444) {
        if (!(a | b | c | d)) return 0;
        const uint32_t fx = u >> 12 & 15, fy = v >> 12 & 15;
        const uint32_t w3 = (fx * fy + 8) >> 4, w1 = fx - w3, w2 = fy - w3, w0 = 16 - fx - w2;
#define X4(t) ((((t) << 12 | (t)) & 0x0f000f0f) | ((t) & 0xf0) << 12)
        return X4(a) * w0 + X4(b) * w1 + X4(c) * w2 + X4(d) * w3;
#undef X4
    }
    const uint32_t fx = u >> 11 & 31, fy = v >> 11 & 31;
    const uint32_t w3 = (fx * fy + 16) >> 5, w1 = fx - w3, w2 = fy - w3, w0 = 32 - fx - w2;
#define X5(t) (((t) << 16 | (t)) & 0x07e0f81f)
    return (X5(a) * w0 + X5(b) * w1 + X5(c) * w2 + X5(d) * w3) >> 5 & 0x07e0f81f;
#undef X5
}

INLINE uint16_t pack(int r, int g, int b) {  // 0..255
    return (uint16_t)((r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3);
}

enum { HOW_PLAIN, HOW_DITHER, HOW_FILTER };

// 565 times light, 0..256 a colour.
INLINE uint32_t lit565(uint32_t t, uint32_t r, uint32_t g, uint32_t b) {
    return ((t & 0xf800) * r >> 8 & 0xf800) | ((t & 0x7e0) * g >> 8 & 0x7e0) | (t & 0x1f) * b >> 8;
}
INLINE uint32_t spread565(uint32_t t) { return (t | t << 16) & 0x07e0f81f; }

// The loops that draw most of a picture, for pieces that show whole: two
// pixels with the same light at a time. Dithering costs nothing here: each of
// the two has its own u and v.
INLINE void pairs(uint16_t* restrict c, int n, const level_t* l, const piece_t* p, const int FMT, const int LIT,
                  const int BLEND, const int DITHER) {
    const uint16_t* const texels = l->texels;
    const uint32_t vmask = l->vmask;
    const int      us = l->ushift, vs = l->vshift;
    uint32_t       u0 = p->u, v0 = p->v, u1 = p->u + p->du, v1 = p->v + p->dv;
    if (DITHER) u0 += p->ou, v0 += p->ov, u1 += p->ou ^ p->xu, v1 += p->ov ^ p->xv;
    const uint32_t du = p->du * 2, dv = p->dv * 2;
    // Light: one more, so that white stays white; that of the pair's middle.
    // For FMT_4444 times 17, which makes 8 bits of 4.
    const int k = FMT == FMT_4444 ? 17 : 1;
    int32_t   r = (p->c[0] + 0x10000 + (p->dc[0] >> 1)) * k, g = (p->c[1] + 0x10000 + (p->dc[1] >> 1)) * k;
    int32_t   b = (p->c[2] + 0x10000 + (p->dc[2] >> 1)) * k, a = (p->c[3] + 0x10000 + (p->dc[3] >> 1)) * k;
    const int32_t dr = p->dc[0] * 2 * k, dg = p->dc[1] * 2 * k, db = p->dc[2] * 2 * k, da = p->dc[3] * 2 * k;
#define PIXEL(u, v, at)                                                                        \
    do {                                                                                       \
        const uint32_t t = texels[(v >> vs & vmask) | u >> us];                                \
        if (FMT == FMT_565) {                                                                  \
            const uint32_t q = LIT ? lit565(t, r >> 16, g >> 16, b >> 16) : t;                 \
            if (BLEND == BL_OPAQUE) {                                                          \
                at = (uint16_t)q;                                                              \
            } else if (q) { /* BL_ADD: a carry out of a colour fills that colour */            \
                const uint32_t d = at, sum = q + d, carry = (sum ^ q ^ d) & 0x10820;           \
                at = (uint16_t)((sum - carry) | (carry - (carry >> 5)));                       \
            }                                                                                  \
        } else if (t & 15) { /* BL_ALPHA */                                                    \
            uint32_t m = (t & 15) * (uint32_t)(a >> 16) >> 11;                                 \
            m += m >> 4;                                                                       \
            const uint32_t q = (t >> 12) * (uint32_t)(r >> 16) >> 11 << 11 |                   \
                               (t >> 8 & 15) * (uint32_t)(g >> 16) >> 10 << 21 |               \
                               (t >> 4 & 15) * (uint32_t)(b >> 16) >> 11;                      \
            const uint32_t d = spread565(at);                                                  \
            const uint32_t o = ((d << 5) + (q - d) * m) >> 5 & 0x07e0f81f;                     \
            at = (uint16_t)(o | o >> 16);                                                      \
        }                                                                                      \
    } while (0)
    for (uint16_t* const end = c + (n & ~1); c != end; c += 2) {
        PIXEL(u0, v0, c[0]);
        PIXEL(u1, v1, c[1]);
        u0 += du, v0 += dv, u1 += du, v1 += dv;
        if (LIT) r += dr, g += dg, b += db;
        if (BLEND == BL_ALPHA) a += da;
    }
    if (n & 1) PIXEL(u0, v0, c[0]);
#undef PIXEL
}

// The same for five pixels and more, by the vector unit, for any mask. k: the
// constants of BL_ADD and BL_ALPHA, whose triangles have one colour (not for BL_LIGHT).
INLINE void eights(uint16_t* restrict c, int n, uint32_t mask, const level_t* l, const piece_t* p, const uint16_t* k, const int BLEND) {
    const uint16_t* const texels = l->texels;
    const uint32_t vmask = l->vmask;
    const int      us = l->ushift, vs = l->vshift;
    uint32_t       u0 = p->u + p->ou, v0 = p->v + p->ov, u1 = p->u + p->du + (p->ou ^ p->xu), v1 = p->v + p->dv + (p->ov ^ p->xv);
    const uint32_t du = p->du * 2, dv = p->dv * 2;
    uint16_t t[SEG] __attribute__((aligned(16))), o[SEG] __attribute__((aligned(16)));
    uint32_t any = 0;
    for (uint16_t *at = t, *const end = t + n; at < end; at += 2) {  // one more when n is odd
        const uint32_t a = texels[(v0 >> vs & vmask) | u0 >> us], b = texels[(v1 >> vs & vmask) | u1 >> us];
        at[0] = (uint16_t)a, at[1] = (uint16_t)b;
        if (BLEND == BL_LIGHT) any |= a | b;
        u0 += du, v0 += dv, u1 += du, v1 += dv;
    }
    if (BLEND == BL_LIGHT && !any) return;  // the corners of the round light
    if (BLEND == BL_ADD) {
        vec_add(o, t, c, k, n > 8);
    } else if (BLEND == BL_ALPHA) {
        vec_alpha(o, t, c, k, n > 8);
    } else if (BLEND == BL_LIGHT) {
        int32_t ramp[12] __attribute__((aligned(16))), step[3];
        for (int i = 0; i < 3; i++) {
            const int32_t v = p->c[i] + 0x10000, dv = p->dc[i];
            ramp[i * 4] = v, ramp[i * 4 + 1] = v + dv, ramp[i * 4 + 2] = v + dv * 2, ramp[i * 4 + 3] = v + dv * 3, step[i] = dv * 4;
        }
        vec_light(o, t, c, ramp, step, n > 8);
    } else {
        // One more, so that white stays white.
        const int dr = (p->dc[0] + 512) >> 10, dg = (p->dc[1] + 512) >> 10, db = (p->dc[2] + 512) >> 10;
        const int16_t light[9] = {(int16_t)((p->c[0] + 0x10000) >> 10), (int16_t)dr, (int16_t)((p->c[1] + 0x10000) >> 10), (int16_t)dg,
                                  (int16_t)((p->c[2] + 0x10000) >> 10), (int16_t)db, (int16_t)(dr * 8), (int16_t)(dg * 8), (int16_t)(db * 8)};
        vec_lit(o, t, light, n > 8);
    }
    const uint16_t* q = o;
    if (mask == (1u << n) - 1) {
        for (uint16_t* const end = c + (n & ~1); c != end; c += 2, q += 2) {
            const uint16_t a = q[0], b = q[1];
            c[0] = a, c[1] = b;
        }
        if (n & 1) *c = *q;
    } else {
        for (; mask; mask >>= 1, c++, q++) if (mask & 1) *c = *q;
    }
}

static __attribute__((noinline)) void lamp(uint16_t* restrict c, int n, uint32_t mask, const level_t* l, const piece_t* p) {
#ifdef RT_CHECK_LAMP
    extern void sgl_check_lamp(uint16_t* c, int n, uint32_t mask, const level_t* l, const piece_t* p, int after);
    sgl_check_lamp(c, n, mask, l, p, 0);
#endif
    eights(c, n, mask, l, p, NULL, BL_LIGHT);
#ifdef RT_CHECK_LAMP
    sgl_check_lamp(c, n, mask, l, p, 1);
#endif
}

// Dither for the fog: 0 to 15, for eight pixels from any column.
static const uint16_t dither[4][8] __attribute__((aligned(16))) = {
    {0, 8, 2, 10, 0, 8, 2, 10}, {12, 4, 14, 6, 12, 4, 14, 6}, {3, 11, 1, 9, 3, 11, 1, 9}, {15, 7, 13, 5, 15, 7, 13, 5}};

void sgl_dithered(uint16_t to[4], const int16_t colour[3], int y) {
    uint16_t k[12], full[8], black[8] = {0}, o[8];
    for (int i = 0; i < 8; i++) full[i] = 128;
    vec_fog_k(k, colour);
    vec_fog_c(o, full, black, k, dither[y & 3], 0);
    for (int i = 0; i < 4; i++) to[i] = o[i];
}

// m of 128 parts of k's colour over n pixels.
INLINE void fog_piece(uint16_t* restrict c, int n, uint32_t mask, const uint16_t* m, const uint16_t* k, int x, int y) {
    uint16_t o[SEG] __attribute__((aligned(16))), q[8] __attribute__((aligned(16)));
    for (int i = 0; i < 8; i++) q[i] = dither[y & 3][(x + i) & 7];
    vec_fog(o, m, c, k, q, n > 8);
    const uint16_t* from = o;
    if (mask == (1u << n) - 1) for (uint16_t* const end = c + n; c != end; c++, from++) *c = *from;
    else for (; mask; mask >>= 1, c++, from++) if (mask & 1) *c = *from;
}

// A piece of a surface in a fog volume. u: the way through the fog, v: the depth in it, both 16.16. This is the engine's R_FogFactor().
static __attribute__((noinline)) void mist(uint16_t* restrict c, int n, uint32_t mask, const uint8_t* curve, const uint16_t* k, int32_t u, int32_t v,
                                           int32_t du, int32_t dv, int x, int y) {
#define INSIDE(a, m) ((a) < 0 ? 0 : (a) > (m) ? (m) : (a))
    const int32_t u1 = u + du * (n - 1), v1 = v + dv * (n - 1);
    int32_t       s = INSIDE(u - 128, 8192), t = INSIDE(v - 2048, 61440) * 17477 >> 14;
    const int32_t s1 = INSIDE(u1 - 128, 8192), t1 = INSIDE(v1 - 2048, 61440) * 17477 >> 14;
#undef INSIDE
    if (!(s | s1) || !(t | t1)) return;
    const int32_t ds = to_int((float)(s1 - s) * part[n > 1 ? n - 1 : 1]), dt = to_int((float)(t1 - t) * part[n > 1 ? n - 1 : 1]);
    uint16_t      m[SEG] __attribute__((aligned(16)));
    uint32_t      any = 0;
    for (int i = 0; i < n; i++, s += ds, t += dt) any |= m[i] = curve[(uint32_t)s * (uint32_t)t >> 21];
    if (any) fog_piece(c, n, mask, m, k, x, y);
}

// A piece of a state's veil. u and v: 16.16 texels of level 0.
static __attribute__((noinline)) void veil(uint16_t* restrict c, int n, uint32_t mask, const tex_t* t, const uint16_t* texels, int level, const uint16_t* k,
                                           const piece_t* p, int x, int y) {
    const int lw = t->lw > level ? t->lw - level : 0, lh = t->lh > level ? t->lh - level : 0, w = (1 << lw) - 1, h = (1 << lh) - 1;
    int32_t   u = p->u, v = p->v, a = p->c[3];
    uint16_t  m[SEG] __attribute__((aligned(16)));
    uint32_t  any = 0;
    for (int i = 0; i < n; i++, u += p->du, v += p->dv, a += p->dc[3]) {
        int s = u >> (16 + level), r = v >> (16 + level);
        if (t->clamp) s = s < 0 ? 0 : s > w ? w : s, r = r < 0 ? 0 : r > h ? h : r;
        else s &= w, r &= h;
        const uint32_t part_of = t->fmt == FMT_4444 ? texels[(r << lw) + s] & 15 : 15;
        any |= m[i] = (uint16_t)(part_of * (uint32_t)(a >> 16) * 138 >> 12);
    }
    if (any) fog_piece(c, n, mask, m, k, x, y);
}

// Grates, leaves: opaque 4444 where alpha is 128 or more, times the vertex colour, for five pixels and more. The texels go
// to 565 two at a time. Only for a colour with alpha 255, as alpha times 1 is what the texel has.
static __attribute__((noinline)) void cut_out(uint16_t* restrict c, uint16_t* restrict z, const uint16_t* restrict zv, int n, uint32_t mask,
                                              const level_t* l, const piece_t* p) {
    const uint16_t* const texels = l->texels;
    const uint32_t vmask = l->vmask;
    const int      us = l->ushift, vs = l->vshift;
    uint32_t       u0 = p->u + p->ou, v0 = p->v + p->ov, u1 = p->u + p->du + (p->ou ^ p->xu), v1 = p->v + p->dv + (p->ov ^ p->xv);
    const uint32_t du = p->du * 2, dv = p->dv * 2;
    uint16_t t[SEG] __attribute__((aligned(16))), o[SEG] __attribute__((aligned(16)));
    uint32_t show = 0;
    for (int i = 0; i < n; i += 2) {
        const uint32_t a = texels[(v0 >> vs & vmask) | u0 >> us], b = texels[(v1 >> vs & vmask) | u1 >> us], w = a | b << 16;
        const uint32_t q = (w & 0xf000f000) | (w >> 4 & 0x08000800) | (w >> 1 & 0x07800780) | (w >> 5 & 0x00600060) | (w >> 3 & 0x001e001e) | (w >> 7 & 0x00010001);
        t[i] = (uint16_t)q, t[i + 1] = (uint16_t)(q >> 16);
        show |= ((a >> 3 & 1) | (b >> 2 & 2)) << i;
        u0 += du, v0 += dv, u1 += du, v1 += dv;
    }
    mask &= show;
    if (!mask) return;
    const int dr = (p->dc[0] + 512) >> 10, dg = (p->dc[1] + 512) >> 10, db = (p->dc[2] + 512) >> 10;
    const int16_t light[9] = {(int16_t)((p->c[0] + 0x10000) >> 10), (int16_t)dr, (int16_t)((p->c[1] + 0x10000) >> 10), (int16_t)dg,
                              (int16_t)((p->c[2] + 0x10000) >> 10), (int16_t)db, (int16_t)(dr * 8), (int16_t)(dg * 8), (int16_t)(db * 8)};
    vec_lit(o, t, light, n > 8);
    const uint16_t* q = o;
    if (mask == (1u << n) - 1) {
        for (uint16_t* const end = c + n; c != end; c++, z++, q++, zv++) {
            const uint16_t a = *q, d = *zv;
            *c = a, *z = d;
        }
    } else {
        for (; mask; mask >>= 1, c++, z++, q++, zv++) if (mask & 1) *c = *q, *z = *zv;
    }
}

// The common cases, each a loop of its own. mask: the pixels that show.
INLINE uint32_t piece(uint16_t* restrict c, uint16_t* restrict z, const uint16_t* zv, uint32_t mask, int n,
                      const level_t* l, const piece_t* p, const int FMT, const int LIT, const int BLEND, const int ATEST, const int HOW) {
    if (HOW != HOW_FILTER && ATEST == AT_NONE && mask == (1u << n) - 1 &&
        ((FMT == FMT_565 && (BLEND == BL_OPAQUE || BLEND == BL_ADD)) || (FMT == FMT_4444 && BLEND == BL_ALPHA))) {
        pairs(c, n, l, p, FMT, LIT, BLEND, HOW == HOW_DITHER);
        return 0;
    }
    const bool ALPHA = BLEND == BL_ALPHA || BLEND == BL_GLOSS || BLEND == BL_UNDER || BLEND == BL_MIST || BLEND == BL_SHINE || BLEND == BL_COAT || ATEST;
    int32_t  u = p->u, v = p->v;
    const int32_t du = p->du, dv = p->dv;
    int32_t  r = p->c[0], g = p->c[1], b = p->c[2], a = p->c[3];
    const int32_t dr = p->dc[0], dg = p->dc[1], db = p->dc[2], da = p->dc[3];
    int32_t ou = p->ou, ov = p->ov;
    const int32_t xu = p->xu, xv = p->xv;
    for (int i = 0; i < n; i++, mask >>= 1) {
        if (mask & 1) {
            int sr, sg, sb, sa = 255;
            uint32_t t = FMT == FMT_NONE ? 0 : HOW == HOW_FILTER ? fetch4(l, u, v, FMT)
                       : HOW == HOW_DITHER ? fetch(l, u + ou, v + ov) : fetch(l, u, v);
            if (FMT == FMT_4444 && BLEND == BL_ALPHA && !(HOW == HOW_FILTER ? t & 0xff : t & 15)) {
                goto next;  // clear
            }
            if (FMT == FMT_565 && !LIT && BLEND == BL_OPAQUE) {
                c[i] = (uint16_t)t;
                goto next;
            }
            if (HOW == HOW_FILTER && FMT == FMT_565) {
                sr = t >> 8 & 0xf8, sg = t >> 19 & 0xfc, sb = t << 3 & 0xf8;
            } else if (HOW == HOW_FILTER && FMT == FMT_4444) {
                sr = t >> 24, sg = t >> 8 & 255, sb = t >> 16 & 255, sa = t & 255;
                sr += sr >> 4, sg += sg >> 4, sb += sb >> 4, sa += sa >> 4;
            } else if (FMT == FMT_565) {
                sr = t >> 8 & 0xf8, sg = t >> 3 & 0xfc, sb = t << 3 & 0xf8;
            } else if (FMT == FMT_4444) {
                sr = (t >> 12) * 17, sg = (t >> 8 & 15) * 17, sb = (t >> 4 & 15) * 17, sa = (t & 15) * 17;
            } else {
                sr = sg = sb = 255;
            }
            if (LIT) {
                // +1/256: white times white stays white.
                sr = sr * ((r >> 16) + 1) >> 8, sg = sg * ((g >> 16) + 1) >> 8, sb = sb * ((b >> 16) + 1) >> 8;
                if (ALPHA) {
                    sa = sa * ((a >> 16) + 1) >> 8;
                }
            }
            if (ATEST) {
                if (ATEST == AT_GT0 ? sa == 0 : ATEST == AT_LT80 ? sa >= 128 : sa < 128) {
                    goto next;
                }
                if (z) {
                    z[i] = zv[i];
                }
            }
            if (BLEND == BL_OPAQUE) {
                c[i] = pack(sr, sg, sb);
            } else {
                uint32_t d = c[i];
                int      r5 = d >> 11, g6 = d >> 5 & 63, b5 = d & 31;
                if (BLEND == BL_ADD) {
                    r5 += sr >> 3, g6 += sg >> 2, b5 += sb >> 3;
                    if (r5 > 31) r5 = 31;
                    if (g6 > 63) g6 = 63;
                    if (b5 > 31) b5 = 31;
                } else if (BLEND == BL_FILTER) {
                    r5 = r5 * (sr + 1) >> 8, g6 = g6 * (sg + 1) >> 8, b5 = b5 * (sb + 1) >> 8;
                } else if (BLEND == BL_DARK) {
                    r5 = r5 * (256 - sr) >> 8, g6 = g6 * (256 - sg) >> 8, b5 = b5 * (256 - sb) >> 8;
                } else if (BLEND == BL_LIGHT || BLEND == BL_TWICE || BLEND == BL_GLOSS) {
                    if (BLEND == BL_LIGHT) {
                        r5 += r5 * (sr + 1) >> 8, g6 += g6 * (sg + 1) >> 8, b5 += b5 * (sb + 1) >> 8;
                    } else if (BLEND == BL_TWICE) {
                        r5 = r5 * (sr + 1) >> 7, g6 = g6 * (sg + 1) >> 7, b5 = b5 * (sb + 1) >> 7;
                    } else {
                        sa += 1;
                        r5 = r5 * (sr + sa) >> 8, g6 = g6 * (sg + sa) >> 8, b5 = b5 * (sb + sa) >> 8;
                    }
                    if (r5 > 31) r5 = 31;
                    if (g6 > 63) g6 = 63;
                    if (b5 > 31) b5 = 31;
                } else if (BLEND == BL_SCREEN) {  // never more than white
                    r5 = (sr >> 3) + (r5 * (256 - sr) >> 8), g6 = (sg >> 2) + (g6 * (256 - sg) >> 8), b5 = (sb >> 3) + (b5 * (256 - sb) >> 8);
                } else if (BLEND == BL_MIST) {
                    sa += 1;
                    r5 = (sr * sa >> 11) + (r5 * (256 - sr) >> 8), g6 = (sg * sa >> 10) + (g6 * (256 - sg) >> 8);
                    b5 = (sb * sa >> 11) + (b5 * (256 - sb) >> 8);
                } else if (BLEND == BL_SHINE || BLEND == BL_COAT) {
                    sa += 1;
                    if (BLEND == BL_SHINE) r5 += sr * sa >> 11, g6 += sg * sa >> 10, b5 += sb * sa >> 11;
                    else r5 = (r5 * sa >> 8) + (sr >> 3), g6 = (g6 * sa >> 8) + (sg >> 2), b5 = (b5 * sa >> 8) + (sb >> 3);
                    if (r5 > 31) r5 = 31;
                    if (g6 > 63) g6 = 63;
                    if (b5 > 31) b5 = 31;
                } else {
                    if (BLEND == BL_UNDER) sa = 255 - sa;
                    const int k = sa + (sa >> 7), m = 256 - k;
                    r5 = ((sr >> 3) * k + r5 * m) >> 8;
                    g6 = ((sg >> 2) * k + g6 * m) >> 8;
                    b5 = ((sb >> 3) * k + b5 * m) >> 8;
                }
                c[i] = (uint16_t)(r5 << 11 | g6 << 5 | b5);
            }
        }
    next:
        u += du, v += dv;
        if (HOW == HOW_DITHER) ou ^= xu, ov ^= xv;
        if (LIT) {
            r += dr, g += dg, b += db;
            if (ALPHA) {
                a += da;
            }
        }
    }
    return 0;
}

#define PIECE_ARGS uint16_t *restrict c, uint16_t *restrict z, const uint16_t *zv, uint32_t mask, int n, const level_t *l, const piece_t *p
typedef uint32_t (*piece_fn)(PIECE_ARGS);
#define P(name, fmt, lit, blend, atest)                                                                              \
    static uint32_t name(PIECE_ARGS) { return piece(c, z, zv, mask, n, l, p, fmt, lit, blend, atest, HOW_PLAIN); }    \
    static uint32_t name##_d(PIECE_ARGS) { return piece(c, z, zv, mask, n, l, p, fmt, lit, blend, atest, HOW_DITHER); }
#define PF(name, fmt, lit, blend, atest) \
    P(name, fmt, lit, blend, atest)      \
    static uint32_t name##_f(PIECE_ARGS) { return piece(c, z, zv, mask, n, l, p, fmt, lit, blend, atest, HOW_FILTER); }
P(p_op_none, FMT_NONE, 1, BL_OPAQUE, AT_NONE)
P(p_op_565, FMT_565, 0, BL_OPAQUE, AT_NONE)
PF(p_op_565_lit, FMT_565, 1, BL_OPAQUE, AT_NONE)
PF(p_op_4444_lit, FMT_4444, 1, BL_OPAQUE, AT_NONE)
P(p_al_none, FMT_NONE, 1, BL_ALPHA, AT_NONE)
PF(p_al_565, FMT_565, 1, BL_ALPHA, AT_NONE)
PF(p_al_4444, FMT_4444, 1, BL_ALPHA, AT_NONE)
P(p_ad_none, FMT_NONE, 1, BL_ADD, AT_NONE)
PF(p_ad_565, FMT_565, 1, BL_ADD, AT_NONE)
PF(p_ad_4444, FMT_4444, 1, BL_ADD, AT_NONE)
P(p_fi_none, FMT_NONE, 1, BL_FILTER, AT_NONE)
PF(p_fi_565, FMT_565, 1, BL_FILTER, AT_NONE)
P(p_fi_4444, FMT_4444, 1, BL_FILTER, AT_NONE)
P(p_da_none, FMT_NONE, 1, BL_DARK, AT_NONE)
P(p_da_565, FMT_565, 1, BL_DARK, AT_NONE)
P(p_da_4444, FMT_4444, 1, BL_DARK, AT_NONE)
P(p_li_none, FMT_NONE, 1, BL_LIGHT, AT_NONE)
P(p_li_565, FMT_565, 1, BL_LIGHT, AT_NONE)
P(p_li_4444, FMT_4444, 1, BL_LIGHT, AT_NONE)
P(p_tw_none, FMT_NONE, 1, BL_TWICE, AT_NONE)
PF(p_tw_565, FMT_565, 1, BL_TWICE, AT_NONE)
P(p_tw_4444, FMT_4444, 1, BL_TWICE, AT_NONE)
P(p_gl_none, FMT_NONE, 1, BL_GLOSS, AT_NONE)
P(p_gl_565, FMT_565, 1, BL_GLOSS, AT_NONE)
PF(p_gl_4444, FMT_4444, 1, BL_GLOSS, AT_NONE)
P(p_un_none, FMT_NONE, 1, BL_UNDER, AT_NONE)
P(p_un_565, FMT_565, 1, BL_UNDER, AT_NONE)
PF(p_un_4444, FMT_4444, 1, BL_UNDER, AT_NONE)
P(p_sc_none, FMT_NONE, 1, BL_SCREEN, AT_NONE)
P(p_sc_565, FMT_565, 1, BL_SCREEN, AT_NONE)
P(p_sc_4444, FMT_4444, 1, BL_SCREEN, AT_NONE)
P(p_mi_none, FMT_NONE, 1, BL_MIST, AT_NONE)
P(p_mi_565, FMT_565, 1, BL_MIST, AT_NONE)
P(p_mi_4444, FMT_4444, 1, BL_MIST, AT_NONE)
P(p_sh_none, FMT_NONE, 1, BL_SHINE, AT_NONE)
P(p_sh_565, FMT_565, 1, BL_SHINE, AT_NONE)
P(p_sh_4444, FMT_4444, 1, BL_SHINE, AT_NONE)
P(p_co_none, FMT_NONE, 1, BL_COAT, AT_NONE)
P(p_co_565, FMT_565, 1, BL_COAT, AT_NONE)
P(p_co_4444, FMT_4444, 1, BL_COAT, AT_NONE)
P(p_al_ge80_4444, FMT_4444, 1, BL_ALPHA, AT_GE80)
P(p_al_gt0_4444, FMT_4444, 1, BL_ALPHA, AT_GT0)
P(p_ge80_4444, FMT_4444, 1, BL_OPAQUE, AT_GE80)
P(p_gt0_4444, FMT_4444, 1, BL_OPAQUE, AT_GT0)

// [blend][format][how]; NULL: piece_slow() does it.
#define D(name) {name, name##_d, NULL}
#define DF(name) {name, name##_d, name##_f}
static const piece_fn pieces[BL_GENERIC][3][3] = {
    {D(p_op_none), DF(p_op_565_lit), DF(p_op_4444_lit)},
    {D(p_al_none), DF(p_al_565), DF(p_al_4444)},
    {D(p_ad_none), DF(p_ad_565), DF(p_ad_4444)},
    {D(p_fi_none), DF(p_fi_565), D(p_fi_4444)},
    {D(p_da_none), D(p_da_565), D(p_da_4444)},
    {D(p_li_none), D(p_li_565), D(p_li_4444)},
    {D(p_tw_none), DF(p_tw_565), D(p_tw_4444)},
    {D(p_gl_none), D(p_gl_565), DF(p_gl_4444)},
    {D(p_un_none), D(p_un_565), DF(p_un_4444)},
    {D(p_sc_none), D(p_sc_565), D(p_sc_4444)},
    {D(p_mi_none), D(p_mi_565), D(p_mi_4444)},
    {D(p_sh_none), D(p_sh_565), D(p_sh_4444)},
    {D(p_co_none), D(p_co_565), D(p_co_4444)},
};
static const piece_fn piece_565[3] = D(p_op_565), piece_ge80[3] = D(p_ge80_4444), piece_gt0[3] = D(p_gt0_4444);
static const piece_fn piece_al_ge80[3] = D(p_al_ge80_4444), piece_al_gt0[3] = D(p_al_gt0_4444);

// Every case, slowly: clamped or filtered textures, a second texture that is
// not a light map, any blend function.
typedef struct { int r, g, b, a; } rgba_t;

static rgba_t unpack(int fmt, uint32_t t) {
    rgba_t o;
    if (fmt == FMT_565) {
        o.r = t >> 11, o.g = t >> 5 & 63, o.b = t & 31;
        o.r = o.r << 3 | o.r >> 2, o.g = o.g << 2 | o.g >> 4, o.b = o.b << 3 | o.b >> 2, o.a = 255;
    } else {
        o.r = (t >> 12) * 17, o.g = (t >> 8 & 15) * 17, o.b = (t >> 4 & 15) * 17, o.a = (t & 15) * 17;
    }
    return o;
}

static rgba_t texel(const tex_t* t, const uint16_t* base, int level, int x, int y) {
    const int lw = t->lw > level ? t->lw - level : 0, lh = t->lh > level ? t->lh - level : 0;
    const int w = 1 << lw, h = 1 << lh;
    if (t->clamp) {
        x = x < 0 ? 0 : x >= w ? w - 1 : x;
        y = y < 0 ? 0 : y >= h ? h - 1 : y;
    } else {
        x &= w - 1, y &= h - 1;
    }
    return unpack(t->fmt, base[((uint32_t)y << lw) + x]);
}

// u and v: 16.16 texels of level 0.
static rgba_t sample(const tex_t* t, const uint16_t* base, int level, bool filter, int32_t u, int32_t v) {
    u >>= level, v >>= level;
    if (!filter) {
        return texel(t, base, level, u >> 16, v >> 16);
    }
    u -= 0x8000, v -= 0x8000;
    const int x = u >> 16, y = v >> 16, fx = u >> 8 & 255, fy = v >> 8 & 255;
    const rgba_t a = texel(t, base, level, x, y), b = texel(t, base, level, x + 1, y);
    const rgba_t c = texel(t, base, level, x, y + 1), d = texel(t, base, level, x + 1, y + 1);
    const int w0 = (256 - fx) * (256 - fy), w1 = fx * (256 - fy), w2 = (256 - fx) * fy, w3 = fx * fy;
    rgba_t o;
    o.r = (a.r * w0 + b.r * w1 + c.r * w2 + d.r * w3) >> 16;
    o.g = (a.g * w0 + b.g * w1 + c.g * w2 + d.g * w3) >> 16;
    o.b = (a.b * w0 + b.b * w1 + c.b * w2 + d.b * w3) >> 16;
    o.a = (a.a * w0 + b.a * w1 + c.a * w2 + d.a * w3) >> 16;
    return o;
}

// GL's blend factors, in the order of softgl.c's factor().
static int factor(int f, int s, int sa, int d) {
    switch (f) {
        case 0: return 0;
        case 1: return 255;
        case 2: return s;
        case 3: return 255 - s;
        case 4: return d;
        case 5: return 255 - d;
        case 6: return sa;
        case 7: return 255 - sa;
        case 8: return 255;  // the picture has no alpha: 1
        case 9: return 0;
        default: return 0;   // min(sa, 1 - da)
    }
}
static int mul255(int a, int b) { return (a * b * 257 + 32768) >> 16; }
static int min255(int a) { return a > 255 ? 255 : a; }

typedef struct {
    int32_t u1, v1, du1, dv1;
    int  level, level1;
    const uint16_t *base, *base1;
    bool filter, filter1;
} slow_t;

static __attribute__((noinline)) void piece_slow(uint16_t* c, uint16_t* z, const uint16_t* zv, uint32_t mask, int n, const state_t* st,
                       const piece_t* p, const slow_t* s) {
    for (int i = 0; i < n; i++, mask >>= 1) {
        if (!(mask & 1)) {
            continue;
        }
        rgba_t o = {min255((p->c[0] + i * p->dc[0]) >> 16), min255((p->c[1] + i * p->dc[1]) >> 16),
                    min255((p->c[2] + i * p->dc[2]) >> 16), min255((p->c[3] + i * p->dc[3]) >> 16)};
        if (st->tex0) {
            const rgba_t t = sample(&st->t0, s->base, s->level, s->filter, p->u + i * p->du, p->v + i * p->dv);
            o.r = mul255(o.r, t.r), o.g = mul255(o.g, t.g), o.b = mul255(o.b, t.b), o.a = mul255(o.a, t.a);
        }
        if (st->env1 > ENV_LIGHTMAP) {
            const rgba_t t = sample(&st->t1, s->base1, s->level1, s->filter1, s->u1 + i * s->du1, s->v1 + i * s->dv1);
            switch (st->env1) {
                case ENV_MODULATE:
                    o.r = mul255(o.r, t.r), o.g = mul255(o.g, t.g), o.b = mul255(o.b, t.b), o.a = mul255(o.a, t.a);
                    break;
                case ENV_ADD:
                    o.r = min255(o.r + t.r), o.g = min255(o.g + t.g), o.b = min255(o.b + t.b), o.a = mul255(o.a, t.a);
                    break;
                case ENV_DECAL:
                    o.r = mul255(o.r, 255 - t.a) + mul255(t.r, t.a), o.g = mul255(o.g, 255 - t.a) + mul255(t.g, t.a);
                    o.b = mul255(o.b, 255 - t.a) + mul255(t.b, t.a);
                    break;
                default:
                    o = t;
            }
        }
        if ((st->atest == AT_GT0 && o.a == 0) || (st->atest == AT_LT80 && o.a >= 128) ||
            (st->atest == AT_GE80 && o.a < 128)) {
            continue;
        }
        if (z) {
            z[i] = zv[i];
        }
        if (st->blend != BL_OPAQUE) {
            const rgba_t d = unpack(FMT_565, c[i]);
            const rgba_t q = o;
            o.r = min255(mul255(q.r, factor(st->src, q.r, q.a, d.r)) + mul255(d.r, factor(st->dst, q.r, q.a, d.r)));
            o.g = min255(mul255(q.g, factor(st->src, q.g, q.a, d.g)) + mul255(d.g, factor(st->dst, q.g, q.a, d.g)));
            o.b = min255(mul255(q.b, factor(st->src, q.b, q.a, d.b)) + mul255(d.b, factor(st->dst, q.b, q.a, d.b)));
        }
        c[i] = pack(o.r, o.g, o.b);
    }
}

// The filtered light map at u, v (16.16 texels), times the vertex colour.
INLINE void light_at(const tex_t* t, int32_t u, int32_t v, int32_t c[4]) {
    u -= 0x8000, v -= 0x8000;
    const int mu = (1 << t->lw) - 1, mv = (1 << t->lh) - 1;
    int x = u >> 16, y = v >> 16;
    const int fx = u >> 11 & 31, fy = v >> 11 & 31;
    int x1 = x + 1, y1 = y + 1;
    x = x < 0 ? 0 : x > mu ? mu : x, x1 = x1 < 0 ? 0 : x1 > mu ? mu : x1;
    y = y < 0 ? 0 : y > mv ? mv : y, y1 = y1 < 0 ? 0 : y1 > mv ? mv : y1;
    const uint16_t *r0 = t->data + ((uint32_t)y << t->lw), *r1 = t->data + ((uint32_t)y1 << t->lw);
    // The three colours in one word with 5 bits free above each: 32 parts at a time. Green at 21, red at 11, blue at 0.
#define SPREAD(c) (((c) | (c) << 16) & 0x07e0f81fu)
    const uint32_t a = SPREAD((uint32_t)r0[x]), b = SPREAD((uint32_t)r0[x1]), d = SPREAD((uint32_t)r1[x]), e = SPREAD((uint32_t)r1[x1]);
#undef SPREAD
    const uint32_t w3 = (uint32_t)(fx * fy + 16) >> 5, w1 = fx - w3, w2 = fy - w3, w0 = 32 - fx - w2;
    const uint32_t s = a * w0 + b * w1 + d * w2 + e * w3;
    // 5 or 6 bits times 32 parts: to 8 bits with the top value at 255.
    const int r = (s >> 11 & 1023) * 1053 >> 12, g = (s >> 21) * 259 >> 11, l = (s & 2047) * 1053 >> 12;
    c[0] = (c[0] >> 8) * (r + 1), c[1] = (c[1] >> 8) * (g + 1), c[2] = (c[2] >> 8) * (l + 1);
}

typedef struct { float v, dx, dy; } plane_t;

#ifdef SGL_PATHS
static uint32_t sgl_hidden;
#endif

// The smallest depth of w columns and some rows.
INLINE uint16_t farthest(const uint16_t* z, int pitch, int w, int rows) {
    uint16_t m = 0xffff;
    for (int y = 0; y < rows && m; y++, z += pitch) {
        for (int x = 0; x < w; x++) if (z[x] < m) m = z[x];
    }
    return m;
}

INLINE void plane(plane_t* p, float f0, float f1, float f2, float x10, float y10, float x20, float y20, float inv) {
    const float a = f1 - f0, b = f2 - f0;
    p->v  = f0;
    p->dx = (a * y20 - b * y10) * inv;
    p->dy = (b * x10 - a * x20) * inv;
}

INLINE int32_t colour_fix(float v) {
    int i = to_int(v * 65536.f);
    return i < 0 ? 0 : i > 0xffffff ? 0xffffff : i;
}

// What the pixels of a triangle need. Made when the first one shows: most
// triangles are hidden in most bands.
typedef struct {
    plane_t  su, sv, lu, lv, col[4];
    int32_t  c0[4];     // the colour, when all corners have the same
    int32_t  dcol[4];   // the colour's change from pixel to pixel
    int32_t  du, dv;    // the texture's, when affine
    uint32_t ulimit, vlimit;  // clamped textures: the fast loops read below these
    level_t  level;
    float    lod;
    int      now, asked, max_level, how;
    bool     ready, affine, flat, light, slow, clamp, filter;
    bool     cut;             // cut_out() draws it
    bool     lamp;            // eights() draws it as BL_LIGHT
    bool     bare;            // clamped, and what lies outside of the texture leaves the picture as it is
    uint16_t vec[12];         // eights()'s constants
    const piece_fn* fn;
} look_t;

INLINE void set_level(look_t* k, const tex_t* t, tex_t* own, float w) {
    // log2 of the area, rounded, halved.
    int n = ((int)(float_bits(k->lod * w * w * w * 2.f) >> 23) - 127) >> 1;
    // Texels larger than pixels: take neighbours in turn, as Unreal's software
    // renderer did, instead of filtering.
    if (!k->filter) k->how = n < 0 ? HOW_DITHER : HOW_PLAIN;
    n = n < 0 ? 0 : n > k->max_level ? k->max_level : n;
    if (n != k->now && n != k->asked) {
        k->asked = n;
        const uint16_t* base = NULL;
        if (n >= t->packed) base = t->data + sgl_offset(t, n);
        else while (!(base = sgl_level(own, n))) n++;
        k->now = n;
        const int lw = t->lw > n ? t->lw - n : 0, lh = t->lh > n ? t->lh - n : 0;
        k->level.texels = base;
        k->level.ushift = lw ? 32 - lw : 31, k->level.umask = (1u << lw) - 1;
        k->level.vshift = 16 + n - lw, k->level.vmask = ((1u << lh) - 1) << lw;
    }
}

static __attribute__((noinline)) void set_up(look_t* k, const frame_t* f, const tri_t* t, const state_t* st,
                                             const pos_t* P0, const pos_t* P1, const pos_t* P2, float inv) {
    const float x10 = P1->x - P0->x, y10 = P1->y - P0->y, x20 = P2->x - P0->x, y20 = P2->y - P0->y;
    const attr_t* A0 = &f->attr[st->first + t->v[0]];
    const attr_t* A1 = &f->attr[st->first + t->v[1]];
    const attr_t* A2 = &f->attr[st->first + t->v[2]];
    const tex_t* const t0 = st->tex0 ? &st->t0 : NULL;
    const tex_t* const t1 = st->env1 ? &st->t1 : NULL;
    const bool late_z = st->atest != AT_NONE;

    k->ready = true, k->now = k->asked = -1, k->how = HOW_PLAIN, k->max_level = 0, k->lod = 0.f;
    k->clamp = k->filter = k->bare = k->cut = k->lamp = false;
    k->light = st->env1 == ENV_LIGHTMAP;
    const float w0 = 1.f / P0->iw, w1 = 1.f / P1->iw, w2 = 1.f / P2->iw;
    float wmin = w0 < w1 ? w0 : w1, wmax = w0 < w1 ? w1 : w0;
    if (w2 < wmin) wmin = w2;
    if (w2 > wmax) wmax = w2;
    k->affine = wmax < wmin * 1.02f;
    const float k0 = k->affine ? 1.f : P0->iw, k1 = k->affine ? 1.f : P1->iw, k2 = k->affine ? 1.f : P2->iw;
    if (t0) {
        const float W = (float)(65536 << t0->lw), H = (float)(65536 << t0->lh);
        float so = 0.f, to = 0.f;
        // Menus and the status bar are filtered. Smoke and blood have no
        // smaller levels either, but there nobody sees the difference.
        k->filter = !st->ztest && !t0->mipped && t0->linear && k->affine;
        if (t0->clamp) {
            k->clamp = true;
            // black added, black times the picture added, or alpha 0
            k->bare = t0->edge == 1 && !late_z && (st->blend == BL_ADD || st->blend == BL_LIGHT || st->blend == BL_SCREEN || (st->blend == BL_ALPHA && t0->fmt == FMT_4444));
            k->ulimit = (65536u << t0->lw) - (k->filter ? 65536 : 0);
            k->vlimit = (65536u << t0->lh) - (k->filter ? 65536 : 0);
        } else {
            so = floorf(fminf(A0->s, fminf(A1->s, A2->s))), to = floorf(fminf(A0->t, fminf(A1->t, A2->t)));
        }
        const float s0 = (A0->s - so) * W, s1 = (A1->s - so) * W, s2 = (A2->s - so) * W;
        const float q0 = (A0->t - to) * H, q1 = (A1->t - to) * H, q2 = (A2->t - to) * H;
        plane(&k->su, s0 * k0, s1 * k1, s2 * k2, x10, y10, x20, y20, inv);
        plane(&k->sv, q0 * k0, q1 * k1, q2 * k2, x10, y10, x20, y20, inv);
        k->du = to_int(k->su.dx), k->dv = to_int(k->sv.dx);
        // Texels of level 0 in one pixel: their area in the texture
        // over that on the screen, which goes with w to the third.
        const float ta = ((s1 - s0) * (q2 - q0) - (s2 - s0) * (q1 - q0)) * (1.f / 4294967296.f);
        k->lod = fabsf(ta * inv) * (P0->iw * P1->iw * P2->iw);
        k->max_level = t0->mipped ? t0->levels - 1 : 0;
        if (k->filter) k->how = HOW_FILTER;
        if (t0->fmt != FMT_FOG) set_level(k, t0, (tex_t*)st->tex0, w0);  // an affine triangle keeps it
    } else {
        k->su = k->sv = (plane_t){0}, k->du = k->dv = 0;
    }
    if (t1) {
        const float W = (float)(65536 << t1->lw), H = (float)(65536 << t1->lh);
        const attr1_t* B0 = &f->attr1[st->attr1 + t->v[0]];
        const attr1_t* B1 = &f->attr1[st->attr1 + t->v[1]];
        const attr1_t* B2 = &f->attr1[st->attr1 + t->v[2]];
        float so = 0.f, to = 0.f;
        if (!t1->clamp) {
            so = floorf(fminf(B0->s, fminf(B1->s, B2->s))), to = floorf(fminf(B0->t, fminf(B1->t, B2->t)));
        }
        plane(&k->lu, (B0->s - so) * W * k0, (B1->s - so) * W * k1, (B2->s - so) * W * k2, x10, y10, x20, y20, inv);
        plane(&k->lv, (B0->t - to) * H * k0, (B1->t - to) * H * k1, (B2->t - to) * H * k2, x10, y10, x20, y20, inv);
    }
    k->flat = A0->rgba == A1->rgba && A1->rgba == A2->rgba;
    for (int i = 0; i < 4; i++) {
        const int s = i * 8;
        k->c0[i] = (int32_t)(A0->rgba >> s & 255) << 16;
        if (k->flat) {
            k->dcol[i] = 0;
            k->col[i]  = (plane_t){(float)(A0->rgba >> s & 255), 0.f, 0.f};
        } else {
            plane(&k->col[i], (float)(A0->rgba >> s & 255), (float)(A1->rgba >> s & 255),
                  (float)(A2->rgba >> s & 255), x10, y10, x20, y20, inv);
            k->dcol[i] = to_int(k->col[i].dx * 65536.f);
        }
    }
    if (t0 && (t0->fmt == FMT_FOG || st->veil)) {  // one colour; no texture, or its alpha only
        const int16_t c[3] = {(int16_t)((k->c0[0] >> 16) * 496 / 255), (int16_t)((k->c0[1] >> 16) * 1008 / 255), (int16_t)((k->c0[2] >> 16) * 496 / 255)};
        vec_fog_k(k->vec, c);
        k->slow = false;
        return;
    }
    if (k->flat && st->blend == BL_ADD) {
        vec_add_k(k->vec, (k->c0[0] >> 16) + 1, (k->c0[1] >> 16) + 1, (k->c0[2] >> 16) + 1);
    } else if (k->flat && st->blend == BL_ALPHA) {
        vec_alpha_k(k->vec, (k->c0[0] >> 16) + 1, (k->c0[1] >> 16) + 1, (k->c0[2] >> 16) + 1, (k->c0[3] >> 16) + 1);
    }
    k->slow = st->blend == BL_GENERIC || st->env1 > ENV_LIGHTMAP ||
              (late_z && ((st->blend != BL_OPAQUE && st->blend != BL_ALPHA) || !t0 || t0->fmt != FMT_4444 || st->atest == AT_LT80 || k->filter));
    if (k->slow) {
        return;
    }
    if (late_z) {
        k->cut = st->atest == AT_GE80 && st->blend == BL_OPAQUE && st->zwrite && !k->light && (A0->rgba & A1->rgba & A2->rgba) >> 24 == 255;
        k->fn = st->blend == BL_ALPHA ? (st->atest == AT_GE80 ? piece_al_ge80 : piece_al_gt0) : st->atest == AT_GE80 ? piece_ge80 : piece_gt0;
    } else if (k->flat && A0->rgba == 0xffffffffu && !k->light && st->blend == BL_OPAQUE && t0 && t0->fmt == FMT_565 && !k->filter) {
        k->fn = piece_565;
    } else {
        // Blending with nothing to see through (565 has no alpha of its own): black behind a menu, the bars at the sides
        const bool solid = st->blend == BL_ALPHA && k->flat && A0->rgba >> 24 == 255 && (!t0 || t0->fmt == FMT_565);
        k->fn = pieces[solid ? BL_OPAQUE : st->blend][t0 ? t0->fmt : 0];
        k->lamp = st->blend == BL_LIGHT && t0 && t0->fmt == FMT_565 && !k->filter;
        if (k->filter && !k->fn[HOW_FILTER]) k->slow = true;
    }
}

// One piece of a triangle that no fast loop can draw. dx, dy: its first
// pixel's place from the first corner; iw: 1/w over the triangle.
#ifdef SGL_PATHS
static uint32_t slow_pixels;
#endif
static __attribute__((noinline)) void draw_slow(uint16_t* c, uint16_t* z, const uint16_t* zv, uint32_t mask, int n,
                                                const state_t* st, const look_t* k, const plane_t* iw, float dx, float dy) {
#ifdef SGL_PATHS
    slow_pixels += __builtin_popcount(mask);
#endif
    piece_t p = {0};
    slow_t  sl = {.level = k->now < 0 ? 0 : k->now, .filter = k->filter, .base = k->level.texels};
    if (st->env1 > ENV_LIGHTMAP) {
        while (!(sl.base1 = sgl_level((tex_t*)st->tex1, sl.level1))) sl.level1++;
    }
    int32_t end[2][8] = {0};
    for (int e = 0; e < 2; e++) {
        const float x = dx + (e ? n - 1 : 0);
#define AT(pl) ((pl).v + dy * (pl).dy + x * (pl).dx)
        const float w = k->affine ? 1.f : 1.f / AT(*iw);
        for (int i = 0; i < 4; i++) end[e][i] = colour_fix(AT(k->col[i]));
        if (st->tex0) end[e][4] = to_int(AT(k->su) * w), end[e][5] = to_int(AT(k->sv) * w);
        if (st->env1) end[e][6] = to_int(AT(k->lu) * w), end[e][7] = to_int(AT(k->lv) * w);
#undef AT
        if (k->light) light_at(&st->t1, end[e][6], end[e][7], end[e]);
    }
    const float part_of = part[n - 1];
#define STEP(i) to_int((float)(end[1][i] - end[0][i]) * part_of)
    for (int i = 0; i < 4; i++) p.c[i] = end[0][i], p.dc[i] = STEP(i);
    p.u = end[0][4], p.v = end[0][5], p.du = STEP(4), p.dv = STEP(5);
    sl.u1 = end[0][6], sl.v1 = end[0][7], sl.du1 = STEP(6), sl.dv1 = STEP(7);
#undef STEP
    piece_slow(c, z, zv, mask, n, st, &p, &sl);
}

// The depth test of a piece: the pixels that show. Writes the depth, or with
// late the new values to zv for the pixel loop to write. All ways to get to a
// depth give the same value for the same triangle: EQUAL needs that.
INLINE uint32_t depth_test(uint16_t* restrict z, uint16_t* restrict zv, int n, float d, float dd, const bool test,
                           const bool equal, const bool write, const bool late) {
    const uint32_t first = float_bits(d), last = float_bits(d + dd * (float)(n - 1));
    uint32_t       m = 0;
    if (first >> 23 == last >> 23 && first >= DEPTH_BIAS && first < DEPTH_BIAS + (16u << 23)) {
        // The usual case. With one exponent the bits of the float are linear too.
        const union { uint32_t u; float f; } unit = {(2u * 127 + 23 - (first >> 23)) << 23};
        int32_t       v = (int32_t)(first - DEPTH_BIAS);
        const int32_t dv = to_int(dd * unit.f);
        if (test && !equal && !late) {
            if (write) {
                int i = 0;
#define ONE(k) do { const int q = v >> 11; if (q >= z[k]) z[k] = (uint16_t)q, f |= 1 << (k); v += dv; } while (0)
                for (; i + 4 <= n; i += 4, z += 4) {
                    uint32_t f = 0;
                    ONE(0); ONE(1); ONE(2); ONE(3);
                    m |= f << i;
                }
                for (; i < n; i++, z++) {
                    uint32_t f = 0;
                    ONE(0);
                    m |= f << i;
                }
#undef ONE
            } else {
                int i = 0;
#define ONE(k) do { if (v >> 11 >= z[k]) f |= 1 << (k); v += dv; } while (0)
                for (; i + 4 <= n; i += 4, z += 4) {
                    uint32_t f = 0;
                    ONE(0); ONE(1); ONE(2); ONE(3);
                    m |= f << i;
                }
                for (; i < n; i++, z++) {
                    uint32_t f = 0;
                    ONE(0);
                    m |= f << i;
                }
#undef ONE
            }
            return m;
        }
        if (test && equal && !write && !late) {  // the light of lamps: the same triangles again
            int i = 0;
#define ONE(k) do { if (v >> 11 == z[k]) f |= 1 << (k); v += dv; } while (0)
            for (; i + 4 <= n; i += 4, z += 4) {
                uint32_t f = 0;
                ONE(0); ONE(1); ONE(2); ONE(3);
                m |= f << i;
            }
            for (; i < n; i++, z++) {
                uint32_t f = 0;
                ONE(0);
                m |= f << i;
            }
#undef ONE
            return m;
        }
        if (test && !equal) {
            int i = 0;
#define ONE(k) do { const int q = v >> 11; zv[k] = (uint16_t)q; if (q >= z[k]) f |= 1 << (k); v += dv; } while (0)
            for (; i + 4 <= n; i += 4, z += 4, zv += 4) {
                uint32_t f = 0;
                ONE(0); ONE(1); ONE(2); ONE(3);
                m |= f << i;
            }
            for (; i < n; i++, z++, zv++) {
                uint32_t f = 0;
                ONE(0);
                m |= f << i;
            }
#undef ONE
            return m;
        }
        for (int i = 0; i < n; i++, v += dv) zv[i] = (uint16_t)(v >> 11);
    } else {
        for (int i = 0; i < n; i++, d += dd) zv[i] = (uint16_t)depth16(d);
    }
    for (int i = 0; i < n; i++) m |= (uint32_t)(!test || (equal ? zv[i] == z[i] : zv[i] >= z[i])) << i;
    if (write && !late) {
        for (int i = 0; i < n; i++) if (m >> i & 1) z[i] = zv[i];
    }
    return m;
}

// The kinds of triangle that make up most of a picture: each gets its own
// copy of the loops below, without the tests that can't apply. All have a
// depth test and a first texture; that of the opaque ones repeats.
enum {
    KIND_ANY,
    KIND_WORLD,  // opaque 565 times a light map
    KIND_MODEL,  // opaque 565 times the vertex colour
    KIND_ALPHA,  // 4444 over the picture, writes no depth
    KIND_ADD,    // 565 added to the picture, writes no depth
    KIND_MIST,   // fog volumes
    KIND_VEIL,   // see state_t
    KIND_LAMP,   // the light of lamps and shots on what is drawn already: 565 times the picture, added to it
};

int sgl_kind_of(const state_t* st) {
    const tex_t* t = &st->t0;
    if (st->cmd == CMD_TRIS && st->tex0 && t->fmt == FMT_FOG) return KIND_MIST;
    if (st->veil) return KIND_VEIL;
    if (st->cmd == CMD_TRIS && st->ztest && st->zequal && !st->zwrite && st->atest == AT_NONE && st->tex0 && st->env1 == ENV_OFF &&
        st->blend == BL_LIGHT && t->fmt == FMT_565) {
        return KIND_LAMP;
    }
    if (st->cmd != CMD_TRIS || !st->ztest || st->zequal || st->atest != AT_NONE || !st->tex0) {
        return KIND_ANY;
    }
    if (st->blend == BL_OPAQUE && st->zwrite && t->fmt == FMT_565 && !t->clamp) {
        return st->env1 == ENV_LIGHTMAP ? KIND_WORLD : st->env1 == ENV_OFF ? KIND_MODEL : KIND_ANY;
    }
    if (st->env1 != ENV_OFF || st->zwrite) return KIND_ANY;
    if (st->blend == BL_ALPHA && t->fmt == FMT_4444) return KIND_ALPHA;
    if (st->blend == BL_ADD && t->fmt == FMT_565) return KIND_ADD;
    return KIND_ANY;
}

INLINE uint32_t draw_tri(const frame_t* f, const tri_t* t, const state_t* st, int y0, int y1, const band_t* band,
                         const int KIND) {
    const bool ANY = KIND == KIND_ANY;
    const pos_t* P0 = &f->pos[st->first + t->v[0]];
    const pos_t* P1 = &f->pos[st->first + t->v[1]];
    const pos_t* P2 = &f->pos[st->first + t->v[2]];
    const int band_y = y0;
    if (y0 < st->sy0) y0 = st->sy0;
    if (y1 > st->sy1) y1 = st->sy1;

    // Corners from top to bottom, for the edges.
    const pos_t *a = P0, *b = P1, *c = P2, *q;
    if (b->y < a->y) q = a, a = b, b = q;
    if (c->y < b->y) q = b, b = c, c = q;
    if (b->y < a->y) q = a, a = b, b = q;
    int top = ceil_int(a->y - .5f), bottom = ceil_int(c->y - .5f);
    const int mid = ceil_int(b->y - .5f);
    if (top < y0) top = y0;
    if (bottom > y1) bottom = y1;
    if (top >= bottom) {
        return 0;
    }

    const float x10 = P1->x - P0->x, y10 = P1->y - P0->y, x20 = P2->x - P0->x, y20 = P2->y - P0->y;
    const float area = x10 * y20 - x20 * y10;
    if (area == 0.f) {
        return 0;
    }
    const float inv = 1.f / area;
    // Is the middle corner left or right of the long edge?
    const float ac = (c->x - a->x) / (c->y - a->y);
    const float ab = b->y > a->y ? (b->x - a->x) / (b->y - a->y) : 0.f;
    const float bc = c->y > b->y ? (c->x - b->x) / (c->y - b->y) : 0.f;
    const bool  mid_right = (b->x - a->x) * (c->y - a->y) > (c->x - a->x) * (b->y - a->y);
    const float ax = a->x, ay = a->y, bx = b->x, by = b->y, px = P0->x - .5f, py = P0->y;

    plane_t iw;
    plane(&iw, P0->iw, P1->iw, P2->iw, x10, y10, x20, y20, inv);

    look_t k;
    k.ready = false;
    uint32_t pixels = 0;
    const tex_t* const t0 = !ANY || st->tex0 ? &st->t0 : NULL;
    const tex_t* const t1 = &st->t1;
    // The state, where writes of pixels can't change it.
    const bool  ztest = ANY || KIND == KIND_MIST || KIND == KIND_VEIL ? st->ztest : true, zequal = ANY || KIND == KIND_MIST || KIND == KIND_VEIL ? st->zequal : KIND == KIND_LAMP, late_z = ANY && st->atest != AT_NONE;
    const bool  zwrite = ANY ? st->zwrite : KIND == KIND_WORLD || KIND == KIND_MODEL;
    const bool  depth = ztest || zwrite;
    const float zscale = st->zscale, dd = iw.dx * zscale;
    const int   sx0 = st->sx0, sx1 = st->sx1;
    const int   pitch = sgl_w;
    uint16_t*   crow = band->colour + (top - band_y) * pitch;
    uint16_t*   zrow = band->depth + (top - band_y) * pitch;

    bool        light = false, filter = false;  // known for a KIND, see set_up() for the others

    for (int y = top; y < bottom; y++, crow += pitch, zrow += pitch) {
        const float yc = y + .5f;
        const float xl = ax + (yc - ay) * ac;
        const float xs = y < mid ? ax + (yc - ay) * ab : bx + (yc - by) * bc;
        int x0 = ceil_int((mid_right ? xl : xs) - .5f), x1 = ceil_int((mid_right ? xs : xl) - .5f);
        if (x0 < sx0) x0 = sx0;
        if (x1 > sx1) x1 = sx1;
        if (x0 >= x1) {
            continue;
        }
        const float dy = yc - py;
        const float iw_row = iw.v + dy * iw.dy;
        bool    have_row = false, have_end = false;
        float   su = 0.f, sv = 0.f, lu = 0.f, lv = 0.f, w = 1.f;
        piece_t p;
        int32_t eu = 0, ev = 0, ec[4];

        for (int x = x0; x < x1; x += SEG) {
            const int   n = x1 - x < SEG ? x1 - x : SEG;
            const float dx = (float)x - px;
            uint32_t    mask = (1u << n) - 1;
            uint16_t    zv[SEG];
            if (depth) {
                const float d = (iw_row + dx * iw.dx) * zscale;
                mask = depth_test(zrow + x, zv, n, d, dd, ztest, zequal, zwrite, late_z);
                if (!mask) {
                    have_end = false;
                    continue;
                }
            }
#ifdef SGL_PATHS
            pixels += __builtin_popcount(mask);
#else
            pixels += n;  // about; the processor has no instruction to count bits
#endif

            if (!k.ready) {
                set_up(&k, f, t, st, P0, P1, P2, inv);
                light = ANY ? k.light : KIND == KIND_WORLD, filter = ANY && k.filter;
            }
            uint16_t* const zlate = late_z && zwrite ? zrow + x : NULL;
            if (ANY && k.slow) {
                draw_slow(crow + x, zlate, zv, mask, n, st, &k, &iw, dx, dy);
                continue;
            }
            if (!have_row) {
                have_row = true;
                if (t0) su = k.su.v + dy * k.su.dy, sv = k.sv.v + dy * k.sv.dy;
                if (light) lu = k.lu.v + dy * k.lu.dy, lv = k.lv.v + dy * k.lv.dy;
            }

            const bool more = n == SEG && x + SEG < x1;
            const int  steps = more ? SEG : n - 1;

// The light at a pixel: the light map there times the colour.
#define LIGHT(ddx, W, C)                                                                                   \
    do {                                                                                                   \
        if (k.flat) memcpy(C, k.c0, sizeof k.c0);                                                          \
        else for (int i = 0; i < 4; i++) C[i] = colour_fix(k.col[i].v + dy * k.col[i].dy + (ddx) * k.col[i].dx); \
        light_at(t1, to_int((lu + (ddx) * k.lu.dx) * (W)), to_int((lv + (ddx) * k.lv.dx) * (W)), C);          \
    } while (0)

            // The piece's first pixel, unless the last piece ended there.
            if (have_end) {
                p.u = eu, p.v = ev;
                if (light) memcpy(p.c, ec, sizeof p.c);
            } else {
                if (!k.affine) w = 1.f / (iw_row + dx * iw.dx);
                if (t0) p.u = to_int((su + dx * k.su.dx) * w), p.v = to_int((sv + dx * k.sv.dx) * w);
                if (light) LIGHT(dx, w, p.c);
            }
            if (!light) {
                // Linear on the screen; the centre of a pixel is never outside.
                if (k.flat) {
                    memcpy(p.c, k.c0, sizeof p.c);
                } else {
                    for (int i = 0; i < 4; i++) p.c[i] = colour_fix(k.col[i].v + dy * k.col[i].dy + dx * k.col[i].dx);
                }
                memcpy(p.dc, k.dcol, sizeof p.dc);
            }
            // Its last pixel, or the first one of the next piece. A short
            // piece goes on as it starts, with the light of its first pixel.
            have_end = more;
            if (steps < 4) {
                if (k.affine || !t0) {
                    p.du = k.du, p.dv = k.dv;
                } else {
                    p.du = to_int((k.su.dx - (float)p.u * iw.dx) * w), p.dv = to_int((k.sv.dx - (float)p.v * iw.dx) * w);
                }
                if (light) memset(p.dc, 0, sizeof p.dc);
            } else {
                const float ex = dx + (float)steps;
                if (!k.affine) w = 1.f / (iw_row + ex * iw.dx);
                if (k.affine || !t0) {
                    p.du = k.du, p.dv = k.dv;
                    eu = p.u + k.du * SEG, ev = p.v + k.dv * SEG;
                } else {
                    eu = to_int((su + ex * k.su.dx) * w), ev = to_int((sv + ex * k.sv.dx) * w);
                    if (more) {
                        p.du = (eu - p.u) >> 4, p.dv = (ev - p.v) >> 4;
                    } else {
                        p.du = to_int((float)(eu - p.u) * part[steps]), p.dv = to_int((float)(ev - p.v) * part[steps]);
                    }
                }
                if (light) {
                    LIGHT(ex, w, ec);
                    if (more) {
                        for (int i = 0; i < 4; i++) p.dc[i] = (ec[i] - p.c[i]) >> 4;
                    } else {
                        for (int i = 0; i < 4; i++) p.dc[i] = (int32_t)((int64_t)(ec[i] - p.c[i]) * recip[steps] >> 32);
                    }
                }
            }
#undef LIGHT
            if (KIND == KIND_MIST) {
                mist(crow + x, n, mask, (const uint8_t*)t0->data, k.vec, p.u, p.v, p.du, p.dv, x, y);
                continue;
            }
            if (t0) {
                if (!k.affine) set_level(&k, t0, (tex_t*)st->tex0, w);
                if (KIND == KIND_VEIL) {
                    const piece_t q = p;
                    veil(crow + x, n, mask, t0, k.level.texels, k.now, k.vec, &q, x, y);
                    continue;
                }
                const int32_t bias = filter ? 0x8000 : 0;
                if ((ANY || KIND == KIND_ALPHA || KIND == KIND_ADD || KIND == KIND_LAMP) && k.clamp) {
                    int32_t u = p.u - bias, v = p.v - bias;
                    if (filter && u >= -0x8000 && v >= -0x8000) {
                        // A piece of a menu picture that begins or ends in the outer half of the edge's texels: up to half
                        // a texel aside, and no pixel needs draw_slow().
                        int32_t       u1 = u + p.du * (n - 1), v1 = v + p.dv * (n - 1);
                        const int32_t um = (int32_t)k.ulimit - 1, vm = (int32_t)k.vlimit - 1;
                        if ((u < 0 || v < 0 || u1 < 0 || v1 < 0 || u > um || v > vm || u1 > um || v1 > vm) && u1 >= -0x8000 && v1 >= -0x8000 &&
                            u <= um + 0x8000 && v <= vm + 0x8000 && u1 <= um + 0x8000 && v1 <= vm + 0x8000) {
#define INSIDE(a, m) ((a) < 0 ? 0 : (a) > (m) ? (m) : (a))
                            u = INSIDE(u, um), v = INSIDE(v, vm), u1 = INSIDE(u1, um), v1 = INSIDE(v1, vm);
#undef INSIDE
                            p.u = u + bias, p.v = v + bias;
                            if (n > 1) p.du = (u1 - u) / (n - 1), p.dv = (v1 - v) / (n - 1);
                        }
                    }
                    if ((uint32_t)u >= k.ulimit || (uint32_t)(u + p.du * (n - 1)) >= k.ulimit ||
                        (uint32_t)v >= k.vlimit || (uint32_t)(v + p.dv * (n - 1)) >= k.vlimit) {
                        if (k.bare) {  // nothing to draw outside of it
                            for (int i = 0; i < n; i++) {
                                if ((uint32_t)(u + p.du * i) >= k.ulimit || (uint32_t)(v + p.dv * i) >= k.vlimit) mask &= ~(1u << i);
                            }
                            if (!mask) continue;
                        } else {
                        draw_slow(crow + x, zlate, zv, mask, n, st, &k, &iw, dx, dy);
                        continue;
                        }
                    }
                }
                if (filter) {
                    p.u -= bias, p.v -= bias;
                } else if (k.how != HOW_DITHER) {
                    p.ou = p.ov = p.xu = p.xv = 0;
                } else {
                    static const int32_t du[2][2] = {{-0x4000, 0}, {0x4000, -0x8000}};
                    static const int32_t dv[2][2] = {{-0x8000, 0x4000}, {0, -0x4000}};
                    p.ou = du[y & 1][x & 1], p.xu = p.ou ^ du[y & 1][~x & 1];
                    p.ov = dv[y & 1][x & 1], p.xv = p.ov ^ dv[y & 1][~x & 1];
                }
                if (!filter) {  // the texture's width to 2^32
                    const int up = k.level.umask ? 16 - t0->lw : 31;
                    p.u <<= up, p.du <<= up, p.ou <<= up, p.xu <<= up;
                    if (up == 31) p.u = p.du = p.ou = p.xu = 0;
                }
            }
            const int fmt = KIND == KIND_ALPHA ? FMT_4444 : FMT_565;
            const int blend = KIND == KIND_ALPHA ? BL_ALPHA : KIND == KIND_ADD ? BL_ADD : KIND == KIND_LAMP ? BL_LIGHT : BL_OPAQUE;
            if (KIND == KIND_LAMP && n > 4) {
                const piece_t q = p;
                lamp(crow + x, n, mask, &k.level, &q);
            } else if (!ANY && KIND != KIND_LAMP && n > 4 && (blend == BL_OPAQUE || k.flat)) {
                const piece_t q = p;
                eights(crow + x, n, mask, &k.level, &q, k.vec, blend);
            } else if (!ANY && KIND != KIND_LAMP && mask == (1u << n) - 1) {
                pairs(crow + x, n, &k.level, &p, fmt, 1, blend, 1);
            } else {
                const piece_t q = p;  // p stays in registers
                if (ANY && k.cut && n > 4) cut_out(crow + x, zlate, zv, n, mask, &k.level, &q);
                else if (ANY && k.lamp && n > 4) lamp(crow + x, n, mask, &k.level, &q);
                else k.fn[k.how](crow + x, zlate, zv, mask, n, &k.level, &q);
            }
        }
    }
    return pixels;
}

#define KIND_FN(name, kind)                                                                                         \
    static __attribute__((noinline)) uint32_t name(const frame_t* f, const tri_t* t, const state_t* st, int y0, int y1, \
                                                   const band_t* band) {                                                \
        return draw_tri(f, t, st, y0, y1, band, kind);                                                                  \
    }
KIND_FN(draw_any, KIND_ANY)
KIND_FN(draw_world, KIND_WORLD)
KIND_FN(draw_model, KIND_MODEL)
KIND_FN(draw_alpha, KIND_ALPHA)
KIND_FN(draw_add, KIND_ADD)
KIND_FN(draw_mist, KIND_MIST)
KIND_FN(draw_veil, KIND_VEIL)
KIND_FN(draw_lamp, KIND_LAMP)

static inline void put(frame_t* f, uint32_t* at, uint32_t i) {
    for (int b = f->tris[i].band0; b <= f->tris[i].band1; b++) {
        f->refs[at[b]++] = (uint16_t)i;
    }
}

void sgl_bin(frame_t* f) {
    const int bands = (sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS;
    uint32_t  at[MAX_BANDS], n = 0;
    for (int i = 0; i < bands; i++) {
        f->first[i] = at[i] = n;
        n += f->count[i];
    }
    f->first[bands] = n;
    for (uint32_t i = 0; i < f->ntris;) {
        if (f->tris[i].barrier) {
            put(f, at, i++);
            continue;
        }
        // A run of triangles with a depth test: the opaque ones by nearness,
        // each list in the order it came in, then the others in their turn.
        uint16_t head[SGL_NEAR + 1], tail[SGL_NEAR + 1];
        memset(head, 0xff, sizeof head);
        uint32_t end = i;
        for (; end < f->ntris && !f->tris[end].barrier; end++) {
            const int k = f->tris[end].near;
            if (head[k] == 0xffff) head[k] = (uint16_t)end;
            else f->next[tail[k]] = (uint16_t)end;
            tail[k] = (uint16_t)end;
            f->next[end] = 0xffff;
        }
        for (int k = SGL_NEAR; k >= 0; k--) {
            for (uint32_t t = head[k]; t != 0xffff; t = f->next[t]) put(f, at, t);
        }
        i = end;
    }
}

#ifdef RT_CHECK_LAMP  // on the PC: lamp() against the loop for one pixel at a time
#include <stdio.h>
void sgl_check_lamp(uint16_t* c, int n, uint32_t mask, const level_t* l, const piece_t* p, int after) {
    static uint16_t was[SEG];
    static uint32_t pixels, bad;
    if (!after) {
        memcpy(was, c, n * 2);
        return;
    }
    p_li_565_d(was, NULL, NULL, mask, n, l, p);
    for (int i = 0; i < n; i++) bad += was[i] != c[i];
    pixels += n;
    static uint32_t told;
    if (pixels - told > 5000000 || (bad && !told)) told = pixels, printf("LAMP CHECK %u pixels, %u BAD\n", pixels, bad);
}
#endif

#ifdef SGL_PATHS  // on the PC: which kinds of state draw how many triangles and pixels (host/null.c calls sgl_paths())
#include <stdio.h>
static struct { uint32_t key, tris, pixels, slow; int src, dst; } paths[256];
static void sgl_path(const state_t* st, uint32_t pixels) {
    const uint32_t key = 1u << 31 | st->kind | st->blend << 4 | (st->tex0 ? st->t0.fmt : 3) << 8 | st->env1 << 12 | st->atest << 16 |
                         st->zwrite << 20 | st->ztest << 21 | st->zequal << 22 | (st->tex0 ? st->t0.clamp : 0) << 23;
    uint32_t i = 0;
    while (paths[i].key && !(paths[i].key == key && paths[i].src == st->src && paths[i].dst == st->dst)) i++;
    paths[i].key = key, paths[i].src = st->src, paths[i].dst = st->dst, paths[i].tris++, paths[i].pixels += pixels, paths[i].slow += slow_pixels, slow_pixels = 0;
}
void sgl_paths(int frames) {
    for (int i = 0; paths[i].key; i++) {
        const uint32_t k = paths[i].key;
        if (!i) printf("HIDDEN %u\n", sgl_hidden), sgl_hidden = 0;
        if (frames) printf("PATH %7.1f triangles %8.0f pixels, %6.0f slow: kind %u blend %u format %u env %u alpha %u zwrite %u ztest %u equal %u clamp %u from %d to %d\n",
               (double)paths[i].tris / frames, (double)paths[i].pixels / frames, (double)paths[i].slow / frames, k & 15, k >> 4 & 15, k >> 8 & 15, k >> 12 & 15, k >> 16 & 15,
               k >> 20 & 1, k >> 21 & 1, k >> 22 & 1, k >> 23 & 1, paths[i].src, paths[i].dst);
        paths[i].tris = paths[i].pixels = paths[i].slow = 0;
    }
}
#endif

// Triangles behind what is drawn already: of 16 columns of a band the farthest depth, looked up again after a triangle
// wrote there. More than half of a level's triangles are hidden so, and their rows need not be made.
#define TILES ((SGL_MAX_W + 15) / 16)
typedef struct { uint16_t far_[TILES]; uint8_t old[TILES]; } tiles_t;

static bool hidden(tiles_t* tl, const band_t* band, int rows, const frame_t* f, const tri_t* t, const state_t* st) {
    const pos_t *a = &f->pos[st->first + t->v[0]], *b = &f->pos[st->first + t->v[1]], *c = &f->pos[st->first + t->v[2]];
    float lo = a->x < b->x ? a->x : b->x, hi = a->x < b->x ? b->x : a->x, iw = a->iw > b->iw ? a->iw : b->iw;
    if (c->x < lo) lo = c->x;
    if (c->x > hi) hi = c->x;
    if (c->iw > iw) iw = c->iw;
    int x0 = lo > (float)st->sx0 ? to_int(lo) : st->sx0, x1 = hi < (float)st->sx1 ? to_int(hi) + 1 : st->sx1;
    if (x0 >= x1) return false;
    x0 >>= 4, x1 = (x1 - 1) >> 4;
    if (st->ztest) {
        const int near = depth16(iw * st->zscale) + 2;  // rounding between the corners
        int       i = x0;
        for (; i <= x1; i++) {
            if (near < tl->far_[i]) continue;  // it was farther then, or as far
            if (tl->old[i]) {
                const int w = sgl_w - i * 16 < 16 ? sgl_w - i * 16 : 16;
                tl->far_[i] = w == 16 ? vec_least(band->depth + i * 16, sgl_w, rows) : farthest(band->depth + i * 16, sgl_w, w, rows);
                tl->old[i]  = 0;
            }
            if (near >= tl->far_[i]) break;
        }
        if (i > x1) return true;
    }
    if (st->zwrite) for (int i = x0; i <= x1; i++) tl->old[i] = 1;
    return false;
}

// Is anything of the band not drawn yet? The table is up to date after it, with the nearest depth where all is drawn.
static bool holes(tiles_t* tl, const band_t* band, int rows) {
    bool any = false;
    for (int i = 0; i * 16 < sgl_w; i++) {
        const int w = sgl_w - i * 16 < 16 ? sgl_w - i * 16 : 16;
        if (tl->old[i]) tl->far_[i] = w == 16 ? vec_least(band->depth + i * 16, sgl_w, rows) : farthest(band->depth + i * 16, sgl_w, w, rows);
        tl->old[i] = 0;
        if (tl->far_[i] == 0) any = true;
        else tl->far_[i] = 0xffff;
    }
    return any;
}

#define FLAT 4  // of 128
// Fog by distance over what is drawn. Most of a level indoors is too near for it: a column's farthest pixel tells.
static void fog_over(tiles_t* tl, const band_t* band, int y0, int rows, const state_t* st, const fog_t* f) {
    uint16_t k[12];
    vec_fog_k(k, f->colour);
    for (int i = st->sx0 >> 4; i * 16 < st->sx1; i++) {
        uint16_t *c = band->colour + i * 16, *z = band->depth + i * 16;
        const int w = sgl_w - i * 16 < 16 ? sgl_w - i * 16 : 16;
        if (tl->old[i]) tl->far_[i] = w == 16 ? vec_least(z, sgl_w, rows) : farthest(z, sgl_w, w, rows), tl->old[i] = 0;
        if (tl->far_[i] >> SGL_FOG_SHIFT) {  // 0: a hole, which tells nothing
            const int most = f->part[tl->far_[i] >> SGL_FOG_SHIFT];
            if (!most) continue;
            // Nearly the same everywhere, as thin fog is: no look at each pixel. What this is off by is less than a step of the picture's colours.
            const int least = w == 16 ? f->part[vec_most(z, sgl_w, rows) >> SGL_FOG_SHIFT] : 0;
            if (most - least <= FLAT) {
                uint16_t m[16] __attribute__((aligned(16)));
                if (most < 2) continue;
                for (int x = 0; x < 16; x++) m[x] = (uint16_t)((most + least + 1) >> 1);
                for (int y = 0; y < rows; y++, c += sgl_w) vec_fog(c, m, c, k, dither[(y0 + y) & 3], 1);
                continue;
            }
        }
        for (int y = 0; y < rows; y++, c += sgl_w, z += sgl_w) {
            uint16_t m[16] __attribute__((aligned(16)));
            uint32_t any = 0;
            for (int x = 0; x < w; x += 4) {
                const uint32_t a = f->part[z[x] >> SGL_FOG_SHIFT], b = f->part[z[x + 1] >> SGL_FOG_SHIFT];
                const uint32_t d = f->part[z[x + 2] >> SGL_FOG_SHIFT], e = f->part[z[x + 3] >> SGL_FOG_SHIFT];
                m[x] = (uint16_t)a, m[x + 1] = (uint16_t)b, m[x + 2] = (uint16_t)d, m[x + 3] = (uint16_t)e, any |= a | b | d | e;
            }
            if (any) vec_fog(c, m, c, k, dither[(y0 + y) & 3], w > 8);
        }
    }
}

// A film's picture, made smaller: each pixel from four, and the last bits as a pattern, for films are dark.
#define FILM_W 512
static void film(const band_t* b, int y0, int rows, const state_t* st) {
    const int       w = 1 << st->t0.lw, h = 1 << st->t0.lh, to_w = st->sx1 - st->sx0, to_h = st->sy1 - st->sy0;
    const uint32_t* const from = (const uint32_t*)st->t0.data;
    const uint32_t  step = ((uint32_t)w << 16) / to_w, M = 0xff00ff;
    uint32_t* const row = (uint32_t*)b->keep;  // nothing else is drawn with a film
    _Static_assert(SGL_BAND_ROWS * SGL_MAX_W * 2 >= (FILM_W + 1) * 4, "room for a row");
    if (w > FILM_W) return;
    for (int y = y0 > st->sy0 ? y0 : st->sy0; y < y0 + rows && y < st->sy1; y++) {
        int at = ((2 * (y - st->sy0) + 1) * h * 128) / to_h - 128;
        if (at < 0) at = 0;
        if (at > (h - 1) * 256 - 1) at = (h - 1) * 256 - 1;
        const uint32_t *p = from + (at >> 8) * w, *q = p + w;
        const uint32_t  down = (at & 255) >> 4, up = 16 - down;
        for (int i = 0; i < w; i++) {
            const uint32_t e = p[i], g = q[i];
            row[i] = (((e & M) * up + (g & M) * down) >> 4 & M) | (((e >> 8 & 255) * up + (g >> 8 & 255) * down) << 4 & 0xff00);
        }
        row[w] = row[w - 1];
        uint16_t*       c = b->colour + (y - y0) * sgl_w + st->sx0;
        const uint16_t* d = dither[y & 3];
        uint32_t        x = step > 65536 ? (step - 65536) / 2 : 0;
        for (int i = 0; i < to_w; i++, x += step) {
            const uint32_t k = x >> 16, right = x >> 12 & 15, left = 16 - right, e = row[k], f = row[k + 1];
            const uint32_t rb = (e & M) * left + (f & M) * right;  // 8 bits and 4 behind the point, each
            const uint32_t g = (e >> 8 & 255) * left + (f >> 8 & 255) * right;
            // 5 bits are left of red and blue, 6 of green: less than one step of these is added, and 255 stays the most
            const uint32_t o = d[i & 3], r = (rb & 0xffff) + o * 8, l = (rb >> 16) + o * 8, n = g + o * 4;
            c[i] = (uint16_t)(((r - (r >> 5)) << 4 & 0xf800) | ((n - (n >> 6)) >> 1 & 0x7e0) | (l - (l >> 5)) >> 7);
        }
    }
}

#ifdef SGL_CHECK  // on the PC: every band is drawn without hidden() too, which must not change a pixel
#include <stdio.h>
static bool     draw_all;
static uint32_t check_pictures, check_bad, check_pixels;
#else
enum { draw_all = 0 };
#endif

static uint32_t draw_band(const frame_t* f, int band, const band_t* out) {
    const int y0 = band * SGL_BAND_ROWS;
    const int y1 = y0 + SGL_BAND_ROWS < sgl_h ? y0 + SGL_BAND_ROWS : sgl_h;
    const size_t bytes = (size_t)(y1 - y0) * sgl_w * 2;
    uint32_t pixels = 0;
    if (f->load) {
        memcpy(out->colour, f->picture + y0 * sgl_w, bytes);
    } else {
        memset(out->colour, 0, bytes);
    }
    memset(out->depth, 0, bytes);
    tiles_t tiles;
    memset(&tiles, 0, sizeof tiles);
    tiles_t before;
    bool    behind = false;
    for (uint32_t i = f->first[band]; i < f->first[band + 1]; i++) {
        const tri_t*   t  = &f->tris[f->refs[i]];
        const state_t* st = &f->states[t->state];
        if (st->cmd == CMD_BEHIND) {
            // What is drawn has the nearest depth for now, and holes keep the farthest.
            before = tiles, behind = holes(&tiles, out, y1 - y0);
            if (behind) {
                memcpy(out->keep, out->depth, bytes);
                for (uint32_t k = 0; k < bytes / 2; k++) out->depth[k] = out->keep[k] ? 0xffff : 0;
            } else {
                tiles = before;
                while (i + 1 < f->first[band + 1] && f->states[f->tris[f->refs[i + 1]].state].cmd != CMD_FRONT) i++;
            }
            continue;
        }
        if (st->cmd == CMD_FRONT) {
            if (behind) memcpy(out->depth, out->keep, bytes), tiles = before, behind = false;
            continue;
        }
        if (st->cmd == CMD_FOG) {
            if (draw_all) memset(tiles.old, 1, sizeof tiles.old);  // nobody kept the table up to date
            fog_over(&tiles, out, y0, y1 - y0, st, &f->fogs[st->fog]);
            continue;
        }
        if (st->cmd == CMD_FILM) {
            film(out, y0, y1 - y0, st);
            continue;
        }
        if (st->cmd == CMD_CLEAR && behind) {  // only what shows
            if (st->clear_colour) for (uint32_t k = 0; k < bytes / 2; k++) if (!out->keep[k]) out->colour[k] = st->clear_value[(y0 + k / sgl_w) & 3][k % sgl_w & 3];
            continue;
        }
        if (st->cmd == CMD_CLEAR) {
            for (int y = y0 > st->sy0 ? y0 : st->sy0; y < y1 && y < st->sy1; y++) {
                uint16_t *c = out->colour + (y - y0) * sgl_w, *z = out->depth + (y - y0) * sgl_w;
                if (st->clear_depth) memset(z + st->sx0, 0, (st->sx1 - st->sx0) * 2);
                if (st->clear_colour) {
                    const uint16_t* const four = st->clear_value[y & 3];
                    int x = st->sx0;
                    for (; x < st->sx1 && x & 3; x++) c[x] = four[x & 3];
                    uint32_t two[2];
                    memcpy(two, four, sizeof two);
                    for (; x + 4 <= st->sx1; x += 4) ((uint32_t*)(c + x))[0] = two[0], ((uint32_t*)(c + x))[1] = two[1];
                    for (; x < st->sx1; x++) c[x] = four[x & 3];
                }
            }
            // Far again: far_ must go too, as hidden() asks it before it looks at old. Only a clear makes a depth farther.
            if (st->clear_depth) memset(&tiles, 0, sizeof tiles), memset(tiles.old, 1, sizeof tiles.old);
            continue;
        }
        if (!draw_all && hidden(&tiles, out, y1 - y0, f, t, st)) {
#ifdef SGL_PATHS
            sgl_hidden++;
#endif
            continue;
        }
        static uint32_t (*const draw[])(const frame_t*, const tri_t*, const state_t*, int, int, const band_t*) = {
            draw_any, draw_world, draw_model, draw_alpha, draw_add, draw_mist, draw_veil, draw_lamp};
        const uint32_t here = draw[st->kind](f, t, st, y0, y1, out);
        pixels += here;
#ifdef SGL_PATHS
        sgl_path(st, here);
#endif
    }
    memcpy(f->picture + y0 * sgl_w, out->colour, bytes);
    return pixels;
}

uint32_t sgl_draw_band(const frame_t* f, int band, const band_t* out) {
#ifdef SGL_CHECK  // for one thread
    static uint16_t was[SGL_BAND_ROWS * SGL_MAX_W], all[SGL_BAND_ROWS * SGL_MAX_W];
    static uint32_t here;
    uint16_t* const at = f->picture + band * SGL_BAND_ROWS * sgl_w;
    const int       n  = (sgl_h - band * SGL_BAND_ROWS < SGL_BAND_ROWS ? sgl_h - band * SGL_BAND_ROWS : SGL_BAND_ROWS) * sgl_w;
    memcpy(was, at, n * 2);
    draw_all = true, draw_band(f, band, out), draw_all = false;
    memcpy(all, at, n * 2), memcpy(at, was, n * 2);
    const uint32_t pixels = draw_band(f, band, out);
    if (band == 0) here = 0, check_pictures++;
    for (int i = 0; i < n; i++) here += at[i] != all[i];
    if ((band + 1) * SGL_BAND_ROWS >= sgl_h && here) {
        check_bad++, check_pixels += here;
        printf("SGL_CHECK picture %u: hidden() changed %u pixels (%u pictures so far)\n", check_pictures, here, check_bad);
    }
    return pixels;
#else
    return draw_band(f, band, out);
#endif
}
