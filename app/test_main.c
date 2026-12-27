/* How long does the PS5 need to compile a game's code, and how much memory? Compiles parts of one large file, alone and
   at once, and shows and logs the results. The files are in /app0/input (made by inputs.py). */
#include "compiler.h"
#include "draw.h"
#include "fast_heap.h"
#include "screen.h"
#include "ui.h"

#include <ps5platform/heap.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int sceKernelUsleep(unsigned int microseconds);
int sceKernelDebugOutText(int channel, const char *text);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t *physical, size_t *size);
int scePthreadGetaffinity(void *thread, uint64_t *mask);
void *scePthreadSelf(void);

#define GB 1073741824.0
enum { MOST = 13, STACK = 16 << 20 /* ps5-kit has 512 MB for all stacks */ };

static FILE *log_file;
static char folder[64];
static char *args[256];
static int arg_count;
static Ui ui = {.title = "Compiler test", .subtitle = "Clang 18 is running on this console. Nothing on it is changed."};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

__attribute__((format(printf, 1, 2))) static void say(const char *format, ...) {
    char line[900], out[940];
    va_list list;
    va_start(list, format);
    vsnprintf(line, sizeof line, format, list);
    va_end(list);
    snprintf(out, sizeof out, "[ps5-clang] %s\n", line);
    sceKernelDebugOutText(0, out);
    if (log_file) {
        fputs(out + 12, log_file);
        fflush(log_file);
    }
}
static void fatal(const char *why) { say("LLVM GAVE UP: %s", why); }

/* Parts of one large generated file, /app0/input/p0.c and on. */
enum { MOST_PARTS = 32 };
static int part_count;
static uint64_t part_hash[MOST_PARTS];
static size_t part_bytes[MOST_PARTS];

typedef struct {
    int first, count;    /* the work is parts first to part_count, count of them, over and over */
    int fast;            /* use fast_heap */
    const char *save;    /* the name for the object of the first */
    atomic_int next, done, failed, threads;
    pthread_mutex_t lock;
    double cpu;
} Round;
typedef struct { Round *round; int index; } Worker;

/* Direct memory in use, about: all but the largest free piece. Do not use ps5_heap_stats while the compiler works: it locks the heap
   and visits every block in it, and asking often made the first test 30 times slower. */
static size_t mapped(void) {
    int64_t at = 0;
    size_t largest = 0;
    const size_t total = sceKernelGetDirectMemorySize();
    return sceKernelAvailableDirectMemorySize(0, (int64_t)total, 0x10000, &at, &largest) ? 0 : total - largest;
}

static uint64_t sum(const char *data, size_t size) { /* FNV-1a */
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < size; i++) h = (h ^ (uint8_t)data[i]) * 0x100000001b3ull;
    return h;
}

static void step(int i, int state, const char *result) {
    pthread_mutex_lock(&lock);
    ui.steps[i].state = state;
    snprintf(ui.steps[i].result, sizeof ui.steps[i].result, "%s", result);
    pthread_mutex_unlock(&lock);
}
static void status(const char *text) {
    pthread_mutex_lock(&lock);
    snprintf(ui.status, sizeof ui.status, "%s", text);
    pthread_mutex_unlock(&lock);
}

static void save_object(const char *name, const char *object, size_t size) {
    char path[128];
    if (!folder[0]) return;
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "wb");
    const int wrote = f && fwrite(object, 1, size, f) == size;
    if (f && fclose(f)) say("closing %s failed", path);
    say("%s: %zu bytes, %s", path, size, wrote ? "written" : "NOT written");
}

