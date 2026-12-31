/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include <math.h>
#include "ssb_rx.h"
#include "ssb_coef.h"
#include "../dmr/fm_rx.h"
#define MOST (DOWN_MAX / DOWN + 1)
FM_ONLY static struct down dc, ds;
FM_ONLY static float past[3][SSB_TAPS + MOST];
FM_ONLY static float coef[3][SSB_TAPS];                      /* here from the slow flash */
static float peak;
float ssb_gain, ssb_size;

void ssb_init(bool lower) {
    fm_rx_filter(&dc);
    ds = dc;
    memset(past, 0, sizeof past);
    memcpy(coef, lower ? ssb_lower : ssb_upper, sizeof coef);
    peak = 1000; ssb_gain = ssb_size = 0;
}

void ssb_split(const int16_t *x, int n, float *c, float *s) {
    FM_ONLY static int16_t t[DOWN_MAX];
    for (int k = 0; k < 2; k++) {                            /* times 1, 0, -1, 0, then times 0, 1, 0, -1 */
        memset(t, 0, sizeof t);
        for (int i = k; i < n; i += 4) { t[i] = x[i]; t[i + 2] = (int16_t)-x[i + 2]; }
        down_run(k ? &ds : &dc, t, n, k ? s : c);
    }
}

#define LOUD 9000.0f
#define MOST_GAIN 60.0f
void ssb_values(const float *y, const float *c, const float *s, int m, int16_t *out) {
    const float *in[3] = {y, c, s};
    for (int b = 0; b < 3; b++) memcpy(past[b] + SSB_TAPS, in[b], (size_t)m * sizeof(float));
    float sum = 0;
    for (int i = 0; i < m; i++) {
        float v = 0;
        for (int b = 0; b < 3; b++) { const float *p = past[b] + i + SSB_TAPS, *q = coef[b]; for (int k = 0; k < SSB_TAPS; k++) v += *p-- * *q++; }
        float a = fabsf(v);
        sum += v * v;
        peak += (a - peak) * (a > peak ? .05f : .00015f);    /* up in 2 ms, down in 0.7 s */
        ssb_gain = LOUD / (peak + LOUD / MOST_GAIN);
        v *= ssb_gain;
        out[i] = (int16_t)(v > 32000 ? 32000 : v < -32000 ? -32000 : v);
    }
    ssb_size = sqrtf(sum / (float)(m ? m : 1));
    for (int b = 0; b < 3; b++) memmove(past[b], past[b] + m, SSB_TAPS * sizeof(float));
}
