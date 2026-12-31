/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "tx.h"
/* Three-wire bus, half period 5 us as stock. The chip drives a read's bits about 2.3 us after the falling edge; the
   first of 17 samples is the turnaround. */
#define H 5
static uint32_t samples(int chip, uint8_t reg) {
    pin_t cs = chip ? P_BK_CS1 : P_BK_CS0;
    uint8_t a = 0x80 | (reg & 0x7F);
    pin_lo(P_BK_SCK);
    pin_lo(cs);
    delay_us(H);
    pin_out(P_BK_SDA, a >> 7);
    for (int i = 7; i >= 0; i--) {
        pin_lo(P_BK_SCK); pin_wr(P_BK_SDA, a >> i & 1); delay_us(H);
        pin_hi(P_BK_SCK); delay_us(H);
    }
    pin_mode(P_BK_SDA, M_PULLUP);
    delay_us(H);
    uint32_t v = pin_rd(P_BK_SDA);
    for (int k = 1; k <= 16; k++) {
        pin_lo(P_BK_SCK); delay_us(k == 1 ? 2 * H : H);
        v = v << 1 | pin_rd(P_BK_SDA);
        if (k < 16) { pin_hi(P_BK_SCK); delay_us(H); }
    }
    pin_hi(cs);
    pin_lo(P_BK_SCK);
    return v;
}
/* A register's low byte n times on end as fast as the bus goes, each: 1/256 clocks from read to read; low: CPU clocks from the falling edge to the
   sample. For finding out how fast that is; nothing else runs meanwhile. The clocks it took. */
static void upto(uint32_t *t, uint32_t clocks) { while (REG(0xE0001004) - *t < clocks) {} *t = REG(0xE0001004); }
uint32_t bk_stream(int chip, uint8_t reg, uint8_t *to, int n, uint32_t low, uint32_t each) {
    pin_t cs = chip ? P_BK_CS1 : P_BK_CS0;
    uint32_t a = 0x80u | (reg & 0x7Fu), t, from, start;
    vTaskSuspendAll();
    __asm volatile("cpsid i");
    start = from = t = REG(0xE0001004);
    for (int j = 0; j < n; j++) {
        if (j) { uint64_t k = (uint64_t)each * (uint32_t)j >> 8; while (REG(0xE0001004) - start < (uint32_t)k) {} } from = REG(0xE0001004);
        t = from;
        pin_lo(P_BK_SCK); pin_lo(cs);
        pin_out(P_BK_SDA, true);
        upto(&t, CPU_MHZ / 2);
        for (int i = 7; i >= 0; i--) { pin_lo(P_BK_SCK); pin_wr(P_BK_SDA, a >> i & 1); upto(&t, CPU_MHZ / 2); pin_hi(P_BK_SCK); upto(&t, CPU_MHZ / 2); }
        pin_mode(P_BK_SDA, M_PULLUP);
        uint32_t v = 0;
        for (int k = 1; k <= 16; k++) {
            pin_lo(P_BK_SCK); upto(&t, low); v = v << 1 | pin_rd(P_BK_SDA);
            if (k < 16) { pin_hi(P_BK_SCK); upto(&t, CPU_MHZ / 2); }
        }
        pin_hi(cs); pin_lo(P_BK_SCK);
        to[j] = (uint8_t)v;
    }
    __asm volatile("cpsie i");
    xTaskResumeAll();
    return REG(0xE0001004) - start;
}
volatile bool bk_taken;                                     /* by the exciter's interrupt: nothing else gets through */
static void write(int chip, uint8_t reg, uint16_t v) {
    if (bk_taken) return;
    pin_t cs = chip ? P_BK_CS1 : P_BK_CS0;
    uint32_t w = (uint32_t)(reg & 0x7F) << 16 | v;
    vTaskSuspendAll();
    size_pause(true); bk_turns_pause(true);
    pin_lo(P_BK_SCK);
    pin_lo(cs);
    pin_out(P_BK_SDA, false);
    delay_us(H);
    for (int i = 23; i >= 0; i--) {
        pin_lo(P_BK_SCK); pin_wr(P_BK_SDA, w >> i & 1); delay_us(H);
        pin_hi(P_BK_SCK); delay_us(H);
    }
    pin_lo(P_BK_SCK);
    delay_us(H);
    pin_hi(cs);
    pin_mode(P_BK_SDA, M_PULLUP);
    bk_turns_pause(false); size_pause(false);
    xTaskResumeAll();
}

