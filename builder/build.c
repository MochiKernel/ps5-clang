/* See build.h. SPDX-License-Identifier: GPL-3.0-or-later */
#include "build.h"
#include "compiler.h"
#include "linker.h"
#include "python.h"
#include "ui.h"
#ifdef __PROSPERO__
#include "fast_heap.h"
#else
static void fast_heap_enter(int index) { (void)index; }
static void fast_heap_leave(void) {}
static void fast_heap_tidy(void) {}
static size_t fast_heap_release(void) { return 0; }
#endif

#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { MOST_FILES = 1200, MOST_THREADS = 13, MOST_ARGS = 256, STACK = 16 << 20 };
#define MOST_WAITING (400ull << 20) /* bytes of C in memory before the lifter has to wait */
#define LEAST_SPARE (1200ull << 20) /* a file may need this much: with less, only the first thread starts another */

typedef struct {
    char name[40], object[80];
    char *text;
    size_t size;
} File;

static const BuildPlan *plan;
static char *args[MOST_ARGS];
static int arg_count;
static uint64_t options_hash;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
/* All below: with lock. */
static File files[MOST_FILES];
static int file_count, next_file, all_there, failed;
static uint64_t waiting;
static BuildProgress progress;
static double first_file, last_file;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
__attribute__((format(printf, 1, 2))) static void say(const char *format, ...) {
    char text[900];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    plan->say(text);
}
static void fail(void) {
    pthread_mutex_lock(&lock);
    failed = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}
static void fatal(const char *why) { say("LLVM GAVE UP: %s", why); }

static uint64_t hash(uint64_t h, const char *data, size_t size) {
    for (; size >= 8; data += 8, size -= 8) {
        uint64_t w;
        memcpy(&w, data, 8);
        h = (h ^ w) * 0x100000001b3ull;
        h ^= h >> 29;
    }
    for (; size; data++, size--) h = (h ^ (uint8_t)*data) * 0x100000001b3ull;
    return h ^ h >> 32;
}

/* A text file's lines, with {app} and {work} filled in. Returns how many, or -1. */
static int read_lines(const char *name, char **lines, int most) {
    char path[512], line[1024], out[1600];
    int n = 0;
    snprintf(path, sizeof path, "%s/port/%s", plan->app, name);
    FILE *f = fopen(path, "r");
    if (!f) return say("%s can't be read", path), -1;
    while (n < most && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        const char *folder = !strncmp(line, "{app}", 5) ? plan->app : !strncmp(line, "{work}", 6) ? plan->work : NULL;
        snprintf(out, sizeof out, "%s%s", folder ? folder : "", folder ? strchr(line, '}') + 1 : line);
        lines[n++] = strdup(out);
    }
    fclose(f);
    return n;
}

/* The lifter's side: takes a file of C. */
static int put(const char *name, const char *text, size_t size) {
    char *copy = malloc(size + 1);
    if (!copy) return say("no memory for %s", name), 0;
    memcpy(copy, text, size);
    copy[size] = 0;
    pthread_mutex_lock(&lock);
    while (waiting > MOST_WAITING && !failed) pthread_cond_wait(&changed, &lock);
    const int fine = !failed && file_count < MOST_FILES;
    if (fine) {
        if (!file_count) first_file = now();
        File *f = &files[file_count++];
        snprintf(f->name, sizeof f->name, "%s", name);
        f->text = copy;
        f->size = size;
        waiting += size;
        progress.files++;
        progress.bytes += size;
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&lock);
    if (!fine) free(copy);
    return fine;
}
static void lifted(long done, long all) {
    pthread_mutex_lock(&lock);
    progress.functions = done;
    progress.functions_all = all;
    pthread_mutex_unlock(&lock);
}

static int save(const char *path, const char *data, size_t size) { /* whole or not at all */
    char part[640];
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    int fine = f && fwrite(data, 1, size, f) == size;
    if (f && fclose(f)) fine = 0;
    return fine && !rename(part, path);
}

static int make(File *f, int *kept) {
    char path[600], why[800], *object = NULL;
    size_t size = 0;
    struct stat s;
    const uint64_t h = hash(options_hash, f->text, f->size);
    snprintf(f->object, sizeof f->object, "%s-%016llx.o", f->name, (unsigned long long)h);
    snprintf(path, sizeof path, "%s/obj/%s", plan->work, f->object);
    if ((*kept = !stat(path, &s) && s.st_size > 0)) return 1;
    if (!compiler_run((const char *const *)args, arg_count, f->name, f->text, f->size, &object, &size, why, sizeof why))
        return say("%s failed: %s", f->name, why), 0;
    const int fine = save(path, object, size);
    compiler_free(object);
    if (!fine) say("%s can't be written: is the disk full?", path);
    return fine;
}

