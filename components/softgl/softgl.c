// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The GL calls: state, textures, transform and clipping. See softgl.h.
//
// Not here, because the port never turns them on: stencil (cg_shadows 2),
// lines and wire frames (r_showtris), reading depth back (r_flares).

#include <GL/gl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "softgl_int.h"
#include "pack4.h"

int ef_part(int part);  // components/engine/port/ef_ticks.c: the split of the engine core's time
#define EF_DRAW 9       // as in its ef_port.h

#ifndef GL_TEXTURE0_ARB
#define GL_TEXTURE0_ARB 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_MAX_TEXTURE_UNITS_ARB
#define GL_MAX_TEXTURE_UNITS_ARB 0x84E2
#endif

#define MAX_TEX   2048
#define MAX_BATCH 2048  // vertices of one locked array; the engine has 1000

sgl_stats_t sgl_stats;
int sgl_w, sgl_h;

static frame_t  frames[2];
static frame_t* cur;       // being collected
static frame_t* drawing;   // handed over
static bool     in_flight;
static band_t   bands[2];
static atomic_int  next_band, bands_left;
static atomic_bool binned;
static atomic_flag binning = ATOMIC_FLAG_INIT;
static atomic_uint pixel_count;

static tex_t* textures[MAX_TEX];
static tex_t  white;  // for names that were never uploaded

typedef struct { float m[16]; } mat_t;
static struct {
    mat_t  mv[8], pr[4], mvp;
    int    mvi, pri;
    bool   mvp_dirty, on_projection;
    int    unit, client_unit;
    GLuint bound[2];
    bool   tex_on[2], tc_on[2], colour_on;
    GLenum env[2];
    GLenum blend_src, blend_dst, depth_func, alpha_func, cull_face;
    float  alpha_ref;
    bool   blend, depth_test, depth_mask, alpha_test, cull, scissor_test, clip_plane, poly_offset;
    bool   colour_mask, behind;
    bool   fog, fogged;  // fogged: this scene's sgl_fog() has been
    int    fog_mode;
    float  fog_colour[3], fog_density, fog_start, fog_end;
    const fog_t* fog_now;  // of sgl_fog()
    float  offset_factor, offset_units;
    float  range0, range1;
    int    vp[4], sc[4];
    float  clip[4];  // in eye space
    uint32_t colour;
    float  clear[4];
    const uint8_t *vptr, *cptr, *tptr[2];
    int    vstride, cstride, tstride[2];
} gl;

// The locked arrays, transformed once for all their passes.
static struct {
    bool  locked, done, seen;  // seen: look()'s list is of these arrays
    int   count;
} lock;
typedef struct { float x, y, z, w, p; } clip_t;  // p: distance to the clip plane
#define MAX_SEEN 2048
static clip_t  clipv[MAX_BATCH];
static uint8_t out[MAX_BATCH];
static pos_t   flat[MAX_BATCH];   // on the screen
static uint16_t place[MAX_BATCH];  // where a vertex of the array lies in the picture's list, plus 1, counted from the batch's first
enum { OUT_L = 1, OUT_R = 2, OUT_B = 4, OUT_T = 8, OUT_N = 16, OUT_P = 32, OUT_F = 64 };

// --- matrices ---------------------------------------------------------------

static mat_t* top(void) { return gl.on_projection ? &gl.pr[gl.pri] : &gl.mv[gl.mvi]; }

static void mul(mat_t* o, const mat_t* a, const mat_t* b) {
    mat_t r;
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i < 4; i++) {
            r.m[c * 4 + i] = a->m[i] * b->m[c * 4] + a->m[4 + i] * b->m[c * 4 + 1] + a->m[8 + i] * b->m[c * 4 + 2] +
                             a->m[12 + i] * b->m[c * 4 + 3];
        }
    }
    *o = r;
}
static void changed(void) { gl.mvp_dirty = true, lock.done = false; }

static void g_MatrixMode(GLenum m) { gl.on_projection = m == GL_PROJECTION; }
static void g_LoadMatrixf(const GLfloat* m) { memcpy(top()->m, m, sizeof(mat_t)), changed(); }
static void g_LoadIdentity(void) {
    static const mat_t id = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    *top() = id, changed();
}
static void g_PushMatrix(void) {
    if (gl.on_projection) {
        if (gl.pri < 3) gl.pr[gl.pri + 1] = gl.pr[gl.pri], gl.pri++;
    } else if (gl.mvi < 7) {
        gl.mv[gl.mvi + 1] = gl.mv[gl.mvi], gl.mvi++;
    }
}
static void g_PopMatrix(void) {
    if (gl.on_projection) {
        if (gl.pri) gl.pri--;
    } else if (gl.mvi) {
        gl.mvi--;
    }
    changed();
}
static void g_Translatef(GLfloat x, GLfloat y, GLfloat z) {
    mat_t t = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1}};
    mul(top(), top(), &t), changed();
}
static void g_Ortho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) {
    const float rl = 1.f / (float)(r - l), tb = 1.f / (float)(t - b), fn = 1.f / (float)(f - n);
    mat_t o = {{2 * rl, 0, 0, 0, 0, 2 * tb, 0, 0, 0, 0, -2 * fn, 0, -(float)(r + l) * rl, -(float)(t + b) * tb,
                -(float)(f + n) * fn, 1}};
    mul(top(), top(), &o), changed();
}

// --- state ------------------------------------------------------------------

static void enable(GLenum cap, bool on) {
    switch (cap) {
        case GL_BLEND: gl.blend = on; break;
        case GL_DEPTH_TEST: gl.depth_test = on; break;
        case GL_ALPHA_TEST: gl.alpha_test = on; break;
        case GL_CULL_FACE: gl.cull = on; break;
        case GL_SCISSOR_TEST: gl.scissor_test = on; break;
        case GL_TEXTURE_2D: gl.tex_on[gl.unit] = on; break;
        case GL_CLIP_PLANE0: gl.clip_plane = on, lock.done = false; break;
        case GL_POLYGON_OFFSET_FILL: gl.poly_offset = on; break;
        case GL_FOG: gl.fog = on; break;
        default: break;
    }
}
static void g_Enable(GLenum cap) { enable(cap, true); }
static void g_Disable(GLenum cap) { enable(cap, false); }
static void g_BlendFunc(GLenum s, GLenum d) { gl.blend_src = s, gl.blend_dst = d; }
static void g_DepthFunc(GLenum f) { gl.depth_func = f; }
static void g_DepthMask(GLboolean on) { gl.depth_mask = on; }
static void g_DepthRange(GLclampd a, GLclampd b) { gl.range0 = (float)a, gl.range1 = (float)b; }
static void g_AlphaFunc(GLenum f, GLclampf r) { gl.alpha_func = f, gl.alpha_ref = r; }
static void g_CullFace(GLenum f) { gl.cull_face = f; }
static void g_PolygonOffset(GLfloat f, GLfloat u) { gl.offset_factor = f, gl.offset_units = u; }
static void g_Fogf(GLenum n, GLfloat v) {
    if (n == GL_FOG_DENSITY) gl.fog_density = v;
    if (n == GL_FOG_START) gl.fog_start = v;
    if (n == GL_FOG_END) gl.fog_end = v;
}
static void g_Fogi(GLenum n, GLint v) { if (n == GL_FOG_MODE) gl.fog_mode = v; }
static void g_Fogfv(GLenum n, const GLfloat* v) { if (n == GL_FOG_COLOR) memcpy(gl.fog_colour, v, sizeof gl.fog_colour); }
static void g_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { (void)a, gl.colour_mask = r || g || b; }
static void g_Viewport(GLint x, GLint y, GLsizei w, GLsizei h) {
    gl.vp[0] = x, gl.vp[1] = y, gl.vp[2] = w, gl.vp[3] = h, lock.done = false;
}
static void g_Scissor(GLint x, GLint y, GLsizei w, GLsizei h) { gl.sc[0] = x, gl.sc[1] = y, gl.sc[2] = w, gl.sc[3] = h; }
static void g_ClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) {
    gl.clear[0] = r, gl.clear[1] = g, gl.clear[2] = b, gl.clear[3] = a;
}
static void g_ClipPlane(GLenum p, const GLdouble* eq) {
    // Given in the space of the current model-view matrix, which is a rotation
    // with a move (the engine's s_flipMatrix): to eye space with its inverse
    // transposed.
    (void)p;
    const float* m = gl.mv[gl.mvi].m;
    const float  e[4] = {(float)eq[0], (float)eq[1], (float)eq[2], (float)eq[3]};
    for (int i = 0; i < 3; i++) gl.clip[i] = m[i] * e[0] + m[4 + i] * e[1] + m[8 + i] * e[2];
    gl.clip[3] = e[3] - (gl.clip[0] * m[12] + gl.clip[1] * m[13] + gl.clip[2] * m[14]);
    lock.done = false;
}
static void g_ActiveTexture(GLenum t) { gl.unit = t == GL_TEXTURE0_ARB + 1; }
static void g_ClientActiveTexture(GLenum t) { gl.client_unit = t == GL_TEXTURE0_ARB + 1; }
static void g_TexEnvf(GLenum t, GLenum n, GLfloat v) {
    (void)t;
    if (n == GL_TEXTURE_ENV_MODE) gl.env[gl.unit] = (GLenum)v;
}
static void client(GLenum a, bool on) {
    if (a == GL_COLOR_ARRAY) gl.colour_on = on;
    if (a == GL_TEXTURE_COORD_ARRAY) gl.tc_on[gl.client_unit] = on;
}
static void g_EnableClientState(GLenum a) { client(a, true); }
static void g_DisableClientState(GLenum a) { client(a, false); }
static void g_VertexPointer(GLint n, GLenum t, GLsizei s, const GLvoid* p) {
    (void)n, (void)t;
    gl.vptr = p, gl.vstride = s ? s : 12, lock.done = false;
}
static void g_ColorPointer(GLint n, GLenum t, GLsizei s, const GLvoid* p) {
    (void)n, (void)t;
    gl.cptr = p, gl.cstride = s ? s : 4;
}
static void g_TexCoordPointer(GLint n, GLenum t, GLsizei s, const GLvoid* p) {
    (void)n, (void)t;
    gl.tptr[gl.client_unit] = p, gl.tstride[gl.client_unit] = s ? s : 8;
}
static uint32_t colour4(float r, float g, float b, float a) {
    const float v[4] = {r, g, b, a};
    uint32_t o = 0;
    for (int i = 0; i < 4; i++) {
        const float x = v[i] <= 0.f ? 0.f : v[i] >= 1.f ? 255.f : v[i] * 255.f + .5f;
        o |= (uint32_t)x << (i * 8);
    }
    return o;
}
static void g_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { gl.colour = colour4(r, g, b, a); }
static void g_Color3f(GLfloat r, GLfloat g, GLfloat b) { gl.colour = colour4(r, g, b, 1.f); }
static void g_Color4ubv(const GLubyte* c) { memcpy(&gl.colour, c, 4); }

