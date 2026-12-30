// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Room in flash for what the app copies to PSRAM. Filled after the link (psram/fill_image.py), so in a file of its own: no
// code may see that it is empty here.
#include <stdint.h>

#define IMAGE(name, kb) extern const uint8_t name[]; const uint8_t __attribute__((aligned(16))) name[(kb) * 1024] = {0};
IMAGE(ef_code_image, EF_CODE_KB)
IMAGE(ef_data_game_image, EF_DATA_GAME_KB)
IMAGE(ef_data_cgame_image, EF_DATA_CGAME_KB)
