/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* APRS: who was heard, how far and where; and one of them with a compass. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "look.h"
#include "packet.h"

enum { TOP, ROWS, OWN = ROWS + ROWS_ON, ONE = 1, COMPASS, BESIDE, WORDS, CELLS };

static uint16_t colour(char sign) {                           /* what it is: on the road, a house, a relay, the weather */
    return strchr(">kuvjUXYOsb<[^'", sign) ? GREEN : strchr("-y", sign) ? ACCENT : strchr("#&r", sign) ? VIOLET : sign == '_' ? YELLOW : DIM;
}
static void far(char *s, int n, uint32_t m) {
    if (m < 1000) snprintf(s, (size_t)n, "%u m", (unsigned)m);
    else if (m < 100000) snprintf(s, (size_t)n, "%u.%u km", (unsigned)(m / 1000), (unsigned)(m % 1000 / 100));
    else snprintf(s, (size_t)n, "%u km", (unsigned)(m / 1000));
}
static void age(char *s, int n, const struct home *h, const struct aprs_heard *x) {
    if (x->at) ago_text(s, n, h->now + 1 - x->at); else if (x->utc && h->utc >= x->utc) ago_text(s, n, h->utc - x->utc); else s[0] = 0;
}
static void needle(uint16_t *line, int row, const void *arg) {
    int way = *(const int16_t *)arg;
    sky_grid(line, row);
    if (way < 0) return;
    float s = __builtin_sinf((float)way * .017453293f), c = __builtin_cosf((float)way * .017453293f), y = (float)(row - SKY_MID);
    for (int i = -SKY_MID; i <= SKY_MID; i++) {               /* along: from the tail to the tip; aside of it */
        float x = (float)i, along = x * s - y * c, aside = __builtin_fabsf(x * c + y * s), wide = along > 14 ? (46 - along) * .42f : along > -34 ? 3.2f : -1, in = wide - aside;
        if (in > -.5f && along < 46) line[i + SKY_MID] = mix(ACCENT, line[i + SKY_MID], in >= .5f ? 15 : (unsigned)((in + .5f) * 15));
    }
}

static void one(const struct home *h) {
    const struct aprs *p = h->aprs;
    const struct aprs_heard *x = &p->heard[p->pick];
    char a[24], b[40], c[24], d[24];
    snprintf(a, sizeof a, "%s", x->call); age(b, sizeof b, h, x);
    snprintf(c, sizeof c, "%c%c", x->symbol[0] ? x->symbol[0] : ' ', x->symbol[1] ? x->symbol[1] : ' ');
    struct item it[] = {TEXT(font_roboto38, a, 12, 0, INK, LEFT), TEXT(T, b, 228, 6, DIM, RIGHT), TEXT(B, c, 228, 23, colour(x->symbol[1]), RIGHT)};
    box(ONE, 0, 0, LCD_W, 45, BACK, it, 3);
    int way = -1;
    uint32_t m = 0;
    bool known = p->here && x->how & APRS_PLACE;
    if (known) m = place_way(p->latitude, p->longitude, x->latitude, x->longitude, &way);
    int16_t w = (int16_t)way;
    box_over(COMPASS, 2, 48, SKY_SIZE, SKY_SIZE, BACK, (struct item[]){TEXT(T, "N", SKY_MID + 1, 1, RED, CENTER)}, 1, needle, &w, &w, sizeof w);
    if (known) { far(a, sizeof a, m); snprintf(b, sizeof b, "%d %s", way, way_name(way)); } else { strcpy(a, "--"); snprintf(b, sizeof b, "%s", text(x->how & APRS_PLACE ? S_NO_PLACE : S_NO_POSITION)); }
    struct item side[] = {TEXT(T, text(S_DISTANCE), 6, 8, DIM, LEFT), TEXT(font_roboto26, a, 6, 24, ACCENT, LEFT), known ? TEXT(font_roboto26, b, 6, 62, INK, LEFT) : TEXT(T, b, 6, 62, YELLOW, LEFT)};
    box(BESIDE, 120, 48, 120, SKY_SIZE, BACK, side, 3);
    /* what it says, on two lines */
    char l[42], k[42] = "";
    snprintf(l, sizeof l, "%s", x->text);
    if (text_width(&B, l) > 222) {
        int n = (int)strlen(l);
        while (n > 0 && text_width(&B, l) > 222) { do n--; while (n > 0 && (l[n] & 0xC0) == 0x80); l[n] = 0; }
        snprintf(k, sizeof k, "%s", x->text + n);
    }
    struct item words[] = {TEXT(B, l, 12, 2, INK, LEFT), TEXT(B, k, 12, 22, INK, LEFT)};
    box(WORDS, 0, 168, LCD_W, 44, BACK, words, 2);
    if (x->how & APRS_PLACE) {
        snprintf(a, sizeof a, "%u.%03u %c", (unsigned)(labs((long)x->latitude) / 100000), (unsigned)(labs((long)x->latitude) % 100000 / 100), x->latitude < 0 ? 'S' : 'N');
        snprintf(b, sizeof b, "%u.%03u %c", (unsigned)(labs((long)x->longitude) / 100000), (unsigned)(labs((long)x->longitude) % 100000 / 100), x->longitude < 0 ? 'W' : 'E');
        locator(x->latitude, x->longitude, d);
    } else { strcpy(a, "--"); strcpy(b, "--"); strcpy(d, "--"); }
    cells(CELLS, 216, 33, (struct cell[]){{S_LATITUDE, a, INK}, {S_LONGITUDE, b, INK}, {S_LOCATOR, d, INK}}, 3);
    if (x->how & APRS_MOVES) { snprintf(a, sizeof a, "%u km/h", x->speed); snprintf(b, sizeof b, "%u %s", x->course, way_name(x->course)); } else { strcpy(a, "--"); strcpy(b, "--"); }
    cells(CELLS + 1, 252, 33, (struct cell[]){{S_SPEED, a, INK}, {S_COURSE, b, INK}}, 2);
}

