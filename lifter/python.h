#pragma once
/* Runs main() of a Python module in the app, once. library: the zip that toolchain/python-library.py makes; folder: where the module's
   file is; arguments: main's, ending with NULL. The module can `import app`: app.say(text) calls say, app.step(number, state, text) calls
   step, and so does everything it prints (say). Returns 1 if main() ended without an exception. Needs a thread with a large stack (64 MB). */
typedef struct {
    void (*say)(const char *text);
    void (*step)(int number, int state, const char *text);
} PythonCalls;
int python_run(const char *library, const char *folder, const char *module, const char *const *arguments, const PythonCalls *calls);
