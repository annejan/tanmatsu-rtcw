// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The part of OpenGL 1.1 (with two texture units) that Quake III's
// renderergl1 calls, for a machine without a GPU.
//
// A frame's triangles are collected first and drawn at the swap, in bands of
// SGL_BAND_ROWS rows. The colour and the depth of one band are in fast memory
// while it is drawn; there is no depth buffer for the whole picture. Two cores
// can draw bands of the same picture at the same time, and the engine can
// collect the next picture meanwhile.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SGL_BAND_ROWS 16
#define SGL_MAX_W 400
#define SGL_MAX_H 240

typedef struct sgl_stats {
    uint32_t tris, verts, states, verts1, refs;  // of the last finished frame
    uint32_t dropped;              // triangles without room, since the start
    uint32_t pixels;               // written
    uint32_t tex_bytes;            // in use
    uint32_t tex_failed;           // uploads without memory, since the start
    // Sums since the start, in microseconds: the engine's core drawing bands
    // and waiting for the other core at the end of a frame; core 1 drawing.
    uint32_t us_help, us_wait, us_raster;
    uint32_t frames;
    uint32_t unpacked, no_room;    // texels unpacked, and levels without room for it, since the start
    uint32_t in_use;               // bytes of the store that the last picture used
} sgl_stats_t;
extern sgl_stats_t sgl_stats;

// Memory and the second core: the platform has these.
void* sgl_plat_alloc(size_t size);       // large, slow memory is fine
void* sgl_plat_alloc_fast(size_t size);  // internal RAM, for the bands
void  sgl_plat_free(void* p);
size_t sgl_plat_store_kb(void);  // for unpacked copies of textures; 0: no packed textures
extern int sgl_pack_next;       // set by the engine: the next texture has smaller levels and never changes, pack it
// A texture as it lies in memory, so that a program on the PC can prepare them: no picture to unpack and make smaller at each load.
typedef struct { uint8_t fmt, lw, lh, levels, packed, none[3]; uint32_t bytes; } sgl_ready_t;
const void* sgl_ready_get(unsigned name, sgl_ready_t* head);        // the bytes of a texture, NULL: it has none
void*       sgl_ready_put(unsigned name, const sgl_ready_t* head);  // gives it this form; the caller fills in the bytes. NULL: no memory
uint32_t sgl_plat_us(void);  // a clock
// The calling core goes on with other work: for the counters of the chip.
enum { SGL_WORK_ENGINE, SGL_WORK_DRAW, SGL_WORK_WAIT, SGL_WORKS };
void  sgl_plat_work(int work);
void  sgl_plat_log_work(uint32_t frames);  // a frame's share since the last call
bool  sgl_plat_low(int level);  // little memory left: leave out the largest level of a texture (1), or two (2)
void  sgl_plat_kick(void);               // a frame waits: some worker calls sgl_work()
void  sgl_plat_wait(void);               // until sgl_plat_done() was called for it
void  sgl_plat_done(void);               // the last band is finished

// Picture buffers, RGB565, pitch = width.
uint16_t* sgl_plat_picture(void);             // an empty one to draw the next frame in
void      sgl_plat_present(uint16_t* picture);  // called by the core that finishes the frame

bool  sgl_init(int width, int height);
void  sgl_shutdown(void);
void  sgl_swap(void);       // hand the collected frame over, start a new one
void  sgl_finish(void);     // wait until the handed-over frame is drawn
// A small copy of a picture, for a saved game: SGL_THUMB_W x SGL_THUMB_H, RGB565, the first row at the top. sgl_thumb_arm() keeps
// the one that is being collected; sgl_thumb() gives that, or with `now` the last picture that was handed over.
#define SGL_THUMB_W 100
#define SGL_THUMB_H 60
void  sgl_thumb_arm(void);
bool  sgl_thumb(uint16_t* out, bool now);
void  sgl_work(int worker);  // draws bands of the frame in hand until none are left; worker 0 or 1
// Bytes and number of the textures in 4 bits, the others with smaller levels, and those with one level only.
uint32_t sgl_tex_bytes(uint32_t name, int* packed);
void  sgl_tex_sizes(uint32_t bytes[3], uint32_t number[3]);
// What is drawn between sgl_behind(true) and sgl_behind(false) shows only where nothing was drawn before it, whatever its depth, and has
// a depth of its own: a sky with clouds and mountains after the level that hides most of it. A band without a hole leaves it out.
void  sgl_behind(bool on);
// Fog by distance (GL_FOG). The surfaces that hide what is behind them are drawn without it; sgl_fog() then puts it over the picture of this
// scene from the depth of each pixel, once. What is drawn after it, and shows what is behind it, gets the fog at its corners.
void  sgl_fog(void);
// The sky has no depth: fog as at this distance over all that has none.
void  sgl_fog_sky(float distance);
// The texture that is bound becomes the engine's picture of fog volumes: s the way through the fog, t the depth in it. Of the picture only
// the curve is kept, n values of 0 to 1 (R_FogFactor()).
void  sgl_fog_curve(const float* curve, int n);
// A film's picture, 32 bits (red first), its sides powers of two, drawn w pixels wide and h high. It is read while the frame is drawn:
// sgl_finish() before it changes.
void  sgl_film(const uint8_t* rgba, int from_w, int from_h, int x, int y, int w, int h);
void* sgl_proc(const char* name);  // "glBindTexture" and so on; NULL when there is none
