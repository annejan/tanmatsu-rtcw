// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Textures in 4 bits a texel: blocks of 4x4 texels in 8 bytes, as the BC1 format has them but with four colours always: two
// colours in the texture's own 16-bit format (565 or 4444, so alpha is a colour like the others), then two bits a texel, the
// top left one lowest. 0 and 1 are the two colours, 2 and 3 lie between them, 2 nearer to 0.
//
// p4_pack() is for the converter on the PC and may be slow; p4_unpack() is what the badge does.

#include "pack4.h"
#include <math.h>
#include <string.h>

static uint16_t to16(const float* c, bool alpha) {
    int v[4];
    static const int top565[4] = {31, 63, 31, 0};
    for (int i = 0; i < 4; i++) {
        const int top = alpha ? 15 : top565[i];
        const int x = (int)(c[i] * (float)top / 255.f + .5f);
        v[i] = x < 0 ? 0 : x > top ? top : x;
    }
    return (uint16_t)(alpha ? v[0] << 12 | v[1] << 8 | v[2] << 4 | v[3] : v[0] << 11 | v[1] << 5 | v[2]);
}

// The four colours of a block, in the texture's format.
static void four(uint32_t a, uint32_t b, bool alpha, uint16_t* o) {
    o[0] = (uint16_t)a, o[1] = (uint16_t)b;
    if (alpha) {
        // Two colours of 8 bits apart in each half, a third at a time: x * 11 >> 5 is x / 3 for x up to 47.
        const uint32_t ah = a >> 4 & 0x0f0f, al = a & 0x0f0f, bh = b >> 4 & 0x0f0f, bl = b & 0x0f0f;
        for (int i = 0; i < 2; i++) {
            const uint32_t h = (i ? ah + 2 * bh : 2 * ah + bh) + 0x0101, l = (i ? al + 2 * bl : 2 * al + bl) + 0x0101;
            const uint32_t H = ((h & 0xff) * 11 >> 5) | ((h >> 8) * 11 >> 5) << 8, L = ((l & 0xff) * 11 >> 5) | ((l >> 8) * 11 >> 5) << 8;
            o[2 + i] = (uint16_t)(H << 4 | L);
        }
    } else {
        const uint32_t ar = a >> 11, ag = a >> 5 & 63, ab = a & 31, br = b >> 11, bg = b >> 5 & 63, bb = b & 31;
        o[2] = (uint16_t)(((2 * ar + br + 1) * 171 >> 9) << 11 | ((2 * ag + bg + 1) * 171 >> 9) << 5 | (2 * ab + bb + 1) * 171 >> 9);
        o[3] = (uint16_t)(((ar + 2 * br + 1) * 171 >> 9) << 11 | ((ag + 2 * bg + 1) * 171 >> 9) << 5 | (ab + 2 * bb + 1) * 171 >> 9);
    }
}

void p4_unpack(const uint8_t* in, int w, int h, bool alpha, uint16_t* out) {
    for (int y = 0; y < h; y += 4, out += 3 * w) {
        for (int x = 0; x < w; x += 4, in += 8, out += 4) {
            uint16_t c[4];
            const uint32_t both = *(const uint32_t*)in;
            uint32_t bits = *(const uint32_t*)(in + 4);
            four(both & 0xffff, both >> 16, alpha, c);
            uint16_t* o = out;
            for (int r = 0; r < 4; r++, bits >>= 8, o += w) {
                o[0] = c[bits & 3], o[1] = c[bits >> 2 & 3], o[2] = c[bits >> 4 & 3], o[3] = c[bits >> 6 & 3];
            }
        }
    }
}

static void from16(uint16_t t, bool alpha, float* c) {
    if (alpha) {
        for (int i = 0; i < 4; i++) c[i] = (float)((t >> (12 - 4 * i) & 15) * 17);
    } else {
        c[0] = (float)(t >> 11) * (255.f / 31), c[1] = (float)(t >> 5 & 63) * (255.f / 63), c[2] = (float)(t & 31) * (255.f / 31), c[3] = 0.f;
    }
}

// Green counts most for the eye. Alpha counts as much as all colours: it is the shape of a grate or a flame.
static const float weight[4] = {.55f, 1.f, .4f, 1.6f};

static float choose(const float (*px)[4], uint16_t a, uint16_t b, bool alpha, uint32_t* bits) {
    uint16_t c[4];
    float    f[4][4], sum = 0.f;
    four(a, b, alpha, c);
    for (int i = 0; i < 4; i++) from16(c[i], alpha, f[i]);
    *bits = 0;
    for (int i = 0; i < 16; i++) {
        float best = 1e30f;
        int   at = 0;
        for (int k = 0; k < 4; k++) {
            float e = 0.f;
            for (int j = 0; j < (alpha ? 4 : 3); j++) e += weight[j] * (px[i][j] - f[k][j]) * (px[i][j] - f[k][j]);
            if (e < best) best = e, at = k;
        }
        sum += best, *bits |= (uint32_t)at << (i * 2);
    }
    return sum;
}

