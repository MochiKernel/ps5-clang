/* See fast_heap.h. The functions replace malloc and its family, through ps5-kit's --wrap options (its own are in heap_wrap.o, which
   the linker leaves out because these are here). SPDX-License-Identifier: GPL-3.0-or-later */
#include "fast_heap.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef FAST_HEAP_TEST
#include "fast_heap_test.h"
#else
#include <ps5platform/heap.h>
void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *old, size_t size);
void __real_free(void *p);
int __real_posix_memalign(void **out, size_t align, size_t size);
size_t __real_malloc_usable_size(const void *p);
static uintptr_t heap_base(void) {
    struct ps5_heap_stats s;
    ps5_heap_stats(&s);
    return s.range_base;
}
#endif

/* (The control block at fs:0 does not begin with its own address on the PS5, so it can't be the key.) */
static uintptr_t thread_key(void) { return (uintptr_t)pthread_self(); }

enum {
    PAGE_BITS = 16, PAGE = 1 << PAGE_BITS,             /* a page holds pieces of one size */
    BLOCK = 8 << 20,                                   /* pages come from the kit's heap in blocks */
    LARGEST = 32768,
    CLASSES = 64 + 5 * 4,                              /* 16 to 1024 in steps of 16, then four sizes for each doubling */
    PAGES = (int)(PS5_HEAP_RANGE >> PAGE_BITS) + 1,
};

typedef struct Piece { struct Piece *next; } Piece;
typedef struct {
    Piece *free[CLASSES];
    char *fresh[CLASSES], *fresh_end[CLASSES];         /* the part of the newest page that was never used */
    char padding[128];
} Heap;
static Heap heaps[FAST_HEAPS];
static uint8_t page_class[PAGES];                      /* the class of a page's pieces and 1; 0: not ours */
static _Atomic uintptr_t base;

static pthread_mutex_t page_lock = PTHREAD_MUTEX_INITIALIZER;
static char *block, *block_end;
static _Atomic(Piece *) returned[CLASSES];             /* pieces that a thread without a heap gave back */

/* thread_key -> heap. Only a thread itself writes its own entry, and only its own entry can match its key. */
enum { SLOTS = 256 };
static struct { atomic_uintptr_t key; Heap *heap; } slots[SLOTS];
static unsigned slot_of(uintptr_t key) { return (unsigned)((key >> 4) * 0x9e3779b97f4a7c15ull >> 56); }

static Heap *my_heap(void) {
    const uintptr_t key = thread_key();
    for (unsigned i = slot_of(key), n = 0; n < FAST_HEAPS * 2; i = (i + 1) % SLOTS, n++) {
        const uintptr_t k = atomic_load_explicit(&slots[i].key, memory_order_relaxed);
        if (k == key) return slots[i].heap;
        if (!k) return NULL;
    }
    return NULL;
}

void fast_heap_enter(int index) {
    const uintptr_t key = thread_key();
    pthread_mutex_lock(&page_lock);
    if (!base) {
        ps5_heap_free(ps5_heap_malloc(16)); /* the heap has no address before its first piece */
        base = heap_base() & -(uintptr_t)PAGE;
    }
    pthread_mutex_unlock(&page_lock);
    for (unsigned i = slot_of(key);; i = (i + 1) % SLOTS) {
        uintptr_t k = atomic_load(&slots[i].key);
        if (k == key) { slots[i].heap = &heaps[index]; return; }
        if (!k && atomic_compare_exchange_strong(&slots[i].key, &k, 1)) { /* 1: taken, matches no thread */
            slots[i].heap = &heaps[index];
            atomic_store(&slots[i].key, key);
            return;
        }
        if (k == 2 && atomic_compare_exchange_strong(&slots[i].key, &k, 1)) { /* 2: a thread left */
            slots[i].heap = &heaps[index];
            atomic_store(&slots[i].key, key);
            return;
        }
    }
}
void fast_heap_leave(void) {
    const uintptr_t key = thread_key();
    for (unsigned i = slot_of(key), n = 0; n < SLOTS; i = (i + 1) % SLOTS, n++)
        if (atomic_load(&slots[i].key) == key) { atomic_store(&slots[i].key, 2); return; }
}

static int class_of(size_t size) {
    if (size <= 1024) return size ? (int)((size - 1) >> 4) : 0;
    const int top = 63 - __builtin_clzll(size - 1);    /* 10 for 1025 to 2048 */
    return 64 + (top - 10) * 4 + (int)((size - 1) >> (top - 2) & 3);
}
static size_t size_of(int c) {
    if (c < 64) return (size_t)(c + 1) << 4;
    const int top = (c - 64) / 4 + 10;
    return ((size_t)4 + (c - 64) % 4 + 1) << (top - 2);
}

