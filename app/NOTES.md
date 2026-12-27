# Measurements on a PS5 (firmware 13.60)

One 25.4 MB file of generated C, ps5-kit's options (-O1), 13 cores visible, 11.73 GB of direct memory.

| At once | Time | CPU time | Most memory |
|---|---|---|---|
| 1 | 160.4 s | 160.2 s | 1.75 GB |
| 4 | 188.5 s | 746.9 s | 6.76 GB |

- 6 or more of these do not fit in memory: the files have to be cut into smaller pieces first.
- The object is the same as ordinary Clang 18.1.8 makes on a Mac (all 13,451 sections but `.comment`, the version). The Mac takes 40 s.
- Never call `ps5_heap_stats` while the compiler works: it locks the heap and visits every block. Twenty calls a second made one file take 1250 s.

## The same file in 6 parts of 4 MB, all threads

| Threads | Memory | Code | Time | CPU time | Most memory | Whole game (1476 MB) |
|---|---|---|---|---|---|---|
| 1 | ps5-kit's heap | 4.3 MB | 28.1 s | 27.9 s | 0.37 GB | |
| 1 | fast_heap.c | 4.3 MB | 23.4 s | 23.4 s | 0.66 GB | |
| 12 | ps5-kit's heap | 102.5 MB | 138.1 s | 1303.8 s | 3.71 GB | 33 min |
| 12 | fast_heap.c | 102.5 MB | 85.4 s | 843.8 s | 4.46 GB | 20.5 min |
| 8 | fast_heap.c | 102.5 MB | 107.3 s | 764.0 s | 4.69 GB | 26 min |
| 13 | fast_heap.c | 111.0 MB | 104.9 s | 1091.6 s | 5.13 GB | 23 min |

- Every object was the same in every run. In these short runs some threads have nothing to do at the end (12 threads: 70 s of work each in 85 s).
- The estimate assumes that this file is like the other 57. It leaves out lifting and linking.
- ps5-kit has 512 MB for all thread stacks: 64 MB each allowed only 8 threads. fs:0 is not the address of the thread's control block on the PS5.
- Profile: finding captured pointers is about 9% of the time (LLVM's visited set is per use; per value would do). Homebrew's Clang is faster partly
  because it is built with a profile (PGO); that is open for ours.

## The lifter, before any work on it (Mac M4, one process, Splatoon Raiders)

- Finding 257,323 functions (18.4 million instructions): 19 s. Coverage report: 12 s, not needed for a build. Memory: 2.2 GB.
- Writing the C: about 170 s in one process (a sample of 1 in 25 functions took 6.7 s), of which the C++ translator is a small part.
- With the edits after it (30 to 50 s), about 4 minutes on the Mac in one process; the PS5 is 4 to 5 times slower for one thread.
