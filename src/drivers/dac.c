/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Speech out: 8 or 9.6 kHz samples from a queue, raised to 48 kHz by a filter in the DMA's interrupt, on DAC1 (PA4).
   DAC channel 2 is the transmitter's power drive (PA5), tx.c's: it is never enabled here.
   ADC and DAC run from the same clock, so what comes in from the receiver never overruns or starves the queue. */
#include "hw.h"
#define DMA2(o) REG(0x40020400 + (o))
#define TMR6(o) REG(0x40001000 + (o))
#define DAC(o)  REG(0x40007400 + (o))
#define IRQ     58
#define UP      6                                            /* at most */
#define HALF    (DAC_RING / 2)                               /* 10 ms */
#define QUEUE   1280
#define TAPS    8                                            /* a phase */

uint16_t dac_ring[DAC_RING];
#define ring dac_ring
static volatile uint8_t refill;                              /* halves wire.c is through with */
static bool looping;                                         /* the ring goes round as it is */
static int up = UP;
static int16_t queue[QUEUE], hist[HALF / 5 + TAPS];
static volatile uint32_t in, gone;
static int16_t coef[UP][TAPS];
static uint32_t hold, more, waited;                          /* samples to gather before the sound starts, and halves to wait then */
static volatile bool playing;
static uint8_t silent;                                       /* halves since it ran dry */
volatile uint32_t dac_starved, dac_least;                   /* least: that were still queued when more came */

/* 48-tap low-pass at 3.4 kHz (Hann-windowed sinc), its phases side by side; made here, no table to keep right. */
static float sine(float x) {                                 /* -pi..pi, good to 0.1 % */
    float y = 1.27323954f * x - 0.405284735f * x * (x < 0 ? -x : x);
    return 0.225f * (y * (y < 0 ? -y : y) - y) + y;
}
static float wrapped(float turns) { turns -= (float)(int)turns; if (turns > 0.5f) turns -= 1; return sine(6.2831853f * turns); }
static void design(void) {
    for (int p = 0; p < up; p++) {
        float sum = 0, h[TAPS];
        for (int k = 0; k < TAPS; k++) {
            float t = (float)(k * up + p) - (float)(up * TAPS - 1) / 2.0f, a = t < 0 ? -t : t;
            float w = 0.5f + 0.5f * wrapped(0.25f + a / (float)(up * TAPS));
            h[k] = wrapped(a * 3700 / 48000) / a * w;
            sum += h[k];
        }
        for (int k = 0; k < TAPS; k++) coef[p][k] = (int16_t)(h[k] / sum * 16384);
    }
}

static volatile uint32_t beep_wait, beep_left, beep_all;               /* 48 kHz samples */
void dac_beep(uint32_t wait_ms, uint32_t ms) { beep_left = 0; beep_wait = wait_ms * 48; beep_all = ms * 48; beep_left = ms * 48; }
static void beep(uint16_t *to) {
    for (int i = 0; i < HALF && beep_left; i++) {
        if (beep_wait) { beep_wait--; continue; }
        uint32_t n = beep_left--, end = n < beep_all - n ? n : beep_all - n;
        float size = end < 240 ? (float)end : 240;           /* it fades in and out: no click */
        to[i] = (uint16_t)(to[i] + (int32_t)(size * wrapped((float)(n % 48) / 48)));
    }
}

static void fill(uint16_t *to) {
    uint16_t *const start = to;
    uint32_t n = in - gone;
    const int half = HALF / up;
    /* After a gap in the middle of something it goes on at once: gathering again would only make the gap longer. */
    if (!playing && silent < 15) { silent++; if (n >= 160) playing = true; }
    else if (!playing && n >= hold && n && waited++ >= more) { playing = true; waited = 0; }
    for (int i = 0; i < TAPS; i++) hist[i] = hist[half + i];
    for (int i = 0; i < half; i++) {
        if (playing && gone == in) { playing = false; dac_starved++; silent = 0; }
        hist[TAPS + i] = playing ? queue[gone++ % QUEUE] : 0;
    }
    for (int i = 0; i < half; i++)
        for (int p = 0; p < up; p++) {
            int32_t s = 0;
            for (int k = 0; k < TAPS; k++) s += hist[TAPS + i - k] * coef[p][k];
            s >>= 18;                                        /* 16 bits to 12 */
            s = s < -2048 ? -2048 : s > 2047 ? 2047 : s;
            *to++ = (uint16_t)(s + 2048);
        }
    if (beep_left) beep(start);
}

void DMA2_Channel3_IRQHandler(void);
void DMA2_Channel3_IRQHandler(void) {
    uint32_t s = DMA2(0);
    DMA2(4) = s & (0xF << 8);
    if (s & 1u << 10) fill(ring);
    if (s & 1u << 9) fill(ring + HALF);
    uint8_t r = __atomic_exchange_n(&refill, 0, __ATOMIC_RELAXED);
    if (r && !looping) { if (r & 1) fill(ring); if (r & 2) fill(ring + HALF); }
}
void dac_refill(uint32_t half) { __atomic_or_fetch(&refill, 1u << half, __ATOMIC_RELAXED); REG(0xE000E204) = 1u << (IRQ - 32); }

static void enable(void) {
    *(volatile uint8_t *)(0xE000E400 + IRQ) = 0x80;
    REG(0xE000E104) = 1u << (IRQ - 32);
}