// --- textures ---------------------------------------------------------------

static void g_GenTextures(GLsizei n, GLuint* names) {
    static GLuint at = 1;
    for (int i = 0; i < n; i++) {
        names[i] = 0;
        for (int tries = 0; tries < MAX_TEX; tries++) {
            if (at >= MAX_TEX) at = 1;
            if (!textures[at]) {
                textures[at] = calloc(1, sizeof(tex_t));
                if (!textures[at]) return;  // number 0: nothing is drawn with it
                names[i] = at++;
                break;
            }
            at++;
        }
    }
}
static void drop_all(tex_t* t);
static void free_data(tex_t* t) {
    if (t->data) {
        sgl_stats.tex_bytes -= t->bytes;
        drop_all(t);
        sgl_plat_free(t->data);
        t->data = NULL;
    }
}
static void g_DeleteTextures(GLsizei n, const GLuint* names) {
    sgl_finish();
    for (int i = 0; i < n; i++) {
        if (names[i] && names[i] < MAX_TEX && textures[names[i]]) {
            free_data(textures[names[i]]);
            free(textures[names[i]]);
            textures[names[i]] = NULL;
        }
    }
}
static void g_BindTexture(GLenum target, GLuint name) { (void)target, gl.bound[gl.unit] = name; }
static tex_t* bound(int unit) {
    const GLuint n = gl.bound[unit];
    return n < MAX_TEX ? textures[n] : NULL;
}
static int log2i(int v) {
    int l = 0;
    while (1 << (l + 1) <= v) l++;
    return l;
}
static void store(tex_t* t, int level, int x0, int y0, int w, int h, const uint8_t* src) {
    t->edge = 0;
    const int lw = t->lw > level ? t->lw - level : 0;
    if (level < t->packed) {
        p4_pack(src, w, h, t->fmt == FMT_4444, (uint8_t*)(t->data + sgl_offset(t, level)));
        return;
    }
    for (int y = 0; y < h; y++) {
        uint16_t* d = t->data + sgl_offset(t, level) + ((uint32_t)(y0 + y) << lw) + x0;
        for (int x = 0; x < w; x++, src += 4) {
            // Rounded down: light stays below 1, and white is white.
            d[x] = t->fmt == FMT_565 ? (src[0] >> 3) << 11 | (src[1] >> 2) << 5 | src[2] >> 3
                                     : (src[0] >> 4) << 12 | (src[1] >> 4) << 8 | (src[2] >> 4) << 4 | src[3] >> 4;
        }
    }
}
// --- the store of unpacked levels --------------------------------------------
//
// Units of 512 bytes. A new level takes the place of the oldest ones, but never of one that this picture has used: the other
// core may be reading it.

#define UNIT 512
#define MOST_UNITS 4096
#define MOST_LEVELS 1024
typedef struct { tex_t* t; uint32_t used; uint16_t first, units; uint8_t level; } copy_t;
static uint8_t*    store_mem;
static uint32_t    store_units, picture_no = 1;
static uint16_t*   unit_copy;  // which copy lies there, plus 1
static copy_t*     copies;
static uint32_t    next_copy;
static atomic_flag store_lock = ATOMIC_FLAG_INIT;
int sgl_pack_next;

static void drop(copy_t* c) {
    c->t->at[c->level] = 0;
    memset(unit_copy + c->first, 0, c->units * sizeof *unit_copy);
    c->t = NULL;
}

static void drop_all(tex_t* t) {
    for (int l = 0; l < t->packed; l++) if (t->at[l]) drop(&copies[t->at[l] - 1]);
    t->packed = 0;
}

// The sizes are powers of two and a copy begins at a multiple of its size, so the store does not break up. The place whose
// newest copy is the oldest goes. Small ones keep to the first quarter: spread over all of it they would stand in the way of
// the large ones.
#define SMALL 16
static copy_t* room(uint32_t units) {
    uint32_t best = picture_no, first = store_units;
    const uint32_t begin = units < SMALL ? 0 : store_units / 4, end = units < SMALL ? store_units / 4 : store_units;
    for (uint32_t at = begin; at + units <= end; at += units) {
        uint32_t newest = 0;
        for (uint32_t u = at; u < at + units && newest < best;) {
            const copy_t* c = unit_copy[u] ? &copies[unit_copy[u] - 1] : NULL;
            if (c && c->used > newest) newest = c->used;
            u = c ? (uint32_t)c->first + c->units : u + 1;
        }
        if (newest < best) best = newest, first = at;
        if (!best) break;
    }
    if (first == store_units) return NULL;
    for (uint32_t u = first; u < first + units; u++) if (unit_copy[u]) drop(&copies[unit_copy[u] - 1]);
    for (int i = 0; i < MOST_LEVELS; i++) {
        copy_t* c = &copies[next_copy++ % MOST_LEVELS];
        if (c->t) continue;
        c->first = (uint16_t)first, c->units = (uint16_t)units;
        for (uint32_t u = first; u < first + units; u++) unit_copy[u] = (uint16_t)(c - copies + 1);
        return c;
    }
    return NULL;
}

const uint16_t* sgl_level(tex_t* t, int level) {
    if (level >= t->packed) return t->data + sgl_offset(t, level);
    uint32_t at = t->at[level];
    if (at && copies[at - 1].used == picture_no) return (uint16_t*)(store_mem + (size_t)copies[at - 1].first * UNIT);
    while (atomic_flag_test_and_set_explicit(&store_lock, memory_order_acquire)) {}
    const uint16_t* out = NULL;
    at = t->at[level];
    if (!at) {
        const int w = 1 << (t->lw - level), h = 1 << (t->lh - level);
        copy_t* c = room(((uint32_t)w * h * 2 + UNIT - 1) / UNIT);
        if (c) {
            c->t = t, c->level = (uint8_t)level;
            p4_unpack((const uint8_t*)(t->data + sgl_offset(t, level)), w, h, t->fmt == FMT_4444, (uint16_t*)(store_mem + (size_t)c->first * UNIT));
            sgl_stats.unpacked += w * h;
            at = (uint32_t)(c - copies) + 1;
            t->at[level] = (uint16_t)at;
        } else {
            sgl_stats.no_room++;
        }
    }
    if (at) {
        if (copies[at - 1].used != picture_no) sgl_stats.in_use += copies[at - 1].units * UNIT;
        copies[at - 1].used = picture_no, out = (uint16_t*)(store_mem + (size_t)copies[at - 1].first * UNIT);
    }
    atomic_flag_clear_explicit(&store_lock, memory_order_release);
    return out;
}

