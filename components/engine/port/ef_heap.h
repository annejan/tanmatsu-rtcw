// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's own heap (ef_heap.c). Included before each file of the engine, the game and softgl in the badge's build: their malloc()
// is this one. The PC's build does not have it: host/heap.c stands for it there.
#pragma once
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
void*  ef_malloc(size_t size);
void*  ef_calloc(size_t count, size_t size);
void*  ef_realloc(void* p, size_t size);
void*  ef_memalign(size_t align, size_t size);
void   ef_free(void* p);          // of this heap or of the system's
void   ef_heap_start(void);       // before the engine
size_t ef_heap_left(void);        // free in both, less what the system keeps for itself
size_t ef_heap_free_now(bool least);  // of this heap; costs nothing
void   ef_heap_figures(unsigned* left, unsigned* largest, unsigned* least);
void   ef_heap_tell(const char* why);  // to the log: what lies between the holes, and what others took from the system's heap
#ifdef __cplusplus
}
#endif
#ifndef EF_HEAP_C
#define malloc(n)     ef_malloc(n)
#define calloc(n, m)  ef_calloc(n, m)
#define realloc(p, n) ef_realloc(p, n)
#define free(p)       ef_free(p)
#endif
