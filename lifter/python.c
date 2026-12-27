/* Python inside a PS5 app. dread-ps5's maker/python.c (GPL-3.0) showed how: Python's library is given as frozen modules, because its own
   finder of files does not work in an app, and an own finder opens the program's files. SPDX-License-Identifier: GPL-3.0-or-later */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "python.h"

PyMODINIT_FUNC PyInit__lift(void);
static const PythonCalls *call;

static PyObject *say(PyObject *self, PyObject *text) {
    (void)self;
    const char *t = PyUnicode_AsUTF8(text);
    if (!t) return NULL;
    call->say(t);
    Py_RETURN_NONE;
}
static PyObject *step(PyObject *self, PyObject *args) {
    (void)self;
    int number, state;
    const char *text;
    if (!PyArg_ParseTuple(args, "iis", &number, &state, &text)) return NULL;
    call->step(number, state, text);
    Py_RETURN_NONE;
}
static PyObject *put(PyObject *self, PyObject *args) {
    (void)self;
    const char *name, *text;
    Py_ssize_t size;
    if (!PyArg_ParseTuple(args, "ss#", &name, &text, &size)) return NULL;
    int fine;
    Py_BEGIN_ALLOW_THREADS fine = call->put(name, text, (size_t)size);
    Py_END_ALLOW_THREADS
    if (!fine) return PyErr_Format(PyExc_RuntimeError, "%s was not taken", name);
    Py_RETURN_NONE;
}
static PyObject *progress(PyObject *self, PyObject *args) {
    (void)self;
    long done, all;
    if (!PyArg_ParseTuple(args, "ll", &done, &all)) return NULL;
    call->progress(done, all);
    Py_RETURN_NONE;
}
static PyMethodDef methods[] = {{"say", say, METH_O, NULL}, {"step", step, METH_VARARGS, NULL}, {"put", put, METH_VARARGS, NULL},
                                {"progress", progress, METH_VARARGS, NULL}, {NULL, NULL, 0, NULL}};
static struct PyModuleDef definition = {PyModuleDef_HEAD_INIT, "app", NULL, -1, methods, NULL, NULL, NULL, NULL};
static PyObject *make_module(void) { return PyModule_Create(&definition); }

