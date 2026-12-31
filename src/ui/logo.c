/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "view.h"
#include "bird.h"

#define BACK RGB(0x08111B)                                  /* as view.c's, and logo.py's */

void view_start(const char *call) {
    struct item it[] = {TEXT(font_roboto38, "Myna", LCD_W / 2, 226, RGB(0xFFFFFF), CENTER), TEXT(font_roboto16, call, LCD_W / 2, 274, RGB(0x8FA6B5), CENTER)};
    boxes_forget(0, 0);
    box(0, 0, 0, LCD_W, LCD_H, BACK, it, 2);
    lcd_window((LCD_W - BIRD_W) / 2, 28, BIRD_W, BIRD_H);
    for (unsigned i = 0; i < sizeof bird; i++) {
        uint16_t run[16];
        int n = (bird[i] >> 4) + 1;
        for (int k = 0; k < n; k++) run[k] = bird_colors[bird[i] & 15];
        lcd_pixels(run, n);
    }
    lcd_done();
}