static void *compile(void *at) {
    const Worker *me = at;
    Round *r = me->round;
    if (r->fast) fast_heap_enter(me->index);
    for (int n; !atomic_load(&r->failed) && (n = atomic_fetch_add(&r->next, 1)) < r->count;) {
        const int part = (r->first + n) % part_count;
        char source[64], why[600], *object = NULL;
        size_t size = 0;
        snprintf(source, sizeof source, "/app0/input/p%d.c", part);
        if (!compiler_run((const char *const *)args, arg_count, source, NULL, 0, &object, &size, why, sizeof why)) {
            say("%s failed: %s", source, why);
            atomic_store(&r->failed, 1);
            break;
        }
        const uint64_t h = sum(object, size);
        pthread_mutex_lock(&r->lock);
        if (!part_hash[part]) part_hash[part] = h;
        const int same = part_hash[part] == h;
        pthread_mutex_unlock(&r->lock);
        if (!same) {
            say("%s became another object: %016llx, not %016llx", source, (unsigned long long)h, (unsigned long long)part_hash[part]);
            atomic_store(&r->failed, 1);
        }
        if (r->save && !n) save_object(r->save, object, size);
        compiler_free(object);
        atomic_fetch_add(&r->done, 1);
    }
    struct timespec t;
    if (!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t)) {
        pthread_mutex_lock(&r->lock);
        r->cpu += t.tv_sec + t.tv_nsec / 1e9;
        pthread_mutex_unlock(&r->lock);
    }
    if (r->fast) fast_heap_leave();
    atomic_fetch_sub(&r->threads, 1);
    return NULL;
}

/* Compiles count parts on threads. Returns the seconds, or 0 if one failed; *peak is the most memory in use, *mb the C compiled. */
static double compile_round(int threads, int first, int count, int fast, const char *save, size_t *peak, double *mb) {
    static Worker workers[MOST];
    static Round r;
    memset(&r, 0, sizeof r);
    pthread_mutex_init(&r.lock, NULL);
    r.first = first, r.count = count, r.fast = fast, r.save = save;
    pthread_t thread[MOST];
    pthread_attr_t attribute;
    pthread_attr_init(&attribute);
    pthread_attr_setstacksize(&attribute, STACK);
    ps5_heap_trim();
    *peak = mapped();
    *mb = 0;
    for (int i = 0; i < count; i++) *mb += part_bytes[(first + i) % part_count] / 1e6;
    const double start = now();
    int started = 0;
    for (; started < threads; started++) {
        workers[started] = (Worker){&r, started};
        atomic_fetch_add(&r.threads, 1);
        const int error = pthread_create(&thread[started], &attribute, compile, &workers[started]);
        if (!error) continue;
        atomic_fetch_sub(&r.threads, 1);
        say("thread %d could not start: %d", started, error);
        atomic_store(&r.failed, 1);
        break;
    }
    while (atomic_load(&r.threads)) {
        const size_t m = mapped();
        if (m > *peak) *peak = m;
        char text[96];
        snprintf(text, sizeof text, "Compiled %d of %d parts", atomic_load(&r.done), count);
        status(text);
        sceKernelUsleep(50 * 1000);
    }
    const double seconds = now() - start;
    for (int i = 0; i < started; i++) pthread_join(thread[i], NULL);
    struct ps5_heap_stats s;
    ps5_heap_stats(&s);
    say("%d threads, %s heap, %d parts, %.1f MB: %.1f s (%.1f s of work), %.3f MB/s, most memory %.2f GB, now %.2f GB, libc fallbacks %llu, %s",
        threads, fast ? "fast" : "kit's", count, *mb, seconds, r.cpu, *mb / seconds, *peak / GB, s.mapped_bytes / GB, s.libc_fallbacks,
        atomic_load(&r.failed) ? "FAILED" : "ok");
    return atomic_load(&r.failed) ? 0 : seconds;
}

/* The allocator comes in pairs. All of the game's code is GAME_MB: that gives the time a whole game would take. */
#define GAME_MB 1476.0
static const struct { const char *name; int threads, count, fast; } rounds[] = {
    {"One part, ps5-kit's memory", 1, 1, 0}, {"One part, fast memory", 1, 1, 1},   {"12 at once, ps5-kit's memory", 12, 24, 0},
    {"12 at once, fast memory", 12, 24, 1},  {"8 at once, fast memory", 8, 24, 1}, {"13 at once, fast memory", 13, 26, 1},
};
enum { ROUNDS = sizeof rounds / sizeof *rounds };

