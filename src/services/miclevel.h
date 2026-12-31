/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The digital voices' microphone at an even level. No OS and no hardware. */
#pragma once
#include <stdint.h>
#define MIC_PIECE 80                                         /* 10 ms at 8 kHz */
struct miclevel { float speech, noise, gain, end, x1, x2, y1, y2; uint8_t quiet, onset; };      /* gain: wanted, 1 as it came; end: at the last piece's end */
void miclevel_begin(struct miclevel *m, float speech);       /* speech: as the last talk left it, 0: none yet */
void miclevel_run(struct miclevel *m, int16_t x[MIC_PIECE]);
