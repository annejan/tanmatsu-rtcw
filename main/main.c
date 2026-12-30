// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Return to Castle Wolfenstein, single player, on the Tanmatsu: iortcw (components/engine) with its GL1
// renderer on a software GL (components/softgl).
//
// Start-up as in tanmatsu-halflife: the crash record, the SD log in
// /sd/rtcw, the build stamp, a report of the previous crash or stall. Then
// the game data is looked for and the engine runs on a task of its own with a
// large stack in PSRAM. A heartbeat line every 5 s gives frames, free memory
// and what the renderer did.
//
// The game data: /sd/rtcw/main/pak0.pk3 (tools/convert.py). The log, with the
// engine's console in it: /sd/rtcw/log.txt.

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "badge_hid_host.h"
#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "bsp/power.h"
#include "bsp/rtc.h"
#include "bsp/storage.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "ef_port.h"
void   ef_heap_start(void);
size_t ef_heap_free_now(bool least);
#include "softgl.h"
#include "start.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"

static char const TAG[] = "rtcw";

#define SD_ROOT  "/sd"
#define DATA_DIR EF_BASE  // the user sees /rtcw on the card

// The engine's stack, in PSRAM: it was written for a PC's 8 MB.
#define ENGINE_STACK (512 * 1024)

static atomic_uint frames_done;

void ef_frame_done(void) {
    atomic_fetch_add(&frames_done, 1);
    tpk_crashlog_progress();
}

