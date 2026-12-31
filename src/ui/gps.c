/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include <string.h>
#include "gps.h"

/* ---- the calendar ---- */
uint32_t date_utc(int y, int m, int d) {                      /* March is the first month, so the leap day is the last */
    y -= m <= 2;
    int era = y / 400, of = y - era * 400, day = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (uint32_t)(era * 146097 + of * 365 + of / 4 - of / 100 + day - 719468) * 86400u;
}
struct date date_of(uint32_t utc) {
    struct date t = {.hour = (uint8_t)(utc / 3600 % 24), .minute = (uint8_t)(utc / 60 % 60), .second = (uint8_t)(utc % 60), .weekday = (uint8_t)((utc / 86400 + 4) % 7)};
    int z = (int)(utc / 86400) + 719468, era = z / 146097, of = z - era * 146097;
    int y = (of - of / 1460 + of / 36524 - of / 146096) / 365, day = of - (365 * y + y / 4 - y / 100), m = (5 * day + 2) / 153;
    t.day = (uint8_t)(day - (153 * m + 2) / 5 + 1);
    t.month = (uint8_t)(m < 10 ? m + 3 : m - 9);
    t.year = y + era * 400 + (t.month <= 2);
    return t;
}

/* ---- NMEA ---- */
static int digits(const char *s, int n) { int v = 0; while (n--) { if (*s < '0' || *s > '9') return -1; v = v * 10 + *s++ - '0'; } return v; }
/* A decimal number times 10 to the `places`; what is behind them is cut off. */
static int32_t decimal(const char *s, int places) {
    bool minus = *s == '-', dot = false;
    int32_t v = 0;
    for (s += minus; v < 100000000; s++) {
        if (*s == '.' && !dot) { dot = true; continue; }
        if (*s < '0' || *s > '9') break;
        if (dot && !places) break;
        v = v * 10 + *s - '0'; places -= dot;
    }
    while (places-- > 0 && v < 100000000) v *= 10;
    return minus ? -v : v;
}
static bool angle(const char *s, const char *side, int32_t most, int32_t *to) {      /* dddmm.mmmm */
    if (!*s || !*side) return false;
    int32_t v = decimal(s, 4), degree = v / 1000000, minutes = v % 1000000;
    int32_t a = degree * 100000 + minutes / 6;
    if (a > most || minutes >= 600000) return false;
    *to = *side == 'S' || *side == 'W' ? -a : a;
    return true;
}
/* A system's list is complete: it takes the place of the last one. */
static void take(struct gps *g, char system) {
    int k = 0;
    for (int i = 0; i < g->count; i++) if (g->sats[i].system != system) g->sats[k++] = g->sats[i];
    int at = 0, n = g->coming < GPS_SATS - k ? g->coming : GPS_SATS - k;
    if (system != 'P') while (at < k && (g->sats[at].system == 'P' || g->sats[at].system < system)) at++;
    memmove(&g->sats[at + n], &g->sats[at], (size_t)(k - at) * sizeof *g->sats);
    memcpy(&g->sats[at], g->next, (size_t)n * sizeof *g->sats);
    g->count = (uint8_t)(k + n);
}
static bool sentence(struct gps *g) {
    char *f[24] = {0}, *s = g->line, *star = strchr(s, '*');
    uint8_t sum = 0;
    int n = 0;
    if (!star || strlen(star) < 3) { g->bad++; return false; }
    for (char *p = s; p < star; p++) sum ^= (uint8_t)*p;
    for (int i = 1; i < 3; i++) { char c = star[i]; if ((c <= '9' ? c - '0' : (c & ~0x20) - 'A' + 10) != (sum >> (8 - 4 * i) & 15)) { g->bad++; return false; } }
    *star = 0;
    g->good++;
    for (char *p = s; n < 24; ) { f[n++] = p; p = strchr(p, ','); if (!p) break; *p++ = 0; }
    static char none[] = "";
    for (int i = n; i < 24; i++) f[i] = none;
    if (strlen(f[0]) != 5) return false;
    const char *kind = f[0] + 2;
    if (!strcmp(kind, "GGA")) {
        g->used = (uint8_t)decimal(f[7], 0);
        g->hdop = (uint16_t)(decimal(f[8], 2) < 5000 ? decimal(f[8], 2) : 0);
        g->height_known = *f[6] && *f[6] != '0' && *f[9];
        if (g->height_known) g->height = (int16_t)decimal(f[9], 0);
    } else if (!strcmp(kind, "GSA")) {
        g->mode = *f[2] == '3' ? 3 : 2;
    } else if (!strcmp(kind, "GSV")) {                        /* sentences, this one's number, satellites; four of them in each */
        int all = (int)decimal(f[1], 0), part = (int)decimal(f[2], 0);
        if (part == 1) g->part = g->coming = 0;
        if (part != g->part + 1 || part > all) { g->part = 0xFE; return false; }      /* one is lost: the last list stays until the next */
        g->part = (uint8_t)part;
        for (int i = 4; i + 3 < n && g->coming < GPS_NEXT; i += 4) {
            if (!*f[i]) continue;
            g->next[g->coming++] = (struct gps_sat){(uint8_t)decimal(f[i], 0), (uint8_t)decimal(f[i + 1], 0), (uint8_t)decimal(f[i + 3], 0), (uint8_t)f[0][1], (uint16_t)(*f[i + 2] ? decimal(f[i + 2], 0) % 360 : 0xFFFF)};
        }
        if (part == all) take(g, f[0][1]);
    } else if (!strcmp(kind, "RMC")) {
        int h = digits(f[1], 2), m = h < 0 ? -1 : digits(f[1] + 2, 2), sec = m < 0 ? -1 : digits(f[1] + 4, 2);
        int day = digits(f[9], 2), month = day < 1 ? -1 : digits(f[9] + 2, 2), year = month < 1 ? -1 : digits(f[9] + 4, 2);
        if (*f[2] != 'A' || !angle(f[3], f[4], 9000000, &g->latitude) || !angle(f[5], f[6], 18000000, &g->longitude)) { g->fix = 0; g->moves = false; return false; }
        g->fix = g->mode == 3 ? 3 : 2;
        g->place = true;
        g->moves = *f[7]; g->speed = (uint16_t)(decimal(f[7], 2) * 1852 / 10000);
        g->course_known = *f[8]; g->course = (uint16_t)(decimal(f[8], 0) % 360);
        if (sec < 0 || h > 23 || m > 59 || sec > 60 || year < 26 || month > 12 || day > 31) return false;      /* before this was written: the module counts the weeks wrong */
        g->utc = date_utc(2000 + year, month, day) + (uint32_t)(h * 3600 + m * 60 + sec);
        return true;
    }
    return false;
}
bool gps_feed(struct gps *g, char c) {
    if (c == '$') { g->length = 1; return false; }           /* length: one more than there is, 0 outside of a sentence */
    if (!g->length) return false;
    if (c == '\r' || c == '\n') { g->line[g->length - 1] = 0; g->length = 0; return sentence(g); }
    if (g->length >= sizeof g->line || c < ' ' || c > '~') { g->length = 0; g->bad++; return false; }
    g->line[g->length++ - 1] = c;
    return false;
}
void gps_lost(struct gps *g) { g->fix = g->used = g->count = g->length = g->part = 0; g->moves = g->course_known = false; }

