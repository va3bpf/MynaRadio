/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "ctcss.h"
#include "ring.h"

void spiflash_read(uint32_t addr, void *buf, size_t n);

struct settings settings;
volatile bool config_partial;
#define ALL_CALL 16777215u

/* ---- which numbers are in use ---- */
#define WORDS 32
static struct { uint32_t bits[WORDS]; uint16_t count; } used[4];      /* by the table's number; [0] none */
_Static_assert(CP_CHANNEL == 1 && CP_CONTACT == 2 && CP_ZONE == 3, "");
static bool there(enum cp_table t, unsigned n) { return n && n <= 32 * WORDS && used[t].bits[(n - 1) / 32] >> (n - 1) % 32 & 1; }
static void mark(enum cp_table t, unsigned n, bool on) {
    if (there(t, n) == on) return;
    used[t].bits[(n - 1) / 32] ^= 1u << (n - 1) % 32;
    used[t].count = (uint16_t)(used[t].count + (on ? 1 : -1));
}
static void look(enum cp_table t, unsigned from) {            /* the byte that is 0 in an empty record */
    memset(&used[t], 0, sizeof used[t]);
    for (unsigned n = 1; n <= cp_count(t); n++) { uint8_t b; cp_peek(t, n, from, &b, 1); if (b) mark(t, n, true); }
}
int config_count(enum cp_table t) { return used[t].count; }
unsigned config_nth(enum cp_table t, int row) {
    if (row < 0) return 0;
    for (unsigned w = 0; w < WORDS; w++) {
        uint32_t b = used[t].bits[w];
        int k = __builtin_popcount(b);
        if (row >= k) { row -= k; continue; }
        while (row--) b &= b - 1;
        return 32 * w + (unsigned)__builtin_ctz(b) + 1;
    }
    return 0;
}
int config_row(enum cp_table t, unsigned number) {
    int row = 0;
    if (!there(t, number)) return 0;
    for (unsigned n = 1; n < number; n++) row += there(t, n);
    return row;
}
void config_name(enum cp_table t, unsigned number, char s[25]) { cp_peek(t, number, 0, s, 24); s[24] = 0; }
_Static_assert(!offsetof(struct cp_channel, name) && !offsetof(struct cp_contact, name) && !offsetof(struct cp_zone, name), "");

/* ---- contacts ---- */
static bool calls(int mode) { return mode == MODE_DMR || mode == MODE_P25 || mode == MODE_NXDN48 || mode == MODE_NXDN96; }      /* by number */
bool contact_get(unsigned number, struct person *p) {
    struct cp_contact c;
    memset(p, 0, sizeof *p);
    if (!there(CP_CONTACT, number) || !cp_read(CP_CONTACT, number, &c)) return false;
    memcpy(p->name, c.name, sizeof c.name);
    p->number = c.kind == CP_CONTACT_KIND_ALL ? ALL_CALL : c.number; p->kind = c.kind; p->modes = c.modes;
    return true;
}
unsigned contact_find(uint32_t number, uint8_t kind, uint8_t mode) {
    for (unsigned n = 1; number && n <= cp_count(CP_CONTACT); n++) if (there(CP_CONTACT, n)) {
        struct { uint32_t number; uint8_t kind, slot; uint16_t modes; } c;
        _Static_assert(sizeof c == 8 && offsetof(struct cp_contact, kind) == offsetof(struct cp_contact, number) + 4 && offsetof(struct cp_contact, modes) == offsetof(struct cp_contact, number) + 6, "");
        cp_peek(CP_CONTACT, n, offsetof(struct cp_contact, number), &c, sizeof c);
        if ((c.number == number || kind == CP_CONTACT_KIND_ALL) && c.kind == kind && (!c.modes || c.modes >> mode & 1)) return n;
    }
    return 0;
}
bool contact_use(unsigned number, struct chan *c) {
    struct person p;
    if (!calls(c->mode) || !contact_get(number, &p) || p.kind == CP_CONTACT_KIND_CALLSIGN || (p.modes && !(p.modes >> c->mode & 1))) return false;
    if (c->mode != MODE_DMR && (p.number > 65535 || p.kind != CP_CONTACT_KIND_GROUP)) return false;
    c->tg = p.number; c->alone = p.kind == CP_CONTACT_KIND_PRIVATE;
    return true;
}
static uint8_t kind_of(const struct chan *c) { return c->alone ? CP_CONTACT_KIND_PRIVATE : c->tg == ALL_CALL ? CP_CONTACT_KIND_ALL : CP_CONTACT_KIND_GROUP; }
unsigned contact_of(const struct chan *c) { return calls(c->mode) ? contact_find(c->tg, kind_of(c), c->mode) : 0; }
/* A number that was typed gets a contact when its channel is stored. */
static unsigned contact_for(const struct chan *c) {
    uint8_t kind = kind_of(c);
    unsigned n = contact_of(c);
    if (n || !c->tg) return n;
    for (n = 1; n <= cp_count(CP_CONTACT); n++) if (!there(CP_CONTACT, n)) {
        struct cp_contact p = {.number = c->tg, .kind = kind};
        snprintf(p.name, sizeof p.name, c->alone ? "%lu" : "TG %lu", (unsigned long)c->tg);
        if (!cp_write(CP_CONTACT, n, &p)) return 0;
        mark(CP_CONTACT, n, true);
        return n;
    }
    return 0;
}

