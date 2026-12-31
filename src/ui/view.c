/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <stdio.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "look.h"
#undef BACK

#define BACK    RGB(0x08111B)
#define BAR     RGB(0x24394C)                                /* the top line and the keys' */
#define RIM     RGB(0x4A6680)
#define ONACC   RGB(0x04202C)
#define GCARD   RGB(0x10291F)
#define RCARD   RGB(0x341619)
#define GDIM    RGB(0xA9D8BD)
#define RDIM    RGB(0xF0B9B7)
#define ANY(f, s, x_, y_, c, a) (struct item){.font = (f), .text = (s), .x = (int16_t)(x_), .y = (int16_t)(y_), .color = (c), .align = (a)}

/* A card is a thin line round the background. It is sent in strips, so that the meter can change without the rest:
   each strip has the card's two rectangles from its own top, `up` rows below the card's. */
#define ROUND 4
#define CARD_X 6
#define CARD_W 228
#define CARD(up, h, rim, in) RECT(0, -(up), CARD_W, h, ROUND, rim), RECT(1, 1 - (up), CARD_W - 2, (h) - 2, ROUND - 1, in)

enum { B_TOP, B_HEAD, B_MAIN, B_METER, B_SET, B_TITLE = 3, B_PAGE, B_LINE = 11, B_FOOT = 13, B_BLANK, B_ALL };      /* B_PAGE to 10: the page's */
enum { TOP_H = 23, MAIN_Y = 30, MAIN_H = 180, LINE_Y = 216, LINE_H = 33, FOOT_Y = 296, PAGE_Y = 94, PAGE_H = 194 };
static const uint16_t own[CHANNELS] = {ACCENT, YELLOW, VIOLET};      /* the letters' colours, on every page */

static int showing = -1;                                      /* 0 the channels, else the page */
static void page_is(int s) {
    if (showing == s) return;
    if (showing >= PAGE_GPS) showing = -1;                   /* it had all of the screen */
    bool all = showing < 0;
    showing = s;
    if (all) { boxes_forget(0, BOXES - 1); box(B_ALL, 0, 0, LCD_W, LCD_H, BACK, 0, 0); return; }
    boxes_forget(B_HEAD, B_LINE + 1);
    boxes_forget(B_BLANK, B_BLANK);
    box(B_BLANK, 0, TOP_H, LCD_W, FOOT_Y - TOP_H, BACK, 0, 0);
}

static void frequency(uint32_t hz, char big[8], char small[4]) {
    snprintf(big, 8, "%u.%03u", (unsigned)(hz / 1000000 % 1000), (unsigned)(hz / 1000 % 1000));
    snprintf(small, 4, "%02u", (unsigned)(hz / 10 % 100));
}

/* 433.500, and what is below a kHz only if there is something. */
static void short_frequency(uint32_t hz, char s[12]) {
    int n = snprintf(s, 12, "%u.%05u", (unsigned)(hz / 1000000 % 1000), (unsigned)(hz / 10 % 100000));
    for (int k = 0; k < 2 && s[n - 1] == '0'; k++) s[--n] = 0;
}

