/* The compiler part on a computer, with its own LLVM 18: host_test ARGS SOURCE OBJECT THREADS. Every thread's object has to be the same. */
#include "compiler.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *args[256];
static int count, bad;
static const char *source;
static struct { char *data; size_t size; } made[16];

static void fatal(const char *why) { fprintf(stderr, "LLVM gave up: %s\n", why); }
static void *work(void *at) {
    const long i = (long)at;
    char why[4096];
    if (!compiler_run((const char *const *)args, count, source, NULL, 0, &made[i].data, &made[i].size, why, sizeof why)) {
        fprintf(stderr, "%s\n", why);
        bad = 1;
    }
    return NULL;
}

int main(int n, char **v) {
    if (n != 5) return 2;
    FILE *f = fopen(v[1], "r");
    static char line[1024];
    while (f && count < 256 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        args[count++] = strdup(line);
    }
    source = v[2];
    compiler_begin((const char *const *)args, count, fatal);
    const int threads = atoi(v[4]);
    pthread_t thread[16];
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64 << 20);
    for (long i = 0; i < threads; i++) pthread_create(&thread[i], &a, work, (void *)i);
    for (int i = 0; i < threads; i++) pthread_join(thread[i], NULL);
    if (bad) return 1;
    for (int i = 1; i < threads; i++)
        if (made[i].size != made[0].size || memcmp(made[i].data, made[0].data, made[0].size)) return fprintf(stderr, "thread %d differs\n", i), 1;
    f = fopen(v[3], "wb");
    return !f || fwrite(made[0].data, 1, made[0].size, f) != made[0].size || fclose(f);
}
