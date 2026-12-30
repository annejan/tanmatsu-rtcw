// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Eight pixels at a time with the ESP32-P4's vector instructions (PIE), and
// the same in C: the PC build draws with it, and sgl_vec_test() compares the
// two on the badge. All buffers have 16 pixels and are aligned to 16 bytes,
// but for d, the picture. two: pixels 8 to 15 as well.
//
// Light is 16384 for a colour as it is (VEC_ONE), a shift of 14 in the product.

#pragma once
#include <stdint.h>

#if defined(__riscv) && !defined(__XTENSA__)
#define SGL_PIE 1
#endif

#define VEC_ONE 16384

// 565 times a light that changes from pixel to pixel.
// l: r, dr, g, dg, b, db, then 8 dr, 8 dg, 8 db.
static inline void vec_lit_c(uint16_t* out, const uint16_t* t, const int16_t* l, int two) {
    for (int i = 0; i < (two ? 16 : 8); i++) {
        const uint32_t r = (uint16_t)(l[0] + i * l[1]), g = (uint16_t)(l[2] + i * l[3]), b = (uint16_t)(l[4] + i * l[5]);
        out[i] = (uint16_t)(((t[i] & 0xf800) * r >> 14 & 0xf800) | ((t[i] & 0x7e0) * g >> 14 & 0x7e0) | (t[i] & 31) * b >> 14);
    }
}

// 565 times one light, added to the picture. k: 0xf800, r, 0x7e0, g, 0x1f, b.
static inline void vec_add_c(uint16_t* out, const uint16_t* t, const uint16_t* d, const uint16_t* k, int two) {
    for (int i = 0; i < (two ? 16 : 8); i++) {
        uint32_t r = ((uint32_t)(t[i] & 0xf800) * k[1] >> 14) + (d[i] & 0xf800);
        uint32_t g = ((uint32_t)(t[i] & 0x7e0) * k[3] >> 14) + (d[i] & 0x7e0);
        uint32_t b = ((uint32_t)(t[i] & 31) * k[5] >> 14) + (d[i] & 31);
        out[i] = (uint16_t)(((r > 0xffff ? 0xffff : r) & 0xf800) | ((g > 0x7e0 ? 0x7e0 : g) & 0x7e0) | (b > 31 ? 31 : b));
    }
}

// 565 times a light that changes from pixel to pixel, times the picture, added to the picture: id Tech 3's light of lamps
// and shots. ramp: 65536 times the light plus one, of four pixels, for r, g and b; step: the change in four pixels. Changes ramp.
static inline void vec_light_c(uint16_t* out, const uint16_t* t, const uint16_t* d, int32_t* ramp, const int32_t* step, int two) {
    for (int i = 0; i < (two ? 16 : 8); i++) {
        const int32_t at = i >> 2, k = i & 3;
        const uint32_t r = (uint32_t)(ramp[k] + step[0] * at) >> 16, g = (uint32_t)(ramp[4 + k] + step[1] * at) >> 16;
        const uint32_t b = (uint32_t)(ramp[8 + k] + step[2] * at) >> 16;
        const uint32_t sr = ((t[i] >> 8 & 0xf8) * r >> 8) + 1, sg = ((t[i] >> 3 & 0xfc) * g >> 8) + 1, sb = ((t[i] << 3 & 0xf8) * b >> 8) + 1;
        uint32_t r5 = d[i] >> 11, g6 = d[i] >> 5 & 63, b5 = d[i] & 31;
        r5 += r5 * sr >> 8, g6 += g6 * sg >> 8, b5 += b5 * sb >> 8;
        out[i] = (uint16_t)((r5 > 31 ? 31 : r5) << 11 | (g6 > 63 ? 63 : g6) << 5 | (b5 > 31 ? 31 : b5));
    }
}

// The least of 16 numbers in each of some rows. z and the rows are aligned to 16 bytes.
static inline uint16_t vec_least_c(const uint16_t* z, int pitch, int rows) {
    uint16_t m = 0xffff;
    for (int y = 0; y < rows; y++, z += pitch) {
        for (int x = 0; x < 16; x++) if (z[x] < m) m = z[x];
    }
    return m;
}

