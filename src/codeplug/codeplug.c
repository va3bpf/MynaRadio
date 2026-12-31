/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "codeplug.h"

void spiflash_read(uint32_t addr, void *buf, size_t n);       /* drivers/spiflash.c; on the PC tools/codeplug/test.c */
bool spiflash_erase(uint32_t a);
bool spiflash_program(uint32_t a, const void *buf, size_t n);

struct head { uint32_t magic; uint8_t table, page, version, words; uint32_t sequence, crc; };      /* crc: of the rest and the content */
_Static_assert(sizeof(struct head) == 16 && CP_CONTENT + sizeof(struct head) == 4096, "");
#define MAGIC 0x50395442u                                     /* "BT9P" */
#define NONE  0xFF
#define ADDRESS(sector) (CP_BASE + 4096u * (sector))
_Static_assert(CP_SECTORS <= 64, "`bad` has a bit for each");

static const struct table { uint8_t id; uint16_t size, count; uint8_t per_page, pages, first; } tables[] = {
#define X(id, size, count, per_page, pages, first) {id, size, count, per_page, pages, first},
    CP_TABLES(X)
#undef X
};
static uint8_t at[CP_PAGES];                                  /* the sector of each page */
static uint8_t last;                                          /* written: the next one is looked for from there, so all take turns */
static uint32_t sequence;                                     /* the highest there is */
static struct { bool open; uint8_t sector, key; uint16_t n; uint32_t crc; struct head head; } w;

