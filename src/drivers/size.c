/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The BK4829's register 0x6F, low byte: how far the discriminator is from its middle, 40 log10, half a dB a step, no
   sign. The chip renews it every 1024 periods of its 26 MHz; read here at every second renewal, 12,695 times a second,
   by timer 3 and DMA1 alone: at each of a read's 68 ticks channel 3 sets the pins, channel 2 the data pin's direction, channel 6 stores what they were at the
   tick's end. An interrupt every four reads picks out the bits. Nothing but reads of that register goes out: the first
   bit on the bus, always 1, says so. */
#include "hw.h"
#define TMR3(o) REG(0x40000400 + (o))
#define DMA1(o) REG(0x40020000 + (o))
#define IRQ    16                                            /* DMA1 channel 6 */
#define TICKS  68
#define TICK   139                                           /* timer clocks */
#define AT     4                                             /* reads an interrupt */
#define PART   (AT * (uint32_t)(((uint64_t)2048 * 120 * 65536) / 26) - AT * TICKS * TICK * 65536u)     /* clocks still missing then, / 65536 */
#define FIRST  44                                            /* in pins, which are one tick behind: the low byte's first bit; three ticks each, valid at the end of the third */

uint8_t size_ring[SIZE_RING];
volatile uint32_t size_count, size_late;
int32_t size_trim;                                           /* clocks / 65536 more an interrupt: the two crystals are not alike */
static uint32_t set[TICKS], way[TICKS], part;
static uint16_t pins[2 * AT * TICKS];
static volatile uint32_t stamp;                              /* when the last values were in */
__attribute__((section(".data.working"))) static uint8_t working;     /* the chip + 1. Not with the rest: that memory is other modes' too (startup/linker.ld), and every register access asks this */

static void table(uint32_t cs) {
    const uint32_t sck = PIN_BIT(P_BK_SCK), sda = PIN_BIT(P_BK_SDA), a = 0x80 | 0x6F;
    for (int i = 0; i < TICKS; i++) set[i] = 0;              /* 0: the pins stay */
    set[0] = cs << 16 | sck << 16 | sda;
    for (int i = 0; i < 8; i++) { set[1 + 2 * i] = sck << 16 | (a >> (7 - i) & 1 ? sda : sda << 16); set[2 + 2 * i] = sck; }
    for (int i = 0; i < 16; i++) { set[17 + 3 * i] = sck << 16; set[18 + 3 * i] = sck; }
    set[65] = cs;
    set[66] = sck << 16;
    /* The data pin ours for the address, then a pull-up: the chip's own ones rise too slowly without. */
    uint32_t at = (P_BK_SDA & 7) * 4, now = REG(GPIOE + 4) & ~(0xFu << at);
    for (int i = 0; i < TICKS; i++) way[i] = now | (uint32_t)(i < 17 ? M_OUT : M_PULLUP) << at;
}

