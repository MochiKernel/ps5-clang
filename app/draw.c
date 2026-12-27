#include "draw.h"
#include "screen.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* font.raw: for each size its cell's width, height and baseline, 95 advances, and 95 cells of one byte a pixel. */
typedef struct {
    int32_t width, height, baseline, advance[95];
    uint8_t *cells;
} Font;
static Font fonts[3];
static uint32_t pixels[SCREEN_WIDTH * SCREEN_HEIGHT];

int draw_begin(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    int ok = 1;
    for (int i = 0; ok && i < 3; i++) {
        Font *f = &fonts[i];
        ok = fread(f, offsetof(Font, cells), 1, file) == 1 && f->width > 0 && f->width < 256 && f->height > 0 && f->height < 256;
        const size_t size = ok ? (size_t)f->width * f->height * 95 : 0;
        ok = ok && (f->cells = malloc(size)) && fread(f->cells, 1, size, file) == size;
    }
    fclose(file);
    if (!ok) memset(fonts, 0, sizeof fonts);
    return ok;
}

static uint32_t mix(uint32_t under, uint32_t over, int a) {
    uint32_t out = 0xff000000;
    for (int s = 0; s < 24; s += 8) out |= (uint32_t)(((int)(under >> s & 255) * (255 - a) + (int)(over >> s & 255) * a + 127) / 255) << s;
    return out;
}

void draw_clear(uint32_t top, uint32_t bottom) {
    for (int y = 0; y < SCREEN_HEIGHT; y++) {
        const uint32_t color = mix(top, bottom, y * 255 / (SCREEN_HEIGHT - 1));
        for (int x = 0; x < SCREEN_WIDTH; x++) pixels[y * SCREEN_WIDTH + x] = color;
    }
}

void draw_box(int x, int y, int width, int height, int radius, uint32_t color, int opacity) {
    if (radius * 2 > width) radius = width / 2;
    if (radius * 2 > height) radius = height / 2;
    for (int j = 0; j < height; j++) {
        for (int i = 0; i < width; i++) {
            if (x + i < 0 || x + i >= SCREEN_WIDTH || y + j < 0 || y + j >= SCREEN_HEIGHT) continue;
            /* the distance to the corner's center makes the corner round and smooth */
            const float dx = i < radius ? radius - i - 0.5f : i >= width - radius ? i - (width - radius) + 0.5f : 0;
            const float dy = j < radius ? radius - j - 0.5f : j >= height - radius ? j - (height - radius) + 0.5f : 0;
            float cover = dx > 0 && dy > 0 ? radius - sqrtf(dx * dx + dy * dy) + 0.5f : 1;
            cover = cover < 0 ? 0 : cover > 1 ? 1 : cover;
            uint32_t *p = &pixels[(y + j) * SCREEN_WIDTH + x + i];
            *p = mix(*p, color, (int)(cover * opacity));
        }
    }
}

int draw_text_width(int size, const char *text) {
    int width = 0;
    for (; *text; text++) width += fonts[size].advance[*text >= 32 && *text < 127 ? *text - 32 : '?' - 32];
    return width;
}

int draw_text(int x, int baseline, int size, uint32_t color, const char *text) {
    const Font *f = &fonts[size];
    for (; *text && f->cells; text++) {
        const int c = *text >= 32 && *text < 127 ? *text - 32 : '?' - 32;
        const uint8_t *cell = f->cells + (size_t)c * f->width * f->height;
        for (int j = 0; j < f->height; j++) {
            const int y = baseline - f->baseline + j;
            for (int i = 0; i < f->width && y >= 0 && y < SCREEN_HEIGHT; i++) {
                const int at = x + i - 4;   /* a cell has 4 empty pixels on its left */
                if (at < 0 || at >= SCREEN_WIDTH || !cell[j * f->width + i]) continue;
                uint32_t *p = &pixels[y * SCREEN_WIDTH + at];
                *p = mix(*p, color, cell[j * f->width + i]);
            }
        }
        x += f->advance[c];
    }
    return x;
}

const uint32_t *draw_pixels(void) { return pixels; }
