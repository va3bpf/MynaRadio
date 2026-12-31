/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* - The value is |x|, x what the symbols make of it through one pulse (dmr_pulse.h), always the same.
   - A sync is found by the size of its wave; a voice sync and a data sync are each other's negative, so alike here.
   - A burst's symbols: the likeliest path through 64 states, the last three symbols, each path taking away itself what
     its older ones leave. x and -x look the same, and where x passes near 0 the path may go on with the wrong sign:
     "turned".
   - So the path tells where that is cheapest, and the codes in the burst (the voice frames' Golay codes, the slot type)
     tell which sign each part has.
   Times are in symbols; in a burst from `start`, its first symbol's middle. */
#include <math.h>
#include <string.h>
#include "dmr_size.h"
#include "dmr_pulse.h"
#include "dmr_size_tables.h"
#include "dmr_call.h"

#define STATES 64
#define AHEAD  2                          /* the newest symbol is so much later than the values looked at */
#define PAST   7                          /* symbols that still count */
#define RATE   (4800.0 * 2048 / 26e6)     /* symbols a value */
#define RATEF  ((float)RATE)
#define RING   1024
#define SYMS   132
#define LEAD   15                         /* symbols before a repeater's burst: its CACH and three to begin with */
#define TAIL   3                          /* ... and after it, or the last ones are not sure */
#define ALL    (LEAD + SYMS + TAIL)
#define HUNT   0.90f
#define LEAST  0.20f                      /* of the wave itself, whatever the offset adds */
#define MAYBE  0.20f                      /* worth a closer look */
#define DUE    0.75f
#define PHASES 4
#define SPAN   50                         /* values in a sync's wave */
#define MOST   186
#define NONE   255
#define POOR   .18f                      /* error: noise alone 0.22 to 0.24, -119 dBm 0.13 */
#define KEEP   13                         /* bursts of a timeslot without a sync, until it is given up */
#define SLIP   (1024 / 26e6 * 4800)       /* the register is read a renewal earlier or later now and then (size.c) */
#define FADE   (1 / 96.0f)                /* a symbol, of the chip's high-pass: 20 ms */

struct dmr_size_stats dmr_size_stats;
struct made { float a[16], b[16], c[16], d[4], h[4], y; };     /* what each four of the older symbols make of a value; the newest one; the value */
static struct dmr_size_work {
    uint8_t ring[RING];
    union {
        struct { float cost[2][STATES], dc[2][STATES], err[2][STATES][2]; struct made made[3]; };     /* follow() */
        struct { float sign[SYMS], size[SYMS], cut[ALL + 1]; int8_t sure[2 * SYMS]; };     /* doubts(), after it. cut: what it would cost if the path turned before the n-th; sure: 16 is one level's worth */
    };
    uint32_t past[2][STATES];             /* the symbols, two bits each, the newest lowest; the state is the last three */
    uint8_t back[ALL + AHEAD][STATES / 4];
    float sym[ALL];                       /* the path's symbols */
    struct dmr_burst b;
} *W;
_Static_assert(sizeof(struct dmr_size_work) <= DMR_SIZE_WORK, "");
static uint32_t count;
static void (*out)(const struct dmr_burst *);
static double next, start;                /* the next burst's first symbol */
static float gain, best, usual;
static double best_at;
static bool proven;                       /* the place found was right */
static int astray;                        /* bursts on end that fit, but as no code would have it */
static int since, idle, seen[2], turn;               /* bursts since a sync; since one that made sense */
static bool direct;
static float drop, dropped;               /* what the high-pass has left at the start of what came before; the last burst's, its signs the right ones */
static const uint8_t kinds[4] = {DMR_SYNC_BS_VOICE, DMR_SYNC_MS_VOICE, DMR_SYNC_TS1_VOICE, DMR_SYNC_TS2_VOICE};
static const float level[4] = {-3, -1, 1, 3};

static float sync_symbol(int kind, int k) { return (dmr_sync_word[kind] >> (47 - 2 * k) & 1) ? -3 : 3; }
static inline float value(uint32_t n) { return line[W->ring[n % RING]]; }

void dmr_size_init(void *work, void (*burst)(const struct dmr_burst *)) {
    W = work;
    memset(W, 0, sizeof *W);
    memset(&dmr_size_stats, 0, sizeof dmr_size_stats);
    count = 0; best = 0; dropped = 0; gain = 1; turn = 0; usual = 0;
    seen[0] = seen[1] = KEEP;
    out = burst;
}

/* A sync's wave from value n on, less its mean; its size. */
static float wave(uint32_t n, float x[SPAN]) {
    float sum = 0, power = 0, v = 1;
    for (int i = 0; i < SPAN; i++) { if (W->ring[(n + (uint32_t)i) % RING] != NONE) v = value(n + (uint32_t)i); x[i] = v; sum += v; power += v * v; }
    return sqrtf(power - sum * sum / SPAN + 1e-9f);
}
static float match(const float *x, const float *s) {
    float c = 0;
    for (int i = 0; i < SPAN; i += 5) c += x[i] * s[i] + x[i + 1] * s[i + 1] + x[i + 2] * s[i + 2] + x[i + 3] * s[i + 3] + x[i + 4] * s[i + 4];
    return c;
}

/* The same with the discriminator off its middle: |x + d| is about |x| + d * the sign of x. */
static float match_off(const float *x, int q, int f, float size) {
    float c = match(x, shape[q][f]), o = 0;
    if (c < LEAST * size) return c / size;
    o = match(x, offset[q][f]);
    return sqrtf(c * c + o * o) / size;
}

/* The first value from the time t (after `start`) on, and its time. */
static uint32_t first_value(float t, float *at) {
    double v = ceil((start + (double)t) / RATE);
    *at = (float)(v * RATE - start);
    return (uint32_t)v;
}

/* The pulse's values at t, t + 1, ... t + n - 1, t being within the pulse or before it. */
static inline void pulses(float t, float *p, float *slope, int n) {
    float a = (t - PULSE_FROM) * PULSE_FINE;
    int i = (int)(a + 1024) - 1024;
    a -= (float)i;
    for (int j = 0; j < n; j++, i += PULSE_FINE) {
        if ((unsigned)i >= (PULSE_TO - PULSE_FROM) * PULSE_FINE) { p[j] = 0; if (slope) slope[j] = 0; continue; }
        float q = dmr_pulse[i], d = dmr_pulse[i + 1] - q;
        p[j] = q + a * d;
        if (slope) slope[j] = d * PULSE_FINE;
    }
}

#ifndef SENSE
#define SENSE 12
#endif
#ifndef HUNT2
#define HUNT2 HUNT
#endif
#ifndef W1
#define W1 .4f                            /* the noise is not white: a value's error is this times (the last one's less the one's before) */
#endif
#ifndef WEAK
#define WEAK .1f                          /* error of a signal whose codes need not agree */
#endif
#ifndef NEAR0
#define NEAR0 .9f                         /* of a symbol: the values that tell its bits */
#define NEAR1 1.2f
#endif
#ifndef FAR
#define FAR .3f                           /* a path that much worse than the best is given up */
#endif
/* The symbols of n from the time `start` on. fresh: nobody sent before it. again: W->sym has them from the pass before.
   A first pass takes the errors for white noise, which is quick. The one after it knows better: two things that matter
   with weak signals. The symbol after the newest one shows a little already, and is taken from the pass before, its sign
   as against the newest one's; and each path tells a value's error in part from its last two (W1). */
static void follow(int n, bool fresh, bool again) {
    int now = 0, live = 1;
    const int skip = fresh ? 0 : 3;
    uint8_t alive[STATES] = {0};
    W->cost[0][0] = 0; W->past[0][0] = 0; W->dc[0][0] = drop; W->err[0][0][0] = W->err[0][0][1] = 0;
    memset(W->back, 0, sizeof W->back);
    float t;
    uint32_t v = first_value(-AHEAD, &t);
    for (int k = 0; k < n + AHEAD; k++, now ^= 1) {
        struct made *w = W->made;
        int m = 0;
        for (; t < (float)(k - AHEAD + 1); v++, t += RATEF) {
            if (k < AHEAD + skip || m == 3 || W->ring[v % RING] == NONE) continue;
            float h[PAST + 1], soon = 0;
            pulses(t - (float)k, h, 0, PAST + 1);
            if (again && k + 1 < n) { pulses(t - (float)(k + 1), &soon, 0, 1); soon *= gain * (W->sym[k] < 0 ? -W->sym[k + 1] : W->sym[k + 1]); }
            for (int i = 0; i <= PAST; i++) h[i] = i > k || k - i >= n ? 0 : h[i] * gain;     /* no symbols before or after */
            for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
                w[m].a[i << 2 | j] = level[i] * h[2] + level[j] * h[1];
                w[m].b[i << 2 | j] = level[i] * h[4] + level[j] * h[3];
                w[m].c[i << 2 | j] = level[i] * h[6] + level[j] * h[5];
            }
            for (int i = 0; i < 4; i++) w[m].d[i] = level[i] * h[7];
            w[m].h[0] = -(w[m].h[3] = 3 * h[0] + soon); w[m].h[1] = -(w[m].h[2] = h[0] + soon);
            w[m++].y = value(v);
        }
        const float *cost = W->cost[now], *dc = W->dc[now];
        const uint32_t *past = W->past[now];
        float *to = W->cost[!now], *dc2 = W->dc[!now], top = 1e9f;
        uint32_t *past2 = W->past[!now];
        uint8_t from[STATES];
        uint32_t groups = 0;                                 /* of four states each: where anybody came to */
        const float (*err)[2] = W->err[now];
        float (*err2)[2] = W->err[!now];
        for (int i = 0; i < live; i++) {
            const int s = alive[i], g = (s & 15) << 2;
            const uint32_t p = past[s];
            const float c = cost[s], d = dc[s];
            float x[3], n0 = c, n1 = c, n2 = c, n3 = c;
            float *t4 = to + g;
            if (!(groups >> (s & 15) & 1)) { groups |= 1u << (s & 15); t4[0] = t4[1] = t4[2] = t4[3] = 1e9f; }
            for (int j = 0; j < m; j++) x[j] = d + w[j].a[p & 15] + w[j].b[p >> 4 & 15] + w[j].c[p >> 8 & 15] + w[j].d[p >> 12 & 3];
            if (!again) {
                for (int j = 0; j < m; j++) {
                    const float v = x[j], h = w[j].h[2], h3 = w[j].h[3], z = w[j].y;
                    float e;
                    e = fabsf(v - h3) - z; n0 += e * e;
                    e = fabsf(v - h) - z; n1 += e * e;
                    e = fabsf(v + h) - z; n2 += e * e;
                    e = fabsf(v + h3) - z; n3 += e * e;
                }
                if (n0 < t4[0]) { t4[0] = n0; from[g] = (uint8_t)s; if (n0 < top) top = n0; }
                if (k >= n) continue;                        /* after the end there is one way only */
                if (n1 < t4[1]) { t4[1] = n1; from[g + 1] = (uint8_t)s; if (n1 < top) top = n1; }
                if (n2 < t4[2]) { t4[2] = n2; from[g + 2] = (uint8_t)s; if (n2 < top) top = n2; }
                if (n3 < t4[3]) { t4[3] = n3; from[g + 3] = (uint8_t)s; if (n3 < top) top = n3; }
                continue;
            }
            const float was1 = err[s][0], was2 = err[s][1];
#define ERROR(v, y) ((v) < 0 ? -(y) - (v) : (y) - (v))
            for (int q = 0; q < (k < n ? 4 : 1); q++) {
                float a = was2, b = was1, z = c, u, v;
                if (m > 0) { v = x[0] + w[0].h[q]; v = ERROR(v, w[0].y); u = v - W1 * (b - a); z += u * u; a = b; b = v; }
                if (m > 1) { v = x[1] + w[1].h[q]; v = ERROR(v, w[1].y); u = v - W1 * (b - a); z += u * u; a = b; b = v; }
                if (m > 2) { v = x[2] + w[2].h[q]; v = ERROR(v, w[2].y); u = v - W1 * (b - a); z += u * u; a = b; b = v; }
                if (z < t4[q]) { t4[q] = z; from[g + q] = (uint8_t)s; err2[g + q][0] = b; err2[g + q][1] = a; if (z < top) top = z; }
            }
        }
        const float fade = (k > PAST - 1 ? PULSE_SLOW * FADE * gain : 0);
        top += FAR;
        live = 0;
        for (int i = 0; i < STATES; i++) {
            if (!(groups >> (i >> 2) & 1)) { i += 3; continue; }
            if (to[i] > top) continue;
            int s = from[i];
            alive[live++] = (uint8_t)i;
            past2[i] = past[s] << 2 | (uint32_t)(i & 3);
            dc2[i] = dc[s] * (1 - FADE) + level[past[s] >> (2 * PAST - 2) & 3] * fade;
            W->back[k][i >> 2] |= (uint8_t)(s >> 4 << 2 * (i & 3));
        }
        dmr_size_stats.paths += (uint32_t)live;
    }
    int s = alive[0];
    for (int i = 1; i < live; i++) if (W->cost[now][alive[i]] < W->cost[now][s]) s = alive[i];
    dmr_size_stats.fit = W->cost[now][s] / (float)n;
    dmr_size_stats.passes++;
    for (int k = n + AHEAD - 1; k >= 0; k--) { if (k < n) W->sym[k] = level[s & 3]; s = (W->back[k][s >> 2] >> (2 * (s & 3)) & 3) << 4 | s >> 2; }
}

