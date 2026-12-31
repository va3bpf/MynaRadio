/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The broadcast radio, between the usual two lines: its settings and how strong it is; the band and the frequency; below
   one of three parts: a sweep of what is around, the stored stations, the station's text. */
#include <stdio.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "look.h"

enum { SETTINGS = 1, METER, BADGES, PAST, FREQ, NAME, TAB, PART, LABELS };      /* 0 and KEYS are view.c's lines */
#define PANEL RGB(0x0B1826)
enum { BARS_H = 50 };

FAST static void past_line(uint16_t *line, int row, const void *arg) {
    const uint8_t *v = arg;
    for (int x = 0; x < TUNER_PAST; x++) {
        int top = 39 - (v[x] > 72 ? 36 : v[x] / 2);
        if (row == 39) line[x] = ACCENT; else if (row >= top) line[x] = row == top ? INK : mix(ACCENT, BACK, 7);
    }
}
struct bars { uint8_t high[TUNER_BARS]; int8_t here; };       /* in pixels; the bar we are at, -1: none */
FAST static void bars_line(uint16_t *line, int row, const void *arg) {
    const struct bars *b = arg;
    if (row == BARS_H - 1) { for (int x = 0; x < 3 * TUNER_BARS - 1; x++) line[x] = LINES; return; }
    int up = BARS_H - 1 - row;
    for (int i = 0; i < TUNER_BARS; i++) {
        bool on = up <= b->high[i];
        if (on || i == b->here) line[3 * i] = line[3 * i + 1] = !on ? RED : i == b->here ? INK : ACCENT;
    }
}

static void khz_text(char *s, size_t n, int band, uint32_t khz) {
    if (band == TUNER_FM) snprintf(s, n, khz % 100 ? "%u.%02u" : "%u.%u", (unsigned)(khz / 1000), (unsigned)(khz % 1000 / (khz % 100 ? 10 : 100)));
    else if (band == TUNER_SW) snprintf(s, n, "%u.%03u", (unsigned)(khz / 1000), (unsigned)(khz % 1000));
    else snprintf(s, n, "%u", (unsigned)khz);
}
static int band_at(uint32_t khz) { for (int i = TUNER_BANDS; --i > 0; ) if (khz >= tuner_bands[i].from && khz <= tuner_bands[i].to) return i; return TUNER_FM; }
const struct tuner_part tuner_parts[TUNER_PARTS] = {{1800, 2000, 1900, 160, true}, {3500, 4000, 3750, 80, true}, {5900, 6200, 6070, 49, false}, {7000, 7299, 7150, 40, true}, {7300, 7450, 7350, 41, false}, {9400, 9900, 9500, 31, false},
    {10100, 10150, 10120, 30, true}, {11600, 12100, 11800, 25, false}, {13570, 13870, 13650, 22, false}, {14000, 14350, 14200, 20, true}, {15100, 15830, 15300, 19, false}, {17480, 17900, 17650, 16, false},
    {18068, 18168, 18130, 17, true}, {21000, 21449, 21300, 15, true}, {21450, 21850, 21600, 13, false}, {24890, 24990, 24950, 12, true}, {25670, 26100, 25800, 11, false}, {28000, 29700, 28400, 10, true},
    {2300, 2495, 0, 120, false}, {3200, 3400, 0, 90, false}, {4750, 5060, 0, 60, false}, {5330, 5410, 0, 60, true}, {18900, 19020, 0, 15, false}};
static const char *band_text(char *s, size_t n, const struct tuner *t) {
    static const uint8_t name[TUNER_BANDS] = {S_BAND_FM, S_BAND_LW, S_BAND_MW, S_BAND_SW};
    if (t->band != TUNER_FM) for (int i = 0; i < TUNER_PARTS; i++) if (t->khz >= tuner_parts[i].from && t->khz <= tuner_parts[i].to) { snprintf(s, n, text(tuner_parts[i].ham ? S_METRES_HAM : S_METRES), tuner_parts[i].metres); return s; }
    snprintf(s, n, "%s", text(name[t->band]));
    return s;
}

static const char *mode_text(int band, int mode) { static const char s[3][4] = {"AM", "LSB", "USB"}; return band == TUNER_FM ? "FM" : s[mode]; }

