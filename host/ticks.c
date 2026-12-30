// RT_TICKS=<file>: a line for each tick of the game: number, instructions in thousands (user, this thread), cache lines from PSRAM (a build
// with EF_LINES, host/lines.c), soldiers that think, soldiers that fight. tools/ticks.py makes the table.
#define _GNU_SOURCE
#include <linux/perf_event.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/syscall.h>
#include <unistd.h>
#ifdef EF_LINES
extern int lines_phase, lines_ticks;
uint64_t lines_of_ticks(void);
void lines_on(void);
#else
static int lines_phase, lines_ticks;
static uint64_t lines_of_ticks(void) { return 0; }
static void lines_on(void) {}
#endif
static FILE *out; static int active, fighting, tick; static uint64_t l0, i0; static clock_t c0;
static uint64_t instructions(void) {
    static int fd = -2; unsigned long long now = 0;
    if (fd == -2) {
        struct perf_event_attr a; memset(&a, 0, sizeof a);
        a.size = sizeof a, a.type = PERF_TYPE_HARDWARE, a.config = PERF_COUNT_HW_INSTRUCTIONS, a.exclude_kernel = a.exclude_hv = 1;
        fd = syscall(336, &a, 0, -1, -1, 0);
    }
    return fd >= 0 && read(fd, &now, 8) == 8 ? now : 0;
}
void tick_soldiers(int thinks, int fights) { active = thinks, fighting = fights; }
void tick_begin(void) {
    static int asked;
    if (!asked++ && getenv("RT_TICKS")) out = fopen(getenv("RT_TICKS"), "w"), lines_on();
    c0 = clock(), active = fighting = 0, lines_phase = 2, lines_ticks++;
    if (out) l0 = lines_of_ticks(), i0 = instructions();
}
void ef_tick_note(uint32_t us, int thinks, int fights);
void tick_end(void) {
    ef_tick_note((uint32_t)((clock() - c0) * 1000000.0 / CLOCKS_PER_SEC), active, fighting);
    if (out) fprintf(out, "%d %.0f %d %d %d\n", ++tick, (instructions() - i0) / 1e3, (int)(lines_of_ticks() - l0), active, fighting), fflush(out);
    lines_phase = 0;
}
