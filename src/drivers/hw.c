/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"

uint32_t SystemCoreClock = 8000000;

void pin_mode(pin_t p, enum pin_mode m) {
    uint32_t n = p & 15, a = PIN_PORT(p) + (n < 8 ? 0 : 4), sh = (n & 7) * 4, pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    REG(a) = (REG(a) & ~(0xFu << sh)) | ((uint32_t)m << sh);
    __asm volatile("msr primask, %0" :: "r"(pm));
    if (m == M_PULLUP) pin_hi(p);
}

#define WDT_CMD REG(0x40003000)
void wdt_feed(void) { WDT_CMD = 0xAAAA; }

/* The watchdog runs from the first instructions on: whatever hangs later, the radio resets by itself within ~9 s and
   passes through the bootloader, which listens for the flashing tool on every start. */
static inline __attribute__((always_inline)) void wdt_start(void) {
    WDT_CMD = 0x5555;
    REG(0x40003004) = 4;           /* LICK / 64 */
    REG(0x40003008) = 0xFFF;       /* 4.4-8.7 s */
    WDT_CMD = 0xAAAA;
    WDT_CMD = 0xCCCC;
}

void board_early(void) {
    REG(0xE000E010) = 0;                                     /* the bootloader's SysTick and interrupts off */
    for (int i = 0; i < 3; i++) { REG(0xE000E180 + 4 * i) = ~0u; REG(0xE000E280 + 4 * i) = ~0u; }
    REG(0xE000ED0C) = 0x05FA0000;                            /* priority grouping 0 */
    CRM_APB2EN |= 1 | (0x1F << 2);                           /* IOMUX, GPIOA-E */
    CRM_APB1RST |= 1u << 29;                                 /* DAC held in reset: PA drive can't rise */
    /* Every RF path select, the PA drive, the amplifiers and the audio switches low. Nothing raises them. */
    const pin_t low[] = {
        PIN(GPIOB, 0), PIN(GPIOB, 1), PIN(GPIOE, 12), PIN(GPIOE, 7), PIN(GPIOE, 13), PIN(GPIOE, 14), PIN(GPIOA, 5),
        PIN(GPIOB, 8), PIN(GPIOE, 4), PIN(GPIOC, 4), PIN(GPIOA, 7), PIN(GPIOC, 5), PIN(GPIOE, 9), PIN(GPIOC, 12),
        PIN(GPIOC, 9), PIN(GPIOE, 1), PIN(GPIOA, 3), PIN(GPIOB, 2), P_BK_SCK,
    };
    for (unsigned i = 0; i < sizeof low / sizeof *low; i++) pin_out(low[i], false);
    pin_out(P_BK_CS0, true);
    pin_out(P_BK_CS1, true);
    pin_out(P_FLASH_CS, true);
    pin_out(P_POWER_HOLD, true);
    pin_out(PIN(GPIOC, 10), true);
    wdt_start();
}

static bool wait_bit(volatile uint32_t *r, uint32_t mask, uint32_t want) {
    for (uint32_t n = 0; n < 0x100000; n++) if ((*r & mask) == want) return true;
    return false;
}

/* 8 MHz crystal x 30 = 240 MHz, both APBs a quarter of it, so that they and the timers run as with stock's 120 MHz. If the crystal or PLL fails we stay on the 8 MHz
   internal clock: slow, but the cable still answers. */
static void clock_init(void) {
    CRM_CTRL |= 1;
    wait_bit(&CRM_CTRL, 2, 2);
    CRM_CFG &= ~3u;
    wait_bit(&CRM_CFG, 0xC, 0);
    CRM_CFG &= ~((0xFu << 4) | (7u << 8) | (7u << 11));
    CRM_CTRL &= ~(1u << 24);
    CRM_CTRL |= 1u << 16;
    if (!wait_bit(&CRM_CTRL, 1u << 17, 1u << 17)) return;
    CRM_CFG |= (5u << 8) | (5u << 11);
    CRM_CFG = (CRM_CFG & 0x1FC0FFFF) | 0xA0350000;
    CRM_CTRL |= 1u << 24;
    if (!wait_bit(&CRM_CTRL, 1u << 25, 1u << 25)) { CRM_CFG &= ~((7u << 8) | (7u << 11)); return; }
    CRM_MISC2 |= 3u << 4;
    CRM_CFG = (CRM_CFG & ~3u) | 2;
    if (wait_bit(&CRM_CFG, 0xC, 8)) SystemCoreClock = CPU_MHZ * 1000000;
    CRM_MISC2 &= ~(3u << 4);
}

void board_init(void) {
    clock_init();
    REG(0xE000EDFC) |= 1u << 24;                             /* DWT cycle counter */
    REG(0xE0001000) |= 1;
    IOMUX_REMAP = (IOMUX_REMAP & ~(7u << 24)) | (2u << 24);  /* JTAG off (PB3, PB4, PA15), SWD kept */
    pin_out(PIN(GPIOA, 15), true);
    pin_out(P_LED_RED, false);
    pin_out(P_LED_GREEN, false);
    pin_out(P_BACKLIGHT, false);
    pin_out(P_KEYLIGHT, false);
    pin_out(PIN(GPIOA, 6), false);                           /* SI4732 in reset */
    pin_out(P_GPS_OFF, true);                                /* GPS off */
    pin_out(P_BT_POWER, false);
    pin_mode(P_POWER_SW, M_PULLUP);
    pin_mode(PIN(GPIOC, 15), M_PULLUP);
    pin_mode(PIN(GPIOA, 4), M_ANALOG);
    pin_mode(P_BK_SDA, M_PULLUP);
}

void delay_us(uint32_t us) {
    uint32_t t = REG(0xE0001004), n = us * (SystemCoreClock / 1000000);
    while (REG(0xE0001004) - t < n) {}
}

void sys_reset(void) {
    __asm volatile("cpsid i\n dsb");
    REG(0xE000ED0C) = 0x05FA0004;
    __asm volatile("dsb");
    for (;;) {}
}

void power_off(void) {
    __asm volatile("cpsid i");
    pin_out(P_BACKLIGHT, false);                             /* taken from its timer */
    pin_out(P_KEYLIGHT, false);
    pin_lo(P_POWER_HOLD);
    for (int i = 0; i < 500; i++) delay_us(1000);
    sys_reset();                                             /* still powered: the switch came back on */
}