static void settings(const struct tuner *t) {
    static const uint8_t name[CELL_COUNT] = {S_STEP, S_BANDWIDTH, S_GAIN, S_LOUDNESS, S_BFO, S_SOFT, S_NOISE, S_ANTENNA};
    char says[CELL_COUNT][TEXT_MOST + 1], what[CELL_COUNT][TEXT_MOST + 1];
    bool side = t->band != TUNER_FM && t->mode != TUNER_AM;
    if (!side) snprintf(says[CELL_STEP], sizeof *says, "%uk", t->step);
    else if (t->step >= 1000) snprintf(says[CELL_STEP], sizeof *says, "%uk", t->step / 1000);
    else snprintf(says[CELL_STEP], sizeof *says, t->step % 100 ? "0.%02uk" : "0.%uk", t->step / (t->step % 100 ? 10 : 100));
    snprintf(says[CELL_WIDTH], sizeof *says, "%s", t->width ? t->width : text(S_BY_ITSELF));
    if (t->gain < 0) snprintf(says[CELL_GAIN], sizeof *says, "%s", text(S_BY_ITSELF)); else snprintf(says[CELL_GAIN], sizeof *says, t->gain ? "-%d" : "%d", t->gain);
    snprintf(says[CELL_VOLUME], sizeof *says, "%u", t->volume);
    if (side) snprintf(says[CELL_BFO], sizeof *says, t->beat ? "%+d" : "%d", t->beat); else strcpy(says[CELL_BFO], "--");
    snprintf(says[CELL_SOFT], sizeof *says, "%s", text(t->soft ? S_ON : S_OFF));
    snprintf(says[CELL_SNR], sizeof *says, "%u", t->snr);
    snprintf(says[CELL_ANTENNA], sizeof *says, "%u", t->antenna);
    struct item it[4 * CELL_COUNT];
    int n = 0;
    for (int i = 0; i < CELL_COUNT; i++) {
        int16_t x = (int16_t)(5 + i % 4 * 35), y = (int16_t)(i / 4 * 41);
        bool on = i == t->edit;
        snprintf(what[i], sizeof *what, "%s", text(name[i]));
        it[n++] = RECT(x, y, 33, 39, 3, on ? ACCENT : LINES); it[n++] = RECT((int16_t)(x + 1), (int16_t)(y + 1), 31, 37, 2, on ? ACCENT : PANEL);
        it[n++] = TEXT(T, what[i], (int16_t)(x + 16), (int16_t)(y + 1), on ? BACK : DIM, CENTER);
        it[n++] = TEXT(T, says[i], (int16_t)(x + 16), (int16_t)(y + 20), on ? BACK : i == CELL_BFO && !side ? FAINT : INK, CENTER);
    }
    box(SETTINGS, 0, 27, 145, 81, BACK, it, n);
}

/* S9 is 50 uV below 30 MHz and 5 uV above, 34 and 14 dBuV; a step 6 dB */
static void meter(const struct tuner *t) {
    static const char *const scale[] = {"1", "5", "9", "+20"};
    static const uint8_t at[] = {8, 31, 54, 73};
    char a[8], p[8], b[16], f[2][TEXT_MOST + 1];
    int over = t->rssi - (t->band == TUNER_FM ? 14 : 34), s = over >= 0 ? 9 : 9 + (over - 5) / 6, lit = over >= 0 ? 9 + (over + 5) / 10 : s < 0 ? 0 : s, n = 0;
    struct item it[32];
    it[n++] = RECT(0, 0, 90, 80, 3, LINES); it[n++] = RECT(1, 1, 88, 78, 2, PANEL);
    for (int i = 0; i < COUNT(scale); i++) it[n++] = TEXT(T, scale[i], at[i], 1, i > 2 ? RED : DIM, CENTER);
    for (int i = 0; i < 13; i++) it[n++] = RECT((int16_t)(6 + 6 * i), 19, 4, 11, 1, i >= lit ? LINES : i < 5 ? ACCENT : i < 9 ? GREEN : RED);
    snprintf(a, sizeof a, "S%d", s < 0 ? 0 : s); snprintf(p, sizeof p, over > 0 ? "+%d" : "", over); snprintf(b, sizeof b, over > 0 ? "%u dB" : "%u dBuV", t->rssi);
    it[n++] = TEXT(B, a, 6, 34, INK, LEFT); it[n++] = TEXT(B, p, (int16_t)(6 + text_width(&B, a)), 34, RED, LEFT); it[n++] = TEXT(T, b, 85, 35, INK, RIGHT);
    bool fm = t->band == TUNER_FM;
    snprintf(f[0], sizeof *f, "%s", fm ? "RDS" : "AGC"); snprintf(f[1], sizeof *f, "%s", text(fm ? S_STEREO : S_ON_AIR));
    uint16_t ink[2] = {fm ? t->rds.pi ? ACCENT : FAINT : t->gain < 0 ? YELLOW : FAINT, (fm ? t->stereo : t->valid) ? GREEN : FAINT};
    int16_t x = 6;
    for (int i = 0; i < 2; i++) { it[n++] = RECT(x, 63, 5, 5, 1, ink[i]); it[n++] = TEXT(T, f[i], (int16_t)(x + 7), 57, ink[i], LEFT); x = (int16_t)(x + 11 + text_width(&T, f[i])); }
    box(METER, 146, 27, 90, 80, BACK, it, n);
}