static void *compile(void *index) {
    fast_heap_enter((int)(intptr_t)index);
    pthread_mutex_lock(&lock);
    for (;;) {
        while (!failed && next_file == file_count && !all_there) pthread_cond_wait(&changed, &lock);
        if (failed || next_file == file_count) break;
        if (index && plan->spare && plan->spare() < LEAST_SPARE) {
            progress.pauses++;
            pthread_mutex_unlock(&lock);
            sleep(1);
            pthread_mutex_lock(&lock);
            continue;
        }
        File *f = &files[next_file++];
        pthread_mutex_unlock(&lock);
        int kept = 0;
        const int fine = make(f, &kept);
        free(f->text);
        f->text = NULL;
        fast_heap_tidy();
        pthread_mutex_lock(&lock);
        waiting -= f->size;
        if (fine) progress.files_done++, progress.files_kept += kept, progress.bytes_done += f->size, last_file = now();
        else failed = 1;
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&lock);
    fast_heap_leave();
    return NULL;
}

void build_progress(BuildProgress *out) {
    pthread_mutex_lock(&lock);
    *out = progress;
    out->compile_seconds = first_file ? (all_there && progress.files_done == progress.files ? last_file : now()) - first_file : 0;
    pthread_mutex_unlock(&lock);
}

static int by_name(const void *a, const void *b) { return strcmp(((const File *)a)->name, ((const File *)b)->name); }

/* Which build the finished objects belong to: this program (port/version.txt) and the game's. 0 if that can't be read. */
static uint64_t build_key(void) {
    enum { ROOM = 4 << 20 };
    char path[600], *data = malloc(ROOM);
    uint64_t key = 0xcbf29ce484222325ull;
    int read = 0;
    for (int i = 0; data && i < 6; i++) {
        static const char *const names[] = {NULL, "main", "main.npdm", "rtld", "sdk", "subsdk0"};
        if (i) snprintf(path, sizeof path, "%s/%s", plan->exefs, names[i]);
        else snprintf(path, sizeof path, "%s/port/version.txt", plan->app);
        FILE *f = fopen(path, "rb");
        key = hash(key, "file", 4);
        for (size_t n; f && (n = fread(data, 1, ROOM, f)); read += i < 2) key = hash(key, data, n);
        if (f) fclose(f);
        else if (i < 2) read = -1000;
    }
    free(data);
    return read > 1 ? key : 0;
}
/* objects.txt: the key and the objects, once everything is compiled. With it a build that was closed after that only links. */
static void list_path(char *out, size_t size) { snprintf(out, size, "%s/objects.txt", plan->work); }
static int save_list(uint64_t key) {
    static char text[MOST_FILES * 80 + 32];
    char path[600];
    int n = snprintf(text, sizeof text, "%016llx\n", (unsigned long long)key);
    for (int i = 0; i < file_count; i++) n += snprintf(text + n, sizeof text - (size_t)n, "%s\n", files[i].object);
    list_path(path, sizeof path);
    return save(path, text, (size_t)n);
}
static int read_list(uint64_t key) {
    char path[600], line[100], want[20];
    struct stat s;
    int n = 0;
    list_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    snprintf(want, sizeof want, "%016llx\n", (unsigned long long)key);
    int fine = key && fgets(line, sizeof line, f) && !strcmp(line, want);
    while (fine && n < MOST_FILES && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        snprintf(files[n].object, sizeof files[n].object, "%s", line);
        snprintf(path, sizeof path, "%s/obj/%s", plan->work, line);
        fine = !stat(path, &s) && s.st_size > 0;
        n++;
    }
    fclose(f);
    if (fine) file_count = n;
    return fine && n;
}

static int link_all(void) {
    static char *all[MOST_ARGS + MOST_FILES];
    static char paths[MOST_FILES][640];
    int n = read_lines("link.txt", all, MOST_ARGS);
    if (n < 0) return 0;
    for (int i = 0; i < file_count; i++) {
        snprintf(paths[i], sizeof paths[i], "%s/obj/%s", plan->work, files[i].object);
        all[n++] = paths[i];
    }
    if (!linker_run((const char *const *)all, n, plan->say)) return 0;
    list_path(paths[MOST_FILES - 1], sizeof *paths);
    unlink(paths[MOST_FILES - 1]);
    for (int i = 0; i < file_count; i++) unlink(paths[i]);   /* this build's own objects, not needed any more */
    return 1;
}

