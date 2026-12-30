// The part of the ESP-IDF's multi_heap.h that components/engine/port/ef_small.c uses: host/heap.c has it.
#include <stddef.h>
typedef struct multi_heap_info *multi_heap_handle_t;
multi_heap_handle_t multi_heap_register(void *start, size_t size);
void  *multi_heap_malloc(multi_heap_handle_t heap, size_t size);
void   multi_heap_free(multi_heap_handle_t heap, void *p);
size_t multi_heap_free_size(multi_heap_handle_t h);
size_t multi_heap_minimum_free_size(multi_heap_handle_t heap);