static void block(const float (*px)[4], bool alpha, uint8_t* out) {
    const int n = alpha ? 4 : 3;
    float mean[4] = {0}, cov[4][4] = {{0}}, axis[4] = {1.f, 1.f, 1.f, 1.f};
    for (int i = 0; i < 16; i++) for (int j = 0; j < n; j++) mean[j] += px[i][j] / 16.f;
    for (int i = 0; i < 16; i++) for (int j = 0; j < n; j++) for (int k = 0; k < n; k++)
        cov[j][k] += (px[i][j] - mean[j]) * (px[i][k] - mean[k]) * weight[j] * weight[k];
    for (int r = 0; r < 12; r++) {
        float v[4] = {0}, m = 0.f;
        for (int j = 0; j < n; j++) for (int k = 0; k < n; k++) v[j] += cov[j][k] * axis[k];
        for (int j = 0; j < n; j++) m = fabsf(v[j]) > m ? fabsf(v[j]) : m;
        if (m < 1e-6f) break;
        for (int j = 0; j < n; j++) axis[j] = v[j] / m;
    }
    float lo = 1e30f, hi = -1e30f, len = 0.f;
    for (int j = 0; j < n; j++) len += axis[j] * axis[j];
    for (int i = 0; i < 16; i++) {
        float d = 0.f;
        for (int j = 0; j < n; j++) d += (px[i][j] - mean[j]) * axis[j];
        d /= len, lo = d < lo ? d : lo, hi = d > hi ? d : hi;
    }
    float e0[4] = {0}, e1[4] = {0};
    for (int j = 0; j < n; j++) e0[j] = mean[j] + axis[j] * lo, e1[j] = mean[j] + axis[j] * hi;
    uint16_t a = to16(e0, alpha), b = to16(e1, alpha);
    uint32_t bits;
    float    err = choose(px, a, b, alpha, &bits);
    // The two colours that fit the choice best, then the choice again.
    for (int round = 0; round < 4 && err > 0.f; round++) {
        static const float part[4] = {1.f, 0.f, 2.f / 3, 1.f / 3};
        float aa = 0.f, ab = 0.f, bb = 0.f, ax[4] = {0}, bx[4] = {0};
        for (int i = 0; i < 16; i++) {
            const float p = part[bits >> (i * 2) & 3], q = 1.f - p;
            aa += p * p, ab += p * q, bb += q * q;
            for (int j = 0; j < n; j++) ax[j] += p * px[i][j], bx[j] += q * px[i][j];
        }
        const float det = aa * bb - ab * ab;
        if (fabsf(det) < 1e-4f) break;
        for (int j = 0; j < n; j++) e0[j] = (ax[j] * bb - bx[j] * ab) / det, e1[j] = (bx[j] * aa - ax[j] * ab) / det;
        const uint16_t a2 = to16(e0, alpha), b2 = to16(e1, alpha);
        uint32_t    bits2;
        const float err2 = choose(px, a2, b2, alpha, &bits2);
        if (err2 >= err) break;
        err = err2, a = a2, b = b2, bits = bits2;
    }
    // One step up or down in one colour.
    static const int up565[3] = {1 << 11, 1 << 5, 1}, up4444[4] = {1 << 12, 1 << 8, 1 << 4, 1};
    static const uint16_t mask565[3] = {0xf800, 0x7e0, 0x1f}, mask4444[4] = {0xf000, 0xf00, 0xf0, 0xf};
    for (int j = 0; j < 2 * n && err > 0.f; j++) {
        const int      step = alpha ? up4444[j >> 1] : up565[j >> 1];
        const uint16_t mask = alpha ? mask4444[j >> 1] : mask565[j >> 1];
        for (int way = -1; way < 2; way += 2) {
            uint16_t a2 = a, b2 = b, *p = j & 1 ? &a2 : &b2;
            if ((*p & mask) == (way < 0 ? 0 : mask)) continue;
            *p = (uint16_t)(*p + way * step);
            uint32_t    bits2;
            const float err2 = choose(px, a2, b2, alpha, &bits2);
            if (err2 < err) err = err2, a = a2, b = b2, bits = bits2;
        }
    }
    memcpy(out, &a, 2), memcpy(out + 2, &b, 2), memcpy(out + 4, &bits, 4);
}

void p4_pack(const uint8_t* rgba, int w, int h, bool alpha, uint8_t* out) {
    for (int y = 0; y < h; y += 4) {
        for (int x = 0; x < w; x += 4, out += 8) {
            float px[16][4];
            for (int i = 0; i < 16; i++) {
                const uint8_t* s = rgba + ((size_t)(y + (i >> 2)) * w + x + (i & 3)) * 4;
                // As the unpacked textures have it, rounded down: near black stays black, or every dark glow would light the picture.
                const uint16_t t = alpha ? (uint16_t)((s[0] >> 4) << 12 | (s[1] >> 4) << 8 | (s[2] >> 4) << 4 | s[3] >> 4)
                                         : (uint16_t)((s[0] >> 3) << 11 | (s[1] >> 2) << 5 | s[2] >> 3);
                from16(t, alpha, px[i]);
            }
            block((const float (*)[4])px, alpha, out);
        }
    }
}
