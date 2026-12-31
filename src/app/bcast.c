/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The broadcast radio, as long as its page is seen; the receivers are off then. The UI's task does it all, a little at a time.
   The stations are in the codeplug: table CP_BROADCAST. */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "si4732.h"
#include "../codeplug/res.h"

const struct tuner_band tuner_bands[TUNER_BANDS] = {{64000, 108000}, {153, 519}, {520, 1799}, {1800, 30000}};
struct tuner tuner;
static FM_ONLY struct tuner_more more;                       /* no receiver runs while the page is open */
volatile bool bcast_sounds;
static TickType_t warm, looked, asked;
static uint32_t want;                                         /* kHz to go to, once the chip is free; 0: nothing */
/* V/M: FM, long and medium waves, the parts of the short waves that are in the list, and all else there. Each is found as it
   was left: Hz, the mode in the two bits on top. Stored when the page is closed. */
enum { SW = 3, ELSE = SW + TUNER_STOPS, SLOTS };
static uint32_t left[SLOTS];
_Static_assert(sizeof left == 88, "radio_bands in tools/codeplug/schema.json");
static bool busy;
static uint8_t chip, tries;                                   /* SI_: what runs; how often the patch was sent */
static uint32_t chip_at, patch_at, patch_left;                /* kHz it is tuned to, 0: not yet; the patch: from where, how many bytes */
static uint8_t loud;

static bool americas(void) { return settings.offset >= -40 && settings.offset <= -12; }      /* 75 us, and AM in steps of 10 kHz */
static int band_of(uint32_t khz) { for (int i = TUNER_BANDS; --i > 0; ) if (khz >= tuner_bands[i].from && khz <= tuner_bands[i].to) return i; return 0; }
static const uint16_t steps[3][4] = {{10, 50, 100, 200}, {1, 5, 9, 10}, {10, 50, 100, 1000}};      /* kHz: FM, AM; Hz: the sidebands */
static uint8_t fine = 2, stepped[TUNER_BANDS];                          /* the one that was chosen + 1; 0: the band's usual one */
static const struct { char name[5]; uint8_t is; } widths[] = {{"1k", 4}, {"1.8k", 5}, {"2k", 3}, {"2.5k", 6}, {"3k", 2}, {"4k", 1}, {"6k", 0}}, fm_widths[] = {{"", 0}, {"110k", 1}, {"84k", 2}, {"60k", 3}, {"40k", 4}},
    side_widths[] = {{"0.5k", 4}, {"1k", 5}, {"1.2k", 0}, {"2.2k", 1}, {"3k", 2}, {"4k", 3}};
static uint8_t width[3] = {0, 5, 4}, rough[3];                /* FM, AM, sidebands; rough: no soft mute */
static int8_t gain[3] = {-1, -1, -1};
static int kind(void) { return tuner.band == TUNER_FM ? SI_FM : SI_AM + tuner.mode; }
static int sort(int k) { return k > SI_LSB ? SI_LSB : k; }    /* 0 FM, 1 AM, 2 both sidebands: what differs in more than a bit */
static uint32_t usual(int band) { return band == TUNER_FM ? 100 : band == TUNER_SW ? 5 : americas() && band == TUNER_MW ? 10 : 9; }
static uint32_t step_of(int band) { return stepped[band] ? steps[band != TUNER_FM][stepped[band] - 1] : usual(band); }
static void ways(void) {                                      /* what is set, for the page and for the chip */
    int m = sort(kind());
    tuner.step = m == 2 ? steps[2][fine] : (uint16_t)step_of(tuner.band); tuner.width = m == 2 ? side_widths[width[2]].name : m ? widths[width[1]].name : width[0] ? fm_widths[width[0]].name : 0;
    tuner.gain = gain[m]; tuner.soft = !rough[m]; tuner.volume = settings.volume;
    if (sort(chip) == m && !tuner.fault) si_ways(m == 2 ? side_widths[width[2]].is : m ? widths[width[1]].is : fm_widths[width[0]].is, gain[m], !rough[m]);
}

