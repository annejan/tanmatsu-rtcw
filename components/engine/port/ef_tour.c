// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A test run with nobody at the keys, from /sd/rtcw/autorun.txt (on the PC: EF_TOUR=<file>). The file:
//
//   map <name> <seconds> <watchdog, seconds>
//   <milliseconds> <command>
//
// and so on for the next map. The clock of the lines starts when the level can be seen. The watchdog starts with the load:
// when it ends, the app goes back to the launcher, whatever the engine does. A command is one of the engine's, or:
// "measure <name>" (count the pictures and the ticks of the game from here; the report has the name), "stop" (count no more, and say what was counted),
// "shot <name>" (a picture to the card), "player" (a line with the player's place and health), "key <name>" (press it for
// one picture), "pad <names>" (the made-up gamepad of ef_usb_test.c: "A+UP+LX=255"; "pad" lets go), "mouse <x> <y>" (moves it),
// "ui" (a line with the menu's screen and row), "power" (the button), "memory <name>" (what is free; on the PC what is used), "remember" and "compare" (the player's place, health and
// ammunition: before a save and after its load), "expect <screen or map>" (BAD when the menu or the level is another one),
// "sound <percent>" (the speaker; a run is silent without it, but the sound is mixed as in play), "compare_items" (without the place), "wait play", "wait gone" (the level ends or loads), "wait start", "wait scene" and "wait menu" (the clock stands still until the level is played, until it waits
// for a key, until a scene runs, until the first menu is there).
//
// "point <row>" (the mouse to a row of the menu, from 0). "skip" (from now on ends each scene that begins by itself, "skip off": no longer), "weapon <number>" (asks until the player holds it; the clock waits).
//
// "map - <seconds> <watchdog>" starts no level: the run begins in the first menu, and the levels wait for their key. Only as the first map of a file: after a level it does not leave that level.
//
// Pictures without the level on them are not measured. A line with BAD tells of what makes a result worthless.
//
// The file is renamed before the run, and so a crash cannot start it again. The last line of a run is "AUTORUN done".
#include "client/client.h"
#include "qcommon/ef_card.h"

#include <stdlib.h>
#include "softgl.h"
#include "ef_port.h"

#ifndef ESP_PLATFORM
void ef_stats(const char* why);  // host/stats.c
#endif
#ifdef ESP_PLATFORM
#include <sys/stat.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tpk_display.h"
#include "tpk_sdlog.h"
// The engine's own heap and what the system has beside it, as one figure
static size_t both_free(void) { return ef_heap_free_now(false) + heap_caps_get_free_size(MALLOC_CAP_SPIRAM); }
static size_t both_least(void) { return ef_heap_free_now(true) + heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM); }
static size_t largest_now(void) {
    unsigned left, largest, least;
    ef_heap_figures(&left, &largest, &least);
    return largest;
}
#define FILE_NOW  EF_BASE "/autorun.txt"
#define FILE_DONE EF_BASE "/autorun-done.txt"
#define SHOTS     EF_BASE "/shots"
#define say       tpk_sdlog_printf
static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
#else
#include <stdio.h>
#define say printf
void            ef_host_shot(const char* name);
void            ef_host_quit(void);
void            ef_host_sample(const char* name, int pictures);  // host/sample.h; -1: begin
static uint32_t now_ms(void) { return Sys_Milliseconds(); }
#endif

#ifdef ESP_PLATFORM
#define MAX_LINES 300
#else
#define MAX_LINES 900  // the whole game in one run
#endif
#define MAX_TIMES 6000
static struct { int ms; char text[60]; } lines[MAX_LINES];  // ms -1: a new map
static int      num_lines, at;
static bool     on;
static char     map[32], part[48];  // part: "<map> <name of the measured part>", for the reports
static int      seconds, watchdog;
static uint32_t load_from, first_picture, last_picture;
static bool     loading, measuring;
static uint16_t times[MAX_TIMES];  // of the pictures, in units of 0.1 ms
static int      num_times;
static uint32_t dropped_before, late_before, measured_ms;
#ifdef SGL_PATHS
static int      paths_from;
#endif
static int64_t  last_us;
static size_t   low_psram, low_internal;
static volatile uint32_t deadline;  // 0: none

