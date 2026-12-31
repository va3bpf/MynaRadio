/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* 4FSK out of a BK4829, and the power amplifier behind it, this file's alone: its drive is DAC channel 2 (PA5) for every
   band, its path PB1 for 144-148 MHz, which chip 0 sends, and PE7 for 430-450 MHz, chip 1; no other band has power. Without a drive all of them are held low, and
   exciter_on() refuses if one is not so; what gets out then is what the chip's output leaks, enough for a receiver beside it.
   The drive is only ever set in the timer's interrupt, from the steps still to come: when they run out, it is 0.
   The microphone's line is shared with DAC1 and has a high-pass, so the symbols are not sent there. They are made in the
   chip: its two tone generators are stopped, one at the top and one at the bottom of its wave, and are constants then; their
   gains, both in register 0x70, move the carrier up and down. A timer's interrupt writes them, TX_STEPS times a symbol. */
#include <string.h>
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "tx.h"
#define TMR7(o) REG(0x40001400 + (o))
#define IRQ 55
#define P_DAC_MIC PIN(GPIOC, 12)                             /* DAC1 on the microphone's wire */
#define P_PA     PIN(GPIOA, 5)
#define P_VHF_TX PIN(GPIOB, 1)
#define P_UHF_TX PIN(GPIOE, 7)
#define P_HF_TX  PIN(GPIOE, 14)

#define DAC(o) REG(0x40007400 + (o))
#define DRIVE DAC(0x14)                                      /* channel 2, 12 bits */

static uint16_t ramp[TX_RAMP + 1];
struct tx tx = {.chip = -1, .unit = 731, .mic = 0x24};
TX_ONLY static int8_t steps[TX_RING];
static uint32_t up_cs, down_cs;
#define SSB_LATE 100                                         /* the frequency's way through the chip, in steps: measured, the other sideband is least */
static volatile bool turning;
volatile uint32_t bk_turns_slips;
#define DRIVE_FROM 44

