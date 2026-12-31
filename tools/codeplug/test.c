/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* src/codeplug on a model of the flash whose power goes at every byte: tests/test_codeplug.py.
   test cut FROM STEP: every STEP-th byte from FROM on; test other; test image FILE: a flash with known records. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "codeplug.h"

#define SIZE (CP_SECTORS * 4096u)
static uint8_t flash[SIZE];
static long left = -1;                                       /* bytes until the power goes; -1: it stays */
static long steps;                                           /* bytes erased and programmed */
static int spoil;                                            /* the next programs lose a bit */
static unsigned erased[CP_SECTORS];
static uint32_t r = 1;
static uint32_t rnd(void) { r ^= r << 13; r ^= r >> 17; return r ^= r << 5; }
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static bool power(void) { if (!left) return false; if (left > 0) left--; steps++; return true; }
static uint32_t place(uint32_t a, size_t n) {                /* nothing outside our area, ever */
    CHECK(a >= CP_BASE && a - CP_BASE + n <= SIZE);
    return a - CP_BASE;
}
void spiflash_read(uint32_t a, void *to, size_t n) { memcpy(to, flash + place(a, n), n); }
bool spiflash_erase(uint32_t a) {
    uint8_t *p = flash + place(a, 4096);
    CHECK(a % 4096 == 0);
    if (left) erased[(a - CP_BASE) / 4096]++;
    for (int i = 0; i < 4096; i++) {
        if (!power()) { for (int k = rnd() & 1 ? 0 : i; k < 4096; k++) p[k] |= (uint8_t)rnd(); return false; }      /* all of it is on its way at once */
        p[i] = 0xFF;
    }
    return true;
}
bool spiflash_program(uint32_t a, const void *from, size_t n) {
    uint8_t *p = flash + place(a, n);
    const uint8_t *b = from;
    for (size_t i = 0; i < n; i++) {
        if (!power()) { for (size_t k = i; k < n && (a + k) / 256 == (a + i) / 256; k++) p[k] &= b[k] | (uint8_t)(rnd() & rnd()); return false; }      /* 256 bytes are programmed at once */
        CHECK((p[i] & b[i]) == b[i]);                        /* it was erased */
        p[i] &= b[i];
        if (spoil && !--spoil) p[i] ^= 1;
    }
    return true;
}

/* Everything the codeplug says, as one array: tables' pages, unwritten ones as zeros. */
static uint8_t before[CP_PAGES][CP_CONTENT], after[CP_PAGES][CP_CONTENT], now[CP_PAGES][CP_CONTENT];
static void all(uint8_t to[CP_PAGES][CP_CONTENT]) {
    int k = 0;
#define X(id, size, count, per, pages, first) for (unsigned p = 0; p < pages; p++) CHECK(cp_page_read(id, p, 0, to[k++], CP_CONTENT));
    CP_TABLES(X)
#undef X
    CHECK(k == CP_PAGES);
}

static struct cp_channel channel(unsigned n, uint32_t seed) {
    struct cp_channel c = {.rx_hz = 430000000 + n * 12500 + seed, .tx_hz = 435000000, .mode = CP_MODE_DMR, .contact = (uint16_t)n};
    snprintf(c.name, sizeof c.name, "信道 %u", n);
    c.own.dmr.colour = (uint8_t)(n % 16 + 1);
    return c;
}
static bool change(int kind) {                               /* one change of each sort */
    static uint8_t page[CP_CONTENT];
    struct cp_channel c = channel(70, 7);
    uint8_t v = 9;
    const char *zh = "zh";
    switch (kind) {
    case 0: return cp_write(CP_CHANNEL, 70, &c);             /* in a page that is there */
    case 1: return cp_write(CP_CHANNEL, 999, &c);            /* in one that is not */
    case 2: return cp_set((struct cp_setting[]){{CP_KEY_VOLUME, 1, &v}, {CP_KEY_LANGUAGE, 2, zh}, {CP_KEY_BEEP, 0, 0}}, 3);
    default:
        for (unsigned i = 0; i < sizeof page; i++) page[i] = (uint8_t)(i * 7 % 251);
        return cp_page_open(CP_CONTACT, 3) && cp_page_add(page, 1000) && cp_page_add(page + 1000, sizeof page - 1000) && cp_page_close();
    }
}

