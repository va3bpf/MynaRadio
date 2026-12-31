/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Which CTCSS tone is under the voice, from the discriminator at 9.6 kHz. No OS and no hardware. */
#pragma once
#include <stdbool.h>
#define CTCSS_TONES 50
extern const unsigned short ctcss_hz[CTCSS_TONES + 1];       /* tenths; [0] 0: none */
extern volatile int ctcss_tone;                              /* 1 to CTCSS_TONES; 0: none. Known 0.4 to 0.8 s after it starts */
extern float ctcss_ratio, ctcss_dev;                         /* the last look: the strongest against the others, and its deviation */
void ctcss_init(void);
/* From the first value of the ADC's first block on. signal: not just noise. */
void ctcss_values(const float *y, int n, bool signal);
