/* The same Python and lifter on a computer: host_test LIBRARY FOLDER MODULE [ARGUMENT]... (see app/NOTES.md) */
#include "python.h"
#include <stdio.h>
static void say(const char *text) { printf("%s\n", text), fflush(stdout); }
static void step(int number, int state, const char *text) { printf("STEP %d %d %s\n", number, state, text), fflush(stdout); }
int main(int count, char **args) {
    static const PythonCalls calls = {.say = say, .step = step};
    if (count < 4) return 2;
    return !python_run(args[1], args[2], args[3], (const char *const *)args + 4, &calls);
}
