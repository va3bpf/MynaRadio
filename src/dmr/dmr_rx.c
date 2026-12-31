/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The path from the BK4829 to the ADC takes away what is under 400 Hz and bends what is over 3 kHz, always the same
   way, so the filters (dmr_coef.h, made by tools/dmr/train.py from recordings) are fixed. The matched filter's output
   holds nothing over 2.9 kHz, so it is kept at two values a symbol, and any instant between them can be had back.
   - hunting: the linear equalizer twice a symbol, correlated with the 24 symbols of each sync
   - locked: a burst every 30 ms, timed by the syncs in it; its symbols through the decision feedback equalizer, which
     puts the low frequencies back from the past symbols. These are fed back soft (the mean symbol, given the noise):
     a doubtful one then does less harm. See tools/weak.py for what that is worth.
   Times are counted in half symbols, 9600 a second. */
#include <math.h>
#include <string.h>
#include "dmr_rx.h"
#include "dmr_coef.h"

#define STEP  DOWN                       /* samples in half a symbol */
#define SLOT  288
#define SYNC  108                        /* the sync's first symbol in a burst */
#define CACH  12                         /* symbols */
#define SYMS  132
#define HUNT  0.86f                      /* correlation at which a sync starts a time line */
#define DUE   0.70f                      /* ... and is taken for one where one is due, in a timeslot in use */
#define REACH 6                          /* a sync may be so many samples early or late */
#define GONE  12                         /* a timeslot's own bursts without one until it counts as empty */
#define KEEP  26                         /* bursts without a sync until the signal is given up */
#define SINC  10                         /* taps to get an instant between two values; the 5th is the one before it */
#define FF    (2 * DMR_FF + 1)
#define TAPS  (FF + SINC - 1)
#define RING  1024
#define MASK  (RING - 1)

struct dmr_rx_stats dmr_rx_stats;
static float ring[RING + TAPS];                  /* the matched filter's output; the start again at the end */
static uint32_t count;                           /* values in */
static float lin[64];                            /* hunting: the linear equalizer's outputs */
static uint32_t lin_n;
static float want[4][24];                        /* the voice syncs' symbols; data: their negatives */
static const uint8_t kinds[4] = {DMR_SYNC_BS_VOICE, DMR_SYNC_MS_VOICE, DMR_SYNC_TS1_VOICE, DMR_SYNC_TS2_VOICE};
static float gain, noise[2][2];                  /* noise: of a timeslot, through each equalizer */
static uint32_t next;                            /* locked: the next burst's first symbol, */
static float part;                               /* and this much later (0 to 1) */
static float best;                               /* hunting: the best sync of those close together */
static uint32_t best_at;
static int since;                                /* bursts without a sync; seen: of each timeslot, its own */
static int seen[2], turn;
static bool direct;                              /* a radio's own signal, not a repeater's: on for its bursts only */
static void (*out)(const struct dmr_burst *);

static float dot(const float *x, const float *c, int n) {
    float s = 0;
    for (; n >= 4; n -= 4, x += 4, c += 4) s += x[0] * c[0] + x[1] * c[1] + x[2] * c[2] + x[3] * c[3];
    while (n--) s += *x++ * *c++;
    return s;
}
static const float *at(uint32_t t) { return &ring[t & MASK]; }

/* The filter for the instant f (0 to 1) after a value: windowed sinc, taps -4 to 5. */
static void between(float f, float h[SINC]) {
    float sum = 0;
    for (int j = 0; j < SINC; j++) {
        float t = (float)(j - (SINC / 2 - 1)) - f, w = cosf(t * (3.14159265f / (SINC + 1)));
        h[j] = fabsf(t) < 1e-4f ? 1 : sinf(3.14159265f * t) / (3.14159265f * t) * w * w;
        sum += h[j];
    }
    for (int j = 0; j < SINC; j++) h[j] /= sum;
}

/* The best fitting sync in 24 values, `step` apart: its kind, the correlation, the size of a level. */
static int match(const float *v, float *corr, float *level) {
    float mean = 0, power = 0, top = 0;
    int kind = DMR_SYNC_NONE;
    for (int k = 0; k < 24; k++) mean += v[k];
    mean /= 24;
    for (int k = 0; k < 24; k++) power += (v[k] - mean) * (v[k] - mean);
    for (int p = 0; p < 4; p++) {
        float s = 0;
        for (int k = 0; k < 24; k++) s += (v[k] - mean) * want[p][k];
        if (fabsf(s) > fabsf(top)) { top = s; kind = kinds[p] + (s < 0); }
    }
    *corr = power > 0 ? fabsf(top) / sqrtf(216 * power) : 0;
    *level = fabsf(top) / 216;
    return kind;
}