static void fill(void) {
    memset(flash, 0xA5, sizeof flash);                       /* stock's voices were there */
    CHECK(cp_load() == 0);
    struct cp_channel c;
    CHECK(cp_read(CP_CHANNEL, 1, &c) && !c.mode && !c.name[0]);
    for (unsigned n = 1; n <= 130; n++) { c = channel(n, 0); CHECK(cp_write(CP_CHANNEL, n, &c)); }
    struct cp_contact p = {.name = "Worldwide", .number = 91, .kind = CP_CONTACT_KIND_GROUP};
    CHECK(cp_write(CP_CONTACT, 1, &p) && cp_write(CP_CONTACT, 1000, &p));
    uint8_t v = 5;
    CHECK(cp_set(&(struct cp_setting){CP_KEY_VOLUME, 1, &v}, 1) && cp_set(&(struct cp_setting){CP_KEY_BEEP, 1, &v}, 1));
    CHECK(cp_set(&(struct cp_setting){999, 3, "new"}, 1));    /* a newer version's */
}

static void cut(long from, long step) {
    static uint8_t start[SIZE];
    static const char *const names[] = {"a channel", "a channel on a new page", "settings", "a whole page"};
    fill();
    memcpy(start, flash, SIZE);
    for (int kind = 0; kind < 4; kind++) {
        memcpy(flash, start, SIZE);
        cp_load(); all(before);
        steps = 0; CHECK(change(kind)); all(after);
        CHECK(memcmp(before, after, sizeof before));
        long n = steps, olds = 0, news = 0;
        cp_load(); all(now); CHECK(!memcmp(now, after, sizeof now));
        for (long k = from; k < n; k += step) {
            memcpy(flash, start, SIZE);
            cp_load();
            left = k; bool said = change(kind); left = -1;
            CHECK(!said);                                    /* it can't say that it is done */
            cp_load(); all(now);                             /* the power is back */
            bool old = !memcmp(now, before, sizeof now), new = !memcmp(now, after, sizeof now);
            CHECK(old || new);
            olds += old; news += new;
            CHECK(change(kind)); all(now);                   /* and it can be done again */
            CHECK(!memcmp(now, after, sizeof now));
            cp_load(); all(now); CHECK(!memcmp(now, after, sizeof now));
        }
        printf("%s: %ld bytes, %ld cuts: %ld the old, %ld the new\n", names[kind], n, olds + news, olds, news);
    }
}

