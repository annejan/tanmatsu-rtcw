// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// In place of code/sdl/sdl_snd.c: the engine mixes into a ring ahead of the
// play position, tpk_audio's task copies from it and moves the position on.
#include "qcommon/q_shared.h"
#include "client/snd_local.h"

#include "esp_heap_caps.h"
#include "ef_port.h"
#include "sdkconfig.h"
#include "tpk_audio.h"
#include "tpk_sdlog.h"

#if TPK_AUDIO_SAMPLE_RATE != EF_SOUND_RATE
#error "CONFIG_TPK_AUDIO_SAMPLE_RATE must be EF_SOUND_RATE"
#endif

#define RING_FRAMES 8192  // 372 ms; a power of two, as the mixer wants

static int16_t*     ring;
static volatile int position;  // in 16-bit samples
static volatile bool running;

// How far the engine has mixed, against how far the speaker is, in frames since the start. What it has not mixed is not played: the ring
// has old sound there. For the reports: how often the mixer came too late, and the least it was ahead.
static volatile uint32_t played, mixed;
static uint32_t          asked;  // "played" when the mixer asked for the position
static volatile uint32_t blocks, late_blocks, late_frames, least_ahead;
extern int               s_paintedtime, s_soundtime;
extern uint32_t          ef_sound_longest_us;

static void fill(int16_t* out, int frames) {
    if (!running || !ring || (tpk_audio_get_volume() == 0 && !ef_tour_on())) {  // a test run mixes as a game with sound does
        memset(out, 0, (size_t)frames * 4);
        return;
    }
    const int32_t ahead = (int32_t)(mixed - played);
    const int     good  = ahead <= 0 ? 0 : ahead < frames ? (int)ahead : frames;
    int           at = position, left = frames * 2;
    int16_t*      to = out;
    while (left > 0) {
        int n = RING_FRAMES * 2 - at;
        if (n > left) n = left;
        memcpy(to, ring + at, (size_t)n * 2);
        to += n, left -= n, at = (at + n) & (RING_FRAMES * 2 - 1);
    }
    if (good < frames) {
        memset(out + good * 2, 0, (size_t)(frames - good) * 4);
        late_blocks++, late_frames += frames - good;
    }
    if (ahead < (int32_t)least_ahead) least_ahead = ahead > 0 ? ahead : 0;
    blocks++, played += frames;
    position = at;
}
void ef_sound_start(void) { blocks = late_blocks = late_frames = 0, least_ahead = RING_FRAMES, ef_sound_longest_us = 0; }
void ef_sound_report(const char* part) {
    tpk_sdlog_printf("AUTORUN %s: sound: speaker %d, %u blocks of %d ms, the least mixed ahead %u ms; %u blocks came too late, %u ms of silence; the longest look after it %.1f ms\n",
                     part, tpk_audio_get_volume(), (unsigned)blocks, CONFIG_TPK_AUDIO_BLOCK_FRAMES * 1000 / EF_SOUND_RATE, (unsigned)(least_ahead * 1000 / EF_SOUND_RATE),
                     (unsigned)late_blocks, (unsigned)(late_frames * 1000 / EF_SOUND_RATE), ef_sound_longest_us / 1000.f);
}
int ef_sound_volume(int percent) { return ef_volume(percent); }

qboolean SNDDMA_Init(void) {
    static bool started;
    if (!ring) ring = heap_caps_calloc(RING_FRAMES, 4, MALLOC_CAP_SPIRAM);
    if (!ring) return qfalse;
    memset(ring, 0, RING_FRAMES * 4);
    position              = 0;
    dma.channels          = 2;
    dma.samples           = RING_FRAMES * 2;
    dma.fullsamples       = RING_FRAMES;
    dma.submission_chunk  = 1;
    dma.samplebits        = 16;
    dma.isfloat           = qfalse;
    dma.speed             = EF_SOUND_RATE;
    dma.buffer            = (byte*)ring;
    running               = true;
    if (!started) started = tpk_audio_start(fill) == ESP_OK;
    return started;
}
int  SNDDMA_GetDMAPos(void) {
    asked = played;
    return position;
}
void SNDDMA_Shutdown(void) { running = false; }
void SNDDMA_BeginPainting(void) {}
void SNDDMA_Submit(void) { mixed = asked + (uint32_t)(s_paintedtime - s_soundtime); }
void SNDDMA_Activate(void) {}

// No OpenAL: the engine then takes its own mixer.
qboolean S_AL_Init(soundInterface_t* si) {
    (void)si;
    return qfalse;
}
