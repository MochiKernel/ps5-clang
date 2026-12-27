/* Stands in for ps5-kit's heap when fast_heap.c is tested on a computer (fast_heap_test.c). */
#pragma once
#include <stdbool.h>
#include <stdlib.h>
#include <sys/mman.h>
#define PS5_HEAP_RANGE ((size_t)16 << 30)
extern char *test_range;
extern atomic_size_t test_used, test_other;
/* A block of 16 bytes before each piece keeps its size; nothing is given back. */
static inline void *ps5_heap_memalign(size_t align, size_t size) {
    if (align < 16) align = 16;
    const size_t at = atomic_fetch_add(&test_used, size + align * 2);
    if (at + size + align * 2 > PS5_HEAP_RANGE) return NULL;
    char *p = (char *)(((uintptr_t)test_range + at + 16 + align - 1) & -align);
    ((size_t *)p)[-1] = size;
    return p;
}
static inline void *ps5_heap_malloc(size_t size) { return ps5_heap_memalign(16, size); }
static inline void *ps5_heap_calloc(size_t n, size_t size) { return ps5_heap_malloc(n * size); }
static inline size_t ps5_heap_usable_size(const void *p) { return ((const size_t *)p)[-1]; }
static inline void ps5_heap_free(void *p) { (void)p; atomic_fetch_add(&test_other, 1); }
static inline void *ps5_heap_realloc(void *old, size_t size) {
    void *p = ps5_heap_malloc(size);
    const size_t have = ps5_heap_usable_size(old);
    return p ? memcpy(p, old, have < size ? have : size) : NULL;
}
static inline bool ps5_heap_owns(const void *p) { return (uintptr_t)p - (uintptr_t)test_range < PS5_HEAP_RANGE; }
static inline uintptr_t heap_base(void) { return (uintptr_t)test_range; }
#define __real_malloc(n) malloc(n)
#define __real_calloc(c, n) calloc(c, n)
#define __real_realloc(p, n) realloc(p, n)
#define __real_free(p) free(p)
#define __real_posix_memalign(o, a, n) posix_memalign(o, a, n)
#define __real_malloc_usable_size(p) 0