static uint32_t sum(uint32_t c, const void *data, unsigned n) {
    static const uint32_t t[16] = {0, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    for (const uint8_t *p = data; n--; ) { c ^= *p++; c = c >> 4 ^ t[c & 15]; c = c >> 4 ^ t[c & 15]; }
    return c;
}

static const struct table *table(unsigned id) {
    for (unsigned i = 0; i < sizeof tables / sizeof *tables; i++) if (tables[i].id == id) return &tables[i];
    return 0;
}
/* Which of all pages this is a header of; NONE: of none that we know. */
static uint8_t key_of(const struct head *h) {
    const struct table *t = h->magic == MAGIC ? table(h->table) : 0;
    return t && h->page < t->pages && h->words == t->size / 4 ? (uint8_t)(t->first + h->page) : NONE;
}
static bool whole(unsigned sector) {
    struct head h;
    uint8_t b[128];
    spiflash_read(ADDRESS(sector), &h, sizeof h);
    uint32_t c = sum(~0u, &h, offsetof(struct head, crc));
    for (unsigned i = sizeof h, n; i < 4096; i += n) {
        n = 4096 - i < sizeof b ? 4096 - i : sizeof b;
        spiflash_read(ADDRESS(sector) + i, b, n);
        c = sum(c, b, n);
    }
    return ~c == h.crc;
}

int cp_load(void) {
    uint64_t bad = 0;                                         /* looks like a page and is none */
    int found;
    w.open = false;
    for (bool again = true; again; ) {
        again = false;
        found = 0;
        sequence = 0;
        last = CP_SECTORS - 1;
        memset(at, NONE, sizeof at);
        for (unsigned s = 0; s < CP_SECTORS; s++) {
            struct head h, other;
            spiflash_read(ADDRESS(s), &h, sizeof h);
            uint8_t k = key_of(&h);
            if (k == NONE || bad >> s & 1) continue;
            if (h.sequence > sequence) { sequence = h.sequence; last = (uint8_t)s; }
            if (at[k] != NONE) {
                spiflash_read(ADDRESS(at[k]), &other, sizeof other);
                if (other.sequence > h.sequence) continue;
            }
            at[k] = (uint8_t)s;
        }
        for (unsigned k = 0; k < CP_PAGES; k++) if (at[k] != NONE) {
            if (whole(at[k])) found++; else { bad |= 1ull << at[k]; again = true; }
        }
    }
    return found;
}

unsigned cp_count(enum cp_table t) { const struct table *i = table(t); return i ? i->count : 0; }

static void content(uint8_t key, unsigned from, void *to, unsigned n) {
    if (at[key] == NONE) memset(to, 0, n); else spiflash_read(ADDRESS(at[key]) + sizeof(struct head) + from, to, n);
}
bool cp_page_read(enum cp_table t, unsigned page, unsigned from, void *to, unsigned n) {
    const struct table *i = table(t);
    if (!i || page >= i->pages || from > CP_CONTENT || n > CP_CONTENT - from) return false;
    content((uint8_t)(i->first + page), from, to, n);
    return true;
}

static bool open(uint8_t key, struct head h) {
    w.open = false;
    unsigned s = last;
    for (unsigned tried = 0; ; tried++) {                     /* the next sector that holds no page in use */
        if (tried == CP_SECTORS) return false;
        s = (s + 1) % CP_SECTORS;
        if (!memchr(at, (int)s, sizeof at)) break;
    }
    last = (uint8_t)s;                                        /* if this one fails the next try takes another */
    if (!spiflash_erase(ADDRESS(s))) return false;
    h.magic = MAGIC; h.version = CP_VERSION; h.sequence = sequence + 1; h.crc = 0;
    w.head = h; w.key = key; w.sector = (uint8_t)s; w.n = 0;
    w.crc = sum(~0u, &h, offsetof(struct head, crc));
    return w.open = true;
}
bool cp_page_open(enum cp_table t, unsigned page) {
    const struct table *i = table(t);
    return i && page < i->pages && open((uint8_t)(i->first + page), (struct head){.table = i->id, .page = (uint8_t)page, .words = (uint8_t)(i->size / 4)});
}
bool cp_page_add(const void *data, unsigned n) {
    if (!w.open || n > CP_CONTENT - w.n || !spiflash_program(ADDRESS(w.sector) + sizeof w.head + w.n, data, n)) return w.open = false;
    w.crc = sum(w.crc, data, n);
    w.n = (uint16_t)(w.n + n);
    return true;
}
bool cp_page_close(void) {
    bool ok = w.open && w.n == CP_CONTENT;
    w.open = false;
    w.head.crc = ~w.crc;
    if (!ok || !spiflash_program(ADDRESS(w.sector), &w.head, sizeof w.head)) return false;
    struct head h;
    spiflash_read(ADDRESS(w.sector), &h, sizeof h);
    if (memcmp(&h, &w.head, sizeof h) || !whole(w.sector)) {
        /* It must not count at the next start, when the caller was told that the old one stays. */
        spiflash_erase(ADDRESS(w.sector));
        return false;
    }
    sequence++;
    at[w.key] = w.sector;
    return true;
}

/* From the page as it is into the one being written. */
static bool copy(unsigned from, unsigned to) {
    uint8_t b[128];
    for (unsigned n; from < to; from += n) {
        n = to - from < sizeof b ? to - from : sizeof b;
        content(w.key, from, b, n);
        if (!cp_page_add(b, n)) return false;
    }
    return true;
}
static bool zeros(unsigned n) {
    static const uint8_t none[64];
    for (unsigned k; n; n -= k) { k = n < sizeof none ? n : sizeof none; if (!cp_page_add(none, k)) return false; }
    return true;
}
static bool same(uint8_t key, unsigned from, const void *data, unsigned n) {
    uint8_t b[64];
    for (unsigned i = 0, k; i < n; i += k) {
        k = n - i < sizeof b ? n - i : sizeof b;
        content(key, from + i, b, k);
        if (memcmp(b, (const uint8_t *)data + i, k)) return false;
    }
    return true;
}

bool cp_read(enum cp_table t, unsigned number, void *record) {
    const struct table *i = table(t);
    if (!i || !i->size) return false;
    if (!number || number > i->count) { memset(record, 0, i->size); return false; }
    number--;
    content((uint8_t)(i->first + number / i->per_page), number % i->per_page * i->size, record, i->size);
    return true;
}
bool cp_peek(enum cp_table t, unsigned number, unsigned from, void *to, unsigned n) {
    const struct table *i = table(t);
    if (!i || !number || number > i->count || from + n > i->size) { memset(to, 0, n); return false; }
    number--;
    content((uint8_t)(i->first + number / i->per_page), number % i->per_page * i->size + from, to, n);
    return true;
}
bool cp_write(enum cp_table t, unsigned number, const void *record) {
    const struct table *i = table(t);
    if (!i || !number || number > i->count) return false;     /* the settings have none */
    number--;
    unsigned page = number / i->per_page, from = number % i->per_page * i->size;
    if (same((uint8_t)(i->first + page), from, record, i->size)) return true;
    return cp_page_open(t, page) && copy(0, from) && cp_page_add(record, i->size) && copy(from + i->size, CP_CONTENT) && cp_page_close();
}

/* The settings' page: u16 key, u8 size, the value; and so on, up to a key of 0. */
struct entry { unsigned from, size; uint16_t key; };         /* from: its value's place */
static bool next(struct entry *e) {
    uint8_t b[3];
    unsigned p = e->from + e->size;
    if (p + 3 > CP_CONTENT) return false;
    content(table(CP_SETTINGS)->first, p, b, 3);
    e->key = (uint16_t)(b[0] | b[1] << 8); e->size = b[2]; e->from = p + 3;
    return e->key && e->from + e->size <= CP_CONTENT;
}
int cp_get(uint16_t key, void *value, unsigned room) {
    for (struct entry e = {0}; next(&e); ) if (e.key == key) {
        content(table(CP_SETTINGS)->first, e.from, value, e.size < room ? e.size : room);
        return (int)e.size;
    }
    return -1;
}
static bool put(uint16_t key, const void *value, uint8_t size) {
    uint8_t b[3] = {(uint8_t)key, (uint8_t)(key >> 8), size};
    return cp_page_add(b, 3) && (!size || cp_page_add(value, size));
}
bool cp_set(const struct cp_setting *s, int n) {
    uint8_t key = table(CP_SETTINGS)->first;
    bool new = false;
    for (int i = 0; i < n; i++) {
        struct entry e = {0};
        bool there = false;
        if (!s[i].key) return false;
        while (!there && next(&e)) there = e.key == s[i].key;
        if (s[i].size ? !there || e.size != s[i].size || !same(key, e.from, s[i].value, e.size) : there) new = true;
    }
    if (!new) return true;
    if (!cp_page_open(CP_SETTINGS, 0)) return false;
    for (struct entry e = {0}; next(&e); ) {                  /* the others, whether we know them or not */
        bool ours = false;
        for (int i = 0; i < n; i++) if (s[i].key == e.key) ours = true;
        if (!ours && !copy(e.from - 3, e.from + e.size)) return false;
    }
    for (int i = 0; i < n; i++) if (s[i].size && !put(s[i].key, s[i].value, s[i].size)) return false;
    return zeros(CP_CONTENT - w.n) && cp_page_close();
}