static bool late[2];
uint16_t bk_read(int chip, uint8_t reg) {
    if (bk_taken) return 0;
    vTaskSuspendAll();
    size_pause(true); bk_turns_pause(true);
    uint32_t v = samples(chip, reg);
    bk_turns_pause(false); size_pause(false);
    xTaskResumeAll();
    return (uint16_t)(late[chip & 1] ? v : v >> 1);
}

/* 0x30 switches transmit and 0x36 the PA; 0x33 and 0x34 are the chip's own pins, wired to we don't know what.
   Of 0x30 only the audio parts pass: 9 and 8 the audio out, 2 the microphone's converter, 1 and 0 the processing.
   No synthesizer (15, 7:4), no PA (3), no receiver (13:10): such a chip has nothing to radiate. */
bool bk_write_safe(int chip, uint8_t reg, uint16_t v) {
    if ((reg == 0x30 && (v & ~0x0307u)) || reg == 0x36 || reg == 0x33 || reg == 0x34) return false;
    write(chip, reg, v);
    return true;
}

struct set { uint8_t reg; uint16_t v; };
#define TABLE(chip, t) for (unsigned i_ = 0; i_ < sizeof(t) / sizeof *(t); i_++) write(chip, (t)[i_].reg, (t)[i_].v)

/* The values the stock firmware starts the chips with, as the Ferrite project documents them. 0x00: soft reset. */
static const struct set start[] = {
    {0x00, 0x8000}, {0x00, 0x0000}, {0x37, 0x9D1F}, {0x13, 0x03DF}, {0x12, 0x03DB}, {0x11, 0x033A}, {0x10, 0x0318},
    {0x14, 0x0210}, {0x49, 0x2AB2}, {0x7B, 0x73DC}, {0x1C, 0x07C0}, {0x1D, 0xE555}, {0x1E, 0x4C58}, {0x1F, 0x865A},
    {0x3E, 0x94C6}, {0x3F, 0x07FE}, {0x25, 0xC1BA}, {0x3A, 0x9A7C}, {0x19, 0x1041}, {0x28, 0x0B40}, {0x29, 0xAA00},
    {0x2A, 0x6600}, {0x2C, 0x0022}, {0x2F, 0x9890}, {0x53, 0x2028}, {0x7E, 0x303E}, {0x46, 0x6050}, {0x4A, 0x5430},
    {0x4D, 0xA004}, {0x4E, 0x3815}, {0x4F, 0x3F3B}, {0x77, 0xCCEF}, {0x7D, 0xE912}, {0x74, 0xDF22}, {0x44, 0x91C1},
    {0x45, 0x3040}, {0x75, 0xE61C}, {0x54, 0x91C1}, {0x55, 0x3040}, {0x51, 0x0000}, {0x30, 0x0000},
};

void bk_init(void) {
    for (int c = 0; c < 2; c++) {
        late[c] = (samples(c, 0) & 0xFFFF) == 0x4829;
        TABLE(c, start);
    }
}

/* 0x47: 0x6042 with the audio out's source in bits 11:8 (0 mute, 1 FM audio, 9 the raw discriminator, what OpenDMR
   gives the DM-32's baseband from this chip). 0x43: the filters; RAW's has OpenDMR's width for DMR (0x4648) but on a weak
   signal, bits 11:9, the narrowest: about 1 dB better here, where an equalizer follows (tools/weak.py). 0x2B: bits 10, 9, 8 turn
   off the 300 Hz high-pass, the 3 kHz low-pass and the de-emphasis; 0x28 bit 8 is the noise gate. 0x48 bits 3:0: the
   level; the stock 15 clips at the ADC from 1.5 kHz deviation on, 4 leaves DMR (+-1944 Hz and overshoot) whole.
   Between the chip and the ADC sits a high-pass no register moves (200 Hz -11.7 dB, 100 Hz -24): see tools/rftest.py. */
static const struct set fm[] = {{0x42, 0x6B5A}, {0x2A, 0x7400}, {0x2B, 0x0000}, {0x28, 0x0B40}, {0x48, 0xB2B6}};
static const struct set raw[] = {{0x42, 0x6B5A}, {0x2A, 0x7400}, {0x2B, 0x0700}, {0x28, 0x0A40}, {0x48, 0xB2B4}};
static const uint16_t filter[BK_MODES] = {0x3028, 0x4008, 0x4048, 0x4008, 0x3028, 0x4008, 0x4008};

