/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What FM and DMR share: from 48 to 9.6 kHz through a filter, and our own speech taken out again. The DAC and the
   BK4829's output are on one wire, which goes to the amplifier and to the ADC. No OS and no hardware. */
#pragma once
#ifdef __arm__
#define FM_ONLY __attribute__((section(".bss.fm_only")))      /* startup/linker.ld: over the memory of DMR and the other digital modes; app/dsp.c clears it at each start of the receiver */
#else
#define FM_ONLY
#endif
#include <stdint.h>
#define DOWN      5
#define DOWN_TAPS 241                    /* at most */
#define DOWN_MAX  512                    /* samples at a time */

struct down { const int16_t *c; int taps, ahead; float one; int16_t x[DOWN_TAPS + DOWN_MAX]; };
void down_init(struct down *d, const int16_t *coef, int taps, float one);
int down_run(struct down *d, const int16_t *x, int n, float *y);          /* y: up to n / 5 + 1 values */

#define ECHO_TAPS   128                  /* 13 ms: the way through the idle chip has a 300 Hz high-pass */
#define ECHO_PERIOD 192                  /* 9.6 kHz values the learning noise repeats after */
struct echo { float g[ECHO_TAPS], heard, left; };                         /* rms while learning, and what was left */
/* d: a period of what the DAC played, e: of what the ADC then heard. */
void echo_learn(struct echo *k, const float d[ECHO_PERIOD], const float e[ECHO_PERIOD]);
/* Takes the echo of d out of y; past: ECHO_TAPS values of d, kept between calls. */
void echo_clean(const struct echo *k, float past[ECHO_TAPS], const float *d, float *y, int n);
