/* From dread-ps5 (GPL-3.0), unchanged but for this line. Wide text for Python on the PS5, where wchar_t has 2 bytes: every function that takes it, so that none is left to a C library that
   may think it has 4. (Only what is linked in names these: Python, LLVM and libc++, all built with 2.) SPDX-License-Identifier: GPL-3.0-or-later */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
typedef __WCHAR_TYPE__ W;
_Static_assert(sizeof(W) == 2, "built with the PS5's wchar_t");
size_t wcslen(const W *s) { size_t n = 0; while (s[n]) n++; return n; }
W *wcscpy(W *to, const W *s) { size_t i = 0; do to[i] = s[i]; while (s[i++]); return to; }
W *wcsncpy(W *to, const W *s, size_t n) { size_t i = 0; for (; i < n && s[i]; i++) to[i] = s[i]; for (; i < n; i++) to[i] = 0; return to; }
int wcsncmp(const W *a, const W *b, size_t n) { for (; n; n--, a++, b++) if (*a != *b || !*a) return (int)*a - (int)*b; return 0; }
int wcscmp(const W *a, const W *b) { return wcsncmp(a, b, (size_t)-1); }
W *wcschr(const W *s, W c) { for (;; s++) { if (*s == c) return (W *)s; if (!*s) return NULL; } }
W *wcsrchr(const W *s, W c) { const W *last = NULL; for (;; s++) { if (*s == c) last = s; if (!*s) return (W *)last; } }
W *wmemchr(const W *s, W c, size_t n) { for (; n; n--, s++) if (*s == c) return (W *)s; return NULL; }
W *wcstok(W *s, const W *cut, W **next) {
    if (!s) s = *next;
    while (s && *s && wcschr(cut, *s)) s++;
    if (!s || !*s) { *next = NULL; return NULL; }
    W *from = s; while (*s && !wcschr(cut, *s)) s++;
    if (*s) { *s = 0; *next = s + 1; } else *next = NULL;
    return from;
}
long wcstol(const W *s, W **end, int base) {
    char t[64]; size_t n = 0; while (n < sizeof t - 1 && s[n] && s[n] < 128) { t[n] = (char)s[n]; n++; } t[n] = 0;
    char *e; long v = strtol(t, &e, base); if (end) *end = (W *)s + (e - t); return v;
}
/* plain ASCII, as the C locale has it: Python is started in its UTF-8 mode, and has its own code for the rest */
size_t mbstowcs(W *to, const char *s, size_t n) {
    size_t i = 0; for (;; i++) { if (to && i == n) return n; if ((unsigned char)s[i] > 127) return (size_t)-1; if (to) to[i] = (W)s[i]; if (!s[i]) return i; }
}
size_t wcstombs(char *to, const W *s, size_t n) {
    size_t i = 0; for (;; i++) { if (to && i == n) return n; if (s[i] > 127) return (size_t)-1; if (to) to[i] = (char)s[i]; if (!s[i]) return i; }
}