static int lift_and_compile(void) {
    char path[4][512], text[96];
    pthread_t thread[MOST_THREADS];
    pthread_attr_t attribute;
    if ((arg_count = read_lines("args.txt", args, MOST_ARGS)) < 1) return 0;
    options_hash = hash(0xcbf29ce484222325ull, "clang 18.1.3, 1", 15);
    for (int i = 0; i < arg_count; i++) options_hash = hash(options_hash, args[i], strlen(args[i]) + 1);
    compiler_begin((const char *const *)args, arg_count, fatal);

    pthread_attr_init(&attribute);
    pthread_attr_setstacksize(&attribute, STACK);
    int started = 0;
    const int wanted = plan->threads < MOST_THREADS ? plan->threads : MOST_THREADS;
    for (; started < wanted; started++) {
        const int error = pthread_create(&thread[started], &attribute, compile, (void *)(intptr_t)started);
        if (error) {
            say("compiler thread %d could not start: %d", started, error);
            break;
        }
    }
    if (!started) return 0;
    plan->step(BUILD_COMPILE, STEP_RUNNING, "");

    const PythonCalls calls = {plan->say, plan->step, put, lifted};
    snprintf(path[0], sizeof path[0], "%s/lifter/python.zip", plan->app);
    snprintf(path[1], sizeof path[1], "%s/lifter", plan->app);
    snprintf(path[2], sizeof path[2], "%s/lifter/src", plan->app);
    snprintf(path[3], sizeof path[3], "%s/port", plan->app);
    const char *const lift_args[] = {path[2], plan->exefs, plan->work, path[3], NULL};
    if (!python_run(path[0], path[1], "build_lift", lift_args, &calls)) fail();
    pthread_mutex_lock(&lock);
    all_there = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    compile((void *)(intptr_t)started);   /* the lifter's thread helps */
    for (int i = 0; i < started; i++) pthread_join(thread[i], NULL);

    BuildProgress p;
    build_progress(&p);
    say("compiled %ld of %ld files (%ld kept), %.0f MB of C, in %.1f s: %.3f MB/s, %ld pauses for memory", p.files_done, p.files, p.files_kept, p.bytes_done / 1e6,
        p.compile_seconds, p.bytes_done / 1e6 / p.compile_seconds, p.pauses);
    if (failed || !file_count) return plan->step(BUILD_COMPILE, STEP_FAILED, "failed"), 0;
    snprintf(text, sizeof text, "%d:%02d", (int)p.compile_seconds / 60, (int)p.compile_seconds % 60);
    plan->step(BUILD_COMPILE, STEP_DONE, text);
    qsort(files, (size_t)file_count, sizeof *files, by_name);   /* the threads must not decide where a function lies */
    return 1;
}

/* Files that a build closed while it wrote them left behind: only our own names. */
static void clean(void) {
    char path[900];
    DIR *d = opendir(plan->work);
    for (struct dirent *e; d && (e = readdir(d));)
        if (!strncmp(e->d_name, "game_code.so.tmp", 16)) snprintf(path, sizeof path, "%s/%s", plan->work, e->d_name), unlink(path);
    if (d) closedir(d);
}

int build_run(const BuildPlan *the_plan) {
    char text[96];
    plan = the_plan;
    mkdir(plan->work, 0777);
    snprintf(text, sizeof text, "%s/obj", plan->work);
    mkdir(text, 0777);
    clean();
    const uint64_t key = build_key();
    say("build %016llx", (unsigned long long)key);
    if (read_list(key)) {
        say("all %d files are compiled already", file_count);
        for (int i = 0; i < BUILD_LINK; i++) plan->step(i, STEP_DONE, "done before");
    } else {
        if (!lift_and_compile()) return 0;
        if (!save_list(key)) say("objects.txt can't be written");
    }
    say("%zu MB given back", fast_heap_release() >> 20);
    plan->step(BUILD_LINK, STEP_RUNNING, "");
    const double from = now();
    const int fine = link_all();
    snprintf(text, sizeof text, fine ? "%.0f s" : "failed", now() - from);
    plan->step(BUILD_LINK, fine ? STEP_DONE : STEP_FAILED, text);
    say("linked in %.1f s: %s", now() - from, fine ? "ok" : "FAILED");
    return fine;
}
