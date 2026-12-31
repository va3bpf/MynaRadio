/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include <string.h>
#include "modes_front.h"
#include "modes_rx.h"

#define PI 3.14159265f
#define LOW    130.0f                    /* Hz: the path is undone down to here. The less, the more noise comes with it */
#define ADC_LOW 10.0f                    /* Hz: the ADC's own middle is taken out down to here, a first-order high-pass */
#define GAIN   .002f                     /* a symbol: 100 to 500 symbols */
#define SCALE  8.0f                      /* units for an ADC step, which is upside down ... */
#define PER_HZ 2.9f                      /* ... which make so many a Hz */

void modes_rx_filter(struct down *d) {
    enum { TAPS = 129 };
    static int16_t c[TAPS];
    if (!c[TAPS / 2]) for (int k = 0; k < TAPS; k++) {       /* a low-pass at 4.3 kHz, and with it 1 + s / 2368 Hz */
        float h[2], cut = 2 * PI * 4300 / 48000;
        for (int i = 0; i < 2; i++) {
            float t = (float)(k - TAPS / 2) + (i ? .01f : -.01f);
            h[i] = sinf(cut * t) / (PI * t) * (.54f + .46f * cosf(2 * PI * t / TAPS));
        }
        c[k] = (int16_t)lrintf(16384 * ((h[0] + h[1]) / 2 + (h[1] - h[0]) / .02f * 48000 / (2 * PI * 2367.6f)));
    }
    down_init(d, c, TAPS, 1.0f / 16384);
}

/* s^2 + f / q s + f^2 over s^2 + g / .707 s + g^2, at the rate fs; f 0: a high-pass at g. */
static void section(float *o, float f, float q, float g, float fs) {
    float k = 2 * fs, a = 2 * PI * f, b = 2 * PI * g;
    float n0 = k * k + (f > 0 ? a / q * k : 0) + a * a, n1 = 2 * (a * a - k * k), n2 = k * k - (f > 0 ? a / q * k : 0) + a * a;
    float d0 = k * k + b / .707f * k + b * b, d1 = 2 * (b * b - k * k), d2 = k * k - b / .707f * k + b * b;
    o[0] = n0 / d0; o[1] = n1 / d0; o[2] = n2 / d0; o[3] = d1 / d0; o[4] = d2 / d0;
}
static float undo[2][5];

/* The filter in front of the decisions, the other half of the transmitter's pulse: at the symbols' middles none of the
   neighbours is left. And the transmitter's pulse itself. Of the second set the middle is half a sample later. */
static void shapes(struct front *f, int mode, int set) {
    float rate = 19200.0f / (float)f->sps, a = mode == MR_M17 ? .5f : .2f, *to[2] = {f->match[set], f->pulse[set]}, sum = 0;
    for (int k = 0; k < f->taps; k++) {
        float t = (float)(k - f->taps / 2) - .5f * (float)set, w = .54f + .46f * cosf(2 * PI * t / (float)(f->taps - 1)), h = 0, o = 0;
        for (int i = 0; i < 200; i++) {                      /* from their spectra */
            float hz = ((float)i + .5f) * 24, lo = rate / 2 * (1 - a), hi = rate / 2 * (1 + a), g, u, c = cosf(2 * PI * hz / 19200 * t);
            float sinc = sinf(PI * hz / rate) / (PI * hz / rate), edge = hz < lo ? 0 : hz < hi ? (hz - lo) / (hi - lo) : 1;
            if (mode == MR_DSTAR) { g = hz < 3000 ? 1 : 0; u = expf(-.34657f * hz * hz / (rate * rate / 4)) * sinc; }
            else if (mode == MR_P25) { g = (hz < 2400 ? 1 : hz < 2900 ? .5f + .5f * cosf(PI * (hz - 2400) / 500) : 0) * sinc; u = edge < 1 ? (.5f + .5f * cosf(PI * edge)) / sinc : 0; }
            else g = u = cosf(PI / 2 * edge);
            h += g * c; o += u * c;
        }
        sum += to[0][k] = h * w;
        to[1][k] = o * w * 24 * 2 / rate;                    /* a symbol of 1 makes 1 */
    }
    for (int k = 0; k < f->taps; k++) to[0][k] /= sum;
}