/* What a value costs if its error is e and the two before it had was[]. */
static inline float cost_of(float x, float y, float was[2]) {
    float e = x < 0 ? -y - x : y - x, u = e - W1 * (was[0] - was[1]);
    was[1] = was[0]; was[0] = e;
    return u * u;
}

/* What a turn before each symbol would cost: only the values near it see it. And what each symbol alone costs with the
   other sign or the other size. Also how late the values are, how large, and how much more the high-pass had left. */
static void doubts(int n, int first, float *late, float *more, float *left_over, bool last) {
    float *sign = W->sign, *size = W->size;
    if (last) { memset(W->cut, 0, sizeof W->cut); memset(sign, 0, sizeof W->sign); memset(size, 0, sizeof W->size); }
    float se = 0, ss = 1e-6f, xe = 0, xx = 1e-6f, dc = drop, de = 0, dd = 1, t;
    const float *sym = W->sym;
    int k = -1;
    uint32_t v = first_value(0, &t);
    float fading = expf(-t * FADE);
    float was[2] = {0, 0}, was_cut[16][2], was_sign[16][2], was_size[16][2];     /* the last errors, as it is and with each symbol changed */
    int in = 0;                          /* symbols below that have theirs */
    const int each = last ? 1 : 2;       /* a first look needs only half of the values */
    const float step = RATEF * (float)each, less = 1 - step * FADE;
    for (; t < (float)n; v += (uint32_t)each, t += step, fading *= less) {
        int c = (int)t, a = c - 6 < 0 ? 0 : c - 6, z = c + 3 >= n ? n - 1 : c + 3;
        for (; k < c - 7; k++) if (k >= 0) dc += (sym[k] * PULSE_SLOW * gain - dc) * FADE;
        if (W->ring[v % RING] == NONE) continue;
        float p[10], late_p[10], slope[10], x = 0, d = 0;
        pulses(t - (float)z, late_p, slope, z - a + 1);
        for (int i = a; i <= z; i++) { float q = late_p[z - i] * gain * sym[i]; p[i - a] = q; x += q; d += slope[z - i] * sym[i]; }
        x += dc;
        bool minus = x < 0;
        float y = value(v), e = fabsf(x) - y, w = minus ? -fading : fading;
        if (last) {
            float left = dc;
            for (; in <= z; in++) for (int j = 0; j < 2; j++) was_cut[in & 15][j] = was_sign[in & 15][j] = was_size[in & 15][j] = was[j];
            const float e2 = cost_of(x, y, was);
            for (int i = a; i <= z; i++) {
                float q = p[i - a];
                W->cut[i] += cost_of(2 * left - x, y, was_cut[i & 15]) - e2;
                left += q;
                int s = i - first;
                if (s < 0 || s >= SYMS || t < (float)i - NEAR0 || t >= (float)i + NEAR1) continue;
                sign[s] += cost_of(x - 2 * q, y, was_sign[i & 15]) - e2;
                size[s] += cost_of(fabsf(sym[i]) > 2 ? x - q * (2 / 3.0f) : x + 2 * q, y, was_size[i & 15]) - e2;
            }
        }
        d *= minus ? -gain : gain;
        if (t < 3) continue;
        de -= e * w; dd += w * w;
        se -= e * d; ss += d * d; xe -= e * fabsf(x); xx += x * x;
    }
    *late = se / ss; *more = xe / xx; *left_over = de / dd;
    if (!last) return;
    float error = dmr_size_stats.fit / 2.645f / (gain * gain), unit = 16 / (error * 4 + 1e-3f);
    for (int i = 0; i < SYMS; i++) for (int j = 0; j < 2; j++) { float q = (j ? size[i] : sign[i]) * unit; W->sure[2 * i + j] = (int8_t)(q > 112 ? 112 : q < 1 ? 1 : q); }
}

