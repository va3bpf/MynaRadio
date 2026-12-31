/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* P25, System Fusion, NXDN, D-STAR and M17 the other way: from speech at 8 kHz to the levels of the symbols. OpenDMR's
   encoders and frames (the other files here). No OS and no hardware. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

struct modes_who {
    char call[10];                       /* YSF, D-STAR, M17 */
    uint32_t src, dst;                   /* P25, NXDN: numbers, a group is called */
    uint16_t code;                       /* NAC, RAN, CAN; YSF: 1 is wide voice */
};
extern struct modes_tx {
    const uint8_t *frame;                /* the last voice frame, */
    uint8_t bytes;                       /* so long */
    uint32_t frames, blocks;
} modes_tx;

#define MODES_TX_WAIT 100                /* no symbol yet: speech is missing */
#define MODES_TX_OVER 101
size_t modes_tx_size(void);
void modes_tx_begin(void *memory, int mode, const struct modes_who *who);     /* MR_*, modes_rx.h */
bool modes_tx_hungry(void);              /* takes 20 ms of speech now */
void modes_tx_speech(const int16_t *pcm);                     /* 160; 0: silence */
void modes_tx_end(void);                 /* what is begun is finished with silence, for which it stays hungry */
bool modes_tx_over(void);                /* that was the last symbol */
int modes_tx_symbol(void);               /* the next level, -3 to 3, D-STAR -1 or 1; or MODES_TX_* */

#define PULSE_SPAN 6                     /* symbols either way */
#define PULSE_STEPS 16                   /* at most, a symbol */
extern const float mode_pulse[][2 * PULSE_SPAN * 8 + 1];     /* modes_pulse.c, by MR_*; NXDN48's has its own steps */
extern const float nxdn48_pulse[2 * PULSE_SPAN * 16 + 1];
extern const float mode_hz[];            /* a level of 1 */
