/* Can the PS5 link a whole game's code, how long does it take, and is it the file a computer makes? The objects are in /app0/input
   (see test_app.py). SPDX-License-Identifier: GPL-3.0-or-later */
#include "draw.h"
#include "hash_file.h"
#include "linker.h"
#include "screen.h"
#include "ui.h"

#include <ps5platform/heap.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int sceKernelUsleep(unsigned int microseconds);
int sceKernelDebugOutText(int channel, const char *text);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t *physical, size_t *size);

#define GB 1073741824.0
#define OUT "/data/ps5-clang/game_code.so"

static FILE *log_file;
static Ui ui = {.title = "Linker test", .subtitle = "Putting the game's compiled code together on this console. Nothing on it is changed."};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static double start;
static size_t most;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static size_t mapped(void) { /* direct memory in use, about: all but the largest free piece */
    int64_t at = 0;
    size_t largest = 0;
    const size_t total = sceKernelGetDirectMemorySize();
    return sceKernelAvailableDirectMemorySize(0, (int64_t)total, 0x10000, &at, &largest) ? 0 : total - largest;
}
static void say(const char *text) {
    char line[940];
    snprintf(line, sizeof line, "[linker] %6.1f %.900s\n", now() - start, text);
    sceKernelDebugOutText(0, line);
    if (!log_file) return;
    fputs(line + 9, log_file);
    fflush(log_file);
}
__attribute__((format(printf, 1, 2))) static void sayf(const char *format, ...) {
    char text[400];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    say(text);
}
static void step(int i, int state, const char *result) {
    pthread_mutex_lock(&lock);
    ui.steps[i].state = state;
    snprintf(ui.steps[i].result, sizeof ui.steps[i].result, "%s", result);
    if (state != STEP_RUNNING) ui.share = (i + 1.0) / ui.step_count;
    snprintf(ui.status, sizeof ui.status, "%s", ui.steps[i].name);
    pthread_mutex_unlock(&lock);
}

static const struct { const char *name, *threads; } rounds[] = {{"Link with 12 threads", "--threads=12"}, {"Link with 1 thread", "--threads=1"}};
enum { ROUNDS = 2 };

static void *work(void *unused) {
    (void)unused;
    static char *args[512];
    char line[1024], text[96];
    int count = 1, fine = 1;   /* args[0] is the threads */
    unsigned long long want = 0, want_size = 0;
    FILE *f = fopen("/app0/input/args.txt", "r");
    while (f && count < 512 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        args[count++] = strdup(line);
    }
    if (f) fclose(f);
    f = fopen("/app0/input/expected.txt", "r");
    if (!f || fscanf(f, "%llx %llu", &want, &want_size) != 2) say("no expected.txt");
    if (f) fclose(f);
    sayf("%d arguments", count - 1);
    for (int i = 0; i < ROUNDS && fine; i++) {
        step(i * 2, STEP_RUNNING, "");
        args[0] = (char *)rounds[i].threads;
        ps5_heap_trim();
        most = mapped();
        sayf("%s, memory before %.2f GB", rounds[i].name, most / GB);
        double from = now();
        fine = linker_run((const char *const *)args, count, say);
        double seconds = now() - from;
        sayf("%s: %.1f s, most memory %.2f GB, %s", rounds[i].name, seconds, most / GB, fine ? "ok" : "FAILED");
        snprintf(text, sizeof text, fine ? "%.0f s   |   %.1f GB" : "failed", seconds, most / GB);
        step(i * 2, fine ? STEP_DONE : STEP_FAILED, text);
        if (!fine) break;
        step(i * 2 + 1, STEP_RUNNING, "");
        uint64_t size;
        const uint64_t h = hash_file(OUT, &size);
        fine = h == want && size == want_size;
        sayf("game_code.so: %016llx, %llu bytes, %s", (unsigned long long)h, (unsigned long long)size, fine ? "the computer's" : "NOT the computer's");
        step(i * 2 + 1, fine ? STEP_DONE : STEP_FAILED, fine ? "the same" : "different");
        if (fine) unlink(OUT);   /* only this app's own file; a different one stays, to look at */
    }
    pthread_mutex_lock(&lock);
    ui.failed = !fine;
    ui.finished = 1;
    ui.share = 1;
    snprintf(ui.status, sizeof ui.status, "%s", fine ? "Finished. Close the app with the PS button." : "Something failed. The log has the reason.");
    pthread_mutex_unlock(&lock);
    say(fine ? "the test is finished" : "the test FAILED");
    return NULL;
}

int main(void) {
    const char *failed_call = "";
    start = now();
    mkdir("/data/ps5-clang", 0777);
    log_file = fopen("/data/ps5-clang/link.txt", "w");
    if (!freopen("/data/ps5-clang/link-errors.txt", "w", stderr)) say("no link-errors.txt");
    for (int i = 0; i < ROUNDS; i++) {
        snprintf(ui.steps[ui.step_count++].name, sizeof ui.steps[0].name, "%s", rounds[i].name);
        snprintf(ui.steps[ui.step_count++].name, sizeof ui.steps[0].name, "Compare with the computer's");
    }
    const int font = draw_begin("/app0/font.raw"), error = screen_open(&failed_call);
    sayf("linker test 1; log %s; font %d; screen %s %#x", log_file ? "open" : "NOT open", font, failed_call, (unsigned)error);

    pthread_t worker;
    pthread_attr_t attribute;
    pthread_attr_init(&attribute);
    pthread_attr_setstacksize(&attribute, 64 << 20);
    if (pthread_create(&worker, &attribute, work, NULL)) say("the worker could not start");
    /* Do not exit on our own: close with the PS button > Close Game. */
    for (int frame = 0;; frame++) {
        const size_t used = mapped();
        if (used > most) most = used;
        if (frame % 5 == 0 && !error) {
            pthread_mutex_lock(&lock);
            if (!ui.finished) ui.seconds = (int)(now() - start);
            snprintf(ui.memory, sizeof ui.memory, "Memory %.1f GB", used / GB);
            const Ui copy = ui;
            pthread_mutex_unlock(&lock);
            ui_draw(&copy, frame / 5);
            screen_show(draw_pixels());
        }
        sceKernelUsleep(100 * 1000);
    }
}
