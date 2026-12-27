/* What ps5-kit's lifter takes from outside Python's own library, as one built-in module: LZ4 blocks (it uses the package lz4), the
   search for code addresses (numpy) and the instruction translator a64emit (a shared library through ctypes). An app can load none of
   those. Its fourth package, capstone, only makes a report. Built with ps5-kit's suyu/arm64_to_c.h (GPL-2.0-or-later) as TRANSLATOR.
   SPDX-License-Identifier: GPL-3.0-or-later */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include TRANSLATOR

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

using namespace suyu::recomp;

/* decompress(data, size) -> bytes: one LZ4 block. Every length is checked. */
static PyObject *decompress(PyObject *, PyObject *args) {
    const unsigned char *in;
    Py_ssize_t in_size, size;
    if (!PyArg_ParseTuple(args, "y#n", &in, &in_size, &size)) return nullptr;
    if (size < 0) return PyErr_Format(PyExc_ValueError, "negative size");
    PyObject *result = PyBytes_FromStringAndSize(nullptr, size);
    if (!result) return nullptr;
    unsigned char *const start = (unsigned char *)PyBytes_AS_STRING(result), *out = start, *const out_end = start + size;
    const unsigned char *const end = in + in_size;
    const auto length = [&](size_t n, bool &ok) {
        if (n == 15)
            for (unsigned char b = 255; b == 255; n += b) {
                if (in == end) return ok = false, n;
                b = *in++;
            }
        return n;
    };
    bool ok = true;
    while (ok && in < end) {
        const unsigned token = *in++;
        size_t n = length(token >> 4, ok);
        if (!ok || n > (size_t)(end - in) || n > (size_t)(out_end - out)) { ok = false; break; }
        memcpy(out, in, n);
        in += n, out += n;
        if (in == end) break;   /* the last piece has no match */
        if (end - in < 2) { ok = false; break; }
        const size_t back = in[0] | in[1] << 8;
        in += 2;
        n = length(token & 15, ok) + 4;
        if (!ok || !back || back > (size_t)(out - start) || n > (size_t)(out_end - out)) { ok = false; break; }
        for (const unsigned char *from = out - back; n--;) *out++ = *from++;   /* may overlap: byte by byte */
    }
    if (ok && out == out_end) return result;
    Py_DECREF(result);
    return PyErr_Format(PyExc_ValueError, "not an LZ4 block of %zd bytes", size);
}

static bool pairs(PyObject *list, std::vector<std::pair<uint64_t, uint64_t>> &out) {
    PyObject *fast = PySequence_Fast(list, "a list of pairs is needed");
    if (!fast) return false;
    const Py_ssize_t n = PySequence_Fast_GET_SIZE(fast);
    out.reserve((size_t)n);
    for (Py_ssize_t i = 0; i < n; i++) {
        PyObject *pair = PySequence_Fast_GET_ITEM(fast, i);
        if (!PyTuple_Check(pair) || PyTuple_GET_SIZE(pair) != 2) {
            PyErr_SetString(PyExc_TypeError, "a pair is needed");
            break;
        }
        const uint64_t a = PyLong_AsUnsignedLongLongMask(PyTuple_GET_ITEM(pair, 0)), b = PyLong_AsUnsignedLongLongMask(PyTuple_GET_ITEM(pair, 1));
        if (PyErr_Occurred()) break;
        out.emplace_back(a, b);
    }
    Py_DECREF(fast);
    return !PyErr_Occurred();
}

/* translate([(pc, word), ...]) -> ([C text, ...], [flags, ...]): as a64emit.py's. Flags: 1 not handled, 2 ends the block. */
static PyObject *translate(PyObject *, PyObject *items) {
    std::vector<std::pair<uint64_t, uint64_t>> all;
    if (!pairs(items, all)) return nullptr;
    PyObject *texts = PyList_New((Py_ssize_t)all.size()), *flags = PyList_New((Py_ssize_t)all.size());
    std::string s;
    for (size_t i = 0; texts && flags && i < all.size(); i++) {
        bool unhandled = false;
        s.clear();
        const bool open = Translate((uint32_t)all[i].second, all[i].first, s, &unhandled);
        PyObject *text = PyUnicode_DecodeLatin1(s.data(), (Py_ssize_t)s.size(), nullptr), *flag = PyLong_FromLong((unhandled ? 1 : 0) | (open ? 0 : 2));
        if (!text || !flag) {
            Py_XDECREF(text), Py_XDECREF(flag);
            break;
        }
        PyList_SET_ITEM(texts, (Py_ssize_t)i, text);
        PyList_SET_ITEM(flags, (Py_ssize_t)i, flag);
    }
    if (!texts || !flags || PyErr_Occurred()) {
        Py_XDECREF(texts), Py_XDECREF(flags);
        return nullptr;
    }
    return Py_BuildValue("(NN)", texts, flags);
}

