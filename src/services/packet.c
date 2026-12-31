/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "packet.h"

static bool digit(int c) { return c >= '0' && c <= '9'; }
static bool starts(const uint8_t *p, int n, const char *s) { int k = (int)strlen(s); return n >= k && !memcmp(p, s, (size_t)k); }

static void call_of(const uint8_t *a, char s[10]) {
    int n = 0, ssid = a[6] >> 1 & 15;
    for (int i = 0; i < 6; i++) { int c = a[i] >> 1; if (c > ' ' && c < 127) s[n++] = (char)c; }
    if (ssid) snprintf(s + n, (size_t)(10 - n), "-%d", ssid); else s[n] = 0;
}
static void copy(struct packet *o, const uint8_t *p, int n) {
    int k = 0, most = (int)sizeof o->text - 1;
    while (n > 0 && *p == ' ') p++, n--;
    while (k < n && k < most && p[k] >= 0x20 && p[k] != 0x7F) k++;
    if (k == most && k < n) while (k > 0 && (p[k] & 0xC0) == 0x80) k--;      /* not in the middle of a character */
    while (k > 0 && p[k - 1] == ' ') k--;
    memcpy(o->text, p, (size_t)k);
    o->text[k] = 0;
}
/* Degrees and hundredths of a minute, whose 6000 are a degree, to 1/100000 degree */
static int32_t hundredths(int d, int h) { return d * 100000 + (h * 50 + 1) / 3; }
/* "4903.50" or "07201.75"; blanks: that much is not said */
static bool angle(const uint8_t *p, int digits, int32_t *to) {
    int v = 0, d = 0;
    for (int i = 0; i < digits + 5; i++) {
        if (i == digits + 2) { if (p[i] != '.') return false; continue; }
        if (!digit(p[i]) && p[i] != ' ') return false;
        int c = p[i] == ' ' ? 0 : p[i] - '0';
        if (i < digits) d = d * 10 + c; else v = v * 10 + c;
    }
    *to = hundredths(d, v);
    return v < 6000 && *to <= (digits == 3 ? 18000000 : 9000000);
}
static int32_t base91(const uint8_t *p) { int32_t v = 0; for (int i = 0; i < 4; i++) v = v * 91 + p[i] - 33; return v; }