/* A write as fast as the chip takes it: 0.1 us a half period, 5 us in all. */
static inline void half(void) { __asm volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop"); }
static inline void quick_at(uint32_t w, uint32_t at) {
    const uint32_t sck = PIN_BIT(P_BK_SCK), sda = PIN_BIT(P_BK_SDA);
    volatile uint32_t *set = &GPIO_SCR(GPIOE);
    *set = sck << 16 | down_cs; half();
    for (int i = 0; i < 24; i++, w <<= 1) {
        *set = sck << 16 | (w & 0x800000 ? sda : sda << 16); half();
        *set = sck; half();
    }
    *set = sck << 16; half();
    if (at) while (REG(0x40000824) - at > 200) { }           /* the ADC's timer: from there on, or already beyond */
    *set = up_cs;
}

static inline void quick(uint32_t w) { quick_at(w, 0); }

static inline uint32_t gains(int v) { return 0x70u << 16 | 0x8080u | (v >= 0 ? (uint32_t)v << 8 : (uint32_t)-v); }

void TMR7_GLOBAL_IRQHandler(void);
void TMR7_GLOBAL_IRQHandler(void) {
    TMR7(0x10) = 0;
    if (turning) {
        uint32_t at = wire_slot(), off = at & 3;
        static uint32_t wrong;                               /* a few times: this interrupt alone came late */
        wrong = off ? wrong + 1 : 0;
        if (wrong == 4) { TMR7(0x24) += 1250 * off; bk_turns_slips++; wrong = 0; }     /* the ADC has lost a value: back to the same place */
        quick_at(0x47u << 16 | (at & 4 ? 0x6542 : 0x6442), 440);     /* 60 before the ADC starts, or the change trembles, and the sound with it */
        return;
    }
    if (tx.fm) {                                             /* the chip does it all: here only the power, up and down */
        if (tx.alive) { tx.alive--; if (tx.ramp < TX_RAMP) DRIVE = ramp[++tx.ramp]; }
        else if (tx.ramp) DRIVE = ramp[--tx.ramp];
        if (tx.tone) {
            static uint32_t turn;
            turn += 111848107;                               /* 2^32 / 38.4 */
            DAC(0x08) = (uint32_t)(2048 + (int)((float)tx.tone * __builtin_sinf((float)turn * 1.4629181e-9f)));
        }
        return;
    }
    if (tx.gone == tx.put) { tx.starved++; if (tx.drive) { DRIVE = 0; tx.ramp = 0; } return; }         /* the last one stays, without power */
    uint32_t t = REG(0xE0001004);
    int v = steps[tx.gone % TX_RING];
    if (tx.levels) {                                         /* a sideband: with each step the output's level, later as the frequency is */
        bool more = v != TX_OFF, was = tx.gone >= SSB_LATE;
        quick(gains(more ? v : 0)); half(); half();
        quick(0x36u << 16 | (was ? tx.levels[(tx.gone - SSB_LATE) % TX_RING] : 0));
        if (tx.drive) {
            /* The amplifier turns itself up until it gives what the drive asks for. So in a pause the drive must go too, or
               the next word begins with several times the power. From 1.2 ms before the level, 0.8 ms from end to end. */
            int least = tx.drive < DRIVE_FROM * 16 ? 0 : DRIVE_FROM * 16, all = tx.drive - least, one = all / TX_RAMP + 1;
            int to = was ? all * tx.sizes[(tx.gone - SSB_LATE + 48) % TX_RING / 32] / 255 : 0;
            tx.ramp = to > tx.ramp + one ? tx.ramp + one : to < tx.ramp - one ? tx.ramp - one : to;
            DRIVE = more || tx.ramp ? (uint32_t)(least + tx.ramp) : 0;
        }
        tx.gone++;
        t = REG(0xE0001004) - t;
        if (t > tx.longest) tx.longest = t;
        return;
    }
    bool on = tx.gone >= TX_LATE && steps[(tx.gone - TX_LATE) % TX_RING] != TX_OFF;
    if (on != tx.on) { tx.on = on; quick(0x36u << 16 | (on ? tx.level : 0)); half(); half(); }
    if (v != TX_OFF) quick(gains(v));
    else if (tx.gone && steps[(tx.gone - 1) % TX_RING] != TX_OFF) quick(gains(0));
    if (tx.drive) {                                          /* up from where the carrier begins, down to be at 0 where it ends */
        uint32_t ahead = tx.gone + TX_RAMP - TX_LATE;
        bool stay = on && ahead < tx.put && steps[ahead % TX_RING] != TX_OFF;
        if (stay && tx.ramp < TX_RAMP) DRIVE = ramp[++tx.ramp];
        else if (!stay && tx.ramp) DRIVE = ramp[--tx.ramp];
    }
    tx.gone++;
    t = REG(0xE0001004) - t;
    if (t > tx.longest) tx.longest = t;
}

static bool locked(void) {                                   /* nothing amplifies, nothing leads to the antenna */
    static const pin_t low[] = {P_PA, P_VHF_TX, P_UHF_TX, P_HF_TX, P_VHF_RX, P_UHF_RX};
    for (unsigned i = 0; i < sizeof low / sizeof *low; i++) pin_out(low[i], false);
    delay_us(20);
    for (unsigned i = 0; i < sizeof low / sizeof *low; i++) if (pin_rd(low[i])) return false;
    return true;
}

/* The band that hz is in; 0: none that has power. */
static const struct band { uint32_t from, to, cal, base, each; uint8_t chip; pin_t path; } bands[] = {
    {144000000, 148000000, 0xF090, 130000000, 3000000, 0, P_VHF_TX}, {430000000, 450000000, 0xF080, 400000000, 10000000, 1, P_UHF_TX}};
static const struct band *band(uint32_t hz) {
    for (unsigned i = 0; i < sizeof bands / sizeof *bands; i++) if (hz >= bands[i].from && hz < bands[i].to) return &bands[i];
    return 0;
}
bool exciter_band(uint32_t hz) { return band(hz); }

/* Below the factory's Low (1 W; its drive at 0xF080, a byte each 10 MHz from 400 MHz; VHF at 0xF090, each 3 MHz from 130) by the amplitude, the root of the power,
   which follows the drive, as in OpenDMR. But from where it begins on this radio: measured at 435 MHz with a HackRF beside it,
   the amplitude is a straight line from 52 to 64 that comes from 44. The line through Low and Middle would give up to three
   times the power. No power meter has seen it. That VHF begins at 44 too is not measured. */
uint16_t exciter_drive(uint32_t hz, uint32_t mw) {
    const struct band *b = band(hz);
    if (!b || !mw) return 0;
    uint8_t low;
    spiflash_read(b->cal + (hz - b->base) / b->each, &low, 1);
    if (low < 70 || low > 130) return 0;     /* that is no calibration */
    float v = 16 * (DRIVE_FROM + (float)(low - DRIVE_FROM) * __builtin_sqrtf((float)mw * .001f));
    return v < 0 || v > TX_DRIVE_MAX ? 0 : (uint16_t)v;
}
void exciter_power(uint16_t drive) {
    if (!tx.drive || !drive || drive > TX_DRIVE_MAX) return;
    tx.drive = drive;
    for (int i = 0; i <= TX_RAMP; i++) { float s = __builtin_sinf(1.5707963f * (float)i / TX_RAMP); ramp[i] = (uint16_t)((float)drive * s * s); }
}
static void drive_ready(void) {
    exciter_power(tx.drive);
    if (!tx.drive) memset(ramp, 0, sizeof ramp);
    CRM_APB1EN |= 1u << 29;
    CRM_APB1RST &= ~(1u << 29);
    DRIVE = 0;
    DAC(0x08) = 2048;
    DAC(0x00) = (tx.drive ? 1u << 16 : 0) | (tx.tone && tx.fm);     /* channel 2, a value counts when written; channel 1 only for the test tone */
    delay_us(50);
    if (tx.drive) pin_mode(P_PA, M_ANALOG);
}
static void drive_off(void) {
    DRIVE = 0;
    delay_us(100);
    pin_out(P_PA, false);
    pin_out(P_UHF_TX, false);
    pin_out(P_VHF_TX, false);
    CRM_APB1RST |= 1u << 29;
}

/* A tone from where it is for us microseconds, then held. */
void exciter_turn(int tone, uint16_t word, uint32_t us) {
    vTaskSuspendAll();
    pin_out(P_BK_SDA, false);
    __asm volatile("cpsid i");
    uint32_t t = REG(0xE0001004);
    quick((0x71u + (uint32_t)tone) << 16 | word);
    while (REG(0xE0001004) - t < CPU_MHZ * us) { }
    quick((0x71u + (uint32_t)tone) << 16);
    __asm volatile("cpsie i");
    pin_mode(P_BK_SDA, M_PULLUP);
    xTaskResumeAll();
}

static bool begin(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive);
bool exciter_fm(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive, bool wide, uint32_t dhz) {
    exciter_off();
    tx.fm = true;
    if (!begin(chip, hz, ms, level, drive)) { tx.fm = false; return false; }
    if (tx.tone) { if (!drive) drive_ready(); pin_hi(P_DAC_MIC); }
    if (!bk_fm_tx(chip, hz, wide, dhz, tx.level)) { exciter_off(); return false; }
    tx.alive = 0;
    exciter_clock(true);
    bk_taken = false;                                        /* this clock leaves the bus alone */
    pin_mode(P_BK_SDA, M_PULLUP);
    return true;
}
void exciter_fm_alive(bool on) { tx.alive = on ? 1920 : 0; }

bool exciter_on(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive) {
    exciter_off();
    if (!begin(chip, hz, ms, level, drive)) return false;
    if (!bk_exciter(chip, hz, tx.level)) { exciter_off(); return false; }
    /* At 1 kHz a quarter of a turn to the top, three to the bottom. A whole one first: straight after receiving, less than that
       did nothing. They stay where they are, to a degree, until the chip leaves transmit. */
    exciter_hold(0);
    for (int tone = 0; tone < 2; tone++) {
        exciter_turn(tone, 10324, 1000);
        /* The second's first turn comes out 220 us short, always. For a sideband (level 0 now) both stop at their very ends:
           then their sizes are the same each time. The other modes' deviations were set with what they have. */
        exciter_turn(tone, 10324, tone ? (level ? 970 : 1030) : level ? 250 : 210);
    }
    return true;
}
static bool begin(int chip, uint32_t hz, uint32_t ms, uint8_t level, uint16_t drive) {
    if (!locked()) return false;
    const struct band *b = band(hz);
    if (drive && (!b || chip != b->chip || drive > TX_DRIVE_MAX)) return false;
    tx.drive = drive;
    tx.ramp = 0;
    if (drive) { drive_ready(); pin_hi(b->path); }
    down_cs = PIN_BIT(chip ? P_BK_CS1 : P_BK_CS0) << 16; up_cs = down_cs >> 16;
    tx.gone = tx.put = tx.starved = tx.longest = 0;
    tx.until = (xTaskGetTickCount() + (ms > TX_MOST ? TX_MOST : ms)) | 1;
    tx.level = level & 0x7F;
    tx.on = true;
    tx.chip = chip;
    return true;
}
void exciter_off(void) {
    taskENTER_CRITICAL();
    int chip = tx.chip;
    tx.chip = -1;
    taskEXIT_CRITICAL();
    if (chip < 0) return;
    exciter_clock(false);
    if (tx.drive || tx.tone) drive_off();
    pin_lo(P_DAC_MIC);
    tx.drive = 0;
    tx.fm = false;
    tx.levels = 0;
    bk_off(chip);
    bk_exciter_off(chip);
}
void exciter_check(void) { if (tx.chip >= 0 && (int32_t)(xTaskGetTickCount() - tx.until) >= 0) { tx.timeouts++; exciter_off(); } }

/* From here on nothing else may use the bus. */
void exciter_clock(bool on) {
    CRM_APB1EN |= 1u << 5;
    REG(0xE000E184) = 1u << (IRQ - 32);
    __asm volatile("dsb\n isb");
    TMR7(0x00) = 0;
    TMR7(0x0C) = 0;
    bk_taken = on;
    if (!on) { pin_mode(P_BK_SDA, M_PULLUP); return; }
    pin_out(P_BK_SDA, false);
    TMR7(0x28) = 0;
    TMR7(0x2C) = TIMER_HZ / (4800 * TX_STEPS) - 1;           /* 3125: exact */
    TMR7(0x14) = 1;
    TMR7(0x10) = 0;
    TMR7(0x0C) = 1;
    *(volatile uint8_t *)(0xE000E400 + IRQ) = 0x20;          /* above FreeRTOS: no calls in there */
    REG(0xE000E104) = 1u << (IRQ - 32);
    TMR7(0x00) = 1;
}

void bk_turns_with(int chip) {
    if (chip < 0) { if (turning) { exciter_clock(false); turning = false; } return; }
    down_cs = PIN_BIT(chip ? P_BK_CS1 : P_BK_CS0) << 16; up_cs = down_cs >> 16;
    turning = true;
    exciter_clock(true);
    bk_turns_pause(true);                                    /* else it may be what is running each time the place comes */
    bk_taken = false;                                        /* others may, between two */
    TMR7(0x2C) = 4999;
    for (bool there = false; !there; ) {                     /* the same place of four values, always: behind the ADC's interrupt, at 1000 of the 1250 */
        __asm volatile("cpsid i");
        uint32_t c = REG(0x40000824);
        if ((wire_slot() & 3) == 3 && c > 100 && c < 300) { TMR7(0x24) = c + 4000; TMR7(0x10) = 0; there = true; }
        __asm volatile("cpsie i");
    }
    bk_turns_pause(false);
}
void bk_turns_pause(bool on) {
    if (!turning) return;
    if (on) { REG(0xE000E184) = 1u << (IRQ - 32); __asm volatile("dsb\n isb"); }
    else { pin_out(P_BK_SDA, false); REG(0xE000E104) = 1u << (IRQ - 32); }
}
int8_t exciter_step(float hz) {
    float v = 32 * __builtin_log2f(1 + __builtin_fabsf(hz) / tx.unit) + .5f;     /* 32 steps double it */
    int n = v > 127 ? 127 : (int)v;
    return (int8_t)(hz < 0 ? -n : n);
}
void exciter_hold(int8_t v) {
    if (tx.chip < 0 || bk_taken) return;
    vTaskSuspendAll();
    pin_out(P_BK_SDA, false);
    quick(gains(v == TX_OFF ? 0 : v));
    pin_mode(P_BK_SDA, M_PULLUP);
    xTaskResumeAll();
}
int exciter_put(const int8_t *g, int n) {
    int i = 0;
    for (; i < n && tx.put - tx.gone < TX_FULL; i++, tx.put++) steps[tx.put % TX_RING] = g[i];
    return i;
}