// And the greatest.
static inline uint16_t vec_most_c(const uint16_t* z, int pitch, int rows) {
    uint16_t m = 0;
    for (int y = 0; y < rows; y++, z += pitch) {
        for (int x = 0; x < 16; x++) if (z[x] > m) m = z[x];
    }
    return m;
}

// 4444 times one light over the picture. k: see vec_alpha_k().
static inline void vec_alpha_c(uint16_t* out, const uint16_t* t, const uint16_t* d, const uint16_t* k, int two) {
    for (int i = 0; i < (two ? 16 : 8); i++) {
        const int qr = (uint32_t)(t[i] & 0xf000) * k[1] >> 14, qg = (uint32_t)(t[i] & 0xf00) * k[3] >> 14;
        const int qb = (uint32_t)(t[i] & 0xf0) * k[5] >> 14, m = (uint32_t)(t[i] & 15) * k[7] >> 14;
        const int dr = d[i] & 0xf800, dg = d[i] & 0x7e0, db = d[i] & 31;
        const int r = (dr * (32 - m) >> 5) + (qr * m >> 5), g = dg + ((qg - dg) * m >> 5), b = db + ((qb - db) * m >> 5);
        out[i] = (uint16_t)((r & 0xf800) | (g & 0x7e0) | b);
    }
}

// The constants for a light of 0..256 a colour.
static inline void vec_add_k(uint16_t k[6], int r, int g, int b) {
    k[0] = 0xf800, k[1] = (uint16_t)(r * 64), k[2] = 0x7e0, k[3] = (uint16_t)(g * 64), k[4] = 0x1f, k[5] = (uint16_t)(b * 64);
}
static inline void vec_alpha_k(uint16_t k[12], int r, int g, int b, int a) {
    // 15 becomes 31.99 or 63.99 in its place, and 32 for alpha.
    k[0] = 0xf000, k[1] = (uint16_t)(r * 17476 >> 8), k[2] = 0x0f00, k[3] = (uint16_t)(g * 8734 >> 8);
    k[4] = 0x00f0, k[5] = (uint16_t)(b * 2184 >> 8), k[6] = 0x000f, k[7] = (uint16_t)((a * 34953 + 255) >> 8);
    k[8] = 0x1f, k[9] = 0x7e0, k[10] = 32, k[11] = 0xf800;
}

// Fog over the picture: m of 128 parts of the colour f, for each pixel. dither: 0 to 15 for each, as five bits show steps. Colours are
// in sixteenths of a step here. k: see vec_fog_k().
static inline void vec_fog_c(uint16_t* out, const uint16_t* m, const uint16_t* d, const uint16_t* k, const uint16_t* dither, int two) {
    for (int i = 0; i < (two ? 16 : 8); i++) {
        const int r = (d[i] & 0xf800) >> 7, g = (d[i] & 0x7e0) >> 1, b = (d[i] & 31) << 4, q = dither[i & 7];
        const int r1 = r + (((int16_t)k[2] - r) * m[i] >> 7) + q, g1 = g + (((int16_t)k[6] - g) * m[i] >> 7) + q, b1 = b + (((int16_t)k[10] - b) * m[i] >> 7) + q;
        out[i] = (uint16_t)((r1 << 7 & 0xf800) | (g1 << 1 & 0x7e0) | b1 >> 4);
    }
}
static inline void vec_fog_k(uint16_t k[12], const int16_t colour[3]) {
    k[0] = 0xf800, k[1] = 1, k[2] = (uint16_t)colour[0], k[3] = 16384, k[4] = 0x7e0, k[5] = 64, k[6] = (uint16_t)colour[1], k[7] = 256;
    k[8] = 0x1f, k[9] = 2048, k[10] = (uint16_t)colour[2], k[11] = 8;
}

#if SGL_PIE
// q0 to q7 belong to no compiler: each function is one block of assembly. The
// instructions take addresses in x8 to x15 only: constraint "cr".

