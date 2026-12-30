// The part of tpk_badge_hid's header that ef_pad.c needs, for the PC build.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    bool    valid;
    uint8_t lx, ly, rx, ry, lt, rt;
    bool    dpad_up, dpad_down, dpad_left, dpad_right;
    struct { unsigned a : 1, b : 1, x : 1, y : 1, l1 : 1, r1 : 1, l2 : 1, r2 : 1, select : 1, start : 1, l3 : 1, r3 : 1; } buttons;
} gamepad_report_t;
typedef struct { bool gamepad_seen; gamepad_report_t gamepad; } badge_hid_state_t;
