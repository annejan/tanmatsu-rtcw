// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// In which part of the pictures each function runs, for the choice of what the badge runs from PSRAM: with a cache that
// every picture empties, a function that runs once a picture comes from flash once a picture. For a build with
// -finstrument-functions (tools/calls.sh). CALLS_OF="<first frame>,<last>,<file>".
#ifdef EF_CALLS
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NOT __attribute__((no_instrument_function))
static struct { uint32_t fn, frames, calls; int last; } calls[1 << 15];
static int from, to = -1, now;
static char file[200];

NOT void __cyg_profile_func_enter(void* fn, void* site) {
    (void)site;
    if (now < from || now > to) return;
    uint32_t h = (uint32_t)(uintptr_t)fn * 2654435761u >> 17;
    while (calls[h].fn && calls[h].fn != (uint32_t)(uintptr_t)fn) h = (h + 1) & 0x7fff;
    calls[h].fn = (uint32_t)(uintptr_t)fn, calls[h].calls++;
    if (calls[h].last != now) calls[h].last = now, calls[h].frames++;
}
NOT void __cyg_profile_func_exit(void* fn, void* site) { (void)fn, (void)site; }
NOT void calls_frame(int frame) {
    if (from == 0 && getenv("CALLS_OF")) sscanf(getenv("CALLS_OF"), "%d,%d,%199s", &from, &to, file);
    now = frame;
    if (frame != to && (frame < from || frame > to || frame % 100)) return;  // a run can end before the last
    FILE* f = fopen(file, "w");
    if (!f) return;
    for (int i = 0; i < 1 << 15; i++) {
        Dl_info d;
        if (!calls[i].fn || !dladdr((void*)(uintptr_t)calls[i].fn, &d)) continue;
        const uint32_t base = strstr(d.dli_fname, ".so") ? (uint32_t)(uintptr_t)d.dli_fbase : 0;
        fprintf(f, "%s %x %u %u %d\n", d.dli_fname, calls[i].fn - base, calls[i].frames, calls[i].calls, frame - from + 1);
    }
    fclose(f);
}
#endif