static void station_row(struct item *it, int *n, int row, char say[2][30], uint32_t hz, int mode, const char *name, bool here) {
    int16_t y = (int16_t)(23 * row);
    if (here) { it[(*n)++] = RECT(5, y, 230, 22, 3, PICKED); it[(*n)++] = RECT(5, (int16_t)(y + 3), 3, 16, 1, ACCENT); }
    if (!hz) return;
    uint32_t khz = hz / 1000;
    int band = band_at(khz);
    char f[10];
    khz_text(f, sizeof f, band, khz);
    snprintf(say[0], sizeof *say, "%s", name); snprintf(say[1], sizeof *say, "%s %s", f, mode_text(band, mode));
    it[(*n)++] = TEXT(B, cut(say[0], &B, 216 - 16 - text_width(&B, say[1])), 16, (int16_t)(y + 1), INK, LEFT);
    it[(*n)++] = TEXT(B, say[1], 228, (int16_t)(y + 1), here ? ACCENT : DIM, RIGHT);
}

/* One piece of a long text, as many whole words as there is room for. How many pieces there are. */
static int piece(const char *s, int room, int want, char out[66]) {
    int k = 0;
    for (;; k++) {
        char one[66];
        while (*s == ' ') s++;
        if (!*s) return k;
        snprintf(one, sizeof one, "%s", s);
        size_t n = strlen(one);
        while (n > 1 && ((s[n] && s[n] != ' ') || text_width(&T, one) > room)) one[--n] = 0;
        if (n == 1 && s[1] && s[1] != ' ') {                  /* a word that is too long */
            snprintf(one, sizeof one, "%s", s); n = strlen(one);
            while (n > 1 && ((s[n] & 0xC0) == 0x80 || text_width(&T, one) > room)) one[--n] = 0;
        }
        if (k == want) strcpy(out, one);
        s += n;
    }
}

