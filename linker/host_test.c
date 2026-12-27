/* On a computer: host_test sum FILE | host_test link ARGS (one argument per line; the last is the output's name after -o) */
#include "hash_file.h"
#include "linker.h"
#include <string.h>

static void say(const char *text) { fputs(text, stderr); }
int main(int n, char **v) {
    if (n != 3) return 2;
    if (!strcmp(v[1], "sum")) {
        uint64_t size;
        const uint64_t h = hash_file(v[2], &size);
        return printf("%016llx %llu\n", (unsigned long long)h, (unsigned long long)size), !h;
    }
    static char *args[512];
    static char line[1024];
    int count = 0;
    FILE *f = fopen(v[2], "r");
    while (f && count < 512 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        args[count++] = strdup(line);
    }
    /* twice: LLD has to leave nothing behind */
    return !linker_run((const char *const *)args, count, say) || !linker_run((const char *const *)args, count, say);
}
