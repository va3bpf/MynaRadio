/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The GPS page, between the usual lines at the top and the bottom: the date, the sky with the satellites, the place on the world with day and night, how
   strong each satellite is, and the rest in numbers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "land.h"
#include "look.h"

enum { SKY = 1, WORLD, PLACE, BARS, ROWS, DAY = ROWS + 3 };   /* the boxes; 0 and KEYS are view.c's lines */
enum { COLUMNS = 12 };

static uint16_t strength(int snr) { return snr >= 35 ? GREEN : snr >= 20 ? YELLOW : FAINT; }

/* ---- the sky ---- */
FAST void sky_grid(uint16_t *line, int row) {
    int y = row - SKY_MID;
    for (int x = -SKY_MID; x <= SKY_MID; x++) {
        uint16_t *p = &line[x + SKY_MID];
        int d2 = x * x + y * y;                              /* from the middle, squared: a root only on the circles */
        if (d2 >= (SKY_R + 1) * (SKY_R + 1)) continue;
        if (d2 <= SKY_R * SKY_R) *p = RGB(0x0D1A27);
        if ((!x || !y) && d2 < SKY_R * SKY_R) *p = LINES;
        for (int k = 1, r = SKY_R / 3; k <= 3; k++, r += SKY_R / 3) if (d2 > (r - 1) * (r - 1) && d2 < (r + 1) * (r + 1)) { float off = __builtin_fabsf(__builtin_sqrtf((float)d2) - (float)r); *p = mix(k == 3 ? RGB(0x4A6680) : LINES, *p, (unsigned)((1 - off) * 15)); }
    }
}
FAST void sky_dot(uint16_t *line, int row, float cx, float cy, float r, uint16_t color) {
    float dy = (float)(row - SKY_MID) - cy;
    if (__builtin_fabsf(dy) > r + 1) return;
    for (int x = (int)(cx - r) - 1; x <= (int)(cx + r) + 1; x++) {
        float dx = (float)x - cx, in = r - __builtin_sqrtf(dx * dx + dy * dy);
        if (in > 0 && abs(x) <= SKY_MID) line[x + SKY_MID] = mix(color, line[x + SKY_MID], in < 1 ? (unsigned)(in * 15) : 15);
    }
}
static void sky_line(uint16_t *line, int row, const void *arg) {
    const struct gps *g = arg;
    sky_grid(line, row);
    for (int i = 0; i < g->count; i++) {
        const struct gps_sat *s = &g->sats[i];
        if (s->azimuth >= 360 || s->elevation > 90) continue;
        float a = s->azimuth * .017453293f, r = (SKY_R - 5) * (90 - s->elevation) / 90.f;
        sky_dot(line, row, r * __builtin_sinf(a), -r * __builtin_cosf(a), 4.5f, strength(s->snr));
    }
}

/* ---- the world: day, dusk and night, and a cross where we are ---- */
struct place { bool known, timed; int x, y; struct sun sun; };
FAST static void world_line(uint16_t *line, int row, const void *arg) {
    const struct place *p = arg;
    float lat = (LAND_TOP - ((float)row + .5f) * (LAND_TOP - LAND_BOTTOM) / LAND_H) * .017453293f, step = 6.2831853f / LAND_W;
    float high = __builtin_sinf(lat) * p->sun.sin_declination, wide = __builtin_cosf(lat) * p->sun.cos_declination;
    float at = -3.14159265f + step / 2 - p->sun.longitude * .017453293f, c = __builtin_cosf(at), before = __builtin_cosf(at - step), turn = 2 * __builtin_cosf(step);
    for (int x = 0; x < LAND_W; x++) {
        if (land[row][x / 8] >> (7 - x % 8) & 1) {
            float h = high + wide * c;                        /* the sine of how high the sun is */
            line[x] = !p->timed ? RGB(0x3F7C9C) : h > .1f ? RGB(0x58B4DC) : h > -.1f ? RGB(0xC79A3C) : RGB(0x2B4358);
        }
        float next = turn * c - before; before = c; c = next;
        if (p->known && (x == p->x || row == p->y)) line[x] = RGB(0x8A3F42);
    }
    if (!p->known) return;
    int dy = row - p->y;
    for (int dx = -4; dx <= 4; dx++) if (dx * dx + dy * dy <= 14 && p->x + dx >= 0 && p->x + dx < LAND_W) line[p->x + dx] = dx * dx + dy * dy <= 2 ? INK : RED;
}

