/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The lights behind the screen (PC6, TMR8 channel 1) and the keys (PB3, TMR2 channel 2), dimmed by pulse width. */
#include "hw.h"

#define TMR2(o) REG(0x40000000 + (o))
#define TMR8(o) REG(0x40013400 + (o))
#define SCREEN_HZ 31300u                                     /* not heard, and its harmonics stay off the channel steps */
#define KEYS_HZ   2000u                                      /* few edges: they reach the receiver */

static uint32_t screen_period, keys_period;

static void start(void) {
    CRM_APB2EN |= 1u << 13;
    CRM_APB1EN |= 1;
    IOMUX_REMAP = (IOMUX_REMAP & ~(7u << 24 | 3u << 8)) | 2u << 24 | 1u << 8;      /* TMR2's channel 2 to PB3; JTAG stays off */
    screen_period = TIMER_HZ / SCREEN_HZ;
    keys_period = TIMER_HZ / KEYS_HZ;
    TMR8(0x28) = 0;               TMR2(0x28) = 0;
    TMR8(0x2C) = screen_period - 1; TMR2(0x2C) = keys_period - 1;
    TMR8(0x34) = 0;               TMR2(0x38) = 0;
    TMR8(0x18) = 0x68;            TMR2(0x18) = 0x6800;       /* high while the counter is below the compare value, which changes between periods */
    TMR8(0x20) = 1;               TMR2(0x20) = 1u << 4;
    TMR8(0x14) = 1;               TMR2(0x14) = 1;
    TMR8(0x44) = 1u << 15;                                   /* an advanced timer's outputs on */
    TMR8(0x00) = 0x81;            TMR2(0x00) = 0x81;
    pin_mode(P_BACKLIGHT, M_AF);
    pin_mode(P_KEYLIGHT, M_AF);
}

void light_set(uint32_t screen, uint32_t keys) {             /* thousandths; 0 and 1000 have no edges */
    if (!screen_period) start();
    TMR8(0x34) = screen_period * (screen > 1000 ? 1000 : screen) / 1000;
    TMR2(0x38) = keys_period * (keys > 1000 ? 1000 : keys) / 1000;
}
