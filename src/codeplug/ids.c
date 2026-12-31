/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* From OpenDMR's src/services/dmr_ids.c; the format is that of its tools/ids/id_db.py, with the header first and the rest, from
   which all places count, after it. Blocks of 4 KB, records packed into bits; an index of the blocks' first IDs. One search
   reads one block at most. */
#include <stdio.h>
#include <string.h>
#include "ids.h"
#include "res.h"

#define BLOCK 4096u
enum { DELTA, CALL, NAME, PLACE, OTHER, FIELDS };
struct head {
    char magic[4]; uint8_t version, zero[3];
    uint32_t records, blocks, countries, base, size, zero2;
    uint32_t index, prefix, country_names, directory, names, other;      /* places */
    uint8_t classes[FIELDS][4];
    uint32_t crc;
};
_Static_assert(sizeof(struct head) == 80, "OpenDMR's id_db.py");

static struct { uint32_t at, size; } body;                    /* of the search that goes on */
static bool get(uint32_t place, void *to, uint32_t n) {
    if (place >= body.size || n > body.size - place) return false;
    res_read(body.at + place, to, n);
    return true;
}
static uint32_t word(uint32_t place) { uint32_t v = 0; get(place, &v, 4); return v; }

static bool open(struct head *h) {
    struct res r;
    if (!res_find("IDS ", 0, &r) || r.length <= sizeof *h) return false;
    res_read(r.at, h, sizeof *h);
    body.at = r.at + sizeof *h; body.size = r.length - sizeof *h;
    if (memcmp(h->magic, "ODID", 4) || h->version != 1 || !h->records || !h->blocks || h->blocks > body.size / BLOCK || h->countries >= 255) return false;
    for (int i = 0; i < FIELDS; i++) for (int k = 0; k < 4; k++) if (h->classes[i][k] > 24) return false;
    return true;
}
uint32_t ids_count(void) { struct head h; return open(&h) ? h.records : 0; }

/* Entry n of a list: each 16th is whole, the others say how much of the one before they share. */
static bool entry(uint32_t list, uint32_t n, char *out, size_t room) {
    size_t have = 0;
    out[0] = 0;
    if (n >= word(list)) return false;
    uint32_t at = list + word(list + 4 + n / 16 * 4);
    for (uint32_t i = 0; i <= n % 16; i++) {
        uint8_t h[2];                                         /* shared, new */
        if (!get(at, h, 2) || h[0] > 62) return false;
        size_t from = h[0], more = h[1];
        if (from > have && have < room - 1) return false;
        if (from < room - 1) {
            size_t k = more < room - 1 - from ? more : room - 1 - from;
            if (k && !get(at + 2, out + from, (uint32_t)k)) return false;
            out[from + k] = 0;
        }
        have = from + more;
        at += 2 + h[1];
    }
    return true;
}

static struct { uint32_t at, bit, from; uint8_t b[32]; bool failed; } in;      /* a block's bits, some at a time; from: the byte in b[0] */
static uint32_t bits(int n) {
    uint32_t v = 0;
    while (n > 0) {
        uint32_t byte = in.bit / 8;
        int used = (int)(in.bit % 8), take = 8 - used < n ? 8 - used : n;
        if (byte >= BLOCK - 4) { in.failed = true; return 0; }
        if (byte < in.from || byte >= in.from + sizeof in.b) {
            uint32_t left = BLOCK - 4 - byte;
            in.from = byte;
            if (!get(in.at + byte, in.b, left < sizeof in.b ? left : sizeof in.b)) { in.failed = true; return 0; }
        }
        v = v << take | (in.b[byte - in.from] >> (8 - used - take) & ((1u << take) - 1));
        in.bit += (uint32_t)take; n -= take;
    }
    return v;
}
static uint32_t number(const struct head *h, int field) {
    uint32_t c = bits(2), base = 0;
    for (uint32_t i = 0; i < c; i++) base += 1u << h->classes[field][i];
    return base + bits(h->classes[field][c]);
}
static void letters(char *out, size_t room) {
    uint32_t n = bits(8), k = 0;
    while (n-- && !in.failed) { char c = (char)bits(8); if (k + 1 < room) out[k++] = c; }
    out[k] = 0;
}

bool ids_find(uint32_t id, bool nxdn, char call[16], char also[40]) {
    static const uint8_t width[5] = {0, 5, 10, 15, 19};       /* of a callsign's last letters */
    struct head h;
    char tail[16] = "", name[24] = "";
    uint32_t lead = 0, lead_id = 0, name_no = 0, now, n;      /* lead: which of the country's prefixes, from 1 */
    uint8_t b[4], country = 0xFF;
    if (nxdn ? !id || id > 65535 : id < 1000000 || id > 9999999) return false;
    if (!open(&h) || id < word(h.index)) return false;
    uint32_t lo = 0, hi = h.blocks - 1;
    while (lo < hi) { uint32_t m = (lo + hi + 1) / 2; if (word(h.index + 4 * m) <= id) lo = m; else hi = m - 1; }
    if (!get(lo * BLOCK, b, 4) || b[0] != 0xD1) return false;
    memset(&in, 0, sizeof in); in.at = lo * BLOCK + 4; in.from = ~0u - 64;
    now = word(h.index + 4 * lo);
    n = b[2] | (uint32_t)b[3] << 8;
    for (uint32_t i = 0; ; i++) {
        if (i == n) return false;
        if (i) now += number(&h, DELTA);
        uint32_t s = number(&h, CALL);
        if (s == 1) { letters(tail, sizeof tail); lead = 0; }
        else if (s) {
            uint32_t k = bits(3), v = bits(k < 5 ? width[k] : 0);
            if (k > 4) return false;
            lead = s - 1; lead_id = now;
            tail[k] = 0;
            while (k--) { tail[k] = (char)('A' + v % 26); v /= 26; }
        }
        name_no = number(&h, NAME);
        if (!name_no) letters(name, sizeof name);
        if (number(&h, PLACE) == 1) number(&h, OTHER);
        if (in.failed || now > id) return false;
        if (now == id) break;
    }
    if (lead) {
        char s[12];
        if (!get(h.prefix + lead_id / 10000, &country, 1) || country >= h.countries || !entry(word(h.directory + 12u * country), lead - 1, s, sizeof s)) return false;
        snprintf(call, 16, "%s%.4s", s, tail);
    } else snprintf(call, 16, "%s", tail);
    if (name_no) entry(h.names, name_no - 1, name, sizeof name);
    char where[24] = "";
    if (!nxdn && get(h.prefix + id / 10000, &country, 1) && country < h.countries) entry(h.country_names, country, where, sizeof where);
    snprintf(also, 40, "%.23s%s%.14s", name, name[0] && where[0] ? ", " : "", where);
    return call[0];
}
