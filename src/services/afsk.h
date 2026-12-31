/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* AFSK 1200 (Bell 202) and the frames in it (AX.25, HDLC), after OpenDMR's receiver: 1200 Hz a mark, 2200 Hz a space, a tone kept is a
   1, flags, stuffed bits, a CRC. From the discriminator at 9.6 kHz to frames, and from a frame to tones. No OS and no hardware. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AFSK_MOST    332                                      /* bytes of a frame with its CRC */
#define AFSK_SLICERS 3                                        /* the space's strength times 1/2, 1, 2: transmitters and receivers tilt the tones */
struct afsk_slicer { uint32_t phase; int32_t step; uint16_t bits; uint8_t ones; bool sign, tone, inside; uint8_t frame[AFSK_MOST + 2]; };
struct afsk {
    int32_t middle, sum[4];
    int16_t late[4][8];
    uint8_t mark, space, at;
    uint16_t last; uint32_t last_at, n;
    struct afsk_slicer s[AFSK_SLICERS];
    void (*got)(const uint8_t *frame, int n);                 /* without its CRC, which was right; once, whatever slicers have it */
    uint32_t frames, bad;
};
void afsk_init(struct afsk *a, void (*got)(const uint8_t *frame, int n));
void afsk_values(struct afsk *a, const float *y, int n);      /* 11000 is 3 kHz off, more or less */

/* The way out: tones at 38.4 kHz, 32 values a bit. */
struct afsk_out { const uint8_t *frame; int n, at, flags; uint16_t crc; uint8_t bit, ones, left; bool space; uint32_t turn; };
void afsk_out_begin(struct afsk_out *o, const uint8_t *frame, int n);      /* the frame must stay; its CRC is added */
bool afsk_out_values(struct afsk_out *o, float *to);          /* a bit: 32 values, -1 to 1; false: it is over */
uint16_t afsk_crc(const uint8_t *p, int n);
