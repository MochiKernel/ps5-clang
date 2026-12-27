#pragma once
/* Builds a game's code file out of its program: the lifter, the compiler and the linker in one process, all at the same time.
   An unfinished build goes on where it was: what is compiled already is kept (the lifter starts again). */
#include <stddef.h>
#include <stdint.h>

enum { BUILD_READ, BUILD_FIND, BUILD_TRANSLATE, BUILD_COMPILE, BUILD_LINK, BUILD_STEPS };

typedef struct {
    const char *app;       /* the folder with lifter/ and port/ (see port.py), only read */
    const char *exefs;     /* the game's program, only read */
    const char *work;      /* a folder of its own for everything that is made; game_code.so and sa/image/image.bin are the results */
    int threads;           /* for the compiler, at most 13; the lifter has one more, which compiles too when it is done */
    void (*say)(const char *text);                          /* the log */
    void (*step)(int number, int state, const char *text);  /* a step of the above became one of ui.h's states */
    size_t (*spare)(void);  /* how much memory is free; NULL: always enough */
} BuildPlan;

/* Can be read at any time. */
typedef struct {
    long functions, functions_all;     /* turned into C, and in the game */
    long files, files_done, files_kept;/* handed to the compiler, compiled, and of those from an earlier try */
    uint64_t bytes, bytes_done;        /* the same in C */
    long pauses;                       /* seconds that threads waited for memory, all together */
    double compile_seconds;            /* since the first file came */
} BuildProgress;

int build_run(const BuildPlan *plan);  /* 1 if everything was made; once in a process, on a thread with 64 MB of stack */
void build_progress(BuildProgress *out);
