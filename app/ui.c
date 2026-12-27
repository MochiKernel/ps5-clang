#include "ui.h"
#include "draw.h"
#include "screen.h"

#include <stdio.h>
#include <string.h>

#define WHITE RGB(255, 255, 255)
#define SOFT RGB(170, 188, 206)
#define DIM RGB(96, 116, 136)
#define PANEL RGB(20, 42, 62)
#define GOLD RGB(240, 180, 69)
#define GREEN RGB(72, 190, 130)
#define RED RGB(226, 92, 84)
enum { LEFT = 120, RIGHT = SCREEN_WIDTH - 120, LIST_TOP = 300, ROW = 74 };

static void right_text(int right, int baseline, int size, uint32_t color, const char *text) {
    draw_text(right - draw_text_width(size, text), baseline, size, color, text);
}

void ui_draw(const Ui *ui, int frame) {
    char text[64];
    draw_clear(RGB(10, 26, 42), RGB(5, 12, 20));
    draw_text(LEFT, 160, TEXT_LARGE, WHITE, ui->title);
    draw_text(LEFT, 222, TEXT_NORMAL, SOFT, ui->subtitle);
    snprintf(text, sizeof text, "%d:%02d", ui->seconds / 60, ui->seconds % 60);
    right_text(RIGHT, 160, TEXT_LARGE, GOLD, text);

    for (int i = 0; i < ui->step_count; i++) {
        const int y = LIST_TOP + i * ROW, state = ui->steps[i].state;
        const uint32_t mark = state == STEP_DONE ? GREEN : state == STEP_FAILED ? RED : state == STEP_RUNNING ? GOLD : DIM;
        const int beat = frame % 4 < 2 ? 4 : 0;
        draw_box(LEFT, y, RIGHT - LEFT, ROW - 10, 16, PANEL, state == STEP_RUNNING ? 255 : 150);
        if (state == STEP_RUNNING) draw_box(LEFT + 26 - beat / 2, y + 23 - beat / 2, 18 + beat, 18 + beat, 11, mark, 255);
        else draw_box(LEFT + 26, y + 23, 18, 18, 9, mark, 255);
        draw_text(LEFT + 70, y + 44, TEXT_NORMAL, state == STEP_WAITING ? DIM : WHITE, ui->steps[i].name);
        right_text(RIGHT - 28, y + 44, TEXT_NORMAL, state == STEP_FAILED ? RED : SOFT, ui->steps[i].result);
    }

    const int full = RIGHT - LEFT, done = (int)(full * (ui->share < 0 ? 0 : ui->share > 1 ? 1 : ui->share));
    draw_box(LEFT, 926, full, 22, 11, PANEL, 255);
    if (done > 22) draw_box(LEFT, 926, done, 22, 11, ui->failed ? RED : ui->finished ? GREEN : GOLD, 255);
    draw_text(LEFT, 1000, TEXT_SMALL, ui->failed ? RED : WHITE, ui->status);
    right_text(RIGHT, 1000, TEXT_SMALL, SOFT, ui->memory);
}