/* again: go on in the same steps of time; what is missing until then comes as SIZE_NONE. */
static void run(bool again) {
    pin_t cs = working == 2 ? P_BK_CS1 : P_BK_CS0;
    pin_hi(P_BK_SDA);
    table(PIN_BIT(cs));
    REG(0x40021014) |= 1;
    CRM_APB1EN |= 1u << 1;
    TMR3(0x00) = 0;
    TMR3(0x0C) = 0;
    DMA1(0x1C) = DMA1(0x30) = DMA1(0x6C) = 0;
    DMA1(0x04) = 0xFFu << 4 | 0xFu << 20;
    DMA1(0x20) = TICKS;
    DMA1(0x24) = GPIOE + 0x04;
    DMA1(0x28) = (uint32_t)way;
    DMA1(0x1C) = 3u << 12 | 2u << 10 | 2u << 8 | 1u << 7 | 1u << 5 | 1u << 4 | 1;
    DMA1(0x34) = TICKS;
    DMA1(0x38) = GPIOE + 0x10;
    DMA1(0x3C) = (uint32_t)set;
    DMA1(0x30) = 3u << 12 | 2u << 10 | 2u << 8 | 1u << 7 | 1u << 5 | 1u << 4 | 1;
    DMA1(0x70) = 2 * AT * TICKS;
    DMA1(0x74) = GPIOE + 0x08;
    DMA1(0x78) = (uint32_t)pins;
    DMA1(0x6C) = 3u << 12 | 1u << 10 | 2u << 8 | 1u << 7 | 1u << 5 | 1u << 2 | 1u << 1 | 1;
    TMR3(0x28) = 0;
    TMR3(0x2C) = TICK - 1;
    TMR3(0x18) = 0;
    TMR3(0x34) = TICK - 20;
    TMR3(0x3C) = 20;
    TMR3(0x14) = 1;                                          /* the counter to 0, before any request is allowed */
    TMR3(0x10) = 0;
    part = 0;
    *(volatile uint8_t *)(0xE000E400 + IRQ) = 0x30;
    REG(0xE000E280) = 1u << IRQ;
    REG(0xE000E100) = 1u << IRQ;
    TMR3(0x24) = TICK - 1;                                   /* the next clock is the first tick's: channel 3 leads */
    TMR3(0x0C) = 1u << 8 | 1u << 9 | 1u << 11;
    uint32_t pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm));  /* 0.1 ms: an interrupt before the start would make all later values late */
    if (!again) stamp = REG(0xE0001004);
    else {
        uint32_t n = (uint32_t)((uint64_t)(REG(0xE0001004) - stamp + 400 * CPU_MHZ / 120) * 26 / (2048 * CPU_MHZ)) + 1, at = stamp + (uint32_t)((uint64_t)n * 2048 * CPU_MHZ / 26), c = size_count;
        for (uint32_t i = 0; i < n; i++) size_ring[c++ % SIZE_RING] = SIZE_NONE;
        size_count = c;
        stamp = at;
        while ((int32_t)(REG(0xE0001004) - at) < 0) {}
    }
    TMR3(0x00) = 1u << 7 | 1;
    __asm volatile("msr primask, %0" :: "r"(pm));
}
static void halt(void) {
    REG(0xE000E180) = 1u << IRQ;                             /* first: it waits for the timer, for ever if that stands still */
    __asm volatile("dsb\n isb");
    TMR3(0x00) = 0;
    TMR3(0x0C) = 0;
    DMA1(0x1C) = DMA1(0x30) = DMA1(0x6C) = 0;
    pin_hi(P_BK_CS0); pin_hi(P_BK_CS1);
    pin_lo(P_BK_SCK);
    pin_mode(P_BK_SDA, M_PULLUP);
}

void size_start(int chip) { size_stop(); size_count = size_late = 0; working = (uint8_t)(chip + 1); run(false); }
void size_stop(void) { if (working) halt(); working = 0; }
/* The bus for something else, and back: some reads are lost (SIZE_NONE), about 6 for reading a register. */
void size_pause(bool on) { if (!working) return; if (on) halt(); else run(true); }

void DMA1_Channel6_IRQHandler(void);
void DMA1_Channel6_IRQHandler(void) {
    uint32_t s = DMA1(0) >> 20, t = REG(0xE0001004);
    DMA1(0x04) = (s & 0xF) << 20;
    if (!(s & 6)) return;
    stamp = t;
    if ((s & 6) == 6) size_late++;
    const uint16_t *p = pins + (s & 2 ? AT * TICKS : 0) + FIRST;
    uint32_t n = size_count;
    for (int r = 0; r < AT; r++, p += TICKS) {
        uint32_t v = 0;
        for (int i = 0; i < 8; i++) v = v << 1 | (p[3 * i] >> 11 & 1);
        size_ring[n++ % SIZE_RING] = (uint8_t)v;
    }
    size_count = n;
    part += PART + (uint32_t)size_trim;                      /* now and then a tick a clock longer, so that it stays with the chip */
    uint32_t more = part >> 16, pm;
    part &= 0xFFFF;
    if (!more || !(TMR3(0x00) & 1)) return;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    TMR3(0x10) = ~1u;
    while (!(TMR3(0x10) & 1)) {}                             /* right after an overflow: */
    TMR3(0x2C) = TICK - 1 + more;                            /* for the tick after this one, */
    TMR3(0x10) = ~1u;
    while (!(TMR3(0x10) & 1)) {}
    TMR3(0x2C) = TICK - 1;                                   /* and only that */
    __asm volatile("msr primask, %0" :: "r"(pm));
}
