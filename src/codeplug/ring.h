/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Where the radio was left: small and often written, so apart from the codeplug. Each time goes to the next place of a
   ring; the last whole one counts. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define RING_BASE    0x050000u
#define RING_SECTORS 8
#define RING_MOST    240u
int ring_load(void *to, unsigned room);                       /* its size; -1: there is none. Before ring_save() */
bool ring_save(const void *data, unsigned n);
