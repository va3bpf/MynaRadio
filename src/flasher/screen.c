/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the radio shows while it is flashed, laid out as OpenDMR's (tools/backup/dm32_dump.py there): lines in the middle
   of a black screen, a bar between them. No hardware: tools/uishot.py makes a picture of it. */
#include <string.h>
#include "gfx.h"
#include "screen.h"

#define BLACK  RGB(0x000000)
#define WHITE  RGB(0xFFFFFF)
#define GREY   RGB(0x909090)
#define DARK   RGB(0x303030)
#define GREEN  RGB(0x00D200)
#define RED    RGB(0xFF4040)

/* Not used, but gfx.c names them. */
const font_t font_roboto14, font_roboto26;
const font_glyph_t *font_more(const font_t *f, unsigned code) { (void)f; (void)code; return 0; }
void font_row(uint32_t at, uint8_t *to, int n) { (void)at; (void)to; (void)n; }

static char *number(char *s, int v) {
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *s++ = t[--n];
    *s = 0;
    return s;
}
static char *add(char *s, const char *t) { strcpy(s, t); return s + strlen(t); }
static void line(int id, int y, int h, const font_t *f, const char *s, uint16_t c) {
    int x = id == 1 || id > 5 ? 0 : 50;                      /* what changes often is narrow */
    box(id, x, y, LCD_W - 2 * x, h, BLACK, (struct item[]){{.font = f, .text = s, .x = (int16_t)(LCD_W / 2 - x), .color = c, .align = CENTER}}, 1);
}

void screen(const struct progress *p) {
    static const char *const say[] = {"Waiting for the computer", "Do not power off", "Checking", "Restarting", "Connection lost"};
    static const uint16_t colour[] = {WHITE, RED, WHITE, GREEN, RED};
    enum { BAR_X = 20, BAR_W = 200 };
    int kb = p->page * 2, all = p->pages * 2, part = all ? kb * BAR_W / all : 0;
    char pc[8] = "", amount[32] = "", speed[20] = "", left[40] = "";
    if (all) {
        add(number(pc, kb * 100 / all), "%");
        add(number(add(number(amount, kb), " / "), all), " KB");
        if (p->state == FL_WRITE && p->ms >= 500 && kb) {
            int rate = kb * 1000 / p->ms, seconds = (int)((long long)(all - kb) * p->ms / kb / 1000) + 1;
            add(number(speed, rate), " KB/s");
            add(number(left, seconds), " s left");
        }
        if (p->state == FL_DONE) add(left, "Update done");
        if (p->state == FL_BROKEN) add(left, "Flash again from the computer");
    }
    static bool begun;
    if (!begun) box(0, 0, 0, LCD_W, LCD_H, BLACK, 0, 0);
    begun = true;
    line(1, 34, 24, &font_roboto16, say[p->state], colour[p->state]);
    box(2, 70, 80, 100, 50, BLACK, (struct item[]){TEXT(font_roboto38, pc, (100 + text_width(&font_roboto38, "100%")) / 2, 0, WHITE, RIGHT)}, 1);
    box(3, BAR_X, 146, BAR_W, 20, BLACK, (struct item[]){RECT(0, 0, BAR_W, 20, 4, DARK), RECT(0, 0, part, 20, part < 8 ? 0 : 4, GREEN)}, all ? 2 : 0);
    line(4, 180, 24, &font_roboto16, amount, WHITE);
    line(5, 206, 24, &font_roboto16, speed, WHITE);
    line(6, 232, 24, &font_roboto16, left, p->state == FL_DONE ? GREEN : p->state == FL_BROKEN ? RED : WHITE);
    line(7, 284, 24, &font_roboto16, p->version, GREY);
}
