/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the pages with all of the screen have in common. */
#pragma once
#include "gfx.h"
#define BACK    RGB(0x050B14)
#define INK     RGB(0xF2F8FD)
#define DIM     RGB(0x8AA3B8)
#define ACCENT  RGB(0x3CC4F5)
#define GREEN   RGB(0x6BE39A)
#define YELLOW  RGB(0xFFC145)
#define RED     RGB(0xFF7C78)
#define FAINT   RGB(0x6F879B)
#define VIOLET  RGB(0xB79CFF)
#define LINES   RGB(0x24394C)
#define PICKED  RGB(0x12334A)
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))
#define B       font_roboto16
#define T       font_roboto14
enum { SKY_R = 54, SKY_MID = 57, SKY_SIZE = 2 * SKY_MID + 1, ROW_H = 38, ROWS_Y = 47, ROWS_ON = 6, KEYS = 13 };
void sky_grid(uint16_t *line, int row);                       /* gpsview.c: overhead in the middle, the horizon the circle, north up */
void sky_dot(uint16_t *line, int row, float x, float y, float r, uint16_t color);      /* x, y: from the middle */
struct cell { int name; const char *value; uint16_t color; }; /* what it is, S_, and below it the value */
void cells(int id, int y, int h, const struct cell *c, int n);
void keys_are(const char *l, const char *m, const char *r);   /* view.c: the bottom line; "" */
const char *cut(char *s, const font_t *f, int wide);          /* view.c: with .. at its end if it is too long */
/* A line of a list: two on the left, two on the right, one above the other. mark: a letter in a badge, 0: none */
void entry(int row, bool picked, char mark, uint16_t color, char *a, char *b, const char *c, uint16_t c_ink, const char *d);
void ago_text(char *s, int n, uint32_t seconds);              /* view.c */
const char *way_name(int degrees);                            /* N, NE ... */