/* Gives Python the compiled files in the zip, which are not packed, as frozen modules. Returns how many. */
static int freeze(const char *library) {
    static struct _frozen *table;
    FILE *f = fopen(library, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    rewind(f);
    unsigned char *z = size > 22 ? malloc((size_t)size) : NULL;   /* stays: the modules lie in it */
    const int whole = z && fread(z, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (!whole) return 0;
#define U16(at) ((unsigned)z[at] | (unsigned)z[(at) + 1] << 8)
#define U32(at) ((unsigned long)U16(at) | (unsigned long)U16((at) + 2) << 16)
    const long end = size - 22;   /* the zip has no comment */
    if (U32(end) != 0x06054b50) return 0;
    const unsigned count = U16(end + 10);
    unsigned long at = U32(end + 16);
    int n = 0;
    table = calloc(count + 1, sizeof *table);
    for (unsigned i = 0; table && i < count && U32(at) == 0x02014b50; i++) {
        const unsigned long length = U32(at + 24), local = U32(at + 42);
        const unsigned name = U16(at + 28), packed = U16(at + 10);
        char *t = calloc(1, name + 1);
        if (!t) break;
        memcpy(t, z + at + 46, name);
        at += 46 + name + U16(at + 30) + U16(at + 32);
        if (packed || name < 5 || strcmp(t + name - 4, ".pyc") || length < 17) continue;
        t[name - 4] = 0;
        for (char *p = t; *p; p++)
            if (*p == '/') *p = '.';
        const size_t l = strlen(t);
        const int package = l > 9 && !strcmp(t + l - 9, ".__init__");
        if (package) t[l - 9] = 0;
        if (!strcmp(t, "zipimport") || !strncmp(t, "importlib._bootstrap", 20)) continue;   /* Python has these in itself */
        table[n++] = (struct _frozen){t, z + local + 30 + U16(local + 26) + U16(local + 28) + 16, (int)length - 16, package, NULL};
    }
    PyImport_FrozenModules = table;
    return n;
}

static const char program[] =
    "import app, sys\n"
    "class Out:\n"
    "    def write(self, text):\n"
    "        for line in text.splitlines():\n"
    "            if line.strip(): app.say(line)\n"
    "        return len(text)\n"
    "    def flush(self): pass\n"
    "sys.stdout = sys.stderr = Out()\n"
    "import _frozen_importlib_external as external\n"
    "class Finder:\n"
    "    @staticmethod\n"
    "    def find_spec(name, path=None, target=None):\n"
    "        for folder in sys.path:\n"
    "            file = folder + '/' + name.replace('.', '/') + '.py'\n"
    "            try: open(file, 'rb').close()\n"
    "            except OSError: continue\n"
    "            return external.spec_from_file_location(name, file)\n"
    "sys.meta_path.append(Finder)\n"
    "fine = False\n"
    "try:\n"
    "    import gc; gc.disable()\n"
    "    __import__(sys.argv[0]).main(*sys.argv[1:])\n"
    "    fine = True\n"
    "except BaseException:\n"
    "    import traceback; traceback.print_exc()\n";

int python_run(const char *library, const char *folder, const char *module, const char *const *arguments, const PythonCalls *calls) {
    char *args[16] = {(char *)module};
    int count = 1;
    while (*arguments && count < 16) args[count++] = (char *)*arguments++;
    call = calls;
    const int modules = freeze(library);
    char line[80];
    snprintf(line, sizeof line, "%d modules in Python's library", modules);
    calls->say(line);
    if (!modules) return 0;
    PyPreConfig before;
    PyPreConfig_InitIsolatedConfig(&before);
    before.utf8_mode = 1;
    if (PyStatus_Exception(Py_PreInitialize(&before))) return calls->say("Python did not start (1)"), 0;
    calls->say("Python is being prepared");
    if (PyImport_AppendInittab("app", make_module) || PyImport_AppendInittab("_lift", PyInit__lift)) return calls->say("no memory"), 0;
    PyConfig c;
    PyConfig_InitIsolatedConfig(&c);
    c.use_hash_seed = 1;
    c.site_import = c.write_bytecode = c.install_signal_handlers = c.pathconfig_warnings = c.parse_argv = 0;
    c.module_search_paths_set = 1;
    PyStatus s = PyConfig_SetBytesArgv(&c, count, args);
    wchar_t *path = Py_DecodeLocale(folder, NULL);
    if (!PyStatus_Exception(s) && path) s = PyWideStringList_Append(&c.module_search_paths, path);
    PyMem_RawFree(path);
    if (!PyStatus_Exception(s)) s = PyConfig_SetBytesString(&c, &c.home, folder);
    if (!PyStatus_Exception(s)) s = PyConfig_SetBytesString(&c, &c.program_name, "/app0/python");   /* no such file; without a folder Python asks for the
                                                                          current one, which an app doesn't have, and stops */
    if (!PyStatus_Exception(s)) s = Py_InitializeFromConfig(&c);
    PyConfig_Clear(&c);
    if (PyStatus_Exception(s)) {
        calls->say("Python did not start (2):");
        calls->say(s.func ? s.func : "-");
        calls->say(s.err_msg ? s.err_msg : "-");
        return 0;
    }
    calls->say("Python " PY_VERSION " started");
    int fine = 0;
    if (!PyRun_SimpleString(program)) {
        PyObject *main_module = PyImport_AddModule("__main__"), *value = main_module ? PyObject_GetAttrString(main_module, "fine") : NULL;
        fine = value == Py_True;
        Py_XDECREF(value);
    }
    return fine;   /* Python stays: ending it would only take time */
}
