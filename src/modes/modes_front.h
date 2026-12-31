/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the audio path between the BK4829 and the ADC took from the discriminator, put back.
   Two high-passes (296 and 92 Hz) and a low-pass (2.4 kHz) are on the way. Four-level symbols need everything down to a
   few Hz, and there 24 Hz is 59 dB down, under the noise. So the path is undone only down to 130 Hz. What is missing
   below follows from the symbols before: they are decided here, four likely rows of them side by side, each sent through
   the same high-pass, which says what the next one looks like. The decoders get a new signal, made from the symbols and
   from how far each was from what was decided. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "front.h"

#define FRONT_PHASES 8                   /* a symbol: each is tried as its middle. An eighth of a symbol beside it the neighbours are already half a step */
#define FRONT_KEEP   32                  /* symbols */
#define FRONT_LATE   12
#define FRONT_ROWS   4
#define FRONT_BACK   10                  /* symbols; up to 16 */
#define FRONT_DRIFT  .0625f
#define FRONT_TAPS   65
#define FRONT_MADE   128
#define FRONT_ONE    2048.0f                 /* miss and rest: a step */
struct front_row { float s[6], drift, cost; uint32_t past; };      /* past: two bits a symbol */
struct front_phase {
    struct front_row row[FRONT_ROWS];
    int rows;
    float s[6], error;                   /* of the row decided on */
    uint32_t n;
    int16_t v[FRONT_BACK], rest[FRONT_KEEP]; int8_t level[FRONT_KEEP];
};
struct front {
    int sps, sets, taps, two;             /* sets: 2 with 4 samples a symbol: a second matched filter half a sample later, for eight phases too */
    float level;                         /* of a symbol one step from the middle: the units of x */
    float gain;                          /* what makes a step of what comes: 1 / level, and a little more or less */
    float power, usual;                  /* of what comes, 1 is as it should be */
    float middle; uint32_t seen;
    float iir[2][2];
    float half[24]; int half_at;         /* 9.6 kHz values for the step to 19.2 */
    float match[2][FRONT_TAPS], past[2 * FRONT_TAPS]; int past_at;
    uint32_t n;                          /* 19.2 kHz values */
    float pulse[2][FRONT_TAPS], made[FRONT_MADE];
    int later;                           /* 1: only the second set, for a middle between the phases */
    bool few;                            /* only the phases around it are followed */
    int was;                             /* the phase of the last symbol */
    float high[2][5], leak, slow;            /* the 40 Hz high-pass at the symbols' rate */
    struct front_phase phase[FRONT_PHASES];
};
void modes_rx_filter(struct down *d);    /* 48 to 9.6 kHz, the low-pass undone */
void front_start(struct front *f, int mode);
int front_run(struct front *f, const float *y, int n, int16_t *x);        /* 2 n values, a symbol more or less */
float front_error(const struct front *f);
