// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>
// w and h: 4 or more, powers of two. out: w * h / 2 bytes.
void p4_pack(const uint8_t* rgba, int w, int h, bool alpha, uint8_t* out);
void p4_unpack(const uint8_t* in, int w, int h, bool alpha, uint16_t* out);
