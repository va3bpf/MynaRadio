/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The satellites: which comes next; and one of them: its way over the sky and its frequencies as they are heard here. */
#include <stdio.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "look.h"

enum { TOP, ROWS, OWN = ROWS + ROWS_ON, ONE = 1, SKY, BESIDE, DOWN, UP, CELLS };

static void span(char *s, int n, uint32_t seconds) {          /* 12:34, 1:02:03 */
    if (seconds < 3600) snprintf(s, (size_t)n, "%u:%02u", (unsigned)(seconds / 60), (unsigned)(seconds % 60));
    else snprintf(s, (size_t)n, "%u:%02u:%02u", (unsigned)(seconds / 3600), (unsigned)(seconds / 60 % 60), (unsigned)(seconds % 60));
}
static uint32_t ours(const struct home *h, uint32_t utc) { return utc + (h->offset == NO_OFFSET ? 0 : (uint32_t)(h->offset * 900)); }

static void sky(uint16_t *line, int row, const void *arg) {
    const struct sats *s = arg;
    sky_grid(line, row);
    if (s->one.from) for (int i = 0; i < SAT_ARC; i++) {      /* four points from one to the next */
        const int8_t *a = s->arc[i], *b = s->arc[i + 1];
        int y = row - SKY_MID;
        if ((a[1] < b[1] ? a[1] : b[1]) > y + 3 || (a[1] > b[1] ? a[1] : b[1]) < y - 3) continue;
        for (int k = 0; k < 4; k++) sky_dot(line, row, (float)(4 * a[0] + k * (b[0] - a[0])) / 4, (float)(4 * a[1] + k * (b[1] - a[1])) / 4, 1.4f, i < 2 ? GREEN : ACCENT);
    }
    if (!s->up) return;
    float r = 50 * (90 - s->elevation) / 90, w = s->azimuth * .017453293f;
    sky_dot(line, row, r * __builtin_sinf(w), -r * __builtin_cosf(w), 5.5f, YELLOW);
}

static void frequency(int id, int y, const char *what, uint16_t ink, uint32_t now, const char *beside, const char *below, uint16_t back) {
    char a[12] = "--";
    if (now) snprintf(a, sizeof a, "%u.%03u%u", (unsigned)(now / 1000000), (unsigned)(now / 1000 % 1000), (unsigned)(now / 100 % 10));
    struct item it[] = {RECT(6, 0, 228, 37, 4, back), TEXT(B, what, 14, 9, ink, LEFT), TEXT(font_saira22, a, 46, 0, INK, LEFT), TEXT(B, beside, 226, 2, INK, RIGHT), TEXT(T, below, 226, 19, DIM, RIGHT)};
    box(id, 0, y, LCD_W, 38, BACK, it, COUNT(it));
}

static void one(const struct home *h) {
    const struct sats *s = h->sats;
    static const uint8_t way[] = {S_VOICE, 0, S_WAY_OTHER};
    char a[24], b[40], c[24], d[24];
    snprintf(a, sizeof a, "%s", s->one.name);
    uint32_t t = !s->one.from || !h->utc ? 0 : s->up ? s->one.to - h->utc : s->one.from - h->utc;
    if (t > 3 * 86400) t = 0;
    span(b, sizeof b, t);
    snprintf(d, sizeof d, "%s", h->sending ? text(S_SENDING) : h->note ? text(h->note) : text(s->up ? S_SETS_IN : S_RISES_IN));
    struct item top[] = {TEXT(font_roboto26, a, 12, 7, INK, LEFT), TEXT(T, d, 228, 2, h->sending ? RED : h->note ? YELLOW : DIM, RIGHT), TEXT(font_saira20, t ? b : "--", 228, 13, s->up ? GREEN : YELLOW, RIGHT)};
    box(ONE, 0, 0, LCD_W, 45, BACK, top, 3);

    struct { int el, az; uint32_t from; } at = {(int)(s->elevation * 2), (int)(s->azimuth * 2), s->one.from};
    box_over(SKY, 2, 48, SKY_SIZE, SKY_SIZE, BACK, (struct item[]){TEXT(T, "N", SKY_MID + 1, 1, RED, CENTER)}, 1, sky, s, &at, sizeof at);
    int el = (int)(s->elevation + (s->elevation < 0 ? -.5f : .5f)), az = (int)(s->azimuth + .5f) % 360;
    snprintf(a, sizeof a, "%d\xC2\xB0", el); snprintf(b, sizeof b, "%d\xC2\xB0 %s", az, way_name(az)); snprintf(c, sizeof c, "%u km", (unsigned)s->range);
    struct item side[] = {TEXT(T, text(S_ELEVATION), 6, 0, DIM, LEFT), TEXT(font_roboto26, a, 6, 13, s->up ? GREEN : DIM, LEFT), TEXT(T, text(S_AZIMUTH), 6, 45, DIM, LEFT), TEXT(font_roboto26, b, 6, 58, INK, LEFT), TEXT(T, text(S_DISTANCE), 6, 91, DIM, LEFT), TEXT(B, c, 112, 90, INK, RIGHT)};
    box(BESIDE, 120, 48, 120, SKY_SIZE, BACK, side, COUNT(side));

    snprintf(a, sizeof a, "%+d Hz", s->off); snprintf(b, sizeof b, "%d dBm", h->dbm);
    frequency(DOWN, 167, text(S_RX), GREEN, s->now_down, s->now_down ? a : "", b, h->receiving ? RGB(0x10291F) : RGB(0x0D1A27));
    a[0] = 0;
    if (s->tone) snprintf(a, sizeof a, "%u.%u", s->tone / 10, s->tone % 10);
    snprintf(b, sizeof b, "%s", way[s->way] ? text(way[s->way]) : "APRS");
    if (s->arm) snprintf(b, sizeof b, "B %u.%u", s->arm / 10, s->arm % 10);
    frequency(UP, 207, text(S_TX), RED, s->now_up, a, b, h->sending ? RGB(0x341619) : RGB(0x0D1A27));

    clock_text(a, sizeof a, s->one.from ? ours(h, s->one.from) : 0); clock_text(b, sizeof b, s->one.from ? ours(h, s->one.to) : 0);
    if (s->one.from) snprintf(c, sizeof c, "%d\xC2\xB0", (int)(s->one.top + .5f)); else strcpy(c, "--");
    snprintf(d, sizeof d, "%u", s->age);
    cells(CELLS, 249, 33, (struct cell[]){{S_RISES, a, INK}, {S_SETS, b, INK}, {S_HIGHEST, c, s->one.top >= 30 ? GREEN : INK}, {S_ORBIT_AGE, d, s->age > 14 ? YELLOW : INK}}, 4);
}

