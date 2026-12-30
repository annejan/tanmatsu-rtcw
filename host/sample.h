// From tanmatsu-eliteforce, host/sample.h (99c8a7b).
// CG="<first frame>,<last>[,<file>]": instructions (user) of these frames by the processor's counter, and where they are:
// the counter interrupts every 100,003 instructions and the address goes to the file (tools/price.py).
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/perf_event.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include "softgl.h"
static uint32_t game_from, game_to;  // the text of cgame
static int count_fd = -1, getenv_callers;  // CALLERS=1: the C library's work goes to the function that called it
static uint32_t hits[400000]; static volatile int num_hits;
static int only_part = -1, by_cgame;
extern int part_now;
static void on_hit(int s, siginfo_t *i, void *c) {
    if (only_part >= 0 && part_now != only_part) { ioctl(count_fd, PERF_EVENT_IOC_REFRESH, 1); return; }
    const greg_t *g = ((ucontext_t *)c)->uc_mcontext.gregs;
    uint32_t at = g[14];
    if (at >> 28 && getenv_callers) {  // the C library: who called it, by the first address of the program on the stack
        extern char __executable_start[], etext[];
        const uint32_t *sp = (const uint32_t *)g[7];
        for (int i = 0; i < 40; i++) if ((sp[i] > (uint32_t)__executable_start && sp[i] < (uint32_t)etext) || (sp[i] > game_from && sp[i] < game_to)) { at = sp[i]; break; }
    }
    // CG_BY=<n>: not the function itself, but the n-th of cgame (CG_LIB=qagame: of the game) that asked for it, by the chain of frame pointers
    if (by_cgame && !(at > game_from && at < game_to && by_cgame == 1)) {
        const uint32_t *bp = (const uint32_t *)g[6]; int left = by_cgame - (at > game_from && at < game_to);
        for (int i = 0; i < 40 && (uint32_t)bp > (uint32_t)g[7] && (uint32_t)bp < (uint32_t)g[7] + 200000 && !((uint32_t)bp & 3); i++, bp = (const uint32_t *)bp[0])
            if (bp[1] > game_from && bp[1] < game_to && (at = bp[1], --left <= 0)) break;
    }
    if (num_hits < 400000) hits[num_hits++] = at;
    ioctl(count_fd, PERF_EVENT_IOC_REFRESH, 1);
}
static uint64_t count_now(void) { uint64_t v = 0; if (read(count_fd, &v, 8) != 8) v = 0; return v; }
static void sample_frame(int frame) {
    static int from = -1, to; static char file[200]; static uint64_t start, last, most; static double tris, pix, verts, states;
    if (from < 0) { const char *e = getenv("CG"); from = 0; if (e) sscanf(e, "%d,%d,%199s", &from, &to, file); }
    if (!to || frame < from) return;
    if (frame == from) {
        struct perf_event_attr a; memset(&a, 0, sizeof a);
        a.size = sizeof a, a.type = PERF_TYPE_HARDWARE, a.config = PERF_COUNT_HW_INSTRUCTIONS, a.exclude_kernel = a.exclude_hv = 1;
        a.sample_period = 100003, a.wakeup_events = 1, a.disabled = 1;
        getenv_callers = getenv("CALLERS") != NULL;
        count_fd = syscall(336, &a, 0, -1, -1, 0);
        if (count_fd < 0) { perror("perf_event_open"); _exit(5); }
        struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_hit, sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGIO, &sa, 0);
        fcntl(count_fd, F_SETFL, O_ASYNC); fcntl(count_fd, 10, 0); fcntl(count_fd, F_SETOWN, getpid());
        ioctl(count_fd, PERF_EVENT_IOC_REFRESH, 1);
        start = last = count_now(); return;
    }
    const uint64_t t = count_now();
    if (t - last > most) most = t - last;
    last = t; tris += sgl_stats.tris, pix += sgl_stats.pixels, verts += sgl_stats.verts, states += sgl_stats.states;
    if (frame < to) return;
    ioctl(count_fd, PERF_EVENT_IOC_DISABLE, 0);
    const int n = to - from;
    printf("[count] %d frames, %.2f M instructions a frame, most %.2f, %.0f triangles %.0f vertices %.0f states %.0f pixels, %d samples\n", n, (t - start) / 1e6 / n, most / 1e6, tris / n, verts / n, states / n, pix / n, num_hits);
    FILE *f = fopen(file, "w");
    if (f) {
        fprintf(f, "frames %d %f\n", n, (t - start) / 1e6 / n);
        FILE *m = fopen("/proc/self/maps", "r"); char l[600];
        while (m && fgets(l, sizeof l, m)) if (strstr(l, "/")) fprintf(f, "map %s", l);
        for (int k = 0; k < num_hits; k++) fprintf(f, "%x\n", hits[k]);
        fclose(f);
    }
    fflush(stdout); _exit(0);
}