static int      views, blind, seen;      // of ef_world_views; pictures without and with the world while measuring
static uint64_t triangles;
static bool     bad;
static int      key_down;                // of "key"
static int      settle;                  // pictures until the next line: a key, the pad or a new menu has to be seen first
static char     last_error[200];
static bool     skips;                   // of "skip"
static int      arm, arm_tries;          // of "weapon"
static char     waiting[12];             // of "wait"
static uint32_t wait_from;
extern int      ef_world_views;          // the renderer counts them

bool ef_tour_on(void) { return on; }
int  ef_tour_keeps(void) { return on; }

void ef_error_note(int code, const char* text) {
    const bool wrong = code == ERR_FATAL || code == ERR_DROP;  // the others are ways back to the menu
    if (wrong) Q_strncpyz(last_error, text, sizeof last_error);
    say("%s (kind %d): %s\n", wrong ? "ERROR" : "Back to the menu", code, text);
#ifdef ESP_PLATFORM
    tpk_sdlog_flush();
#endif
}

void ef_tour_end(const char* why);

#ifdef ESP_PLATFORM
// On a stack in internal RAM and above the engine: it must also run when the engine never comes back.
static void watchdog_task(void* arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        const uint32_t d = deadline;
        if (d != 0 && (int32_t)(now_ms() - d) > 0) {
            ef_tour_end("the watchdog ended it");
        }
    }
}
#endif

bool ef_tour_read(void) {
#ifdef ESP_PLATFORM
    FILE* f = fopen(FILE_NOW, "r");
#else
    FILE* f = getenv("EF_TOUR") ? fopen(getenv("EF_TOUR"), "r") : NULL;
#endif
    char line[120];
    if (f == NULL) return false;
    while (num_lines < MAX_LINES && fgets(line, sizeof line, f) != NULL) {
        int n = 0;
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, "map ", 4) == 0) {
            lines[num_lines].ms = -1;
            Q_strncpyz(lines[num_lines++].text, line + 4, sizeof lines[0].text);
        } else if (sscanf(line, "%d %n", &lines[num_lines].ms, &n) == 1 && n > 0 && line[n] != '\0') {
            Q_strncpyz(lines[num_lines++].text, line + n, sizeof lines[0].text);
        }
    }
    fclose(f);
    on = num_lines > 0 && lines[0].ms == -1;
#ifdef ESP_PLATFORM
    remove(FILE_DONE);
    rename(FILE_NOW, FILE_DONE);
    mkdir(SHOTS, 0777);
#endif
    say("AUTORUN start: %d lines\n", num_lines);
#ifdef ESP_PLATFORM
    if (on) {
        deadline = now_ms() + 120 * 1000u;  // for the start of the engine
        xTaskCreatePinnedToCore(watchdog_task, "ef-watchdog", 4096, NULL, 9, NULL, 1);
    }
#endif
    return on;
}

void ef_tour_end(const char* why) {
    deadline = 0;
    if (last_error[0]) say("AUTORUN the last ERROR was: %s\n", last_error);
    say("AUTORUN done: %s%s\n", why, bad ? "; there are BAD lines" : "");
#ifdef ESP_PLATFORM
    ef_leave();
#else
    ef_host_quit();
#endif
}

static int by_time(const void* a, const void* b) { return *(const uint16_t*)a - *(const uint16_t*)b; }