static void comment(struct packet *o, const uint8_t *p, int n) {
    if (n >= 7 && p[3] == '/' && digit(p[0]) && digit(p[1]) && digit(p[2]) && digit(p[4]) && digit(p[5]) && digit(p[6])) {
        int course = atoi((char[]){(char)p[0], (char)p[1], (char)p[2], 0}), knots = atoi((char[]){(char)p[4], (char)p[5], (char)p[6], 0});
        if (o->symbol[1] != '_' && course <= 360) { o->moves = knots > 0; o->course = (uint16_t)(course % 360); o->speed = (uint16_t)((knots * 463 + 125) / 250); }      /* a weather station's wind is no speed */
        p += 7; n -= 7;
    } else if (n >= 7 && (starts(p, n, "PHG") || starts(p, n, "RNG") || starts(p, n, "DFS"))) p += 7, n -= 7;
    if (n && *p == '/') p++, n--;
    copy(o, p, n);
}
static bool position(struct packet *o, const uint8_t *p, int n) {
    if (n >= 19 && (digit(p[0]) || p[0] == ' ')) {
        int ns = p[7] | 32, ew = p[17] | 32;
        if (!angle(p, 2, &o->latitude) || !angle(p + 9, 3, &o->longitude) || (ns != 'n' && ns != 's') || (ew != 'e' && ew != 'w')) return false;
        if (ns == 's') o->latitude = -o->latitude;
        if (ew == 'w') o->longitude = -o->longitude;
        o->symbol[0] = (char)p[8]; o->symbol[1] = (char)p[18];
        o->place = true;
        comment(o, p + 19, n - 19);
        return true;
    }
    if (n < 13) return false;
    for (int i = 1; i < 9; i++) if (p[i] < 33 || p[i] > 123) return false;
    int32_t lat = base91(p + 1), lon = base91(p + 5);
    if (lat > 68566680 || lon > 68566680) return false;
    o->latitude = 9000000 - (int32_t)((int64_t)lat * 100000 / 380926);
    o->longitude = -18000000 + (int32_t)((int64_t)lon * 100000 / 190463);
    o->symbol[0] = (char)(p[0] >= 'a' && p[0] <= 'j' ? p[0] - 'a' + '0' : p[0]); o->symbol[1] = (char)p[9];
    o->place = true;
    if (p[10] >= '!' && p[10] <= 'z' && ((p[12] - 33) & 0x18) != 0x10) {      /* else its height */
        float v = 1;
        for (int k = 33; k < p[11]; k++) v *= 1.08f;
        v = 1.852f * (v - 1);
        o->course = (uint16_t)((p[10] - 33) * 4 % 360); o->speed = (uint16_t)(v + .5f); o->moves = o->speed > 0 && o->speed < 2000;
    }
    comment(o, p + 13, n - 13);
    return true;
}
/* Mic-E: the latitude is in the address it is sent to. */
static bool mic_e(struct packet *o, const uint8_t *to, const uint8_t *p, int n) {
    int v[6];
    if (n < 9) return false;
    for (int i = 0; i < 6; i++) {
        int c = to[i] >> 1;
        if (digit(c)) v[i] = c - '0'; else if (c >= 'A' && c <= 'J') v[i] = c - 'A'; else if (c >= 'P' && c <= 'Y') v[i] = c - 'P'; else if (c == 'K' || c == 'L' || c == 'Z') v[i] = 0; else return false;
    }
    int d = p[1] - 28 + (to[4] >> 1 >= 'P' ? 100 : 0), m = p[2] - 28, h = p[3] - 28;
    if (d >= 180 && d <= 189) d -= 80; else if (d >= 190 && d <= 199) d -= 190;
    if (m >= 60) m -= 60;
    if (v[2] > 5 || d < 0 || d > 179 || m < 0 || m > 59 || h < 0 || h > 99) return false;
    o->latitude = hundredths(v[0] * 10 + v[1], v[2] * 1000 + v[3] * 100 + v[4] * 10 + v[5]);
    o->longitude = hundredths(d, m * 100 + h);
    if (o->latitude > 9000000) return false;
    if (to[3] >> 1 < 'P') o->latitude = -o->latitude;
    if (to[5] >> 1 >= 'P') o->longitude = -o->longitude;
    int sp = p[4] - 28, dc = p[5] - 28, se = p[6] - 28, knots = sp * 10 + dc / 10, course = dc % 10 * 100 + se;
    if (knots >= 800) knots -= 800;
    if (course >= 400) course -= 400;
    if (sp >= 0 && dc >= 0 && se >= 0 && course <= 360) { o->speed = (uint16_t)((knots * 463 + 125) / 250); o->course = (uint16_t)(course % 360); o->moves = knots > 0; }
    o->symbol[0] = (char)p[8]; o->symbol[1] = (char)p[7];
    o->place = true;
    p += 9; n -= 9;
    int first = n > 0 ? *p : 0;
    if (first && strchr(">]`' ", first)) p++, n--;
    if (n >= 4 && p[3] == '}') p += 4, n -= 4;                /* its height */
    if (n >= 2 && p[n - 2] == '_') n -= 2; else if (n && (first == '>' || first == ']') && (p[n - 1] == '=' || p[n - 1] == '^')) n--;      /* what radio it is */
    copy(o, p, n);
    return true;
}

bool packet_read(const uint8_t *f, int n, struct packet *o) {
    int a = 1;
    memset(o, 0, sizeof *o);
    if (n < 16 || f[6] & 1) return false;
    while (!(f[a * 7 + 6] & 1)) if (++a >= 10 || a * 7 + 7 > n) return false;
    a = a * 7 + 7;
    if (a + 3 > n || f[a] != 3 || f[a + 1] != 0xF0) return false;
    call_of(f + 7, o->call);
    if (!o->call[0]) return false;
    const uint8_t *p = f + a + 2;
    n -= a + 2;
    while (n && (p[n - 1] == '\r' || p[n - 1] == '\n')) n--;
    if (n && *p == '}') {                                     /* "}FROM>TO,PATH:...": what a gateway repeats */
        int k = 1;
        while (k < n && p[k] != '>') k++;
        if (k < 2 || k > 10 || k >= n) return false;
        memcpy(o->call, p + 1, (size_t)(k - 1)); o->call[k - 1] = 0;
        while (k < n && p[k] != ':') k++;
        if (k >= n) return false;
        p += k + 1; n -= k + 1;
        if (n && (*p == '`' || *p == '\'' || *p == '}')) return false;      /* the address with the latitude is gone */
    }
    if (!n) return false;
    switch (*p) {
    case '!': case '=': return position(o, p + 1, n - 1);
    case '/': case '@': return n > 8 && position(o, p + 8, n - 8);
    case '`': case '\'': case 0x1C: case 0x1D: return mic_e(o, f, p, n);
    case ';':                                                 /* ";LEADER   *092345z4903.50N/07201.75W>" */
        if (n < 31 || p[10] != '*') return false;
        memcpy(o->call, p + 1, 9); o->call[9] = 0;
        for (int k = 8; k >= 0 && o->call[k] == ' '; k--) o->call[k] = 0;
        return o->call[0] && position(o, p + 18, n - 18);
    case '>': { int skip = n >= 8 && p[7] == 'z' && digit(p[1]) ? 8 : 1; copy(o, p + skip, n - skip); return true; }
    case ':': {
        if (n < 12 || p[10] != ':' || starts(p + 11, n - 11, "ack") || starts(p + 11, n - 11, "rej") || starts(p + 11, n - 11, "PARM.") || starts(p + 11, n - 11, "UNIT.") || starts(p + 11, n - 11, "EQNS.") || starts(p + 11, n - 11, "BITS.")) return false;
        int k = 11;
        while (k < n && p[k] != '{') k++;
        copy(o, p + 11, k - 11);
        return true;
    }
    }
    return false;
}