/* ---- a channel's record and what the firmware has of it ---- */
static uint8_t tone_of(uint16_t t) {                          /* DCS is not made or heard yet: none */
    if ((t & CP_TONE_KIND) == CP_TONE_CTCSS) for (int i = 1; i <= CTCSS_TONES; i++) if (ctcss_hz[i] == (t & ~CP_TONE_KIND)) return (uint8_t)i;
    return 0;
}
static uint16_t tone_from(uint8_t t) { return t && t <= CTCSS_TONES ? (uint16_t)(CP_TONE_CTCSS | ctcss_hz[t]) : 0; }

static uint16_t code_of(const struct cp_channel *r) {
    switch (r->mode) {
    case MODE_DMR: return r->own.dmr.colour ? (uint16_t)(r->own.dmr.colour - 1) : 1;
    case MODE_P25: return r->own.p25.nac ? (uint16_t)(r->own.p25.nac - 1) : 0x293;
    case MODE_NXDN48: case MODE_NXDN96: return r->own.nxdn.ran ? (uint16_t)(r->own.nxdn.ran - 1) : 1;
    case MODE_M17: return r->own.m17.can ? (uint16_t)(r->own.m17.can - 1) : 0;
    case MODE_YSF: return r->own.ysf.width == CP_YSF_WIDTH_WIDE;
    default: return 0;
    }
}
static void code_to(struct cp_channel *r, uint16_t v) {
    switch (r->mode) {
    case MODE_DMR: r->own.dmr.colour = (uint8_t)(v + 1); break;
    case MODE_P25: r->own.p25.nac = (uint16_t)(v + 1); break;
    case MODE_NXDN48: case MODE_NXDN96: r->own.nxdn.ran = (uint8_t)(v + 1); break;
    case MODE_M17: r->own.m17.can = (uint8_t)(v + 1); break;
    case MODE_YSF: r->own.ysf.width = v ? CP_YSF_WIDTH_WIDE : CP_YSF_WIDTH_NARROW; break;
    }
}
static void from_record(const struct cp_channel *r, struct chan *c) {
    struct person p;
    memset(c, 0, sizeof *c);
    memcpy(c->name, r->name, sizeof r->name);
    c->hz = r->rx_hz; c->shift = r->tx_hz ? (int32_t)(r->tx_hz - r->rx_hz) : 0;
    c->mode = r->mode < MODE_COUNT && r->mode != 4 ? r->mode : MODE_FM;
    if (r->mode == MODE_DMR) c->slot = r->own.dmr.slot % 3;
    c->tone = tone_of(r->tx_tone); c->tone_rx = tone_of(r->rx_tone);
    c->code = code_of(r);
    c->squelch = r->squelch ? r->squelch - 1 > 9 ? 9 : (uint8_t)(r->squelch - 1) : 3;
    c->step = r->step && r->step <= param_step_count ? (uint8_t)(r->step - 1) : CP_STEP_12_5 - 1;
    c->power = !(r->flags & CP_CHANNEL_RX_ONLY);
    if (contact_get(r->contact, &p) && p.kind != CP_CONTACT_KIND_CALLSIGN) { c->tg = p.number; c->alone = p.kind == CP_CONTACT_KIND_PRIVATE; }
}
/* Only what differs from what the record says already: it may say more than a struct chan can. */
static bool to_record(const struct chan *c, struct cp_channel *r) {
    struct chan was;
    if (r->mode != c->mode) memset(&r->own, 0, sizeof r->own);
    r->mode = c->mode;
    from_record(r, &was);
    memset(r->name, 0, sizeof r->name);
    memcpy(r->name, c->name, strnlen(c->name, sizeof r->name));
    r->rx_hz = c->hz;
    r->tx_hz = chan_tx(c);
    if (c->mode == MODE_DMR && was.slot != c->slot) r->own.dmr.slot = c->slot;
    if (was.tone != c->tone) r->tx_tone = tone_from(c->tone);
    if (was.tone_rx != c->tone_rx) r->rx_tone = tone_from(c->tone_rx);
    if (was.code != c->code) code_to(r, c->code);
    if (was.squelch != c->squelch) r->squelch = (uint8_t)(c->squelch + 1);
    if (was.step != c->step) r->step = (uint8_t)(c->step + 1);
    r->flags = (uint16_t)(c->power ? r->flags & ~CP_CHANNEL_RX_ONLY : r->flags | CP_CHANNEL_RX_ONLY);
    if (calls(c->mode) && (was.tg != c->tg || was.alone != c->alone)) { r->contact = (uint16_t)contact_for(c); if (c->tg && !r->contact) return false; }
    return true;
}

