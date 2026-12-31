/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* DMR bursts from the BK4829's raw discriminator at 48 kHz. No OS and no hardware: also built on the PC (tools/dmr). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "dmr_l2.h"
#include "front.h"

struct dmr_burst {
    uint8_t bits[DMR_BURST_BYTES];
    int8_t soft[264];                    /* each bit: > 0 a 0, the size how sure (16 = one level) */
    uint32_t cach;                       /* the 24 bits before it */
    int sync, since_sync;                /* DMR_SYNC_*, and bursts since one was seen */
    bool first;                          /* the first since the signal was found (again) */
    bool empty;                          /* nobody sends in this timeslot: no bits */
    bool poor;                           /* more noise than signal: its voice is not to be played */
    bool doubt;                          /* a voice sync, but no speech after it that its codes would have: no call begins with it */
    float error;                         /* rms distance from the levels (1 = half the way to the next level) */
};
struct dmr_rx_stats { uint32_t bursts, syncs, lost; float gain, error, drift; bool locked; };
extern struct dmr_rx_stats dmr_rx_stats;

void dmr_rx_init(void (*burst)(const struct dmr_burst *));
void dmr_rx_filter(struct down *d);                /* the filter that comes first */
void dmr_rx_values(const float *v, int n);         /* its output, in the ADC's steps with the BK4829's 0x48 at 0xB2B4 */
