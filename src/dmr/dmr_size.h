/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* DMR bursts from the discriminator's size alone (the BK4829's register 0x6F, 12,695 times a second): 255: none. Instead of
   dmr_rx.c, when the raw signal is to stay off the speaker's wire. */
#pragma once
#include "dmr_rx.h"
struct dmr_size_stats { uint32_t bursts, syncs, lost, turned, tried, passes, paths; float gain, error, fit; bool locked; };
extern struct dmr_size_stats dmr_size_stats;
#define DMR_SIZE_WORK 8192
void dmr_size_init(void *work, void (*burst)(const struct dmr_burst *));
bool dmr_size_middle(uint32_t more);      /* more: values not given yet. Now a burst's middle is received, 48 bits that are not voice */
void dmr_size_values(const uint8_t *v, int n);
