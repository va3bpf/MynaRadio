/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The screen as boxes. A box is put together a line at a time from its background and items, so nothing flickers and
   no frame buffer is needed; one that hasn't changed isn't sent. No OS and no hardware: tools/ui makes PNGs of it. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "font.h"

#define LCD_W 240
#define LCD_H 320
#define RGB(c) (uint16_t)(((c) >> 8 & 0xF800) | ((c) >> 5 & 0x07E0) | ((c) >> 3 & 0x001F))

enum align { LEFT, CENTER, RIGHT };
struct item {                            /* font: a text at x, y (its line's top); none: a rectangle w x h, round by r */
    const font_t *font;
    const char *text;
    int16_t x, y, w, h;
    uint16_t color;
    uint8_t r, align;
};
#define TEXT(f, s, x_, y_, c, a) (struct item){.font = &(f), .text = (s), .x = (x_), .y = (y_), .color = (c), .align = (a)}
#define RECT(x_, y_, w_, h_, r_, c) (struct item){.x = (x_), .y = (y_), .w = (w_), .h = (h_), .r = (r_), .color = (c)}

#define BOXES     16
#define BOX_CHARS 60
extern char box_text[BOXES][BOX_CHARS];  /* what each box says, in UTF-8, its texts with | between: `screen` reads it */
void box(int id, int x, int y, int w, int h, uint16_t back, const struct item *it, int n);
/* ... with something drawn first, a line at a time, below the items; again when what `of` points at changes */
void box_over(int id, int x, int y, int w, int h, uint16_t back, const struct item *it, int n, void (*paint)(uint16_t *line, int row, const void *arg), const void *arg, const void *of, int size);
#ifdef __arm__
#define FAST __attribute__((section(".fast")))                /* a painter: in the near flash, wherever the rest of its file is */
#else
#define FAST
#endif
uint16_t mix(uint16_t a, uint16_t b, unsigned k);             /* k of 15 of a over b */
void boxes_forget(int from, int to);     /* draw them again */
int text_width(const font_t *f, const char *s);
bool text_whole(const font_t *f, const char *s);              /* the font has all of its characters */

/* What draws: lcd.c, or the PNG maker */
void lcd_window(int x, int y, int w, int h);
void lcd_pixels(const uint16_t *p, int n);
void lcd_done(void);
