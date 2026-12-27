#pragma once
#include <stddef.h>
/* Runs main() of a Python module in the app, once. library: the zip that toolchain/python-library.py makes; folder: where the module's
   file is; arguments: main's, ending with NULL. The module can `import app`: app.say(text) calls say, app.step(number, state, text) calls
   step, app.put(name, text) hands over a file and stops the module if put returns 0, app.progress(done, all) calls progress. What the
   module prints goes to say. Returns 1 if main() ended without an exception. Needs a thread with a large stack (64 MB). */
typedef struct {
    void (*say)(const char *text);
    void (*step)(int number, int state, const char *text);
    int (*put)(const char *name, const char *text, size_t size);   /* these two may be NULL if the module doesn't use them */
    void (*progress)(long done, long all);
} PythonCalls;
int python_run(const char *library, const char *folder, const char *module, const char *const *arguments, const PythonCalls *calls);
