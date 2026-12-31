/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A program from the cable into the RAM, in place of everything there, and into it: src/flasher. It says 06 when it is
   ready for the bytes and 15 before the reset if they were not right. */
#include "hw.h"

#define U4(o) REG(0x40004C00 + (o))
extern uint32_t _estack;

__attribute__((used)) static void take(uint32_t n, uint32_t crc) {      /* its stack is at the RAM's end; no statics from here on */
    uint8_t *to = (uint8_t *)0x20000000;
    uint32_t c = ~0u;
    U4(0x0C) = 1u << 13 | 1u << 3 | 1u << 2;                 /* no interrupts, */
    U4(0x14) = 0;                                            /* no DMA */
    (void)U4(0); (void)U4(4);
    U4(4) = 0x06;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t t = REG(0xE0001004);
        while (!(U4(0) & 1u << 5)) if (REG(0xE0001004) - t > 480000000u) goto bad;      /* 2 s */
        uint8_t b = (uint8_t)U4(4);
        to[i] = b;
        c ^= b;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & -(c & 1));
    }
    if (~c == crc) {
        wdt_feed();
        __asm volatile("dsb\n isb\n msr msp, %0\n bx %1" :: "r"(((uint32_t *)to)[0]), "r"(((uint32_t *)to)[1]));
    }
bad:
    while (!(U4(0) & 1u << 7)) {}
    U4(4) = 0x15;
    while (!(U4(0) & 1u << 6)) {}
    sys_reset();
}

_Noreturn void ram_run(uint32_t n, uint32_t crc) {
    __asm volatile("cpsid i");
    board_early();                                           /* every transmitter and amplifier off, all interrupts off */
    pin_mode(PIN(GPIOC, 10), M_AF);                          /* ... and the cable's wire with them */
    for (int i = 0; i < 7; i++) REG(0x40020008 + 20 * i) = REG(0x40020408 + 20 * i) = 0;      /* no DMA writes into it */
    REG(0x400204A4) = REG(0x400204A0) = 0;                   /* DMA2's channels to whom they belong after a reset: the program expects that */
    register uint32_t r0 __asm("r0") = n, r1 __asm("r1") = crc;
    __asm volatile("movs r2, #0\n msr control, r2\n isb\n msr msp, %2\n isb\n b take" :: "r"(r0), "r"(r1), "r"(&_estack) : "r2");
    __builtin_unreachable();
}