static __attribute__((noinline)) void *refill(Heap *h, int c) {
    const size_t size = size_of(c);
    if (atomic_load_explicit(&returned[c], memory_order_relaxed)) {
        Piece *all = atomic_exchange(&returned[c], NULL);
        if (all) {
            h->free[c] = all->next;
            return all;
        }
    }
    pthread_mutex_lock(&page_lock);
    if (block == block_end) {
        block = ps5_heap_memalign(PAGE, BLOCK);
        block_end = block ? block + BLOCK : NULL;
    }
    char *page = block;
    if (page) {
        block += PAGE;
        page_class[((uintptr_t)page - base) >> PAGE_BITS] = (uint8_t)(c + 1);
    }
    pthread_mutex_unlock(&page_lock);
    if (!page) return NULL;
    h->fresh[c] = page + size;
    h->fresh_end[c] = page + PAGE / size * size;
    return page;
}

/* The class of one of our pieces, or -1. */
static int class_at(const void *p) {
    const uintptr_t page = ((uintptr_t)p - base) >> PAGE_BITS;
    return base && page < PAGES ? page_class[page] - 1 : -1;
}

void *__wrap_malloc(size_t size) {
    Heap *h = size <= LARGEST ? my_heap() : NULL;
    if (h) {
        const int c = class_of(size);
        Piece *p = h->free[c];
        if (p) {
            h->free[c] = p->next;
            return p;
        }
        if (h->fresh[c] != h->fresh_end[c]) {
            void *out = h->fresh[c];
            h->fresh[c] += size_of(c);
            return out;
        }
        void *out = refill(h, c);
        if (out) return out;
    }
    void *out = ps5_heap_malloc(size);
    return out ? out : __real_malloc(size);
}

void __wrap_free(void *p) {
    if (!p) return;
    const int c = class_at(p);
    if (c >= 0) {
        Piece *piece = p;
        Heap *h = my_heap();
        if (h) {
            piece->next = h->free[c];
            h->free[c] = piece;
        } else { /* refill takes the whole list at once, so a piece can't come back while this looks at it */
            Piece *head = atomic_load(&returned[c]);
            do piece->next = head;
            while (!atomic_compare_exchange_weak(&returned[c], &head, piece));
        }
    } else if (ps5_heap_owns(p)) ps5_heap_free(p);
    else __real_free(p);
}

void *__wrap_calloc(size_t count, size_t size) {
    size_t bytes;
    if (__builtin_mul_overflow(count, size, &bytes)) {
        errno = ENOMEM;
        return NULL;
    }
    if (bytes <= LARGEST && my_heap()) {
        void *p = __wrap_malloc(bytes);
        return p ? memset(p, 0, bytes) : NULL;
    }
    void *out = ps5_heap_calloc(count, size);
    return out ? out : __real_calloc(count, size);
}

size_t __wrap_malloc_usable_size(const void *p) {
    const int c = p ? class_at(p) : 0;
    return !p ? 0 : c >= 0 ? size_of(c) : ps5_heap_owns(p) ? ps5_heap_usable_size(p) : __real_malloc_usable_size(p);
}

void *__wrap_realloc(void *old, size_t size) {
    if (!old) return __wrap_malloc(size);
    const int c = class_at(old);
    if (c < 0 && !ps5_heap_owns(old)) return __real_realloc(old, size);
    if (c < 0 && size > LARGEST) {
        void *out = ps5_heap_realloc(old, size);
        if (out) return out;
    }
    const size_t have = c >= 0 ? size_of(c) : ps5_heap_usable_size(old);
    if (size <= have && size > have / 2) return old;
    void *out = __wrap_malloc(size);
    if (!out) return NULL;
    memcpy(out, old, size < have ? size : have);
    __wrap_free(old);
    return out;
}

void *__wrap_reallocf(void *old, size_t size) {
    void *out = __wrap_realloc(old, size);
    if (!out && size) __wrap_free(old);
    return out;
}
void *__wrap_reallocarray(void *old, size_t count, size_t size) {
    size_t bytes;
    if (!__builtin_mul_overflow(count, size, &bytes)) return __wrap_realloc(old, bytes);
    errno = ENOMEM;
    return NULL;
}

void *__wrap_memalign(size_t align, size_t size) {
    if (align <= 16) return __wrap_malloc(size);
    void *out = ps5_heap_memalign(align, size);
    if (!out && __real_posix_memalign(&out, align, size)) return NULL;
    return out;
}
void *__wrap_aligned_alloc(size_t align, size_t size) { return __wrap_memalign(align, size); }
int __wrap_posix_memalign(void **out, size_t align, size_t size) {
    if (align < sizeof(void *) || (align & (align - 1))) return EINVAL;
    return (*out = __wrap_memalign(align, size)) ? 0 : ENOMEM;
}