static void start_map(void) {
    if (map[0]) Card_Files(map);  // soldiers that came later are in it
    if (at >= num_lines) {
        ef_tour_end("all maps seen");
        return;
    }
    map[0] = '\0', seconds = 60, watchdog = 300;
    sscanf(lines[at++].text, "%31s %d %d", map, &seconds, &watchdog);
    say("AUTORUN map %s, %d s, watchdog %d s\n", map, seconds, watchdog);
    deadline  = now_ms() + watchdog * 1000u;
    load_from = now_ms();
    loading = true, measuring = false, skips = false, arm = 0;
    num_times = 0, measured_ms = 0, blind = 0, seen = 0, triangles = 0;
    low_psram = low_internal = (size_t)-1;
    ef_tick_start();
    Cvar_Set("rt_auto", strcmp(map, "-") ? "1" : "0"), Cvar_Get("rt_tour", "1", CVAR_ROM);
    if (strcmp(map, "-")) Cbuf_AddText(va("spdevmap %s\n", map));
    else loading = false, views = ef_world_views, first_picture = last_picture = now_ms();
}

static void memory(void) {
#ifdef ESP_PLATFORM
    const size_t p = both_free(), i = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (p < low_psram) low_psram = p;
    if (i < low_internal) low_internal = i;
#endif
}

static uint32_t late(void) {
#ifdef ESP_PLATFORM
    return ef_refresh_late();
#else
    return 0;
#endif
}

extern int r_shotLightsLeftOut, r_shotLightsStops;  // tr_scene.c
static int stops_before, left_before;
static void report(void) {
    if (blind > 0) {
        say("AUTORUN BAD %s: %d of %d pictures did not show the mission; they are not counted\n", part, blind, blind + seen);
        bad = true;
    }
    if (num_times == 0) {
        say("AUTORUN %s: no picture was measured\n", map);
        return;
    }
    qsort(times, num_times, sizeof times[0], by_time);
    const int tenth = num_times / 10 ? num_times / 10 : 1;
    float     slow = 0;
    for (int i = num_times - tenth; i < num_times; i++) slow += times[i];
    say("AUTORUN %s: %d pictures in %u ms; median %.1f fps, slowest tenth %.1f fps (from %.1f), slowest %.1f ms\n", part, num_times,
        (unsigned)measured_ms, 10000.f / times[num_times / 2], 10000.f / (slow / tenth), 10000.f / times[num_times - tenth],
        times[num_times - 1] / 10.f);
    say("AUTORUN %s: %u triangles a picture\n", part, (unsigned)(triangles / (seen ? seen : 1)));
    say("AUTORUN %s: lowest free PSRAM %u, internal %u; triangles dropped %u; late refreshes %u; textures %u KB, %u failed\n", part,
        (unsigned)low_psram, (unsigned)low_internal, (unsigned)(sgl_stats.dropped - dropped_before), (unsigned)(late() - late_before),
        (unsigned)(sgl_stats.tex_bytes / 1024), (unsigned)sgl_stats.tex_failed);
    say("AUTORUN %s: the light of shots was left out %d times, for %d pictures that had some\n", part, r_shotLightsStops - stops_before, r_shotLightsLeftOut - left_before);
    ef_part_report(part, seen);
    ef_tick_report(part);
    ef_sound_report(part);
    num_times = 0, measured_ms = 0, blind = seen = 0, triangles = 0;
}

static bool in_level_now(void) { return clc.state == CA_ACTIVE; }

static bool reached(void) {
    if (!strcmp(waiting, "play")) return rt_ui_playing() && !cl.cameraMode;
    if (!strcmp(waiting, "scene")) return rt_ui_playing() && cl.cameraMode;
    if (!strcmp(waiting, "start")) return rt_ui_waits();
    if (!strcmp(waiting, "gone")) return !rt_ui_playing();
    return clc.state == CA_DISCONNECTED && !strncmp(rt_ui_state(), "main", 4);
}