/* ---- the way out ---- */
static int address(uint8_t *to, const char *s, int ssid, bool last) {      /* "WIDE2-1" up to a comma; how many letters it took */
    int k = 0, i = 0;
    for (; s[i] && s[i] != ',' && s[i] != '-'; i++) { if (k == 6 || !(digit(s[i]) || (s[i] >= 'A' && s[i] <= 'Z'))) return 0; to[k++] = (uint8_t)(s[i] << 1); }
    if (!k) return 0;
    while (k < 6) to[k++] = ' ' << 1;
    if (s[i] == '-') { ssid = 0; for (i++; digit(s[i]); i++) ssid = ssid * 10 + s[i] - '0'; }
    if (ssid < 0 || ssid > 15) return 0;
    to[6] = (uint8_t)(0x60 | ssid << 1 | last);
    return i;
}
int packet_beacon(uint8_t *to, const char *call, int ssid, const char *path, const char symbol[2], int32_t lat, int32_t lon, int speed, int course, const char *text) {
    int n = 14, hops = 0;
    if (!address(to, "APZMYN", 0, false) || !address(to + 7, call, ssid, !path[0])) return 0;      /* APZ: experimental */
    to[6] |= 0x80;                                            /* a command: to it, not from it */
    for (const char *p = path; *p && hops < 3; hops++) {
        int k = address(to + n, p, 0, false);
        if (!k) return 0;
        n += 7; p += k;
        if (*p == ',') p++;
    }
    to[n - 1] |= 1;
    to[n++] = 3; to[n++] = 0xF0;
    uint32_t a = (uint32_t)labs((long)lat), b = (uint32_t)labs((long)lon);
    uint32_t am = (a % 100000 * 3 + 25) / 50, bm = (b % 100000 * 3 + 25) / 50;      /* hundredths of a minute */
    uint32_t ad = a / 100000 + am / 6000, bd = b / 100000 + bm / 6000;
    am %= 6000; bm %= 6000;
    char s[PACKET_ROOM], way[24] = "";
    if (course >= 0) snprintf(way, sizeof way, "%03d/%03d", course % 360 ? course % 360 : 360, (speed * 250 + 231) / 463 % 1000);
    int k = snprintf(s, sizeof s, "!%02u%02u.%02u%c%c%03u%02u.%02u%c%c%s%s", (unsigned)(ad % 100), (unsigned)(am / 100), (unsigned)(am % 100), lat < 0 ? 'S' : 'N', symbol[0], (unsigned)(bd % 1000), (unsigned)(bm / 100), (unsigned)(bm % 100), lon < 0 ? 'W' : 'E', symbol[1], way, text);
    if (k > PACKET_ROOM - n) k = PACKET_ROOM - n;
    memcpy(to + n, s, (size_t)k);
    return n + k;
}

uint32_t place_way(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, int *bearing) {
    const float r = .017453293e-5f;
    int32_t across = lon2 - lon1;
    if (across > 18000000) across -= 36000000; else if (across < -18000000) across += 36000000;
    float a = (float)lat1 * r, b = (float)lat2 * r, u = (float)(lat2 - lat1) * r, l = (float)across * r;      /* the differences first: near by, a float has no room for both */
    float su = sinf(u / 2), sl = sinf(l / 2), h = su * su + cosf(a) * cosf(b) * sl * sl;
    float w = atan2f(sinf(l) * cosf(b), sinf(u) + 2 * sinf(a) * cosf(b) * sl * sl) * 57.29578f;
    if (bearing) *bearing = ((int)(w + 360.5f)) % 360;
    return (uint32_t)(2 * 6371000.0f * asinf(sqrtf(h > 1 ? 1 : h)));
}