static inline __attribute__((always_inline)) void vec_lit_p(uint16_t* out, const uint16_t* t, const int16_t* l, int two) {
    static const uint16_t table[11] __attribute__((aligned(16))) = {0, 1, 2, 3, 4, 5, 6, 7, 0xf800, 0x7e0, 0x1f};
    const uint16_t* m = table;
    int sar = 0;
#define LIT8                                                                                    \
    "esp.vld.128.ip q0, %[t], 16\n"                                                             \
    "esp.vldbc.16.ip q7, %[m], 2\n esp.andq q4, q0, q7\n esp.vmul.u16 q4, q4, q1\n esp.andq q4, q4, q7\n" \
    "esp.vldbc.16.ip q7, %[m], 2\n esp.andq q5, q0, q7\n esp.vmul.u16 q5, q5, q2\n esp.andq q5, q5, q7\n" \
    "esp.vldbc.16.ip q7, %[m], -4\n esp.andq q6, q0, q7\n esp.vmul.u16 q6, q6, q3\n"              \
    "esp.orq q4, q4, q5\n esp.orq q4, q4, q6\n esp.vst.128.ip q4, %[out], 16\n"
    __asm__ volatile(
        "esp.movx.w.sar %[sar]\n"
        "esp.vld.128.ip q7, %[m], 16\n"
        "esp.vldbc.16.ip q1, %[l], 2\n esp.vldbc.16.ip q4, %[l], 2\n"
        "esp.vldbc.16.ip q2, %[l], 2\n esp.vldbc.16.ip q5, %[l], 2\n"
        "esp.vldbc.16.ip q3, %[l], 2\n esp.vldbc.16.ip q6, %[l], 2\n"
        "esp.vmul.s16 q4, q4, q7\n esp.vmul.s16 q5, q5, q7\n esp.vmul.s16 q6, q6, q7\n"
        "esp.vadd.s16 q1, q1, q4\n esp.vadd.s16 q2, q2, q5\n esp.vadd.s16 q3, q3, q6\n"
        "li %[sar], 14\n esp.movx.w.sar %[sar]\n"
        LIT8
        "beqz %[two], 1f\n"
        "esp.vldbc.16.ip q4, %[l], 2\n esp.vldbc.16.ip q5, %[l], 2\n esp.vldbc.16.ip q6, %[l], 2\n"
        "esp.vadd.s16 q1, q1, q4\n esp.vadd.s16 q2, q2, q5\n esp.vadd.s16 q3, q3, q6\n"
        LIT8
        "1:\n"
        : [out] "+cr"(out), [t] "+cr"(t), [l] "+cr"(l), [m] "+cr"(m), [sar] "+cr"(sar)
        : [two] "r"(two) : "memory");
#undef LIT8
}

static inline __attribute__((always_inline)) void vec_add_p(uint16_t* out, const uint16_t* t, const uint16_t* d, const uint16_t* k, int two) {
#define ADD8                                                                                    \
    "esp.vld.128.ip q0, %[t], 16\n"                                                             \
    "esp.ld.128.usar.ip q5, %[d], 16\n esp.vld.128.ip q6, %[d], 0\n esp.src.q q1, q5, q6\n"        \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.vldbc.16.ip q6, %[k], 2\n"                                \
    "esp.andq q2, q0, q7\n esp.vmul.u16 q2, q2, q6\n esp.andq q3, q1, q7\n esp.vadd.u16 q2, q2, q3\n esp.andq q2, q2, q7\n" \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.vldbc.16.ip q6, %[k], 2\n"                                \
    "esp.andq q4, q0, q7\n esp.vmul.u16 q4, q4, q6\n esp.andq q3, q1, q7\n esp.vadd.u16 q4, q4, q3\n esp.vmin.u16 q4, q4, q7\n" \
    "esp.andq q4, q4, q7\n esp.orq q2, q2, q4\n"                                                 \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.vldbc.16.ip q6, %[k], -10\n"                              \
    "esp.andq q4, q0, q7\n esp.vmul.u16 q4, q4, q6\n esp.andq q3, q1, q7\n esp.vadd.u16 q4, q4, q3\n esp.vmin.u16 q4, q4, q7\n" \
    "esp.orq q2, q2, q4\n esp.vst.128.ip q2, %[out], 16\n"
    __asm__ volatile(
        "esp.movx.w.sar %[sar]\n"
        ADD8 "beqz %[two], 1f\n" ADD8 "1:\n"
        : [out] "+cr"(out), [t] "+cr"(t), [d] "+cr"(d), [k] "+cr"(k) : [sar] "cr"(14), [two] "r"(two) : "memory");
#undef ADD8
}