void dmr_rx_init(void (*burst)(const struct dmr_burst *)) {
    for (int p = 0; p < 4; p++)
        for (int k = 0; k < 24; k++) want[p][k] = (dmr_sync_word[kinds[p]] >> (47 - 2 * k) & 1) ? -3 : 3;
    memset(ring, 0, sizeof ring);
    memset(&dmr_rx_stats, 0, sizeof dmr_rx_stats);
    count = lin_n = 0;
    best = 0;
    gain = 1; turn = 0; seen[0] = seen[1] = GONE;
    for (int i = 0; i < 4; i++) noise[i >> 1][i & 1] = 0.6f;
    out = burst;
}

/* The burst at `next` through equalizer w: its bits; the rms error. */
static float equalize(struct dmr_burst *b, int w) {
    static const struct { const float *c, *back; float late; } eq[2] = {{dmr_weak, dmr_weak_back, 0.2f / STEP}, {dmr_strong, dmr_strong_back, 0.2f / STEP}};
    static float kept[2][DMR_BACK];              /* a repeater's burst before ends where this one's CACH starts */
    float *past = kept[w], e2 = 0, *rms = &noise[!turn][w], k2 = 0.5f / (*rms * *rms);
    float f = part + eq[w].late, h[SINC], c[TAPS] = {0};
    int whole = (int)floorf(f);
    between(f - (float)whole, h);
    for (int j = 0; j < SINC; j++) for (int m = 0; m < FF; m++) c[m + j] += eq[w].c[m] * h[j] / gain;
    uint32_t t = next + (uint32_t)(whole - 2 * CACH - DMR_FF - (SINC / 2 - 1));
    for (int k = -CACH; k < SYMS; k++, t += 2) {
        float v = dot(at(t), c, TAPS) + dot(past, eq[w].back, DMR_BACK);
        float m = fabsf(v), d = m < 2 ? 1 : 3, e = m - d;
        unsigned two = (unsigned)(v < 0) << 1 | (m >= 2);
        if (k >= 0) {
            float l1 = m > 2 ? 2 * (m - 1) : m, l0 = 2 - m;         /* the sign: 1 is minus; the size: 1 is 3 */
            if (l1 > 7) l1 = 7;
            if (l0 < -7) l0 = -7;
            e2 += e * e;
            b->soft[2 * k] = (int8_t)(16 * (v < 0 ? -l1 : l1));
            b->soft[2 * k + 1] = (int8_t)(16 * l0);
            b->bits[k >> 2] |= (uint8_t)(two << (6 - 2 * (k & 3)));
        } else b->cach = b->cach << 2 | two;
        float fed;
        if (k < 0 && direct) fed = 0;                               /* nobody sent before it */
        else if (b->sync && k >= 54 && k < 78) fed = (dmr_sync_word[b->sync] >> (47 - 2 * (k - 54)) & 1) ? -3 : 3;     /* known */
        else {
            float a = expf(-(m - 1) * (m - 1) * k2), z = expf(-(m - 3) * (m - 3) * k2), n = expf(-(m + 1) * (m + 1) * k2);
            fed = a + z + n > 1e-20f ? (a + 3 * z - n) / (a + z + n) : 3;
            if (v < 0) fed = -fed;
        }
        memmove(past + 1, past, sizeof kept[0] - sizeof *past);
        past[0] = fed;
    }
    float e = sqrtf(e2 / SYMS);
    *rms += ((e < 0.2f ? 0.2f : e * 1.2f) - *rms) * 0.25f;
    return e;
}

