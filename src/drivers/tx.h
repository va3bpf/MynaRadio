/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define TX_STEPS 8                    /* a symbol: 38,400 a second */
#define TX_RING  4096                 /* 107 ms */
#define TX_LATE  104                  /* so many steps, 2.7 ms, the chip takes from a gain to the carrier's frequency; its output's level follows at once */
#define TX_FULL  (TX_RING - TX_LATE - 1)                      /* those gone are looked at once more */
#define TX_MOST  180000               /* ms, whatever is asked */
#define TX_RAMP  32                   /* steps, 0.83 ms: the power amplifier's way up and down, inside what is sent */
#define TX_DRIVE_MAX (66 * 16)        /* of 4095. The factory's Low, 1 W, is 96 * 16 at 435 MHz on this radio, 118 * 16 at 145: nothing here reaches it */
#define TX_OFF   (-128)               /* a step without a carrier */
extern struct tx {
    int chip;                         /* -1: off */
    uint8_t level;
    uint16_t drive;                   /* the power amplifier's, 0: it stays off */
    bool fm;
    uint8_t mic;                      /* FM: its sensitivity, 0x7D bits 5:0, 0.5 dB each */
    uint16_t tone;                    /* FM, for tests: 1 kHz on the microphone's wire, this high of 2047; 0 the microphone */
    volatile uint32_t alive;          /* FM: steps the power stays without exciter_fm_alive() */
    int ramp;                         /* 0 to TX_RAMP */
    bool on;
    volatile uint32_t gone, put, starved, longest;
    const uint8_t *volatile levels;   /* a sideband: 0x36 for each step, TX_RING of them; set before the clock is on */
    const uint8_t *sizes;             /* and for each 32 steps the power amplifier's part, of 255 */
    uint32_t until, timeouts, keyed;  /* keyed: the CPU's clock then */
    float unit;                       /* Hz either way at gain 0, which the other tone cancels */
} tx;
#define TX_SWELL .079f               /* s: after keying the tones come up as 1 - exp(-t / this) */
bool exciter_on(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive);          /* false: something is not locked, or the chip did not take it */
bool exciter_fm(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive, bool wide, uint32_t dhz);
void exciter_fm_alive(bool on);       /* at least every 50 ms, or the power goes; false: it goes down now */
extern volatile uint32_t bk_turns_slips;                     /* times it had to be put back in step */
void bk_turns_with(int chip);         /* after wire_start(): I and Q in turns, two values each; -1 ends it */
void bk_turns_pause(bool on);
void exciter_off(void);
void exciter_power(uint16_t drive);   /* another drive from the next burst on, if there is one at all */
bool exciter_band(uint32_t hz);      /* one that may be sent on: 144-148, 430-450 MHz */
uint16_t exciter_drive(uint32_t hz, uint32_t mw);             /* an estimate from the factory's calibration; 0: none for this */
void exciter_check(void);             /* often: ends it when its time is over */
void exciter_clock(bool on);
void exciter_turn(int tone, uint16_t word, uint32_t us);
void exciter_hold(int8_t v);          /* one step, held; not with the clock on */
int8_t exciter_step(float hz);        /* the step nearest to hz off the channel */
int exciter_put(const int8_t *g, int n);                      /* how many there was room for */
/* bk4829.c */
extern volatile bool bk_taken;
bool bk_exciter(int chip, uint32_t hz, uint8_t level);
bool bk_fm_tx(int chip, uint32_t hz, bool wide, uint32_t dhz, uint8_t level);
void bk_exciter_off(int chip);
