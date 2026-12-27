/* Builds a game's code out of its program on this console and measures it: lift, compile and link at the same time (see build.h).
   The game's program is in /app0/input (see test_app.py). SPDX-License-Identifier: GPL-3.0-or-later */
#include "build.h"
#include "draw.h"
#include "hash_file.h"
#include "screen.h"
#include "ui.h"

#include <ps5platform/heap.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

int sceKernelUsleep(unsigned int microseconds);
int sceKernelDebugOutText(int channel, const char *text);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t *physical, size_t *size);

#define GB 1073741824.0
#define WORK "/data/ps5-clang/build"
enum { THREADS = 12 };

static FILE *log_file;
static Ui ui = {.title = "Build test", .subtitle = "Building the game's code on this console. The game itself is not changed."};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, log_lock = PTHREAD_MUTEX_INITIALIZER;
static double start;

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
static size_t spare(void) { return sceKernelGetDirectMemorySize() - mapped(); }
static void say(const char *text) {
    char line[940];
    snprintf(line, sizeof line, "[build] %6.1f %.900s\n", now() - start, text);
    sceKernelDebugOutText(0, line);
    if (!log_file) return;
    pthread_mutex_lock(&log_lock);
    fputs(line + 8, log_file);
    fflush(log_file);
    pthread_mutex_unlock(&log_lock);
}
__attribute__((format(printf, 1, 2))) static void sayf(const char *format, ...) {
    char text[400];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    say(text);
}
static void step(int number, int state, const char *text) {
    if (number < 0 || number >= ui.step_count) return;
    pthread_mutex_lock(&lock);
    ui.steps[number].state = state;
    snprintf(ui.steps[number].result, sizeof ui.steps[number].result, "%s", text);
    pthread_mutex_unlock(&lock);
}

static void *work(void *unused) {
    (void)unused;
    static const BuildPlan plan = {"/app0", "/app0/input/exefs", WORK, THREADS, say, step, spare};
    int fine = build_run(&plan);
    sayf("the build took %.1f s", now() - start);
    if (fine) {
        unsigned long long want = 0, want_size = 0;
        uint64_t size;
        step(BUILD_STEPS, STEP_RUNNING, "");
        FILE *f = fopen("/app0/input/expected.txt", "r");
        if (!f || fscanf(f, "%llx %llu", &want, &want_size) != 2) say("no expected.txt");
        if (f) fclose(f);
        const uint64_t h = hash_file(WORK "/game_code.so", &size);
        fine = h == want && size == want_size;
        sayf("game_code.so: %016llx, %llu bytes, %s", (unsigned long long)h, (unsigned long long)size, fine ? "the computer's" : "NOT the computer's");
        step(BUILD_STEPS, fine ? STEP_DONE : STEP_FAILED, fine ? "the same" : "different");
    }
    pthread_mutex_lock(&lock);
    ui.failed = !fine;
    ui.finished = 1;
    if (fine) ui.share = 1;
    snprintf(ui.status, sizeof ui.status, "%s", fine ? "Finished. Close the app with the PS button." : "Something failed. The log has the reason.");
    pthread_mutex_unlock(&lock);
    say(fine ? "the test is finished" : "the test FAILED");
    return NULL;
}

/* With lock. How far it is, from the C that is compiled: that takes nearly all the time. */
static void show_progress(const BuildProgress *p) {
    const double all = p->functions && p->functions_all ? (double)p->bytes * p->functions_all / p->functions : 0;   /* a guess until all is written */
    const double share = all ? p->bytes_done / all : 0;
    if (share > 0 && 0.02 + 0.96 * share > ui.share) ui.share = 0.02 + 0.96 * share;
    if (ui.steps[BUILD_TRANSLATE].state == STEP_RUNNING && p->functions_all)
        snprintf(ui.steps[BUILD_TRANSLATE].result, sizeof ui.steps[0].result, "%ld of %ld functions", p->functions, p->functions_all);
    if (ui.steps[BUILD_COMPILE].state == STEP_RUNNING && all)
        snprintf(ui.steps[BUILD_COMPILE].result, sizeof ui.steps[0].result, "%.0f of %s%.0f MB", p->bytes_done / 1e6, p->functions < p->functions_all ? "about " : "",
                 all / 1e6);
    const double seconds = share > 0.03 ? p->compile_seconds * (1 - share) / share : 0;
    if (ui.steps[BUILD_LINK].state != STEP_WAITING) snprintf(ui.status, sizeof ui.status, "Almost done");
    else if (seconds > 60) snprintf(ui.status, sizeof ui.status, "About %.0f minutes left", seconds / 60 + 0.5);
    else snprintf(ui.status, sizeof ui.status, "%s", seconds ? "Less than a minute left" : "Working. If you close the app, the next start goes on from there.");
}

int main(void) {
    static const char *const names[] = {"Read the game's program", "Find its functions", "Write them as C", "Compile the C", "Link the game's code", "Compare with the computer's"};
    const char *failed_call = "";
    size_t most = 0;
    start = now();
    mkdir("/data/ps5-clang", 0777);
    log_file = fopen("/data/ps5-clang/build.txt", "w");
    if (!freopen("/data/ps5-clang/build-errors.txt", "w", stderr)) say("no build-errors.txt");
    for (int i = 0; i <= BUILD_STEPS; i++) snprintf(ui.steps[ui.step_count++].name, sizeof ui.steps[0].name, "%s", names[i]);
    const int font = draw_begin("/app0/font.raw"), error = screen_open(&failed_call);
    sayf("build test 3; log %s; font %d; screen %s %#x", log_file ? "open" : "NOT open", font, failed_call, (unsigned)error);

    pthread_t worker;
    pthread_attr_t attribute;
    pthread_attr_init(&attribute);
    pthread_attr_setstacksize(&attribute, 64 << 20);
    if (pthread_create(&worker, &attribute, work, NULL)) say("the worker could not start");
    /* Do not exit on our own: close with the PS button > Close Game. */
    for (int frame = 0;; frame++) {
        const size_t used = mapped();
        if (used > most) most = used;
        BuildProgress p;
        build_progress(&p);
        pthread_mutex_lock(&lock);
        if (!ui.finished) {
            ui.seconds = (int)(now() - start);
            show_progress(&p);
        }
        snprintf(ui.memory, sizeof ui.memory, "Memory %.1f GB", used / GB);
        const Ui copy = ui;
        pthread_mutex_unlock(&lock);
        if (frame % 60 == 59 && !copy.finished)
            sayf("functions %ld of %ld, files %ld of %ld, C %.0f of %.0f MB, compiling for %.0f s, %ld pauses, memory now %.2f GB, most %.2f GB", p.functions, p.functions_all,
                 p.files_done, p.files, p.bytes_done / 1e6, p.bytes / 1e6, p.compile_seconds, p.pauses, used / GB, most / GB);
        if (!error) {
            ui_draw(&copy, frame);
            screen_show(draw_pixels());
        }
        sceKernelUsleep(500 * 1000);
    }
}
