/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Fonts, languages and the list of IDs in the SPI flash. tools/res.py writes them and, last, the directory: two sectors in
   turn, the newer whole one counts. While a file is replaced the directory does not name it, so nothing half written is used.
   The stock bootloader has the letters of its update screen in nine sectors, and looks for an update in the one at 0x300000.
   Those are never written. A file's place `at` counts as if they were not there: read files with res_read() alone. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define RES_DIRECTORY 0x060000u                               /* and the sector after it */
#define RES_MOST      32
struct res { char kind[4], name[12]; uint32_t at, length, crc, stamp; };     /* stamp: a date, 20261230 */
void res_load(void);
int res_count(void);
bool res_nth(int i, struct res *r);
bool res_find(const char kind[4], const char *name, struct res *r);      /* name 0: the first of its kind */
#define RES_END 0x3F6000u                                     /* of the places of files */
uint32_t res_where(uint32_t at);                              /* the address in the flash */
void res_read(uint32_t at, void *buf, uint32_t n);
bool res_place(uint32_t a, uint32_t n);                       /* addresses in the flash; may resources be written there: not the codeplug, the calibration or the bootloader's sector */
