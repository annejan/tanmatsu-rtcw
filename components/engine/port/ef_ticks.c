// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// How long a tick of the game takes, by the number of soldiers that fight in it. server/sv_main.c calls tick_begin() and
// tick_end() around it, game/ai_cast_think.c says how many soldiers think and fight. For ef_tour.c.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ef_port.h"
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "riscv/csr.h"
#include "soc/cache_reg.h"
#include "soc/soc.h"
#include "tpk_sdlog.h"
#define say tpk_sdlog_printf
#else
#define say printf
#endif

#define GROUPS 5    // 0, 1, 2, 3, more
#define STEP   250  // us
#define STEPS  400  // to 100 ms
static uint16_t taken[GROUPS][STEPS];
static struct { int count, thinks; uint32_t most; uint64_t sum; } group[GROUPS];

static void parts_start(void);
void ef_tick_start(void) { memset(taken, 0, sizeof taken), memset(group, 0, sizeof group), parts_start(); }
void ef_tick_note(uint32_t us, int thinks, int fights) {
    const int g = fights < GROUPS ? fights : GROUPS - 1, s = us / STEP < STEPS ? (int)(us / STEP) : STEPS - 1;
    taken[g][s]++, group[g].count++, group[g].thinks += thinks, group[g].sum += us;
    if (us > group[g].most) group[g].most = us;
}
static float share(int g, int percent) {  // so many percent of the ticks took no longer
    int left = (group[g].count * percent + 99) / 100, s = 0;
    while (s < STEPS - 1 && (left -= taken[g][s]) > 0) s++;
    return (s + 1) * STEP / 1000.f;
}
void ef_tick_report(const char* map) {
    for (int g = 0; g < GROUPS; g++) {
        if (group[g].count == 0) continue;
        say("AUTORUN %s: %d%s soldiers fight: %d ticks, %.1f think, mean %.1f ms, median %.1f, 90%% under %.1f, slowest %.1f\n", map, g,
            g == GROUPS - 1 ? " or more" : "", group[g].count, (float)group[g].thinks / group[g].count,
            group[g].sum / 1000.f / group[g].count, share(g, 50), share(g, 90), group[g].most / 1000.f);
    }
}

// By part of the work, in microseconds, on the engine's own task only
static uint32_t part_us[EF_WORKS], part_from;
int             part_now;  // host/sample.h looks at it
uint32_t        ef_sound_longest_us;  // one look after the sound: music from the card and mixing
#ifdef ESP_PLATFORM
static uint32_t us_now(void) { return (uint32_t)esp_timer_get_time(); }
// Instructions, and lines of 128 bytes that the L2 cache fetched for this core: code, data. plat_tanmatsu.c starts the counters.
enum { COUNTS = 3 };
static uint32_t counts[EF_WORKS][COUNTS], counts_from[COUNTS];
static void parts_count(int was) {
    const uint32_t now[COUNTS] = {RV_READ_CSR(minstret), REG_READ(CACHE_L2_IBUS0_ACS_NXTLVL_RD_CNT_REG), REG_READ(CACHE_L2_DBUS0_ACS_NXTLVL_RD_CNT_REG)};
    for (int i = 0; i < COUNTS; i++) counts[was][i] += now[i] - counts_from[i], counts_from[i] = now[i];
}
#else
uint32_t sgl_plat_us(void);
static uint32_t us_now(void) { return sgl_plat_us(); }
#endif
int ef_part(int part) {
    const uint32_t now = us_now();
    const int      was = part_now;
    if (was == EF_SOUND && now - part_from > ef_sound_longest_us) ef_sound_longest_us = now - part_from;
    part_us[was] += now - part_from, part_from = now, part_now = part;
#ifdef ESP_PLATFORM
    parts_count(was);
#endif
    return was;
}
static void parts_start(void) {
    ef_part(part_now), memset(part_us, 0, sizeof part_us);
#ifdef ESP_PLATFORM
    memset(counts, 0, sizeof counts);
#endif
}
void ef_part_report(const char* map, int pictures) {
    static const char* const name[EF_WORKS] = {"other", "server", "tick", "cgame", "front end", "sorting", "back end and GL", "soldiers' skin", "sound", "drawing and waiting", "cgame's traces", "cgame's marks", "cgame's tags"};
    ef_part(part_now);
    char line[400];
    int  n = 0;
    for (int i = 0; i < EF_WORKS; i++) n += snprintf(line + n, sizeof line - n, "%s%s %.1f", i ? ", " : "", name[i], part_us[i] / 1000.f / (pictures ? pictures : 1));
    say("AUTORUN %s: core 0, ms a picture: %s\n", map, line);
#ifdef ESP_PLATFORM
    static const char* const what[COUNTS] = {"thousand instructions", "lines of code from PSRAM or flash", "lines of data"};
    for (int c = 0; c < COUNTS; c++) {
        n = 0;
        for (int i = 0; i < EF_WORKS; i++) n += snprintf(line + n, sizeof line - n, "%s%s %u", i ? ", " : "", name[i], (unsigned)(counts[i][c] / (c ? 1 : 1000) / (pictures ? pictures : 1)));
        say("AUTORUN %s: core 0, %s a picture: %s\n", map, what[c], line);
    }
#endif
}

#ifdef ESP_PLATFORM
static int64_t from;
static int     thinks, fights;
void tick_soldiers(int t, int f) { thinks = t, fights = f; }
void tick_begin(void) { thinks = fights = 0, from = esp_timer_get_time(); }
void tick_end(void) { ef_tick_note((uint32_t)(esp_timer_get_time() - from), thinks, fights); }
#endif