/* The burst's soft bits, its symbols' signs times those of `sign` (each +-1). */
static void soften(const int8_t *sign, int first) {
    struct dmr_burst *b = &W->b;
    memset(b->bits, 0, sizeof b->bits);
    for (int k = 0; k < SYMS; k++) {
        float s = W->sym[first + k] * sign[k];
        bool minus = s < 0, big = s > 2 || s < -2;
        b->soft[2 * k] = (int8_t)(minus ? -W->sure[2 * k] : W->sure[2 * k]);
        b->soft[2 * k + 1] = (int8_t)(big ? -W->sure[2 * k + 1] : W->sure[2 * k + 1]);
        b->bits[k >> 2] |= (uint8_t)(((unsigned)minus << 1 | big) << (6 - 2 * (k & 3)));
    }
}

/* A voice burst's parts, in which a sign is told: 0 and 4 the first and the last frame, 1 and 3 the second's halves, 2 the middle. */
static const uint8_t edge[6] = {0, 36, 54, 78, 96, 132};
#define TURNS 4                           /* places looked at in a part */
static int spots(int part, int first, float limit, uint8_t at[TURNS]) {     /* the cheapest places to turn in it */
    const float *cut = W->cut + first;
    int n = 0;
    for (int k = edge[part] + 1; k < edge[part + 1]; k++) {
        if (cut[k] > limit) continue;
        int i = n < TURNS ? n++ : TURNS;
        while (i > 0 && cut[at[i - 1]] > cut[k]) { if (i < TURNS) at[i] = at[i - 1]; i--; }
        if (i < TURNS) at[i] = (uint8_t)k;
    }
    return n;
}
static void lay(int8_t *sign, int part, int s, int at) { for (int k = edge[part]; k < edge[part + 1]; k++) sign[k] = (int8_t)(at && k >= at ? -s : s); }