/* The queue and the ring only; wire.c does the playing. */
void dac_queue(uint32_t rate, uint32_t gather, uint32_t halves) {
    dac_stop();
    up = 48000 / (int)rate;
    design();
    in = gone = 0;
    dac_least = QUEUE;
    refill = 0;
    looping = false;
    playing = false; silent = 255;
    hold = gather; more = halves; waited = 0;
    for (unsigned i = 0; i < sizeof hist / sizeof *hist; i++) hist[i] = 0;
    fill(ring); fill(ring + HALF);
    enable();
}

void dac_start(uint32_t rate, uint32_t gather, uint32_t halves) {
    dac_queue(rate, gather, halves);
    pin_mode(PIN(GPIOA, 4), M_ANALOG);
    REG(0x40021014) |= 2;                                    /* DMA2 */
    CRM_APB1EN |= 1u << 4 | 1u << 29;                        /* TMR6, DAC */
    CRM_APB1RST &= ~(1u << 29);
    DMA2(0x04) = 0xF << 8;
    DMA2(0x34) = 2 * HALF;
    DMA2(0x38) = 0x40007408;                                 /* DAC1, 12 bits right aligned */
    DMA2(0x3C) = (uint32_t)ring;
    DMA2(0x30) = (2u << 12) | (1u << 10) | (1u << 8) | (1u << 7) | (1u << 5) | (1u << 4) | (1u << 2) | (1u << 1) | 1;
    DAC(0x08) = 2048;
    DAC(0x00) = 1u << 12 | 1u << 2 | 1;                      /* channel 1: DMA, started by TMR6, its buffer on; channel 2 off */
    TMR6(0x28) = 0;
    TMR6(0x2C) = TIMER_HZ / 48000 - 1;
    TMR6(0x04) = 2u << 4;                                    /* its overflow is the trigger */
    TMR6(0x14) = 1;
    TMR6(0x00) = 1;
}

void dac_stop(void) {
    REG(0xE000E184) = 1u << (IRQ - 32);
    if (CRM_APB1EN & 1u << 4) TMR6(0x00) = 0;
    if (REG(0x40021014) & 2) DMA2(0x30) = 0;
    CRM_APB1RST |= 1u << 29;
}

void dac_tone(uint32_t hz, uint32_t size) {
    dac_start(8000, 1, 0);
    REG(0xE000E184) = 1u << (IRQ - 32);
    looping = true;                      /* the ring goes round as it is */
    for (uint32_t i = 0; i < 2 * HALF; i++) ring[i] = (uint16_t)(2048 + (int32_t)((float)(size > 2000 ? 2000 : size) * wrapped((float)(i * (hz / 50) % (2 * HALF)) / (2 * HALF))));
}

/* The same noise again and again (20 ms), to learn the way from the DAC to the ADC. */
static void noise(uint32_t seed, int32_t size) {
    REG(0xE000E184) = 1u << (IRQ - 32);
    looping = true;
    int32_t a = 0, b = 0;
    for (uint32_t i = 0; i < 4 * HALF; i++) {                /* round twice: the filter's start is gone from the second */
        seed = seed * 1664525 + 1013904223;
        a += (((int32_t)(seed >> 16) % size - size / 2) * 4 - a) / 3;
        b += (a - b) / 3;
        ring[i % (2 * HALF)] = (uint16_t)(2048 + (b < -2000 ? -2000 : b > 2000 ? 2000 : b));
    }
}
void dac_noise(uint32_t seed, int32_t size) { dac_start(8000, 1, 0); noise(seed, size); }
void dac_queue_noise(uint32_t seed, int32_t size) { dac_queue(8000, 1, 0); noise(seed, size); }

void dac_put(const int16_t *x, int n) {
    if (playing && in - gone < dac_least) dac_least = in - gone;
    while (n-- && in - gone < QUEUE) { queue[in % QUEUE] = *x++; __asm volatile("dmb"); in++; }
}
uint32_t dac_queued(void) { return in - gone; }
uint32_t dac_gone(void) { return gone; }                     /* since dac_queue() */

/* DAC1's switch (PC12: to the wire, to the microphone line) there and back hz times a second, by timer 7 and DMA2
   channel 4 alone. 0: off, to the wire. */
#define TMR7(o) REG(0x40001400 + (o))
void dac_chop(uint32_t hz) {
    static const uint32_t turns[2] = {1u << 12, 1u << 28};
    CRM_APB1EN |= 1u << 5;
    REG(0x40021014) |= 2;
    TMR7(0x00) = 0;
    DMA2(0x44) = 0;
    pin_lo(PIN(GPIOC, 12));
    if (!hz) return;
    DMA2(0x48) = 2;
    DMA2(0x4C) = GPIOC + 0x10;
    DMA2(0x50) = (uint32_t)turns;
    DMA2(0x44) = (3u << 12) | (2u << 10) | (2u << 8) | (1u << 7) | (1u << 5) | (1u << 4) | 1;
    TMR7(0x28) = 0;
    TMR7(0x2C) = TIMER_HZ / (2 * hz) - 1;
    TMR7(0x0C) = 1u << 8;
    TMR7(0x14) = 1;
    TMR7(0x00) = 1;
}

/* PB8 and PE4: the amplifier and its supply. PE1 low: the radio's own speaker. */
void speaker_cut(bool cut) { pin_wr(PIN(GPIOE, 1), cut); }   /* at once, the amplifier stays as it is */
void speaker(bool on) { pin_wr(PIN(GPIOB, 8), on); pin_wr(PIN(GPIOE, 4), on); }