/* Bit 15 going from 0 to 1 calibrates the synthesizer to the new frequency. */
static void receive(int chip) {
    write(chip, 0x30, 0x0200);
    delay_us(50);
    write(chip, 0x30, 0xBFF1);
}

static void frequency(int chip, uint32_t hz) {
    write(chip, 0x38, (uint16_t)(hz / 10));
    write(chip, 0x39, (uint16_t)(hz / 10 >> 16));
}

void bk_rx(int chip, uint32_t hz, enum bk_mode m, bool audio) {
    write(chip, 0x47, 0x6042);
    write(chip, 0x37, 0x9F1F);
    write(chip, 0x30, 0);
    frequency(chip, hz);
    write(chip, 0x43, filter[m]);
    write(chip, 0x31, bk_read(chip, 0x31) & ~1u);            /* FM, not AM */
    if (m >= BK_RAW) TABLE(chip, raw); else TABLE(chip, fm);
    receive(chip);
    if (m >= BK_AM) write(chip, 0x48, 0xB2B7);
    write(chip, 0x73, m >= BK_AM ? 0x4692 : 0x4682);         /* bit 4: no AFC, a sideband has no carrier for it to follow */
    if (audio) write(chip, 0x47, m == BK_LINEAR ? 0x6442 : m == BK_AM ? 0x6742 : m >= BK_RAW ? 0x6943 : 0x6142);
}

void bk_retune(int chip, uint32_t hz) { frequency(chip, hz); receive(chip); }

void bk_audio(int chip, bool on, int level) {
    write(chip, 0x48, (uint16_t)(0xB2B0 | level));
    write(chip, 0x47, on ? 0x6943 : 0x6042);
}

void bk_linear(int chip, bool am) { write(chip, 0x48, 0xB2B7); write(chip, 0x47, am ? 0x6742 : 0x6442); }

void bk_off(int chip) { write(chip, 0x47, 0x6042); write(chip, 0x30, 0); }

/* BK_RAW softer: through the FM audio's way, its filters off (0x2B: 0x0700). To 2.9 kHz it is the raw signal, and 0x48's bits
   9:4 set how loud: 0x2B as the discriminator itself, 0x0B 16 dB less, 0x04 20 dB. Softer, the part below 300 Hz drowns
   first. The de-emphasis (0x0600) would lift that part, but bends the signal. */
void bk_raw_soft(int chip, int gain) {
    write(chip, 0x48, (uint16_t)(0xB000 | gain << 4));
    write(chip, 0x47, 0x6142);
}

/* DAC1 to the chip's microphone input, its audio out to the amplifier: 20 dB louder than DAC1 itself gets there. Only the
   converters and the processing run (0x30: 0x0206), no synthesizer, no PA. The gain is where noise and distortion are
   least: no boost in front (0x2C), the rest in 0x7D and 0x48; the chip's own limiter is then not reached. 0x2B: its
   filters and the pre-emphasis off, or the sound rings longer than the echo's model. So what the ADC hears of the speech
   can be taken out to -50 dB. 0x19 bit 15: no automatic gain, for the same reason. 0x2A and 0x43 as after a reset: with
   what a receiver has there (bk_rx) it is 1.3 dB softer and twice as bent. */
void bk_speech(int chip, bool on) {
    static const struct set speech[] = {{0x47, 0x6042}, {0x30, 0x0000}, {0x37, 0x9D1F}, {0x40, 0x0000}, {0x2A, 0x6600}, {0x43, 0x4048}, {0x2B, 0x0007}, {0x2C, 0x0022},
        {0x7D, 0xE91F}, {0x48, 0xB2BA}, {0x19, 0x9041}, {0x47, 0x6142}, {0x30, 0x0206}};
    pin_t to_mic = PIN(GPIOC, 12);
    if (on) { TABLE(chip, speech); pin_hi(to_mic); }
    else { pin_lo(to_mic); bk_off(chip); write(chip, 0x19, 0x1041); }
}

/* The microphone, digitised by the idle chip: its audio out to the ADC, the speaker's amplifier off. As bk_speech(), PC12 not
   on DAC1. */
