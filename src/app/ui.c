/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Keys to actions, and the receiver's state to the screens (ui/view.c draws them). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "semphr.h"
#include "tx.h"
#include "dmr_size.h"
#include "modes_rx.h"
#include "build_id.h"
#include "ctcss.h"
#include "text.h"
#include "res.h"
#include "ids.h"

static struct heard heard[HEARDS];
static int16_t bars[SCOPE];
static char zone[25], callee[25];
struct home home = {.tuner = &tuner, .aprs = &aprs, .sats = &sats, .ch = settings.ch, .offset = NO_OFFSET, .battery = 255, .heard = heard, .code = -1, .zone = zone, .callee = callee};
volatile bool ui_resume, ui_reload, ui_files;
volatile TickType_t cable_put, cable_files;
volatile int battery_mv;
volatile uint8_t ui_quiet;

#define ENTRY_MS 6000
#define SAVE_MS  2000
#define HOLD_MS  600
#define START_MS 1500                                        /* the picture, if nothing happens */
static bool dark, unsaved;
static bool band_back;                                       /* V/M has been held long enough */
static TickType_t noted, typed, touched, changed, scan_next, call_start, ok_down, band_down;      /* ok_down: OK is held on the main screen since; 0 not */
static uint8_t bar;                                          /* the scope's next one */