void cells(int id, int y, int h, const struct cell *c, int n) {
    struct item it[8];
    for (int i = 0; i < n; i++) {
        int16_t x = (int16_t)(12 + i * 224 / n);
        it[2 * i] = TEXT(T, text(c[i].name), x, 0, DIM, LEFT);
        it[2 * i + 1] = TEXT(B, c[i].value, x, (int16_t)(h - 19), c[i].color, LEFT);
    }
    box(id, 0, y, LCD_W, h, BACK, it, 2 * n);
}
const char *way_name(int a) { static const char way[8][3] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"}; return way[(a + 22) / 45 % 8]; }
static void degrees(char *s, int n, int32_t a, const char *side) {
    uint32_t v = ((uint32_t)labs((long)a) + 5) / 10;
    snprintf(s, (size_t)n, "%lu.%04lu %c", (unsigned long)(v / 10000), (unsigned long)(v % 10000), side[a < 0]);
}
void clock_text(char *s, int n, uint32_t utc) {
    if (utc) snprintf(s, (size_t)n, "%02u:%02u", (unsigned)(utc / 3600 % 24), (unsigned)(utc / 60 % 60)); else snprintf(s, (size_t)n, "--:--");
}

void view_gps(const struct home *h) {
    const struct gps *g = h->gps;
    char a[24], b[32], c[24], d[24];
    bool local = h->utc && h->offset != NO_OFFSET;
    uint32_t here = h->utc + (local ? (uint32_t)(h->offset * 900) : 0);

    struct date t = date_of(here);
    if (h->utc) snprintf(c, sizeof c, "%d-%02d-%02d %s", t.year, t.month, t.day, text(S_SUNDAY + t.weekday)); else c[0] = 0;
    if (g->fix) snprintf(d, sizeof d, text(S_SATELLITES), g->used); else snprintf(d, sizeof d, text(S_SEEN), g->count);
    const char *state = text(g->fix ? S_FIXED : S_SEARCHING);
    int at = 228 - text_width(&T, d);
    struct item day[] = {TEXT(T, c, 12, 1, DIM, LEFT), TEXT(T, state, (int16_t)(at - 8), 1, g->fix ? GREEN : YELLOW, RIGHT), TEXT(T, d, 228, 1, INK, RIGHT)};
    if (12 + text_width(&T, c) + 8 > at - 8 - text_width(&T, state)) snprintf(c, sizeof c, "%02d-%02d %s", t.month, t.day, text(S_SUNDAY + t.weekday));
    box(DAY, 0, 25, LCD_W, 19, BACK, day, COUNT(day));

    box_over(SKY, 2, 45, SKY_SIZE, SKY_SIZE, BACK, &(struct item){.font = &T, .text = "N", .x = SKY_MID + 1, .y = 1, .color = RED, .align = CENTER}, 1, sky_line, g, g->sats, g->count * (int)sizeof *g->sats);

    struct place p = {.known = g->place, .timed = h->utc, .sun = sun_at(h->utc / 600 * 600)};      /* night moves on every 10 minutes */
    p.x = (int)(((float)g->longitude / 100000 + 180) * LAND_W / 360); p.y = (int)((LAND_TOP - (float)g->latitude / 100000) * LAND_H / (LAND_TOP - LAND_BOTTOM));
    if (p.x >= LAND_W) p.x = LAND_W - 1;
    p.y = p.y < 0 ? 0 : p.y >= LAND_H ? LAND_H - 1 : p.y;
    int32_t moved[] = {p.known, p.timed, p.x, p.y, (int32_t)(h->utc / 600)};
    box_over(WORLD, 121, 48, LAND_W, LAND_H, BACK, 0, 0, world_line, &p, moved, sizeof moved);

    char grid[7] = "";
    if (g->place) locator(g->latitude, g->longitude, grid);
    bool wide = text_width(&font_roboto38, grid) > LAND_W - 2;
    struct item place = g->place ? (struct item){.font = wide ? &font_roboto26 : &font_roboto38, .text = grid, .x = 59, .y = wide ? 8 : 0, .align = CENTER, .color = g->fix ? ACCENT : DIM} : TEXT(B, text(S_GO_OUT), 59, 12, YELLOW, CENTER);
    box(PLACE, 121, 117, LAND_W, 43, BACK, &place, 1);

    /* the strongest, in the order of their numbers */
    struct item it[2 * COLUMNS];
    char number[COLUMNS][4];
    uint32_t shown = 0;
    int n = 0;
    for (int k = 0; k < COLUMNS && k < g->count; k++) {
        int best = -1;
        for (int i = 0; i < g->count; i++) if (!(shown >> i & 1) && (best < 0 || g->sats[i].snr > g->sats[best].snr)) best = i;
        shown |= 1u << best;
    }
    for (int i = 0, k = 0; i < g->count; i++) if (shown >> i & 1) {
        const struct gps_sat *s = &g->sats[i];
        int16_t x = (int16_t)(10 + k * 18 + 2), high = (int16_t)(2 + (s->snr > 50 ? 50 : s->snr) * 21 / 50);
        snprintf(number[k], sizeof number[k], "%u", s->number);
        it[n++] = RECT(x, (int16_t)(24 - high), 13, high, 1, strength(s->snr));
        it[n++] = TEXT(T, number[k], (int16_t)(x + 7), 24, s->system == 'P' ? DIM : VIOLET, CENTER);
        k++;
    }
    box(BARS, 0, 161, LCD_W, 42, BACK, it, n);

    if (g->place) { degrees(a, sizeof a, g->latitude, "NS"); degrees(b, sizeof b, g->longitude, "EW"); } else { strcpy(a, "--"); strcpy(b, "--"); }
    if (g->place && g->height_known) snprintf(c, sizeof c, "%d m", g->height); else strcpy(c, "--");
    cells(ROWS, 203, 31, (struct cell[]){{S_LATITUDE, a, INK}, {S_LONGITUDE, b, INK}, {S_HEIGHT, c, INK}}, 3);

    if (g->fix && g->moves) snprintf(a, sizeof a, "%u.%u km/h", g->speed / 10, g->speed % 10); else strcpy(a, "--");
    if (g->fix && g->course_known) {
        snprintf(b, sizeof b, "%u %s", g->course, way_name(g->course));
    } else strcpy(b, "--");
    if (g->fix && g->hdop) snprintf(c, sizeof c, "~%u m", (unsigned)(g->hdop * 3 + 50) / 100); else strcpy(c, "--");      /* some 3 m for a satellite's distance */
    cells(ROWS + 1, 234, 31, (struct cell[]){{S_SPEED, a, INK}, {S_COURSE, b, INK}, {S_PRECISION, c, INK}}, 3);

    uint32_t rise, set;
    bool sun = g->place && h->utc && sun_day(g->latitude, g->longitude, h->utc, &rise, &set);
    uint32_t add = local ? (uint32_t)(h->offset * 900) : 0;
    clock_text(a, sizeof a, sun ? rise + add : 0); clock_text(b, sizeof b, sun ? set + add : 0);
    snprintf(c, sizeof c, "%s", g->fix ? g->fix == 3 ? "3D" : "2D" : "--");
    cells(ROWS + 2, 265, 31, (struct cell[]){{S_SUNRISE, a, YELLOW}, {S_SUNSET, b, YELLOW}, {S_FIX, c, g->fix ? GREEN : INK}}, 3);
}