/* ---- the place ---- */
void locator(int32_t latitude, int32_t longitude, char s[7]) {      /* Maidenhead: 20 x 10 degrees, 2 x 1, 5' x 2.5' */
    uint32_t a = (uint32_t)(longitude + 18000000) % 36000000, b = (uint32_t)(latitude + 9000000);
    if (b >= 18000000) b = 17999999;
    s[0] = (char)('A' + a / 2000000); s[1] = (char)('A' + b / 1000000);
    s[2] = (char)('0' + a / 200000 % 10); s[3] = (char)('0' + b / 100000 % 10);
    s[4] = (char)('a' + a % 200000 * 24 / 200000); s[5] = (char)('a' + b % 100000 * 24 / 100000);
    s[6] = 0;
}

bool locator_place(const char *s, int32_t *lat, int32_t *lon) {
    int v[6] = {0, 0, 0, 0, 12, 12}, n = 0;                   /* without the last two: the middle of the square */
    for (; s[n]; n++) {
        int c = s[n] | (n & 2 ? 0 : 32), first = n & 2 ? '0' : 'a', most = n < 2 ? 18 : n < 4 ? 10 : 24;
        if (n == 6 || c < first || c >= first + most) return false;
        v[n] = c - first;
    }
    if (n != 4 && n != 6) return false;
    *lon = v[0] * 2000000 + v[2] * 200000 + v[4] * 200000 / 24 + (n == 6 ? 100000 / 24 : 0) - 18000000;
    *lat = v[1] * 1000000 + v[3] * 100000 + v[5] * 100000 / 24 + (n == 6 ? 50000 / 24 : 0) - 9000000;
    return true;
}

/* ---- the sun, to about a minute: the Astronomical Almanac's short formula ---- */
#define RAD 0.017453293f
struct sun sun_at(uint32_t utc) {
    float d = (float)((int32_t)(utc / 60) - 15778080) / 1440.f;      /* days since noon, 1 January 2000 */
    float g = fmodf(357.529f + .98560028f * d, 360) * RAD, q = fmodf(280.459f + .98564736f * d, 360);
    float l = (q + 1.915f * sinf(g) + .02f * sinf(2 * g)) * RAD, s = .39777f * sinf(l);
    float ahead = q - atan2f(.91750f * sinf(l), cosf(l)) / RAD;      /* the equation of time, degrees */
    while (ahead > 180) ahead -= 360;
    while (ahead < -180) ahead += 360;
    struct sun x = {s, sqrtf(1 - s * s), 180 - (float)(utc % 86400) / 240 - ahead, 12 - ahead / 15};
    if (x.longitude < -180) x.longitude += 360;
    return x;
}
bool sun_day(int32_t latitude, int32_t longitude, uint32_t utc, uint32_t *rise, uint32_t *set) {
    float lat = (float)latitude / 100000 * RAD, lon = (float)longitude / 100000;
    struct sun s = sun_at(utc);
    int32_t noon = (int32_t)((s.noon - lon / 15) * 3600), day = (int32_t)(utc / 86400 * 86400) + noon;
    if ((int32_t)utc - day > 43200) day += 86400;
    if (day - (int32_t)utc > 43200) day -= 86400;
    for (int side = -1; side <= 1; side += 2) {
        int32_t t = day;
        for (int k = 0; k < 3; k++) {                        /* the sun moves on until then */
            s = sun_at((uint32_t)t);
            float c = cosf(lat) * s.cos_declination, h = c > 1e-4f ? (-.01454f - sinf(lat) * s.sin_declination) / c : 2;      /* its upper edge, bent by the air */
            if (h < -1 || h > 1) return false;
            int32_t mid = (int32_t)((s.noon - lon / 15) * 3600) - noon;
            t = day + mid + side * (int32_t)(acosf(h) / RAD * 240);
        }
        *(side < 0 ? rise : set) = (uint32_t)t;
    }
    return true;
}