static const uint8_t vec_w[36] = {0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,2,0,2,0,2,0,2,0,2,0,2,0,2};     /* the interleave, as in dmr_call.c */
static const uint8_t bit_w[36] = {23,10,22,9,21,8,20,7,19,6,18,5,17,4,16,3,15,2,14,1,13,0,12,10,11,9,10,8,9,7,8,6,7,5,6,4};
static const uint8_t vec_y[36] = {0,2,0,2,0,2,0,2,0,3,0,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3};
static const uint8_t bit_y[36] = {5,3,4,2,3,1,2,0,1,13,0,12,22,11,21,10,20,9,19,8,18,7,17,6,16,5,15,4,14,3,13,2,12,1,11,0};
static uint32_t syndrome(uint32_t w) {    /* of 23 bits */
    static const uint16_t rows[12] = {0x475, 0x49F, 0x54B, 0x6E3, 0x1B3, 0x366, 0x6CC, 0x1ED, 0x3DA, 0x7B4, 0x31D, 0x63A};
    uint32_t c = w & 0x7FF;
    for (int r = 0; r < 12; r++) if (w >> (r + 11) & 1) c ^= rows[r];
    return c;
}
/* One voice frame's cost with these signs: how sure the bits were that its two Golay codes change. */
static float frame(int which, const int8_t *sign, int first) {
    uint32_t c[2] = {0, 0};
    uint8_t s[2][24];
    for (int i = 0; i < 36; i++) {
        int k = which == 0 ? i : which == 1 ? (i < 18 ? 36 + i : 60 + i) : 96 + i;
        float x = W->sym[first + k] * sign[k];
        if (vec_w[i] < 2) { c[vec_w[i]] |= (uint32_t)(x < 0) << bit_w[i]; s[vec_w[i]][bit_w[i]] = (uint8_t)W->sure[2 * k]; }
        if (vec_y[i] < 2) { c[vec_y[i]] |= (uint32_t)(x > 2 || x < -2) << bit_y[i]; s[vec_y[i]][bit_y[i]] = (uint8_t)W->sure[2 * k + 1]; }
    }
    int sum = 0;
    uint32_t w = c[0] >> 1, e = golay_wrong[syndrome(w)];
    for (int i = 0; i < 3; i++, e >>= 5) if ((e & 31) < 23) { w ^= 1u << (e & 31); sum += s[0][(e & 31) + 1]; }
    if ((uint32_t)__builtin_parity(w) != (c[0] & 1)) sum += s[0][0];
    uint32_t pr = 16 * (w >> 11), pn = 0;
    for (int j = 22; j >= 0; j--) { pr = (173 * pr + 13849) & 0xFFFF; pn |= (pr >> 15) << j; }
    e = golay_wrong[syndrome(c[1] ^ pn)];
    for (int i = 0; i < 3; i++, e >>= 5) if ((e & 31) < 23) sum += s[1][e & 31];
    dmr_size_stats.tried++;
    return (float)sum / 16;
}

