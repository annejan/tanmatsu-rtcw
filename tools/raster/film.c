// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the pictures of a film cost: the engine's decoder (cl_cin.c) and the drawing (raster.c), in the simulator of the badge's processor.
// film <x.roq>. A turn of the simulator is the decoding (odd) or the drawing (even) of one picture.
#include "client/cl_cin.c"
#undef cin
#include "softgl_int.h"

int sgl_w = 400, sgl_h = 240, s_soundtime, s_rawend[MAX_RAW_STREAMS];
clientStatic_t cls;
clientConnection_t clc;
refexport_t re;
vm_t *uivm;
vec4_t colorBlack;
static cvar_t on = {.integer = 1};
cvar_t *cl_inGameVideo = &on;
static FILE *in;
static frame_t frame;
static state_t state;
static tri_t tri;
static uint16_t refs[MAX_BANDS], picture[400 * 240], keep[SGL_BAND_ROWS * SGL_MAX_W];
static uint16_t bands[2 * SGL_BAND_ROWS * SGL_MAX_W] __attribute__((aligned(64)));

static long call(long n, long a, long b) {
    register long a0 __asm__("a0") = a; register long a1 __asm__("a1") = b; register long a7 __asm__("a7") = n;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a7) : "memory");
    return a0;
}
const uint16_t *sgl_level(tex_t *t, int level) { return NULL; }
void sgl_finish(void) {}
uint32_t sgl_plat_us(void) { return 0; }
int CL_ScaledMilliseconds(void) { return s_soundtime * 1000 / 22050; }
float Cvar_VariableValue(const char *n) { return 1.6f; }
void S_Update(void) { s_soundtime = 1; }
void S_RawSamples(int stream, int samples, int rate, int width, int channels, const byte *data, float volume, int entity) {
    if (s_rawend[0] < s_soundtime) s_rawend[0] = s_soundtime;
    s_rawend[0] += samples;
}
long FS_ReadFile(const char *n, void **b) { return 1; }
long FS_FOpenFileRead(const char *n, fileHandle_t *f, qboolean u) { fseek(in, 0, SEEK_END); const long l = ftell(in); fseek(in, 0, SEEK_SET); *f = 1; return l; }
int FS_Read(void *b, int n, fileHandle_t f) { return fread(b, 1, n, in); }
void FS_FCloseFile(fileHandle_t f) {}
void Com_Printf(const char *f, ...) { va_list a; va_start(a, f), vprintf(f, a), va_end(a); }
void Com_DPrintf(const char *f, ...) {}
int Com_sprintf(char *to, int n, const char *f, ...) { va_list a; va_start(a, f); const int l = vsnprintf(to, n, f, a); va_end(a); return l; }
int Q_stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
int sgl_vector_light = 1, sgl_vector_fog = 1;
void Con_Close(void) {}
void Cbuf_ExecuteText(int w, const char *t) {}

int main(int argc, char **argv) {
    in = fopen(argv[1], "rb");
    call(140, (long)bands, (long)bands + sizeof bands);
    const int h = CIN_PlayCinematic("x.roq", 0, 0, 1, 1, CIN_silent * 0);
    if (h < 0) return 2;
    for (int n = 0, before = 0; cin_mem && n < 1000; n++) {
        const int had = cin_mem->pictures;
        s_soundtime += 919;
        call(130, 0, 0);
        const int s = CIN_RunCinematic(h);
        call(131, n * 2 + 1, ftell(in) - before);
        before = ftell(in);
        if (s == FMV_EOF || !cin_mem) break;
        if (cin_mem->pictures == had) continue;
        state = (state_t){.cmd = CMD_FILM, .sx0 = 0, .sx1 = 400, .sy0 = 35, .sy1 = 204};
        state.t0.lw = 9, state.t0.lh = 8, state.t0.data = (uint16_t *)cinTable[h].buf;
        frame = (frame_t){.tris = &tri, .states = &state, .refs = refs, .picture = picture};
        const int count = (sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS;
        const band_t band = {bands, bands + SGL_BAND_ROWS * SGL_MAX_W, keep};
        for (int b = 0; b <= count; b++) frame.first[b] = b;
        call(130, 0, 0);
        for (int b = 0; b < count; b++) sgl_draw_band(&frame, b, &band);
        call(131, n * 2 + 2, 400 * 169);
    }
    return 0;
}