static bool has_alpha(GLint f) {
    switch (f) {
        case 4: case GL_RGBA: case GL_RGBA4: case GL_RGBA8: case GL_RGB5_A1: case GL_LUMINANCE_ALPHA:
        case GL_LUMINANCE8_ALPHA8: case GL_LUMINANCE16_ALPHA16:
            return true;
        default:
            return false;
    }
}
static void g_TexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                         GLenum type, const GLvoid* px) {
    (void)target, (void)border, (void)type;
    tex_t* t = bound(gl.unit);
    if (!t || level >= MAX_LEVELS || format != GL_RGBA) {
        return;
    }
    if (level == 0) {
        t->skip = 0;
    } else if (t->data && t->levels == 1 && t->skip + 1 == level && level <= 2 && t->lw > 4 && t->lh > 4 &&
               sgl_plat_low(level)) {
        // Little memory left: this level becomes the largest, half the size.
        sgl_finish();
        free_data(t);
        t->skip = level;
    }
    level -= t->skip;
    if (level == 0) {
        const int fmt = has_alpha(internal) ? FMT_4444 : FMT_565, lw = log2i(w), lh = log2i(h);
        sgl_finish();
        // Not the smallest: the light of a shot (16 x 16) needs its edge of zeros, see sgl_edge(),.
        const bool pack = sgl_pack_next && store_units && lw + lh > 8 && lw > 2 && lh > 2;
        if (t->fmt != fmt || t->lw != lw || t->lh != lh || !t->data || t->packed || pack) {
            free_data(t);
            t->fmt = fmt, t->lw = lw, t->lh = lh;
        }
        t->levels = 1;
        if (!t->data) {
            // Room for the smaller levels is taken with the first of them.
            // Levels of more than 64 texels in 4 bits: the room for all at once.
            t->bytes = (uint32_t)w * h * 2;
            if (pack) {
                while (t->packed < PACKED_LEVELS && lw - t->packed + lh - t->packed > 6 && lw - t->packed > 1 && lh - t->packed > 1) t->packed++;
                t->bytes = sgl_offset(t, (lw > lh ? lw : lh) + 1) * 2;
            }
            t->data  = sgl_plat_alloc(t->bytes);
            if (!t->data) {
                t->packed = 0;
                sgl_stats.tex_failed++;
                return;
            }
            sgl_stats.tex_bytes += t->bytes;
        }
    } else if (!t->data) {
        return;
    } else if (level == 1 && !t->packed) {
        const uint32_t texels = sgl_offset(t, (t->lw > t->lh ? t->lw : t->lh) + 1);
        if (t->bytes != texels * 2) {
            uint16_t* bigger = sgl_plat_alloc(texels * 2);
            if (!bigger) {
                sgl_stats.tex_failed++;
                return;
            }
            sgl_finish();
            memcpy(bigger, t->data, t->bytes);
            free_data(t);
            t->data = bigger, t->bytes = texels * 2;
            sgl_stats.tex_bytes += t->bytes;
        }
    } else if (t->bytes <= sgl_offset(t, level) * 2) {
        return;
    }
    if (px) store(t, level, 0, 0, w, h, px);
    t->levels = level + 1;
}
const void* sgl_ready_get(unsigned name, sgl_ready_t* head) {
    const tex_t* t = name < MAX_TEX ? textures[name] : NULL;
    if (!t || !t->data) return NULL;
    *head = (sgl_ready_t){t->fmt, t->lw, t->lh, t->levels, t->packed, {0}, t->bytes};
    return t->data;
}
void* sgl_ready_put(unsigned name, const sgl_ready_t* head) {
    tex_t* t = name < MAX_TEX ? textures[name] : NULL;
    if (!t || (head->packed && !store_units)) return NULL;
    sgl_finish();
    free_data(t);
    t->data = sgl_plat_alloc(head->bytes);
    if (!t->data) {
        sgl_stats.tex_failed++;
        return NULL;
    }
    t->fmt = head->fmt, t->lw = head->lw, t->lh = head->lh, t->levels = head->levels, t->packed = head->packed, t->skip = t->edge = 0;
    t->bytes = head->bytes;
    sgl_stats.tex_bytes += t->bytes;
    return t->data;
}
static void g_TexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                            GLenum type, const GLvoid* px) {
    (void)target, (void)type;
    tex_t* t = bound(gl.unit);
    if (t && t->skip == 0 && t->data && level < t->levels && format == GL_RGBA) {
        sgl_finish();
        store(t, level, x, y, w, h, px);
    }
}
static void g_TexParameterf(GLenum target, GLenum name, GLfloat v) {
    (void)target;
    tex_t* t = bound(gl.unit);
    const GLenum e = (GLenum)v;
    if (!t) return;
    if (name == GL_TEXTURE_WRAP_S) t->clamp = e == GL_CLAMP || e == GL_CLAMP_TO_EDGE;
    if (name == GL_TEXTURE_MAG_FILTER) t->linear = e == GL_LINEAR;
    if (name == GL_TEXTURE_MIN_FILTER) t->mipped = e != GL_LINEAR && e != GL_NEAREST;
}
static void g_TexParameteri(GLenum target, GLenum name, GLint v) { g_TexParameterf(target, name, (GLfloat)v); }

// --- triangles --------------------------------------------------------------

static int factor(GLenum f) {
    switch (f) {
        case GL_ZERO: return 0;
        case GL_ONE: return 1;
        case GL_SRC_COLOR: return 2;
        case GL_ONE_MINUS_SRC_COLOR: return 3;
        case GL_DST_COLOR: return 4;
        case GL_ONE_MINUS_DST_COLOR: return 5;
        case GL_SRC_ALPHA: return 6;
        case GL_ONE_MINUS_SRC_ALPHA: return 7;
        case GL_DST_ALPHA: return 8;
        case GL_ONE_MINUS_DST_ALPHA: return 9;
        default: return 10;
    }
}

static void scissor_of(state_t* s) {
    int x0 = 0, y0 = 0, x1 = sgl_w, y1 = sgl_h;
    if (gl.scissor_test) {
        x0 = gl.sc[0], x1 = x0 + gl.sc[2], y1 = sgl_h - gl.sc[1], y0 = y1 - gl.sc[3];
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > sgl_w) x1 = sgl_w;
        if (y1 > sgl_h) y1 = sgl_h;
    }
    s->sx0 = x0, s->sy0 = y0, s->sx1 = x1, s->sy1 = y1;
}

// False: nothing would show.
static bool state_of(state_t* s, bool tc0, bool tc1) {
    memset(s, 0, sizeof *s);
    s->cmd = CMD_TRIS;
    scissor_of(s);
    if (s->sx0 >= s->sx1 || s->sy0 >= s->sy1 || !gl.colour_mask) {
        return false;
    }
    s->blend = BL_OPAQUE;
    if (gl.blend) {
        const GLenum a = gl.blend_src, b = gl.blend_dst;
        s->src = factor(a), s->dst = factor(b);
        s->blend = BL_GENERIC;
        if (a == GL_ONE && b == GL_ZERO) s->blend = BL_OPAQUE;
        if (a == GL_ONE && b == GL_ONE) s->blend = BL_ADD;
        if (a == GL_SRC_ALPHA && b == GL_ONE_MINUS_SRC_ALPHA) s->blend = BL_ALPHA;
        if ((a == GL_DST_COLOR && b == GL_ZERO) || (a == GL_ZERO && b == GL_SRC_COLOR)) s->blend = BL_FILTER;
        if (a == GL_ZERO && b == GL_ONE_MINUS_SRC_COLOR) s->blend = BL_DARK;
        if (a == GL_DST_COLOR && b == GL_ONE_MINUS_DST_ALPHA) s->blend = BL_FILTER;  // the picture's alpha is 1
        if (a == GL_DST_COLOR && b == GL_ONE) s->blend = BL_LIGHT;
        if (a == GL_DST_COLOR && b == GL_SRC_COLOR) s->blend = BL_TWICE;
        if (a == GL_DST_COLOR && b == GL_SRC_ALPHA) s->blend = BL_GLOSS;
        if (a == GL_ONE_MINUS_SRC_ALPHA && b == GL_SRC_ALPHA) s->blend = BL_UNDER;
        if ((a == GL_ONE && b == GL_ONE_MINUS_SRC_COLOR) || (a == GL_ONE_MINUS_DST_COLOR && b == GL_ONE)) s->blend = BL_SCREEN;
        if (a == GL_SRC_ALPHA && b == GL_ONE_MINUS_SRC_COLOR) s->blend = BL_MIST;
        if (a == GL_SRC_ALPHA && b == GL_ONE) s->blend = BL_SHINE;
        if (a == GL_ONE && b == GL_SRC_ALPHA) s->blend = BL_COAT;
        if (a == GL_ZERO && b == GL_ONE) return false;
    }
    s->atest = !gl.alpha_test ? AT_NONE : gl.alpha_func == GL_GREATER ? AT_GT0 : gl.alpha_func == GL_LESS ? AT_LT80 : AT_GE80;
    s->ztest  = gl.depth_test;
    s->zequal = gl.depth_func == GL_EQUAL;
    s->zwrite = gl.depth_test && gl.depth_mask;
    if (s->atest == AT_GT0 && s->blend == BL_ALPHA && !s->zwrite) s->atest = AT_NONE;  // what the test leaves out would not show
    // The engine uses three ranges: all, the near part (the gun in the hand)
    // and the far end (the sky). In 1/w: all, 16 times nearer, and 0.
    s->zscale = gl.range0 >= 1.f ? 0.f : gl.range1 <= .5f ? 16.f : 1.f;
    if (gl.pr[gl.pri].m[15] != 0.f) {
        s->zscale = 1024.f;  // an orthographic projection: the 2D pictures, nearer than all
    }
    if (gl.poly_offset) {
        s->zscale *= 1.f + 1.f / 512;
    }
    if (gl.behind && !s->ztest) s->ztest = true, s->zequal = s->zwrite = false, s->zscale = 0.f;
    if (tc0 && gl.tex_on[0]) {
        tex_t* t = bound(0);
        if (t && t->data && t->clamp && !t->edge) t->edge = sgl_edge(t);
        s->tex0 = t && t->data ? t : &white;
        s->t0   = *s->tex0;
        if (s->blend == BL_OPAQUE && s->t0.fmt == FMT_565) s->atest = AT_NONE;
    }
    if (tc1 && gl.tex_on[1]) {
        const tex_t* t = bound(1);
        s->tex1 = t && t->data ? t : &white;
        s->t1   = *s->tex1;
        switch (gl.env[1]) {
            case GL_REPLACE: s->env1 = ENV_REPLACE; break;
            case GL_ADD: s->env1 = ENV_ADD; break;
            case GL_DECAL: s->env1 = ENV_DECAL; break;
            // Light maps are the only clamped pictures without smaller levels
            // that the engine puts on the second unit.
            default: s->env1 = !s->t1.mipped && s->t1.clamp && s->t1.fmt == FMT_565 ? ENV_LIGHTMAP : ENV_MODULATE;
        }
    }
    if (s->tex0 && s->t0.fmt == FMT_FOG && s->blend != BL_ALPHA) return false;
    s->opaque = s->blend == BL_OPAQUE && s->atest == AT_NONE && s->ztest && s->zwrite && !s->zequal;
    return true;
}

