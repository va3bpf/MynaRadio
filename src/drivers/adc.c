/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
/* Timer 4's channel 4 starts each conversion, DMA1 channel 1 stores it in a ring of two blocks. The channel's pin is
   PB9 (Bluetooth power), which stays an ordinary output and so never sees the timer. */
#define ADC1(o) REG(0x40012400 + (o))
#define DMA1(o) REG(0x40020000 + (o))
#define TMR4(o) REG(0x40000800 + (o))
#define STS   0x00
#define CTRL2 0x08
#define IRQ   11
#define IRQ_EACH 18

static uint16_t ring[2][ADC_BLOCK];
static volatile uint32_t done;

static bool calibrated(void) {
    static bool ok;
    CRM_APB2EN |= 1u << 9;
    if (ok) return true;
    CRM_CFG = (CRM_CFG & ~((3u << 14) | (1u << 28))) | (2u << 14);   /* APB2 / 6: 10 MHz */
    pin_mode(PIN(GPIOA, 2), M_ANALOG);
    ADC1(0x04) = 0;
    ADC1(CTRL2) = 1;
    delay_us(20);
    for (uint32_t bit = 1u << 3; bit >= 1u << 2; bit >>= 1) {        /* reset the calibration, then run it */
        ADC1(CTRL2) |= bit;
        for (int i = 0; ADC1(CTRL2) & bit; i++) { if (i > 1000) return false; delay_us(1); }
    }
    return ok = true;
}

static bool setup(uint32_t time, uint32_t ctrl1) {
    adc_stop();
    done = 0;
    if (!calibrated()) return false;                         /* adc_block() then times out */
    CRM_APB1EN |= 1u << 2;
    ADC1(0x10) = time << 6;
    ADC1(0x2C) = 0;
    ADC1(0x34) = 2;
    ADC1(0x04) = ctrl1;
    return true;
}
static void clock(uint32_t hz) {
    uint32_t n = TIMER_HZ / hz;
    TMR4(0x28) = 0;
    TMR4(0x2C) = n - 1;
    TMR4(0x40) = n / 2;
    TMR4(0x1C) = 6u << 12;
    TMR4(0x20) = 1u << 12;
    TMR4(0x14) = 1;
    TMR4(0x00) = 1;
}

void adc_start(void) {
    if (!setup(3, 0)) return;                                /* channel 2: 28.5 + 12.5 cycles, 4.1 us */
    REG(0x40021014) |= 1;
    DMA1(0x04) = 0xF;
    DMA1(0x0C) = 2 * ADC_BLOCK;
    DMA1(0x10) = 0x4001244C;
    DMA1(0x14) = (uint32_t)ring;
    DMA1(0x08) = (2u << 12) | (1u << 10) | (1u << 8) | (1u << 7) | (1u << 5) | (1u << 2) | (1u << 1) | 1;
    ADC1(CTRL2) = 1 | (1u << 8) | (5u << 17) | (1u << 20);   /* on, DMA, started by TMR4 CH4 */
    *(volatile uint8_t *)(0xE000E400 + IRQ) = 0x60;
    REG(0xE000E100) = 1u << IRQ;
    clock(ADC_HZ);
}

/* An interrupt (wire.c) for each value, hz a second, no DMA; 13.5 + 12.5 cycles: 2.6 us. */
void adc_each(uint32_t hz) {
    if (!setup(2, 1u << 5)) return;
    (void)ADC1(0x4C);
    ADC1(CTRL2) = 1 | (5u << 17) | (1u << 20);
    REG(0xE000E280) = 1u << IRQ_EACH;
    REG(0xE000E100) = 1u << IRQ_EACH;
    clock(hz);
}

/* After adc_each(): DAC1 for two at once. In each of its periods the DAC gives *wire, to the wire; then *mic, and once
   that has settled PC12 leads it to the idle chip's microphone input, and back before the DAC changes again. So nothing of
   what is for the wire gets into the chip. All by timer 4 and DMA1 (its channels 1, 4, 5, 7), to the clock; at: when, of
   1250: the DAC to *mic, PC12 there, PC12 back, the ADC's start. */
