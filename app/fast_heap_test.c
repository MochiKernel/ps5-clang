/* cc -DFAST_HEAP_TEST -O2 app/fast_heap.c app/fast_heap_test.c && ./a.out : threads allocate, resize, hand over and free at random;
   every piece keeps a pattern that a wrong overlap would spoil. */
#include "fast_heap.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

char *test_range;
atomic_size_t test_used = 1 << 20, test_other;
void *__wrap_malloc(size_t), *__wrap_calloc(size_t, size_t), *__wrap_realloc(void *, size_t);
void __wrap_free(void *);
size_t __wrap_malloc_usable_size(const void *);
int __wrap_posix_memalign(void **, size_t, size_t);

enum { THREADS = 12, HOLD = 4000, TURNS = 3000000 };
static _Atomic(unsigned char *) passed[64];
static atomic_int errors;

static void fill(unsigned char *p, size_t n, unsigned tag) {
    memcpy(p, &(uint32_t){(uint32_t)n}, 4);
    memset(p + 4, (int)(tag | 1), n - 4);
}
static void check(const unsigned char *p) {
    uint32_t n;
    memcpy(&n, p, 4);
    for (size_t i = 4; i < n; i += n > 600 ? 61 : 1) if (p[i] != p[4]) { errors++; return; }
    if (n > 4 && p[n - 1] != p[4]) errors++;
}
static void *run(void *at) {
    const int id = (int)(intptr_t)at;
    if (id < THREADS - 1) fast_heap_enter(id); /* the last thread has no heap of its own */
    uint64_t r = 88172645463325252ull + (unsigned)id;
    static unsigned char *hold[THREADS][HOLD];
    for (int t = 0; t < TURNS; t++) {
        if (t % 100000 == 99999) fast_heap_tidy();
        r ^= r << 13, r ^= r >> 7, r ^= r << 17;
        unsigned char **h = &hold[id][r % HOLD];
        size_t n = 8 + (r >> 20) % ((r >> 40) % 8 ? 200 : (r >> 44) % 64 ? 5000 : 60000);
        if (!*h) {
            if ((r >> 50) % 16) *h = __wrap_malloc(n);
            else {
                *h = __wrap_calloc(1, n);
                for (size_t i = 0; i < n && i < 4096; i++) if ((*h)[i]) { errors++; break; }
            }
            if ((uintptr_t)*h % 16 || __wrap_malloc_usable_size(*h) < n) errors++;
            fill(*h, n, (unsigned)(r >> 30));
        } else if ((r >> 52) % 4 == 0) {
            check(*h);
            const unsigned char mark = (*h)[4];
            uint32_t old;
            memcpy(&old, *h, 4);
            *h = __wrap_realloc(*h, n);
            for (size_t i = 4; i < (old < n ? old : n); i += 13) if ((*h)[i] != mark) { errors++; break; }
            fill(*h, n, (unsigned)(r >> 30));
        } else if ((r >> 52) % 4 == 1) { /* give it to another thread */
            unsigned char *other = atomic_exchange(&passed[(r >> 12) % 64], *h);
            if (other) check(other);
            *h = other;
        } else {
            check(*h);
            __wrap_free(*h);
            *h = NULL;
        }
    }
    for (int i = 0; i < HOLD; i++) if (hold[id][i]) { check(hold[id][i]); __wrap_free(hold[id][i]); hold[id][i] = NULL; }
    fast_heap_leave();
    return NULL;
}
static void check_free(unsigned char *p) { if (p) check(p), __wrap_free(p); }
int main(void) {
    test_range = mmap(NULL, (size_t)16 << 30, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (test_range == MAP_FAILED) return 2;
    for (int round = 0; round < 3; round++) {
        pthread_t t[THREADS];
        for (int i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, run, (void *)(intptr_t)i);
        for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
        for (int i = 0; i < 64; i++) { check_free(atomic_exchange(&passed[i], NULL)); }
        const size_t given = fast_heap_release();
        printf("round %d: %d errors, %.0f MB asked for, %.0f MB given back\n", round, errors, test_used / 1e6, given / 1e6);
    }
    fast_heap_enter(0);
    void *p[8];
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < 100000000; i++) {
        if (i >= 8) __wrap_free(p[i % 8]);
        p[i % 8] = __wrap_malloc(32 + (i & 63));
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("%.1f ns for one malloc and one free\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1e8);
    return errors != 0;
}
