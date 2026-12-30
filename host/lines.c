// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The badge's data caches, on the PC: which functions make lines come from PSRAM. For a build with
//   -fsanitize=kernel-address --param asan-instrumentation-with-call-threshold=0 (tools/lines.sh)
// in which the compiler calls a function for each access to memory. LINES="<first frame>,<last>,<file>".
// L1: 64 KB, 2 ways, 64 bytes. L2: 256 KB, 8 ways, 128 bytes. Code is not counted, nor is anything done by the C library but
// memset(), memcpy() and memmove(), which count for their caller.
#ifdef EF_LINES
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NOSAN __attribute__((no_sanitize("kernel-address"), noinline))
#define ALWAYS static inline __attribute__((always_inline, no_sanitize("kernel-address")))

static int      on, from, to = -1;
static char     file[200];
static uint32_t l1[512][2], l2[256][8];  // tags, the last used first
typedef struct { uint32_t pc, kind, accesses, l1, l2; } site_t;
static site_t sites[1 << 16];
static uint64_t total1[3], total2[3];
static int      only_part = -1;  // LINES_PART=<part of ef_part()>: the caches see all, but only this part is counted
extern int      part_now;       // ef_ticks.c
int             lines_phase;  // 0 a picture, 1 the server, 2 a tick of the game; kind has it in the bits above the third
int             lines_ticks;

ALWAYS site_t* site(uint32_t pc, uint32_t kind) {
    uint32_t h = (pc * 2654435761u + kind) >> 16;
    while (sites[h].pc && (sites[h].pc != pc || sites[h].kind != kind)) h = (h + 1) & 0xffff;
    sites[h].pc = pc, sites[h].kind = kind;
    return &sites[h];
}
ALWAYS void touch(uint32_t at, site_t* s) {
    uint32_t line = at >> 6, *w = l1[line & 511];
    line |= 0x80000000;
    if (w[0] == line) return;
    if (w[1] == line) { w[1] = w[0], w[0] = line; return; }
    w[1] = w[0], w[0] = line, s->l1++, total1[lines_phase]++;
    line = at >> 7, w = l2[line & 255], line |= 0x80000000;
    int i = 0;
    while (i < 7 && w[i] != line) i++;
    if (w[i] != line) s->l2++, total2[lines_phase]++;
    for (; i > 0; i--) w[i] = w[i - 1];
    w[0] = line;
}
NOSAN static void access_(uint32_t at, uint32_t size, uint32_t pc, uint32_t kind) {
    if (!on || !size) return;
    static site_t others;
    if (only_part >= 0 && part_now != only_part) {
        const uint64_t a1 = total1[lines_phase], a2 = total2[lines_phase];
        for (uint32_t a = at & ~63u; a < at + size; a += 64) touch(a, &others);
        total1[lines_phase] = a1, total2[lines_phase] = a2;
        return;
    }
    site_t* s = site(pc, kind | lines_phase << 3);
    s->accesses++;
    for (uint32_t a = at & ~63u; a < at + size; a += 64) touch(a, s);
}
#define PC ((uint32_t)(uintptr_t)__builtin_return_address(0))
#define ONE(n) \
    NOSAN void __asan_load##n##_noabort(uintptr_t a) { access_(a, n, PC, 0); } \
    NOSAN void __asan_store##n##_noabort(uintptr_t a) { access_(a, n, PC, 1); }
ONE(1) ONE(2) ONE(4) ONE(8) ONE(16)
NOSAN void __asan_loadN_noabort(uintptr_t a, size_t n) { access_(a, n, PC, 0); }
NOSAN void __asan_storeN_noabort(uintptr_t a, size_t n) { access_(a, n, PC, 1); }
NOSAN void __asan_handle_no_return(void) {}
NOSAN void __asan_before_dynamic_init(const void* m) { (void)m; }
NOSAN void __asan_after_dynamic_init(void) {}
#pragma GCC optimize("no-tree-loop-distribute-patterns")
NOSAN void* memset(void* d, int c, size_t n) {
    access_((uintptr_t)d, n, PC, 2);
    void* r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
NOSAN void* memcpy(void* d, const void* s, size_t n) {
    access_((uintptr_t)s, n, PC, 3), access_((uintptr_t)d, n, PC, 4);
    void* r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    return r;
}
NOSAN void* memmove(void* d, const void* s, size_t n) {
    access_((uintptr_t)s, n, PC, 3), access_((uintptr_t)d, n, PC, 4);
    void* r = d;
    if (d < s || (char*)d >= (char*)s + n) __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    else {
        d = (char*)d + n - 1, s = (const char*)s + n - 1;
        __asm__ volatile("std; rep movsb; cld" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    }
    return r;
}
NOSAN uint64_t lines_of_ticks(void) { return total2[2]; }
static int always;
NOSAN void lines_on(void) { on = always = 1; }
NOSAN static void lines_begin(void) {
    if (getenv("LINES_PART")) only_part = atoi(getenv("LINES_PART"));
    on = 1, lines_ticks = 0, memset(total1, 0, sizeof total1), memset(total2, 0, sizeof total2), memset(sites, 0, sizeof sites);
}
NOSAN static void lines_write(const char* name, int pictures) {
    on = always;
    FILE* f = fopen(name, "w");
    if (!f || !pictures) return;
    fprintf(f, "frames %d ticks %d", pictures, lines_ticks ? lines_ticks : 1);
    for (int i = 0; i < 3; i++) fprintf(f, " %llu %llu", (unsigned long long)total1[i], (unsigned long long)total2[i]);
    fprintf(f, "\n");
    for (int i = 0; i < 1 << 16; i++) {
        Dl_info d;
        if (sites[i].l1 && dladdr((void*)(uintptr_t)sites[i].pc, &d))
            fprintf(f, "%s %x %u %u %u %u\n", d.dli_fname, strstr(d.dli_fname, ".so") ? sites[i].pc - (uint32_t)(uintptr_t)d.dli_fbase : sites[i].pc,
                    sites[i].kind, sites[i].accesses, sites[i].l1, sites[i].l2);
    }
    fclose(f);
    printf("LINES written\n");
}
// LINES_MEASURE=<file>: for each part that a tour script measures, into <file>.<name>
NOSAN void lines_measure(const char* name, int pictures) {
    static char path[300];
    const char* e = getenv("LINES_MEASURE");
    if (!e) return;
    if (pictures >= 0) { lines_write(path, pictures); return; }
    snprintf(path, sizeof path, "%s.%s", e, strrchr(name, ' ') ? strrchr(name, ' ') + 1 : name);
    lines_begin();
}
NOSAN void lines_frame(int frame) {
    static int known;
    if (!known) {
        const char* e = getenv("LINES_OF");
        known = 1;
        if (e) sscanf(e, "%d,%d,%199s", &from, &to, file);
    }
    if (to < 0) return;
    if (frame == from) lines_begin();
    if (frame == to) lines_write(file, to - from);
}
#else
void lines_frame(int frame) { (void)frame; }
void lines_measure(const char* name, int pictures) { (void)name, (void)pictures; }
#endif