static bool add_state(const state_t* s) {
    if (cur->nstates >= MAX_STATES) {
        return false;
    }
    cur->states[cur->nstates] = *s;
    cur->states[cur->nstates++].kind = sgl_kind_of(s);
    return true;
}

static inline float max3(float a, float b, float c) { return a > b ? (a > c ? a : c) : b > c ? b : c; }
// Two steps in each doubling of 1/w, from 1 in 2^30 to 4.
static inline uint8_t near_of(float iw) {
    union { float f; uint32_t u; } v = {iw};
    const int n = (int)(v.u >> 22) - ((127 - 30) << 1);
    return (uint8_t)(n < 1 ? 1 : n > SGL_NEAR ? SGL_NEAR : n);
}

// The bands of a triangle; false: it has no pixel, as many of a far curve or a small model.
static bool bands_of(const state_t* s, const pos_t* a, const pos_t* b, const pos_t* c, int* b0, int* b1) {
    float lo = a->y < b->y ? a->y : b->y, hi = a->y < b->y ? b->y : a->y;
    if (c->y < lo) lo = c->y;
    if (c->y > hi) hi = c->y;
    if (hi <= s->sy0 || lo >= s->sy1) return false;
    const int y0 = lo <= s->sy0 ? s->sy0 : (int)(lo + .5f), y1 = hi >= s->sy1 ? s->sy1 : (int)(hi + .5f);
    if (y0 >= y1) return false;  // between two rows' centres
    lo = a->x < b->x ? a->x : b->x, hi = a->x < b->x ? b->x : a->x;
    if (c->x < lo) lo = c->x;
    if (c->x > hi) hi = c->x;
    if (hi < s->sx0 || lo > s->sx1) return false;
    if (hi - lo < 1.f && lo > 0.f && (int)(lo + .49f) == (int)(hi + .51f)) return false;  // between two columns'
    *b0 = y0 / SGL_BAND_ROWS, *b1 = (y1 - 1) / SGL_BAND_ROWS;
    return true;
}

// --- fog by distance --------------------------------------------------------

// The middle colour of a texture, 0..255, at least 32.
static void middle(const tex_t* t, int c[3]) {
    int l = t->levels - 1;
    if (l < t->packed) l = t->packed;  // cannot be, as the small levels are not packed
    const uint32_t n = (1u << (t->lw > l ? t->lw - l : 0)) << (t->lh > l ? t->lh - l : 0), step = n > 16 ? n / 16 + 1 : 1;
    const uint16_t* p = t->data + sgl_offset(t, l);
    uint32_t sum[3] = {0}, all = 0;
    for (uint32_t i = 0; i < n; i += step) {
        const uint32_t v = p[i], w = t->fmt == FMT_4444 ? v & 15 : 1;
        if (t->fmt == FMT_4444) sum[0] += (v >> 12) * 17 * w, sum[1] += (v >> 8 & 15) * 17 * w, sum[2] += (v >> 4 & 15) * 17 * w;
        else sum[0] += (v >> 11) * 33 >> 2, sum[1] += (v >> 5 & 63) * 65 >> 4, sum[2] += (v & 31) * 33 >> 2;
        all += w;
    }
    for (int i = 0; i < 3; i++) c[i] = all ? (int)(sum[i] / all) : 255, c[i] = c[i] < 32 ? 32 : c[i];
}

// Fog on what shows its background: the corners' colours change. What adds light or takes it gets weaker. What covers takes the fog's
// colour as well: as the texture is multiplied with it later, by way of the texture's middle colour. That is good for thin fog; in thick
// fog the surface is drawn as it is and then once more as a veil of the fog's colour.
typedef struct { bool on, veil; int to[3]; } haze_t;
#define THICK 2000  // how much of it, of 128, times its brightest colour, of 255: a dark fog hides the difference
static haze_t haze_of(const state_t* s) {
    haze_t h = {gl.fog && gl.fogged && gl.fog_now && s->zscale < 16.f, false, {0, 0, 0}};
    int    full[3] = {0, 0, 0};
    if (!h.on) return h;
    switch (s->blend) {
        case BL_OPAQUE: case BL_ALPHA: case BL_UNDER: for (int i = 0; i < 3; i++) full[i] = (int)(gl.fog_colour[i] * 255.f); break;
        case BL_FILTER: full[0] = full[1] = full[2] = 255; break;
        case BL_TWICE: full[0] = full[1] = full[2] = 128; break;
        case BL_GLOSS: case BL_GENERIC: h.on = false; return h;
        default: return h;
    }
    int c[3] = {255, 255, 255};
    if (s->tex0 && s->t0.fmt != FMT_FOG) middle(&s->t0, c);
    for (int i = 0; i < 3; i++) h.to[i] = full[i] * 255 / c[i];
    return h;
}
static inline int fog_depth(float iw) {  // as raster.c's depth16()
    const union { float f; uint32_t u; } v = {iw};
    const int32_t d = (int32_t)(v.u - ((127u - 14u) << 23)) >> 11;
    return d < 0 ? 0 : d > 0xffff ? 0xffff : d;
}
static uint32_t hazed(const haze_t* h, uint32_t rgba, float iw) {
    const int m = gl.fog_now->part[fog_depth(iw) >> SGL_FOG_SHIFT];
    if (h->veil) return (uint32_t)h->to[0] | (uint32_t)h->to[1] << 8 | (uint32_t)h->to[2] << 16 | ((rgba >> 24) * m >> 7) << 24;
    if (!m) return rgba;
    uint32_t o = rgba & 0xff000000u;
    for (int i = 0; i < 3; i++) {
        const int c = ((int)(rgba >> i * 8 & 255) * (128 - m) + h->to[i] * m) >> 7;
        o |= (uint32_t)(c > 255 ? 255 : c) << i * 8;
    }
    return o;
}

static void add_tri(const state_t* s, int state, unsigned a, unsigned b, unsigned c, int b0, int b1) {
    const pos_t* p = &cur->pos[s->first];
    if (cur->ntris >= MAX_TRIS || cur->nrefs + (b1 - b0 + 1) > MAX_REFS) {
        sgl_stats.dropped++;
        return;
    }
    cur->nrefs += b1 - b0 + 1;
    tri_t* t = &cur->tris[cur->ntris++];
    *t = (tri_t){{(uint16_t)a, (uint16_t)b, (uint16_t)c}, (uint16_t)state, (uint8_t)b0, (uint8_t)b1, 0, 0};
    if (s->opaque) t->near = near_of(s->zscale * max3(p[a].iw, p[b].iw, p[c].iw));
    t->barrier = !s->ztest;
    for (int i = b0; i <= b1; i++) cur->count[i]++;
}

static void project(pos_t* o, const clip_t* c) {
    const float iw = 1.f / c->w;
    o->x = (c->x * iw * .5f + .5f) * gl.vp[2] + gl.vp[0];
    o->y = sgl_h - ((c->y * iw * .5f + .5f) * gl.vp[3] + gl.vp[1]);
    o->iw = iw;
}