static uint8_t band_code(void) { static const uint8_t c[] = {CP_BAND_FM, CP_BAND_AM, CP_BAND_LSB, CP_BAND_USB}; return c[kind()]; }
static uint8_t mode_from(uint8_t code) { return code == CP_BAND_LSB ? TUNER_LSB : code == CP_BAND_USB ? TUNER_USB : TUNER_AM; }
static uint32_t here(void) { return tuner.khz * 1000 + tuner.hz; }
static void station(void) {                                   /* is this one stored */
    tuner.stored = 0; tuner.count = 0;
    memset(tuner.more->near, 0, sizeof tuner.more->near);
    unsigned by[2] = {0, 0};
    for (unsigned n = 1; n <= cp_count(CP_BROADCAST); n++) {
        struct { uint32_t hz; uint8_t band; } r;
        cp_peek(CP_BROADCAST, n, offsetof(struct cp_broadcast, hz), &r, 5);
        if (!r.band) continue;
        tuner.count++;
        int up = r.hz > here();
        if (r.hz != here() && (!by[up] || (up ? r.hz < tuner.more->near[1].hz : r.hz > tuner.more->near[0].hz))) { tuner.more->near[up].hz = r.hz; tuner.more->near[up].mode = mode_from(r.band); by[up] = n; }
        if (r.hz == here() && r.band == band_code()) { tuner.stored = (uint8_t)n; cp_peek(CP_BROADCAST, n, 0, tuner.name, 24); tuner.name[24] = 0; }
    }
    if (!tuner.stored) tuner.name[0] = 0;
    for (int i = 0; i < 2; i++) if (by[i]) cp_peek(CP_BROADCAST, by[i], 0, tuner.more->near[i].name, 24);
}
static int slot(uint32_t khz) {
    int b = band_of(khz);
    if (b != TUNER_SW) return b;
    for (int i = 0; i < TUNER_STOPS; i++) if (khz >= tuner_parts[i].from && khz <= tuner_parts[i].to) return SW + i;
    return ELSE;
}
#define HZ_OF(v)   ((v) & 0x3FFFFFFFu)
#define MODE_OF(v) ((uint8_t)((v) >> 30))
static uint32_t was_left(int s) {
    uint32_t v = left[s], hz = HZ_OF(v), khz = hz / 1000;
    int b = band_of(khz);
    if (MODE_OF(v) <= TUNER_USB && khz >= tuner_bands[b].from && hz <= tuner_bands[b].to * 1000 && slot(khz) == s) return v;
    static const uint32_t first[SW] = {98100000, 198000, 999000};
    if (s < SW) return first[s];
    if (s == ELSE) return 10000000;
    const struct tuner_part *p = &tuner_parts[s - SW];
    return p->first * 1000u | (uint32_t)(!p->ham ? TUNER_AM : p->first < 10000 ? TUNER_LSB : TUNER_USB) << 30;
}
static void at(uint32_t hz) {
    if (hz / 1000 != tuner.khz) { memset(&tuner.rds, 0, sizeof tuner.rds); tuner.stereo = tuner.valid = false; tuner.snr = 0; }
    tuner.khz = hz / 1000; tuner.hz = kind() >= SI_LSB ? (uint16_t)(hz % 1000) : 0; left[slot(tuner.khz)] = here() | (uint32_t)(tuner.band == TUNER_FM ? 0 : tuner.mode) << 30;
    if (tuner.band != TUNER_FM && tuner.tab == TAB_TEXT) tuner.tab = TAB_BARS;
    station();
}
static void start(void) {
    struct res r;
    if (kind() >= SI_LSB && !res_find("SSB ", 0, &r)) { tuner.mode = TUNER_AM; at(here()); }      /* a stored one, but no patch here */
    chip = (uint8_t)kind(); chip_at = 0; want = tuner.khz;
    tuner.fault = !si_on(chip, americas());
    tuner.loading = chip >= SI_LSB && !tuner.fault;
    if (tuner.loading) { patch_at = r.at; patch_left = r.length & ~7u; }
    warm = xTaskGetTickCount() + SI_WARM; loud = 255; busy = false;
    ways();
}
static void unswept(void) { if (tuner.sweeping >= 0) { tuner.sweeping = -1; loud = 255; chip_at = 0; } }      /* the sound again */
/* The patch, in two or three pieces. */
static void load(void) {
    uint8_t b[64];
    TickType_t t0 = xTaskGetTickCount();
    bool ok = true;
    uint32_t all = 0;
    struct res r;
    if (res_find("SSB ", 0, &r)) all = r.length & ~7u;
    while (patch_left && ok && xTaskGetTickCount() - t0 < 250) {
        uint32_t n = patch_left < sizeof b ? patch_left : sizeof b;
        res_read(patch_at, b, n);
        ok = si_patch(b, (int)(n / 8));
        patch_at += n; patch_left -= n;
    }
    if (ok && patch_left) { tuner.loading = (uint8_t)(all > patch_left ? 1 + (all - patch_left) * 99 / all : 1); return; }
    if (ok && si_patched()) { tuner.loading = 0; tries = 0; ways(); return; }
    if (++tries < 3) { start(); return; }
    tries = 0; tuner.loading = 0; tuner.fault = true;
}
/* A sideband is tuned by its beat alone as long as that is near: no gap while the knob is turned. */
static void go(uint32_t hz) {
    unswept();
    if (tuner.seeking) si_stop();
    tuner.seeking = 0; asked = xTaskGetTickCount();
    at(hz);
    int32_t off = (int32_t)(here() - chip_at * 1000) + tuner.beat;
    if (chip >= SI_LSB && chip == kind() && chip_at && !busy && !want && !tuner.fault && off >= -2000 && off <= 2000) { si_beat(off); return; }
    want = tuner.khz;
    if (tuner.fault) start();                                 /* it did not answer: once more */
}

