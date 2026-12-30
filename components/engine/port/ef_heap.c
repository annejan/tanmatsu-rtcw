// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A heap for the engine alone. In the system's heap 12.5 MB were free after a level, but the largest block had 2.8 MB, and after the next
// one 1.5 MB (badge, 2026-12-30): small blocks that others keep (the drivers, the C library, tasks) had come to lie between the engine's
// and stayed when a level went. A third level then had 4.2 MB left in pieces of 49 KB. The PC's build, where only the engine asks for
// memory, had 10.7 MB in one block at the same place. So the engine takes nearly all of the PSRAM in one block, and shares it with nobody.
#define EF_HEAP_C
#include "ef_heap.h"
#include <stdint.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "multi_heap.h"
#include "tpk_sdlog.h"

// For the others: the pictures of the display (576 KB) and the ring of the sound (32 KB) come after ef_heap_start(), and 22 KB more
// were seen; the rest is spare.
#define OTHERS (960 * 1024)
#define SPARE  (200 * 1024)  // the engine does not take the last of the system's heap

static multi_heap_handle_t heap;
static char               *room, *room_end;
static portMUX_TYPE        lock = portMUX_INITIALIZER_UNLOCKED;
#define KNOWN 600
static void**              known;  // the blocks that others had before the engine began
static int                 num_known;