void view_aprs(const struct home *h) {
    const struct aprs *p = h->aprs;
    static bool was;
    if (was != p->open) { was = p->open; boxes_forget(0, KEYS - 1); box(KEYS + 1, 0, 0, LCD_W, 296, BACK, 0, 0); boxes_forget(KEYS + 1, KEYS + 1); }
    char a[24], b[40], c[40], d[24], e[24];
    if (p->open && p->count) one(h);
    else {
        snprintf(a, sizeof a, "%u.%03u", (unsigned)(p->hz / 1000000), (unsigned)(p->hz / 1000 % 1000));
        snprintf(b, sizeof b, "%s", h->sending ? text(S_SENDING) : h->note ? text(h->note) : !p->call[0] ? text(S_NO_CALL) : p->here ? p->call : text(S_NO_PLACE));
        if (p->here || h->sending) snprintf(d, sizeof d, "%d dBm", h->dbm); else d[0] = 0;      /* no room beside why there is no place */
        struct item top[] = {TEXT(font_roboto26, "APRS", 12, 5, INK, LEFT), TEXT(font_saira22, a, 228, -3, ACCENT, RIGHT), TEXT(T, d, 228, 25, DIM, RIGHT), TEXT(B, b, 80, 23, h->sending ? RED : h->note || !p->call[0] || !p->here ? YELLOW : GREEN, LEFT)};
        box(TOP, 0, 0, LCD_W, 45, BACK, top, COUNT(top));
        int from = p->pick < ROWS_ON ? 0 : p->pick - ROWS_ON + 1;
        for (int r = 0; r < ROWS_ON; r++) {
            const struct aprs_heard *x = &p->heard[from + r];
            if (from + r >= p->count) { snprintf(a, sizeof a, "%s", !p->count && r == 2 ? text(S_NOBODY) : ""); char none[1] = ""; entry(ROWS + r, false, 0, 0, a, none, "", 0, ""); continue; }
            snprintf(a, sizeof a, "%s", x->call); snprintf(b, sizeof b, "%s", x->text);
            age(d, sizeof d, h, x);
            c[0] = 0;
            if (p->here && x->how & APRS_PLACE) { int way; far(e, sizeof e, place_way(p->latitude, p->longitude, x->latitude, x->longitude, &way)); snprintf(c, sizeof c, "%s %s", e, way_name(way)); }
            entry(ROWS + r, from + r == p->pick, x->symbol[1] > ' ' ? x->symbol[1] : '?', colour(x->symbol[1]), a, b, c, INK, d);
        }
        if (p->each) snprintf(a, sizeof a, text(S_AUTO), p->each / 60); else snprintf(a, sizeof a, "%s", text(S_AUTO_OFF));
        if (p->sent) { ago_text(d, sizeof d, h->now + 1 - p->sent); snprintf(b, sizeof b, text(S_SENT), d); } else b[0] = 0;
        struct item own[] = {TEXT(T, a, 12, 1, p->each ? GREEN : DIM, LEFT), TEXT(T, b, 228, 1, DIM, RIGHT)};
        box(OWN, 0, 276, LCD_W, 19, BACK, own, 2);
    }
    snprintf(a, sizeof a, "%s", text(p->open ? S_KEY_CHOOSE : S_KEY_OPEN)); snprintf(b, sizeof b, "%s", text(S_KEY_BEACON)); snprintf(c, sizeof c, "%s", text(p->open ? S_KEY_EXIT : S_KEY_FREQ));
    keys_are(a, b, c);
}