void front_start(struct front *f, int mode) {
    static const uint16_t outer[MR_COUNT] = {1800, 2700, 1050, 2400, 1200, 2400};
    memset(f, 0, sizeof *f);
    f->sps = mode == MR_NXDN48 ? 8 : 4;
    f->two = mode == MR_DSTAR;
    f->level = outer[mode] * PER_HZ / (f->two ? 1 : 3);
    section(undo[0], 295.99f, .361f, LOW, 9600);
    section(undo[1], 91.92f, .476f, LOW, 9600);
    section(f->high[0], 0, 1, LOW, 19200.0f / (float)f->sps);
    memcpy(f->high[1], f->high[0], sizeof f->high[0]);
    f->leak = 2 * PI * 2 * (float)f->sps / 19200;
    f->slow = 2 * PI * ADC_LOW * (float)f->sps / 19200;
    for (int p = 0; p < FRONT_PHASES; p++) { f->phase[p].error = 1; f->phase[p].rows = 1; }
    static const float usual[MR_COUNT] = {4.3f, 4.5f, 4.2f, 4.4f, .65f, 4.4f};      /* the mean square, in steps, of all values */
    f->gain = 1 / f->level; f->power = 1; f->usual = 1 / usual[mode];
    f->taps = mode == MR_NXDN48 ? 65 : mode == MR_M17 ? 33 : mode == MR_DSTAR ? 21 : 41;
    f->sets = f->sps == 4 ? 2 : 1;
    for (int i = 0; i < 2; i++) shapes(f, mode, i);
}

static inline float decide(float d, int two) {
    if (two) return d > 0 ? 1 : -1;
    return d > 2 ? 3 : d > 0 ? 1 : d > -2 ? -1 : -3;
}
static inline float within16(float e) { return e > 15.9f ? 15.9f : e < -15.9f ? -15.9f : e; }
static inline float within(float e) { return e > 2 ? 2 : e < -2 ? -2 : e; }

/* What the high-passes leave of the symbol l after the ones before it, and their state after it. */
static inline float passed(const struct front *f, float *s, float l) {
    const float *g = f->high[0], *h = f->high[1];
    float mean = s[4], in = l - s[5], a = g[0] * in + s[0], b = h[0] * a + s[2];
    s[5] += f->slow * in;
    s[4] += f->leak * (l - s[4]);
    s[0] = g[1] * in - g[3] * a + s[1]; s[1] = g[2] * in - g[4] * a;
    s[2] = h[1] * a - h[3] * b + s[3]; s[3] = h[2] * a - h[4] * b;
    return b + mean;
}

/* A symbol taken at phase p: v in steps. Each of the few likeliest rows of symbols so far goes on with the two nearest
   levels; the likeliest of those stay. What was decided FRONT_BACK symbols ago in the best row counts. */