static inline __attribute__((always_inline)) void vec_alpha_p(uint16_t* out, const uint16_t* t, const uint16_t* d, const uint16_t* k, int two) {
#define Q8(q) "esp.vldbc.16.ip q7, %[k], 2\n esp.andq " q ", q0, q7\n esp.vldbc.16.ip q7, %[k], 2\n esp.vmul.u16 " q ", " q ", q7\n"
#define ALPHA8                                                                                  \
    "esp.movx.w.sar %[s14]\n esp.vld.128.ip q0, %[t], 16\n"                                      \
    Q8("q1") Q8("q2") Q8("q3") Q8("q4")                                                         \
    "esp.movx.w.sar %[s5]\n"                                                                    \
    "esp.ld.128.usar.ip q5, %[d], 16\n esp.vld.128.ip q6, %[d], 0\n esp.src.q q0, q5, q6\n"        \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.andq q5, q0, q7\n"                                        \
    "esp.vsub.s16 q3, q3, q5\n esp.vmul.s16 q3, q3, q4\n esp.vadd.s16 q3, q3, q5\n"               \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.andq q5, q0, q7\n"                                        \
    "esp.vsub.s16 q2, q2, q5\n esp.vmul.s16 q2, q2, q4\n esp.vadd.s16 q2, q2, q5\n esp.andq q2, q2, q7\n esp.orq q3, q3, q2\n" \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.vsub.s16 q5, q7, q4\n"                                    \
    "esp.vldbc.16.ip q7, %[k], -22\n esp.andq q0, q0, q7\n"                                      \
    "esp.vmul.u16 q0, q0, q5\n esp.vmul.u16 q1, q1, q4\n esp.vadd.u16 q0, q0, q1\n esp.andq q0, q0, q7\n esp.orq q3, q3, q0\n" \
    "esp.vst.128.ip q3, %[out], 16\n"
    __asm__ volatile(
        ALPHA8 "beqz %[two], 1f\n" ALPHA8 "1:\n"
        : [out] "+cr"(out), [t] "+cr"(t), [d] "+cr"(d), [k] "+cr"(k) : [s14] "cr"(14), [s5] "cr"(5), [two] "r"(two) : "memory");
#undef ALPHA8
#undef Q8
}
static inline __attribute__((always_inline)) void vec_light_p(uint16_t* out, const uint16_t* t, const uint16_t* d, int32_t* ramp, const int32_t* step, int two) {
    static const uint16_t table[8] __attribute__((aligned(16))) = {0xf800, 1, 0x7e0, 32, 1, 0x1f, 2048, 1};
    const uint16_t* k = table;
// The light of eight pixels: qb gets the high halves of ramp and of what follows. Changes q6 and q7.
#define RAMP(qa, qb)                                                                            \
    "esp.vld.128.ip " qa ", %[ramp], 0\n esp.vldbc.32.ip q7, %[step], 4\n esp.vadd.s32 " qb ", " qa ", q7\n" \
    "esp.vadd.s32 q6, " qb ", q7\n esp.vst.128.ip q6, %[ramp], 16\n esp.vunzip.16 " qa ", " qb "\n"
#define LIGHT8                                                                                  \
    "esp.vld.128.ip q0, %[t], 16\n"                                                             \
    "esp.ld.128.usar.ip q5, %[d], 16\n esp.vld.128.ip q6, %[d], 0\n esp.src.q q1, q5, q6\n"        \
    RAMP("q2", "q3")                                                                            \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.vldbc.16.ip q6, %[k], 2\n"                                \
    "esp.andq q4, q0, q7\n esp.vmul.u16 q4, q4, q3\n esp.vmul.u16 q4, q4, q6\n esp.vadd.u16 q4, q4, q6\n" \
    "esp.andq q5, q1, q7\n esp.vmul.u16 q4, q5, q4\n esp.vadd.u16 q4, q4, q5\n esp.andq q2, q4, q7\n" \
    RAMP("q3", "q4")                                                                            \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.andq q3, q0, q7\n esp.vmul.u16 q3, q3, q4\n"               \
    "esp.vldbc.16.ip q6, %[k], 2\n esp.vmul.u16 q3, q3, q6\n esp.vldbc.16.ip q6, %[k], 2\n esp.vadd.u16 q3, q3, q6\n" \
    "esp.andq q5, q1, q7\n esp.vmul.u16 q3, q5, q3\n esp.vadd.u16 q3, q3, q5\n esp.vmin.u16 q3, q3, q7\n esp.andq q3, q3, q7\n esp.orq q2, q2, q3\n" \
    RAMP("q3", "q4")                                                                            \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.andq q3, q0, q7\n"                                       \
    "esp.vldbc.16.ip q6, %[k], 2\n esp.vmul.u16 q3, q3, q6\n esp.vmul.u16 q3, q3, q4\n esp.vldbc.16.ip q6, %[k], -14\n esp.vadd.u16 q3, q3, q6\n" \
    "esp.andq q5, q1, q7\n esp.vmul.u16 q3, q5, q3\n esp.vadd.u16 q3, q3, q5\n esp.vmin.u16 q3, q3, q7\n esp.orq q2, q2, q3\n" \
    "esp.vst.128.ip q2, %[out], 16\n"
    __asm__ volatile(
        "esp.movx.w.sar %[sar]\n"
        LIGHT8 "beqz %[two], 1f\n addi %[ramp], %[ramp], -48\n addi %[step], %[step], -12\n" LIGHT8 "1:\n"
        : [out] "+cr"(out), [t] "+cr"(t), [d] "+cr"(d), [ramp] "+cr"(ramp), [step] "+cr"(step), [k] "+cr"(k)
        : [sar] "cr"(8), [two] "r"(two) : "memory");
#undef LIGHT8
#undef RAMP
}
static inline __attribute__((always_inline)) void vec_fog_p(uint16_t* out, const uint16_t* m, const uint16_t* d, const uint16_t* k, const uint16_t* dither, int two) {
#define ONE(last)                                                                                \
    "esp.vldbc.16.ip q7, %[k], 2\n esp.andq q4, q0, q7\n esp.vldbc.16.ip q6, %[k], 2\n esp.vmul.u16 q4, q4, q6\n" \
    "esp.vldbc.16.ip q6, %[k], 2\n esp.vsub.s16 q5, q6, q4\n esp.vmul.s16 q5, q5, q1\n esp.vadd.s16 q4, q4, q5\n esp.vadd.s16 q4, q4, q2\n" \
    "esp.vldbc.16.ip q6, %[k], " last "\n esp.vmul.u16 q4, q4, q6\n esp.andq q4, q4, q7\n"
#define FOG8                                                                                     \
    "esp.vld.128.ip q1, %[m], 16\n"                                                             \
    "esp.ld.128.usar.ip q5, %[d], 16\n esp.vld.128.ip q6, %[d], 0\n esp.src.q q0, q5, q6\n"        \
    ONE("2") "esp.orq q3, q4, q4\n" ONE("2") "esp.orq q3, q3, q4\n" ONE("-22") "esp.orq q3, q3, q4\n" \
    "esp.vst.128.ip q3, %[out], 16\n"
    __asm__ volatile(
        "esp.movx.w.sar %[sar]\n esp.vld.128.ip q2, %[dither], 0\n"
        FOG8 "beqz %[two], 1f\n" FOG8 "1:\n"
        : [out] "+cr"(out), [m] "+cr"(m), [d] "+cr"(d), [k] "+cr"(k), [dither] "+cr"(dither) : [sar] "cr"(7), [two] "r"(two) : "memory");
#undef FOG8
#undef ONE
}
static inline __attribute__((always_inline)) uint16_t vec_least_p(const uint16_t* z, int pitch, int rows) {
    uint16_t  m[8] __attribute__((aligned(16)));
    uint16_t* at = m;
    __asm__ volatile(
        "esp.vld.128.ip q0, %[z], 16\n esp.vld.128.ip q1, %[z], 0\n"
        "j 2f\n"
        "1: esp.vld.128.ip q2, %[z], 16\n esp.vld.128.ip q3, %[z], 0\n"
        "esp.vmin.u16 q0, q0, q2\n esp.vmin.u16 q1, q1, q3\n"
        "2: add %[z], %[z], %[step]\n addi %[rows], %[rows], -1\n bnez %[rows], 1b\n"
        "esp.vmin.u16 q0, q0, q1\n esp.vst.128.ip q0, %[at], 0\n"
        : [z] "+cr"(z), [at] "+cr"(at), [rows] "+r"(rows) : [step] "r"(pitch * 2 - 16) : "memory");
    uint16_t least = m[0];
    for (int i = 1; i < 8; i++) if (m[i] < least) least = m[i];
    return least;
}
static inline __attribute__((always_inline)) uint16_t vec_most_p(const uint16_t* z, int pitch, int rows) {
    uint16_t  m[8] __attribute__((aligned(16)));
    uint16_t* at = m;
    __asm__ volatile(
        "esp.vld.128.ip q0, %[z], 16\n esp.vld.128.ip q1, %[z], 0\n"
        "j 2f\n"
        "1: esp.vld.128.ip q2, %[z], 16\n esp.vld.128.ip q3, %[z], 0\n"
        "esp.vmax.u16 q0, q0, q2\n esp.vmax.u16 q1, q1, q3\n"
        "2: add %[z], %[z], %[step]\n addi %[rows], %[rows], -1\n bnez %[rows], 1b\n"
        "esp.vmax.u16 q0, q0, q1\n esp.vst.128.ip q0, %[at], 0\n"
        : [z] "+cr"(z), [at] "+cr"(at), [rows] "+r"(rows) : [step] "r"(pitch * 2 - 16) : "memory");
    uint16_t most = m[0];
    for (int i = 1; i < 8; i++) if (m[i] > most) most = m[i];
    return most;
}
#define vec_least vec_least_p
#define vec_lit   vec_lit_p
#define vec_add   vec_add_p
#define vec_alpha vec_alpha_p
#else
#define vec_least vec_least_c
#define vec_lit   vec_lit_c
#define vec_add   vec_add_c
#define vec_alpha vec_alpha_c
#endif

#if SGL_PIE
extern int sgl_vector_light, sgl_vector_fog;  // vec_test.c: the badge gives the same as C
static inline __attribute__((always_inline)) void vec_light(uint16_t* out, const uint16_t* t, const uint16_t* d, int32_t* ramp, const int32_t* step, int two) {
    if (sgl_vector_light) vec_light_p(out, t, d, ramp, step, two);
    else vec_light_c(out, t, d, ramp, step, two);
}
static inline __attribute__((always_inline)) void vec_fog(uint16_t* out, const uint16_t* m, const uint16_t* d, const uint16_t* k, const uint16_t* dither, int two) {
    if (sgl_vector_fog) vec_fog_p(out, m, d, k, dither, two);
    else vec_fog_c(out, m, d, k, dither, two);
}
static inline __attribute__((always_inline)) uint16_t vec_most(const uint16_t* z, int pitch, int rows) {
    return sgl_vector_fog ? vec_most_p(z, pitch, rows) : vec_most_c(z, pitch, rows);
}
#else
#define vec_light vec_light_c
#define vec_most  vec_most_c
#define vec_fog   vec_fog_c
#endif