/* OpenDMR's scale: S1 is -121 dBm, S9 -73, 6 dB a unit. The result: how many of 13 steps, S1 to S9 and +10 to +40 dB. */
static int meter(int dbm, char s[4], char plus[6]) {        /* S9 and, apart, +20 */
    int over = dbm + 73, u = (dbm + 127) / 6;
    u = u < 0 ? 0 : u > 9 ? 9 : u;
    snprintf(s, 4, "S%d", u);
    plus[0] = 0;
    if (over > 0) snprintf(plus, 6, "+%d", over > 99 ? 99 : over);
    return over <= 0 ? u : over > 40 ? 13 : 9 + (over + 9) / 10;
}
/* And their colours, as OpenDMR's: from green to yellow, over S9 red; those not reached are a faint tint of the same. */
static uint16_t meter_colour(int i, bool on) {
    static const uint8_t lo[3] = {0x3D, 0xD9, 0x7F}, hi[3] = {0xFF, 0xD0, 0x3A}, over[3] = {0xFF, 0x5A, 0x55}, off[3] = {0x16, 0x29, 0x3C};
    int c[3];
    for (int k = 0; k < 3; k++) { c[k] = i > 8 ? over[k] : lo[k] + (hi[k] - lo[k]) * i / 8; if (!on) c[k] = off[k] + (c[k] - off[k]) / 6; }
    return (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
}

void ago_text(char *s, int n, uint32_t seconds);
static void ago(char *s, size_t n, uint32_t seconds) {
    if (seconds < 60) snprintf(s, n, text(S_NOW));
    else if (seconds < 3600) snprintf(s, n, text(S_MINUTES), (unsigned long)(seconds / 60));
    else snprintf(s, n, text(S_HOURS), (unsigned long)(seconds / 3600));
}

/* What is too long ends in two points. */
static const char *fit(char *s, const font_t *f, int w) {
    size_t n = strlen(s);
    if (text_width(f, s) <= w) return s;
    w -= text_width(f, "..");
    while (n && text_width(f, s) > w) { do n--; while (n && (s[n] & 0xC0) == 0x80); s[n] = 0; }
    if (n > 22) n = 22;
    strcpy(s + n, "..");
    return s;
}
static bool named(const struct chan *c) { return c->memory && c->name[0]; }
static bool analog(const struct chan *c) { return c->mode <= MODE_FM_WIDE || c->mode >= MODE_AM; }
static bool plain(const struct home *h) { return h->page == PAGE_HOME || h->page == PAGE_ENTRY; }      /* the channels; a frequency is typed there too */

/* The GPS: a pin as on a map, filled while the place is known, else only its grey outline. */
enum { PIN_X = 148, PIN_Y = 9, PIN_TIP = 9 };                 /* the middle of its round part; how far below that it ends */
FAST static void pin_line(uint16_t *line, int row, const void *arg) {
    int fix = *(const int *)arg;
    float y = (float)(row - PIN_Y);
    if (fix < 0 || y < -5 || y > PIN_TIP) return;
    for (int x = -6; x <= 6; x++) {
        float d = y < 2 ? __builtin_sqrtf((float)(x * x) + y * y) - 5 : (__builtin_fabsf((float)x) - (PIN_TIP - y) * .655f) * .837f;      /* how far outside of it */
        float in = fix ? .5f - d : 1.2f - __builtin_fabsf(d + .7f);
        if (in > 0) line[PIN_X + x] = mix(fix ? GREEN : DIM, line[PIN_X + x], in < 1 ? (unsigned)(in * 15) : 15);
    }
}
static void top(const struct home *h) {
    char a[8], here[8];
    bool local = h->utc && h->offset != NO_OFFSET;           /* our time; while no time zone is set UTC, with a Z */
    clock_text(here, sizeof here, h->utc + (local ? (uint32_t)(h->offset * 900) : 0));
    if (!h->utc) strcpy(here, "--:--");
    if (h->utc && !local) strcat(here, "Z");
    bool known = h->battery <= 100;
    uint16_t ink = known && h->battery < 15 ? RED : INK;
    if (known) snprintf(a, sizeof a, "%d%%", h->battery); else strcpy(a, "--");
    struct item it[] = {TEXT(T, here, 14, 3, INK, LEFT), TEXT(T, h->muted ? text(S_MUTE) : "", 100, 3, YELLOW, RIGHT), TEXT(T, h->bluetooth ? text(S_BLUETOOTH) : "", 136, 3, ACCENT, RIGHT),
        TEXT(T, a, 194, 3, ink, RIGHT), RECT(199, 5, 22, 13, 2, ink), RECT(200, 6, 20, 11, 1, BAR), RECT(221, 9, 2, 5, 0, ink),      /* the battery, how full it is */
        RECT(201, 7, (int16_t)((h->battery * 18 + 50) / 100), 9, 0, ink)};
    int pin = !h->gps_on ? -1 : h->gps->fix > 0;
    box_over(B_TOP, 0, 0, LCD_W, TOP_H, BAR, it, COUNT(it) - (!known || h->battery < 3), pin_line, &pin, &pin, sizeof pin);
}

/* The channel in use: one card, whose colour says that it receives or transmits. Who talks stands where its name or
   frequency was, the rest stays where it is. */
static struct { uint16_t rim, in, hue, soft; } look;

static void head(const struct home *h, const struct chan *c, int i) {
    char l[2] = {(char)('A' + i), 0}, a[8];
    bool talks = h->sending || h->receiving, name = named(c) && talks && !analog(c);      /* a caller is where the name was */
    if (c->memory) snprintf(a, sizeof a, "%03u", c->memory); else snprintf(a, sizeof a, "VFO");
    const char *also = talks ? "" : c->memory ? h->zone : c->name, *mode = h->note ? text(h->note) : mode_name(c->mode);
    struct item it[] = {
        CARD(0, MAIN_H, look.rim, look.in), RECT(12, 7, 24, 22, 3, own[i]), TEXT(B, l, 24, 8, ONACC, CENTER),
        TEXT(B, name ? c->name : a, 44, 8, name || !c->memory ? INK : DIM, LEFT), TEXT(T, also, 76, 9, DIM, LEFT),
        TEXT(B, mode, 216, 8, h->note ? YELLOW : own[i], RIGHT),
        ANY(&B, h->note || talks ? "" : h->scanning ? text(S_MENU_SCAN) : h->monitor ? text(S_MONITOR) : "", 208 - text_width(&B, mode), 8, YELLOW, RIGHT),
    };
    box(B_HEAD, CARD_X, MAIN_Y, CARD_W, 31, BACK, it, COUNT(it));
}

enum { STRIP = 31, METER = 109, SET = 150 };                 /* where in the card the frequencies, the meter and the settings begin */

/* The two frequencies of a VFO, one above the other; marked: the one that the knob and the digits change. */
static void two(const struct home *h, const struct chan *c) {
    char big[2][8], small[2][4];
    struct item it[22] = {CARD(STRIP, MAIN_H, look.rim, look.in)};
    int n = 2, typed = h->page == PAGE_ENTRY && !c->memory ? (int)strlen(h->entry) : -1;
    for (int i = 0; i < 2; i++) {
        bool on = c->memory ? !i : h->on_tx == (bool)i, entry = on && typed >= 0;
        int y = 37 * i - 12;
        frequency(i ? chan_tx(c) : c->hz, big[i], small[i]);
        if (entry) { snprintf(big[i], sizeof big[i], "%.7s", h->entry); snprintf(small[i], sizeof small[i], "%.2s", typed > 7 ? h->entry + 7 : ""); }
        int w = text_width(&font_saira40, big[i]);
        it[n++] = ANY(&font_saira40, big[i], 11, y, entry ? ACCENT : on ? INK : FAINT, LEFT);
        it[n++] = ANY(&font_saira22, small[i], 14 + w, y + 21, entry ? ACCENT : on ? DIM : FAINT, LEFT);
        it[n++] = ANY(&T, i ? text(S_TX) : text(S_RX), 216, y + 12, i ? RED : GREEN, RIGHT);
        if (on && !c->memory) it[n++] = RECT(3, (int16_t)(y + 18), 4, 28, 2, ACCENT);
        if (entry && typed < 9) it[n++] = RECT((int16_t)(typed > 7 ? 16 + w + text_width(&font_saira22, small[i]) : typed > 6 ? 16 + w : 13 + w), (int16_t)(y + 44), typed > 6 ? 11 : 20, 3, 1, ACCENT);
        if (on && !c->memory && !entry) {                    /* a triangle under each digit that the step changes */
            uint32_t step = param_steps[c->step % param_step_count], unit = 100000;
            for (int d = 4; d < 9; d++, unit /= 10) {
                if (!(step / unit % 10)) continue;
                const font_t *f = d < 7 ? &font_saira40 : &font_saira22;
                const char *all = d < 7 ? big[i] : small[i];
                int at = d < 7 ? d : d - 7;
                char left[8], digit[2] = {all[at], 0};
                snprintf(left, sizeof left, "%.*s", at, all);
                int x = (d < 7 ? 11 : 14 + w) + text_width(f, left) + text_width(f, digit) / 2;
                for (int k = 0; k < 4; k++) it[n++] = RECT((int16_t)(x - 1 - k), (int16_t)(y + 48 + k), (int16_t)(2 * k + 3), 1, 0, DIM);
            }
        }
    }
    box(B_MAIN, CARD_X, MAIN_Y + STRIP, CARD_W, METER - STRIP, BACK, it, n);
}

static const font_t *large(const char *s) { return text_width(&font_roboto26, s) <= 204 && text_whole(&font_roboto26, s) ? &font_roboto26 : &B; }

/* A stored channel: its name large, its frequencies small. */
static void name(const struct chan *c) {
    char f[2][12], no[10];
    short_frequency(c->hz, f[0]); short_frequency(chan_tx(c), f[1]);
    snprintf(no, sizeof no, "CH %u", c->memory);
    struct item it[] = {CARD(STRIP, MAIN_H, look.rim, look.in), ANY(large(named(c) ? c->name : no), named(c) ? c->name : no, 12, large(named(c) ? c->name : no) == &B ? 8 : 1, INK, LEFT),
        TEXT(T, text(S_RX), 12, 38, GREEN, LEFT), TEXT(font_saira20, f[0], 32, 30, DIM, LEFT), TEXT(T, text(S_TX), 12, 58, RED, LEFT), TEXT(font_saira20, f[1], 32, 50, DIM, LEFT)};
    box(B_MAIN, CARD_X, MAIN_Y + STRIP, CARD_W, METER - STRIP, BACK, it, COUNT(it));
}

/* A call or a talk. FM names nobody: the channel stays large. */
static void talk(const struct home *h, const struct chan *c) {
    char f[2][12], t[8], big[8], small[4] = "", also[40], s = h->sending;
    struct item it[12] = {CARD(STRIP, MAIN_H, look.rim, look.in)};
    int n = 2, x = 12;
    for (int i = 0; i < 2; i++) {                            /* the one in use bright */
        const font_t *font = i == s ? &B : &T;
        int wide = text_width(&T, text(i ? S_TX : S_RX));
        short_frequency(i ? chan_tx(c) : c->hz, f[i]);
        it[n++] = ANY(&T, i ? text(S_TX) : text(S_RX), x, 1, i == s ? look.hue : look.soft, LEFT);
        it[n++] = ANY(font, f[i], x + wide + 4, i == s ? 0 : 1, i == s ? INK : look.soft, LEFT);
        x += wide + 18 + text_width(font, f[i]);
    }
    if (analog(c) && named(c)) it[n++] = ANY(large(c->name), c->name, 12, 23, INK, LEFT);
    else if (analog(c)) {
        frequency(s ? chan_tx(c) : c->hz, big, small);
        it[n++] = TEXT(font_saira40, big, 11, 10, INK, LEFT);
        it[n++] = ANY(&font_saira22, small, 14 + text_width(&font_saira40, big), 31, look.soft, LEFT);
    } else {
        const char *who = s ? h->to : h->who[0] ? h->who : "...";
        bool fits = text_width(&font_roboto38, who) <= 204 && text_whole(&font_roboto38, who);
        it[n++] = ANY(fits ? &font_roboto38 : large(who), who, 12, fits ? 16 : 23, INK, LEFT);
    }
    unsigned k = (unsigned)h->seconds;
    snprintf(t, sizeof t, "%u:%02u", k / 60 % 1000, k % 60);
    snprintf(also, sizeof also, "%s", s || analog(c) ? "" : h->also);      /* his name and country say that he talks, too */
    it[n++] = TEXT(B, also[0] ? fit(also, &B, 194 - text_width(&font_saira20, t)) : !s ? analog(c) ? text(S_LISTENING) : text(S_TALKING) : c->power ? text(S_SENDING) : text(S_UNPOWERED), 12, 60, look.hue, LEFT);
    it[n++] = TEXT(font_saira20, t, 216, 52, look.hue, RIGHT);
    box(B_MAIN, CARD_X, MAIN_Y + STRIP, CARD_W, METER - STRIP, BACK, it, n);
}

static void signal(const struct home *h) {
    char m[16], plus[6] = "", d[16];
    struct item it[18] = {CARD(METER, MAIN_H, look.rim, look.in)};
    int n = 2;
    if (h->sending) {                                         /* how much of the longest talk is used */
        unsigned s = h->seconds > TALK_MOST ? TALK_MOST : (unsigned)h->seconds, left = TALK_MOST - s;
        snprintf(m, sizeof m, text(S_LEFT), left / 60, left % 60);
        snprintf(d, sizeof d, text(S_LONGEST), TALK_MOST / 60, TALK_MOST % 60);
        it[n++] = RECT(12, 24, 204, 8, 2, RGB(0x5A2A2D)); it[n++] = RECT(12, 24, (int16_t)(s * 204 / TALK_MOST), 8, 2, RED);
    } else {
        int lit = meter(h->dbm, m, plus);
        snprintf(d, sizeof d, "%d dBm", h->dbm);
        for (int i = 0; i < 13; i++) it[n++] = RECT((int16_t)(12 + 16 * i), 23, 12, 10, 2, meter_colour(i, i < lit));
    }
    it[n++] = TEXT(B, m, 12, 1, INK, LEFT); it[n++] = ANY(&B, plus, 12 + text_width(&B, m), 1, RED, LEFT); it[n++] = TEXT(T, d, 216, 2, look.soft, RIGHT);
    box(B_METER, CARD_X, MAIN_Y + METER, CARD_W, SET - METER, BACK, it, n);
}

/* Whom it calls and what belongs to its mode; in a call, what the signal says. */
static void settings_line(const struct home *h, const struct chan *c) {
    char v[4][25];
    const char *l[4];
    int k = 0, all = 0;
    #define ADD(label, ...) (l[k] = (label), snprintf(v[k++], sizeof v[0], __VA_ARGS__))
    #define VALUE(p) (l[k] = param_name(p, c->mode), param_value(c, p, v[k++], sizeof v[0]))
    if (h->receiving && !h->sending && !analog(c)) {
        ADD("", "%s", h->to);
        if (h->slot) ADD(param_name(P_SLOT, c->mode), "%u", h->slot);
        if (h->code >= 0 && c->mode != MODE_YSF && c->mode != MODE_DSTAR) ADD(param_name(P_CODE, c->mode), c->mode == MODE_P25 ? "%03X" : "%d", h->code);
    } else {
        if (analog(c)) {
            if (h->receiving && !h->sending && h->tone) ADD(text(S_TONE), "%u.%u", h->tone / 10, h->tone % 10); else if (c->tone) VALUE(P_TONE);
            VALUE(P_SQUELCH);
        } else {
            if (params(c->mode)[1] == P_TG) { if (h->callee[0] && !h->sending) ADD("", "%s", h->callee); else if (c->tg) ADD("", c->alone ? "%lu" : "TG %lu", (unsigned long)c->tg); else ADD("", text(S_TG_ALL)); }
            if (c->mode == MODE_DMR) { VALUE(P_SLOT); if (!c->slot) snprintf(v[k - 1], sizeof v[0], text(S_ALL_SHORT)); }      /* short, for the power to fit */
            if (c->mode != MODE_DSTAR) VALUE(P_CODE);
        }
        VALUE(P_POWER); l[k - 1] = "";
        if (k < 3 && !c->memory) VALUE(P_STEP);
    }
    #define WIDE(i) (text_width(&B, v[i]) + (l[i][0] ? text_width(&T, l[i]) + 4 : 0))
    for (int i = 0; i < k; i++) all += WIDE(i);
    if (k > 3 && all + 8 * (k - 1) > 204) {                  /* a long group: without the power, or, if there is none, without what is before it */
        int out = c->power ? k - 1 : k - 2;
        all -= WIDE(out);
        if (out < k - 1) { memcpy(v[out], v[k - 1], sizeof v[0]); l[out] = l[k - 1]; }
        k--;
    }
    while (k > 1 && all + 8 * (k - 1) > 204) { k--; all -= WIDE(k); }      /* a long name */
    struct item it[10] = {CARD(SET, MAIN_H, look.rim, look.in)};
    int n = 2, x = 12, gap = k > 1 ? (204 - all) / (k - 1) : 0;
    if (gap > 26) gap = 26;
    for (int i = 0; i < k; i++) {
        if (l[i][0]) { it[n++] = ANY(&T, l[i], x, 5, look.soft, LEFT); x += text_width(&T, l[i]) + 4; }
        it[n++] = ANY(&B, v[i], x, 4, INK, LEFT); x += text_width(&B, v[i]) + gap;
    }
    box(B_SET, CARD_X, MAIN_Y + SET, CARD_W, MAIN_H - SET, BACK, it, n);
}

/* A channel in one line: a stored one by its name, a VFO by its frequency. */
static void line(int id, int y, int h, const struct home *a, int i, const char *right, bool dim) {
    const struct chan *c = &a->ch[i];
    char l[2] = {(char)('A' + i), 0}, f[12];
    bool n = named(c);
    char own_name[25];
    snprintf(own_name, sizeof own_name, "%s", c->name);
    int wide = n ? text_width(&B, fit(own_name, &B, 164 - text_width(&T, right))) : 0;
    uint16_t ink = dim ? DIM : INK;
    short_frequency(c->hz, f);
    struct item it[] = {CARD(0, h, RIM, BACK), RECT(12, 6, 24, 21, 3, own[i]), TEXT(B, l, 24, 7, ONACC, CENTER),
        n ? TEXT(B, own_name, 44, 7, ink, LEFT) : TEXT(font_saira20, f, 43, 1, ink, LEFT), ANY(&T, n && (wide < 64 ? 112 : 48 + wide) + text_width(&T, f) < 210 - text_width(&T, right) ? f : "", wide < 64 ? 112 : 48 + wide, 8, DIM, LEFT), TEXT(T, right, 216, 8, dim ? FAINT : own[i], RIGHT)};
    box(id, CARD_X, y, CARD_W, h, BACK, it, COUNT(it));
}

/* The pages: the channel in one line, a title, and a card with the rest of the height. */
static int raised;                                            /* the system's pages have no channel above them: this much higher */
static void title(int name, const char *b) {
    struct item it[] = {TEXT(B, text(name), 18, 2, INK, LEFT), TEXT(T, b, 222, 3, DIM, RIGHT)};
    box(B_TITLE, 0, 68 - raised, LCD_W, 22, BACK, it, 2);
}

/* The system menu, as OpenDMR's: large icons, the name under each. */
static void menu(const struct home *h) {
    char s[12];
    snprintf(s, sizeof s, "%d / %d", h->pick + 1, MENUS);
    title(S_MENU, s);
    for (int r = 0; r * 3 < MENUS; r++) {
        char icon[3][2];
        struct item it[12];
        int n = 0;
        for (int i = 3 * r; i < 3 * r + 3 && i < MENUS; i++) {
            int x = 78 * (i % 3);
            bool on = i == h->pick;
            icon[i % 3][0] = (char)('A' + i); icon[i % 3][1] = 0;
            it[n++] = RECT((int16_t)x, 0, 72, 58, ROUND, on ? ACCENT : RIM); it[n++] = RECT((int16_t)(x + 1), 1, 70, 56, ROUND - 1, on ? ACCENT : BACK);
            it[n++] = ANY(&font_icons, icon[i % 3], x + 16, 0, on ? ONACC : INK, LEFT);
            it[n++] = ANY(&B, text(S_MENU_SCAN + i), x + 36, 36, on ? ONACC : INK, CENTER);
        }
        box(B_PAGE + r, CARD_X, 51 + 61 * r, CARD_W, 58, BACK, it, n);
    }
}

static void tiles(const struct home *h, const struct chan *c) {
    const uint8_t *p = params(c->mode);
    title(S_CHANNEL, "");
    for (int r = 0; r < TILES / 2; r++) {
        char v[2][25];
        struct item it[8];
        int n = 0;
        for (int k = 0; k < 2; k++) {
            int i = 2 * r + k, x = 117 * k;
            bool on = i == h->pick;
            if (p[i] == P_NONE) continue;
            if (p[i] == P_TG && h->callee[0]) snprintf(v[k], sizeof v[k], "%s", h->callee); else param_value(c, p[i], v[k], sizeof v[k]);
            it[n++] = RECT((int16_t)x, 0, 111, 44, ROUND, on ? ACCENT : RIM); it[n++] = RECT((int16_t)(x + 1), 1, 109, 42, ROUND - 1, on ? ACCENT : BACK);
            it[n++] = ANY(&T, param_name(p[i], c->mode), x + 10, 3, on ? ONACC : DIM, LEFT);
            it[n++] = ANY(&B, fit(v[k], &B, 92), x + 101, 20, on ? ONACC : INK, RIGHT);
        }
        box(B_PAGE + r, CARD_X, PAGE_Y + 49 * r, CARD_W, 44, BACK, it, n);
    }
}

static void row(int r, bool on, const char *a, const char *b, int mark) {
    int up = r ? 4 + 31 * r : 0, y = 4 + 31 * r - up, high = r == LIST_ROWS - 1 ? PAGE_H - up : r ? 31 : 35;
    struct item it[6] = {CARD(up, PAGE_H, RIM, BACK), RECT(4, (int16_t)y, 220, 30, ROUND - 1, on ? ACCENT : BACK),
        ANY(&B, a, 12, y + 5, on ? ONACC : INK, LEFT), ANY(&B, b, 216, y + 5, on ? ONACC : DIM, RIGHT)};
    int n = 5;
    if (mark >= 0) {                                         /* under the character that changes */
        char s[24];
        snprintf(s, sizeof s, "%s", b);
        int all = text_width(&B, s);
        char last[2] = {mark < (int)strlen(s) ? s[mark] : ' ', 0};
        if (mark < (int)strlen(s)) s[mark] = 0;
        it[n++] = RECT((int16_t)(216 - all + text_width(&B, s)), (int16_t)(y + 24), (int16_t)(text_width(&B, last) > 3 ? text_width(&B, last) : 6), 2, 0, ONACC);
    }
    box(B_PAGE + r, CARD_X, PAGE_Y - raised + up, CARD_W, high, BACK, it, n);
}
static int first_of(int at, int count) { int t = at - LIST_ROWS / 2; if (t > count - LIST_ROWS) t = count - LIST_ROWS; return t < 0 ? 0 : t; }
static void list(int name, int at, int count) {
    char s[28];
    snprintf(s, sizeof s, "%d / %d", count ? at + 1 : 0, count);
    title(name, s);
}

static void scope(const struct home *h, const struct chan *c) {
    enum { HEAD_H = 40, BARS_H = 128 };
    char s[3][12], t[24], v[12];
    int low = 0, k = (int)h->pick;
    int32_t step = (int32_t)param_steps[c->step];
    uint32_t hz = c->hz + (uint32_t)((k - SCOPE / 2) * step);
    title(S_MENU_SCOPE, "");
    snprintf(t, sizeof t, "%u.%04u", (unsigned)(hz / 1000000), (unsigned)(hz / 100 % 10000));
    snprintf(v, sizeof v, "%d dBm", h->scope ? h->scope[k] : -140);
    struct item head[] = {CARD(0, PAGE_H, RIM, BACK), TEXT(font_roboto26, t, 12, 4, INK, LEFT), TEXT(T, v, 216, 14, DIM, RIGHT)};
    box(B_PAGE, CARD_X, PAGE_Y, CARD_W, HEAD_H, BACK, head, COUNT(head));
    struct item it[SCOPE + 2] = {CARD(HEAD_H, PAGE_H, RIM, BACK)};
    if (h->scope) for (int i = 0; i < SCOPE; i++) if (h->scope[i] < low) low = h->scope[i];
    for (int i = 0; i < SCOPE; i++) {
        int y = h->scope ? (h->scope[i] - low) * (BARS_H - 4) / 70 + 2 : 2;
        if (y > BARS_H - 4) y = BARS_H - 4;
        it[2 + i] = RECT((int16_t)(4 + i * 55 / 14), (int16_t)(BARS_H - y), 3, (int16_t)y, 0, i == k ? INK : ACCENT);
    }
    box(B_PAGE + 1, CARD_X, PAGE_Y + HEAD_H, CARD_W, BARS_H, BACK, it, COUNT(it));
    for (int i = 0; i < 3; i++) { uint32_t f = c->hz + (uint32_t)((i - 1) * (SCOPE / 2) * step); snprintf(s[i], sizeof s[i], "%u.%03u", (unsigned)(f / 1000000), (unsigned)(f / 1000 % 1000)); }
    struct item foot[] = {CARD(HEAD_H + BARS_H, PAGE_H, RIM, BACK), TEXT(T, s[0], 8, 3, DIM, LEFT), TEXT(T, s[1], 114, 3, INK, CENTER), TEXT(T, s[2], 220, 3, DIM, RIGHT)};
    box(B_PAGE + 2, CARD_X, PAGE_Y + HEAD_H + BARS_H, CARD_W, PAGE_H - HEAD_H - BARS_H, BACK, foot, COUNT(foot));
}

void ago_text(char *s, int n, uint32_t seconds) { ago(s, (size_t)n, seconds); }
const char *cut(char *s, const font_t *f, int w) {
    size_t n = strlen(s), all = n;
    if (text_width(f, s) <= w) return s;
    w -= text_width(f, "..");
    while (n && (n + 2 > all || text_width(f, s) > w)) { do n--; while (n && (s[n] & 0xC0) == 0x80); s[n] = 0; }
    return n + 2 <= all ? strcat(s, "..") : s;
}
void keys_are(const char *l, const char *m, const char *r) {
    int a = 18 + text_width(&T, l), b = 222 - text_width(&T, r), half = text_width(&T, m) / 2, x = 120;      /* the middle one in the middle, if the others let it */
    if (x - half < a + 8 || x + half > b - 8) x = (a + b) / 2;
    struct item it[] = {TEXT(T, l, 18, 4, INK, LEFT), ANY(&T, m, x, 4, INK, CENTER), TEXT(T, r, 222, 4, INK, RIGHT)};
    box(B_FOOT, 0, FOOT_Y, LCD_W, LCD_H - FOOT_Y, BAR, it, 3);
}
_Static_assert((int)KEYS == (int)B_FOOT, "look.h");
void entry(int id, bool picked, char mark, uint16_t color, char *a, char *b, const char *c, uint16_t c_ink, const char *d) {
    char m[2] = {mark, 0};
    int x = mark ? 42 : 14, right = 228 - text_width(&T, d);
    struct item it[8];
    int n = 0;
    if (picked) it[n++] = RECT(4, 0, 232, ROW_H - 1, 4, PICKED);
    if (picked) it[n++] = RECT(4, 5, 3, ROW_H - 11, 1, ACCENT);
    if (mark) { it[n++] = RECT(12, 7, 23, 23, 5, color); it[n++] = TEXT(B, m, 23, 9, ONACC, CENTER); }
    it[n++] = ANY(&B, cut(a, &B, 222 - x - text_width(&B, c)), x, 1, INK, LEFT);
    it[n++] = TEXT(B, c, 228, 1, c_ink, RIGHT);
    it[n++] = ANY(&T, cut(b, &T, right - 8 - x), x, 19, DIM, LEFT);
    it[n++] = TEXT(T, d, 228, 19, DIM, RIGHT);
    box(id, 0, ROWS_Y + ROW_H * (id - 1), LCD_W, ROW_H, RGB(0x050B14), it, n);
}
static void foot(const struct home *h) {                      /* key, what it does; up to three */
    enum { NO = S_COUNT };
    static const uint8_t say[][3] = {
        {S_KEY_MENU, S_KEY_HOLD, S_KEY_SCOPE}, {S_KEY_ARROWS, S_KEY_CHANGE, S_KEY_EXIT}, {S_KEY_TURN, NO, S_KEY_EXIT}, {S_KEY_MOVE, S_KEY_TUNE_TO, S_KEY_EXIT},
        {S_KEY_DONE, NO, S_KEY_DELETE}, {S_KEY_CHOOSE, S_KEY_CHANGE, S_KEY_EXIT}, {S_KEY_OPEN, S_KEY_DIGITS, S_KEY_EXIT}, {S_KEY_KNOB, S_KEY_USE, S_KEY_EXIT}, {S_KEY_ANSWER, NO, S_KEY_TUNE}, {S_KEY_END, NO, NO}, {NO, NO, S_KEY_EXIT}};
    const uint8_t *k = say[h->sending ? 9 : h->receiving && h->page == PAGE_HOME ? 8 : h->page == PAGE_GPS ? 10 : h->page];
    const char *s[3];
    for (int i = 0; i < 3; i++) s[i] = k[i] == NO ? "" : text(k[i]);
    keys_are(s[0], s[1], s[2]);
}

void view_home(const struct home *h, const struct list *more) {
    int i = h->sending ? h->sends : 0;
    const struct chan *c = &h->ch[i];
    if (h->page >= PAGE_GPS) {                                /* theirs, also while they send; GPS and the radio with the usual top line, the others with their own */
        if (showing != h->page) { boxes_forget(0, BOXES - 1); box(B_ALL, 0, 0, LCD_W, LCD_H, RGB(0x050B14), 0, 0); showing = h->page; }
        if (h->page == PAGE_GPS) { top(h); view_gps(h); foot(h); } else if (h->page == PAGE_RADIO) { top(h); view_radio(h); } else if (h->page == PAGE_APRS) view_aprs(h); else view_sats(h);
        return;
    }
    bool channels = h->sending || plain(h);
    page_is(channels ? 0 : h->page);
    top(h);
    if (channels) {
        bool talks = h->sending || h->receiving;
        look.rim = look.hue = h->sending ? RED : h->receiving ? GREEN : RIM;
        look.in = h->sending ? RCARD : h->receiving ? GCARD : BACK;
        look.soft = h->sending ? RDIM : h->receiving ? GDIM : DIM;
        head(h, c, i);
        if (talks) talk(h, c); else if (c->memory) name(c); else two(h, c);
        signal(h); settings_line(h, c);
        for (int r = 0, k = 0; k < CHANNELS; k++) if (k != i) { line(B_LINE + r, LINE_Y + 38 * r, LINE_H, h, k, talks ? text(S_PAUSED) : mode_name(h->ch[k].mode), talks); r++; }
    } else {
        raised = h->page == PAGE_MENU || h->page == PAGE_MORE || h->page == PAGE_PICK ? 40 : 0;
        if (!raised) line(B_HEAD, 29, LINE_H, h, 0, h->note ? text(h->note) : mode_name(c->mode), false);
        if (h->page == PAGE_MENU) menu(h);
        else if (h->page == PAGE_TILES) tiles(h, c);
        else if (h->page == PAGE_SCOPE) scope(h, c);
        else if (h->page == PAGE_HEARD) {
            list(S_MENU_HEARD, h->pick, h->heards);
            for (int r = 0, t = first_of(h->pick, h->heards); r < LIST_ROWS; r++) {
                char a[25] = "", b[44] = "", w[16];
                if (t + r < h->heards) { const struct heard *x = &h->heard[t + r]; ago(w, sizeof w, h->now - x->at); snprintf(a, sizeof a, "%s", x->who); snprintf(b, sizeof b, "%s  %s", x->to, w); if (text_width(&B, a) + text_width(&B, b) > 196) snprintf(b, sizeof b, "%s", w); }
                row(r, t + r == h->pick && h->heards, a, b, -1);
            }
        } else if ((h->page == PAGE_MORE || h->page == PAGE_PICK) && more) {
            if (h->note) title(more->title, text(h->note)); else list(more->title, more->at, more->count);
            for (int r = 0, t = first_of(more->at, more->count); r < LIST_ROWS; r++) {
                char v[24] = "";
                if (t + r < more->count) more->value(t + r, v, sizeof v);
                row(r, t + r == more->at, t + r < more->count ? more->name(t + r) : "", v, t + r == more->at ? more->edit : -1);
            }
        }
    }
    foot(h);
}
