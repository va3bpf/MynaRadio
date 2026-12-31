/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The codeplug in the SPI flash: tables of records of a fixed size (cp_format.h, from tools/codeplug/schema.json).
   A page is a sector of 4 KB. A change writes the whole page into a sector that is not in use, its header last; until
   that is there the page before it counts. That one is left as it is, until its sector's turn comes, so if a page
   should ever go bad, the one before it is used again. No OS here: one caller at a time. */
#pragma once
#include <stdbool.h>
#include "cp_format.h"

int cp_load(void);                                            /* finds the pages, checks each; how many there are */

/* Records are counted from 1; what was never written is all 0. */
bool cp_read(enum cp_table t, unsigned number, void *record);      /* false: no such table or number, the record is 0 */
bool cp_write(enum cp_table t, unsigned number, const void *record);     /* true: it is in the flash and was read back */
unsigned cp_count(enum cp_table t);
bool cp_peek(enum cp_table t, unsigned number, unsigned from, void *to, unsigned n);      /* only some bytes of a record */

/* The settings: a key and up to 255 bytes. */
struct cp_setting { uint16_t key; uint8_t size; const void *value; };      /* size 0: the key goes */
int cp_get(uint16_t key, void *value, unsigned room);         /* its size, though at most `room` bytes are copied; -1: there is none */
bool cp_set(const struct cp_setting *s, int n);               /* all of them or none */

/* A whole page, as the programming software writes and reads it: 4080 bytes in any pieces, no buffer needed. */
#define CP_CONTENT 4080u
bool cp_page_read(enum cp_table t, unsigned page, unsigned from, void *to, unsigned n);
bool cp_page_open(enum cp_table t, unsigned page);            /* the one before counts until cp_page_close() */
bool cp_page_add(const void *data, unsigned n);
bool cp_page_close(void);                                     /* false: not whole, or not what was sent */