// The player, or the difference from the one before
// (items_only: after a change of the level, which puts the player elsewhere)
static void player_state(bool compare, bool items_only) {
    static struct { char map[32]; vec3_t at; int health, weapon, ammo; } was;
    const playerState_t* ps   = &cl.snap.ps;
    int                  ammo = 0;
    for (int i = 0; i < MAX_WEAPONS; i++) ammo += ps->ammo[i] + ps->ammoclip[i];  // the same before and after a reload
    if (!compare) {
        Q_strncpyz(was.map, Cvar_VariableString("mapname"), sizeof was.map);
        VectorCopy(ps->origin, was.at);
        was.health = ps->stats[STAT_HEALTH], was.weapon = ps->weapon, was.ammo = ammo;
    }
    const float d    = Distance(ps->origin, was.at);
    const bool  same = (items_only || (d < 24 && !strcmp(was.map, Cvar_VariableString("mapname")))) && ps->stats[STAT_HEALTH] == was.health && ps->weapon == was.weapon && ammo == was.ammo;
    say("AUTORUN %splayer: %s, %.0f units away%s, health %d (%d), weapon %d (%d), ammunition %d (%d)\n", same ? "" : "BAD ", compare ? "compared" : "remembered", d,
        strcmp(was.map, Cvar_VariableString("mapname")) ? " (on another level, so without a meaning)" : "",
        ps->stats[STAT_HEALTH], was.health, ps->weapon, was.weapon, ammo, was.ammo);
    if (!same) bad = true;
}