/* The signs of a voice burst: each part begins with one, may turn once, and the next goes on with it. middle: the sign
   there, if a sync tells it, else 0. How bad the best is. */
static float signs(int8_t *sign, int first, int middle) {
    float error = dmr_size_stats.error * dmr_size_stats.error, unit = .5f / (error * 2 + 1e-4f);     /* costs as if in bits */
    uint8_t at[5][TURNS + 1];
    int n[5];
    for (int p = 0; p < 5; p++) { at[p][0] = 0; n[p] = 1 + spots(p, first, 60 * error, at[p] + 1); }
    int8_t t[SYMS];
#define TURN(p, i) (at[p][i] ? W->cut[first + at[p][i]] * unit : 0)
    float end0[2] = {1e9f, 1e9f}, three[2][2] = {{1e9f, 1e9f}, {1e9f, 1e9f}}, end3[2] = {1e9f, 1e9f}, top = 1e9f;
    struct { uint8_t at, was; } how0[2] = {{0}};
    struct { uint8_t a, m, c; } how3[2][2] = {{{0}}};
    int was3[2] = {0}, e4 = 0;
    uint8_t at4 = 0;
    for (int s = 0; s < 2; s++) for (int i = 0; i < n[0]; i++) {
        lay(t, 0, s ? -1 : 1, at[0][i]);
        float c = frame(0, t, first) + TURN(0, i);
        int e = s ^ !!at[0][i];
        if (c < end0[e]) { end0[e] = c; how0[e].at = at[0][i]; how0[e].was = (uint8_t)s; }
    }
    /* the second frame is in two parts, the middle between them */
    for (int s = 0; s < 2; s++) for (int i = 0; i < n[1]; i++) {
        int s2 = s ^ !!at[1][i];
        lay(t, 1, s ? -1 : 1, at[1][i]);
        for (int turned = 0; turned < 2 && turned < n[2]; turned++) {
            float cm = turned ? TURN(2, 1) : 0;
            if (middle && (s2 ? -1 : 1) != middle) cm += 20;
            if (middle && turned) cm += 20;
            int s3 = s2 ^ turned;
            for (int j = 0; j < n[3]; j++) {
                float c = TURN(1, i) + cm + TURN(3, j);
                int e = s3 ^ !!at[3][j];
                if (c >= three[s][e]) continue;
                lay(t, 3, s3 ? -1 : 1, at[3][j]);
                c += frame(1, t, first);
                if (c < three[s][e]) { three[s][e] = c; how3[s][e].a = at[1][i]; how3[s][e].m = turned ? at[2][1] : 0; how3[s][e].c = at[3][j]; }
            }
        }
    }
    for (int s = 0; s < 2; s++) for (int e = 0; e < 2; e++) if (end0[s] + three[s][e] < end3[e]) { end3[e] = end0[s] + three[s][e]; was3[e] = s; }
    for (int s = 0; s < 2; s++) for (int i = 0; i < n[4]; i++) {
        float c = end3[s] + TURN(4, i);
        if (c >= top) continue;
        lay(t, 4, s ? -1 : 1, at[4][i]);
        c += frame(2, t, first);
        if (c < top) { top = c; e4 = s; at4 = at[4][i]; }
    }
    int s = was3[e4], a = how3[s][e4].a, m = how3[s][e4].m, c = how3[s][e4].c, s2 = s ^ !!a, s3 = s2 ^ !!m;
    lay(sign, 0, how0[s].was ? -1 : 1, how0[s].at);
    lay(sign, 1, s ? -1 : 1, a);
    lay(sign, 2, s2 ? -1 : 1, m);
    lay(sign, 3, s3 ? -1 : 1, c);
    lay(sign, 4, e4 ? -1 : 1, at4);
    dmr_size_stats.turned += !!how0[s].at + !!a + !!m + !!c + !!at4;
    return top;
}