bool channel_get(unsigned number, struct chan *c) {
    struct cp_channel r;
    if (!there(CP_CHANNEL, number) || !cp_read(CP_CHANNEL, number, &r)) return false;
    from_record(&r, c);
    c->memory = (uint16_t)number;
    return true;
}
bool channel_put(unsigned number, const struct chan *c) {
    struct cp_channel r;
    if (!number || number > cp_count(CP_CHANNEL)) return false;
    cp_read(CP_CHANNEL, number, &r);
    if (!to_record(c, &r) || !cp_write(CP_CHANNEL, number, &r)) return false;
    mark(CP_CHANNEL, number, true);
    return true;
}
static bool list_without(enum cp_table t, unsigned n, void *record, uint16_t *list, int size, unsigned channel) {
    int k = 0;
    for (int i = 0; i < size; i++) if (list[i] != channel) list[k++] = list[i];
    if (k == size) return true;
    while (k < size) list[k++] = 0;
    return cp_write(t, n, record);
}
bool channel_delete(unsigned number) {                        /* the lists first: cut off in between, nothing points to an empty one */
    bool ok = true;
    if (!there(CP_CHANNEL, number)) return false;
    for (unsigned n = 1; n <= cp_count(CP_ZONE); n++) if (there(CP_ZONE, n)) {
        struct cp_zone z;
        cp_read(CP_ZONE, n, &z);
        ok &= list_without(CP_ZONE, n, &z, z.channels, 96, number);
    }
    for (unsigned n = 1; n <= cp_count(CP_SCAN_LIST); n++) {
        struct cp_scan_list s;
        cp_read(CP_SCAN_LIST, n, &s);
        if (s.name[0]) ok &= list_without(CP_SCAN_LIST, n, &s, s.channels, 32, number);
    }
    static const struct cp_channel none;
    if (!ok || !cp_write(CP_CHANNEL, number, &none)) return false;
    mark(CP_CHANNEL, number, false);
    return true;
}
unsigned channel_free(void) { for (unsigned n = 1; n <= cp_count(CP_CHANNEL); n++) if (!there(CP_CHANNEL, n)) return n; return 0; }

