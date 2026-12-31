/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the fonts in the firmware lack - Chinese, Cyrillic, Greek, letters with accents - from font files in the SPI flash
   (tools/res.py). A file: a header; which page of 256 codes is where; for each page 4 times 64 codes, a bit for each that is
   there and the number of the first one's glyph; the glyphs; their pixels, 2 bits each. So a glyph is found with three reads,
   and those last used are kept. */
#include <string.h>
#include "gfx.h"
#include "res.h"

struct head { char magic[4]; uint8_t version, size; uint16_t count; uint32_t glyphs, pixels; };
struct part { uint32_t there[2]; uint16_t first, zero; };
struct put { uint8_t width, height; int8_t x, y; uint32_t advance : 8, at : 24; };
_Static_assert(sizeof(struct head) == 16 && sizeof(struct part) == 12 && sizeof(struct put) == 8 && sizeof(font_glyph_t) == 8, "tools/res.py");
#define FILES 8
#define KEPT  24
static struct { uint32_t at; uint8_t size; } file[FILES];
static struct { uint16_t code; uint8_t size; font_glyph_t g; } kept[KEPT];      /* size 0: nothing; the glyph's offset: in the whole flash */
static uint8_t next;

void font_load(void) {
    struct res r;
    struct head h;
    int n = 0;
    memset(file, 0, sizeof file); memset(kept, 0, sizeof kept);
    for (int i = 0; n < FILES && res_nth(i, &r); i++) {
        if (memcmp(r.kind, "FONT", 4)) continue;
        res_read(r.at, &h, sizeof h);
        if (memcmp(h.magic, "BT9F", 4) || h.version != 1 || !h.size) continue;
        file[n].at = r.at; file[n++].size = h.size;
    }
}

static bool look(uint32_t at, unsigned code, font_glyph_t *g) {
    struct head h;
    struct part p;
    struct put x;
    uint8_t page;
    res_read(at + sizeof h + (code >> 8), &page, 1);
    if (page == 0xFF) return false;
    res_read(at + sizeof h + 256 + (page * 4u + (code >> 6 & 3)) * sizeof p, &p, sizeof p);
    unsigned bit = code & 31, word = code >> 5 & 1;
    if (!(p.there[word] >> bit & 1)) return false;
    unsigned n = p.first + (unsigned)__builtin_popcount(p.there[word] & ((1u << bit) - 1)) + (word ? (unsigned)__builtin_popcount(p.there[0]) : 0);
    res_read(at, &h, sizeof h);
    if (n >= h.count) return false;
    res_read(at + h.glyphs + n * sizeof x, &x, sizeof x);
    *g = (font_glyph_t){x.width, x.height, x.x, x.y, x.advance, at + h.pixels + x.at};
    return x.width <= FONT_WIDEST;
}

const font_glyph_t *font_more(const font_t *f, unsigned code) {
    uint8_t size = f == &font_roboto14 ? 14 : f == &font_roboto16 ? 16 : f == &font_roboto26 ? 26 : 0;
    if (!size || code < 0xA0 || code > 0xFFFF) return 0;
    for (int i = 0; i < KEPT; i++) if (kept[i].code == code && kept[i].size == size) return kept[i].g.offset == FONT_GLYPH_NONE ? 0 : &kept[i].g;
    int k = next;
    next = (uint8_t)((k + 1) % KEPT);
    kept[k].code = (uint16_t)code; kept[k].size = size;
    for (int i = 0; i < FILES; i++) if (file[i].size == size && look(file[i].at, code, &kept[k].g)) return &kept[k].g;
    kept[k].g.offset = FONT_GLYPH_NONE;
    return 0;
}
void font_row(uint32_t at, uint8_t *to, int n) { res_read(at, to, (uint32_t)n); }
