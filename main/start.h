// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Marks for each step of the start, in RTC memory, and a limit on how long a
// step may take. The drivers of the panel and of the I2C bus have waits
// without an end, no watchdog looks at them, and until the first picture the
// panel keeps the launcher's blue: a start that hangs there looks like a crash
// and leaves nothing behind.
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    EF_STEP_ENTRY = 1,  // the first instruction of the app, before ESP-IDF's start
    EF_STEP_MAIN,       // app_main() runs
    EF_STEP_SETTINGS,   // the launcher's settings in flash
    EF_STEP_BADGE,      // bsp_device_initialize(): I2C, panel, keys, sound, sensors
    EF_STEP_CARD,       // the SD card
    EF_STEP_REPORT,     // writes what the last run left
    EF_STEP_ENGINE,     // the engine's task; from here on the port kit's stall detector looks
    EF_STEP_RUNNING,    // the start is over
};

// At its address in RTC memory a debugger can read it while the badge hangs.
// Without the magic number no instruction of this app ran since the launcher.
typedef struct {
    uint32_t magic;  // EF_START_MAGIC
    uint32_t step;   // the step that runs, or ran last
    uint32_t hung;   // EF_START_HUNG: the limit ended the last start in `step`
    uint32_t app;    // the first four bytes of the ELF's SHA-256
    uint32_t mepc, ra, state;  // of the main task when the limit came
    uint32_t code[16];         // code addresses on its stack
} ef_start_t;

#define EF_START_MAGIC 0x54534645u  // "EFST"
#define EF_START_HUNG  0x474e5548u  // "HUNG"

extern ef_start_t ef_start;

// First thing in app_main(). True when the last start hung: this one is only
// for the report.
bool ef_start_begin(void);

// The next step begins. The limit counts from here, 20 seconds.
void ef_start_step(uint32_t step);

// This start only reports: if it hangs too the badge goes to the launcher.
void ef_start_reporting(void);

// Logs where the last start hung, if it did.
void ef_start_report(void);
