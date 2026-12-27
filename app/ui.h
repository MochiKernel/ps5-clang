#pragma once
/* What the screen shows. The build of a whole game will use the same screen. */
typedef struct {
    const char *title, *subtitle;
    struct { char name[64], result[96]; enum { STEP_WAITING, STEP_RUNNING, STEP_DONE, STEP_FAILED } state; } steps[8];
    int step_count;
    char status[128], memory[96];
    double share;       /* of the whole work that is done, 0 to 1 */
    int seconds;        /* since the start */
    int failed, finished;
} Ui;
void ui_draw(const Ui *ui, int frame);
