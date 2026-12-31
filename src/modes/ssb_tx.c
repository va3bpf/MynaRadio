/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "ssb_tx.h"
#define PI 3.14159265f
#define RATE 38400
#define UP   .916f                                           /* the sizes of the chip's two tones, which move the frequency up and down: measured */
#define DOWN .911f

/* The chip's register 0x36, bits 5:0, with the power amplifier at 50 mW: the amplitude out, in thousandths of 0x57's. Measured at
   435 MHz with a HackRF. The phase stays within 12 degrees but for the smallest. 8 to 12 are not used, theirs turns. */
static const uint16_t out_of[64] = {7, 9, 12, 16, 23, 31, 40, 100, 0, 0, 0, 0, 0, 216, 503, 719, 139, 204, 296, 421, 579, 750, 917, 1000, 561, 641, 726, 817, 915, 0, 0, 0,
    767, 830, 894, 963, 0, 0, 0, 0, 973, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

static float window(float x) { return .42f + .5f * __builtin_cosf(PI * x) + .08f * __builtin_cosf(2 * PI * x); }      /* -1 to 1 */
static float sinc(float x) { return x > -1e-4f && x < 1e-4f ? 1 : __builtin_sinf(PI * x) / (PI * x); }

void ssb_tx_begin(struct ssb_tx *s, int kind, float unit) {
    memset(s, 0, sizeof *s);
    s->am = kind == SSB_TX_AM;
    s->middle = s->am ? 0 : kind == SSB_TX_LSB ? -1500 : 1500;
    for (int i = 0; i < SSB_TX_LEN; i++) {                   /* 300 to 2700 Hz, of one side; AM: both */
        float x = (float)i - (SSB_TX_LEN - 1) * .5f, w = window(x / (SSB_TX_LEN * .5f)) * sinc(x * (2 * 1250 / 8000.f)) * (2 * 2 * 1250 / 8000.f), a = 2 * PI * 1500 / 8000 * x;
        s->band[i][0] = w * __builtin_cosf(a);
        s->band[i][1] = s->am ? 0 : (kind == SSB_TX_LSB ? -w : w) * __builtin_sinf(a);
    }
    for (int p = 0; p < 24; p++) {
        float sum = 0;
        for (int i = 0; i < SSB_TX_FINE; i++) {              /* the value p/24 behind the middle one */
            float x = (float)(i - (SSB_TX_FINE / 2 - 1)) - (float)p / 24;
            sum += s->fine[p][i] = sinc(x) * window(x / (SSB_TX_FINE / 2 + .5f));
        }
        for (int i = 0; i < SSB_TX_FINE; i++) s->fine[p][i] /= sum;
    }
    for (int i = 0; i < 128; i++) s->tone[i] = unit * (float)((32 + i % 32) << i / 32) / 32;     /* the chip's gain: straight lines, each 32 steps twice as steep */
    for (int a = 0; a < 256; a++) {
        int best = 0, most = 10000;
        for (int l = 0; l < 64; l++) {
            int d = a * 1000 / 255 - out_of[l];
            if (d < 0) d = -d;
            if (out_of[l] && d < most) { most = d; best = l; }
        }
        s->level[a] = (uint8_t)best;
    }
}

static float angle(float y, float x) {                       /* in turns, -1/2 to 1/2, to 0.0001 */
    float ax = __builtin_fabsf(x), ay = __builtin_fabsf(y), big = ax > ay ? ax : ay, q = big > 0 ? (ax > ay ? ay : ax) / big : 0, r = q * q;
    float a = q * (.15915494f + r * (-.0529534f + r * (.0304618f + r * (-.0166588f + r * .0050061f))));
    if (ay > ax) a = .25f - a;
    if (x < 0) a = .5f - a;
    return y < 0 ? -a : a;
}
static int nearest(const float *hz, float f) {               /* the step below or above, whichever is closer */
    int n = 0;
    for (int b = 64; b; b >>= 1) if (hz[n + b] <= f) n += b;
    return n < 127 && hz[n + 1] - f < f - hz[n] ? n + 1 : n;
}

#define QUIETEST 1500.0f                                     /* a peak below this is not lifted to full power: no noise between the words */
void ssb_tx_run(struct ssb_tx *s, const int16_t *pcm, float swell, int8_t *step, uint8_t *level) {
    memmove(s->past, s->past + SSB_TX_IN, SSB_TX_LEN * sizeof *s->past);
    memcpy(s->past + SSB_TX_LEN, pcm, SSB_TX_IN * sizeof *pcm);
    memmove(s->z, s->z + SSB_TX_IN, SSB_TX_FINE * sizeof *s->z);
    for (int i = 0; i < SSB_TX_IN; i++) {
        float re = 0, im = 0;
        const int16_t *x = s->past + i + 1;
        for (int k = 0; k < SSB_TX_LEN; k++) { float v = x[SSB_TX_LEN - 1 - k]; re += v * s->band[k][0]; im += v * s->band[k][1]; }
        float a = __builtin_sqrtf(re * re + im * im);
        s->peak += (a - s->peak) * (a > s->peak ? .2f : .0004f);     /* up in less than a ms, down in 0.3 s */
        float g = .8f / (s->peak > QUIETEST ? s->peak : QUIETEST);
        float *z = s->z[SSB_TX_FINE + i];
        z[0] = re * g; z[1] = im * g;
        if (s->am) { z[0] = .5f + .5f * z[0]; if (z[0] < .02f) z[0] = .02f; z[1] = 0; }
    }
    const float turn = 1.0f / RATE, back = RATE;
    for (int i = 0; i < SSB_TX_OUT; i++) {
        const float *c = s->fine[s->at % 24];
        const float (*z)[2] = (const float (*)[2])s->z + s->at / 24 + 1;
        float re = 0, im = 0;
        for (int k = 0; k < SSB_TX_FINE; k++) { re += z[k][0] * c[k]; im += z[k][1] * c[k]; }
        s->at += 5;
        float a = __builtin_sqrtf(re * re + im * im) * 255;
        int whole = a > 255 ? 255 : (int)(a + .5f);
        level[i] = s->level[whole];
        if (!(i % 32) || s->size[i / 32] < whole) s->size[i / 32] = (uint8_t)whole;
        /* the frequency that brings the phase to where it should be, not more than 3 kHz off the middle */
        float e = (a > .3f ? angle(im, re) : s->sent + s->middle * turn) - s->sent;
        e -= __builtin_floorf(e + .5f);
        float f = e * back, lo = s->middle - 3000, hi = s->middle + 3000;
        f = (f < lo ? lo : f > hi ? hi : f) / swell;
        const float unit = s->tone[0];
        bool up = f > unit * (UP - DOWN);
        int n = nearest(s->tone, up ? (f + unit * DOWN) * (1 / UP) : (unit * UP - f) * (1 / DOWN));
        s->sent += (up ? s->tone[n] * UP - unit * DOWN : unit * UP - s->tone[n] * DOWN) * swell * turn;
        s->sent -= __builtin_floorf(s->sent + .5f);
        step[i] = (int8_t)(up ? n : -n);
    }
    s->at -= 24 * SSB_TX_IN;
}
