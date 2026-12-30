// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Between the port's engine side (components/engine/port) and main/main.c. After tanmatsu-quake3 port/q3_port.h.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define RT_SMALL_KB 192   // small blocks that stay (ef_small.c)
#define RT_HUNK_MB "8.5"  // the pool of a level, less than the smallest level needs; what is over goes to the heap in pieces (qcommon/common.c)
#define EF_BASE       "/sd/rtcw"
#define EF_SOUND_RATE 22050

// ef_small.c. NULL, false: not a small block.
void* ef_small_alloc(int size);
bool  ef_small_free(void* p);
void ef_run(const char* command_line);  // the engine; does not return
void ef_leave(void);                    // main.c: to the launcher, does not return
void ef_fatal(const char* text);        // main.c: a screen with this text, then the launcher
void ef_frame_done(void);               // main.c: a picture went to the panel
void ef_input_start(void);
void ef_input_stop(void);
void ef_fastread_init(void);
typedef struct {
    uint32_t read_calls, read_bounced, read_kb, read_ms;
    uint32_t cache_hits, cache_misses, cache_bypass;
} ef_fastread_stats_t;
void ef_fastread_stats(ef_fastread_stats_t* stats);

// ef_ticks.c: the time of the game's ticks
void ef_tick_start(void);
void ef_tick_note(uint32_t us, int thinks, int fights);
void ef_tick_report(const char* map);

// ef_ticks.c: what the engine's core does. ef_part() says what begins, and gives what was going on before, for the way back.
enum { EF_OTHER, EF_SERVER, EF_TICK, EF_CGAME, EF_FRONT, EF_SORT, EF_BACK, EF_SKIN, EF_SOUND, EF_DRAW, EF_TRACES, EF_MARKS, EF_TAGS, EF_WORKS };  // the last three are asked for by the cgame, and are not in its own figure
int  ef_part(int part);
void ef_part_report(const char* map, int pictures);

// rt_ui.c: the menus
intptr_t    rt_ui_main(int command, ...);
void        rt_ui_frame(void);
void        rt_ui_power(void);            // the power button: to the menu
void        rt_ui_overlay(void);          // cl_scrn.c, after the game's picture
const char* rt_ui_state(void);            // for a test
bool        rt_ui_choose(const char* label);  // for a test
bool        rt_ui_point(int row);             // the same, with the mouse
bool        rt_ui_waits(void);            // the level waits for a key
int         ef_volume(int percent);       // the speaker; -1: only tell
extern int  ef_load_step;                 // of about 28, for the bar while a level loads (ef_card.c)

// ef_pad.c: a USB gamepad; ef_usb_test.c (PC: host/pad_test.c): a made-up one for a test
void ef_pad_frame(void);
bool ef_usb_test_pad(const char* what);
bool ef_usb_test_on(void);

bool     rt_ui_playing(void);  // the level can be seen and played

// ef_refresh.c: the panel's refreshes, and those that came late (a light-blue blink)
void     ef_refresh_log(void);
uint32_t ef_refresh_late(void);

// ef_tour.c: a run by itself, from /sd/rtcw/autorun.txt
bool ef_tour_read(void);           // at the start of the app: true when there is one
bool ef_tour_on(void);
int  ef_tour_keeps(void);          // a script runs, so the settings on the card stay as they are
void ef_error_note(int code, const char* text);  // from Com_Error: each error, to the log and the console
int  ef_sound_volume(int percent);  // -1: only tell
void ef_sound_start(void);         // the figures of a measured part begin
void ef_sound_report(const char* part);
void ef_tour_frame(void);          // the engine's task, once a frame
void ef_tour_end(const char* why);  // leaves