static esp_err_t mount_sd_card(void) {
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 3; attempt++) {
        ef_start_step(EF_STEP_CARD);
        // The engine keeps nine pak files open and opens one again for each
        // file it streams; the default mount allows 10 files. Never format.
        err = bsp_storage_mount_advanced(BSP_STORAGE_TYPE_SDCARD, SD_ROOT, 32, false);
        if (err == ESP_OK) {
            ef_fastread_init();
            return ESP_OK;
        }
        ESP_LOGW(TAG, "SD mount attempt %d failed: %s", attempt + 1, esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return err;
}

// With /sd/rtcw/profile.on on the card, not empty, a task is sampled: the
// rasteriser on core 1 when the file begins with 1, or else the engine.
// The last minute before leaving goes to PROFILE_FILE, for
// port-kit/tools/profile_report.py.
#define PROFILE_TRIGGER DATA_DIR "/profile.on"
#define PROFILE_FILE    DATA_DIR "/profile.bin"
static bool profiling;

// Leave to the launcher, in the order the SNES port worked out.
void ef_leave(void) {
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Leaving");
    if (profiling) {
        profiling = false;
        tpk_profiler_stop(PROFILE_FILE);
        ESP_LOGI(TAG, "Profile written to " PROFILE_FILE);
    }
    tpk_sdlog_flush();
    tpk_audio_stop();
    ef_input_stop();
    if (!tpk_display_present_wait_ms(500)) {
        ESP_LOGW(TAG, "The last picture did not finish in 500 ms");
    }
    if (badge_hid_deinit() == ESP_OK) {
        bsp_power_set_usb_host_boost_enabled(false);
    }
    ESP_LOGI(TAG, "To the launcher");
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

// The engine's exit() (-Wl,--wrap=exit): back to the launcher, not a reset
// into the same app.
void __wrap_exit(int status) {
    ESP_LOGI(TAG, "The engine quit (%d)", status);
    ef_leave();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

// A screen with text, for what stops the game before it starts. The font is
// the public-domain font8x8 (font/font8x8.c): pax-gfx would cost 156K of the
// app's 50 AppFS pages.
extern const uint8_t font8x8_basic[128][8];

static void draw_text(uint16_t* pic, int w, int x, int y, uint16_t colour, const char* text) {
    for (; *text != '\0' && x + 8 <= w; text++, x += 8) {
        const uint8_t* glyph = font8x8_basic[(uint8_t)*text & 0x7f];
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                if (glyph[row] & (1 << col)) {
                    pic[(y + row) * w + x + col] = colour;
                }
            }
        }
    }
}

static void show_message(const char* lines[], int count) {
    const int w   = SGL_MAX_W;
    const int h   = SGL_MAX_H;
    uint16_t* pic = tpk_display_alloc_buffer(w, h);
    if (pic == NULL || tpk_display_init(w, h) != ESP_OK) {
        return;
    }
    memset(pic, 0, (size_t)w * h * sizeof(uint16_t));
    for (int i = 0; i < count && 10 + i * 14 + 8 <= h; i++) {
        draw_text(pic, w, 10, 10 + i * 14, i == 0 ? 0xfc00 : 0xffff, lines[i]);
    }
    tpk_display_present(pic);
}

static void wait_for_key(void) {
    QueueHandle_t input = NULL;
    bsp_input_get_queue(&input);
    if (input == NULL) {
        return;
    }
    xQueueReset(input);
    bsp_input_event_t event;
    while (xQueueReceive(input, &event, portMAX_DELAY) == pdTRUE &&
           !(event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state)) {
    }
}

// The engine gave up (Sys_Error): its message on the screen.
void ef_fatal(const char* text) {
    static char lines[8][48];
    const char* shown[11] = {"Wolfenstein stopped", ""};
    int         n         = 2;
    tpk_crashlog_pause(true);
    tpk_sdlog_flush();
    ef_input_stop();
    for (int i = 0; i < 8 && *text; i++) {
        size_t len = strcspn(text, "\n");
        if (len > 46) {
            len = 46;
        }
        memcpy(lines[i], text, len);
        lines[i][len] = '\0';
        shown[n++]    = lines[i];
        text += len + (text[len] == '\n');
    }
    if (ef_tour_on()) {
        ef_tour_end(shown[2]);  // nobody is there to press a key
    }
    shown[n++] = "Press any key to go back.";
    show_message(shown, n);
    wait_for_key();
    ef_leave();
}

static bool have_file(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static void engine_task(void* arg) {
    (void)arg;
    static char line[1000];
    // The picture is always 400x240; tpk_display doubles it. The sizes of the pools: NOTES.md, "Memory".
    // com_recommendedSet: or else the game's own choice (highVidhighCPU.cfg) goes over these settings and starts the renderer twice.
    strcpy(line, "+set com_recommendedSet 1 +set com_hunkMegs " RT_HUNK_MB " +set com_zoneMegs 1 +set sv_pure 0 +set s_useOpenAL 0"
                 " +set com_introplayed 1 +set com_maxfps 60 +set r_picmip 1 +set r_picmip2 2 +set r_gamma 1.6 +set r_lodbias 1 +set r_detailtextures 0"
                 " +set r_nomenus 2 +set con_notifytime 0");
    // More of the command line for a test: "+spdevmap swf".
    FILE* f = fopen(DATA_DIR "/args.txt", "r");
    if (f != NULL) {
        const size_t at = strlen(line);
        line[at]        = ' ';
        line[at + 1]    = '\0';
        if (fgets(line + at + 1, (int)(sizeof(line) - at - 1), f) != NULL) {
            line[strcspn(line, "\r\n")] = '\0';
        }
        fclose(f);
    }
    ESP_LOGI(TAG, "Command line: %s", line);
    ef_input_start();
    ESP_LOGI(TAG, "Before the engine: PSRAM %u free, internal %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    ef_heap_start();
    ef_run(line);
}

#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
// Debug builds: how busy each core and our tasks were since the last line,
// from FreeRTOS's run-time counters (esp_timer microseconds), in % of one
// core. Not uxTaskGetSystemState(): it looks for the free stack of every task
// with interrupts off, and the engine's 512 KB stack made the panel's refresh
// late (build 76).
static void task_load_log(void) {
    static const char* const names[] = {"IDLE0", "IDLE1", "ef-engine", "ef-raster", "tpk-audio"};
    enum { TASKS = sizeof(names) / sizeof(names[0]) };
    static TaskHandle_t task[TASKS];
    static uint32_t     last[TASKS];
    static int64_t      last_us;
    const int64_t       now  = esp_timer_get_time();
    const float         span = (float)(now - last_us);
    char                line[200];
    int                 len = 0;
    for (int i = 0; i < TASKS; i++) {
        if (task[i] == NULL) {
            task[i] = xTaskGetHandle(names[i]);
        }
        if (task[i] == NULL) {
            continue;
        }
        TaskStatus_t info;
        vTaskGetInfo(task[i], &info, pdFALSE, eReady);  // pdFALSE: leave the stack alone
        const uint32_t time = (uint32_t)info.ulRunTimeCounter;
        len += snprintf(line + len, sizeof(line) - len, "%s%s %.1f%%", len ? ", " : "", names[i],
                        (float)(time - last[i]) * 100.0f / span);
        last[i] = time;
    }
    last_us = now;
    ESP_LOGI(TAG, "load: %s", line);
}
#endif

#ifndef EF_RELEASE
static void heartbeat(void) {
    unsigned last_frames = 0;
    uint32_t last_shown  = 0;
    int64_t  last_us     = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        const int64_t       now    = esp_timer_get_time();
        const unsigned      frames = atomic_load(&frames_done);
        tpk_display_stats_t shown;
        tpk_display_get_stats(&shown);
        const float secs = (float)(now - last_us) / 1e6f;
        // Only counters that cost nothing: a walk of the heap has interrupts
        // off long enough to make the panel's refresh late.
        ESP_LOGI(TAG, "alive: %.1f frames/s, %.1f shown; internal %u free, PSRAM %u free (%u in the engine's heap)",
                 (frames - last_frames) / secs, (shown.presented - last_shown) / secs,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)(ef_heap_free_now(false) + heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), (unsigned)ef_heap_free_now(false));
        const sgl_stats_t g = sgl_stats;
        ESP_LOGI(TAG, "last frame: %d triangles, %d vertices, %d states, %d dropped, %d pixels; textures %d KB, %d failed",
                 (int)g.tris, (int)g.verts, (int)g.states, (int)g.dropped, (int)g.pixels, (int)(g.tex_bytes / 1024),
                 (int)g.tex_failed);
        static sgl_stats_t before;
        const uint32_t     n = g.frames - before.frames;
        if (n > 0) {
            // A frame: the engine's core builds the next one, helps to draw
            // this one, then waits for core 1.
            const float help = (g.us_help - before.us_help) / 1e3f / n, wait = (g.us_wait - before.us_wait) / 1e3f / n;
            ESP_LOGI(TAG, "frame: %.1f ms; core 0: engine %.1f, draws %.1f, waits %.1f; core 1 draws %.1f",
                     secs * 1e3f / n, secs * 1e3f / n - help - wait, help, wait,
                     (g.us_raster - before.us_raster) / 1e3f / n);
            sgl_plat_log_work(n);
        }
        before = g;
        ef_fastread_stats_t io;
        ef_fastread_stats(&io);
        ESP_LOGI(TAG, "reads: %lu calls, %lu KB in %lu ms; sector cache %lu hits, %lu misses",
                 (unsigned long)io.read_calls, (unsigned long)io.read_kb, (unsigned long)io.read_ms,
                 (unsigned long)io.cache_hits, (unsigned long)io.cache_misses);
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
        task_load_log();
#endif
        ef_refresh_log();
        last_frames = frames;
        last_shown  = shown.presented;
        last_us     = now;
    }
}

#endif

// The stall detector restarts the app. The next start must only report that
// and go to the launcher: a stall in the start would else go on for ever.
#define STALLED 0x5a11ed03u
static RTC_NOINIT_ATTR uint32_t stall_restart;

static void on_restart(void) {
    if (strcmp(pcTaskGetName(NULL), CONFIG_TPK_CRASHLOG_WATCH_TASK_NAME) == 0) stall_restart = STALLED;
}

void app_main(void) {
    const bool hung    = ef_start_begin();
    const bool stalled = stall_restart == STALLED;
    const bool crashed = tpk_crashlog_pending() || hung || stalled;
    stall_restart      = 0;
    if (crashed) {
        ef_start_reporting();
    }
    esp_register_shutdown_handler(on_restart);

    ef_start_step(EF_STEP_SETTINGS);
    esp_err_t res = nvs_flash_init();
    if (res == ESP_ERR_NVS_NO_FREE_PAGES || res == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    const bsp_configuration_t bsp_configuration = {
        .display =
            {
                .requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB,
                .num_fbs                = 1,  // a second one costs 0.77 MB; tpk_display draws into the one right after a refresh
            },
    };
    ef_start_step(EF_STEP_BADGE);
    res = bsp_device_initialize(&bsp_configuration);
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize the BSP: %s", esp_err_to_name(res));
        bsp_device_restart_to_launcher();
        return;
    }

    bsp_rtc_update_time();  // the list of saved games is sorted by date

    ef_start_step(EF_STEP_BADGE);  // the coprocessor may take 10 s for each answer
    bsp_radio_state_t radio = BSP_POWER_RADIO_STATE_OFF;
    bsp_power_get_radio_state(&radio);
    if (radio != BSP_POWER_RADIO_STATE_OFF) {
        bsp_power_set_radio_state(BSP_POWER_RADIO_STATE_OFF);
    }
    const bool have_card = mount_sd_card() == ESP_OK;
    if (have_card) {
        mkdir(DATA_DIR, 0777);
#ifndef EF_RELEASE
        tpk_sdlog_start(DATA_DIR "/log.txt", DATA_DIR "/log.old.txt");
#else
        if (crashed) {
            tpk_sdlog_start(DATA_DIR "/crash.txt", DATA_DIR "/crash.old.txt");
            esp_log_level_set("*", ESP_LOG_WARN);
        }
#endif
    }
    esp_log_level_set("BADGE_HID_HOST", ESP_LOG_WARN);

    ef_start_step(EF_STEP_REPORT);
    const esp_app_desc_t* app = esp_app_get_description();
    char                  elf[17];
    esp_app_get_elf_sha256(elf, sizeof(elf));
    ESP_LOGI(TAG, "RTCW %s, ELF %s", app->version, elf);
    ESP_LOGI(TAG, "At start: internal %u free, PSRAM %u free",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    if (crashed) {
        ESP_LOGW(TAG, "Wolfenstein %s, ELF %s, reports what ended its last start:", app->version, elf);
    }
    tpk_crashlog_report();
    tpk_crashlog_report_stall();
    ef_start_report();
    tpk_sdlog_flush();
    if (crashed) {
        tpk_sdlog_stop();
        bsp_device_restart_to_launcher();
        return;
    }

    if (!have_card || !have_file(DATA_DIR "/main/pak0.pk3") || !have_file(DATA_DIR "/main/textures.bin")) {
        ESP_LOGE(TAG, "No pak0.pk3 or no textures.bin in " DATA_DIR "/main");
        tpk_sdlog_flush();
        static const char* lines[] = {
            "Wolfenstein: game data not found",
            "",
            "Make the files from your own copy of the game",
            "(Steam or GOG) on a PC, with tools/convert.py:",
            "  convert.py <folder of the game> <SD card>",
            "It writes the folder rtcw/main on the card.",
            "",
            "Press any key to go back.",
        };
        ef_start_step(EF_STEP_ENGINE);
        show_message(lines, sizeof(lines) / sizeof(lines[0]));
        ef_start_step(EF_STEP_RUNNING);
        wait_for_key();
        ef_leave();
    }

#if !CONFIG_LOG_DEFAULT_LEVEL_NONE
    // Debug builds: the speaker's volume for a quiet test, 0-100.
    FILE* quiet = fopen(DATA_DIR "/volume.txt", "r");
    if (quiet != NULL) {
        int percent = 0;
        if (fscanf(quiet, "%d", &percent) == 1) {
            tpk_audio_set_volume(percent);
            ESP_LOGI(TAG, "Speaker volume %d from volume.txt", percent);
        }
        fclose(quiet);
    }
#endif

#ifndef EF_RELEASE
    if (ef_tour_read()) {
        tpk_audio_set_volume(0);  // a run by itself makes no sound
    }
#endif
    ef_start_step(EF_STEP_ENGINE);
    tpk_crashlog_watch();
    TaskHandle_t engine = NULL;
    if (xTaskCreatePinnedToCoreWithCaps(engine_task, "ef-engine", ENGINE_STACK, NULL, 5, &engine, 0,
                                        MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "No memory for the engine's task");
        ef_leave();
    }
    ef_start_step(EF_STEP_RUNNING);
#ifndef EF_RELEASE
    struct stat trigger;
    if (stat(PROFILE_TRIGGER, &trigger) == 0 && trigger.st_size > 0) {  // emptied: off
        FILE* f    = fopen(PROFILE_TRIGGER, "r");
        int   core = f != NULL && fgetc(f) == '1';
        if (f != NULL) {
            fclose(f);
        }
        TaskHandle_t task = engine;
        while (core == 1 && (task = xTaskGetHandle("ef-raster")) == NULL) {  // it starts with the first picture
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        profiling = true;
        tpk_profiler_start(task, core);
        ESP_LOGI(TAG, "Profiling core %d (" PROFILE_TRIGGER ")", core);
    }
    heartbeat();
#endif
}
