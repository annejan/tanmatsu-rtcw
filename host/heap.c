// The badge's heap on the PC: the same allocator (TLSF, from the ESP-IDF that builds the app) in one piece of memory of the badge's size.
// RT_HEAP=<bytes free when the engine starts>: then each block that our own code asks for comes from it, in the badge's order, and a level
// that does not fit there does not fit here. Without RT_HEAP this file does nothing. The build is 32 bits, so the blocks are as large as the badge's.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define tlsf_check_hook rt_tlsf_check_hook  // only the poisoned heap has them
#include "tlsf.c"

static tlsf_t   heap;
static char    *arena;
static size_t   arena_size, room, least;
static uint16_t *slots;  // whose block begins here: host/stats.c

int heap_on(void) {
    static int asked;
    if (!asked) {
        asked = 1;
        const char *e = getenv("RT_HEAP");
        if (e && atoi(e) > 0) {
            // tlsf_create_with_pool() keeps its tables in the piece: they are not part of what the badge calls free
            const size_t tables = 8192, all = atoi(e) + tables;
            arena_size = all;
            arena      = mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            slots      = mmap(NULL, all / 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            tlsf_t t   = tlsf_create_with_pool(arena, all, 0);
            room = least = all - tlsf_size(t) - tlsf_pool_overhead();
            heap = t;
        }
    }
    return heap != NULL;
}
int heap_has(const void *p) { return heap && (const char *)p >= arena && (const char *)p < arena + arena_size; }
// RT_STRANGER=<n>,<most>,<bytes>: at each n-th request somebody else takes some bytes too and keeps them, as in the badge's one heap for all.
static void stranger(void) {
    static int every = -1, most, size = 600, calls, kept;
    if (every < 0 && (every = 0, getenv("RT_STRANGER"))) sscanf(getenv("RT_STRANGER"), "%d,%d,%d", &every, &most, &size);
    if (every <= 0 || kept >= most || ++calls % every) return;
    void *p = tlsf_malloc(heap, size);
    if (p) kept++, room -= tlsf_block_size(p) + tlsf_alloc_overhead();
}
void *heap_give(size_t size, size_t align, int slot) {
    stranger();
    void *p = align > 16 ? tlsf_memalign(heap, align, (size + 3) & ~3u) : tlsf_malloc(heap, size);
    if (!p) return NULL;
    room -= tlsf_block_size(p) + tlsf_alloc_overhead();
    if (room < least) least = room;
    slots[((char *)p - arena) / 4] = slot;
    return p;
}
size_t heap_size(void *p) { return tlsf_block_size(p); }
int    heap_slot(void *p) { return slots[((char *)p - arena) / 4]; }
void   heap_take(void *p) {
    room += tlsf_block_size(p) + tlsf_alloc_overhead();
    tlsf_free(heap, p);
}
typedef struct { size_t most; int blocks, all, holes; long hole_bytes; } walk_t;
static bool walk(void *p, size_t size, int used, void *user) {
    walk_t *w = user;
    w->all++;
    if (!used && size > w->most) w->most = size;
    if (!used) w->holes++, w->hole_bytes += size;
    return true;
}
void rt_heap_figures(unsigned *free_, unsigned *largest, unsigned *least_) {
    walk_t w = {0};
    *free_ = *largest = *least_ = 0;
    if (!heap) return;
    tlsf_walk_pool(tlsf_get_pool(heap), walk, &w);
    *free_ = room, *largest = w.most ? tlsf_fit_size(heap, w.most) : 0, *least_ = least;
}
void rt_heap_least_new(void) { least = room; }
// What keeps the holes apart: RT_HEAP_MAP=1, after each line of ef_load_phase(). The owners of the used blocks between two holes of 16 KB or more.
extern void heap_owner(int slot, char *out);
enum { HOLE = 16384 };
static struct { int slot, n; size_t bytes; } own[4096]; static int owns; static size_t run; static void *run_at;
static void run_end(void) {
    if (!run) return;
    printf("[map] %8zu at %8zu used:", run, (size_t)((char *)run_at - arena));
    for (int k = 0; k < 6; k++) {
        int b = -1; char n[300];
        for (int i = 0; i < owns; i++) if (own[i].bytes && (b < 0 || own[i].bytes > own[b].bytes)) b = i;
        if (b < 0) break;
        heap_owner(own[b].slot, n), printf(" %zu in %d %s,", own[b].bytes, own[b].n, strrchr(n, ' ') ? strrchr(n, ' ') + 1 : n), own[b].bytes = 0;
    }
    printf("\n"), run = 0, owns = 0;
}
static bool map(void *p, size_t size, int used, void *user) {
    if (!used) { if (size >= HOLE) run_end(), printf("[map] %8zu at %8zu free\n", size, (size_t)((char *)p - arena)); return true; }
    if (!run) run_at = p;
    run += size + 4;
    const int s = heap_slot(p); int i = 0;
    while (i < owns && own[i].slot != s) i++;
    if (i == owns) { if (owns == 4096) return true; own[owns].slot = s, own[owns].n = 0, own[owns++].bytes = 0; }
    own[i].bytes += size + 4, own[i].n++;
    return true;
}
void rt_small_dump(const char *why);
void rt_heap_map(const char *why) {
    if (!strncmp(why, "models", 6)) rt_small_dump(why);
    if (!heap || !getenv("RT_HEAP_MAP")) return;
    printf("[map] == %s\n", why);
    tlsf_walk_pool(tlsf_get_pool(heap), map, NULL);
    run_end();
    fflush(stdout);
}

// ef_small.c's heap, as components/heap/multi_heap.c makes it
#include "multi_heap.h"
struct multi_heap_info { void *lock; size_t free_bytes, minimum; size_t size; tlsf_t tlsf; };
multi_heap_handle_t multi_heap_register(void *start, size_t size) {
    multi_heap_handle_t h = start;
    size -= sizeof *h;
    h->lock = NULL, h->size = size;
    h->tlsf = tlsf_create_with_pool((char *)start + sizeof *h, size, 0);
    h->free_bytes = h->minimum = size - tlsf_size(h->tlsf);
    extern multi_heap_handle_t rt_small_heap;
    rt_small_heap = h;
    return h;
}
void *multi_heap_malloc(multi_heap_handle_t h, size_t size) {
    void *p = size ? tlsf_malloc(h->tlsf, size) : NULL;
    if (!p) return NULL;
    h->free_bytes -= tlsf_block_size(p) + tlsf_alloc_overhead();
    if (h->free_bytes < h->minimum) h->minimum = h->free_bytes;
    return p;
}
void multi_heap_free(multi_heap_handle_t h, void *p) {
    h->free_bytes += tlsf_block_size(p) + tlsf_alloc_overhead();
    tlsf_free(h->tlsf, p);
}
size_t multi_heap_free_size(multi_heap_handle_t h) { return h->free_bytes; }
size_t multi_heap_minimum_free_size(multi_heap_handle_t h) { return h->minimum; }

// RT_SMALL_DUMP=<file>: the used blocks of the small heap, their size and their text, after each phase of a load
multi_heap_handle_t rt_small_heap;
static bool small_block(void *p, size_t size, int used, void *user) {
    if (!used) return true;
    fprintf(user, "%zu ", size);
    for (size_t i = 0; i < size && i < 120; i++) { const char c = ((char *)p)[i]; if (c >= 32 && c < 127) fputc(c, user); else if (i % 4 == 0) fputc('.', user); }
    fputc('\n', user);
    return true;
}
void rt_small_dump(const char *why) {
    static int n; char name[300];
    if (!getenv("RT_SMALL_DUMP") || !rt_small_heap) return;
    snprintf(name, sizeof name, "%s.%02d", getenv("RT_SMALL_DUMP"), n++);
    FILE *f = fopen(name, "w");
    if (f) tlsf_walk_pool(tlsf_get_pool(rt_small_heap->tlsf), small_block, f), fclose(f);
}