void view_radio(const struct home *h) {
    const struct tuner *t = h->tuner;
    char a[24], b[TEXT_MOST + 1], c[TEXT_MOST + 1], d[TEXT_MOST + 1];
    bool fm = t->band == TUNER_FM;
    struct item it[20];
    int n = 0;
    settings(t);
    meter(t);

    /* what it is, and which of the stored ones */
    uint16_t hue = fm ? ACCENT : YELLOW;
    band_text(b, sizeof b, t);
    const char *mode = mode_text(t->band, t->mode);
    bool side = !fm && t->mode != TUNER_AM;
    int16_t w = (int16_t)(text_width(&T, mode) + 12), w2 = (int16_t)(text_width(&T, b) + 12);
    if (h->note) snprintf(c, sizeof c, "%s", text(h->note)); else if (t->stored) snprintf(c, sizeof c, text(S_STATION_OF), t->stored, t->count); else snprintf(c, sizeof c, text(S_STATIONS), t->count);
    it[n++] = RECT(5, 1, w, 19, 4, hue); it[n++] = TEXT(T, mode, (int16_t)(5 + w / 2), 2, BACK, CENTER);
    it[n++] = RECT((int16_t)(10 + w), 1, w2, 19, 4, hue); it[n++] = RECT((int16_t)(11 + w), 2, (int16_t)(w2 - 2), 17, 3, BACK); it[n++] = TEXT(T, b, (int16_t)(10 + w + w2 / 2), 2, hue, CENTER);
    it[n++] = TEXT(T, cut(c, &T, 235 - (18 + w + w2)), 235, 2, h->note ? YELLOW : DIM, RIGHT);
    box(BADGES, 0, 111, LCD_W, 21, BACK, it, n);

    box_over(PAST, 5, 136, TUNER_PAST, 40, PANEL, 0, 0, past_line, t->more->past, t->more->past, sizeof t->more->past);
    bool types = h->entry[0];
    const char *unit = t->band == TUNER_SW && !types ? "MHz" : fm ? "MHz" : "kHz";
    if (types) snprintf(a, sizeof a, "%s", h->entry); else khz_text(a, sizeof a, t->band, t->khz);
    char tens[4];                                             /* of Hz, small, below the unit */
    snprintf(tens, sizeof tens, "%02u", t->hz / 10 % 100);
    int16_t right = (int16_t)(172 - text_width(&T, unit) - 5);
    n = 0;
    it[n++] = TEXT(font_saira40, a, right, -4, types ? ACCENT : t->seeking ? YELLOW : INK, RIGHT); it[n++] = TEXT(T, unit, 172, 11, DIM, RIGHT);
    if (side && !types) it[n++] = TEXT(B, tens, 172, 27, INK, RIGHT);
    if (types) it[n++] = RECT((int16_t)(right + 1), 8, 2, 32, 0, ACCENT);
    box(FREQ, 64, 134, 172, 44, BACK, it, n);

    /* below the frequency what the station sends: its text a piece every 3 s, else its name. On the left the stored name */
    char says[66] = "";
    bool quiet = !t->fault && !t->seeking && t->sweeping < 0;
    const char *sent = !quiet || !fm ? "" : t->rds.text[0] ? t->rds.text : t->rds.said[0] ? t->rds.said : t->rds.name;
    const char *name = t->fault ? text(S_NO_CHIP) : !quiet ? text(S_SEEKING) : t->name[0] ? t->name : !sent[0] ? text(S_NOT_KEPT) : sent == t->rds.text ? t->rds.name : "";
    snprintf(d, sizeof d, "%s", name);
    n = 0;
    it[n++] = TEXT(B, sent[0] ? cut(d, &B, 90) : d, 5, 1, t->fault ? RED : !quiet ? YELLOW : name[0] && (sent[0] || t->name[0]) ? ACCENT : FAINT, LEFT);
    if (sent[0]) {
        int room = 230 - (d[0] ? text_width(&B, d) + 8 : 0), all = piece(sent, room, -1, says);
        if (all) piece(sent, room, sent == t->rds.said ? all - 1 : (int)(h->now / 3 % (uint32_t)all), says);
        it[n++] = TEXT(T, says, 235, 2, INK, RIGHT);
    }
    box(NAME, 0, 179, LCD_W, 21, BACK, it, n);

    static const uint8_t tab[TABS] = {S_MENU_SCOPE, S_TAB_STATIONS, S_TAB_TEXT};
    char tabs[TABS][TEXT_MOST + 1];
    int16_t x = 8;
    n = 0;
    it[n++] = RECT(5, 20, 230, 1, 0, LINES);
    for (int i = 0; i < TABS; i++) {
        snprintf(tabs[i], sizeof *tabs, "%s", text(tab[i]));
        int16_t wide = (int16_t)text_width(&B, tabs[i]);
        it[n++] = TEXT(B, tabs[i], x, 0, i == t->tab ? ACCENT : i == TAB_TEXT && !fm ? LINES : DIM, LEFT);
        if (i == t->tab) it[n++] = RECT(x, 19, wide, 2, 0, ACCENT);
        x = (int16_t)(x + wide + 18);
    }
    if (t->tab == TAB_BARS && t->swept) { ago_text(b, sizeof b, h->now + 1 > t->swept ? h->now + 1 - t->swept : 0); it[n++] = TEXT(T, b, 235, 1, FAINT, RIGHT); }
    box(TAB, 0, 201, LCD_W, 22, BACK, it, n);

    /* PART and LABELS are the same place for all three, so that nothing of another is left */
    static uint8_t shown = TABS;
    if (shown != t->tab) { shown = t->tab; boxes_forget(PART, LABELS); }
    n = 0;
    if (t->tab == TAB_BARS) {
        struct bars bars;
        bool any = t->swept || t->sweeping >= 0;
        int low = 255, high = 0;
        for (int i = 0; i < TUNER_BARS; i++) if (t->more->bars[i]) { if (t->more->bars[i] < low) low = t->more->bars[i]; if (t->more->bars[i] > high) high = t->more->bars[i]; }
        int span = high - low < 25 ? 25 : high - low;
        for (int i = 0; i < TUNER_BARS; i++) bars.high[i] = (uint8_t)(t->more->bars[i] ? 2 + (t->more->bars[i] - low) * (BARS_H - 5) / span : 0);
        uint32_t k = t->each ? (t->khz - t->from + t->each / 2) / t->each : TUNER_BARS;
        bars.here = (int8_t)(any && t->khz + t->each / 2 >= t->from && k < TUNER_BARS && band_at(t->from) == t->band ? (int)k : -1);
        if (!any) { it[n++] = TEXT(T, text(S_KEY_SWEEP), 112, 16, DIM, CENTER); box(PART, 0, 224, LCD_W, 53, BACK, it, n); box(LABELS, 0, 277, LCD_W, 19, BACK, 0, 0); }
        else {
            box_over(PART, 8, 226, 3 * TUNER_BARS - 1, BARS_H, BACK, 0, 0, bars_line, &bars, &bars, sizeof bars);
            char f[3][10];
            for (int i = 0; i < 3; i++) khz_text(f[i], sizeof *f, band_at(t->from), t->from + (uint32_t)(i * (TUNER_BARS - 1) / 2) * t->each);
            struct item l[] = {TEXT(T, f[0], 8, 0, FAINT, LEFT), TEXT(T, f[1], 120, 0, FAINT, CENTER), TEXT(T, f[2], 232, 0, FAINT, RIGHT)};
            box(LABELS, 0, 277, LCD_W, 18, BACK, l, 3);
        }
    } else if (t->tab == TAB_STATIONS) {
        char say[3][2][30];
        snprintf(d, sizeof d, "%s", t->stored ? t->name : text(S_NOT_KEPT));
        station_row(it, &n, 0, say[0], t->more->near[0].hz, t->more->near[0].mode, t->more->near[0].name, false); station_row(it, &n, 1, say[1], t->khz * 1000 + t->hz, t->mode, d, true); station_row(it, &n, 2, say[2], t->more->near[1].hz, t->more->near[1].mode, t->more->near[1].name, false);
        box(PART, 0, 224, LCD_W, 72, BACK, it, n);
    } else {
        char one[66], two[66] = "";                           /* on two lines, parted at a blank */
        snprintf(one, sizeof one, "%s", t->rds.text);
        if (text_width(&T, one) > 224) {
            int k = (int)strlen(one);
            while (k > 0 && (one[k] != ' ' && one[k] ? true : (one[k] = 0, text_width(&T, one) > 224))) k--;
            if (k > 0) snprintf(two, sizeof two, "%s", t->rds.text + k + 1);
        }
        bool none = !one[0];
        if (none) snprintf(one, sizeof one, "%s", text(S_NO_TEXT));
        it[n++] = TEXT(T, one, 8, 4, none ? DIM : INK, LEFT); it[n++] = TEXT(T, two, 8, 22, INK, LEFT);
        if (t->rds.pi) { snprintf(a, sizeof a, "PI %04X", t->rds.pi); it[n++] = TEXT(T, a, 232, 48, DIM, RIGHT); }
        box(PART, 0, 224, LCD_W, 72, BACK, it, n);
    }

    char l[TEXT_MOST + 1], m[TEXT_MOST + 1], r[TEXT_MOST + 1];
    bool sets = t->edit >= 0;
    snprintf(l, sizeof l, "%s", text(sets ? S_KEY_ARROWS : fm ? S_KEY_PAGE : S_KEY_MODE)); snprintf(m, sizeof m, "%s", text(sets ? S_KEY_CHANGE : S_KEY_SETTINGS));
    snprintf(r, sizeof r, "%s", text(sets ? S_KEY_EXIT : t->tab != TAB_STATIONS ? S_KEY_BAND : t->stored ? S_KEY_FORGET : S_KEY_STORE));
    keys_are(l, m, r);
}
