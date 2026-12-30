// From tanmatsu-eliteforce, host/plat_host.c (99c8a7b).
// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PC's side of softgl, for tests: a second thread as the second core, and
// a hidden window, because the engine's input code wants one. With
// SGL_THREADS=1 all is drawn on one thread.
#ifndef NO_WINDOW  // host/badge
#include <SDL.h>
#endif
#include <malloc.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "softgl.h"

static sem_t kicked, done;
static uint16_t pictures[3][SGL_MAX_W * SGL_MAX_H];
static int at;
static int two = -1;

static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        sem_wait(&kicked);
        sgl_work(1);
    }
}
#ifndef NO_WINDOW
static SDL_Window *window;
void *q3_plat_window(void) {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) SDL_Init(SDL_INIT_VIDEO);
    if (!window) window = SDL_CreateWindow("softgl", 0, 0, SGL_MAX_W, SGL_MAX_H, SDL_WINDOW_HIDDEN);
    return window;
}
#endif
// As on the badge (plat_tanmatsu.c): the same alignment and the same sizes, or the PC's heap does not break up as the badge's does.
void *sgl_plat_alloc(size_t n) {
    n = (n + 127) & ~(size_t)127;
    void *p = memalign(128, n ? n : 128);
    return p ? memset(p, 0, n) : NULL;
}
void *sgl_plat_alloc_fast(size_t n) { return calloc(1, n + 32); }  // raster_vec.h reads whole vectors at the end of a row
void sgl_plat_free(void *p) { free(p); }
// STORE_KB=<n>: textures in 4 bits, with n KB for unpacked ones.
size_t sgl_plat_store_kb(void) { const char *e = getenv("STORE_KB"); return e ? (size_t)atoi(e) : 0; }
// SGL_TEX_KB=<n>: as if there were n KB for textures.
bool sgl_plat_low(int level) {
    const char *e = getenv("SGL_TEX_KB");
    return e && (int)(sgl_stats.tex_bytes / 1024) > atoi(e) - (level == 1 ? 2000 : 1000);
}
void sgl_plat_work(int work) { (void)work; }
void sgl_plat_log_work(uint32_t frames) { (void)frames; }
uint32_t sgl_plat_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000000LL + t.tv_nsec / 1000);
}
void sgl_plat_kick(void) {
    if (two < 0) {
        const char *t = getenv("SGL_THREADS");
        two = !t || atoi(t) > 1;
        sem_init(&kicked, 0, 0), sem_init(&done, 0, 0);
        pthread_t th;
        if (two) pthread_create(&th, NULL, worker, NULL);
    }
    if (two) sem_post(&kicked);
}
void sgl_plat_wait(void) { sem_wait(&done); }
void sgl_plat_done(void) { sem_post(&done); }
uint16_t *sgl_plat_picture(void) { return pictures[at = (at + 1) % 3]; }
static uint16_t *shown;
static void write_ppm(const char *name, const uint16_t *p) {
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", SGL_MAX_W, SGL_MAX_H);
    for (int i = 0; i < SGL_MAX_W * SGL_MAX_H; i++) {
        const unsigned char c[3] = {p[i] >> 8 & 0xf8, p[i] >> 3 & 0xfc, p[i] << 3 & 0xf8};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}
// For ef_tour.c
void ef_host_shot(const char *name) {
    char path[512];
    extern long ef_host_heard;
    if (ef_host_heard) printf("[shot] %s: %ld frames of sound were heard\n", name, ef_host_heard / 2);
    snprintf(path, sizeof path, "%s/%s.ppm", getenv("EF_SHOTS") ? getenv("EF_SHOTS") : ".", name);
    if (shown) write_ppm(path, shown);
    if (getenv("RT_SHOT_MS")) usleep(1000 * atoi(getenv("RT_SHOT_MS")));  // the badge's card takes so long
}
// SGL_DUMP=<prefix>: every 50th picture to <prefix>NNNNN.ppm; SGL_STATS=1: a line for it.
void sgl_plat_present(uint16_t *p) {
    static int n;
    static uint32_t most[5];
    shown = p;
    const uint32_t have[5] = {sgl_stats.tris, sgl_stats.verts, sgl_stats.states, sgl_stats.verts1, sgl_stats.refs};
    for (int i = 0; i < 5; i++) if (have[i] > most[i]) most[i] = have[i];
    const char *d = getenv("SGL_DUMP");
    const char *e = getenv("SGL_EVERY");
    const int every = e ? atoi(e) : 50;
    // By the engine's frames: a load draws more or fewer pictures as the PC is slower or faster.
    extern int ef_frame;
    const int before = n;
    n = ef_frame;
    if (n == before || n % every) return;
    if (getenv("SGL_STATS"))
        fprintf(stderr, "[sgl] %d: %u tris %u attrs %u states %u pixels %u dropped %u tex bytes %u failed; %u texels unpacked, %u without room, store in use %u\n", n, sgl_stats.tris,
                sgl_stats.verts, sgl_stats.states, sgl_stats.pixels, sgl_stats.dropped, sgl_stats.tex_bytes, sgl_stats.tex_failed, sgl_stats.unpacked, sgl_stats.no_room, sgl_stats.in_use);
    if (getenv("SGL_STATS")) fprintf(stderr, "[lists] most: tris %u verts %u states %u verts1 %u refs %u\n", most[0], most[1], most[2], most[3], most[4]);
    uint32_t by[3], no[3];
    sgl_tex_sizes(by, no);
    if (getenv("SGL_STATS")) fprintf(stderr, "[tex] packed %u in %u, with levels %u in %u, one level %u in %u\n", by[0], no[0], by[1], no[1], by[2], no[2]);
    if (!d) return;
    char name[512];
    snprintf(name, sizeof name, "%s%05d.ppm", d, n);
    write_ppm(name, p);
}