static void symbol(struct front *f, int p, float v) {
    struct front_phase *q = &f->phase[p];
    const float *g = f->high[0], *h = f->high[1], all = g[0] * h[0], one = 1 / all;
    struct { float cost, level, miss; int from; } next[2 * FRONT_ROWS];
    int n = 0;
    for (int k = 0; k < q->rows; k++) {
        const struct front_row *r = &q->row[k];
        const float *s = r->s;
        float zero = (h[0] * s[0] + s[2] + s[4]) - s[5] * all + r->drift;       /* what comes if the symbol is 0 */
        float d = (v - zero) * one, l = decide(d, f->two), o = f->two ? -l : d > l ? l + 2 : l - 2;
        for (int c = 0; c < 2; c++, l = o) {
            if (l > 3 || l < -3) break;
            float e = within(v - zero - l * all), cost = r->cost + e * e;
            int at = n < FRONT_ROWS ? n++ : FRONT_ROWS;
            while (at > 0 && next[at - 1].cost > cost) { if (at < FRONT_ROWS) next[at] = next[at - 1]; at--; }
            if (at < FRONT_ROWS) { next[at].cost = cost; next[at].level = l; next[at].miss = e; next[at].from = k; }
        }
    }
    struct front_row old[FRONT_ROWS];
    for (int k = 0; k < q->rows; k++) old[k] = q->row[k];
    float first = next[0].cost;
    uint32_t back = 0;
    q->rows = 0;
    for (int k = 0; k < n; k++) {
        struct front_row *r = &q->row[q->rows];
        *r = old[next[k].from];
        uint32_t then = r->past >> 2 * (FRONT_BACK - 1) & 3;
        if (k == 0) back = then; else if (then != back) continue;
        r->past = r->past << 2 | (uint32_t)((int)next[k].level + 3) >> 1;
        r->cost = next[k].cost - first;
        r->drift += next[k].miss * FRONT_DRIFT;
        passed(f, r->s, next[k].level);
        q->rows++;
    }
    float e = next[0].miss;
    q->error += (e * e - q->error) / 32;
    int16_t *w = &q->v[q->n % FRONT_BACK], keep = (int16_t)(within16(v) * FRONT_ONE);
    v = (float)*w / FRONT_ONE;
    *w = keep;
    q->n++;
    float l = (float)back * 2 - 3, m = passed(f, q->s, l);
    q->level[q->n % FRONT_KEEP] = (int8_t)l;
    q->rest[q->n % FRONT_KEEP] = (int16_t)(within16(v - m) * FRONT_ONE);         /* the noise and the drift */
}

static int best(const struct front *f) {
    int b = f->few ? f->was : 0;
    for (int p = f->few ? b - 1 : 1; p < (f->few ? f->was + 2 : f->sps * f->sets); p++) if (f->phase[p].error < f->phase[b].error) b = p;
    return b;
}
float front_error(const struct front *f) { return sqrtf(f->phase[best(f)].error); }

/* The signal as sent, made again from the symbols: what was decided and how far it was from it, less the drift. One symbol
   more; the samples that are complete. */
static void add(struct front *f, int b, uint32_t at, int32_t from) {
    static const float hann[13] = {1, .9855f, .9427f, .8743f, .7840f, .6773f, .5603f, .4397f, .3227f, .2160f, .1257f, .0573f, .0145f};
    const struct front_phase *q = &f->phase[b];
    float rest = 0, all = 0;
    at -= FRONT_LATE;
    for (int j = -FRONT_LATE; j <= FRONT_LATE; j++) { float w = hann[j < 0 ? -j : j]; rest += w * q->rest[(at + (uint32_t)j) % FRONT_KEEP]; all += w; }
    float v = ((float)q->level[at % FRONT_KEEP] * FRONT_ONE + q->rest[at % FRONT_KEEP] - rest / all) * f->level / FRONT_ONE;
    const float *g = f->pulse[b % f->sets + f->later];
    from += b / f->sets;
    for (int j = 0; j < f->taps; j++) f->made[(f->n + (uint32_t)(from + j)) % FRONT_MADE] += v * g[j];
}
static int again(struct front *f, int16_t *x) {
    int b = best(f), all = f->sps * f->sets, was = f->was;
    uint32_t at = f->phase[b].n;
    if (f->phase[was].error < f->phase[b].error * 1.1f) b = was;
    if (b - was > all / 2) add(f, b, at - 1, 0);              /* over the end of a symbol to the one before: that is still missing */
    if (was - b <= all / 2) add(f, b, at, f->sps);            /* the other way round: it was there already */
    f->was = b;
    /* Once the symbols are clear only the middle in use and the two beside it are followed. At the end of a symbol all are:
       the next one is in another symbol. */
    bool few = b > 0 && b < all - 1 && f->phase[b].error < (f->few ? .3f : .16f);
    if (few && f->few && b != was) {                         /* new in the group: like the one beside it */
        int next = b > was ? b + 1 : b - 1;
        f->phase[next] = f->phase[b];
        f->phase[next].error *= 1.3f;
    }
    if (!few && f->few) for (int i = 0; i < all; i++) if (i < b - 1 || i > b + 1) {
        struct front_phase *q = &f->phase[i];
        memset(q->row, 0, sizeof q->row); memset(q->s, 0, sizeof q->s);
        q->rows = 1; q->error = 1;
    }
    f->few = few;
    /* A transmitter with 10 % more deviation, or this chip's gain. Until the symbols are clear, from the power; then from them. */
    float now = f->gain * f->level;
    if (f->phase[b].error < .16f) {
        float l = f->phase[b].level[at % FRONT_KEEP], e = f->phase[b].rest[at % FRONT_KEEP] / FRONT_ONE;
        now -= now * e * l * GAIN;
    } else if (f->phase[b].error > .25f) {
        float ratio = f->power < 1.7f ? 1 / sqrtf(f->power) : 1;     /* more is noise */
        now += (ratio * 1.04f - now) * .02f;
    }
    f->gain = (now > 1.25f ? 1.25f : now < .8f ? .8f : now) / f->level;
    if (f->sets == 1 && at % 64 == 0 && b > 0 && b < all - 1) {                      /* NXDN48: is the middle halfway between two phases: all half a sample later, or back */
        float e = f->phase[b].error, below = f->phase[b - 1].error - e, above = f->phase[b + 1].error - e;
        if (e < .4f && below > 0 && above > 0 && (below > 3 * above || above > 3 * below)) f->later ^= 1;
    }
    for (int j = 0; j < f->sps; j++) {
        float *o = &f->made[(f->n + (uint32_t)j) % FRONT_MADE];
        x[j] = (int16_t)(*o > 32000 ? 32000 : *o < -32000 ? -32000 : *o);
        *o = 0;
    }
    return f->sps;
}

