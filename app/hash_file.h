#pragma once
/* A quick 64-bit sum of a file, to compare one made on the PS5 with one made on a computer. SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint64_t hash_file(const char *path, uint64_t *size) { /* FNV-1a over 8 bytes at a time; the size is part of it */
    enum { ROOM = 8 << 20 };
    uint64_t h = 0xcbf29ce484222325ull, *data = malloc(ROOM);
    FILE *f = fopen(path, "rb");
    *size = 0;
    for (size_t n; f && data && (n = fread(data, 1, ROOM, f));) {
        *size += n;
        for (size_t i = n; i % 8; i++) ((char *)data)[i] = 0;
        for (size_t i = 0; i < (n + 7) / 8; i++) h = (h ^ data[i]) * 0x100000001b3ull, h ^= h >> 29;
    }
    const int ok = f && data && !ferror(f) && *size;
    if (f) fclose(f);
    free(data);
    return ok ? h ^ *size : 0;
}
