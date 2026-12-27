#pragma once
#include <stdint.h>

/* A picture of SCREEN_WIDTH x SCREEN_HEIGHT to draw on. Colors are 0xBBGGRR, as screen_show wants them. */
#define RGB(r, g, b) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16)
enum { TEXT_SMALL, TEXT_NORMAL, TEXT_LARGE };

int draw_begin(const char *font_path);   /* the file app/font.py makes; 0 if it can't be read */
void draw_clear(uint32_t top, uint32_t bottom);
void draw_box(int x, int y, int width, int height, int radius, uint32_t color, int opacity /* 0 to 255 */);
int draw_text(int x, int baseline, int size, uint32_t color, const char *text);   /* returns where the text ends */
int draw_text_width(int size, const char *text);
const uint32_t *draw_pixels(void);
