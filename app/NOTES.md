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

## The lifter (Mac M4, Splatoon Raiders)

- `lifter/run_lift.py` runs ps5-kit's lifter in one process, with `lifter/_lift.cpp` instead of the packages numpy, lz4 and capstone and of the
  a64emit library. All 81 files are byte for byte those of the ordinary lift with ten processes. (Squid2Recomp's build removes 22 stubs from
  `a64_stubs.c` afterwards, so compare with the file before that.)
- 182 s, 2.2 GB: finding 257,323 functions (18.4 million instructions) 20 s, writing the C 118 s, splitting 8 s, patches 7 s, page marks 20 s,
  tables 4 s. The coverage report (12 s) is left out.
- On the PS5 (firmware 13.60, Python 3.12.3 in the app, one thread): 679 s, at most 2.6 GB, and all 81 files byte for byte the computer's.
  Writing the C 452 s, splitting 26 s, patches 11 s, page marks 91 s, tables 15 s. That is 3.7 times the Mac's time.
- What stopped the first two tries: ps5-kit's `ps5_sysconf` called itself (`app/missing.c`), and Python wants the current folder, which an app
  doesn't have, unless its program name has a folder (`lifter/python.c`).
- To build `_lift` for a computer's Python: `clang++ -std=c++20 -O2 -bundle -undefined dynamic_lookup -I<Python's include>
  -DTRANSLATOR='"<ps5-kit>/kit/src/third_party/a64-kit/lift/suyu/arm64_to_c.h"' lifter/_lift.cpp -o _lift.so`, then `lifter/test_lift.py <ps5-kit>/kit/src`.

## The linker (Splatoon Raiders, 78 objects, 691 MB)

- `app/linker.cpp` is LLD as a function. The Mac's result, twice in one process: 5 s, 2.0 GB, byte for byte the `game_code.so` (472 MB) of ld.lld.
- On the PS5 (`linker/test_app.py`, 2026-12-27): 4.7 s with 12 threads (first read of the objects), 3.6 s with 1 thread right after; at most
  1.5 GB; both files the computer's. The threads don't matter: reading and writing is most of it.

## All in one (Splatoon Raiders, 257,323 functions, 1497 MB of C in 350 files)

`builder/`: the lifter's thread writes the C while 12 threads compile it; it compiles too when it is done. On the PS5 (2026-12-27) the result,
450 MB, is byte for byte the Mac's.

| Run | What happened |
|---|---|
| Mac M4, 9 threads | 14 min 40 s, 7.1 GB |
| PS5, 1 | out of memory after 10 minutes with 81 files: see below |
| PS5, 2 | went on with those: everything compiled 17.5 minutes after the start, at most 9.5 GB. The link had no memory for its output |
| PS5, 3 | only linked: 6.5 s, and the file is the Mac's |

- From nothing it should take about 20 minutes. One run from start to end, with the link right after the compiler, was not measured yet.
- `fast_heap.c` kept every page for the size it was first used for, in every thread, so each new kind of file added memory. Now a thread gives its
  empty pages to all after each file (0.2 s): 32 files on the Mac with 9 threads take 3.5 GB instead of 4.6 GB. The objects are the same.
- LLVM takes the linker's output from mmap, which has less than 1 GB in an app. `linker.cpp` takes it from the heap instead.
- The machine code differs a little from that of ps5-kit's own 25 MB files, because the compiler sees other neighbours of a function. The C is
  the same: every function was compared with the ordinary build's.
- On a computer: `builder/port.py PROJECT SPLIT FILES`, `builder/host_build.sh PROGRAM`, then `PROGRAM FILES EXEFS WORK THREADS`. Python's
  `lib-dynload/*.so` have to be linked into FILES/lifter for that.