void bcast_open(void) {
    dsp_rest();                                               /* the receivers' noise and their part of the amplifier */
    memset(&tuner, 0, sizeof tuner);
    memset(&more, 0, sizeof more);
    tuner.more = &more;
    tuner.edit = tuner.sweeping = -1;
    uint32_t hz = 0;
    if (cp_get(CP_KEY_RADIO_BANDS, left, sizeof left) != sizeof left) memset(left, 0, sizeof left);
    if (cp_get(CP_KEY_RADIO_HZ, &hz, 4) != 4 || hz < 153000 || hz > 108000000 || (hz > 30000000 && hz < 64000000)) hz = HZ_OF(was_left(TUNER_FM));
    tuner.band = (uint8_t)band_of(hz / 1000);
    if (tuner.band != TUNER_FM) tuner.mode = MODE_OF(was_left(slot(hz / 1000)));
    tuner.on = true;
    go(hz);
    start();
}
void bcast_close(void) {
    if (!tuner.on) return;
    bcast_sounds = false;
    si_off();
    tuner.on = false;
    uint32_t hz = here();
    if (config_partial) return;
    config_lock(true); cp_set((const struct cp_setting[]){{CP_KEY_RADIO_HZ, 4, &hz}, {CP_KEY_RADIO_BANDS, sizeof left, left}}, 2); config_lock(false);      /* writes only what is new */
}
static void change(uint32_t hz, uint8_t mode) {
    int band = band_of(hz / 1000);
    if (slot(hz / 1000) != slot(tuner.khz)) tuner.swept = 0;
    tuner.band = (uint8_t)band;
    if (band != TUNER_FM) tuner.mode = mode;
    go(hz);
    if (sort(chip) != sort(kind())) { bcast_sounds = false; start(); return; }
    if (chip != kind()) { chip = (uint8_t)kind(); si_side(chip); }
    ways();
}
static void back_to(int s) { uint32_t v = was_left(s); change(HZ_OF(v), MODE_OF(v)); }
void bcast_band(int d) { back_to((slot(tuner.khz) + SLOTS + d) % SLOTS); }
/* AM, then the sideband that is usual there, below 10 MHz the lower one, then the other. */
int bcast_mode(void) {
    struct res r;
    if (tuner.band == TUNER_FM) return S_FM_ALONE;
    if (!res_find("SSB ", 0, &r)) return S_NO_PATCH;
    int first = tuner.khz < 10000 ? TUNER_LSB : TUNER_USB, m = tuner.mode;
    change(here(), (uint8_t)(m == TUNER_AM ? first : m == first ? TUNER_LSB + TUNER_USB - first : TUNER_AM));
    return 0;
}
void bcast_step(int n) {
    const struct tuner_band *b = &tuner_bands[tuner.band];
    bool side = kind() >= SI_LSB;
    int32_t k = side ? 1000 : 1, s = side ? steps[2][fine] : (int32_t)step_of(tuner.band), v = (int32_t)(side ? here() : tuner.khz), low = (int32_t)b->from * k, high = (int32_t)b->to * k;
    if (tuner.band == TUNER_MW && !side && s == 9) low = 522;          /* 531, 540 ... */
    if (tuner.band == TUNER_SW && (n > 6 || n < -6)) n *= 4;  /* turned fast */
    v = n > 0 ? v / s * s + n * s : (v + s - 1) / s * s + n * s;
    go((uint32_t)(v > high ? low - low % s + (low % s ? s : 0) : v < low ? high / s * s : v) * (side ? 1 : 1000));
}
void bcast_seek(int d) {
    if (busy || want || !tuner.on || tuner.fault || tuner.sweeping >= 0) return;
    const struct tuner_band *b = &tuner_bands[tuner.band];
    if (kind() >= SI_LSB) {                                   /* the chip does not seek there: 5 kHz on */
        uint32_t v = d > 0 ? here() / 5000 * 5000 + 5000 : (here() + 4999) / 5000 * 5000 - 5000;
        go(v > b->to * 1000 ? b->from * 1000 : v < b->from * 1000 ? b->to * 1000 : v);
        return;
    }
    if (!si_seek(d > 0, b->from, b->to, step_of(tuner.band))) return;
    memset(&tuner.rds, 0, sizeof tuner.rds);
    tuner.seeking = (int8_t)d; busy = true; asked = xTaskGetTickCount();
}
bool bcast_go(uint32_t khz) {                                 /* typed */
    for (int i = 0; i < TUNER_BANDS; i++) if (khz >= tuner_bands[i].from && khz <= tuner_bands[i].to) {
        change(khz * 1000, MODE_OF(was_left(slot(khz))));      /* as that band was left */
        return true;
    }
    return false;
}
void bcast_next(int d) {                                      /* the stored one above or below, round */
    uint32_t hz = here(), best = 0, end = 0;
    uint8_t best_is = 0, end_is = 0;
    for (unsigned n = 1; n <= cp_count(CP_BROADCAST); n++) {
        struct { uint32_t hz; uint8_t band; } r;
        cp_peek(CP_BROADCAST, n, offsetof(struct cp_broadcast, hz), &r, 5);
        if (!r.band) continue;
        if (d > 0 ? r.hz > hz && (!best || r.hz < best) : r.hz < hz && r.hz > best) { best = r.hz; best_is = r.band; }
        if (!end || (d > 0 ? r.hz < end : r.hz > end)) { end = r.hz; end_is = r.band; }
    }
    if (!best) { best = end; best_is = end_is; }
    if (!best) return;
    change(best, mode_from(best_is));
}
void bcast_tab(void) { tuner.tab = (uint8_t)((tuner.tab + 1) % (tuner.band == TUNER_FM ? TABS : TAB_TEXT)); }
void bcast_cell(int d) {
    if (!d) { tuner.edit = CELL_STEP; return; }
    do tuner.edit = (int8_t)((tuner.edit + d + CELL_COUNT) % CELL_COUNT); while ((tuner.edit == CELL_BFO && kind() < SI_LSB) || tuner.edit == CELL_SNR || tuner.edit == CELL_ANTENNA);
}
static int within(int v, int most) { return v < 0 ? 0 : v > most ? most : v; }
void bcast_change(int n) {
    int m = sort(kind());
    switch (tuner.edit) {
    case CELL_BFO: tuner.beat = (int16_t)(within(tuner.beat / 10 + 50 + n, 100) * 10 - 500); go(here()); break;
    case CELL_STEP: if (m == 2) fine = (uint8_t)within(fine + n, 3); else { int i = 0; while (steps[m][i] != step_of(tuner.band)) i++; stepped[tuner.band] = (uint8_t)(within(i + n, 3) + 1); } break;
    case CELL_WIDTH: width[m] = (uint8_t)within(width[m] + n, (m == 2 ? (int)(sizeof side_widths / sizeof *side_widths) : m ? (int)(sizeof widths / sizeof *widths) : (int)(sizeof fm_widths / sizeof *fm_widths)) - 1); break;
    case CELL_GAIN: gain[m] = (int8_t)(within(gain[m] + 1 - n, m ? 38 : 27) - 1); break;      /* turned up: louder, but the last is by itself */
    case CELL_VOLUME: settings.volume = (uint8_t)within(settings.volume + n, DSP_VOLUMES - 1); break;
    case CELL_SOFT: rough[m] = n < 0; break;
    }
    ways();
}
void bcast_sweep(void) {
    if (tuner.sweeping >= 0) { go(here()); return; }
    if (busy || want || !tuner.on || tuner.fault) return;
    const struct tuner_band *b = &tuner_bands[tuner.band];
    uint32_t s = step_of(tuner.band), low = (b->from + s - 1) / s, high = b->to / s, k = tuner.khz / s;
    k = k > low + TUNER_BARS / 2 ? k - TUNER_BARS / 2 : low;
    if (k + TUNER_BARS - 1 > high) k = high - low >= TUNER_BARS - 1 ? high - (TUNER_BARS - 1) : low;
    memset(tuner.more->bars, 0, sizeof tuner.more->bars);
    tuner.from = k * s; tuner.each = (uint16_t)s; tuner.sweeping = 0; tuner.tab = TAB_BARS; tuner.swept = 0;
    si_volume(0);
}
int bcast_store(void) {                                       /* or, if it is stored, forget it: what happened */
    struct cp_broadcast r = {.hz = here(), .band = band_code()};
    unsigned n = tuner.stored;
    bool gone = n;
    if (gone) memset(&r, 0, sizeof r);
    else {
        struct cp_broadcast x;
        for (n = 1; n <= cp_count(CP_BROADCAST) && (cp_read(CP_BROADCAST, n, &x), x.band); n++) {}
        if (n > cp_count(CP_BROADCAST)) return S_FULL;
        memcpy(r.name, tuner.rds.name, strlen(tuner.rds.name));
    }
    config_lock(true);
    bool ok = !config_partial && cp_write(CP_BROADCAST, n, &r);
    config_lock(false);
    station();
    return !ok ? S_NOT_STORED : gone ? S_DELETED : S_STORED;
}