void adc_shared(const uint32_t *mic, const uint32_t *wire, const uint16_t at[4]) {
    static const uint32_t there = 1u << 12, back = 1u << 28;
    static const uint8_t cfg[4] = {0x08, 0x44, 0x58, 0x80};
    const uint32_t from[4] = {(uint32_t)mic, (uint32_t)&there, (uint32_t)&back, (uint32_t)wire};
    TMR4(0x00) = 0;
    REG(0x40021014) |= 1;
    for (int i = 0; i < 4; i++) {
        DMA1(cfg[i]) = 0;
        DMA1(cfg[i] + 4u) = 1;
        DMA1(cfg[i] + 8u) = i == 0 || i == 3 ? 0x40007408 : GPIOC + 0x10;
        DMA1(cfg[i] + 12u) = from[i];
        DMA1(cfg[i]) = (3u << 12) | (2u << 10) | (2u << 8) | (1u << 5) | (1u << 4) | 1;
    }
    TMR4(0x34) = at[0]; TMR4(0x38) = at[1]; TMR4(0x3C) = at[2]; TMR4(0x40) = at[3];
    TMR4(0x18) = 0;
    TMR4(0x1C) = 6u << 12;
    TMR4(0x24) = 0;
    TMR4(0x0C) = 0xFu << 8;
    TMR4(0x00) = 1;
}

void adc_stop(void) {
    if (CRM_APB1EN & 1u << 2) TMR4(0x00) = 0;
    REG(0xE000E180) = 1u << IRQ | 1u << IRQ_EACH;
    if (CRM_APB1EN & 1u << 2) TMR4(0x0C) = 0;
    if (REG(0x40021014) & 1) { DMA1(0x08) = DMA1(0x44) = DMA1(0x58) = DMA1(0x80) = 0; DMA1(0x04) = 0xF; }
    CRM_APB2EN &= ~(1u << 9);                                /* not needed now; no effect on the receiver was found */
}

void DMA1_Channel1_IRQHandler(void);
void DMA1_Channel1_IRQHandler(void) {
    uint32_t s = DMA1(STS);
    DMA1(0x04) = s & 0xF;
    done += !!(s & 4) + !!(s & 2);                           /* first half full, second half full */
}

uint32_t adc_count(void) { return done; }
bool adc_wait(const volatile uint32_t *blocks, uint32_t n) {
    for (int i = 0; *blocks <= n; i++) { if (i > 100) return false; vTaskDelay(1); }
    return true;
}
bool adc_part(uint32_t n, uint16_t *to, int m) {              /* its first m */
    if (!adc_wait(&done, n)) return false;
    for (int i = 0; i < m; i++) to[i] = ring[n & 1][i];
    return done == n + 1;
}
bool adc_block(uint32_t n, uint16_t *to) {
    if (!adc_wait(&done, n)) return false;
    for (int i = 0; i < ADC_BLOCK; i++) to[i] = ring[n & 1][i];
    return done == n + 1;
}

/* PA1 through the preempted group, between two of the receiver's samples. The divider: 48.2 mV per 16 steps. */
static int battery(void) {
    const uint32_t by_hand = 7u << 12 | 1u << 15;
    pin_mode(PIN(GPIOA, 1), M_ANALOG);
    ADC1(0x10) |= 3u << 3;
    ADC1(0x38) = 1u << 15;
    if ((ADC1(CTRL2) & by_hand) != by_hand) ADC1(CTRL2) |= by_hand;      /* written unchanged it would start the other group */
    int sum = 0;
    for (int i = 0; i < 4; i++) {
        ADC1(0x00) = ~(1u << 2);
        ADC1(CTRL2) |= 1u << 21;
        for (int k = 0; !(ADC1(0x00) & 1u << 2); k++) { if (k > 100) return 0; delay_us(1); }
        sum += (int)(ADC1(0x3C) & 0xFFF);
    }
    return sum / 4 * 482 / 160;
}
/* If nobody uses the ADC (DMR) it runs for this alone, 0.15 ms. Only for the UI's task, the lowest: no other one can be
   half way through starting or stopping the ADC then, and none gets to it before this is done. */
int adc_battery(void) {
    vTaskSuspendAll();
    bool off = !(CRM_APB2EN & 1u << 9);
    int mv = 0;
    if (calibrated()) { if (off) delay_us(10); mv = battery(); }
    if (off) CRM_APB2EN &= ~(1u << 9);
    xTaskResumeAll();
    return mv;
}
