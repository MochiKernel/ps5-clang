/* The whole build on a computer: host_main APP EXEFS WORK THREADS (APP as port.py makes it). SPDX-License-Identifier: GPL-3.0-or-later */
#include "build.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static time_t start;
static int fine, finished;
static void say(const char *text) { printf("%5ld %s\n", (long)(time(NULL) - start), text), fflush(stdout); }
static void step(int number, int state, const char *text) { printf("%5ld STEP %d %d %s\n", (long)(time(NULL) - start), number, state, text), fflush(stdout); }
static void *work(void *plan) { return fine = build_run(plan), finished = 1, NULL; }

int main(int count, char **v) {
    if (count != 5) return 2;
    BuildPlan plan = {v[1], v[2], v[3], atoi(v[4]), say, step, NULL};
    pthread_t thread;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64 << 20);
    start = time(NULL);
    pthread_create(&thread, &a, work, &plan);
    for (int i = 1; !finished; i++) {
        sleep(1);
        BuildProgress p;
        build_progress(&p);
        if (i % 20 == 0)
            printf("%5ld functions %ld of %ld, files %ld of %ld, C %.0f of %.0f MB\n", (long)(time(NULL) - start), p.functions, p.functions_all, p.files_done,
                   p.files, p.bytes_done / 1e6, p.bytes / 1e6), fflush(stdout);
    }
    pthread_join(thread, NULL);
    return !fine;
}
