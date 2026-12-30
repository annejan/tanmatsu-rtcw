// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Writes the triangle lists of some pictures to files, with their textures, for tools/raster/replay.c. With -DSGL_PATHS only.
// SGL_FRAMES="<folder>,<first picture>,<every>,<how many>"; first 0: only the pictures of RT_VIEWS (views.c), by their names.
#ifdef SGL_PATHS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "softgl_int.h"

const char *sgl_dump_next;  // the name of the next picture
static const tex_t *seen[4096];
static int nseen;
static uint32_t number(const tex_t *t) {
    if (!t) return 0;
    int i = 0;
    while (i < nseen && seen[i] != t) i++;
    if (i == nseen) seen[nseen++] = t;
    return i + 1;
}
void sgl_dump(const frame_t *f) {
    static int picture, first = -1, every, left;
    static char folder[200], name[256];
    if (first < 0) {
        first = 0;
        const char *e = getenv("SGL_FRAMES");
        if (!e || sscanf(e, "%199[^,],%d,%d,%d", folder, &first, &every, &left) != 4) left = 0;
    }
    if (!left || ++picture < first || (first ? (picture - first) % every : !sgl_dump_next)) return;
    left--;
    if (first) snprintf(name, sizeof name, "%s/%05d.frame", folder, picture);
    else snprintf(name, sizeof name, "%s/%s.frame", folder, sgl_dump_next);
    sgl_dump_next = NULL;
    FILE *o = fopen(name, "wb");
    if (!o) return;
    nseen = 0;
    state_t *st = malloc(f->nstates * sizeof *st);
    memcpy(st, f->states, f->nstates * sizeof *st);
    for (uint32_t i = 0; i < f->nstates; i++) st[i].tex0 = (void *)(uintptr_t)number(st[i].tex0), st[i].tex1 = (void *)(uintptr_t)number(st[i].tex1);
    const uint32_t head[9] = {sgl_w, sgl_h, f->ntris, f->nverts, f->nattr1, f->nstates, f->nrefs, nseen, f->load};
    fwrite(head, sizeof head, 1, o);
    fwrite(f->first, sizeof f->first, 1, o);
    fwrite(f->fogs, sizeof *f->fogs, MAX_FOGS, o);
    fwrite(f->tris, sizeof *f->tris, f->ntris, o), fwrite(f->pos, sizeof *f->pos, f->nverts, o);
    fwrite(f->attr, sizeof *f->attr, f->nverts, o), fwrite(f->attr1, sizeof *f->attr1, f->nattr1, o);
    fwrite(st, sizeof *st, f->nstates, o), fwrite(f->refs, 2, f->first[(sgl_h + SGL_BAND_ROWS - 1) / SGL_BAND_ROWS], o);
    for (int i = 0; i < nseen; i++) {
        const tex_t *t = seen[i];
        fwrite(t, sizeof *t, 1, o);
        const uint32_t bytes = (t->bytes + 3) & ~3u;
        fwrite(&bytes, 4, 1, o), fwrite(t->data, 1, bytes, o);
    }
    free(st);
    fclose(o);
}
#endif
