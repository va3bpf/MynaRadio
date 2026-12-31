/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* FM voice in software, from the raw discriminator (front.h) to speech at 9.6 kHz. No OS and no hardware. */
#pragma once
#include <stdbool.h>
#include "front.h"

#define FM_RATE 9600
struct fm_rx {
    int squelch;                         /* 0 open, 1 (weak signals) to 9 */
    float noise;                         /* rms above the voice band, in ADC steps: falls as a signal rises */
    float audio;                         /* rms of the last block's speech, before the squelch */
    bool open, carrier;                  /* carrier: a signal, though perhaps not with the tone */
    int tone;                            /* only a signal with this CTCSS tone opens (ctcss.h); 0: any */
};
extern struct fm_rx fm_rx;
void fm_rx_init(bool wide);              /* wide: 5 kHz deviation, else 2.5 */
void fm_rx_filter(struct down *d);       /* the filter that comes first */
/* x: the same n samples unfiltered; y: m filtered values, at most 205. out: speech, one call behind; how much. */
int fm_rx_values(const int16_t *x, int n, const float *y, int m, int16_t *out);
