/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "res.h"
#include "cp_format.h"
void spiflash_read(uint32_t a, void *buf, size_t n);

struct head { char magic[4]; uint8_t version, count; uint16_t zero; uint32_t turn, crc; };
_Static_assert(sizeof(struct head) == 16 && sizeof(struct res) == 32, "tools/res.py");
static uint32_t base;                                         /* the directory that counts; 0: none */
static uint8_t count;

static uint32_t crc_on(uint32_t c, const void *data, unsigned n) {
    for (const uint8_t *p = data; n--; ) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & -(c & 1)); }
    return c;
}

/* The bootloader's sectors: Chinese from 0x0E0000, 75 bytes each, ASCII from 0x15C000, 39 bytes each; 0x300000 stays blank. */
static const uint16_t hole[] = {0x0E1, 0x0E5, 0x0EF, 0x0F5, 0x10C, 0x11F, 0x121, 0x122, 0x15C, 0x300};
#define HOLES (sizeof hole / sizeof *hole)
_Static_assert(RES_END == 0x400000 - HOLES * 4096, "");

bool res_place(uint32_t a, uint32_t n) {
    if (a < RES_DIRECTORY || a >= 0x400000 || n > 0x400000 - a) return false;
    for (unsigned i = 0; i < HOLES; i++) if (a < (hole[i] + 1u) << 12 && a + n > (uint32_t)hole[i] << 12) return false;
    return true;
}
uint32_t res_where(uint32_t at) {
    for (unsigned i = 0; i < HOLES && at >> 12 >= hole[i]; i++) at += 4096;
    return at;
}
void res_read(uint32_t at, void *buf, uint32_t n) {
    for (uint8_t *to = buf; n; ) {
        uint32_t m = 4096 - at % 4096;
        if (m > n) m = n;
        spiflash_read(res_where(at), to, m);
        at += m; to += m; n -= m;
    }
}

void res_load(void) {
    uint32_t best = 0, turn = 0;
    uint8_t many = 0;
    for (uint32_t a = RES_DIRECTORY; a <= RES_DIRECTORY + 4096; a += 4096) {
        struct head h;
        struct res r;
        spiflash_read(a, &h, sizeof h);
        if (memcmp(h.magic, "BT9R", 4) || h.version != 2 || h.count > RES_MOST) continue;
        uint32_t c = crc_on(~0u, &h, 12);
        bool ok = true;
        for (int i = 0; i < h.count; i++) {
            spiflash_read(a + sizeof h + (uint32_t)i * sizeof r, &r, sizeof r);
            c = crc_on(c, &r, sizeof r);
            ok &= r.at % 4096 == 0 && r.at >= RES_DIRECTORY + 8192 && r.at < RES_END && r.length <= RES_END - r.at;
        }
        if (ok && ~c == h.crc && (!best || (int32_t)(h.turn - turn) > 0)) { best = a; turn = h.turn; many = h.count; }
    }
    base = best; count = many;
}
int res_count(void) { return count; }
bool res_nth(int i, struct res *r) {
    if (i < 0 || i >= count) return false;
    spiflash_read(base + sizeof(struct head) + (uint32_t)i * sizeof *r, r, sizeof *r);
    r->name[11] = 0;
    return true;
}
bool res_find(const char kind[4], const char *name, struct res *r) {
    for (int i = 0; res_nth(i, r); i++) if (!memcmp(r->kind, kind, 4) && (!name || !strcmp(r->name, name))) return true;
    return false;
}
