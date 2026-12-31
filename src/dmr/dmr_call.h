/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* DMR bursts to calls: which timeslot, who, and the voice frames, their Golay codes decoded with soft decisions. */
#pragma once
#include "dmr_rx.h"

struct dmr_slot {
    bool call;                           /* voice going on */
    uint8_t cc, cc_seen;                 /* the colour code; the last EMB's: it takes two that agree */
    dmr_lc_t lc;                         /* dst 0: not known yet */
    int8_t at;                           /* the last burst's place in the superframe, 0-5 (A-F) */
    uint8_t missed;                      /* voice bursts since the last with a sync or a good EMB */
    uint32_t calls, frames, bad, fixed;  /* voice frames; given up; bits corrected in the others */
    uint32_t headers, terminators, lcs, emb_ok, emb_bad;
    int8_t emb_n, emb[128];              /* the embedded LC's bursts so far, soft */
    int16_t emb_sum[128];                /* ... and of the superframes before, fading */
    uint8_t emb_lc[9];                   /* the last one decoded */
};
extern struct dmr_slot dmr_slot[2];
extern bool dmr_direct;                  /* no repeater: which timeslot is which cannot be told */

/* A voice frame as received, its 72 soft bits. dmr_frame() makes of it what ambe_dec_frame() takes; later will do, as
   it is the costly part. false: more errors than believable, left as received. */
typedef void (*dmr_voice_fn)(int slot, const int8_t soft[72]);
bool dmr_frame(int slot, const int8_t soft[72], uint8_t frame[DMR_AMBE_BYTES]);
int dmr_frame_cost(const int8_t soft[72], int *sure);
void dmr_call_init(dmr_voice_fn voice);
void dmr_call_burst(const struct dmr_burst *b);