static bool transform(int n) {
    if (gl.mvp_dirty) {
        mul(&gl.mvp, &gl.pr[gl.pri], &gl.mv[gl.mvi]);
        gl.mvp_dirty = false;
    }
    if (n > MAX_BATCH) {
        return false;
    }
    float m[16];
    memcpy(m, gl.mvp.m, sizeof m);
    float pl[4] = {0};
    if (gl.clip_plane) {  // from eye space to the arrays' space
        const float* v = gl.mv[gl.mvi].m;
        for (int i = 0; i < 4; i++) {
            pl[i] = v[i * 4] * gl.clip[0] + v[i * 4 + 1] * gl.clip[1] + v[i * 4 + 2] * gl.clip[2] + v[i * 4 + 3] * gl.clip[3];
        }
    }
    const float sx = gl.vp[2] * .5f, sy = gl.vp[3] * -.5f;
    const float ox = gl.vp[0] + sx, oy = sgl_h - gl.vp[1] + sy;
    const bool plane = gl.clip_plane;
    const uint8_t* src = gl.vptr;
    pos_t* o = flat;
    for (int i = 0; i < n; i++, src += gl.vstride, o++) {
        const float* v = (const float*)src;
        const float  x = v[0], y = v[1], z = v[2];
        clip_t* c = &clipv[i];
        const float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
        const float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
        const float cz = m[2] * x + m[6] * y + m[10] * z + m[14];
        const float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
        c->x = cx, c->y = cy, c->z = cz, c->w = cw;
        uint8_t k = 0;
        if (cx < -cw) k = OUT_L;
        if (cx > cw) k |= OUT_R;
        if (cy < -cw) k |= OUT_B;
        if (cy > cw) k |= OUT_T;
        if (cz < -cw || cw < .001f) k |= OUT_N;
        if (plane) {
            c->p = pl[0] * x + pl[1] * y + pl[2] * z + pl[3];
            if (c->p < 0.f) k |= OUT_P;
        }
        out[i] = k;
        if (!(k & OUT_N)) {
            const float iw = 1.f / cw;
            o->x = cx * iw * sx + ox, o->y = cy * iw * sy + oy, o->iw = iw;
        }
    }
    lock.count = n, lock.done = true, lock.seen = false;
    return true;
}

typedef struct { clip_t c; float s, t, s1, t1; float col[4]; } cv_t;

static cv_t lerp(const cv_t* a, const cv_t* b, float k) {
    cv_t o;
    const float *x = (const float*)a, *y = (const float*)b;
    float* z = (float*)&o;
    for (size_t i = 0; i < sizeof(cv_t) / sizeof(float); i++) z[i] = x[i] + (y[i] - x[i]) * k;
    return o;
}
static int clip_one(const cv_t* in, int n, cv_t* o, bool plane) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const cv_t *a = &in[i], *b = &in[(i + 1) % n];
        const float da = plane ? a->c.p : a->c.z + a->c.w, db = plane ? b->c.p : b->c.z + b->c.w;
        if (da >= 0.f) o[m++] = *a;
        // Always from the inside out, so that two triangles with this edge
        // get the same corner.
        if (da >= 0.f && db < 0.f) o[m++] = lerp(a, b, da / (da - db));
        if (da < 0.f && db >= 0.f) o[m++] = lerp(b, a, db / (db - da));
    }
    return m;
}

static inline bool culled(float area) {
    // y points down here: a counter-clockwise (front) triangle has area < 0.
    return gl.cull && (gl.cull_face == GL_FRONT ? area <= 0.f : area >= 0.f);
}

// The arrays of the draw call in hand.
typedef struct { const uint8_t *t0, *t1, *col; int st0, st1, cst; bool one; haze_t haze; } arrays_t;

static void corner(uint32_t at, const pos_t* p, float s, float t, uint32_t rgba, const float* st1, const state_t* st) {
    cur->pos[at]  = *p;
    cur->attr[at] = (attr_t){s, t, rgba};
    if (st1) cur->attr1[st->attr1 + at - st->first] = (attr1_t){st1[0], st1[1]};
}

// Room for n more corners of this batch.
static bool more(const state_t* s, const arrays_t* a, uint32_t n) {
    if (cur->nverts + n > MAX_VERTS || (a->one && s->attr1 + cur->nverts - s->first + n > MAX_ATTR1)) {
        sgl_stats.dropped++;
        return false;
    }
    return true;
}

static void clip_tri(const state_t* s, int si, const unsigned v[3], const arrays_t* in) {
    cv_t a[6], b[6];
    for (int i = 0; i < 3; i++) {
        a[i].c = clipv[v[i]];
        const float* t = in->t0 ? (const float*)(in->t0 + v[i] * in->st0) : NULL;
        a[i].s = t ? t[0] : 0.f, a[i].t = t ? t[1] : 0.f;
        t = in->t1 ? (const float*)(in->t1 + v[i] * in->st1) : NULL;
        a[i].s1 = t ? t[0] : 0.f, a[i].t1 = t ? t[1] : 0.f;
        const uint8_t* c = in->col ? in->col + v[i] * in->cst : (const uint8_t*)&gl.colour;
        for (int k = 0; k < 4; k++) a[i].col[k] = c[k];
    }
    int n = clip_one(a, 3, b, false);
    const cv_t* r = b;
    if (gl.clip_plane && n) n = clip_one(b, n, a, true), r = a;
    if (n < 3) return;
    pos_t p[6];
    for (int i = 0; i < n; i++) {
        clip_t q = r[i].c;
        if (q.w < .001f) q.w = .001f;
        project(&p[i], &q);
    }
    float area = 0.f;
    for (int i = 1; i + 1 < n; i++) {
        area += (p[i].x - p[0].x) * (p[i + 1].y - p[0].y) - (p[i + 1].x - p[0].x) * (p[i].y - p[0].y);
    }
    if (culled(area) || !more(s, in, n)) return;
    const uint32_t at = cur->nverts, before = cur->ntris;
    for (int i = 0; i < n; i++) {
        uint32_t rgba = 0;
        for (int k = 0; k < 4; k++) rgba |= (uint32_t)(r[i].col[k] + .5f) << (k * 8);
        if (in->haze.on) rgba = hazed(&in->haze, rgba, p[i].iw);
        corner(at + i, &p[i], r[i].s, r[i].t, rgba, in->one ? &r[i].s1 : NULL, s);
    }
    cur->nverts += n;
    const unsigned f = at - s->first;
    int b0, b1;
    for (int i = 1; i + 1 < n; i++) if (bands_of(s, &p[0], &p[i], &p[i + 1], &b0, &b1)) add_tri(s, si, f, f + i, f + i + 1, b0, b1);
    if (cur->ntris == before) cur->nverts = at;
}

// The triangles of a batch that may show. All passes of a shader draw the same ones: a later pass takes them from here.
typedef struct { uint16_t v[3]; uint8_t b0, b1; } seen_t;  // b1 255: to be clipped
static struct {
    const void* indices;
    int         asked, count;
    GLenum      cull;
    int         box[4];
    seen_t      tri[MAX_SEEN];
} seen;

static void look(const state_t* s, int count, GLenum type, const void* indices) {
    const GLenum cull   = gl.cull ? gl.cull_face : 0;
    const int    box[4] = {s->sx0, s->sy0, s->sx1, s->sy1};
    if (lock.seen && seen.indices == indices && seen.asked == count && seen.cull == cull && !memcmp(seen.box, box, sizeof box)) return;
    if (count > MAX_SEEN * 3) sgl_stats.dropped += count / 3 - MAX_SEEN, count = MAX_SEEN * 3;
    // Not from the passes for moving lights: they put other triangles in the same array, one light after the other.
    lock.seen = lock.locked && !s->zequal;
    seen.indices = indices, seen.asked = count, seen.cull = cull;
    memcpy(seen.box, box, sizeof box);
    const uint32_t* i32 = indices;
    const uint16_t* i16 = indices;
    seen_t*         q   = seen.tri;
    for (int i = 0; i + 2 < count; i += 3) {
        unsigned v[3];
        int b0, b1;
        for (int k = 0; k < 3; k++) v[k] = type == GL_UNSIGNED_INT ? i32[i + k] : i16[i + k];
        const uint8_t o0 = out[v[0]], o1 = out[v[1]], o2 = out[v[2]];
        if (o0 & o1 & o2) continue;
        if ((o0 | o1 | o2) & (OUT_N | OUT_P)) {
            b0 = 0, b1 = 255;
        } else {
            const pos_t *a = &flat[v[0]], *b = &flat[v[1]], *d = &flat[v[2]];
            if (culled((b->x - a->x) * (d->y - a->y) - (d->x - a->x) * (b->y - a->y)) || !bands_of(s, a, b, d, &b0, &b1)) continue;
        }
        *q++ = (seen_t){{(uint16_t)v[0], (uint16_t)v[1], (uint16_t)v[2]}, (uint8_t)b0, (uint8_t)b1};
    }
    seen.count = q - seen.tri;
}

static void add(const state_t* like, arrays_t in);
static bool thick(int verts) {
    const int least = (int)(THICK / (max3(gl.fog_colour[0], gl.fog_colour[1], gl.fog_colour[2]) * 255.f + 1.f));
    if (least > 128) return false;
    for (int i = 0; i < verts; i++) if (!(out[i] & OUT_N) && gl.fog_now->part[fog_depth(flat[i].iw) >> SGL_FOG_SHIFT] >= least) return true;
    return false;
}