typedef struct { void* p; size_t size; } block_t;
typedef struct { block_t* to; int most, count; } list_t;
static bool list_used(walker_heap_into_t where, walker_block_info_t b, void* user) {
    list_t* l = user;
    (void)where;
    if (b.used && b.ptr != (void*)room && b.ptr != (void*)known) {
        if (l->count < l->most) l->to[l->count] = (block_t){b.ptr, b.size};
        l->count++;
    }
    return true;
}
void ef_heap_start(void) {
    if (heap != NULL) return;
    known = heap_caps_malloc(KNOWN * sizeof(*known), MALLOC_CAP_SPIRAM);
    block_t* all = heap_caps_malloc(KNOWN * sizeof(*all), MALLOC_CAP_SPIRAM);
    if (known != NULL && all != NULL) {
        list_t l = {all, KNOWN, 0};
        heap_caps_walk(MALLOC_CAP_SPIRAM, list_used, &l);
        for (int i = 0; i < l.count && i < KNOWN; i++) known[num_known++] = all[i].p;
    }
    heap_caps_free(all);
    const size_t free_ = heap_caps_get_free_size(MALLOC_CAP_SPIRAM), largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    size_t       size  = free_ > OTHERS ? free_ - OTHERS : 0;
    if (size > largest) size = largest;
    size &= ~(size_t)127;
    room = heap_caps_aligned_alloc(128, size, MALLOC_CAP_SPIRAM);
    if (room == NULL) {  // the search wants more than the block for the alignment
        size -= 512 * 1024;
        room = heap_caps_aligned_alloc(128, size, MALLOC_CAP_SPIRAM);
    }
    if (room != NULL) {
        room_end = room + size;
        heap     = multi_heap_register(room, size);
        multi_heap_set_lock(heap, &lock);
    }
    tpk_sdlog_printf("The engine's heap: %u bytes of the %u that were free (largest block %u); %u for the others\n", room ? (unsigned)size : 0,
                     (unsigned)free_, (unsigned)largest, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}
static bool ours(const void* p) { return (const char*)p >= room && (const char*)p < room_end; }

void* ef_malloc(size_t size) { return ef_memalign(4, size); }
void* ef_memalign(size_t align, size_t size) {
    if (size == 0) return NULL;
    void* p = heap ? (align > 4 ? multi_heap_aligned_alloc(heap, size, align) : multi_heap_malloc(heap, size)) : NULL;
    if (p == NULL && (heap == NULL || heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > size + SPARE)) p = heap_caps_aligned_alloc(align, size, MALLOC_CAP_SPIRAM);
    return p;
}
void* ef_calloc(size_t count, size_t size) {
    if (size != 0 && count > SIZE_MAX / size) return NULL;
    void* p = ef_malloc(count * size);
    if (p != NULL) memset(p, 0, count * size);
    return p;
}
void ef_free(void* p) {
    if (p == NULL) return;
    if (ours(p)) multi_heap_free(heap, p);
    else free(p);
}
void* ef_realloc(void* p, size_t size) {
    if (p == NULL) return ef_malloc(size);
    if (size == 0) {
        ef_free(p);
        return NULL;
    }
    const size_t had = ours(p) ? multi_heap_get_allocated_size(heap, p) : heap_caps_get_allocated_size(p);
    void*        to  = ours(p) ? multi_heap_realloc(heap, p, size) : NULL;
    if (to != NULL) return to;
    to = ef_malloc(size);
    if (to != NULL) memcpy(to, p, had < size ? had : size), ef_free(p);
    return to;
}
size_t ef_heap_left(void) {
    const size_t others = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    return (heap ? multi_heap_free_size(heap) : 0) + (others > SPARE ? others - SPARE : 0);
}
size_t ef_heap_free_now(bool least) { return heap == NULL ? 0 : least ? multi_heap_minimum_free_size(heap) : multi_heap_free_size(heap); }
void ef_heap_figures(unsigned* left, unsigned* largest, unsigned* least) {
    multi_heap_info_t i = {0};
    if (heap) multi_heap_get_info(heap, &i);
    else heap_caps_get_info(&i, MALLOC_CAP_SPIRAM);
    *left = i.total_free_bytes, *largest = i.largest_free_block, *least = i.minimum_free_bytes;
}

// What keeps the holes apart: runs of used blocks between two holes of 64 KB or more, with the largest three of each
enum { HOLE = 64 * 1024, RUNS = 24 };
typedef struct { size_t hole, used, big[3]; int blocks; } run_t;
static run_t runs[RUNS];
static int   num_runs;
static bool  each(void* p, size_t size, int used, void* user) {
    (void)p, (void)user;
    run_t* r = &runs[num_runs < RUNS ? num_runs : RUNS - 1];
    if (!used) {
        if (size < HOLE) return true;
        r->hole = size, num_runs++;
        if (num_runs < RUNS) runs[num_runs] = (run_t){0};
        return true;
    }
    r->used += size, r->blocks++;
    for (int i = 0; i < 3; i++) {
        if (size <= r->big[i]) continue;
        for (int k = 2; k > i; k--) r->big[k] = r->big[k - 1];
        r->big[i] = size;
        break;
    }
    return true;
}
void ef_heap_tell(const char* why) {
    if (heap == NULL) return;
    runs[0] = (run_t){0}, num_runs = 0;
    multi_heap_walk(heap, each, NULL);
    for (int i = 0; i <= num_runs && i < RUNS; i++) {
        const run_t* r = &runs[i];
        tpk_sdlog_printf("heap %s: %u bytes in %d blocks (%u, %u, %u), then a hole of %u\n", why, (unsigned)r->used, r->blocks, (unsigned)r->big[0],
                         (unsigned)r->big[1], (unsigned)r->big[2], (unsigned)r->hole);
    }
    enum { MOST = 1000 };
    block_t* all = heap_caps_malloc(MOST * sizeof(*all), MALLOC_CAP_SPIRAM);
    if (all == NULL) return;
    list_t l = {all, MOST, 0};
    heap_caps_walk(MALLOC_CAP_SPIRAM, list_used, &l);
    size_t sum = 0;
    int    count = 0;
    for (int i = 0; i < l.count && i < MOST; i++) {
        bool old = all[i].p == (void*)all;
        for (int k = 0; k < num_known && !old; k++) old = known[k] == all[i].p;
        if (old) continue;
        sum += all[i].size;
        if (count++ < 40) {
            const uint32_t* w = all[i].p;
            tpk_sdlog_printf("heap of the others: %u bytes at %p: %08x %08x %08x\n", (unsigned)all[i].size, all[i].p, (unsigned)w[0], (unsigned)w[1], (unsigned)w[2]);
        }
    }
    tpk_sdlog_printf("heap of the others: %u bytes in %d blocks since the engine began, %u free\n", (unsigned)sum, count,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    heap_caps_free(all);
}