void bcast_run(void) {
    TickType_t now = xTaskGetTickCount();
    if (!tuner.on || tuner.fault) return;
    if (tuner.loading) { load(); return; }
    if ((int32_t)(now - warm) < 0) return;
    if (tuner.sweeping >= 0 && !busy) {
        uint32_t f = tuner.from + (uint32_t)tuner.sweeping * tuner.each;
        if (tuner.sweeping == TUNER_BARS || f > tuner_bands[tuner.band].to) {
            unswept();
            tuner.swept = now / 1000 + 1; want = tuner.khz;
        } else if (si_tune(f)) { asked = now; busy = true; } else tuner.fault = true;
    }
    if (want && !busy) {
        if (si_tune(want)) { asked = now; busy = true; chip_at = want; want = 0; } else tuner.fault = true;
        if (chip >= SI_LSB) si_beat(tuner.hz + tuner.beat);
    }
    if (now - looked < (busy ? 20u : 100u)) return;
    looked = now;
    struct si_state s;
    if (!si_look(&s)) { tuner.fault = true; bcast_sounds = false; return; }
    if (tuner.sweeping >= 0 && busy) {
        if (!s.there && now - asked < 1000) return;
        busy = false;
        tuner.more->bars[tuner.sweeping++] = (uint8_t)(s.rssi + 1);
        return;
    }
    tuner.rssi = s.rssi;
    if (busy) {
        if (tuner.seeking && s.khz) tuner.khz = s.khz;
        if (!s.there) { if (now - asked > (tuner.seeking ? 60000u : 3000u)) tuner.fault = true; return; }
        busy = false;
        if (tuner.seeking) { tuner.seeking = 0; if (!want) at(s.khz * 1000); }
        if (want) return;
    }
    tuner.antenna = s.antenna;
    static TickType_t noted;
    if (now - noted >= 500) { noted = now; memmove(tuner.more->past, tuner.more->past + 1, TUNER_PAST - 1); tuner.more->past[TUNER_PAST - 1] = s.rssi; }
    tuner.snr = s.snr; tuner.valid = s.valid; tuner.stereo = s.stereo;
    uint8_t v = settings.muted ? 0 : settings.volume;
    static const uint8_t volume[DSP_VOLUMES] = {0, 18, 24, 30, 36, 41, 46, 51, 57, 63};
    if (v != loud) { loud = v; si_volume(volume[v]); }
    bcast_sounds = v;
    uint16_t b[4]; uint8_t errors;
    if (chip == SI_FM) for (int i = 0; i < 6 && si_rds(b, &errors); i++) { rds_group(&tuner.rds, b, errors); tuner.groups++; }
}
bool bcast_hurry(void) { return tuner.on && (busy || want || tuner.sweeping >= 0); }