static struct chan *chan(void) { return settings.ch; }       /* A, always the main one */
static bool is_fm(int mode) { return mode <= MODE_FM_WIDE || mode >= MODE_AM; }      /* no caller, nothing digital */
static int clip(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void note(int s) { home.note = (uint8_t)s; noted = xTaskGetTickCount(); }
static void keep(void) { unsaved = true; changed = xTaskGetTickCount(); }      /* what is set now goes to the flash soon */

/* The console writes pages of the codeplug, too. */
static SemaphoreHandle_t writing;
void config_lock(bool on) {
    if (!writing) return;
    if (on) xSemaphoreTake(writing, portMAX_DELAY); else xSemaphoreGive(writing);
}

static void apply(void) {
    bool own = home.page == PAGE_SATS || home.page == PAGE_APRS;      /* not the channel's: a satellite is weak */
    fm_rx.squelch = home.monitor ? 0 : own ? 1 : chan()->squelch;
    fm_rx.tone = home.monitor || own ? 0 : chan()->tone_rx;
    dsp.volume = settings.volume;
    home.muted = settings.muted;
    dsp.muted = settings.muted || home.page == PAGE_SCOPE || (home.page == PAGE_APRS && !home.monitor);      /* the tones of APRS only when asked for */
    dsp.slot_wanted = chan()->slot;
    config_name(CP_ZONE, settings.zone, zone);
    config_name(CP_CONTACT, contact_of(chan()), callee);
}
/* Even steps for the eye, each about 1.5 times the one before. */
#define BRIGHTS 10
static int bright(void) { return clip(settings.bright, 1, BRIGHTS); }
static void light(bool on) {
    static const uint16_t level[BRIGHTS] = {20, 30, 50, 80, 120, 180, 280, 430, 650, 1000};
    dark = !on;
    uint32_t n = on ? level[bright() - 1] : 0;
    light_set(n, n);
}

static void tune(void) { apply(); home.who[0] = 0; listen(chan()->hz, chan()->mode); }

/* A channel from the memory stays as it is there; with another frequency it is a VFO again. */
static bool set_hz(uint32_t hz) {
    if (hz < 108000000 || hz > 660000000) { note(S_OUT_OF_RANGE); return false; }
    chan()->hz = hz;
    if (chan()->memory) chan()->memory = 0, chan()->name[0] = 0;
    keep();
    return true;
}
/* Only the shift changes: the receiver goes on. When the receiver's frequency changes, the transmitter's moves with it. */
static void set_tx(uint32_t hz) {
    if (!exciter_band(hz)) { note(S_OUT_OF_BAND); return; }
    chan()->shift = (int32_t)(hz - chan()->hz);
    keep();
}
static void step(int n) {
    bool tx = home.on_tx && !chan()->memory;
    uint32_t s = param_steps[chan()->step % param_step_count], hz = tx ? chan_tx(chan()) : chan()->hz;
    hz = n > 0 ? hz / s * s + s * (uint32_t)n : (hz + s - 1) / s * s - s * (uint32_t)-n;
    if (tx) set_tx(hz); else if (set_hz(hz)) tune();
}
static void recall(int d) {                                   /* the next channel of the zone */
    if (!channel_get(channel_next(chan()->memory, d), chan())) { note(settings.zone ? S_ZONE_EMPTY : S_NO_CHANNELS); return; }
    home.on_tx = false;
    keep(); tune();
}

/* Where we are: what the GPS says, else what was set or known last. */
static struct gps *gps;
static bool here(int32_t *lat, int32_t *lon) {
    if (gps->place) { *lat = gps->latitude; *lon = gps->longitude; } else if (settings.placed) { *lat = settings.latitude; *lon = settings.longitude; } else return false;
    return true;
}
static bool elsewhere(int p) { return p == PAGE_SCOPE || p == PAGE_RADIO || p == PAGE_APRS || p == PAGE_SATS; }      /* the receiver is not on the channel */
static void page(int p) {
    bool was = elsewhere(home.page) && home.page != p;
    if (home.page == PAGE_RADIO && p != PAGE_RADIO) bcast_close();
    home.page = (uint8_t)p;
    home.pick = p == PAGE_SCOPE ? SCOPE / 2 : 0;
    home.entry[0] = 0;
    if (p == PAGE_SCOPE) { memset(bars, 0, sizeof bars); bar = 0; home.scope = 0; apply(); listen(chan()->hz, MODE_FM); }
    else if (p == PAGE_RADIO) { apply(); bcast_open(); }
    else if (p == PAGE_APRS) { aprs_config(); aprs.open = false; aprs.pick = 0; aprs.here = here(&aprs.latitude, &aprs.longitude); apply(); listen(aprs.hz, MODE_FM); }
    else if (p == PAGE_SATS) { int32_t lat = 0, lon = 0; sats.open = false; sats.pick = 0; bool known = here(&lat, &lon); apply(); sats_open(known, lat, lon); }
    else if (was) tune();
}

/* Typed: 145.5 is 145500, 438.51250 all eight. */
static void enter(void) {
    uint32_t hz = 0, unit = 100000000;
    for (const char *p = home.entry; *p; p++) if (*p != '.') { hz += (uint32_t)(*p - '0') * unit; unit /= 10; }
    page(PAGE_HOME);
    if (home.on_tx) set_tx(hz); else if (set_hz(hz)) tune();
}
static bool fixed(void) {                                    /* a channel from the memory keeps its frequencies; V/M makes it a VFO */
    if (chan()->memory) note(S_PRESS_VM);
    return chan()->memory;
}
static void digit(int d) {
    if (fixed()) return;
    if (home.page != PAGE_ENTRY) page(PAGE_ENTRY);
    size_t n = strlen(home.entry);
    if (n == 3) home.entry[n++] = '.';
    home.entry[n++] = (char)('0' + d);
    home.entry[n] = 0;
    typed = xTaskGetTickCount();
    if (n == 9) enter();
}

static void scan(bool on) {
    home.scanning = on;
    if (on) home.on_tx = false;
    scan_next = xTaskGetTickCount() + 200;
    if (home.monitor && on) { home.monitor = false; apply(); }
}
/* Is there a signal of the mode in use: its symbols are found, or the FM squelch is open. */
static bool found(void) {
    if (dsp.mode == DSP_SIZE) return dsp.talking || dmr_size_stats.locked;
    if (dsp.mode >= DSP_AM) return false;                    /* no squelch: a scan goes on */
    if (dsp.mode >= DSP_P25) return dsp.talking || mode_call.active || modes_error() < .4f;
    return fm_rx.open;
}
/* Round the 4 MHz (2 m) or 10 MHz the VFO is in. A channel takes 90 ms; if there is a carrier, up to a second, for the
   tone or the DMR sync still to come (a radio without a repeater sends one every 360 ms). It stays while something is
   heard and 3 s more. */
static void scan_on(void) {
    TickType_t now = xTaskGetTickCount();
    static TickType_t came;
    static bool carrier;
    bool digital = !is_fm(chan()->mode);
    if (found()) { scan_next = now + 3000; return; }
    if (now - came > 50 && (digital ? (bk_read(radio.chip, 0x65) & 0x7F) < 47 : fm_rx.carrier && fm_rx.tone)) carrier = true;
    if ((int32_t)(now - scan_next) < 0 || (carrier && now - came < 1000)) return;
    struct chan *c = chan();
    uint32_t hz = c->hz + param_steps[c->step % param_step_count], low = c->hz / 10000000 * 10000000, high = low + 10000000;
    if (c->hz >= 144000000 && c->hz < 148000000) { low = 144000000; high = 148000000; }
    if (hz >= high) hz = low;
    if (hz >= 108000000) { c->hz = hz; if (c->memory) c->memory = 0, c->name[0] = 0; }
    radio_step(c->hz);
    scan_next = now + (digital ? 130 : 90);
    came = now;
    carrier = false;
}

/* The scope: the receiver goes over the channels around, a few at a time. */
static void sweep(void) {
    uint32_t s = param_steps[chan()->step % param_step_count];
    for (int k = 0; k < 6; k++) {
        bool ok = radio_step(chan()->hz + (uint32_t)((bar - SCOPE / 2) * (int32_t)s));
        vTaskDelay(9);
        bars[bar] = (int16_t)(ok ? bk_dbm(radio.chip) : -140);
        if (++bar == SCOPE) { bar = 0; home.scope = bars; }
    }
}

/* ---- the system menu: what is not a channel's, a list for each icon that opens no page of its own ---- */
enum { M_STORE, M_DELETE, M_VOLUME, M_SPEAKER, M_GPS, M_RADIO, M_APRS, M_SATS, M_MONITOR, M_BRIGHT, M_LIGHT, M_LANGUAGE, M_ZONE, M_TIME, M_GPS_TIME, M_CALL, M_ID, M_NXDN, M_PLACE, M_VERSION, M_BATTERY, M_IDS, M_COUNT };
static const uint8_t lists[MENUS][7] = {[MENU_CHANNEL] = {M_STORE, M_DELETE, M_COUNT}, [MENU_SOUND] = {M_VOLUME, M_SPEAKER, M_COUNT}, [MENU_SCREEN] = {M_BRIGHT, M_LIGHT, M_LANGUAGE, M_ZONE, M_TIME, M_GPS_TIME, M_COUNT}, [MENU_TOOLS] = {M_RADIO, M_APRS, M_SATS, M_GPS, M_MONITOR, M_COUNT},
    [MENU_SELF] = {M_CALL, M_ID, M_NXDN, M_PLACE, M_COUNT}, [MENU_ABOUT] = {M_VERSION, M_BATTERY, M_IDS, M_COUNT}};
static uint8_t menu_at;                                      /* the icon last opened */
static const char *item_name(int row) {
    static const uint8_t n[M_COUNT] = {S_STORE, S_DELETE, S_VOLUME, S_SPEAKER, 0, S_TOOL_RADIO, 0, S_TOOL_SATS, S_MONITOR, S_BRIGHTNESS, S_LIGHT, S_LANGUAGE, S_TIME_ZONE, S_TIME, S_GPS_TIME, S_MY_CALL, S_MY_ID, S_MY_NXDN, S_MY_PLACE, S_VERSION, S_BATTERY, S_IDS};
    return lists[menu_at][row] == M_GPS ? "GPS" : lists[menu_at][row] == M_APRS ? "APRS" : text(n[lists[menu_at][row]]);
}
/* The language in use among those there. */
static int language_row(void) { int i = text_languages(); while (--i > 0 && strcmp(text_language_code(i), settings.language)) {} return i; }
static void zone_text(char *s, int n) {
    int q = settings.offset, m = q < 0 ? -q : q;
    if (q == NO_OFFSET) snprintf(s, (size_t)n, "%s", text(S_NOT_SET));
    else if (!q) snprintf(s, (size_t)n, "UTC");
    else snprintf(s, (size_t)n, m % 4 ? "UTC%c%d:%02d" : "UTC%c%d", q < 0 ? '-' : '+', m / 4, m % 4 * 15);
}
static struct list more;
static char grid[9];                                          /* the locator while it is edited */
static void item_value(int row, char *s, int n) {
    size_t z = (size_t)n;
    switch (lists[menu_at][row]) {
    case M_STORE: if (chan()->memory) snprintf(s, z, text(S_AGAIN), chan()->memory); else if (!channel_free()) snprintf(s, z, text(S_FULL)); else snprintf(s, z, "%03u", channel_free()); break;
    case M_DELETE: if (chan()->memory) snprintf(s, z, "%03u", chan()->memory); else snprintf(s, z, text(S_NONE)); break;
    case M_VOLUME: snprintf(s, z, "%d", settings.volume); break;
    case M_SPEAKER: snprintf(s, z, "%s", settings.muted ? text(S_OFF) : text(S_ON)); break;
    case M_MONITOR: snprintf(s, z, "%s", home.monitor ? text(S_ON) : text(S_OFF)); break;
    case M_BRIGHT: snprintf(s, z, "%d", bright()); break;
    case M_LIGHT: if (settings.light) snprintf(s, z, text(S_SECONDS), settings.light); else snprintf(s, z, text(S_ALWAYS)); break;
    case M_LANGUAGE: snprintf(s, z, "%s", text_language_name(language_row())); break;
    case M_ZONE: zone_text(s, n); break;
    case M_TIME: clock_text(s, n, home.utc ? home.utc + (uint32_t)(settings.offset == NO_OFFSET ? 0 : settings.offset * 900) : 0); break;
    case M_GPS_TIME: snprintf(s, z, "%s", settings.gps ? text(S_ON) : text(S_OFF)); break;
    case M_GPS: case M_RADIO: case M_APRS: case M_SATS: snprintf(s, z, "%s", text(S_OPEN_PAGE)); break;
    case M_CALL: snprintf(s, z, "%s", settings.call[0] || more.edit >= 0 ? settings.call : text(S_NOT_SET)); break;
    case M_ID: if (settings.id) snprintf(s, z, "%lu", (unsigned long)settings.id); else snprintf(s, z, "%s", text(S_NOT_SET)); break;
    case M_NXDN: if (settings.nxdn) snprintf(s, z, "%u", settings.nxdn); else snprintf(s, z, "%s", text(S_NOT_SET)); break;
    case M_PLACE: { char g[7]; int32_t a, b; if (more.edit >= 0) snprintf(s, z, "%s", grid); else if (here(&a, &b)) { locator(a, b, g); snprintf(s, z, "%s", g); } else snprintf(s, z, "%s", text(S_NOT_SET)); } break;
    case M_VERSION: snprintf(s, z, "%s", BUILD_ID); break;
    case M_BATTERY: snprintf(s, z, "%d.%02d V", battery_mv / 1000, battery_mv % 1000 / 10); break;
    case M_IDS: if (ids_count()) snprintf(s, z, "%lu", (unsigned long)ids_count()); else snprintf(s, z, text(S_NONE)); break;
    }
}
static struct list more = {0, 0, 0, item_name, item_value, -1};
static int item(void) { return lists[menu_at][more.at]; }
static void menu_page(void) { page(PAGE_MENU); home.pick = menu_at; }
/* The lists to choose from: a zone, with all channels before the first; a contact to call. */
static struct list pick;
static int picking;                                          /* MENU_ZONE or MENU_CONTACT */
static const char *pick_name(int row) {
    static char s[25];
    if (picking == MENU_ZONE && !row) return text(S_ALL_CHANNELS);
    if (picking == MENU_CONTACT && !config_count(CP_CONTACT)) return text(S_NO_CONTACTS);
    config_name(picking == MENU_ZONE ? CP_ZONE : CP_CONTACT, picking == MENU_ZONE ? config_nth(CP_ZONE, row - 1) : config_nth(CP_CONTACT, row), s);
    return s;
}
static void pick_value(int row, char *s, int n) {
    size_t z = (size_t)n;
    struct person p;
    if (picking == MENU_ZONE) { unsigned k = row ? config_nth(CP_ZONE, row - 1) : 0; snprintf(s, z, "%s", k == settings.zone ? text(S_IN_USE) : ""); }
    else if (contact_get(config_nth(CP_CONTACT, row), &p)) snprintf(s, z, p.kind == CP_CONTACT_KIND_GROUP ? "TG %lu" : p.kind == CP_CONTACT_KIND_ALL ? text(S_ALL_CALL) : "%lu", (unsigned long)p.number);
}
static void pick_open(int i) {
    picking = i;
    pick = (struct list){S_MENU_SCAN + i, i == MENU_ZONE ? config_count(CP_ZONE) + 1 : config_count(CP_CONTACT) ? config_count(CP_CONTACT) : 1, 0, pick_name, pick_value, -1};
    if (i == MENU_ZONE && settings.zone) pick.at = config_row(CP_ZONE, settings.zone) + 1;
    if (i == MENU_CONTACT) pick.at = config_row(CP_CONTACT, contact_of(chan()));
    page(PAGE_PICK);
}
static void vfo(void) { if (chan()->memory) { chan()->memory = 0; chan()->name[0] = 0; } }
static void picked(void) {
    if (picking == MENU_ZONE) {
        settings.zone = pick.at ? (uint16_t)config_nth(CP_ZONE, pick.at - 1) : 0;
        page(PAGE_HOME); keep(); apply();
        if (!zone_has(settings.zone, chan()->memory)) recall(1);      /* its first channel */
    } else if (config_count(CP_CONTACT)) {
        struct chan c = *chan();
        if (!contact_use(config_nth(CP_CONTACT, pick.at), &c)) { note(S_WRONG_MODE); return; }
        if (c.tg != chan()->tg || c.alone != chan()->alone) { *chan() = c; keep(); }      /* a channel stays one: only whom it calls, until it is recalled */
        page(PAGE_HOME); apply();
    }
}
static void pick_key(int k) {
    if (k == KEY_BACK) menu_page();
    else if (k == KEY_OK) picked();
    else if (pick.count && (k == KEY_DOWN || k == KEY_UP)) pick.at = (pick.at + (k == KEY_DOWN ? 1 : pick.count - 1)) % pick.count;
}
static void menu_open(int i) {
    menu_at = (uint8_t)i;
    if (i == MENU_SCAN) { page(PAGE_HOME); scan(true); return; }
    if (i == MENU_ZONE || i == MENU_CONTACT) { pick_open(i); return; }
    if (i == MENU_HEARD) { page(PAGE_HEARD); return; }
    if (i == MENU_SCOPE) { page(PAGE_SCOPE); return; }
    if (i == MENU_EDIT) { page(PAGE_TILES); return; }
    more.title = S_MENU_SCAN + i; more.at = 0; more.edit = -1;
    for (more.count = 0; lists[i][more.count] != M_COUNT; ) more.count++;
    page(PAGE_MORE);
}

static char *field(void) { return item() == M_PLACE ? grid : settings.call; }      /* the text that is edited */
static int field_most(void) { return item() == M_PLACE ? 6 : 9; }
static void change(int d) {
    static const char set[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/";
    switch (item()) {
    case M_VOLUME: settings.volume = (uint8_t)clip(settings.volume + d, 0, DSP_VOLUMES - 1); break;
    case M_SPEAKER: settings.muted = !settings.muted; break;
    case M_MONITOR: home.monitor = !home.monitor; break;
    case M_ZONE: {                                           /* whole hours; the quarters that somebody uses in between */
        static const int8_t odd[] = {-38, -14, 14, 18, 22, 23, 26, 35, 38, 42, 51};
        int q = settings.offset == NO_OFFSET ? 0 : settings.offset, up = d > 0 ? 1 : -1;
        for (int k = 0; k < (d < 0 ? -d : d); k++) {
            int next = q;
            do { next += up; for (unsigned i = 0; i < sizeof odd; i++) if (odd[i] == next) goto found; } while (next % 4);
        found:
            if (next < -48 || next > 56) break;
            q = next;
        }
        settings.offset = (int8_t)q;
    } break;
    case M_TIME: {
        uint32_t t = clock_utc();
        clock_set(((t ? t : date_utc(2027, 1, 1) + 43200) / 60 + (uint32_t)d) * 60);
        home.utc = clock_utc();
        return;
    }
    case M_GPS_TIME: settings.gps = !settings.gps; break;
    case M_BRIGHT: settings.bright = (uint8_t)clip(bright() + d, 1, BRIGHTS); light(true); break;
    case M_LIGHT: settings.light = (uint8_t)clip(settings.light + 10 * d, 0, 120); break;
    case M_LANGUAGE: {
        int all = text_languages(), i = ((language_row() + d) % all + all) % all;
        snprintf(settings.language, sizeof settings.language, "%s", text_language_code(i));
        text_language(settings.language);
    } break;
    case M_ID: settings.id = (uint32_t)clip((int)settings.id + d, 1, 16777215); break;
    case M_NXDN: settings.nxdn = (uint16_t)clip(settings.nxdn + d, 1, 65519); break;
    case M_CALL: case M_PLACE: {
        if (more.edit < 0) return;
        char *c = &field()[more.edit];
        const char *at = strchr(set, *c ? *c : ' ');
        int n = (int)sizeof set - 1, k = (int)(at ? at - set : 0);
        if (!*c) c[1] = 0;
        *c = set[(k + d % n + n) % n];
    } break;
    default: return;
    }
    keep(); apply();
}
static void edited(void) {                                    /* no spaces: they end it */
    char *e = strchr(field(), ' ');
    if (e) *e = 0;
    more.edit = -1;
    if (item() == M_PLACE) {                                  /* AA00aa */
        if (!grid[0]) settings.placed = false; else if (locator_place(grid, &settings.latitude, &settings.longitude)) { settings.placed = true; gps->place = false; } else note(S_NOT_STORED);
    }
}
static void chosen(void) {                                    /* OK on a line */
    switch (item()) {
    case M_STORE: {
        if (config_partial) return;
        unsigned n = chan()->memory ? chan()->memory : channel_free();
        bool new = !chan()->memory;
        if (!n) { note(S_FULL); return; }
        config_lock(true);
        bool ok = channel_put(n, chan()), in = !ok || !new || zone_add(settings.zone, n);
        config_lock(false);
        if (!ok) { note(S_NOT_STORED); return; }
        chan()->memory = (uint16_t)n;
        home.on_tx = false;
        note(in ? S_STORED : S_STORED_FULL); keep(); page(PAGE_HOME); apply();
    } break;
    case M_DELETE: {
        if (!chan()->memory || config_partial) return;
        config_lock(true);
        bool ok = channel_delete(chan()->memory);
        config_lock(false);
        if (!ok) { note(S_NOT_DELETED); return; }
        for (int i = 0; i < CHANNELS; i++) if (i && settings.ch[i].memory == chan()->memory) settings.ch[i].memory = 0;
        chan()->memory = 0;
        note(S_DELETED); keep(); apply();
    } break;
    case M_CALL: if (more.edit < 0) more.edit = 0; else edited(); break;
    case M_PLACE: if (more.edit < 0) { int32_t a, b; grid[0] = 0; if (here(&a, &b)) locator(a, b, grid); more.edit = 0; } else edited(); break;
    case M_GPS: page(PAGE_GPS); break;
    case M_RADIO: page(PAGE_RADIO); break;
    case M_APRS: page(PAGE_APRS); break;
    case M_SATS: page(PAGE_SATS); break;
    default: change(1);
    }
}

/* ---- keys ---- */
static const uint8_t digits[10] = {KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
static int8_t going = -1;                                     /* the item whose number is typed: the first digit begins anew */
static bool number(int k, uint32_t *to, uint32_t most, int item) {
    for (uint32_t i = 0; i < 10; i++) if (digits[i] == k) {
        uint32_t n = going == item ? *to * 10 + i : i;
        if (n && n <= most) { *to = n; going = (int8_t)item; keep(); }
        return true;
    }
    going = -1;
    return false;
}

static void turn_tile(int d) {
    int p = params(chan()->mode)[home.pick];
    if (p == P_NONE) return;
    if (p == P_SHIFT && fixed()) return;
    bool again = false, done = false;
    if (p == P_TG) {                                          /* through the contacts of this mode, if there are any */
        int all = config_count(CP_CONTACT), row = config_row(CP_CONTACT, contact_of(chan()));
        for (int k = 0; k < all && !done; k++) { row = (row + (d > 0 ? 1 : all - 1)) % all; done = contact_use(config_nth(CP_CONTACT, row), chan()); }
    }
    if (!done) again = param_change(chan(), p, d);
    keep();
    if (again) { scan(false); home.pick = 0; tune(); } else apply();
}
static void tiles_key(int k) {
    const uint8_t *p = params(chan()->mode);
    if (p[home.pick] == P_TG && number(k, &chan()->tg, chan()->mode == MODE_DMR ? 16777215 : 65535, 100)) { chan()->alone = false; apply(); return; }
    int d = k == KEY_RIGHT ? 1 : k == KEY_LEFT ? TILES - 1 : k == KEY_DOWN ? 2 : k == KEY_UP ? TILES - 2 : 0;
    if (d) do home.pick = (uint8_t)((home.pick + d) % TILES); while (p[home.pick] == P_NONE);
    else if (k == KEY_BACK) page(PAGE_HOME);
    else if (k == KEY_OK) turn_tile(1);
}
static void more_key(int k) {
    if (more.edit >= 0) {
        int n = (int)strlen(field()), most = field_most() - 1;
        if (k == KEY_RIGHT) more.edit = more.edit < n && more.edit < most ? more.edit + 1 : 0;
        else if (k == KEY_LEFT) more.edit = more.edit ? more.edit - 1 : 0;
        else if (k == KEY_UP || k == KEY_DOWN) change(k == KEY_UP ? 1 : -1);
        else if (k == KEY_OK || k == KEY_BACK) { edited(); keep(); }
        else for (int i = 0; i < 10; i++) if (digits[i] == k) { if (more.edit == n) field()[n + 1] = 0; field()[more.edit] = (char)('0' + i); if (more.edit < most) more.edit++; }
        return;
    }
    uint32_t v = item() == M_ID ? settings.id : settings.nxdn;
    if ((item() == M_ID || item() == M_NXDN) && number(k, &v, item() == M_ID ? 16777215 : 65519, item())) { if (item() == M_ID) settings.id = v; else settings.nxdn = (uint16_t)v; return; }
    if (k == KEY_DOWN) more.at = (more.at + 1) % more.count;
    else if (k == KEY_UP) more.at = (more.at + more.count - 1) % more.count;
    else if (k == KEY_LEFT || k == KEY_RIGHT) change(k == KEY_RIGHT ? 1 : -1);
    else if (k == KEY_OK) chosen();
    else if (k == KEY_BACK) menu_page();
}
static void menu_key(int k) {
    int i = home.pick, d = k == KEY_RIGHT ? 1 : k == KEY_LEFT ? MENUS - 1 : 0;
    for (int n = 0; n < MENUS; n++) if (digits[(n + 1) % 10] == k) { menu_open(n); return; }      /* 0 the tenth */
    if (d) home.pick = (uint8_t)((i + d) % MENUS);
    else if (k == KEY_DOWN) home.pick = (uint8_t)(i + 3 < MENUS ? i + 3 : i % 3);
    else if (k == KEY_UP) home.pick = (uint8_t)(i >= 3 ? i - 3 : i + (MENUS - 1 - i) / 3 * 3);
    else if (k == KEY_OK) menu_open(i);
    else if (k == KEY_BACK) page(PAGE_HOME);
}
static void scope_move(int d) { home.pick = (uint8_t)clip(home.pick + d, 0, SCOPE - 1); }

/* ABC: what B has goes to A, C's to B, A's to C. The places stay: A is received, PTT A sends on A, PTT B on B, nothing on C. */
static void rotate(void) {
    struct chan a = settings.ch[0];
    memmove(settings.ch, settings.ch + 1, (CHANNELS - 1) * sizeof a);
    settings.ch[CHANNELS - 1] = a;
    home.on_tx = false;
}

/* PTT A and the microphone's: channel A. PTT B: channel B. */
static uint8_t back;                                          /* the page to come back to after a talk */
static void sends(void) { home.sending = true; home.sends = 0; home.receiving = false; back = home.page; call_start = xTaskGetTickCount(); }
static void beacon(uint32_t hz, const char *by) {
    int why = aprs_send(hz, by, gps);
    if (why) note(why); else sends();
    if (why == S_CANNOT_SEND) { ui_resume = true; back = home.page; }
}
/* On the uplink of the satellite that is open; PTT B: with the tone that switches it on, if it has one. */
static void ptt_sat(int k) {
    if (!sats.open || !sats.now_up) return;
    if (sats.way == 1) { aprs.here = here(&aprs.latitude, &aprs.longitude); aprs_config(); beacon(sats.now_up, "ARISS"); return; }
    uint32_t hz = (sats.now_up + 250) / 500 * 500;
    if (!exciter_band(hz)) { note(S_OUT_OF_BAND); return; }
    if (!exciter_drive(hz, 50)) { note(S_NO_CALIBRATION); return; }
    talk.from = 0; talk.power = 50;
    if (!talk_begin(hz, 1u << KEY_PTT_A | 1u << KEY_PTT_B | 1u << KEY_PTT_EXT, TALK_MOST * 1000, MODE_FM_WIDE, k == KEY_PTT_B && sats.arm ? sats.arm : sats.tone)) { note(S_CANNOT_SEND); ui_resume = true; back = PAGE_SATS; return; }
    sends();
}
static void ptt(int k) {
    if (config_partial) return;
    if (home.page == PAGE_APRS) { beacon(aprs.hz, 0); return; }
    if (home.page == PAGE_SATS) { ptt_sat(k); return; }
    int i = k == KEY_PTT_B;
    const struct chan *c = &settings.ch[i];
    uint32_t hz = chan_tx(c);
    if (!exciter_band(hz)) { note(S_OUT_OF_BAND); return; }
    if (c->power && !exciter_drive(hz, 50)) { note(S_NO_CALIBRATION); return; }
    if ((c->mode == MODE_DMR || c->mode == MODE_P25) && !settings.id) { page(PAGE_HOME); note(S_NO_ID); return; }      /* nobody else's is sent */
    if ((c->mode == MODE_NXDN48 || c->mode == MODE_NXDN96) && !settings.nxdn) { page(PAGE_HOME); note(S_NO_ID); return; }
    if ((c->mode == MODE_YSF || c->mode == MODE_DSTAR || c->mode == MODE_M17) && !settings.call[0]) { page(PAGE_HOME); note(S_NO_CALL); return; }
    if (home.page != PAGE_HOME) page(PAGE_HOME);
    talk.from = 0;
    talk.dst = c->tg; talk.group = !c->alone; talk.cc = c->code; talk.power = c->power ? 50 : 0;
    talk.src = c->mode == MODE_NXDN48 || c->mode == MODE_NXDN96 ? settings.nxdn : settings.id;
    unsigned contact = contact_of(c);
    if (contact) config_name(CP_CONTACT, contact, home.to);
    else snprintf(home.to, sizeof home.to, c->mode == MODE_DSTAR ? "CQCQCQ" : c->mode == MODE_YSF || c->mode == MODE_M17 ? "ALL" : c->alone ? "%lu" : "TG %lu", (unsigned long)c->tg);
    if (!talk_begin(hz, 1u << KEY_PTT_A | 1u << KEY_PTT_B | 1u << KEY_PTT_EXT, TALK_MOST * 1000, c->mode, ctcss_hz[c->tone])) { note(S_CANNOT_SEND); ui_resume = true; return; }
    sends(); home.sends = (uint8_t)i;
}

/* ---- the tools ---- */
static void typed_station(void) {                             /* FM: 981, 1035, 10575; AM: kHz */
    uint32_t v = strtoul(home.entry, 0, 10);
    size_t n = strlen(home.entry);
    if (tuner.band == TUNER_FM && n) { size_t whole = home.entry[0] == '1' ? 3 : 2; while (n < whole + 3) v *= 10, n++; }
    home.entry[0] = 0;
    if (v && !bcast_go(v)) note(S_OUT_OF_RANGE);
}
static void radio_key(int k) {
    size_t n = strlen(home.entry);
    for (int d = 0; d < 10; d++) if (digits[d] == k) {
        home.entry[n++] = (char)('0' + d); home.entry[n] = 0;
        typed = xTaskGetTickCount();
        if (n == (tuner.band == TUNER_FM && home.entry[0] != '1' ? 4u : 5u)) typed_station();
        return;
    }
    if (tuner.sweeping >= 0) { bcast_sweep(); return; }       /* any key ends it */
    if (tuner.edit >= 0) {
        if (k == KEY_BACK || k == KEY_OK) tuner.edit = -1; else if (k == KEY_LEFT || k == KEY_RIGHT) bcast_cell(k == KEY_RIGHT ? 1 : -1); else if (k == KEY_UP || k == KEY_DOWN) bcast_cell(4);
        return;
    }
    if (n) { if (k == KEY_OK) typed_station(); else if (k == KEY_BACK) home.entry[n - 1] = 0; else home.entry[0] = 0; typed = xTaskGetTickCount(); return; }
    switch (k) {
    case KEY_LEFT: case KEY_RIGHT: bcast_seek(k == KEY_RIGHT ? 1 : -1); break;
    case KEY_UP: case KEY_DOWN: if (tuner.count) bcast_next(k == KEY_UP ? 1 : -1); else bcast_step(k == KEY_UP ? 1 : -1); break;
    case KEY_OK: ok_down = xTaskGetTickCount() | 1; break;    /* let go: the next part; held: the settings */
    case KEY_VM: band_down = xTaskGetTickCount() | 1; break;  /* let go: the next band; held: back, one after the other */
    case KEY_SIDE1: { int why = bcast_mode(); if (why) note(why); } break;
    case KEY_SIDE2: bcast_sweep(); break;
    case KEY_STAR: note(bcast_store()); break;
    case KEY_BACK: page(PAGE_MORE); break;
    }
}
static void aprs_key(int k) {
    int all = aprs.count;
    if (k == KEY_BACK) { if (aprs.open) aprs.open = false; else page(PAGE_MORE); }
    else if (k == KEY_OK && all) aprs.open = !aprs.open;
    else if ((k == KEY_UP || k == KEY_DOWN) && all) aprs.pick = (aprs.pick + (k == KEY_DOWN ? 1 : all - 1)) % all;
    else if ((k == KEY_LEFT || k == KEY_RIGHT) && !aprs.open) { aprs_channel(k == KEY_RIGHT ? 1 : -1); listen(aprs.hz, MODE_FM); }
    else if (k == KEY_VM) aprs_often();
}
static void sats_key(int k) {
    int all = sats.count;
    if (k == KEY_BACK) { if (sats.open) sats.open = false; else page(PAGE_MORE); }
    else if (sats.open) { if (k == KEY_LEFT || k == KEY_RIGHT) sats_way(k == KEY_RIGHT ? 1 : -1); }
    else if (k == KEY_OK) sats_choose();
    else if ((k == KEY_UP || k == KEY_DOWN) && all) sats.pick = (sats.pick + (k == KEY_DOWN ? 1 : all - 1)) % all;
}

static void home_key(int k) {
    switch (k) {
    case KEY_OK: ok_down = xTaskGetTickCount() | 1; break;    /* maybe the next ms. Let go: the system menu; held: the channel is edited */
    case KEY_LEFT: page(PAGE_HEARD); break;
    case KEY_RIGHT: page(PAGE_SCOPE); break;
    case KEY_VM: if (chan()->memory) { vfo(); keep(); } else recall(1); break;
    case KEY_UP: case KEY_DOWN: if (chan()->memory) recall(k == KEY_UP ? 1 : -1); else home.on_tx = !home.on_tx; break;
    }
}
static void key(int k) {
    if (home.scanning) { scan(false); keep(); if (k != KEY_PTT_A && k != KEY_PTT_B && k != KEY_PTT_EXT) return; }     /* any key stops it */
    if (k == KEY_PTT_A || k == KEY_PTT_B || k == KEY_PTT_EXT) { ptt(k); return; }
    if (home.page == PAGE_RADIO && (k == KEY_STAR || k == KEY_VM || k == KEY_SIDE1 || k == KEY_SIDE2)) { radio_key(k); return; }
    switch (k) {                                             /* the same on every page */
    case KEY_AB: if (more.edit >= 0) edited(); rotate(); keep(); if (home.page != PAGE_TILES) page(PAGE_HOME); else home.pick = 0; tune(); return;
    case KEY_STAR: case KEY_SIDE1: home.monitor = !home.monitor; apply(); return;
    case KEY_HASH: settings.muted = !settings.muted; keep(); apply(); return;
    case KEY_SIDE2: page(PAGE_HOME); scan(true); return;
    }
    if (home.page == PAGE_TILES) { tiles_key(k); return; }
    if (home.page == PAGE_MORE) { more_key(k); return; }
    if (home.page == PAGE_MENU) { menu_key(k); return; }
    if (home.page == PAGE_PICK) { pick_key(k); return; }
    if (home.page == PAGE_RADIO) { radio_key(k); return; }
    if (home.page == PAGE_APRS) { aprs_key(k); return; }
    if (home.page == PAGE_SATS) { sats_key(k); return; }
    if (home.page == PAGE_GPS) { if (k == KEY_BACK) { page(PAGE_MORE); more.edit = -1; } else page(PAGE_HOME); return; }
    for (int d = 0; d < 10; d++) if (digits[d] == k) { digit(d); return; }
    switch (home.page) {
    case PAGE_HOME: home_key(k); break;
    case PAGE_ENTRY:
        typed = xTaskGetTickCount();
        if (k == KEY_OK) enter();
        else if (k == KEY_BACK) { size_t n = strlen(home.entry); if (n) home.entry[n - 1] = 0; if (n == 5) home.entry[3] = 0; if (n <= 1) page(PAGE_HOME); }
        break;
    case PAGE_HEARD:
        if (k == KEY_DOWN || k == KEY_UP) home.pick = (uint8_t)clip(home.pick + (k == KEY_DOWN ? 1 : -1), 0, home.heards ? home.heards - 1 : 0);
        else page(PAGE_HOME);
        break;
    case PAGE_SCOPE:
        if (k == KEY_LEFT || k == KEY_RIGHT) scope_move(k == KEY_RIGHT ? 1 : -1);
        else if (k == KEY_UP || k == KEY_DOWN) { param_change(chan(), P_STEP, k == KEY_UP ? 1 : -1); keep(); home.scope = 0; bar = 0; }
        else if (k == KEY_OK) { uint32_t hz = chan()->hz + (uint32_t)((home.pick - SCOPE / 2) * (int32_t)param_steps[chan()->step]); set_hz(hz); page(PAGE_HOME); }
        else page(PAGE_HOME);
        break;
    }
}
static void turned(int n) {                                   /* all its clicks at once */
    if (home.scanning) { scan(false); keep(); }
    switch (home.page) {
    case PAGE_HOME: if (chan()->memory) recall(n > 0 ? 1 : -1); else step(n); break;
    case PAGE_TILES: going = -1; turn_tile(n); break;
    case PAGE_MORE: going = -1; if (more.edit >= 0) change(n); else if (item() == M_CALL || item() == M_PLACE || item() == M_GPS || item() == M_RADIO || item() == M_APRS || item() == M_SATS || item() == M_STORE || item() == M_DELETE || item() == M_VERSION || item() == M_BATTERY || item() == M_IDS) more.at = clip(more.at + n, 0, more.count - 1); else change(n); break;
    case PAGE_RADIO: home.entry[0] = 0; if (tuner.edit < 0) { bcast_step(n); break; } if (tuner.edit == CELL_VOLUME) keep(); bcast_change(n); break;
    case PAGE_APRS: aprs.pick = clip(aprs.pick + n, 0, aprs.count ? aprs.count - 1 : 0); break;
    case PAGE_SATS: if (!sats.open) sats.pick = clip(sats.pick + n, 0, sats.count ? sats.count - 1 : 0); break;
    case PAGE_HEARD: home.pick = (uint8_t)clip(home.pick + n, 0, home.heards ? home.heards - 1 : 0); break;
    case PAGE_SCOPE: scope_move(n); break;
    case PAGE_PICK: pick.at = clip(pick.at + n, 0, pick.count ? pick.count - 1 : 0); break;
    case PAGE_MENU: home.pick = (uint8_t)(((home.pick + n) % MENUS + MENUS) % MENUS); break;
    }
}

/* ---- the receiver's state ---- */
static void remember(void) {                                  /* who talks goes to the top of the list */
    int i = 0;
    while (i < home.heards && (strcmp(heard[i].who, home.who) || strcmp(heard[i].to, home.to))) i++;
    if (i == home.heards) { if (home.heards < HEARDS) home.heards++; else i = HEARDS - 1; }
    memmove(heard + 1, heard, (size_t)i * sizeof *heard);
    snprintf(heard[0].who, sizeof heard[0].who, "%s", home.who);
    snprintf(heard[0].to, sizeof heard[0].to, "%s", home.to);
    heard[0].at = home.now; heard[0].mode = chan()->mode;
}
/* A number's name from the contacts; looked for once a number, as it takes 10 ms. */
static struct { uint32_t number; unsigned contact; uint8_t mode; bool listed; } last[2];
static void last_known_forget(void) { memset(last, 0, sizeof last); }
static void known(uint32_t number, uint8_t kind, char s[25], const char *otherwise) {
    int i = kind == CP_CONTACT_KIND_PRIVATE;
    bool new = last[i].number != number || last[i].mode != chan()->mode;
    if (new) { last[i].number = number; last[i].mode = chan()->mode; last[i].contact = contact_find(number, kind, chan()->mode); }
    if (i && !last[i].contact) {                             /* not one of the contacts: the list of IDs */
        if (new || !s[0]) { char call[16]; last[i].listed = ids_find(number, chan()->mode == MODE_NXDN48 || chan()->mode == MODE_NXDN96, call, home.also); if (last[i].listed) snprintf(s, 25, "%s", call); }
        if (last[i].listed) return;
    }
    if (i) home.also[0] = 0;
    if (last[i].contact) config_name(CP_CONTACT, last[i].contact, s);
    if (!last[i].contact || !s[0]) snprintf(s, 25, otherwise, (unsigned long)number);
}
static void caller(void) {
    home.slot = 0; home.code = -1;
    if (dsp.mode == DSP_SIZE) {
        if (dsp.slot < 0) return;
        const struct dmr_slot *s = &dmr_slot[dsp.slot];
        home.slot = (uint8_t)(dsp.slot + 1); home.code = s->cc;
        if (!s->lc.src) return;
        bool group = s->lc.flco == DMR_FLCO_GROUP;
        known(s->lc.src, CP_CONTACT_KIND_PRIVATE, home.who, "%lu");
        if (group) known(s->lc.dst, CP_CONTACT_KIND_GROUP, home.to, "TG %lu"); else snprintf(home.to, sizeof home.to, "%lu", (unsigned long)s->lc.dst);
    } else if (dsp.mode >= DSP_P25) {
        home.code = mode_call.code;
        if (mode_call.encrypted) { snprintf(home.who, sizeof home.who, text(S_ENCRYPTED)); return; }
        if (!mode_call.from[0]) return;
        bool numbers = dsp.mode == DSP_P25 || dsp.mode == DSP_NXDN48 || dsp.mode == DSP_NXDN96;
        if (numbers) known(strtoul(mode_call.from, 0, 10), CP_CONTACT_KIND_PRIVATE, home.who, "%lu"); else snprintf(home.who, sizeof home.who, "%s", mode_call.from);
        if (numbers && mode_call.group && mode_call.to[0] != '*') known(strtoul(mode_call.to, 0, 10), CP_CONTACT_KIND_GROUP, home.to, "TG %lu");
        else snprintf(home.to, sizeof home.to, numbers && mode_call.group ? "TG %s" : "%s", mode_call.to[0] == '*' ? "ALL" : mode_call.to);
    }
}

static void battery(void) {
    int mv = adc_battery(), level = battery_mv;
    if (mv) battery_mv = level = level ? level + (mv - level) / 8 : mv;
    /* Two Li-ion cells' resting voltage, straight between the points */
    static const struct { int mv, percent; } curve[] = {{6600, 0}, {7070, 5}, {7250, 10}, {7350, 20}, {7510, 50}, {8020, 90}, {8150, 100}};
    if (!level) return;
    int i = 1;
    while (i < 6 && level > curve[i].mv) i++;
    home.battery = (uint8_t)clip(curve[i - 1].percent + (level - curve[i - 1].mv) * (curve[i].percent - curve[i - 1].percent) / (curve[i].mv - curve[i - 1].mv), 0, 100);
}

static void state(void) {
    TickType_t now = xTaskGetTickCount();
    static TickType_t battery_at;
    home.now = now / 1000;
    if (home.sending) { home.seconds = (now - call_start) / 1000; return; }
    bool talks = dsp.mode && dsp.mode < DSP_AM && dsp.talking && home.page != PAGE_SCOPE && home.page != PAGE_APRS;
    static TickType_t asked;
    if (!(ui_quiet & 1) && home.page != PAGE_SCOPE && (dsp.mode < DSP_USB || now - asked > 1000)) {      /* each reading takes some of the sideband's values */
        asked = now;        /* the strongest of 4: a DMR radio's carrier is off half the time */
        static int last[4], n;
        last[n++ & 3] = radio.chip < 0 ? -140 : dsp.mode == DSP_SIZE && dmr_size_stats.locked ? dsp.dbm : bk_dbm(radio.chip);     /* while DMR is decoded from 0x6F the bus is taken: dsp.c reads it */
        int most = last[(n - 1) & 3];
        if (dsp.mode >= DSP_DMR) for (int i = 0; i < 4; i++) if (last[i] > most) most = last[i];
        home.dbm = most;
    }
    if (talks) {
        static bool noted_down;
        if (!home.receiving) { call_start = now; home.who[0] = home.to[0] = home.also[0] = 0; noted_down = false; }
        home.seconds = (now - call_start) / 1000;
        caller();
        if (home.who[0] && (!noted_down || strcmp(heard[0].who, home.who))) { remember(); noted_down = true; }
    }
    home.receiving = talks;
    home.tone = (dsp.mode == DSP_FM || dsp.mode == DSP_FM_WIDE) && fm_rx.carrier ? ctcss_hz[ctcss_tone] : 0;
    if (dsp.mode && (!battery_at || now - battery_at > 5000)) { battery_at = now | 1; battery(); }
    pin_wr(P_LED_GREEN, home.receiving);
    home.bluetooth = GPIO_ODT(PIN_PORT(P_BT_POWER)) & PIN_BIT(P_BT_POWER);
}

/* The GPS module is on while its page is seen; else until it has set the clock, each start and each day: 10 minutes of an hour,
   as there may be a roof above. */
volatile uint8_t gps_test;
volatile int8_t zone_offered = NO_OFFSET;
volatile bool clock_synced;
static void where(void) {
    static uint32_t synced;                                  /* s since the start; 0: not yet */
    uint32_t now = xTaskGetTickCount() / 1000 + 1;
    if (clock_synced && !synced) synced = now;
    bool due = settings.gps && (!synced || now - synced > 86400) && now % 3600 < 600;
    bool on = gps_test ? gps_test == 1 : home.page == PAGE_GPS || home.page == PAGE_APRS || (home.page == PAGE_SATS && !sats.here) || due;
    if (on != gps_powered()) { gps_power(on); gps_lost(gps); }
    home.gps_on = on;
    for (int c; (c = gps_read()) >= 0; ) if (gps_feed(gps, (char)c)) { clock_set(gps->utc); synced = now; clock_synced = true; }
    static uint32_t kept;                                    /* the last place is kept for the next start: not more than once in 10 minutes, and only a new one */
    if (gps->fix && gps->place && (!kept || now - kept > 600)) {
        kept = now;
        if (!settings.placed || place_way(settings.latitude, settings.longitude, gps->latitude, gps->longitude, 0) > 500) { settings.placed = true; settings.latitude = gps->latitude; settings.longitude = gps->longitude; keep(); }
    }
    home.utc = clock_utc();
    if (home.page == PAGE_APRS) aprs.here = here(&aprs.latitude, &aprs.longitude);
    if (home.page == PAGE_SATS && !sats.here) { int32_t a, b; if (here(&a, &b)) sats_moved(a, b); }
    home.offset = settings.offset;
    if (zone_offered != NO_OFFSET) { if (settings.offset == NO_OFFSET && !config_partial) { settings.offset = zone_offered; keep(); } zone_offered = NO_OFFSET; }
}

/* Fonts, languages and IDs, at the start and after the cable changed them. */
static void files(void) { res_load(); font_load(); text_language(settings.language); last_known_forget(); boxes_forget(0, BOXES - 1); }

void ui_task(void *arg) {
    (void)arg;
    lcd_init();
    writing = xSemaphoreCreateMutex();
    gps = pvPortMalloc(sizeof *gps);
    memset(gps, 0, sizeof *gps);
    home.gps = gps;
    config_load();
    aprs_start();
    tune();                                                  /* it receives before anything is drawn */
    view_start(settings.call);
    light(true);
    TickType_t start = xTaskGetTickCount() | 1;              /* 0: the picture has been seen */
    files();
    state();
    touched = xTaskGetTickCount();
    for (;;) {
        beat_now(BEAT_UI);
        struct event e;
        bool busy = home.scanning || (home.page == PAGE_SCOPE && !talk.state) || bcast_hurry() || (home.page == PAGE_SATS && !sats.open && sats.done < sats.count);
        while (xQueueReceive(ui_queue, &e, busy ? 5 : 80)) {
            beat_now(BEAT_UI);
            if (e.type == EV_KEY_UP) {
                if (e.code == KEY_VM && band_down) { band_down = 0; if (home.page == PAGE_RADIO && !band_back) { bcast_band(1); break; } }
                band_down = 0;
                if (e.code != KEY_OK || !ok_down) continue;
                ok_down = 0;
                if (home.page == PAGE_RADIO) { bcast_tab(); break; }
                if (home.page != PAGE_HOME || talk.state) continue;
                menu_page(); break;
            }
            touched = xTaskGetTickCount();
            start = 0;
            int turn = e.type == EV_KNOB ? __atomic_exchange_n(&knob_steps, 0, __ATOMIC_RELAXED) : 0;
            if (dark) { light(true); if (e.type == EV_KNOB || e.code < KEY_PTT_A || e.code > KEY_PTT_EXT) break; }      /* the first touch only lights it; not PTT */
            if (talk.state) continue;                        /* the receiver's memory is in use */
            if (e.type == EV_KNOB) { if (!turn) continue; turned(turn); break; }
            ok_down = band_down = 0; band_back = false;
            key(e.code);
            if (!settings.muted && !talk.state && (e.code < KEY_PTT_A || e.code > KEY_PTT_EXT)) dsp_beep();      /* after it: tuning would cut it short */
            break;                                           /* show it before the next */
        }
        if (band_down && (int32_t)(xTaskGetTickCount() - band_down) > (band_back ? 350 : HOLD_MS)) {
            band_back = home.page == PAGE_RADIO;
            band_down = band_back ? xTaskGetTickCount() | 1 : 0;
            if (band_back) bcast_band(-1);
        }
        if (ok_down && (int32_t)(xTaskGetTickCount() - ok_down) > HOLD_MS) { ok_down = 0; if (home.page == PAGE_RADIO) bcast_cell(0); else if (home.page == PAGE_HOME && !talk.state) { page(PAGE_TILES); if (!settings.muted) dsp_beep(); } }
        if (talk.state == TALK_OVER && !(ui_quiet & 4)) { talk_end(); home.note = 0; ui_resume = true; }      /* to the page it was sent from: `back` */
        if (!talk.state) home.sending = false;
        if (ui_reload && !talk.state) { ui_reload = false; config_again(); text_language(settings.language); last_known_forget(); ui_resume = true; }
        if (ui_files) { files(); ui_files = false; }
        if (cable_files && xTaskGetTickCount() - cable_files < 3000) note(S_LOADING);
        if (ui_resume && !talk.state) {
            ui_resume = false;
            uint8_t to = back;
            bool open = sats.open;
            back = PAGE_HOME;
            if (to == PAGE_APRS) { apply(); listen(aprs.hz, MODE_FM); }
            else if (to == PAGE_SATS && open) { apply(); sats_way(0); }
            else { page(PAGE_HOME); scan(false); tune(); }
        }
        if (home.page == PAGE_RADIO) { bcast_run(); if (home.entry[0] && xTaskGetTickCount() - typed > 2500) typed_station(); }
        if (home.page == PAGE_SATS) sats_run(clock_utc());
        aprs_run();
        if (home.page == PAGE_APRS && !talk.state && !dsp.talking && !fm_rx.carrier && aprs_due()) beacon(aprs.hz, 0);
        if (home.page == PAGE_ENTRY && xTaskGetTickCount() - typed > ENTRY_MS) { if (strlen(home.entry) >= 3) enter(); else page(PAGE_HOME); }
        if (config_partial) note(cable_put && xTaskGetTickCount() - cable_put < 5000 ? S_WRITING : S_NOT_FINISHED);
        else if (home.note && xTaskGetTickCount() - noted > 2000) home.note = 0;
        if (home.scanning) scan_on();
        else if (home.page == PAGE_SCOPE && !talk.state && !(ui_quiet & 1)) sweep();
        if (unsaved && !config_partial && !talk.state && !home.receiving && !home.scanning && xTaskGetTickCount() - changed > SAVE_MS) {
            unsaved = false;
            config_lock(true);
            if (!config_save()) note(S_NOT_STORED);
            config_lock(false);
        }
        if (!dark && settings.light && xTaskGetTickCount() - touched > settings.light * 1000u && !home.receiving && !talk.state) light(false);
        state();
        where();
        if (start && (home.receiving || xTaskGetTickCount() - start > START_MS)) start = 0;      /* the receiver works meanwhile */
        if (!start && !(ui_quiet & 2)) view_home(&home, home.page == PAGE_PICK ? &pick : &more);
    }
}