/* Or is it data? Its sync is the voice sync with the signs turned, so an idle burst, which repeaters send where nobody
   talks, looks like speech. Its codes tell, also where the path turned once before the sync and once after it. */
static bool data(int8_t *sign, int first, int middle) {
    uint8_t at[2][1 + 2 * TURNS], cc, type, lc[12];
    int n[2];
    for (int h = 0; h < 2; h++) {
        at[h][0] = 0; n[h] = 1;
        for (int p = h ? 3 : 0; p < (h ? 5 : 2); p++) n[h] += spots(p, first, 1e9f, at[h] + n[h]);
    }
    int8_t s[SYMS];
    for (int sum = 0; sum < n[0] + n[1] - 1 && sum <= 2; sum++) for (int i = 0; i < n[0] && i <= sum; i++) {     /* none turned first; six tries, it has to be quick */
        int j = sum - i;
        if (j >= n[1]) continue;
        for (int k = 0; k < SYMS; k++) s[k] = (int8_t)(k < at[0][i] || (at[1][j] && k >= at[1][j]) ? -middle : middle);
        soften(s, first);
        if (!dmr_slot_type(W->b.bits, &cc, &type) || !(dmr_bptc196(W->b.bits, lc) || (type == DMR_DT_TERMINATOR_LC && cc == dmr_slot[0].cc + dmr_slot[1].cc))) continue;
        memcpy(sign, s, sizeof s);
        return true;
    }
    return false;
}