int front_run(struct front *f, const float *y, int n, int16_t *x) {
    /* a low-pass at 4.8 kHz for the doubled rate, its taps for the second of each two values; the first's are the same backwards */
    static const float odd[12] = {-.00092f, .00587f, -.01840f, .04489f, -.10168f, .28767f, .89620f, -.15993f, .06744f, -.02930f, .01088f, -.00273f};
    int m = 0;
    for (int i = 0; i < n; i++) {
        f->seen++;
        f->middle += (y[i] - f->middle) * (f->seen < 9600 / (2 * PI * ADC_LOW) ? 1 / (float)f->seen : 2 * PI * ADC_LOW / 9600);
        float v = (y[i] - f->middle) * -SCALE;
        for (int k = 0; k < 2; k++) {
            float *z = f->iir[k], o = undo[k][0] * v + z[0];
            z[0] = undo[k][1] * v - undo[k][3] * o + z[1];
            z[1] = undo[k][2] * v - undo[k][4] * o;
            v = o;
        }
        f->half[f->half_at] = f->half[f->half_at + 12] = v;
        if (++f->half_at == 12) f->half_at = 0;
        const float *h = f->half + f->half_at;
        for (int k = 0; k < 2; k++) {
            float u = 0;
            for (int j = 0; j < 12; j++) u += h[j] * odd[k ? j : 11 - j];
            f->past[f->past_at] = f->past[f->past_at + f->taps] = u;
            if (++f->past_at == f->taps) f->past_at = 0;
            const float *w = f->past + f->past_at;
            int p = (int)(f->n % (uint32_t)f->sps);
            for (int c = 0; c < f->sets; c++) {
                int away = p * f->sets + c - f->was;
                if (f->few && (away > 1 || away < -1)) { f->phase[p * f->sets + c].n++; continue; }
                const float *g = f->match[c + f->later];
                float s = 0;
                for (int j = 0; j < f->taps; j++) s += w[j] * g[j];
                if (c == 0) { float w = s / f->level; w *= w * f->usual; f->power += f->few ? 0 : ((w > 4 ? 4 : w) - f->power) * .0005f; }     /* 100 ms */
                symbol(f, p * f->sets + c, s * f->gain);
            }
            f->n++;
            if (p == f->sps - 1) m += again(f, x + m);
        }
    }
    return m;
}
