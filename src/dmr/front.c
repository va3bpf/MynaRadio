/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include <string.h>
#include "front.h"
#ifdef __ARM_FEATURE_DSP
#include <arm_acle.h>
#endif

void down_init(struct down *d, const int16_t *coef, int taps, float one) {
    memset(d, 0, sizeof *d);
    d->c = coef; d->taps = taps; d->one = one;
}

static int32_t fir(const int16_t *x, const int16_t *c, int n) {
    int32_t s = 0;
#ifdef __ARM_FEATURE_DSP
    for (; n >= 4; n -= 4, x += 4, c += 4) {
        int32_t a, b, p, q;
        memcpy(&a, x, 4); memcpy(&p, c, 4); memcpy(&b, x + 2, 4); memcpy(&q, c + 2, 4);
        s = __smlad(a, p, s); s = __smlad(b, q, s);
    }
#endif
    while (n--) s += *x++ * *c++;
    return s;
}

int down_run(struct down *d, const int16_t *x, int n, float *y) {
    int m = 0;
    memcpy(d->x + d->taps, x, (size_t)n * sizeof *x);
    for (; d->ahead < n; d->ahead += DOWN) y[m++] = (float)fir(d->x + 1 + d->ahead, d->c, d->taps) * d->one;
    d->ahead -= n;
    memmove(d->x, d->x + n, (size_t)d->taps * sizeof *x);
    return m;
}

/* Least squares: the noise repeats, so its covariance is a Toeplitz matrix and Levinson's recursion solves it. */
void echo_learn(struct echo *k, const float d[ECHO_PERIOD], const float e[ECHO_PERIOD]) {
    double r[ECHO_TAPS], p, a[ECHO_TAPS] = {1}, g[ECHO_TAPS] = {0}, err;
    float dm = 0, em = 0, heard = 0, left = 0;
    for (int i = 0; i < ECHO_PERIOD; i++) { dm += d[i] / ECHO_PERIOD; em += e[i] / ECHO_PERIOD; }
    for (int j = 0; j < ECHO_TAPS; j++) {
        r[j] = 0;
        for (int i = 0; i < ECHO_PERIOD; i++) r[j] += (double)((d[i] - dm) * (d[(i + j) % ECHO_PERIOD] - dm));
    }
    r[0] *= 1 + 1e-5;                                        /* where the noise has nothing, g stays small */
    err = r[0];
    for (int m = 0; m < ECHO_TAPS && err > 0; m++) {
        if (m) {
            double s = 0;
            for (int i = 0; i < m; i++) s += a[i] * r[m - i];
            double c = -s / err;
            a[m] = 0;
            for (int i = 0; i <= m / 2; i++) { double u = a[i], v = a[m - i]; a[i] = u + c * v; a[m - i] = v + c * u; }
            err *= 1 - c * c;
        }
        p = 0;
        for (int i = 0; i < ECHO_PERIOD; i++) p += (double)((e[i] - em) * (d[(i + ECHO_PERIOD - m) % ECHO_PERIOD] - dm));
        for (int i = 0; i < m; i++) p -= g[i] * r[m - i];
        p /= err;
        for (int i = 0; i <= m; i++) g[i] += p * a[m - i];
    }
    for (int j = 0; j < ECHO_TAPS; j++) k->g[j] = (float)g[j];
    for (int i = 0; i < ECHO_PERIOD; i++) {
        float v = e[i] - em;
        heard += v * v;
        for (int j = 0; j < ECHO_TAPS; j++) v -= k->g[j] * (d[(i + ECHO_PERIOD - j) % ECHO_PERIOD] - dm);
        left += v * v;
    }
    k->heard = sqrtf(heard / ECHO_PERIOD);
    k->left = sqrtf(left / ECHO_PERIOD);
}

void echo_clean(const struct echo *k, float past[ECHO_TAPS], const float *d, float *y, int n) {
    static float z[ECHO_TAPS + DOWN_MAX / DOWN + 1];
    memcpy(z, past, ECHO_TAPS * sizeof *z);
    memcpy(z + ECHO_TAPS, d, (size_t)n * sizeof *z);
    for (int i = 0; i < n; i++) {
        const float *x = z + ECHO_TAPS + i, *g = k->g;
        float s = 0;
        for (int j = 0; j < ECHO_TAPS; j += 4, g += 4, x -= 4) s += g[0] * x[0] + g[1] * x[-1] + g[2] * x[-2] + g[3] * x[-3];
        y[i] -= s;
    }
    memcpy(past, z + n, ECHO_TAPS * sizeof *z);
}
