/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* USB and LSB in software. The chip gives I and Q, but one at a time; they are taken in turns, two values at 48 kHz each. So
   what is read is (I + Q) / 2 and, around 12 kHz, (I - Q) / 2, late and softer. Three filters bring these together: one side
   band adds up, the other cancels. No OS and no hardware. */
#pragma once
#include <stdbool.h>
#include "../dmr/front.h"
void ssb_init(bool lower);
void ssb_split(const int16_t *x, int n, float *c, float *s);  /* x: from a value on whose number is a multiple of 4, n too; what is around 12 kHz, as two, at 9.6 kHz */
void ssb_values(const float *y, const float *c, const float *s, int m, int16_t *out);      /* y: x at 9.6 kHz; the speech */
extern float ssb_gain, ssb_size;                              /* the automatic gain, and how large the sound is before it */
