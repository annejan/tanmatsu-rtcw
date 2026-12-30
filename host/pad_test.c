// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The made-up gamepad of components/engine/port/ef_usb_test.c, without the USB decoder: for the PC build.
#include <stdlib.h>
#include <string.h>
#include "badge_hid_host.h"
#include "ef_port.h"
#include "ef_pad.h"

static badge_hid_state_t state;

bool ef_usb_test_pad(const char* what) {
    char text[80], *next = text;
    gamepad_report_t g = {.valid = true, .lx = 128, .ly = 128, .rx = 128, .ry = 128};
    strncpy(text, what, sizeof text - 1), text[sizeof text - 1] = '\0';
    for (char* w; (w = strsep(&next, "+")) != NULL;) {
        const int v = strchr(w, '=') ? atoi(strchr(w, '=') + 1) : 0;
        if (*w == '\0') continue;
#define BUTTON(name, field) else if (!strcmp(w, name)) g.field = 1;
#define AXIS(name, field) else if (!strncmp(w, name, 3)) g.field = v;
        BUTTON("A", buttons.a) BUTTON("B", buttons.b) BUTTON("X", buttons.x) BUTTON("Y", buttons.y) BUTTON("L1", buttons.l1) BUTTON("R1", buttons.r1)
        BUTTON("BACK", buttons.select) BUTTON("START", buttons.start) BUTTON("L3", buttons.l3) BUTTON("R3", buttons.r3)
        BUTTON("UP", dpad_up) BUTTON("DOWN", dpad_down) BUTTON("LEFT", dpad_left) BUTTON("RIGHT", dpad_right)
        AXIS("LX=", lx) AXIS("LY=", ly) AXIS("RX=", rx) AXIS("RY=", ry) AXIS("LT=", lt) AXIS("RT=", rt)
        else return false;
    }
    state.gamepad_seen = true, state.gamepad = g;
    ef_pad_sample(&state);
    return true;
}
bool ef_usb_test_on(void) { return state.gamepad_seen; }
