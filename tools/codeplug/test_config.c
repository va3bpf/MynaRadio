/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* src/codeplug/config.c and ring.c on a model of the whole SPI flash: tests/test_codeplug.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "ring.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint8_t flash[4 << 20], kept[4 << 20];
static long left = -1, steps;
static uint32_t r = 1;
static uint32_t rnd(void) { r ^= r << 13; r ^= r >> 17; return r ^= r << 5; }
static bool power(void) { if (!left) return false; if (left > 0) left--; steps++; return true; }
static uint32_t place(uint32_t a, size_t n) { CHECK(a >= 0x010000 && a + n <= 0x060000); return a; }      /* spiflash.c's guard */
void spiflash_read(uint32_t a, void *to, size_t n) { CHECK(a + n <= sizeof flash); memcpy(to, flash + a, n); }
bool spiflash_erase(uint32_t a) {
    uint8_t *p = flash + place(a, 4096);
    for (int i = 0; i < 4096; i++) { if (!power()) { for (; i < 4096; i++) p[i] |= (uint8_t)rnd(); return false; } p[i] = 0xFF; }
    return true;
}
bool spiflash_program(uint32_t a, const void *from, size_t n) {
    uint8_t *p = flash + place(a, n);
    for (size_t i = 0; i < n; i++) { if (!power()) return false; p[i] &= ((const uint8_t *)from)[i]; }
    return true;
}
void config_lock(bool on) { (void)on; }

const char *text(int id) { (void)id; return "Hotspot"; }       /* ui/text.c's */

static void fresh(void) {
    CHECK(settings.ch[0].hz == 433450000 && settings.ch[0].memory == 1 && settings.ch[0].tg == 9 && !strcmp(settings.ch[1].name, "2 m calling") && settings.ch[2].memory == 3 && settings.volume == 9 && settings.bright == 10 && !settings.id && !settings.nxdn && !settings.call[0] && settings.gps && settings.offset == NO_OFFSET && !settings.language[0] && config_count(CP_CHANNEL) == 3 && channel_next(0, 1) == 1);
}

