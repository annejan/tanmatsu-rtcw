// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A USB gamepad. The input task looks at it 100 times a second (ef_pad_sample), so that a tap between two pictures is not
// lost; the engine's task makes events of it (ef_pad_frame).
//
// In the game its buttons are the engine's PAD0_ keys, with commands of the player's choice (main.c has the first ones),
// and its sticks are the engine's axes. In a menu, the console and the credits they are the keys that work there: the
// cross and the left stick are the arrow keys, A is Enter, B and Start are Escape, X is Backspace, L1 and R1 are Page Up
// and Page Down. Only when the menu for the controls waits for a key, they are PAD0_ keys there too.
#include "client/client.h"

#include <stdatomic.h>
#include "badge_hid_host.h"
#include "ef_port.h"
#include "ef_pad.h"

enum { A, B, X, Y, BACK, START, L3, R3, L1, R1, UP, DOWN, LEFT, RIGHT, L2, R2, BUTTONS };
static const short game_keys[BUTTONS] = {
    K_PAD0_A, K_PAD0_B, K_PAD0_X, K_PAD0_Y, K_PAD0_BACK, K_ESCAPE, K_PAD0_LEFTSTICK_CLICK, K_PAD0_RIGHTSTICK_CLICK,
    K_PAD0_LEFTSHOULDER, K_PAD0_RIGHTSHOULDER, K_PAD0_DPAD_UP, K_PAD0_DPAD_DOWN, K_PAD0_DPAD_LEFT, K_PAD0_DPAD_RIGHT,
    K_PAD0_LEFTTRIGGER, K_PAD0_RIGHTTRIGGER};
static const short menu_keys[BUTTONS] = {
    K_ENTER, K_ESCAPE, K_BACKSPACE, 0, K_ESCAPE, K_ESCAPE, 0, 0, K_PGUP, K_PGDN, K_UPARROW, K_DOWNARROW, K_LEFTARROW, K_RIGHTARROW, 0, 0};

#define TRIGGER   60    // of 255
#define STICK_KEY 70    // of 127: the left stick as arrow keys
#define DEAD      18    // of 127
#define REPEAT_FROM  450
#define REPEAT_EVERY 120

static atomic_uint now_down, pressed;  // the buttons as they are, and all that were down since the last picture
static atomic_uint sticks;             // four bytes

void ef_pad_sample(const badge_hid_state_t* st) {
    const gamepad_report_t* g = &st->gamepad;
    if (!st->gamepad_seen) {
        atomic_store(&now_down, 0);
        atomic_store(&sticks, 0x80808080u);
        return;
    }
    if (!g->valid) return;
    const unsigned b = g->buttons.a << A | g->buttons.b << B | g->buttons.x << X | g->buttons.y << Y | g->buttons.select << BACK |
                       g->buttons.start << START | g->buttons.l3 << L3 | g->buttons.r3 << R3 | g->buttons.l1 << L1 |
                       g->buttons.r1 << R1 | (unsigned)g->dpad_up << UP | (unsigned)g->dpad_down << DOWN |
                       (unsigned)g->dpad_left << LEFT | (unsigned)g->dpad_right << RIGHT |
                       (unsigned)(g->buttons.l2 || g->lt > TRIGGER) << L2 | (unsigned)(g->buttons.r2 || g->rt > TRIGGER) << R2;
    atomic_store(&now_down, b);
    atomic_fetch_or(&pressed, b);
    atomic_store(&sticks, (unsigned)g->lx | (unsigned)g->ly << 8 | (unsigned)g->rx << 16 | (unsigned)g->ry << 24);
}

// Round, and from 0 at the edge of the dead zone to all at the end.
static void stick(int axis, int x, int y, int out[4]) {
    float        a = x - 128, b = y - 128;
    const float  d = sqrtf(a * a + b * b);
    if (d <= DEAD) {
        out[axis] = out[axis + 1] = 0;
        return;
    }
    const float k = ((d > 127.f ? 127.f : d) - DEAD) * (32767.f / (127 - DEAD)) / d;
    out[axis] = (int)(a * k), out[axis + 1] = (int)(b * k);
}



void ef_pad_frame(void) {
    static short    sent[BUTTONS];   // what each button was sent as: a menu can come up while it is down
    static uint32_t next[BUTTONS];   // when it repeats
    static int      axes[4];
    const unsigned  now = atomic_load(&now_down);
    unsigned        hit = atomic_exchange(&pressed, 0) | now;
    const unsigned  s   = atomic_load(&sticks);
    const bool      menu = (Key_GetCatcher() & (KEYCATCH_UI | KEYCATCH_CONSOLE | KEYCATCH_MESSAGE)) != 0;
    const bool      raw  = menu && Cvar_VariableIntegerValue("ui_bindGrab");  // ui_controls2.cpp waits for the key to bind
    const uint32_t  time = Sys_Milliseconds();
    unsigned        held = now;

    if (menu && !raw && s != 0) {
        const int x = (int)(s & 255) - 128, y = (int)(s >> 8 & 255) - 128;
        unsigned  d = 0;
        if (abs(x) > abs(y)) d = x > STICK_KEY ? 1u << RIGHT : x < -STICK_KEY ? 1u << LEFT : 0;
        else d = y > STICK_KEY ? 1u << DOWN : y < -STICK_KEY ? 1u << UP : 0;
        held |= d, hit |= d;
    }
    for (int i = 0; i < BUTTONS; i++) {
        const bool down = held >> i & 1;
        if (sent[i] && !down) {
            Com_QueueEvent(0, SE_KEY, sent[i], qfalse, 0, NULL);
            sent[i] = 0;
        } else if (sent[i] && menu && i >= UP && i <= RIGHT && sent[i] == menu_keys[i] && (int32_t)(time - next[i]) >= 0) {
            Com_QueueEvent(0, SE_KEY, sent[i], qtrue, 0, NULL);
            next[i] = time + REPEAT_EVERY;
        } else if (!sent[i] && hit >> i & 1) {
            const int k = menu && !(raw && i != START) ? menu_keys[i] : game_keys[i];
            if (k == 0) continue;
            Com_QueueEvent(0, SE_KEY, k, qtrue, 0, NULL);
            if (k == K_BACKSPACE) Com_QueueEvent(0, SE_CHAR, 'h' - 'a' + 1, 0, 0, NULL);
            if (down) sent[i] = k, next[i] = time + REPEAT_FROM;
            else Com_QueueEvent(0, SE_KEY, k, qfalse, 0, NULL);
        }
    }
    int to[4] = {0};
    if (!menu && s != 0) {
        stick(0, s & 255, s >> 8 & 255, to);
        stick(2, s >> 16 & 255, s >> 24, to);
    }
    for (int i = 0; i < 4; i++) {
        if (to[i] != axes[i]) Com_QueueEvent(0, SE_JOYSTICK_AXIS, i, to[i], 0, NULL);
        axes[i] = to[i];
    }
}
