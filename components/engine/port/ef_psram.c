// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The busiest functions run from PSRAM: a line of code that is not in the L2 cache costs 1305 cycles from flash and 187
// from PSRAM (measured in tanmatsu-halflife). They are linked for PSRAM (psram/psram.ld.in), and their bytes are in flash
// (ef_psram_image.c). The copy is the app's first constructor; its place in the table is written by hand, because the
// C++ library's own constructors come before the first priority that GCC allows. After tanmatsu-quake3 port/q3_hot.c.
#include <stdint.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_cache.h"
#include "esp_log.h"
#include "esp_system.h"

extern const uint8_t ef_code_image[];
extern uint8_t       _ef_code_end[];

EXT_RAM_BSS_ATTR __attribute__((aligned(128))) uint8_t ef_code_area[EF_CODE_KB * 1024];
EXT_RAM_BSS_ATTR __attribute__((aligned(128))) uint8_t ef_data_game_area[EF_DATA_GAME_KB * 1024];
EXT_RAM_BSS_ATTR __attribute__((aligned(128))) uint8_t ef_data_cgame_area[EF_DATA_CGAME_KB * 1024];

void ef_code_load(void) {
    const size_t size = (size_t)(_ef_code_end - ef_code_area);
    memcpy(ef_code_area, ef_code_image, size);
    // The code went in through the data cache: write it to PSRAM, and drop what the instruction cache holds of that range.
    if (esp_cache_msync(ef_code_area, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA) != ESP_OK ||
        esp_cache_msync(ef_code_area, size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST) != ESP_OK) {
        esp_system_abort("ef_psram: cache sync failed");
    }
    ESP_EARLY_LOGI("rtcw", "%u bytes of code to PSRAM", (unsigned)size);
}

static void (*const first_constructor)(void) __attribute__((used, section(".init_array.00010"))) = ef_code_load;
