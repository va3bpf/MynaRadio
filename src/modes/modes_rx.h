/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* P25, System Fusion, NXDN, D-STAR and M17: from the discriminator at 9.6 kHz to who calls and the voice frames, and
   from those to speech. OpenDMR's demodulators and decoders (the other files here). No OS and no hardware. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { MR_P25, MR_YSF, MR_NXDN48, MR_NXDN96, MR_DSTAR, MR_M17, MR_COUNT };
struct mode_call {
    bool active, encrypted;
    bool group;                          /* P25, NXDN: to is a group */
    uint8_t rate;                        /* YSF: 0 narrow, 1 wide voice */
    int code;                            /* NAC, RAN, DG-ID or CAN; -1 not known */
    char from[12], to[12], text[24];     /* text: D-STAR's message */
    uint32_t count;                      /* calls since the start */
};
extern struct mode_call mode_call;
extern struct modes_stats { uint32_t syncs, lost, frames, bad, dropped; } modes_stats;

#define MODE_FRAME 18                    /* bytes of the longest voice frame, IMBE's */
size_t modes_rx_size(void);              /* the memory it needs */
void modes_rx_init(void *memory, int mode);
void modes_rx_values(const float *y, int n);                  /* 9.6 kHz, the echo taken out */
void modes_rx_19k2(const int16_t *x, int n);
float modes_error(void);                 /* how far the symbols are from their levels: noise 0.6, a good signal 0.2 to 0.35 */
bool modes_voice_ready(void);
bool modes_voice(int16_t out[160], uint8_t *frame);           /* the next voice frame as speech at 8 kHz; frame, if not 0: as received. False: none */