static void zone_list(unsigned zone, uint16_t list[96]) { cp_peek(CP_ZONE, zone, offsetof(struct cp_zone, channels), list, 192); }
unsigned channel_next(unsigned number, int d) {
    uint16_t list[96];
    if (!there(CP_ZONE, settings.zone)) {
        int all = config_count(CP_CHANNEL), most = (int)cp_count(CP_CHANNEL), n = (int)number;
        if (!all) return 0;
        if (!n) n = d > 0 ? most : 1;
        do n = (n - 1 + d + most) % most + 1; while (!there(CP_CHANNEL, (unsigned)n));
        return (unsigned)n;
    }
    zone_list(settings.zone, list);
    int at = d > 0 ? 95 : 0;
    for (int i = 0; i < 96; i++) if (number && list[i] == number) { at = i; break; }
    for (int k = 0; k < 96; k++) { at = (at + d + 96) % 96; if (there(CP_CHANNEL, list[at])) return list[at]; }
    return 0;
}
bool zone_has(unsigned zone, unsigned channel) {
    uint16_t list[96];
    if (!zone) return there(CP_CHANNEL, channel);
    zone_list(zone, list);
    for (int i = 0; i < 96; i++) if (channel && list[i] == channel) return true;
    return false;
}
bool zone_add(unsigned zone, unsigned channel) {              /* false: it is full */
    struct cp_zone z;
    if (!there(CP_ZONE, zone) || zone_has(zone, channel)) return true;
    cp_read(CP_ZONE, zone, &z);
    for (int i = 0; i < 96; i++) if (!z.channels[i]) { z.channels[i] = (uint16_t)channel; return cp_write(CP_ZONE, zone, &z); }
    return false;
}

/* ---- the settings ---- */
#define STATE 1                                               /* another number when struct chan changes */
struct state { uint8_t version, size; uint16_t zone; struct chan ch[CHANNELS]; };
_Static_assert(sizeof(struct state) <= RING_MOST, "");
static uint32_t last_state;
static uint32_t hash(const void *data, unsigned n) { uint32_t h = 2166136261u; for (const uint8_t *p = data; n--; ) h = (h ^ *p++) * 16777619u; return h; }

static void state_now(struct state *s) {
    memset(s, 0, sizeof *s);
    s->version = STATE; s->size = sizeof(struct chan); s->zone = settings.zone;
    memcpy(s->ch, settings.ch, sizeof s->ch);
}
static void defaults(void) {
    static const struct { uint32_t hz; uint8_t mode; } c[CHANNELS] = {{438500000, MODE_DMR}, {145500000, MODE_FM}, {433500000, MODE_FM}};
    memset(settings.ch, 0, sizeof settings.ch);
    for (int i = 0; i < CHANNELS; i++) settings.ch[i] = (struct chan){.hz = c[i].hz, .mode = c[i].mode, .tg = 91, .code = 1, .squelch = 3, .step = 4, .power = 1};
    settings.zone = 0;
}
/* What a new radio has in its first places, so that V/M and the zones show something: simplex, where it is common. */
static bool first_channels(void) {
    static const struct chan c[CHANNELS] = {
        {.hz = 433450000, .mode = MODE_DMR, .tg = 9, .code = 1, .squelch = 3, .step = 4, .power = 1, .name = "DMR simplex"},
        {.hz = 145500000, .mode = MODE_FM, .squelch = 3, .step = 4, .power = 1, .name = "2 m calling"},
        {.hz = 433500000, .mode = MODE_FM, .squelch = 3, .step = 4, .power = 1, .name = "70 cm calling"}};
    bool ok = true;
    for (unsigned i = 0; i < CHANNELS; i++) ok &= (there(CP_CHANNEL, i + 1) || channel_put(i + 1, &c[i])) && channel_get(i + 1, &settings.ch[i]);
    return ok;
}
static uint8_t get(uint16_t key, uint8_t otherwise) { uint8_t v; return cp_get(key, &v, 1) == 1 ? v : otherwise; }
static void read_settings(void) {
    struct cp_station s;
    look(CP_CHANNEL, offsetof(struct cp_channel, mode));
    look(CP_CONTACT, offsetof(struct cp_contact, kind));
    look(CP_ZONE, 0);
    settings.volume = get(CP_KEY_VOLUME, 9);
    settings.light = get(CP_KEY_LIGHT_S, 0);
    settings.bright = get(CP_KEY_BRIGHTNESS, 10);
    settings.muted = get(CP_KEY_MUTED, 0);
    memset(settings.language, 0, sizeof settings.language);
    cp_get(CP_KEY_LANGUAGE, settings.language, sizeof settings.language - 1);
    settings.gps = get(CP_KEY_GPS, 1);
    uint8_t zone = get(CP_KEY_UTC_15MIN, 255);               /* 48: UTC */
    settings.offset = zone <= 104 ? (int8_t)(zone - 48) : NO_OFFSET;
    int32_t place[2];
    settings.placed = cp_get(CP_KEY_PLACE, place, 8) == 8 && place[0] >= -9000000 && place[0] <= 9000000 && place[1] >= -18000000 && place[1] <= 18000000;
    if (settings.placed) { settings.latitude = place[0]; settings.longitude = place[1]; }
    settings.station = get(CP_KEY_STATION, 1);
    config_partial = get(CP_KEY_WRITING, 0);
    if (!settings.station || settings.station > cp_count(CP_STATION)) settings.station = 1;
    cp_read(CP_STATION, settings.station, &s);
    memcpy(settings.call, s.call, sizeof s.call); settings.call[sizeof s.call] = 0;
    settings.id = s.dmr_id; settings.nxdn = s.nxdn_id;
}
static void read_channels(void) {                             /* those from the memory, as they are there now */
    if (!there(CP_ZONE, settings.zone)) settings.zone = 0;
    for (int i = 0; i < CHANNELS; i++) {
        struct chan *c = &settings.ch[i];
        if (c->memory && !channel_get(c->memory, c)) c->memory = 0;
    }
}
bool config_begin(void) {
    uint8_t one = 1;
    if (!cp_set(&(struct cp_setting){CP_KEY_WRITING, 1, &one}, 1)) return false;
    return config_partial = true;
}
bool config_end(void) { return cp_set(&(struct cp_setting){CP_KEY_WRITING, 0, 0}, 1); }       /* config_again() comes next: it takes the flag away */
void config_again(void) { cp_load(); read_settings(); read_channels(); }

