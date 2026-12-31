/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <stddef.h>
#include <string.h>
#include "ring.h"

void spiflash_read(uint32_t addr, void *buf, size_t n);
bool spiflash_erase(uint32_t a);
bool spiflash_program(uint32_t a, const void *buf, size_t n);

struct head { uint32_t magic, sequence; uint16_t size, zero; uint32_t crc; };      /* crc: of the rest and the data */
#define MAGIC 0x53395442u                                     /* "BT9S" */
#define PLACE 256u
#define PLACES (RING_SECTORS * 4096u / PLACE)
_Static_assert(sizeof(struct head) + RING_MOST == PLACE, "");
static uint32_t sequence;
static uint16_t place = PLACES - 1;                           /* the last one's */

static uint32_t address(unsigned p) { return RING_BASE + PLACE * p; }
static uint32_t sum(uint32_t c, const void *data, unsigned n) {
    for (const uint8_t *p = data; n--; ) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & -(c & 1)); }
    return c;
}
static bool whole(unsigned p, struct head *h) {
    uint8_t b[RING_MOST];
    spiflash_read(address(p), h, sizeof *h);
    if (h->magic != MAGIC || h->size > RING_MOST) return false;
    spiflash_read(address(p) + sizeof *h, b, h->size);
    return ~sum(sum(~0u, h, offsetof(struct head, crc)), b, h->size) == h->crc;
}

int ring_load(void *to, unsigned room) {
    int size = -1;
    sequence = 0;
    place = PLACES - 1;
    for (unsigned p = 0; p < PLACES; p++) {
        struct head h;
        spiflash_read(address(p), &h, sizeof h);
        if (h.magic != MAGIC || h.sequence <= sequence || !whole(p, &h)) continue;
        sequence = h.sequence; place = (uint16_t)p; size = h.size;
    }
    if (size >= 0) spiflash_read(address(place) + sizeof(struct head), to, (unsigned)size < room ? (unsigned)size : room);
    return size;
}

static bool blank(unsigned p) {
    uint8_t b[32];
    for (unsigned i = 0; i < PLACE; i += sizeof b) {
        spiflash_read(address(p) + i, b, sizeof b);
        for (unsigned k = 0; k < sizeof b; k++) if (b[k] != 0xFF) return false;
    }
    return true;
}
bool ring_save(const void *data, unsigned n) {
    if (n > RING_MOST) return false;
    struct head h = {MAGIC, sequence + 1, (uint16_t)n, 0, 0}, back;
    h.crc = ~sum(sum(~0u, &h, offsetof(struct head, crc)), data, n);
    unsigned p = place, first = place * PLACE / 4096;
    for (unsigned tries = 0; tries < 2 * 4096 / PLACE; tries++) {
        p = (p + 1) % PLACES;
        if (p % (4096 / PLACE) == 0) {
            if (p * PLACE / 4096 == first || !spiflash_erase(address(p))) return false;      /* never the last one's sector */
        } else if (!blank(p)) continue;                       /* one that was cut off, or stock's */
        if (spiflash_program(address(p) + sizeof h, data, n) && spiflash_program(address(p), &h, sizeof h) && whole(p, &back) && back.crc == h.crc) {
            sequence++; place = (uint16_t)p;
            return true;
        }
    }
    return false;
}