static void burst(void) {
    struct dmr_burst b;
    memset(&b, 0, sizeof b);
    b.first = since < 0;
    /* A sync up to REACH samples early or late: the linear equalizer around it, and the instants between. */
    enum { EDGE = SINC / 2 + 2, WIDE = 47 + 2 * EDGE + SINC / 2 };
    float z[WIDE], c[2 * REACH + 1], l[2 * REACH + 1];
    int kind[2 * REACH + 1], top = 0;
    for (int i = 0; i < WIDE; i++) z[i] = dot(at(next + SYNC - EDGE - DMR_FF + (uint32_t)i), dmr_linear, FF);
    for (int i = 0; i <= 2 * REACH; i++) {
        float f = part + (float)(i - REACH) / STEP, h[SINC], v[24];
        int whole = (int)floorf(f);
        between(f - (float)whole, h);
        for (int k = 0; k < 24; k++) v[k] = dot(z + EDGE + whole - (SINC / 2 - 1) + 2 * k, h, SINC);
        kind[i] = match(v, &c[i], &l[i]);
        if (l[i] < 0.5f || l[i] > 2) c[i] = 0;
        if (c[i] > c[top]) top = i;
    }
    if (c[top] >= (seen[turn] >= GONE ? HUNT : DUE)) {
        float off = (float)(top - REACH);
        if (top > 0 && top < 2 * REACH) {                          /* the peak between the instants: a parabola's */
            float a = c[top - 1], n = c[top + 1], bend = 2 * c[top] - a - n;
            if (bend > 0) off += 0.5f * (n - a) / bend;
        }
        bool first = since < 0;
        off *= first ? 1 : c[top] > 0.98f ? 0.4f : 0.2f;
        dmr_rx_stats.drift += off;
        off = part + off / STEP;
        int whole = (int)floorf(off);
        next += (uint32_t)whole;
        part = off - (float)whole;
        gain += (l[top] - gain) * (first ? 1 : 0.3f);
        b.sync = kind[top];
        direct = !DMR_SYNC_IS_BS(b.sync);
        since = seen[turn] = 0;
        dmr_rx_stats.syncs++;
    } else { b.sync = DMR_SYNC_NONE; since = since < 0 ? 1 : since + 1; seen[turn]++; }
    b.since_sync = since;
    turn ^= 1;                                                     /* (noise[] and seen[] below: this burst's, !turn) */
    dmr_rx_stats.bursts++;
    if (seen[!turn] >= GONE) { b.empty = true; out(&b); return; }

    /* The chip changes its filter with the signal's strength: both equalizers, and the one that fits better. Once one
       has won four times running, and the signal is clean, it works alone, but for every eighth burst. */
    static struct dmr_burst other;
    static int won;                                                /* > 0: the strong signal's, so many times */
    bool both = (won < 4 && won > -4) || dmr_rx_stats.error > 0.35f || !(dmr_rx_stats.bursts & 7);
    float e = 9, f = 9;
    other = b;
    if (both || won < 0) e = equalize(&b, 0);
    if (both || won > 0) f = equalize(&other, 1);
    if (both) won = f < e ? (won > 0 ? won + 1 : 1) : (won < 0 ? won - 1 : -1);
    if (f < e) { memcpy(b.bits, other.bits, sizeof b.bits); memcpy(b.soft, other.soft, sizeof b.soft); b.cach = other.cach; e = f; }
    b.error = e;
    dmr_rx_stats.error = e;
    dmr_rx_stats.gain = gain;
    out(&b);
}

static void hunt(uint32_t t) {                                     /* lin's newest is at t */
    float v[24], c, l;
    for (int k = 0; k < 24; k++) v[k] = lin[(lin_n - 1 - 2 * (23 - (uint32_t)k)) & 63];
    match(v, &c, &l);
    uint32_t start = t - 46;
    if (c >= HUNT && l > 0.5f && l < 2 && c > best) { best = c; best_at = start; gain = l; }
    if (best > 0 && (int32_t)(start - best_at) > 6) {
        next = best_at - SYNC;
        best = 0;
        since = -1;                                                /* the time to be taken from the first burst */
        part = 0;
        seen[0] = seen[1] = GONE;
        dmr_rx_stats.locked = true;
    }
}

static void value(float v) {
    uint32_t j = count++ & MASK;
    ring[j] = v;
    if (j < TAPS) ring[RING + j] = v;
    if (!dmr_rx_stats.locked) {
        lin[lin_n++ & 63] = dot(at(count - FF), dmr_linear, FF);
        if (lin_n >= 64) hunt(count - 1 - DMR_FF);
    } else lin_n = 0;
    if (dmr_rx_stats.locked && (int32_t)(count - next) > 2 * SYMS + 2 + DMR_FF + SINC) {
        burst();
        next += SLOT;
        if (since >= KEEP) { dmr_rx_stats.locked = false; dmr_rx_stats.lost++; }
    }
}

void dmr_rx_filter(struct down *d) { down_init(d, dmr_matched, DMR_MATCHED, 1.0f / DMR_ONE); }
void dmr_rx_values(const float *v, int n) { while (n--) value(*v++); }