// CG_MEASURE=<file>[,<part of enum EF_OTHER...>]: the same for each part that a script measures ("measure x" to "stop"), into <file>.<x>; the run goes on.
void lines_measure(const char *name, int pictures);  // lines.c
void ef_host_sample(const char *name, int pictures) {
    static uint64_t start; static char file[300], now[100];
    lines_measure(name, pictures);
    const char *e = getenv("CG_MEASURE");
    if (!e) return;
    if (count_fd < 0) {
        snprintf(file, sizeof file, "%s", e);
        char *c = strchr(file, ','); if (c) only_part = atoi(c + 1), *c = 0;
        struct perf_event_attr a; memset(&a, 0, sizeof a);
        a.size = sizeof a, a.type = PERF_TYPE_HARDWARE, a.config = PERF_COUNT_HW_INSTRUCTIONS, a.exclude_kernel = a.exclude_hv = 1;
        a.sample_period = 50021, a.wakeup_events = 1, a.disabled = 1;
        count_fd = syscall(336, &a, 0, -1, -1, 0);
        if (count_fd < 0) { perror("perf_event_open"); _exit(5); }
        struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_hit, sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGIO, &sa, 0);
        fcntl(count_fd, F_SETFL, O_ASYNC); fcntl(count_fd, 10, 0); fcntl(count_fd, F_SETOWN, getpid());
    }
    if (pictures < 0) {
        char l[600]; FILE *m = fopen("/proc/self/maps", "r");
        const char *lib = getenv("CG_LIB") ? getenv("CG_LIB") : "cgame";
        while (m && fgets(l, sizeof l, m)) if (strstr(l, lib) && strstr(l, "r-xp")) sscanf(l, "%x-%x", &game_from, &game_to);
        if (m) fclose(m);
        by_cgame = getenv("CG_BY") ? atoi(getenv("CG_BY")) : 0;
        snprintf(now, sizeof now, "%s", name);
        num_hits = 0, start = count_now(), ioctl(count_fd, PERF_EVENT_IOC_REFRESH, 1);
        return;
    }
    ioctl(count_fd, PERF_EVENT_IOC_DISABLE, 0);
    char path[420], l[600]; snprintf(path, sizeof path, "%s.%s", file, strrchr(now, ' ') ? strrchr(now, ' ') + 1 : now);
    FILE *f = fopen(path, "w"), *m = fopen("/proc/self/maps", "r");
    if (!f || !pictures) return;
    // with one part only, the total is that of its samples
    fprintf(f, "frames %d %f\n", pictures, only_part >= 0 ? num_hits * 50021. / 1e6 / pictures : (count_now() - start) / 1e6 / pictures);
    while (m && fgets(l, sizeof l, m)) if (strstr(l, "/")) fprintf(f, "map %s", l);
    for (int k = 0; k < num_hits; k++) fprintf(f, "%x\n", hits[k]);
    fclose(f), fclose(m);
}