void view_sats(const struct home *h) {
    const struct sats *s = h->sats;
    static bool was;
    if (was != s->open) { was = s->open; boxes_forget(0, KEYS - 1); box(KEYS + 1, 0, 0, LCD_W, 296, BACK, 0, 0); boxes_forget(KEYS + 1, KEYS + 1); }
    char a[24], b[52], c[24], d[24];
    if (s->open) one(h);
    else if (!h->sending) {
        clock_text(a, sizeof a, h->utc ? ours(h, h->utc) : 0);
        int why = !s->count ? S_NO_SATS : !h->utc ? S_NO_TIME : !s->here ? S_NO_PLACE : 0;
        if (!s->count && !h->note) b[0] = 0; else if (why || h->note) snprintf(b, sizeof b, "%s", text(h->note ? h->note : why)); else if (s->done < s->count) snprintf(b, sizeof b, "%d / %d", s->done, s->count); else snprintf(b, sizeof b, "%d / %d", s->pick + 1, s->count);
        struct item top[] = {TEXT(font_roboto26, text(S_TOOL_SATS), 12, 6, INK, LEFT), TEXT(font_saira22, a, 228, -3, ACCENT, RIGHT), TEXT(T, b, 228, 25, why || h->note ? YELLOW : DIM, RIGHT)};
        box(TOP, 0, 0, LCD_W, 45, BACK, top, COUNT(top));
        int from = s->pick < ROWS_ON ? 0 : s->pick - ROWS_ON + 1;
        for (int r = 0; r < ROWS_ON; r++) {
            const struct sat_line *x = &s->line[from + r];
            char none[1] = "";
            if (from + r >= s->count) { snprintf(a, sizeof a, "%s", !s->count && r == 2 ? text(why) : ""); entry(ROWS + r, false, 0, 0, a, none, "", 0, ""); continue; }
            snprintf(a, sizeof a, "%s", x->name);
            b[0] = c[0] = d[0] = 0;
            uint16_t ink = INK;
            if (x->known && !x->from) snprintf(b, sizeof b, "%s", text(S_NO_PASS));
            else if (x->known) {
                clock_text(c, sizeof c, ours(h, x->from)); clock_text(d, sizeof d, ours(h, x->to));
                snprintf(b, sizeof b, "%s - %s", c, d);
                snprintf(d, sizeof d, "%d\xC2\xB0", (int)(x->top + .5f));
                if (h->utc >= x->from) { snprintf(c, sizeof c, "%s", text(S_IN_VIEW)); ink = GREEN; }
                else { uint32_t t = x->from - h->utc; if (t < 600) { span(c, sizeof c, t); ink = YELLOW; } else if (t < 6000) snprintf(c, sizeof c, text(S_MINUTES), (unsigned long)(t / 60)); else snprintf(c, sizeof c, text(S_HOURS), (unsigned long)(t / 3600)); }
            }
            entry(ROWS + r, from + r == s->pick, 0, 0, a, b, c, ink, d);
        }
        if (s->count && h->utc > s->made) { snprintf(a, sizeof a, text(S_ORBITS_OLD), (unsigned)((h->utc - s->made) / 86400)); } else a[0] = 0;
        struct item own = TEXT(T, a, 12, 1, h->utc > s->made + 14 * 86400u ? YELLOW : DIM, LEFT);
        box(OWN, 0, 276, LCD_W, 19, BACK, &own, 1);
    }
    snprintf(a, sizeof a, "%s", text(s->open ? S_KEY_FREQ : S_KEY_CHOOSE)); snprintf(b, sizeof b, "%s", text(s->open ? S_KEY_TALK : S_KEY_OPEN)); snprintf(c, sizeof c, "%s", text(S_KEY_EXIT));
    keys_are(a, b, c);
}
