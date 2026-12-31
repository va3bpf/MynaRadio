/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* De-emphasis and high-pass; beside it the noise above the voice band for the squelch. The squelch is decided on a
   block before that block is heard, so no burst of noise ends a transmission. */
#include <math.h>
#include <string.h>
#include "ctcss.h"
#include "fm_rx.h"

#define TAPS 96
#define LOUD 45                          /* 16-bit steps per ADC step: 3 kHz deviation is about half of full scale */
struct fm_rx fm_rx = {.squelch = 3};
static int16_t low[TAPS];                /* voice: to 3.2 kHz; used while the echo is learned, too */
FM_ONLY static int16_t band[TAPS];       /* noise: 6 to 9 kHz */
FM_ONLY static int16_t last[TAPS + DOWN_MAX];
static int skip, held;
FM_ONLY static int16_t wait[DOWN_MAX / DOWN + 1];
static float emph, level, amount, hp[4];

static void design(int16_t *c, float from, float to) {       /* windowed sinc, 16384 in the middle of the band */
    float h[TAPS], sum = 0, pi = 3.14159265f, mid = from > 0 ? (from + to) / 2 : 0;
    for (int k = 0; k < TAPS; k++) {
        float t = (float)k - (TAPS - 1) / 2.0f;
        h[k] = (sinf(2 * pi * to / 48000 * t) - sinf(2 * pi * from / 48000 * t)) / t * (0.54f + 0.46f * cosf(2 * pi * t / TAPS));
        sum += h[k] * cosf(2 * pi * mid / 48000 * t);
    }
    for (int k = 0; k < TAPS; k++) c[k] = (int16_t)lrintf(h[k] / sum * 16384);
}

void fm_rx_filter(struct down *d) {
    design(low, 0, 3300);
    down_init(d, low, TAPS, 1.0f / 16384);
}

void fm_rx_init(bool wide) {
    design(band, 6000, 9000);
    memset(last, 0, sizeof last);
    memset(hp, 0, sizeof hp);
    skip = held = 0;
    emph = amount = 0;
    level = wide ? LOUD / 2.0f : LOUD;
    fm_rx.open = fm_rx.carrier = false;
    ctcss_init();
    fm_rx.noise = 0;
}

/* The analog path has cut the lows already (12 dB an octave under 385 Hz); this keeps CTCSS out for good. */
static float highpass(float v) {                             /* Butterworth, 2nd order, 250 Hz at 9.6 kHz */
    float *z = hp, y = 0.890749f * (v - 2 * z[0] + z[1]) + 1.769538f * z[2] - 0.793460f * z[3];
    z[1] = z[0]; z[0] = v; z[3] = z[2]; z[2] = y;
    return y;
}

int fm_rx_values(const int16_t *x, int n, const float *y, int m, int16_t *out) {
    FM_ONLY static int16_t now[DOWN_MAX / DOWN + 1];
    int q = 0;
    float e = 0, a = 0;
    for (int i = 0; i < m; i++) {
        emph += (y[i] - emph) * 0.178f;                      /* 6 dB an octave from 300 Hz on */
        float v = highpass(emph) * level;
        a += v * v;
        now[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    memcpy(last + TAPS, x, (size_t)n * sizeof *x);
    for (int i = skip; i < n; i += 4, q++) {
        int32_t s = 0;
        for (int k = 0; k < TAPS; k++) s += last[i + 1 + k] * band[k];
        e += (float)s * (float)s * (1.0f / 16384 / 16384);
    }
    skip += 4 * q - n;
    memmove(last, last + n, sizeof last - DOWN_MAX * sizeof *last);
    e = sqrtf(e / (float)(q ? q : 1));
    fm_rx.audio = sqrtf(a / (float)(m ? m : 1));
    fm_rx.noise = fm_rx.noise == 0 ? e : fm_rx.noise + (e - fm_rx.noise) * (e > fm_rx.noise ? 0.7f : 0.4f);
    float shut = 0.78f - 0.06f * (float)fm_rx.squelch;       /* no signal 1.1; 10 dB SINAD 0.5; strong 0.2 (tools/fmtest.py) */
    fm_rx.carrier = !fm_rx.squelch || fm_rx.noise < (fm_rx.carrier ? shut * 1.2f : shut);
    ctcss_values(y, m, fm_rx.squelch && fm_rx.carrier);
    fm_rx.open = fm_rx.carrier && (!fm_rx.squelch || !fm_rx.tone || fm_rx.tone == ctcss_tone);

    int have = held;
    for (int i = 0; i < have; i++) {                         /* the block before, faded over 4 ms as the squelch moves */
        amount += ((fm_rx.open ? 1.0f : 0.0f) - amount) * 0.1f;
        out[i] = (int16_t)((float)wait[i] * amount);
    }
    memcpy(wait, now, (size_t)m * sizeof *now);
    held = m;
    return have;
}