void bk_mic(int chip) {
    bk_speech(chip, true);
    pin_lo(PIN(GPIOC, 12));
    write(chip, 0x7D, 0xE92B);                                /* 6 dB more; 0x3F would be the most, 10 dB on */
}

/* The oscillator on hz, the tone generators as its modulation (0x30: 0xC3FA, as stock for tones), with no filter and no limiter on
   the way (0x2B, 0x7E, 0x29, 0x2F). Measured: flat from 1 Hz to 3 kHz, nothing at 4 kHz. 0x47: bit 0 would take the tones out, and
   the audio out is mute, or they are heard. 0x40: each 0x100 doubles the deviation. level: the output's gain, 0 to 0x7F. */
bool bk_exciter(int chip, uint32_t hz, uint8_t level) {
    write(chip, 0x47, 0x6042);
    write(chip, 0x30, 0);
    write(chip, 0x36, 0);
    write(chip, 0x37, 0x9D1F);
    frequency(chip, hz);
    static const struct set mod[] = {{0x43, 0x3028}, {0x7E, 0x3006}, {0x29, 0xA000}, {0x2B, 0x0007}, {0x2F, 0x9810}, {0x40, 0x3680}, {0x50, 0x3B18}, {0x51, 0}, {0x70, 0}, {0x71, 0}, {0x72, 0}};
    TABLE(chip, mod);
    write(chip, 0x30, 0x0200);
    delay_us(50);
    write(chip, 0x30, 0xC3FA);
    tx.keyed = REG(0xE0001004);
    write(chip, 0x36, level);
    vTaskDelay(5);
    return bk_read(chip, 0x36) == level && bk_read(chip, 0x30) == 0xC3FA;
}
/* FM from the microphone, all in the chip: pre-emphasis, limiter, filters on. 0x30: 0xC1FE, the microphone, as stock. 0x43: half
   the deviation if narrow. dhz: a CTCSS tone in tenths of a Hz, 0 none; its level is the factory's (0xF211). */
bool bk_fm_tx(int chip, uint32_t hz, bool wide, uint32_t dhz, uint8_t level) {
    write(chip, 0x47, 0x6042);
    write(chip, 0x30, 0);
    write(chip, 0x36, 0);
    write(chip, 0x37, 0x9D1F);
    frequency(chip, hz);
    static const struct set mod[] = {{0x7E, 0x303E}, {0x29, 0xAA00}, {0x2B, 0}, {0x2F, 0x9890}, {0x40, 0x350A}, {0x50, 0x3B18}, {0x70, 0}, {0x19, 0x1041}, {0x2C, 0x0022}};
    TABLE(chip, mod);
    write(chip, 0x43, wide ? 0x3028 : 0x4048);
    write(chip, 0x7D, (uint16_t)(0xE900 | (tx.mic & 0x3F)));
    write(chip, 0x07, (uint16_t)(dhz * 206489 / 100000));
    write(chip, 0x51, dhz ? 0x9046 : 0);
    write(chip, 0x30, wide ? 0x0200 : 0);
    delay_us(50);
    write(chip, 0x30, 0xC1FE);
    write(chip, 0x36, level);
    vTaskDelay(5);
    return bk_read(chip, 0x36) == level && bk_read(chip, 0x30) == 0xC1FE;
}
void bk_exciter_off(int chip) {                              /* what receiving does not set itself */
    write(chip, 0x36, 0);
    static const struct set back[] = {{0x51, 0}, {0x7D, 0xE912}, {0x70, 0}, {0x71, 0}, {0x72, 0x2854}, {0x7E, 0x303E}, {0x29, 0xAA00}, {0x2F, 0x9890}, {0x40, 0}, {0x50, 0x3B18}};
    TABLE(chip, back);
}

/* The scale OpenDMR shows on the DM-32, so that the two can be compared; neither is checked against a known level. */
int16_t bk_dbm(int chip) { return (int16_t)((bk_read(chip, 0x67) & 0x1FF) / 2 - BK_DBM0(chip)); }
struct bk_signal bk_signal(int chip) {
    return (struct bk_signal){
        .dbm = bk_dbm(chip),
        .noise = bk_read(chip, 0x65) & 0x7F,
        .glitch = bk_read(chip, 0x63) & 0xFF,
        .locked = bk_read(chip, 0x0C) >> 9 & 1,
    };
}