// Only the corners of triangles that may show go to the picture's list: half of a level's faces look away.
static void draw(int count, GLenum type, const void* indices, int verts, bool colour_array, const uint8_t* tptr0, int tst0,
                 const uint8_t* tptr1, int tst1, const uint8_t* cptr, int cst) {
    state_t s;
    if (!cur || !state_of(&s, tptr0 != NULL, tptr1 != NULL)) {
        return;
    }
    arrays_t in = {tptr0, tptr1, colour_array ? cptr : NULL, tst0, tst1, cst, s.env1 != ENV_OFF, haze_of(&s)};
    if (!lock.done && !transform(verts)) {
        sgl_stats.dropped += count / 3;
        return;
    }
    look(&s, count, type, indices);
    if (in.haze.on && s.blend == BL_ALPHA && s.atest == AT_NONE && s.env1 == ENV_OFF && !s.zwrite && s.tex0 && s.t0.fmt != FMT_FOG && thick(verts)) {
        in.haze.on = false;
        add(&s, in);
        in.haze.on = in.haze.veil = s.veil = true;
        for (int i = 0; i < 3; i++) in.haze.to[i] = (int)(gl.fog_colour[i] * 255.f + .5f);
    }
    add(&s, in);
}

static void add(const state_t* like, arrays_t in) {
    state_t s = *like;
    s.first = cur->nverts, s.attr1 = cur->nattr1;
    if (!add_state(&s)) {
        sgl_stats.dropped += seen.count;
        return;
    }
    memset(place, 0, lock.count * sizeof place[0]);
    const int si = cur->nstates - 1;
    const uint32_t before = cur->ntris;
    for (int i = 0; i < seen.count; i++) {
        const seen_t* q = &seen.tri[i];
        if (s.t0.fmt == FMT_FOG && s.tex0) {  // no way through the fog, or above it, at all three corners
            const float *a = (const float*)(in.t0 + q->v[0] * in.st0), *b = (const float*)(in.t0 + q->v[1] * in.st0), *c = (const float*)(in.t0 + q->v[2] * in.st0);
            if (max3(a[0], b[0], c[0]) <= 1.f / 512 || max3(a[1], b[1], c[1]) <= 1.f / 32) continue;
        }
        if (q->b1 == 255) {
            clip_tri(&s, si, (const unsigned[3]){q->v[0], q->v[1], q->v[2]}, &in);
            continue;
        }
        if (!more(&s, &in, 3)) continue;
        unsigned v[3];
        for (int k = 0; k < 3; k++) {
            const unsigned n = q->v[k];
            if (!place[n]) {
                const float* t = in.t0 ? (const float*)(in.t0 + n * in.st0) : NULL;
                const uint32_t c = in.col ? *(const uint32_t*)(in.col + n * in.cst) : gl.colour;
                corner(cur->nverts, &flat[n], t ? t[0] : 0.f, t ? t[1] : 0.f, in.haze.on ? hazed(&in.haze, c, flat[n].iw) : c,
                       in.one ? (const float*)(in.t1 + n * in.st1) : NULL, &s);
                place[n] = (uint16_t)(++cur->nverts - s.first);
            }
            v[k] = place[n] - 1u;
        }
        add_tri(&s, si, v[0], v[1], v[2], q->b0, q->b1);
    }
    if (cur->ntris == before) cur->nstates--, cur->nverts = s.first;  // nothing of it shows
    else if (in.one) cur->nattr1 = s.attr1 + cur->nverts - s.first;
}

static void g_DrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid* indices) {
    if (mode != GL_TRIANGLES) return;
    int verts = lock.count;
    if (!lock.locked) {
        verts = 0;
        for (int i = 0; i < count; i++) {
            const int v = type == GL_UNSIGNED_INT ? (int)((const uint32_t*)indices)[i] : ((const uint16_t*)indices)[i];
            if (v >= verts) verts = v + 1;
        }
        lock.done = false;
    }
    draw(count, type, indices, verts, gl.colour_on, gl.tc_on[0] ? gl.tptr[0] : NULL, gl.tstride[0],
         gl.tc_on[1] ? gl.tptr[1] : NULL, gl.tstride[1], gl.cptr, gl.cstride);
    if (!lock.locked) lock.done = false;
}
static void g_LockArrays(GLint first, GLsizei n) { lock.locked = true, lock.done = false, lock.count = first + n; }
static void g_UnlockArrays(void) { lock.locked = false, lock.done = false; }

// glBegin(): the sky box, full-screen pictures.
static struct {
    GLenum mode;
    int    n;
    float  s, t;
    struct { float x, y, z, s, t; uint32_t c; } v[512];
} im;
static void g_Begin(GLenum m) { im.mode = m, im.n = 0; }
static void g_TexCoord2f(GLfloat s, GLfloat t) { im.s = s, im.t = t; }
static void g_TexCoord2fv(const GLfloat* v) { im.s = v[0], im.t = v[1]; }
static void g_Vertex3f(GLfloat x, GLfloat y, GLfloat z) {
    if (im.n < 512) {
        im.v[im.n].x = x, im.v[im.n].y = y, im.v[im.n].z = z, im.v[im.n].s = im.s, im.v[im.n].t = im.t;
        im.v[im.n++].c = gl.colour;
    }
}
static void g_Vertex3fv(const GLfloat* v) { g_Vertex3f(v[0], v[1], v[2]); }
static void g_Vertex2f(GLfloat x, GLfloat y) { g_Vertex3f(x, y, 0.f); }
static void g_End(void) {
    static uint16_t idx[1536];
    int n = 0;
    if (im.mode == GL_QUADS) {
        for (int i = 0; i + 3 < im.n; i += 4) {
            const uint16_t q[6] = {i, i + 1, i + 2, i, i + 2, i + 3};
            memcpy(idx + n, q, sizeof q), n += 6;
        }
    } else if (im.mode == GL_TRIANGLE_STRIP) {
        for (int i = 0; i + 2 < im.n; i++) {
            idx[n++] = i + (i & 1), idx[n++] = i + !(i & 1), idx[n++] = i + 2;
        }
    } else if (im.mode == GL_TRIANGLES) {
        for (int i = 0; i + 2 < im.n; i += 3) idx[n++] = i, idx[n++] = i + 1, idx[n++] = i + 2;
    }
    if (!n) return;
    const uint8_t* vp = gl.vptr;
    const int vs = gl.vstride;
    const bool was = lock.locked;
    gl.vptr = (const uint8_t*)im.v, gl.vstride = sizeof im.v[0], lock.done = false;
    draw(n, GL_UNSIGNED_SHORT, idx, im.n, true, (const uint8_t*)&im.v[0].s, sizeof im.v[0], NULL, 0,
         (const uint8_t*)&im.v[0].c, sizeof im.v[0]);
    gl.vptr = vp, gl.vstride = vs, lock.locked = was, lock.done = false;
}

// A state that is a command of its own, for all bands of its scissor.
static void add_command(state_t* s) {
    const int b0 = s->sy0 / SGL_BAND_ROWS, b1 = (s->sy1 - 1) / SGL_BAND_ROWS;
    if (cur->nstates >= MAX_STATES || cur->ntris >= MAX_TRIS || cur->nrefs + (b1 - b0 + 1) > MAX_REFS) return;
    add_state(s);
    cur->nrefs += b1 - b0 + 1;
    cur->tris[cur->ntris++] = (tri_t){{0, 0, 0}, (uint16_t)(cur->nstates - 1), (uint8_t)b0, (uint8_t)b1, 0, 1};
    for (int i = b0; i <= b1; i++) cur->count[i]++;
}

void sgl_behind(bool on) {
    state_t s;
    if (!cur || gl.behind == on) return;
    memset(&s, 0, sizeof s);
    s.cmd = on ? CMD_BEHIND : CMD_FRONT, s.sx1 = sgl_w, s.sy1 = sgl_h;
    add_command(&s);
    gl.behind = on;
}