int main(void) {
    for (size_t i = 0; i < sizeof flash; i++) flash[i] = (uint8_t)rnd();      /* stock's */
    memcpy(kept, flash, sizeof flash);
    config_load(); fresh();                                   /* a new radio */
    CHECK(!memcmp(flash, kept, 0x10000) && !memcmp(flash + 0x60000, kept + 0x60000, sizeof flash - 0x60000));
    config_load(); fresh();                                   /* the second start */
    CHECK(config_save()); steps = 0; CHECK(config_save() && !steps);      /* nothing changed: nothing is written */
    settings.volume = 3; strcpy(settings.language, "pt-BR"); CHECK(config_save()); config_load(); CHECK(settings.volume == 3 && settings.bright == 10 && !strcmp(settings.language, "pt-BR"));
    settings.offset = -20; settings.gps = false; CHECK(config_save()); config_load(); CHECK(settings.offset == -20 && !settings.gps); settings.offset = 0; CHECK(config_save()); config_load(); CHECK(!settings.offset); settings.offset = NO_OFFSET; settings.gps = true; CHECK(config_save()); config_load(); CHECK(settings.offset == NO_OFFSET);
    strcpy(settings.language, "en"); CHECK(config_save()); config_load(); CHECK(!settings.language[0]);
    /* the power goes at the first start: the next one finishes it */
    memcpy(flash, kept, sizeof flash); steps = 0; config_load(); long all = steps;
    for (long k = 0; k < all; k += 41) {
        memcpy(flash, kept, sizeof flash); memset(&settings, 0, sizeof settings);
        left = k; config_load(); left = -1;
        memset(&settings, 0, sizeof settings);
        config_load(); fresh();
    }

    for (unsigned i = 1; i <= 3; i++) { settings.ch[i - 1].memory = 0; CHECK(channel_delete(i)); }
    CHECK(config_save() && !config_count(CP_CHANNEL) && !channel_next(0, 1)); config_load(); CHECK(!config_count(CP_CHANNEL));      /* deleted: they don't come back */

    /* channels: what a struct chan does not have stays */
    struct cp_channel x = {.name = "Full", .rx_hz = 439000000, .tx_hz = 434000000, .mode = CP_MODE_DMR, .flags = CP_CHANNEL_SCAN_SKIP | CP_CHANNEL_VOX, .tot_15s = 8, .station = 2, .rx_group = 3,
        .tx_tone = CP_TONE_DCS_N | 023, .own.dmr = {.colour = 8, .slot = 2, .admit = CP_ADMIT_COLOUR}}, y;
    struct chan c;
    CHECK(cp_write(CP_CHANNEL, 10, &x)); config_again();
    CHECK(channel_get(10, &c) && c.code == 7 && c.slot == 2 && !c.tone && c.shift == -5000000 && c.power && c.squelch == 3 && c.step == 4 && c.memory == 10);
    CHECK(channel_put(10, &c)); cp_read(CP_CHANNEL, 10, &y); CHECK(!memcmp(&x, &y, sizeof x));      /* nothing changed: the same to the byte */
    c.squelch = 0; c.tg = 302; c.power = 0; CHECK(channel_put(10, &c)); cp_read(CP_CHANNEL, 10, &y);
    CHECK(y.squelch == 1 && y.contact && y.flags == (CP_CHANNEL_SCAN_SKIP | CP_CHANNEL_VOX | CP_CHANNEL_RX_ONLY) && y.tx_tone == x.tx_tone && y.station == 2 && y.own.dmr.admit == CP_ADMIT_COLOUR);
    CHECK(channel_get(10, &c) && c.squelch == 0 && c.tg == 302 && !c.power);
    /* every code, and 0 is a code */
    static const struct { uint8_t mode; uint16_t code; } codes[] = {{MODE_DMR, 0}, {MODE_DMR, 15}, {MODE_P25, 0}, {MODE_P25, 0xFFF}, {MODE_NXDN48, 0}, {MODE_NXDN96, 63}, {MODE_M17, 0}, {MODE_M17, 15}, {MODE_YSF, 0}, {MODE_YSF, 1}};
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; i++) {
        struct chan a = {.hz = 435000000, .mode = codes[i].mode, .code = codes[i].code, .step = 8, .squelch = 9, .power = 1}, b;
        CHECK(channel_put(20, &a) && channel_get(20, &b) && b.code == a.code && b.mode == a.mode && b.step == 8 && b.squelch == 9);
    }
    CHECK(channel_delete(20) && !channel_get(20, &c) && !channel_delete(20));

    /* contacts */
    struct cp_contact p[] = {{.name = "Worldwide", .number = 91, .kind = CP_CONTACT_KIND_GROUP}, {.name = "John", .number = 1234567, .kind = CP_CONTACT_KIND_PRIVATE}, {.name = "All", .kind = CP_CONTACT_KIND_ALL},
        {.name = "P25 only", .number = 91, .kind = CP_CONTACT_KIND_GROUP, .modes = 1 << MODE_P25}, {.name = "Call", .kind = CP_CONTACT_KIND_CALLSIGN, .call = "N0CALL"}};
    for (unsigned i = 0; i < 5; i++) CHECK(cp_write(CP_CONTACT, 100 + i, &p[i]));
    config_again();
    c = (struct chan){.hz = 435000000, .mode = MODE_DMR};
    CHECK(contact_find(91, CP_CONTACT_KIND_GROUP, MODE_DMR) == 100 && contact_find(1234567, CP_CONTACT_KIND_PRIVATE, MODE_DMR) == 101 && !contact_find(1234567, CP_CONTACT_KIND_GROUP, MODE_DMR) && !contact_find(0, CP_CONTACT_KIND_GROUP, MODE_DMR));
    CHECK(contact_use(101, &c) && c.alone && c.tg == 1234567 && contact_of(&c) == 101 && contact_use(102, &c) && !c.alone && c.tg == 16777215 && contact_of(&c) == 102);
    CHECK(!contact_use(103, &c) && !contact_use(104, &c) && !contact_use(105, &c));
    c.mode = MODE_P25; CHECK(contact_use(103, &c) && !contact_use(101, &c)); c.mode = MODE_FM; CHECK(!contact_use(100, &c) && !contact_of(&c));
    c = (struct chan){.hz = 435000000, .mode = MODE_DMR, .tg = 1234567, .alone = true}; CHECK(channel_put(30, &c) && channel_get(30, &c) && c.alone && c.tg == 1234567);

    /* zones: round, past empty and deleted ones */
    for (unsigned n = 40; n < 45; n++) { c = (struct chan){.hz = 435000000 + n, .mode = MODE_FM}; CHECK(channel_put(n, &c)); }
    struct cp_zone z = {.name = "One", .channels = {42, 999, 40, 44}};
    CHECK(cp_write(CP_ZONE, 7, &z)); config_again();
    CHECK(config_count(CP_ZONE) == 1 && config_nth(CP_ZONE, 0) == 7 && !config_nth(CP_ZONE, 1) && config_row(CP_ZONE, 7) == 0);
    settings.zone = 7;
    CHECK(channel_next(42, 1) == 40 && channel_next(40, 1) == 44 && channel_next(44, 1) == 42 && channel_next(42, -1) == 44 && channel_next(0, 1) == 42 && channel_next(0, -1) == 44 && channel_next(41, 1) == 42);
    CHECK(zone_add(7, 41) && zone_add(7, 41) && channel_next(44, 1) == 41 && channel_delete(40) && channel_next(42, 1) == 44 && !zone_has(7, 40) && zone_has(0, 41) && !zone_has(0, 40));
    for (unsigned n = 200; zone_add(7, n); n++) CHECK(n < 300);
    settings.zone = 0; CHECK(channel_next(10, 1) == 30 && channel_next(44, 1) == 10 && channel_next(10, -1) == 44);
    settings.zone = 99; CHECK(config_save()); config_load(); CHECK(settings.zone == 0);      /* a zone that is gone */

    /* A shows a channel; the software changes it, then empties it */
    channel_get(41, &settings.ch[0]); CHECK(config_save());
    CHECK(cp_read(CP_CHANNEL, 41, &y)); y.rx_hz = 436000000; CHECK(cp_write(CP_CHANNEL, 41, &y)); config_load(); CHECK(settings.ch[0].hz == 436000000 && settings.ch[0].memory == 41);
    memset(&y, 0, sizeof y); CHECK(cp_write(CP_CHANNEL, 41, &y)); config_again(); CHECK(!settings.ch[0].memory && settings.ch[0].hz == 436000000);

    /* a write over the cable that is cut off is known at the next start, whatever else is stored; the other settings stay */
    CHECK(!config_partial && config_begin() && config_partial); config_load(); CHECK(config_partial && config_save()); config_again(); CHECK(config_partial);
    { uint8_t v = settings.volume; CHECK(config_end() && config_partial); config_again(); CHECK(!config_partial && settings.volume == v); config_load(); CHECK(!config_partial); }

    /* the ring: thousands, each found again; cut at every byte */
    uint32_t v[40], w[40], last = 0;
    for (uint32_t i = 1; i <= 3000; i++) { v[0] = i; CHECK(ring_save(v, sizeof v)); if (i % 7 == 0) CHECK(ring_load(w, sizeof w) == sizeof w && w[0] == i); last = i; }
    for (long k = 0; k < 4096 + 200; k++) for (int at = 0; at < 1; at++) {
        while (rnd() % 3) { v[0] = ++last; CHECK(ring_save(v, sizeof v)); }
        v[0] = last + 1; left = k; bool done = ring_save(v, sizeof v); left = -1;
        CHECK(ring_load(w, sizeof w) == sizeof w && (w[0] == last + 1 || (!done && w[0] == last)));
        last = w[0];
    }
    printf("ok\n");
    return 0;
}
