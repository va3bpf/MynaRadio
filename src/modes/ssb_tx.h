/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A sideband, or AM, for a transmitter that only takes a frequency and an output level (drivers/tx.c): speech at 8 kHz in,
   both at 38.4 kHz out. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define SSB_TX_IN   160                                      /* 20 ms */
#define SSB_TX_OUT  768
#define SSB_TX_LEN  80                                       /* taps that make the sideband */
#define SSB_TX_FINE 10                                       /* taps from 8 to 38.4 kHz, for each of 24 places */
struct ssb_tx {
    float band[SSB_TX_LEN][2], fine[24][SSB_TX_FINE], z[SSB_TX_FINE + SSB_TX_IN][2], tone[128];
    int16_t past[SSB_TX_LEN + SSB_TX_IN];
    uint8_t level[256], size[SSB_TX_OUT / 32];               /* size: after a run, the largest amplitude in each 32 values, of 255 */
    float peak, sent, middle;
    int at;                                                  /* of the 24 places, counted from the oldest of z */
    bool am;
};
enum { SSB_TX_AM, SSB_TX_USB, SSB_TX_LSB };
void ssb_tx_begin(struct ssb_tx *s, int kind, float unit);    /* unit: Hz of a tone at step 0; the step n adds to one tone, -n to the other */
/* swell: what the chip's tones have of their size now, 0 to 1 */
void ssb_tx_run(struct ssb_tx *s, const int16_t *pcm, float swell, int8_t *step, uint8_t *level);
