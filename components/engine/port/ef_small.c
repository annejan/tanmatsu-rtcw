// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Small blocks that stay: cvars, commands, names, the texts between server and client. In the badge's heap they came to lie between the
// large blocks of a level, and stayed when the level went: 8.5 MB were free then, but in pieces of 1.6 MB at the most, and the next level
// did not fit. They have a heap of their own here, in one block that is taken before the first level.
// Only the engine's task asks for them, so there is no lock.
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include "ef_port.h"
#include "multi_heap.h"  // on the PC host/shim/multi_heap.h, over the same allocator

#define SMALL_ROOM (RT_SMALL_KB * 1024)
#define SMALL_MOST 1100  // bytes of a block; the largest string of the engine is 1024

static multi_heap_handle_t heap;
static char*               room;
static int                 outside;

void* ef_small_alloc(int size) {
#ifdef __SANITIZE_ADDRESS__  // it wants to see each block
    return NULL;
#endif
    if (size > SMALL_MOST) return NULL;
    if (room == NULL) {
        room = malloc(SMALL_ROOM);
        if (room == NULL) return NULL;
        heap = multi_heap_register(room, SMALL_ROOM);
    }
    void* p = multi_heap_malloc(heap, size);
    if (p == NULL) outside++;  // the large heap has it
    return p;
}
bool ef_small_free(void* p) {
    if (room == NULL || (char*)p < room || (char*)p >= room + SMALL_ROOM) return false;
    multi_heap_free(heap, p);
    return true;
}
int  ef_small_now(void) { return heap ? SMALL_ROOM - (int)multi_heap_free_size(heap) : 0; }
void ef_small_figures(int* most, int* all, int* not_in) {
    *all = SMALL_ROOM, *not_in = outside;
    *most = heap ? SMALL_ROOM - (int)multi_heap_minimum_free_size(heap) : 0;
}