static void *work(void *unused) {
    (void)unused;
    char text[96];
    size_t peak = 0;
    double mb = 0;
    int failed = 0;
    status("Starting the compiler");
    compiler_begin((const char *const *)args, arg_count, fatal);
    say("the compiler started");
    for (int i = 0; i < ROUNDS && !failed; i++) {
        step(i, STEP_RUNNING, "");
        const double seconds = compile_round(rounds[i].threads, 3, rounds[i].count, rounds[i].fast, i ? NULL : "p3.o", &peak, &mb);
        if (!seconds) snprintf(text, sizeof text, "failed");
        else if (rounds[i].threads == 1) snprintf(text, sizeof text, "%.1f s   |   %.1f GB", seconds, peak / GB);
        else snprintf(text, sizeof text, "%.0f s   |   %.1f GB   |   whole game %.0f min", seconds, peak / GB, GAME_MB / mb * seconds / 60);
        step(i, seconds ? STEP_DONE : STEP_FAILED, text);
        failed = !seconds;
        pthread_mutex_lock(&lock);
        ui.share = (i + 1.0) / ROUNDS;
        pthread_mutex_unlock(&lock);
    }
    pthread_mutex_lock(&lock);
    ui.failed = failed;
    ui.finished = 1;
    ui.share = 1;
    snprintf(ui.status, sizeof ui.status, "%s", failed ? "Something failed. The log has the reason." : "Finished. Close the app with the PS button.");
    pthread_mutex_unlock(&lock);
    say("%s", failed ? "the test FAILED" : "the test is finished");
    return NULL;
}

static void open_log(void) {
    static const char *const folders[] = {"/data/ps5-clang", "/download0"};
    for (int i = 0; i < 2 && !log_file; i++) {
        char path[128];
        mkdir(folders[i], 0777);
        snprintf(path, sizeof path, "%s/log.txt", folders[i]);
        log_file = fopen(path, "w");
        if (log_file) snprintf(folder, sizeof folder, "%s", folders[i]);
    }
}

static int read_args(void) {
    static char line[1024];
    FILE *f = fopen("/app0/input/args.txt", "r");
    while (f && arg_count < 256 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        args[arg_count++] = strdup(line);
    }
    if (f) fclose(f);
    return arg_count;
}

int main(void) {
    const char *step_name = "";
    uint64_t cores = 0;
    open_log();
    scePthreadGetaffinity(scePthreadSelf(), &cores);
    say("test 4; log in %s; %d options; cores %#llx; direct memory %.2f GB", folder[0] ? folder : "klog only", read_args(),
        (unsigned long long)cores, sceKernelGetDirectMemorySize() / GB);

    for (struct stat t; part_count < MOST_PARTS; part_count++) {
        char path[64];
        snprintf(path, sizeof path, "/app0/input/p%d.c", part_count);
        if (stat(path, &t)) break;
        part_bytes[part_count] = (size_t)t.st_size;
    }
    say("%d parts", part_count);
    for (int i = 0; i < ROUNDS; i++) snprintf(ui.steps[ui.step_count++].name, sizeof ui.steps[0].name, "%s", rounds[i].name);

    const int font = draw_begin("/app0/font.raw"), error = screen_open(&step_name);
    if (!font || error) say("no picture: font %d, %s %#x", font, step_name, (unsigned)error);

    pthread_t worker;
    const double start = now();
    const int failed = pthread_create(&worker, NULL, work, NULL);
    if (failed) say("the worker could not start: %d", failed);
    /* Do not exit on our own: close with the PS button > Close Game. */
    for (int frame = 0;; frame++) {
        const size_t used = mapped();
        pthread_mutex_lock(&lock);
        if (!ui.finished) ui.seconds = (int)(now() - start);
        snprintf(ui.memory, sizeof ui.memory, "Memory %.1f GB", used / GB);
        const Ui copy = ui;
        pthread_mutex_unlock(&lock);
        if (!error) {
            ui_draw(&copy, frame);
            screen_show(draw_pixels());
        }
        sceKernelUsleep(500 * 1000);
    }
}
