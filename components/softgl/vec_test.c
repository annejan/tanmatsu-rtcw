// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Compares raster_vec.h's vector code with the same in C, on the badge: the light of lamps at each start, the rest only with
// SGL_VEC_TEST. That logs the number of pixels that differ, which must be 0.

#include <stdio.h>
#include "raster_vec.h"
#if SGL_PIE
// Always, before the first picture: vec_light_p() has instructions that no other code here uses. The badge compares it with C
// in 256 pieces; when they differ the picture stays right, and only the light is slower.
int sgl_vector_light, sgl_vector_fog;
void sgl_vec_light_test(void) {
    uint16_t t[16] __attribute__((aligned(16))), a[16] __attribute__((aligned(16))), b[16] __attribute__((aligned(16))), d[40];
    int32_t  ra[12] __attribute__((aligned(16))), rb[12], step[3];
    uint32_t seed = 1;
    int      bad = 0;
#define NEXT (seed = seed * 1103515245u + 12345u, seed >> 12)
    for (int run = 0; run < 256; run++) {
        for (int i = 0; i < 16; i++) t[i] = (uint16_t)(run & 1 ? NEXT : 0xffff);
        for (int i = 0; i < 40; i++) d[i] = (uint16_t)(run & 2 ? NEXT : 0xffff);
        for (int i = 0; i < 3; i++) {
            const int32_t from = run < 8 ? 0xffffff : (int32_t)(NEXT & 255) << 16, to = run < 8 ? 0xffffff : (int32_t)(NEXT & 255) << 16, dv = (to - from) / 15;
            for (int k = 0; k < 4; k++) ra[i * 4 + k] = rb[i * 4 + k] = from + 0x10000 + dv * k;
            step[i] = dv * 4;
        }
        const uint16_t* const at = d + run % 16;
        vec_light_p(a, t, at, ra, step, run & 4);
        vec_light_c(b, t, at, rb, step, run & 4);
        for (int i = 0; i < (run & 4 ? 16 : 8); i++) {
            if (a[i] != b[i] && !bad++) printf("softgl: the vector light differs in run %d at %d: %04x, C %04x\n", run, i, a[i], b[i]);
        }
    }
    sgl_vector_light = !bad;
    int wrong = 0;
    for (int run = 0; run < 256; run++) {  // and the fog
        uint16_t m[16] __attribute__((aligned(16))), dither[8] __attribute__((aligned(16))), k[12];
        for (int i = 0; i < 16; i++) m[i] = run < 4 ? (run & 1) * 128 : NEXT % 129;
        for (int i = 0; i < 8; i++) dither[i] = run < 8 ? (run & 4 ? 15 : 0) : NEXT & 15;
        for (int i = 0; i < 40; i++) d[i] = (uint16_t)(run & 2 ? NEXT : 0xffff);
        const int16_t colour[3] = {(int16_t)(run & 8 ? NEXT % 497 : 0), (int16_t)(run & 8 ? NEXT % 1009 : 1008), (int16_t)(NEXT % 497)};
        const uint16_t* const at = d + run % 16;
        for (int i = 0; i < 16; i++) t[i] = (uint16_t)NEXT;
        if (vec_most_p(t, 0, 1) != vec_most_c(t, 0, 1) && !wrong++) printf("softgl: the vector unit's greatest differs\n");
        vec_fog_k(k, colour);
        vec_fog_p(a, m, at, k, dither, run & 4);
        vec_fog_c(b, m, at, k, dither, run & 4);
        for (int i = 0; i < (run & 4 ? 16 : 8); i++) {
            if (a[i] != b[i] && !wrong++) printf("softgl: the vector fog differs in run %d at %d: %04x, C %04x\n", run, i, a[i], b[i]);
        }
    }
    sgl_vector_fog = !wrong;
#undef NEXT
    printf("softgl: vector light %s, fog %s\n", bad ? "off" : "on", wrong ? "off" : "on");
}
#endif

#ifdef SGL_VEC_TEST
#include "esp_cpu.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "softgl_int.h"

// Not esp_random(): that waits 14 us for each word.
static uint32_t seed = 2463534242u;
static uint32_t rnd(void) {
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return seed;
}
static void fill(uint16_t* p, int n) {
    for (int i = 0; i < n; i++) p[i] = (uint16_t)(rnd() >> 7);
}

void sgl_vec_test(void) {
    uint16_t t[16] __attribute__((aligned(16))), a[16] __attribute__((aligned(16))), b[16] __attribute__((aligned(16)));
    uint16_t d[40], k[12];
    int16_t  l[9];
    unsigned bad[3] = {0}, pixels[3] = {0}, cv[3] = {0}, cc[3] = {0};
    int      first[3] = {-1, -1, -1};
    uint16_t seen[3][4] = {0};
    for (int run = 0; run < 100000; run++) {
        const int two = run & 1, n = two ? 16 : 8, kind = run / 2 % 3;
        const uint16_t* at = d + (run >> 3 & 15);
        fill(t, 16), fill(d, 40);
        int c[4], e[4];
        for (int i = 0; i < 4; i++) c[i] = rnd() % 257, e[i] = rnd() % 257;
        if (run % 7 == 0) c[0] = c[1] = c[2] = c[3] = 256;
        for (int i = 0; i < 3; i++) l[i * 2] = c[i] * 64, l[i * 2 + 1] = (e[i] - c[i]) * 64 / (n - 1), l[6 + i] = l[i * 2 + 1] * 8;
        uint32_t s = esp_cpu_get_cycle_count();
        if (kind == 0) vec_lit(a, t, l, two);
        else if (kind == 1) vec_add_k(k, c[0], c[1], c[2]), vec_add(a, t, at, k, two);
        else vec_alpha_k(k, c[0], c[1], c[2], c[3]), vec_alpha(a, t, at, k, two);
        uint32_t m = esp_cpu_get_cycle_count();
        if (kind == 0) vec_lit_c(b, t, l, two);
        else if (kind == 1) vec_add_c(b, t, at, k, two);
        else vec_alpha_c(b, t, at, k, two);
        cv[kind] += m - s, cc[kind] += esp_cpu_get_cycle_count() - m;
        for (int i = 0; i < n; i++) {
            pixels[kind]++;
            if (a[i] != b[i] && !bad[kind]++) {
                first[kind] = i;
                seen[kind][0] = t[i], seen[kind][1] = at[i], seen[kind][2] = a[i], seen[kind][3] = b[i];
            }
        }
        if (run % 1000 == 0) vTaskDelay(1);
    }
    for (int i = 0; i < 3; i++) {
        ESP_LOGI("vectest", "%s: %u of %u pixels differ; cycles a pixel: vector %.1f, C %.1f; first at %d: texel %04x picture %04x vector %04x C %04x",
                 i == 0 ? "lit" : i == 1 ? "add" : "alpha", bad[i], pixels[i], (float)cv[i] / pixels[i], (float)cc[i] / pixels[i],
                 first[i], seen[i][0], seen[i][1], seen[i][2], seen[i][3]);
    }
}
#endif
