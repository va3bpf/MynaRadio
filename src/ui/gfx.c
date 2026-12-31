/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "gfx.h"

char box_text[BOXES][BOX_CHARS];
static uint32_t drawn[BOXES];

/* The next character of UTF-8, and where it is drawn; bitmap 0: its rows are in the SPI flash. What there is no glyph for is a
   question mark. */
struct shape { const font_glyph_t *g; const uint8_t *bitmap; bool strange; };
static struct shape glyph(const font_t *f, const char **s) {
    unsigned c = (uint8_t)*(*s)++, more = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) { c &= 0x3Fu >> more; while (more-- && **s) c = c << 6 | ((uint8_t)*(*s)++ & 0x3F); }
    unsigned k = c - f->first;
    if (k < f->count && f->glyphs[k].offset != FONT_GLYPH_NONE) return (struct shape){&f->glyphs[k], f->bitmap, false};
    const font_glyph_t *g = font_more(f, c);
    if (g) return (struct shape){g, 0, false};
    k = (unsigned)'?' - f->first;
    return (struct shape){k < f->count && f->glyphs[k].offset != FONT_GLYPH_NONE ? &f->glyphs[k] : 0, f->bitmap, true};
}

int text_width(const font_t *f, const char *s) {
    int w = 0;
    while (*s) { struct shape c = glyph(f, &s); if (c.g) w += (int)c.g->advance; }
    return w;
}

bool text_whole(const font_t *f, const char *s) {
    while (*s) if (glyph(f, &s).strange) return false;
    return true;
}

uint16_t mix(uint16_t a, uint16_t b, unsigned k) {
    if (k == 15) return a;
    uint32_t x = (a | (uint32_t)a << 16) & 0x07E0F81F, y = (b | (uint32_t)b << 16) & 0x07E0F81F;
    x = (y + ((x - y) * (k * 32 / 15) >> 5)) & 0x07E0F81F;
    return (uint16_t)(x | x >> 16);
}

static void text_line(uint16_t *line, int w, int y, const struct item *t, int pen) {
    if (y < t->y - 4 || y >= t->y + t->font->line_height + 4) return;      /* no glyph reaches further */
    for (const char *s = t->text; *s; ) {
        struct shape c = glyph(t->font, &s);
        const font_glyph_t *g = c.g;
        if (!g) continue;
        int row = y - t->y - g->y_offset;
        if (row >= 0 && row < g->height) {
            uint8_t far[FONT_WIDEST / 4];                    /* 2 bits a pixel, ours 4 */
            int bytes = c.bitmap ? (g->width + 1) / 2 : (g->width + 3) / 4;
            const uint8_t *p = far;
            if (c.bitmap) p = c.bitmap + g->offset + row * bytes; else font_row(g->offset + (uint32_t)(row * bytes), far, bytes);
            for (int k = 0; k < g->width; k++) {
                unsigned a = !c.bitmap ? (p[k / 4] >> (6 - 2 * (k & 3)) & 3u) * 5 : k & 1 ? p[k / 2] & 15u : p[k / 2] >> 4;
                int x = pen + g->x_offset + k;
                if (a && x >= 0 && x < w) line[x] = mix(t->color, line[x], a);
            }
        }
        pen += (int)g->advance;
    }
}

static void fill(uint16_t *p, int n, uint16_t color) {
    if (n > 0 && (uintptr_t)p & 2) { *p++ = color; n--; }
    uint32_t *two = (void *)p, both = color | (uint32_t)color << 16;
    for (; n >= 8; n -= 8, two += 4) { two[0] = both; two[1] = both; two[2] = both; two[3] = both; }
    for (p = (void *)two; n > 0; n--) *p++ = color;
}

static void rect_line(uint16_t *line, int w, int y, const struct item *t) {
    int row = y - t->y, in = 0;
    if (row < 0 || row >= t->h) return;
    int edge = row < t->h - 1 - row ? row : t->h - 1 - row;
    if (edge < t->r) {                                       /* the corner: columns outside the circle */
        int d = 2 * (t->r - edge) - 1, r2 = 4 * t->r * t->r;
        while (in < t->r && (2 * (t->r - in) - 1) * (2 * (t->r - in) - 1) + d * d > r2) in++;
    }
    int from = t->x + in, to = t->x + t->w - in;
    if (from < 0) from = 0;
    if (to > w) to = w;
    fill(line + from, to - from, t->color);
}

static uint32_t hash(uint32_t h, const void *p, unsigned n) {
    for (const uint8_t *b = p; n--; ) h = (h ^ *b++) * 16777619u;
    return h;
}

void boxes_forget(int from, int to) { for (int i = from; i <= to; i++) { drawn[i] = 0; box_text[i][0] = 0; } }

void box(int id, int x, int y, int w, int h, uint16_t back, const struct item *it, int n) { box_over(id, x, y, w, h, back, it, n, 0, 0, 0, 0); }
void box_over(int id, int x, int y, int w, int h, uint16_t back, const struct item *it, int n, void (*paint)(uint16_t *, int, const void *), const void *arg, const void *of, int size) {
    static uint16_t line[LCD_W] __attribute__((aligned(4)));
    int16_t at[5] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (int16_t)back};
    uint32_t v = hash(2166136261u, at, sizeof at);
    if (size) v = hash(v, of, (unsigned)size);
    unsigned used = 0;
    char *say = box_text[id];
    for (int i = 0; i < n; i++) {
        const struct item *t = &it[i];
        int16_t f[7] = {t->x, t->y, t->w, t->h, (int16_t)t->color, t->r, t->align};
        v = hash(v, f, sizeof f);
        v = hash(v, &t->font, sizeof t->font);
        if (!t->font) continue;
        unsigned len = (unsigned)strlen(t->text);
        v = hash(v, t->text, len);
        if (used && used + 1 < BOX_CHARS) say[used++] = '|';
        for (unsigned k = 0; k < len && used + 1 < BOX_CHARS; k++) say[used++] = t->text[k];
    }
    say[used] = 0;
    if (v == drawn[id]) return;
    drawn[id] = v;
    int16_t pen[n + 1];                                      /* where each text begins */
    for (int i = 0; i < n; i++) pen[i] = (int16_t)(it[i].x - (!it[i].font || it[i].align == LEFT ? 0 : text_width(it[i].font, it[i].text) / (it[i].align == CENTER ? 2 : 1)));
    lcd_window(x, y, w, h);
    for (int r = 0; r < h; r++) {
        fill(line, w, back);
        if (paint) paint(line, r, arg);
        for (int i = 0; i < n; i++) if (it[i].font) text_line(line, w, r, &it[i], pen[i]); else rect_line(line, w, r, &it[i]);
        lcd_pixels(line, w);
    }
    lcd_done();
}