// In sixteenths of a step of the picture's colours.
static void fog_colour(int16_t to[3], const float from[3]) {
    for (int k = 0; k < 3; k++) {
        const float c = from[k] < 0.f ? 0.f : from[k] > 1.f ? 1.f : from[k];
        to[k] = (int16_t)(c * (k == 1 ? 1008.f : 496.f) + .5f);
    }
}
// The table for the fog that is set now, or for the sky at a distance; NULL: no more in this picture.
static const fog_t* fog_table(float sky, int* which) {
    fog_t want;
    memset(&want.of, 0, sizeof want.of);
    memcpy(want.of.colour, gl.fog_colour, sizeof want.of.colour);
    want.of.mode = gl.fog_mode, want.of.sky = sky;
    if (gl.fog_mode == GL_LINEAR) want.of.start = gl.fog_start, want.of.end = gl.fog_end;
    else want.of.density = gl.fog_density;
    int i = 0;
    while (i < MAX_FOGS && memcmp(&cur->fogs[i].of, &want.of, sizeof want.of)) i++;
    if (i == MAX_FOGS) {
        for (i = 0; i < MAX_FOGS && cur->fogs_used >> i & 1; i++) {}
        if (i == MAX_FOGS) return NULL;
        fog_t* f = &cur->fogs[i];
        f->of = want.of;
        fog_colour(f->colour, gl.fog_colour);
        for (int d = 0; d < SGL_FOG_STEPS; d++) {
            // The distance in the middle of the step; 0 is the far end or the sky.
            const union { uint32_t u; float f; } iw = {((uint32_t)d << (11 + SGL_FOG_SHIFT)) + (1u << (10 + SGL_FOG_SHIFT)) + ((127u - 14u) << 23)};
            const float z = sky > 0.f ? (d ? 0.f : sky) : 1.f / iw.f;
            float       part = 0.f;
            if (z > 0.f && gl.fog_mode == GL_LINEAR) part = gl.fog_end > gl.fog_start ? (z - gl.fog_start) / (gl.fog_end - gl.fog_start) : 1.f;
            else if (z > 0.f) part = 1.f - expf(gl.fog_mode == GL_EXP2 ? -gl.fog_density * gl.fog_density * z * z : -gl.fog_density * z);
            if (!d && sky <= 0.f) part = 0.f;  // nothing is there
            f->part[d] = (uint8_t)(part <= 0.f ? 0.f : part >= 1.f ? 128.f : part * 128.f + .5f);
        }
    }
    cur->fogs_used |= 1u << i, *which = i;
    return &cur->fogs[i];
}
static bool fog_command(float sky) {
    int which;
    if (!cur || !gl.fog) return false;
    const fog_t* f = fog_table(sky, &which);
    if (!f) return false;
    state_t s;
    memset(&s, 0, sizeof s);
    s.cmd = CMD_FOG, s.fog = (uint8_t)which;
    scissor_of(&s);
    if (s.sx0 < s.sx1 && s.sy0 < s.sy1) add_command(&s);
    if (sky <= 0.f) gl.fog_now = f;
    return true;
}
void sgl_fog(void) { if (!gl.fogged) gl.fogged = fog_command(0.f); }
void sgl_fog_sky(float distance) { fog_command(distance); }

void sgl_fog_curve(const float* curve, int n) {
    tex_t* t = bound(gl.unit);
    if (!t) return;
    sgl_finish();
    free_data(t);
    t->data = sgl_plat_alloc(SGL_CURVE + 2);
    if (!t->data) return;
    *t = (tex_t){.fmt = FMT_FOG, .levels = 1, .clamp = true, .edge = 2, .bytes = SGL_CURVE + 2, .data = t->data};
    sgl_stats.tex_bytes += t->bytes;
    uint8_t* to = (uint8_t*)t->data;
    for (int i = 0; i <= SGL_CURVE; i++) to[i] = (uint8_t)(curve[i * (n - 1) / SGL_CURVE] * 128.f + .5f);
}

void sgl_film(const uint8_t* rgba, int from_w, int from_h, int x, int y, int w, int h) {
    state_t s;
    memset(&s, 0, sizeof s);
    s.cmd = CMD_FILM;
    while (1 << s.t0.lw < from_w) s.t0.lw++;
    while (1 << s.t0.lh < from_h) s.t0.lh++;
    s.t0.data = (uint16_t*)rgba;
    s.sx0 = x, s.sy0 = y, s.sx1 = x + w, s.sy1 = y + h;
    if (cur && x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= sgl_w && y + h <= sgl_h) add_command(&s);
}

static void g_Clear(GLbitfield mask) {
    if (mask & GL_DEPTH_BUFFER_BIT) gl.fogged = false;  // another scene
    state_t s;
    memset(&s, 0, sizeof s);
    s.cmd = CMD_CLEAR;
    scissor_of(&s);
    s.clear_colour = (mask & GL_COLOR_BUFFER_BIT) && gl.colour_mask;
    s.clear_depth  = mask & GL_DEPTH_BUFFER_BIT;
    if (!cur || (!s.clear_colour && !s.clear_depth) || s.sx0 >= s.sx1 || s.sy0 >= s.sy1) return;
    if (s.clear_colour) {
        int16_t c[3];
        fog_colour(c, gl.clear);
        for (int y = 0; y < 4; y++) sgl_dithered(s.clear_value[y], c, y);
    }
    add_command(&s);
}

// --- frames -----------------------------------------------------------------

static void start_frame(frame_t* f) {
    f->ntris = f->nverts = f->nattr1 = f->nstates = f->nrefs = 0;
    memset(f->count, 0, sizeof f->count);
    f->load = f->thumb = false;
    f->fogs_used = 0, gl.fogged = false, gl.fog_now = NULL;
    lock.done = false;
}

