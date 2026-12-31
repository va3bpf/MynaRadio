/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct si_state { uint32_t khz; uint16_t antenna; uint8_t rssi, snr; bool there, end, valid, stereo; };      /* there: tuned; end: a seek went all round; antenna: its capacitor's step; dBuV, dB */
enum { SI_FM, SI_AM, SI_LSB, SI_USB };
bool si_on(int kind, bool americas);                          /* the first tuning after it only after SI_WARM; false: no chip answers. The sidebands: then its patch, all of it, 8 bytes a row, and si_patched() */
bool si_patch(const uint8_t *rows, int n);
bool si_patched(void);                                        /* does it run */
void si_side(int kind);                                       /* from one sideband to the other; with the next tuning */
void si_beat(int hz);                                         /* sidebands: so much above what it is tuned to, up to 16 kHz */
#define SI_WARM 500                                           /* ms: its crystal */
void si_off(void);
bool si_tune(uint32_t khz);
bool si_seek(bool up, uint32_t from, uint32_t to, uint32_t step);
void si_stop(void);
bool si_look(struct si_state *s);
bool si_rds(uint16_t b[4], uint8_t *errors);
/* After si_on() all are at their defaults. width: AM 0 6, 1 4, 2 3, 3 2, 4 1, 5 1.8, 6 2.5 kHz; FM 0 by itself, 1 110, 2 84, 3 60, 4 40 kHz.
   The sidebands 0 1.2, 1 2.2, 2 3, 3 4, 4 0.5, 5 1 kHz.
   gain: -1 by itself, else the steps taken away. soft: quieter while there is no station */
void si_ways(int width, int gain, bool soft);
void si_volume(int v);                                        /* 0 to 63 */
bool si_ask(const uint8_t *c, int n, uint8_t *answer, int m); /* the console's */
