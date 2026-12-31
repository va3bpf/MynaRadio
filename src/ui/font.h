/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* OpenDMR's fonts (src/graphics/font.h there), made by its tools/fonts/mkfont.py: 4 bits a pixel, left one high. */
#pragma once
#include <stdint.h>
#define FLASH_CONST
#define FONT_GLYPH_NONE 0xFFFFFFU
typedef struct { uint8_t width, height; int8_t x_offset, y_offset; uint32_t advance : 8, offset : 24; } font_glyph_t;
typedef struct {
    uint8_t line_height, ascent;
    uint16_t first, count;
    const font_glyph_t *glyphs;
    const uint8_t *bitmap;
    uint32_t ext;
    uint16_t more_first, more_count;
    uint32_t more;
} font_t;
extern const font_t font_saira40, font_saira22, font_saira20, font_roboto14, font_roboto16, font_roboto26, font_roboto38, font_icons;      /* icons: 40 x 40, from A in the order of MENU_ */

/* fontflash.c: what these lack, for roboto14, 16 and 26. Its glyphs' offsets are places in the SPI flash. */
#define FONT_WIDEST 40                                        /* pixels */
void font_load(void);                                         /* after res_load() */
const font_glyph_t *font_more(const font_t *f, unsigned code);      /* 0: not there; good until 23 others were asked for */
void font_row(uint32_t at, uint8_t *to, int n);
