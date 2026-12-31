/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include "orbit.h"
#define TURN    6.2831853072f
#define DEG     57.295779513f
#define RE2     (6378.137f * 6378.137f)
#define RP2     (6356.7523f * 6356.7523f)
#define ARIES   (TURN / 365.2421970f)                         /* what the stars gain in a day */
#define SPIN    ((TURN + ARIES) / 86400)                      /* the earth's, radians a second */
#define LIGHT   299792.458f

void orbit_spot(struct spot *s, int32_t latitude, int32_t longitude) {
    float a = (float)latitude * 1e-5f / DEG, o = (float)longitude * 1e-5f / DEG, ca = cosf(a), sa = sinf(a), co = cosf(o), so = sinf(o), d = sqrtf(RE2 * ca * ca + RP2 * sa * sa);
    *s = (struct spot){.up = {ca * co, ca * so, sa}, .east = {-so, co}, .north = {-sa * co, -sa * so, ca}, .at = {RE2 / d * ca * co, RE2 / d * ca * so, RP2 / d * sa}};
    s->moves[0] = -s->at[1] * SPIN; s->moves[1] = s->at[0] * SPIN;
}

void orbit_look(const struct sat *k, const struct spot *s, uint32_t utc, struct look *l) {
    float t = ((float)(int32_t)(utc - k->epoch) - k->part) / 86400, drag = k->drag * t / 2, larger = 1 + 4 * drag, turns = t * (1 - 7 * drag);
    float m = fmodf(k->anomaly + k->motion * t * (1 - 3 * drag), TURN), ea = m, c, sn, near;
    for (int i = 0; ; i++) {                                  /* Kepler's equation */
        c = cosf(ea); sn = sinf(ea); near = 1 - k->e * c;
        float off = (ea - k->e * sn - m) / near;
        if (fabsf(off) < 1e-5f || i == 12) break;
        ea -= off;
    }
    float a = k->a * larger, b = k->b * larger, n = k->motion / 86400, x = a * (c - k->e), y = b * sn, vx = -a * sn / near * n, vy = b * c / near * n;      /* in its plane */
    float w = k->perigee + k->perigee_way * turns, o = k->node + k->node_way * turns - (k->aries + TURN * (t - floorf(t)) + ARIES * t);      /* the node from Greenwich */
    float cw = cosf(w), sw = sinf(w), co = cosf(o), so = sinf(o);
    float xx = cw * co - sw * k->cos_i * so, xy = -sw * co - cw * k->cos_i * so, yx = cw * so + sw * k->cos_i * co, yy = -sw * so + cw * k->cos_i * co, zx = sw * k->sin_i, zy = cw * k->sin_i;
    float r[3] = {x * xx + y * xy - s->at[0], x * yx + y * yy - s->at[1], x * zx + y * zy - s->at[2]};
    float v[3] = {vx * xx + vy * xy, vx * yx + vy * yy, vx * zx + vy * zy};      /* as the stars see it; so is the place's own */
    float far = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    for (int i = 0; i < 3; i++) r[i] /= far;
    float up = r[0] * s->up[0] + r[1] * s->up[1] + r[2] * s->up[2], az = atan2f(r[0] * s->east[0] + r[1] * s->east[1], r[0] * s->north[0] + r[1] * s->north[1] + r[2] * s->north[2]) * DEG;
    l->elevation = asinf(up > 1 ? 1 : up < -1 ? -1 : up) * DEG;
    l->azimuth = az < 0 ? az + 360 : az;
    l->range = far;
    l->doppler = -((v[0] - s->moves[0]) * r[0] + (v[1] - s->moves[1]) * r[1] + v[2] * r[2]) / LIGHT;
}

static float high(const struct sat *k, const struct spot *s, uint32_t t) { struct look l; orbit_look(k, s, t, &l); return l.elevation; }
/* The second in which it crosses the horizon, up at one end and down at the other. */
static uint32_t cross(const struct sat *k, const struct spot *s, uint32_t down, uint32_t up) {
    while (down + 1 < up || up + 1 < down) { uint32_t mid = down < up ? down + (up - down) / 2 : up + (down - up) / 2; if (high(k, s, mid) >= 0) up = mid; else down = mid; }
    return up;
}
bool orbit_pass(const struct sat *k, const struct spot *s, uint32_t from, uint32_t until, struct pass *p) {
    uint32_t t = from, before = from;
    float h = high(k, s, t);
    if (h >= 0) {                                             /* on already: back to where it came up */
        for (int i = 0; h >= 0; i++) { if (i == 60) return false; t -= 60; h = high(k, s, t); }
        before = t; t += 60;
    } else for (; h < 0; h = high(k, s, t)) {
        if (t > until) return false;
        before = t;
        t += h < -40 ? 420 : h < -15 ? 180 : 60;
    }
    p->from = cross(k, s, before, t);
    uint32_t last = t < from ? from : t;
    h = high(k, s, last);
    for (int i = 0; h >= 0; i++) { if (i == 60) return false; before = last; last += 60; h = high(k, s, last); }
    p->to = cross(k, s, last, before);
    uint32_t lo = p->from, hi = p->to;
    while (hi - lo > 3) { uint32_t a = lo + (hi - lo) / 3, b = hi - (hi - lo) / 3; if (high(k, s, a) < high(k, s, b)) lo = a; else hi = b; }
    p->top_at = (lo + hi) / 2;
    p->top = high(k, s, p->top_at);
    return true;
}
