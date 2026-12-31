/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Down to 1.2 kHz, then every 0.4 s the power at each of the 50 tones (Goertzel, Hann window). A tone is there if it
   stands out of those near it: further off neither the noise nor the BK4829 (12 dB an octave under 385 Hz) is even. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ctcss.h"
#include "front.h"
#define STEP 8
#define LOOK 480
#define CUT  3850                                            /* the BK4829's high-pass, tenths of a Hz, 2nd order */
#define LEAST 170                                            /* Hz of deviation, measured with 500; tones have 350 to 700, mains hum up to 100 */
#define OUT  15.0f                                           /* times their mean power */

const unsigned short ctcss_hz[CTCSS_TONES + 1] = {0,
    670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000, 1035, 1072, 1109, 1148, 1188, 1230, 1273, 1318, 1365, 1413, 1462, 1514,
    1567, 1598, 1622, 1655, 1679, 1713, 1738, 1773, 1799, 1835, 1862, 1899, 1928, 1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541};
volatile int ctcss_tone;
float ctcss_ratio, ctcss_dev;
FM_ONLY static float turn[CTCSS_TONES], a[CTCSS_TONES], b[CTCSS_TONES];
static uint32_t sum[3], past[3];                             /* may run over: the differences come out right */
static int at, look, missed;

/* Our own work on the blocks of 512 samples ripples the supply: 93.75 Hz and twice that, as strong as a tone that the
   BK4829 has cut, and always in the same phase to the blocks. So it is learned over 5 s and taken out; a real 94.8 Hz
   turns against it and stays. Kept from one signal to the next. */
#define TURN 64                                              /* 5 of them in 64 values */
static float hum[4];
FM_ONLY static float wave[TURN + TURN / 4];
static int place, learned;
static float quiet(float v, bool signal) {
    int i = 5 * place % TURN, j = 10 * place % TURN;
    place = (place + 1) % TURN;
    float r[4] = {wave[i], wave[i + TURN / 4], wave[j], wave[j + TURN / 4]};
    for (int k = 0; k < 4; k++) v -= hum[k] * r[k];
    if (signal) {
        if (learned < 5 * 1200) learned++;
        for (int k = 0; k < 4; k++) hum[k] += v * r[k] * 2 / (float)(learned + 100);
    }
    return v;
}

void ctcss_init(void) {
    for (int t = 0; t < CTCSS_TONES; t++) turn[t] = 2 * cosf(6.2831853f * (float)ctcss_hz[t + 1] / 12000);
    memset(a, 0, sizeof a); memset(b, 0, sizeof b); memset(sum, 0, sizeof sum); memset(past, 0, sizeof past);
    for (int i = 0; i < TURN + TURN / 4; i++) wave[i] = sinf(6.2831853f * (float)i / TURN);
    at = look = missed = place = 0;
    ctcss_tone = 0;
    ctcss_ratio = 0;
}

static void decide(void) {
    float p[CTCSS_TONES];
    int best = 0;
    for (int t = 0; t < CTCSS_TONES; t++) { p[t] = a[t] * a[t] + b[t] * b[t] - turn[t] * a[t] * b[t]; a[t] = b[t] = 0; }
    ctcss_ratio = 0;
    for (int t = 0; t < CTCSS_TONES; t++) {
        float near = 0;
        int n = 0;
        for (int o = 0; o < CTCSS_TONES; o++) {
            int d = abs((int)ctcss_hz[t + 1] - (int)ctcss_hz[o + 1]);
            if (d > 60 && d < 400) { near += p[o]; n++; }    /* the window is 5 Hz wide to each side */
        }
        float r = near > 0 ? p[t] * (float)n / near : 0;
        if (r > ctcss_ratio && p[t] > p[best] * 0.05f) { ctcss_ratio = r; best = t; }
    }
    for (int t = best - 2, end = best + 2; t <= end; t++) if (t >= 0 && t < CTCSS_TONES && p[t] > p[best]) best = t;
    float f = (float)ctcss_hz[best + 1] / CUT, cut = f * f / (1 + f * f);
    ctcss_dev = sqrtf(p[best]) / (LOOK / 4 * 8192.0f) * 4.7f / cut;
    if (ctcss_ratio > OUT && ctcss_dev > LEAST) { ctcss_tone = best + 1; missed = 0; }
    else if (++missed > 1) ctcss_tone = 0;
}

void ctcss_values(const float *y, int n, bool signal) {
    for (int i = 0; i < n; i++) {
        sum[0] += (uint32_t)(int32_t)(y[i] * 16); sum[1] += sum[0]; sum[2] += sum[1];  /* three means of 8, one after another */
        if (++at < STEP) continue;
        at = 0;
        uint32_t c = sum[2];
        for (int k = 0; k < 3; k++) { uint32_t d = c - past[k]; past[k] = c; c = d; }
        float v = quiet((float)(int32_t)c, signal) * (0.5f - 0.5f * cosf(6.2831853f * (float)look / LOOK));
        for (int t = 0; t < CTCSS_TONES; t++) { float w = v + turn[t] * a[t] - b[t]; b[t] = a[t]; a[t] = w; }
        if (++look == LOOK) { look = 0; decide(); }
    }
}