#define BAD (POOR * POOR / 3 * 2.645f * gain * gain)     /* error .10 */
/* A strong repeater's signal, both timeslots of which leave no time: the first pass is good enough. */
#ifndef QUICK
#define QUICK .07f
#endif
static bool quick(void) { return !direct && dmr_size_stats.fit < QUICK * QUICK * 2.645f * gain * gain; }
/* The symbols from `next` on, `next` and `drop` made better on the way, in so many passes at most; it stops
   when the first fits worse than that. */
static void fit(int all, int first, int passes, float worst, float *late, float *more, float *off) {
    for (bool again = false;; again = true) {
        start = next - first;
        follow(all, direct, again);
        doubts(all, first, late, more, off, false);
        if (*late > .3f) *late = .3f;
        if (*late < -.3f) *late = -.3f;
        if (dmr_size_stats.fit > worst && dmr_size_stats.fit > BAD) return;
        worst = 1e9f;
        if (--passes == 0 || ((again || quick()) && fabsf(*late) < .06f && fabsf(*off) < .03f)) return;     /* far off: once more */
        next -= *late;
        drop += *off;
    }
}

#ifndef PART
#define PART 40                           /* symbols, enough to tell what fits */
#endif
static void burst(void) {
    struct dmr_burst *b = &W->b;
    memset(b, 0, sizeof *b);
    b->first = since < 0;
    float top = 0, x[SPAN];                                  /* a sync where one is due? */
    int kind = 0;
    double when = next;
    uint32_t had = 0;
    float size = 1;
    for (int i = -4; i <= 4; i++) {
        double t = (next + 57) / RATE + i / (double)PHASES;
        uint32_t n = (uint32_t)t + 1;
        int f = (int)(((double)n - t) * PHASES + .5);
        if (f == PHASES) { f = 0; n--; }                     /* n - f / 4 is the time */
        if (n != had) size = wave(n, x);
        had = n;
        for (int q = 0; q < 4; q++) { float c = match_off(x, q, f, size); if (c > top) { top = c; kind = q; when = t * RATE - 57; } }
    }
    bool synced = top >= (seen[turn] >= KEEP ? HUNT : DUE);
    if (synced && !b->first) { proven = true; astray = 0; }
    if (synced) { next += (when - next) * (b->first ? 1 : .3); direct = kind != 0; since = idle = seen[turn] = 0; dmr_size_stats.syncs++; }
    else { since = since < 0 ? 1 : since + 1; idle++; seen[turn]++; }
    b->since_sync = since;
    int mine = turn;
    turn ^= 1;
    dmr_size_stats.bursts++;
    if (seen[mine] >= KEEP || (direct && seen[mine] >= 7)) { b->empty = true; out(b); return; }

    int first = direct ? 0 : LEAD, all = first + SYMS + (direct ? 0 : TAIL);
    float late, more, off;
    const double at = next;
    drop = direct ? dropped : 0;
    fit(all, first, 3, 2.5f * usual, &late, &more, &off);
    /* It does not fit. Either the high-pass had more or less left than last time (after a strong signal the discriminator
       runs to its end), or the register was read a renewal later or earlier. The burst's first part tells. */
    if (dmr_size_stats.fit > 2.5f * usual && dmr_size_stats.fit > BAD) {
        static const struct { float drop, slip; } other[] = {{.6f, 0}, {.3f, 0}, {.9f, 0}, {0, 0}, {-1, (float)SLIP}, {-1, -(float)SLIP}};
        const double was_next = next;
        const float was_drop = drop, was_fit = dmr_size_stats.fit;
        float least = 1e9f;
        int k = 0;
        for (int i = direct ? 0 : 4; i < 6; i++) {
            next = at + (double)other[i].slip;
            drop = other[i].drop < 0 ? direct ? dropped : 0 : other[i].drop;
            start = next - first;
            follow(first + PART, direct, false);
            if (dmr_size_stats.fit < least) { least = dmr_size_stats.fit; k = i; }
            if (least < 1.5f*BAD) break;                        /* that is it */
        }
        next = at + (double)other[k].slip;
        drop = other[k].drop < 0 ? direct ? dropped : 0 : other[k].drop;
        fit(all, first, 2, 1e9f, &late, &more, &off);
        if (dmr_size_stats.fit > was_fit) { next = was_next; drop = was_drop; fit(all, first, 1, 1e9f, &late, &more, &off); }
    }
    const float best_fit = dmr_size_stats.fit;
    doubts(all, first, &late, &more, &off, true);
    if (best_fit < 4 * usual || b->first) usual += (best_fit - usual) * (b->first ? 1 : .1f);
    else usual *= 1.1f;
    dmr_size_stats.error = sqrtf(dmr_size_stats.fit / 2.645f) / gain;
    bool sound = dmr_size_stats.error < .2f;
    if (sound) next -= late * .3f;
    b->error = dmr_size_stats.error;
    b->poor = b->error > POOR;
    int8_t sign[SYMS];
    int middle = 0;
    if (synced) {                                            /* + if the path has the voice sync's signs */
        int s = 0;
        for (int k = 0; k < 24; k++) s += W->sym[first + 54 + k] * sync_symbol(kinds[kind], k) > 0 ? 1 : -1;
        middle = s >= 0 ? 1 : -1;
    }
    float bad = signs(sign, first, middle);
    if (sound && (synced || bad < 40)) {                     /* not from noise, a bare carrier or a wrong path */
        gain *= 1 + more * .3f;
        gain = gain < .7f ? .7f : gain > 1.4f ? 1.4f : gain;
    }
    dmr_size_stats.gain = gain;
    /* Somebody is there, sync or not, if the codes agree too: a signal taken up at the wrong place fits as well. */
    if (!b->poor && bad < SENSE) { seen[mine] = idle = astray = 0; proven = true; }
    else if (b->error < WEAK && !synced && bad > 40) astray++;     /* a weak signal's codes disagree at the right place too */
    if (synced) {
        b->sync = kinds[kind];
        if (bad > SENSE && data(sign, first, -middle)) b->sync++;
        else b->doubt = bad > 60;
    }
    soften(sign, first);
    dropped = sound ? drop * sign[0] : 0;
    if (!direct) for (int k = 0; k < 12; k++) { float s = W->sym[3 + k] * sign[0]; b->cach = b->cach << 2 | (uint32_t)(s < 0) << 1 | (s > 2 || s < -2); }
    out(b);
}

