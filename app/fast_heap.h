#pragma once
/* A quick memory allocator for the compiler's threads. A compile asks for small pieces of memory millions of times; ps5-kit's heap
   takes a lock for each, and has eight locks for all threads. Here each compiler thread has its own free pieces and needs no lock.
   Every other thread, and every large piece, still uses ps5-kit's heap. */
enum { FAST_HEAPS = 16 };
/* This thread uses heap number index (0 to FAST_HEAPS - 1) until fast_heap_leave. No two threads may use one at the same time. */
void fast_heap_enter(int index);
void fast_heap_leave(void);