static bool save_station(void) {
    struct cp_station s;
    cp_read(CP_STATION, settings.station, &s);
    memcpy(s.call, settings.call, sizeof s.call);
    s.dmr_id = settings.id; s.nxdn_id = settings.nxdn;
    if (!s.name[0]) memcpy(s.name, settings.call, sizeof s.call);
    return cp_write(CP_STATION, settings.station, &s);
}
static bool save_keys(bool moved) {
    uint8_t muted = settings.muted, gps = settings.gps, zone = (uint8_t)(settings.offset + 48), one = 1;
    int32_t place[2] = {settings.latitude, settings.longitude};
    struct cp_setting k[] = {{CP_KEY_VOLUME, 1, &settings.volume}, {CP_KEY_LIGHT_S, 1, &settings.light}, {CP_KEY_BRIGHTNESS, 1, &settings.bright}, {CP_KEY_MUTED, 1, &muted}, {CP_KEY_LANGUAGE, (uint8_t)(strcmp(settings.language, "en") ? strlen(settings.language) : 0), settings.language}, {CP_KEY_GPS, 1, &gps}, {CP_KEY_UTC_15MIN, settings.offset != NO_OFFSET, &zone}, {CP_KEY_PLACE, settings.placed ? 8 : 0, place}, {CP_KEY_MOVED, 1, &one}};
    return cp_set(k, moved ? 9 : 8);
}
bool config_save(void) {
    struct state s;
    state_now(&s);
    uint32_t h = hash(&s, sizeof s);
    bool ok = save_keys(false) & save_station();
    if (h != last_state) { if (ring_save(&s, sizeof s)) last_state = h; else ok = false; }
    return ok;
}

void config_load(void) {
    struct state s;
    cp_load();
    read_settings();
    defaults();
    last_state = 0;
    int n = ring_load(&s, sizeof s);
    if (n == sizeof s && s.version == STATE && s.size == sizeof(struct chan)) {
        memcpy(settings.ch, s.ch, sizeof settings.ch);
        settings.zone = s.zone;
        for (int i = 0; i < CHANNELS; i++) settings.ch[i].name[24] = 0;
        last_state = hash(&s, sizeof s);
    } else if (n < 0 && !get(CP_KEY_MOVED, 0)) {              /* a new radio; again from the begin if it was cut off */
        /* the state last: it says that all this was done; the key says so should the state ever be lost */
        if (first_channels() && save_station() && save_keys(false) && config_save()) save_keys(true);
    }
    read_channels();
}