static PyObject *runtime_text(PyObject *, PyObject *which) {
    switch (PyLong_AsLong(which)) {
    case 0: return PyUnicode_FromString(RuntimeH());
    case 1: return PyUnicode_FromString(BuildRuntimeC(false, false).c_str());
    case 2: return PyUnicode_FromString(EstimateRuntimeC());
    case 3: return PyUnicode_FromString(FpxExactC().c_str());
    }
    return PyErr_Occurred() ? nullptr : PyErr_Format(PyExc_ValueError, "no such text");
}

/* code_addresses(image, base, [(start, end) of code, ...], [(start, end) of functions, sorted, ...], ahead) -> [address, ...]:
   adr_entries.code_address_refs, the 4-aligned code addresses that ADR or ADRP and ADD make, not strictly inside a function. */
static PyObject *code_addresses(PyObject *, PyObject *args) {
    Py_buffer image;
    unsigned long long base;
    PyObject *text_list, *span_list;
    int ahead;
    if (!PyArg_ParseTuple(args, "y*KOOi", &image, &base, &text_list, &span_list, &ahead)) return nullptr;
    std::vector<std::pair<uint64_t, uint64_t>> texts, spans;
    std::vector<uint64_t> found;
    bool ok = pairs(text_list, texts) && pairs(span_list, spans);
    for (const auto &[lo, hi] : texts) {
        if (!ok) break;
        if (lo < base || hi < lo || hi - base > (uint64_t)image.len) {
            PyErr_SetString(PyExc_ValueError, "code outside the image");
            ok = false;
            break;
        }
        const size_t n = (size_t)(hi - lo) / 4;
        const auto word = [&](size_t i) {
            uint32_t w;
            memcpy(&w, (const char *)image.buf + (lo - base) + i * 4, 4);
            return w;
        };
        const auto take = [&](uint64_t target) {
            if (target % 4) return;
            for (const auto &[a, b] : texts)
                if (target >= a && target < b) return found.push_back(target);
        };
        for (size_t i = 0; i < n; i++) {
            const uint32_t w = word(i);
            if ((w & 0x1F000000) != 0x10000000) continue;
            const uint64_t pc = lo + i * 4;
            int64_t imm = (int64_t)((w >> 5 & 0x7FFFF) << 2 | (w >> 29 & 3));
            if (imm & 1 << 20) imm -= 1 << 21;
            if (!(w >> 31)) {
                take(pc + (uint64_t)imm);
                continue;
            }
            const uint64_t page = (pc & ~0xFFFull) + ((uint64_t)imm << 12);
            for (size_t j = i + 1; j <= i + (size_t)ahead && j < n; j++) {
                const uint32_t y = word(j);
                if ((y & 0xFFC00000) == 0x91000000 && (y >> 5 & 31) == (w & 31)) take(page + (y >> 10 & 0xFFF));
            }
        }
    }
    PyBuffer_Release(&image);
    if (!ok) return nullptr;
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    PyObject *result = PyList_New(0);
    uint64_t best = 0;   /* the last end of the functions that start at or before the address */
    size_t s = 0;
    for (const uint64_t t : found) {
        for (; s < spans.size() && spans[s].first <= t; s++) best = std::max(best, spans[s].second);
        if (s && t < best && spans[s - 1].first != t) continue;
        PyObject *number = PyLong_FromUnsignedLongLong(t);
        if (!result || !number || PyList_Append(result, number)) {
            Py_XDECREF(number), Py_XDECREF(result);
            return nullptr;
        }
        Py_DECREF(number);
    }
    return result;
}

static PyMethodDef methods[] = {{"decompress", decompress, METH_VARARGS, nullptr}, {"translate", translate, METH_O, nullptr},
                                {"runtime_text", runtime_text, METH_O, nullptr}, {"code_addresses", code_addresses, METH_VARARGS, nullptr},
                                {nullptr, nullptr, 0, nullptr}};
static PyModuleDef definition = {PyModuleDef_HEAD_INIT, "_lift", nullptr, -1, methods, nullptr, nullptr, nullptr, nullptr};
PyMODINIT_FUNC PyInit__lift(void) {
    /* as a64emit.py's lib(); the runtime texts depend on it too */
    g_translate_all = true, g_emit_fpx = true, g_emit_fpx_shadow = false, g_emit_fastmem = false, g_emit_guard_gen = false;
    g_chain_blocks = nullptr, g_chain_mod = nullptr;
    return PyModule_Create(&definition);
}
