/* How long does the PS5 need to turn a game's program into C, and is it the same C as a computer's? Runs lift_test.py and shows and
   logs what it says. SPDX-License-Identifier: GPL-3.0-or-later */
#include "draw.h"
#include "python.h"
#include "screen.h"
#include "ui.h"

#include <ps5platform/heap.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

int sceKernelUsleep(unsigned int microseconds);
int sceKernelDebugOutText(int channel, const char *text);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t *physical, size_t *size);

#define GB 1073741824.0
#define WORK "/data/ps5-clang/lift"
enum { FILES = 58 /* about, for the progress only */ };

static FILE *log_file;
static Ui ui = {.title = "Lifter test", .subtitle = "Turning the game's program into C on this console. Nothing on it is changed."};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static double start, step_start;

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
    snprintf(line, sizeof line, "[lifter] %6.1f %.900s\n", now() - start, text);
    sceKernelDebugOutText(0, line);
    if (!log_file) return;
    fputs(line + 9, log_file);
    fflush(log_file);
}
static void step(int number, int state, const char *text) {
    if (number < 0 || number >= ui.step_count) return;
    pthread_mutex_lock(&lock);
    ui.steps[number].state = state;
    snprintf(ui.steps[number].result, sizeof ui.steps[number].result, "%s", text);
    if (state == STEP_RUNNING) step_start = now();
    if (state == STEP_DONE) ui.share = (number + 1.0) / ui.step_count;
    pthread_mutex_unlock(&lock);
}

static void *work(void *unused) {
    (void)unused;
    if (!freopen("/data/ps5-clang/python.txt", "w", stderr)) say("no python.txt");   /* where Python writes if it stops */
    static const PythonCalls calls = {.say = say, .step = step};
    static const char *const arguments[] = {"/app0/lifter/src", "/app0/input/exefs", WORK, "/app0/input/expected.txt", NULL};
    const int fine = python_run("/app0/lifter/python.zip", "/app0/lifter", "lift_test", arguments, &calls);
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
    static const char *const names[] = {"Read the game's program", "Find its functions", "Write them as C", "Edit the C", "Compare with the computer's"};
    const char *failed_call = "";
    char text[160];
    start = step_start = now();
    mkdir("/data/ps5-clang", 0777);
    mkdir(WORK, 0777);
    log_file = fopen("/data/ps5-clang/lift.txt", "w");
    for (int i = 0; i < 5; i++) snprintf(ui.steps[ui.step_count++].name, sizeof ui.steps[0].name, "%s", names[i]);
    const int font = draw_begin("/app0/font.raw"), error = screen_open(&failed_call);
    snprintf(text, sizeof text, "lifter test 3; log %s; font %d; screen %s %#x", log_file ? "open" : "NOT open", font, failed_call, (unsigned)error);
    say(text);

    pthread_t worker;
    pthread_attr_t attribute;
    pthread_attr_init(&attribute);
    pthread_attr_setstacksize(&attribute, 64 << 20);
    const int failed = pthread_create(&worker, &attribute, work, NULL);
    if (failed) say("the worker could not start");
    size_t most = 0;
    int files = 0;
    /* Do not exit on our own: close with the PS button > Close Game. */
    for (int frame = 0;; frame++) {
        const size_t used = mapped();
        if (used > most) most = used;
        pthread_mutex_lock(&lock);
        if (!ui.finished) {
            ui.seconds = (int)(now() - start);
            if (ui.steps[2].state == STEP_RUNNING) {
                struct stat s;
                snprintf(text, sizeof text, WORK "/sa/gen/code_%03d.c", files);
                if (!stat(text, &s)) files++;
                snprintf(ui.status, sizeof ui.status, "%d of about %d files", files, FILES);
            } else
                snprintf(ui.status, sizeof ui.status, "Working, %d s in this step", (int)(now() - step_start));
        }
        snprintf(ui.memory, sizeof ui.memory, "Memory %.1f GB", used / GB);
        const Ui copy = ui;
        pthread_mutex_unlock(&lock);
        if (frame % 60 == 59 && !copy.finished) {
            snprintf(text, sizeof text, "memory now %.2f GB, most %.2f GB", used / GB, most / GB);
            say(text);
        }
        if (!error) {
            ui_draw(&copy, frame);
            screen_show(draw_pixels());
        }
        sceKernelUsleep(500 * 1000);
    }
}