void sgl_work(int worker) {
    const int      n  = (sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS;
    uint32_t       t0 = sgl_plat_us();
    sgl_plat_work(SGL_WORK_DRAW);
    for (;;) {
        const int b = atomic_fetch_add(&next_band, 1);
        if (b >= n) break;
        // Which triangles are in which band, for all bands: by the worker that comes first. That is the drawing core as a
        // rule, while the engine makes the next picture. In the loop, as a worker can come here from the picture before.
        if (!atomic_load(&binned)) {
            if (!atomic_flag_test_and_set(&binning)) {
                sgl_bin(drawing);
                atomic_store(&binned, true);
            }
            while (!atomic_load(&binned)) {}
        }
        atomic_fetch_add(&pixel_count, sgl_draw_band(drawing, b, &bands[worker]));
        if (worker == 1) {  // before the last band is reported
            const uint32_t t1 = sgl_plat_us();
            sgl_stats.us_raster += t1 - t0, t0 = t1;
        }
        if (worker == 1) sgl_plat_work(SGL_WORK_DRAW);  // adds up what it did
        if (atomic_fetch_sub(&bands_left, 1) == 1) sgl_plat_done();
    }
    sgl_plat_work(SGL_WORK_WAIT);
}

static void hand_over(frame_t* f) {
    picture_no++;
    sgl_stats.in_use = 0;
#ifdef SGL_PATHS
    void sgl_dump(const frame_t*);
    sgl_bin(f), sgl_dump(f);
#endif
    drawing = f;
    atomic_store(&pixel_count, 0);
    atomic_store(&bands_left, (sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS);
    in_flight = true;
    atomic_store(&binned, false);
    atomic_flag_clear(&binning);
    atomic_store(&next_band, 0);
    sgl_plat_kick();
}

void sgl_finish(void) {
    if (in_flight) {
        const int      part = ef_part(EF_DRAW);
        const uint32_t t0   = sgl_plat_us();
        sgl_work(0);  // this core helps
        const uint32_t t1 = sgl_plat_us();
        sgl_plat_wait();
        sgl_stats.us_help += t1 - t0, sgl_stats.us_wait += sgl_plat_us() - t1;
        sgl_stats.frames++;
        sgl_plat_work(SGL_WORK_ENGINE);
        in_flight = false;
        ef_part(part);
        sgl_stats.tris = drawing->ntris, sgl_stats.verts = drawing->nverts, sgl_stats.verts1 = drawing->nattr1, sgl_stats.refs = drawing->nrefs, sgl_stats.states = drawing->nstates;
        sgl_stats.pixels = atomic_load(&pixel_count);
    }
}

static uint16_t thumb[SGL_THUMB_W * SGL_THUMB_H];
static bool     have_thumb;

static void keep_thumb(const uint16_t* p) {
    const int nx = sgl_w / SGL_THUMB_W, ny = sgl_h / SGL_THUMB_H;
    if (nx < 1 || ny < 1) return;
    for (int y = 0; y < SGL_THUMB_H; y++) {
        for (int x = 0; x < SGL_THUMB_W; x++) {
            uint32_t s = 0;  // two rows of two pixels: green at 21, red at 11, blue at 0
            for (int k = 0; k < 4; k++) {
                const uint32_t c = p[(y * ny + (k >> 1) * (ny / 2)) * sgl_w + x * nx + (k & 1) * (nx / 2)];
                s += (c | c << 16) & 0x07e0f81fu;
            }
            s = s >> 2 & 0x07e0f81fu;
            thumb[y * SGL_THUMB_W + x] = (uint16_t)(s | s >> 16);
        }
    }
    have_thumb = true;
}

void sgl_thumb_arm(void) {
    if (cur) cur->thumb = true;
    have_thumb = false;
}

bool sgl_thumb(uint16_t* out, bool now) {
    sgl_finish();
    if (drawing && drawing != cur && drawing->picture && (now || drawing->thumb)) {
        keep_thumb(drawing->picture);
        drawing->thumb = false;
    }
    if (have_thumb) memcpy(out, thumb, sizeof thumb);
    return have_thumb;
}

void sgl_swap(void) {
    if (!cur) return;
    sgl_finish();
    if (drawing && drawing != cur && drawing->picture && drawing->thumb) keep_thumb(drawing->picture);
    if (drawing && drawing->picture) {
        sgl_plat_present(drawing->picture);
        drawing->picture = NULL;
    }
    if (!cur->picture) cur->picture = sgl_plat_picture();
    frame_t* f = cur;
    cur = f == &frames[0] ? &frames[1] : &frames[0];
    start_frame(cur);
    hand_over(f);
}

// Draws what is collected now and goes on with the same picture; the depth is lost.
static void partial(void) {
    sgl_finish();
    if (drawing && drawing != cur && drawing->picture) {
        sgl_plat_present(drawing->picture);
        drawing->picture = NULL;
    }
    if (!cur->picture) cur->picture = sgl_plat_picture();
    hand_over(cur);
    sgl_finish();
    start_frame(cur);
    cur->load = true;
}

static void g_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid* px) {
    (void)type;
    if (!cur || format != GL_RGB) return;
    // The engine asks at the start of a frame, for the picture before it.
    const uint16_t* pic;
    if (cur->ntris == 0 && !cur->load && drawing && drawing->picture) {
        sgl_finish();
        pic = drawing->picture;
    } else {
        partial();
        pic = cur->picture;
    }
    const int pitch = (w * 3 + 3) & ~3;
    for (int r = 0; r < h; r++) {
        uint8_t* d = (uint8_t*)px + r * pitch;
        const int sy = sgl_h - 1 - (y + r);
        for (int i = 0; i < w; i++, d += 3) {
            const uint16_t c = sy >= 0 && sy < sgl_h && x + i < sgl_w ? pic[sy * sgl_w + x + i] : 0;
            d[0] = c >> 8 & 0xf8, d[1] = c >> 3 & 0xfc, d[2] = c << 3 & 0xf8;
        }
    }
}

static void g_GetIntegerv(GLenum n, GLint* v) {
    *v = n == GL_MAX_TEXTURE_SIZE ? 256 : n == GL_MAX_TEXTURE_UNITS_ARB ? 2 : n == GL_PACK_ALIGNMENT ? 4 : 0;
}
static void g_GetBooleanv(GLenum n, GLboolean* v) { (void)n, v[0] = v[1] = v[2] = v[3] = gl.colour_mask; }
static const GLubyte* g_GetString(GLenum n) {
    return (const GLubyte*)(n == GL_VENDOR ? "tanmatsu-quake3" : n == GL_RENDERER ? "softgl" : n == GL_VERSION ? "1.1" : "");
}
static GLenum g_GetError(void) { return GL_NO_ERROR; }
static void nothing(void) {}

// Calls with arguments that do nothing.
static void n_e(GLenum a) { (void)a; }
static void n_i(GLint a) { (void)a; }
static void n_u(GLuint a) { (void)a; }
static void n_f(GLfloat a) { (void)a; }
static void n_d(GLclampd a) { (void)a; }
static void n_ee(GLenum a, GLenum b) { (void)a, (void)b; }
static void n_eiu(GLenum a, GLint b, GLuint c) { (void)a, (void)b, (void)c; }
static void n_eee(GLenum a, GLenum b, GLenum c) { (void)a, (void)b, (void)c; }
static void n_eff(GLenum a, GLfloat b, GLfloat c) { (void)a, (void)b, (void)c; }

void* sgl_proc(const char* name) {
#define G(n) {"gl" #n, (void*)g_##n}
    static const struct { const char* name; void* fn; } table[] = {
        G(BindTexture), G(BlendFunc), G(ClearColor), G(Clear), G(ColorMask), G(CullFace), G(DeleteTextures), G(DepthFunc),
        G(DepthMask), G(Disable), G(DrawElements), G(Enable), G(GenTextures), G(GetBooleanv), G(GetError), G(GetIntegerv),
        G(GetString), G(PolygonOffset), G(ReadPixels), G(Scissor), G(TexImage2D), G(TexParameterf), G(TexParameteri),
        G(TexSubImage2D), G(Viewport), G(AlphaFunc), G(Color4f), G(ColorPointer), G(DisableClientState),
        G(EnableClientState), G(LoadIdentity), G(LoadMatrixf), G(MatrixMode), G(PopMatrix), G(PushMatrix),
        G(TexCoordPointer), G(TexEnvf), G(Translatef), G(VertexPointer), G(DepthRange), G(Begin), G(ClipPlane), G(Color3f),
        G(Color4ubv), G(End), G(Fogf), G(Fogfv), G(Fogi), G(Ortho), G(TexCoord2f), G(TexCoord2fv), G(Vertex2f), G(Vertex3f), G(Vertex3fv),
        {"glActiveTextureARB", (void*)g_ActiveTexture}, {"glClientActiveTextureARB", (void*)g_ClientActiveTexture},
        {"glMultiTexCoord2fARB", (void*)n_eff}, {"glLockArraysEXT", (void*)g_LockArrays},
        {"glUnlockArraysEXT", (void*)g_UnlockArrays},
        {"glClearStencil", (void*)n_i}, {"glClearDepth", (void*)n_d}, {"glFinish", (void*)nothing},
        {"glFlush", (void*)nothing}, {"glLineWidth", (void*)n_f}, {"glStencilFunc", (void*)n_eiu},
        {"glStencilMask", (void*)n_u}, {"glStencilOp", (void*)n_eee}, {"glShadeModel", (void*)n_e},
        {"glDrawBuffer", (void*)n_e}, {"glPolygonMode", (void*)n_ee}, {"glArrayElement", (void*)n_i},
    };
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (!strcmp(name, table[i].name)) return table[i].fn;
    }
    return NULL;
}

bool sgl_init(int width, int height) {
    if (width > SGL_MAX_W || height > SGL_MAX_H) return false;
    sgl_w = width, sgl_h = height;
    memset(&gl, 0, sizeof gl);
    gl.mvp_dirty = true, gl.colour = 0xffffffff, gl.colour_mask = true, gl.depth_mask = true;
    gl.depth_func = GL_LEQUAL, gl.blend_src = GL_ONE, gl.blend_dst = GL_ZERO, gl.cull_face = GL_BACK, gl.range1 = 1.f;
    gl.env[0] = gl.env[1] = GL_MODULATE;
    gl.vp[2] = width, gl.vp[3] = height;
    g_MatrixMode(GL_PROJECTION), g_LoadIdentity(), g_MatrixMode(GL_MODELVIEW), g_LoadIdentity();
    const size_t kb = sgl_plat_store_kb();
    if (kb && !store_mem) {
        store_units = kb * 1024 / UNIT;
        if (store_units > MOST_UNITS) store_units = MOST_UNITS;
        store_mem = sgl_plat_alloc((size_t)store_units * UNIT), unit_copy = sgl_plat_alloc(store_units * sizeof *unit_copy);
        copies    = sgl_plat_alloc(MOST_LEVELS * sizeof *copies);
        if (!store_mem || !unit_copy || !copies) return false;
    }
    static uint16_t one = 0xffff;
    white = (tex_t){.fmt = FMT_565, .levels = 1, .data = &one};
    for (int i = 0; i < 2; i++) {
        frame_t* f = &frames[i];
        if (!f->tris) {
            f->tris = sgl_plat_alloc(MAX_TRIS * sizeof(tri_t)), f->pos = sgl_plat_alloc(MAX_VERTS * sizeof(pos_t));
            f->attr = sgl_plat_alloc(MAX_VERTS * sizeof(attr_t)), f->attr1 = sgl_plat_alloc(MAX_ATTR1 * sizeof(attr1_t));
            f->states = sgl_plat_alloc(MAX_STATES * sizeof(state_t)), f->refs = sgl_plat_alloc(MAX_REFS * 2);
            f->next = sgl_plat_alloc(MAX_TRIS * 2), f->fogs = sgl_plat_alloc(MAX_FOGS * sizeof(fog_t));
            if (f->fogs) memset(f->fogs, 0xff, MAX_FOGS * sizeof(fog_t));  // no fog has such numbers
            bands[i].colour = sgl_plat_alloc_fast(SGL_BAND_ROWS * SGL_MAX_W * 2);
            bands[i].depth  = sgl_plat_alloc_fast(SGL_BAND_ROWS * SGL_MAX_W * 2);
            bands[i].keep   = sgl_plat_alloc_fast(SGL_BAND_ROWS * SGL_MAX_W * 2);
        }
        if (!f->tris || !f->pos || !f->attr || !f->attr1 || !f->states || !f->refs || !f->next || !f->fogs || !bands[i].colour || !bands[i].depth || !bands[i].keep) {
            return false;
        }
        start_frame(f);
        f->picture = NULL;
    }
    drawing = NULL, in_flight = false;
    cur = &frames[0];
    return true;
}

void sgl_shutdown(void) {
    if (!cur) return;
    sgl_finish();
    if (drawing && drawing->picture) sgl_plat_present(drawing->picture), drawing->picture = NULL;
    cur = NULL;
    for (GLuint i = 1; i < MAX_TEX; i++) g_DeleteTextures(1, &i);
}

// What one texture takes, and whether it is in 4 bits.
uint32_t sgl_tex_bytes(uint32_t name, int* packed) {
    const tex_t* t = name < MAX_TEX ? textures[name] : NULL;
    *packed = t && t->packed;
    return t && t->data ? t->bytes : 0;
}
void sgl_tex_sizes(uint32_t bytes[3], uint32_t number[3]) {
    memset(bytes, 0, 12), memset(number, 0, 12);
    for (int i = 1; i < MAX_TEX; i++) {
        const tex_t* t = textures[i];
        if (!t || !t->data) continue;
        const int k = t->packed ? 0 : t->levels > 1 ? 1 : 2;
        bytes[k] += t->bytes, number[k]++;
    }
}