static void command(const char* text) {
    if (strncmp(text, "measure ", 8) == 0) {
        Com_sprintf(part, sizeof part, "%s %s", map, text + 8);
        num_times = 0, measured_ms = 0, blind = seen = 0, triangles = 0;
        low_psram = low_internal = (size_t)-1;
        measuring      = true;
#ifndef ESP_PLATFORM
        ef_host_sample(part, -1);
#endif
        ef_tick_start(), ef_sound_start();
        last_us        = 0;
        dropped_before = sgl_stats.dropped, stops_before = r_shotLightsStops, left_before = r_shotLightsLeftOut;
        late_before    = late();
#ifdef SGL_PATHS  // on the PC: which kinds of state draw how much, for each measured part
        void sgl_paths(int);
        paths_from = cls.framecount;
        sgl_paths(0);
#endif
    } else if (strcmp(text, "stop") == 0) {
        measuring = false;
#ifndef ESP_PLATFORM
        ef_host_sample(part, seen);
#endif
#ifdef SGL_PATHS
        void sgl_paths(int);
        say("PATHS of %s\n", part), sgl_paths(cls.framecount - paths_from);
#endif
        report();
    } else if (strncmp(text, "shot ", 5) == 0) {
        measuring = false;
#ifdef ESP_PLATFORM
        const esp_err_t e = tpk_display_dump(va(SHOTS "/%s.565", text + 5), false);
        if (e == ESP_OK) say("AUTORUN picture %s: written\n", text + 5);
        else say("AUTORUN BAD picture %s: error 0x%x\n", text + 5, (unsigned)e), bad = true;
#else
        ef_host_shot(text + 5);
#endif
    } else if (strcmp(text, "player") == 0) {
        const playerState_t* ps = &cl.snap.ps;
        say("AUTORUN player: at %d %d %d, view %d %d, health %d, weapon %d\n", (int)ps->origin[0], (int)ps->origin[1], (int)ps->origin[2],
            (int)ps->viewangles[PITCH], (int)ps->viewangles[YAW], ps->stats[STAT_HEALTH], ps->weapon);
    } else if (strncmp(text, "pad", 3) == 0) {
        if (!ef_usb_test_pad(text[3] ? text + 4 : "")) say("AUTORUN BAD: no such pad \"%s\"\n", text), bad = true;
    } else if (strncmp(text, "mouse ", 6) == 0) {
        int x = 0, y = 0;
        sscanf(text + 6, "%d %d", &x, &y);
        Com_QueueEvent(0, SE_MOUSE, x, y, 0, NULL);
    } else if (strncmp(text, "sound ", 6) == 0) {
        ef_sound_volume(atoi(text + 6));
        say("AUTORUN sound: speaker %d, effects and voices %.2f, music %.2f\n", ef_sound_volume(-1), Cvar_VariableValue("s_volume"), Cvar_VariableValue("s_musicvolume"));
    } else if (strncmp(text, "skip", 4) == 0) {
        skips = strcmp(text, "skip off") != 0;
    } else if (strncmp(text, "weapon ", 7) == 0) {
        arm = atoi(text + 7), arm_tries = 0;
    } else if (strncmp(text, "memory ", 7) == 0) {
#ifdef ESP_PLATFORM
        say("AUTORUN memory %s: free PSRAM %u, the largest block %u, the least since the start %u; internal %u, %u\n", text + 7,
            (unsigned)both_free(), (unsigned)largest_now(),
            (unsigned)both_least(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
#else
        ef_stats(text + 7);
#endif
    } else if (strcmp(text, "power") == 0) {
        rt_ui_power();
    } else if (strncmp(text, "choose ", 7) == 0) {
        if (!rt_ui_choose(text + 7)) say("AUTORUN BAD %s: the menu is %s\n", text, rt_ui_state()), bad = true;
    } else if (strncmp(text, "point ", 6) == 0) {
        if (!rt_ui_point(atoi(text + 6))) say("AUTORUN BAD %s: the menu is %s\n", text, rt_ui_state()), bad = true;
    } else if (strcmp(text, "ui") == 0) {
        say("AUTORUN menu: %s\n", rt_ui_state());
    } else if (strncmp(text, "expect ", 7) == 0) {
        const bool ok = !strncmp(rt_ui_state(), text + 7, strlen(text + 7)) || (in_level_now() && !strcmp(Cvar_VariableString("mapname"), text + 7));
        say("AUTORUN %s: %s; the menu is %s, the level %s\n", ok ? "good" : "BAD", text, rt_ui_state(), in_level_now() ? Cvar_VariableString("mapname") : "-");
        if (!ok) bad = true;
    } else if (strcmp(text, "remember") == 0 || strncmp(text, "compare", 7) == 0) {
        player_state(text[0] == 'c', strcmp(text, "compare_items") == 0);
    } else if (strncmp(text, "key ", 4) == 0) {  // down for one picture
        key_down = Key_StringToKeynum(text + 4);
        if (key_down <= 0) say("AUTORUN BAD: no such key \"%s\"\n", text), bad = true, key_down = 0;
        else Com_QueueEvent(0, SE_KEY, key_down, qtrue, 0, NULL);
    } else {
        Cbuf_AddText(va("%s\n", text));
    }
}

void ef_tour_frame(void) {
    static bool begun;
    static int  waited;
    if (!on) return;
    if (!begun) {
        if (++waited < 5) return;  // the menu may come up first
        begun = true;
        start_map();
        return;
    }
    if (key_down) Com_QueueEvent(0, SE_KEY, key_down, qfalse, 0, NULL), key_down = 0;
    memory();
    const uint32_t now = now_ms();
    if (loading) {
        // The level loads over several pictures; the start of play is that of rt_ui.c
        if (!rt_ui_playing()) {
            if (now - load_from > 5000 && clc.state == CA_DISCONNECTED && !com_sv_running->integer) {
                bad = true;
                ef_tour_end("the level did not load: see the ERROR above");
            }
            return;
        }
        loading       = false;
        views         = ef_world_views;
        first_picture = last_picture = now;
        say("AUTORUN %s: loaded in %u ms\n", map, (unsigned)(now - load_from));
        Card_Files(map);
#ifdef ESP_PLATFORM
        say("AUTORUN %s: free PSRAM %u, internal %u; the least since the start %u, %u\n", map,
            (unsigned)both_free(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)both_least(), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
#endif
        return;
    }
    const bool world = ef_world_views != views;
    views            = ef_world_views;
    if (measuring && !world) {
        blind++;
        last_us = 0;
    } else if (measuring) {
        seen++, triangles += sgl_stats.tris;
        const uint32_t ms = now - last_picture;
        measured_ms += ms;
#ifdef ESP_PLATFORM
        const int64_t  us = esp_timer_get_time();
        const uint32_t t  = ms > 6000 ? 60000 : (uint32_t)(us - last_us) / 100;
        if (num_times < MAX_TIMES && last_us != 0) times[num_times++] = t > 60000 ? 60000 : t;
        last_us = us;
#else
        if (num_times < MAX_TIMES) times[num_times++] = ms * 10 + 1;
#endif
    }
    const uint32_t took = now - last_picture;
    last_picture        = now;
    if (waiting[0]) {
        if (!reached()) {
            static uint32_t told;
            if (now - wait_from > 10000 && now - told > 10000) {
                told = now;
                say("AUTORUN waits for %s: client %d, menu %s, no picture %d, loads a game %d, reloads %d, scene %d, paused %d\n", waiting, (int)clc.state, rt_ui_state(),
                    Cvar_VariableIntegerValue("cg_norender"), Cvar_VariableIntegerValue("savegame_loading"), Cvar_VariableIntegerValue("g_reloading"), cl.cameraMode,
                    Cvar_VariableIntegerValue("sv_paused"));
            }
            if (now - wait_from > 150000) bad = true, ef_tour_end("it waited too long");
            return;
        }
        say("AUTORUN %s is there after %u ms\n", waiting, (unsigned)(now - wait_from));
#ifdef ESP_PLATFORM
        say("AUTORUN free PSRAM %u, internal %u\n", (unsigned)both_free(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
#endif
        waiting[0] = '\0', first_picture = now - lines[at - 1].ms;
    }
    // A scene may begin some pictures after the level, and nothing of a script has an effect in it
    if (skips && cl.cameraMode && rt_ui_playing()) {
        static uint32_t asked;
        if (now - asked > 500) asked = now, Cbuf_AddText("cameraInterrupt\n");
        first_picture += took;
        return;
    }
    // The game changes the weapon only when it knows of the new one and no other change is under way
    if (arm && cl.snap.ps.weapon != arm) {
        if (arm_tries++ % 20 == 0) Cbuf_AddText(va("weapon %d\n", arm));
        if (arm_tries < 200) {
            first_picture += took;
            return;
        }
        say("AUTORUN BAD: weapon %d does not come, it is %d\n", arm, cl.snap.ps.weapon), bad = true;
    }
    arm = 0;
    if (settle > 0) {
        settle--;
        return;
    }
    const int t = (int)(now - first_picture);
    while (at < num_lines && lines[at].ms >= 0 && t >= lines[at].ms && !key_down && !waiting[0] && !settle && !arm) {
        if (strncmp(lines[at].text, "wait ", 5) == 0) Q_strncpyz(waiting, lines[at++].text + 5, sizeof waiting), wait_from = now;
        else {
            const char*    text = lines[at++].text;
            const uint32_t from = now_ms();
            command(text);
            // A picture to the card takes more time than there is between lines, and all lines that became due would run at once
            if (strncmp(text, "shot ", 5) == 0) first_picture += now_ms() - from;
            if (!strncmp(text, "pad", 3) || !strncmp(text, "key ", 4) || !strcmp(text, "power") || !strncmp(text, "choose ", 7)) settle = 2;
        }
    }
    if (waiting[0]) return;
    const bool over = clc.state != CA_ACTIVE && strcmp(map, "-") && t > 1000 && !com_sv_running->integer;
    if (t >= seconds * 1000 || over || (!strcmp(map, "-") && !key_down && (at >= num_lines || lines[at].ms < 0))) {
        if (over) say("AUTORUN BAD %s: the level ended by itself after %d ms\n", map, t), bad = true;
        while (at < num_lines && lines[at].ms >= 0) at++;
        if (num_times > 0) report();
        measuring = false;
        start_map();
    }
}