static void hunt(void) {
    if (count < SPAN + 16) return;
    uint32_t n = count - SPAN;
    float x[SPAN], size = wave(n, x);
    for (int q = 0; q < 4; q++) {
        if (match(x, shape[q][0]) < MAYBE * size) continue;
        for (int f = 0; f < PHASES; f++) {
            float c = match_off(x, q, f, size);
            if (c >= (HUNT2) && c > best) { best = c; best_at = ((double)n - (double)f / PHASES) * RATE; }
        }
    }
    if (best > 0 && (double)n * RATE - best_at > 3) {
        next = best_at - 57;
        best = 0;
        since = -1; idle = 0; proven = false; astray = 0;
        gain = 1;
        seen[0] = seen[1] = KEEP;
        dmr_size_stats.locked = true;
    }
}

bool dmr_size_middle(uint32_t more) {
    float t = (float)((double)(count + more) * RATE - next);
    return dmr_size_stats.locked && seen[turn] < 2 * 6 && t > 58 && t < 68;
}

void dmr_size_values(const uint8_t *v, int n) {
    while (n--) {
        uint8_t x = *v++;
        W->ring[count++ % RING] = x > MOST ? NONE : x;     /* now and then one is read wrong: no signal is so large */
        if (!dmr_size_stats.locked) {
            if (count > 1u << 30 && best == 0) count = count % RING + RING;
            hunt();
        }
        else if ((float)((double)count * RATE - next) > SYMS + 5) {
            burst();
            next += 144;
            /* a weak one's next sync has to have its chance */
            if (idle >= (proven ? 2 * KEEP : W->b.error > WEAK && !W->b.poor ? 14 : 6) || astray >= 3) { dmr_size_stats.locked = false; dmr_size_stats.lost++; }
        }
    }
}