static void other(void) {
    fill();
    struct cp_channel c, d;
    /* a page goes bad later: the one before it is used, the others stay */
    c = channel(5, 1); CHECK(cp_write(CP_CHANNEL, 5, &c));
    c = channel(5, 2); CHECK(cp_write(CP_CHANNEL, 5, &c));
    for (unsigned s = 0; s < CP_SECTORS; s++) if (!memcmp(flash + s * 4096 + 16 + 4 * 64, &c, sizeof c)) flash[s * 4096 + 3000] ^= 4;
    cp_load();
    CHECK(cp_read(CP_CHANNEL, 5, &d) && d.rx_hz == channel(5, 1).rx_hz);
    CHECK(cp_read(CP_CHANNEL, 100, &d) && d.rx_hz == channel(100, 0).rx_hz);
    /* the flash does not keep what is written: said, and the old one stays, now and after a start */
    d = channel(5, 3);
    for (int k = 1; k < 4096; k += 37) {
        spoil = k; CHECK(!cp_write(CP_CHANNEL, 5, &d)); spoil = 0;
        CHECK(cp_read(CP_CHANNEL, 5, &c) && c.rx_hz == channel(5, 1).rx_hz);
        if (k % 5 == 0) { cp_load(); CHECK(cp_read(CP_CHANNEL, 5, &c) && c.rx_hz == channel(5, 1).rx_hz); }
    }
    /* what is out of range */
    CHECK(!cp_read(CP_CHANNEL, 0, &c) && !c.rx_hz && !cp_read(CP_CHANNEL, 1001, &c) && !cp_write(CP_CHANNEL, 0, &c) && !cp_write(CP_CHANNEL, 1001, &c));
    CHECK(!cp_write(CP_SETTINGS, 1, &c) && !cp_write(99, 1, &c) && !cp_page_open(CP_CHANNEL, 16) && !cp_page_read(CP_CHANNEL, 0, 4000, &c, 200));
    CHECK(cp_page_open(CP_CHANNEL, 0) && !cp_page_close());   /* cut short */
    CHECK(cp_read(CP_CHANNEL, 7, &c) && c.rx_hz == channel(7, 0).rx_hz);
    /* a key of a newer version survives, one page is all there is, and what is the same is not written */
    char b[8] = "";
    CHECK(cp_get(999, b, sizeof b) == 3 && !strcmp(b, "new") && cp_get(1000, b, sizeof b) == -1);
    static uint8_t big[255];
    int fits = 0;
    while (cp_set(&(struct cp_setting){(uint16_t)(2000 + fits), 255, big}, 1)) fits++;
    CHECK(fits == 15 && cp_get(999, b, sizeof b) == 3 && cp_get(2014, big, 1) == 255);
    steps = 0; c = channel(7, 0); CHECK(cp_write(CP_CHANNEL, 7, &c) && cp_set(&(struct cp_setting){999, 3, "new"}, 1) && !steps);
    /* every page there is, and thousands of changes: all sectors wear alike */
    fill();
#define X(id, size, count, per, pages, first) for (unsigned n = 1; n <= count; n += per) { uint8_t e[256] = {1}; CHECK(cp_write(id, n, e)); }
    CP_TABLES(X)
#undef X
    CHECK(cp_load() == CP_PAGES);
    memset(erased, 0, sizeof erased);
    for (uint32_t i = 0; i < 4000; i++) {
        unsigned n = i % 3 ? 5 : 1 + rnd() % 1000;
        c = channel(n, 1000 + i); CHECK(cp_write(CP_CHANNEL, n, &c));
        if (i % 97 == 0) cp_load();
        CHECK(cp_read(CP_CHANNEL, n, &d) && !memcmp(&c, &d, sizeof c));
    }
    unsigned most = 0, used = 0;
    for (unsigned s = 0; s < CP_SECTORS; s++) { if (erased[s] > most) most = erased[s]; if (erased[s]) used++; }
    printf("4000 changes with all pages full: %u sectors took turns, the most used one %u times\n", used, most);
    CHECK(most < 4000 / 18 * 2);
    /* rubbish: it is not taken for pages, and nothing is written outside (place() checks) */
    for (int i = 0; i < 200; i++) {
        for (unsigned k = 0; k < SIZE; k += 4) { uint32_t v = rnd(); memcpy(flash + k, &v, 4); }
        for (unsigned s = 0; s < CP_SECTORS; s++) { memcpy(flash + s * 4096, "BT9P", 4); flash[s * 4096 + 4] %= 13; flash[s * 4096 + 5] %= 20; if (i & 1) flash[s * 4096 + 7] = 16; }
        CHECK(cp_load() == 0);
        c = channel(1, 0); CHECK(cp_write(CP_CHANNEL, 1, &c)); cp_load();
        CHECK(cp_read(CP_CHANNEL, 1, &d) && !memcmp(&c, &d, sizeof c));
    }
    printf("ok\n");
}

static void image(const char *file) {                        /* for the JavaScript side */
    fill();
    struct cp_channel c = {.name = "本地中继", .rx_hz = 439000000, .tx_hz = 434000000, .mode = CP_MODE_P25, .flags = CP_CHANNEL_RX_ONLY | CP_CHANNEL_VOX, .step = CP_STEP_12_5,
        .rx_tone = CP_TONE_CTCSS | 885, .tx_tone = CP_TONE_DCS_I | 023, .contact = 1, .station = 2, .squelch = 1};
    c.own.p25.nac = 0x293 + 1;
    CHECK(cp_write(CP_CHANNEL, 2, &c));
    struct cp_zone z = {.name = "Home", .channels = {2, 1, 130}};
    CHECK(cp_write(CP_ZONE, 1, &z) && cp_set(&(struct cp_setting){CP_KEY_LANGUAGE, 2, "zh"}, 1));
    FILE *f = fopen(file, "wb");
    CHECK(f && fwrite(flash, 1, SIZE, f) == SIZE);
    fclose(f);
}
int main(int n, char **v) {
    if (n > 3 && !strcmp(v[1], "cut")) cut(atol(v[2]), atol(v[3]));
    else if (n > 2 && !strcmp(v[1], "image")) image(v[2]);
    else other();
    return 0;
}
