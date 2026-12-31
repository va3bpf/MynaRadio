/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The broadcast receiver SI4732: FM 64-108 MHz with RDS, AM 150 kHz to 30 MHz (AN332). Its own two wires, PB6 and PB7, its reset
   PA6; its sound goes to the speaker's amplifier without the DAC or the ADC. PA7 and PC5 lead the antenna to it. Nothing here
   waits for a station: si_tune() begins, si_look() says when it is there. One task only. */
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "si4732.h"

#define P_SCL   PIN(GPIOB, 6)
#define P_SDA   PIN(GPIOB, 7)
#define P_RESET PIN(GPIOA, 6)
#define P_ANT_A PIN(GPIOA, 7)
#define P_ANT_B PIN(GPIOC, 5)
#define ADDRESS 0x22                                          /* SEN low; the other one is tried, too */
static uint8_t address, side;                                 /* side: of the tuning command; 0: no sideband */
static bool am, open;                                         /* open: it waits for its patch, and takes nothing else */
static uint16_t rows, patch;                                  /* the rows it has; the number at the patch's end */

static void half(void) { delay_us(3); }
/* No resistors on the board: the data line is let go to the pull-up in here, the clock is driven both ways (this chip never holds it). */
static void sda(bool v) { pin_wr(P_SDA, v); pin_mode(P_SDA, v ? M_PULLUP : M_OUT); }
static void begin(void) { sda(true); pin_hi(P_SCL); half(); sda(false); half(); pin_lo(P_SCL); }
static void end(void) { sda(false); half(); pin_hi(P_SCL); half(); sda(true); half(); }
static bool bit(bool v) {
    sda(v); half();
    pin_hi(P_SCL); half();
    bool in = pin_rd(P_SDA);
    pin_lo(P_SCL);
    return in;
}
static bool out(uint8_t b) { for (int i = 7; i >= 0; i--) bit(b >> i & 1); return !bit(true); }
static uint8_t in(bool last) { uint8_t b = 0; for (int i = 0; i < 8; i++) b = (uint8_t)(b << 1 | bit(true)); bit(last); return b; }

static bool read(uint8_t *to, int n) {
    begin();
    bool ok = out(address | 1);
    for (int i = 0; i < n; i++) to[i] = ok ? in(i == n - 1) : 0;
    end();
    return ok;
}
static bool send(const uint8_t *c, int n) {
    begin();
    bool ok = out(address);
    for (int i = 0; i < n && ok; i++) ok = out(c[i]);
    end();
    return ok;
}
/* A command, and its answer, once the chip is through with it (its CTS). */
static bool say(const uint8_t *c, int n, uint8_t *answer, int m) {
    uint8_t s = 0;
    if (open || !send(c, n)) return false;
    for (int i = 0; i < 60; i++) {
        if (i > 3) vTaskDelay(1); else delay_us(300);
        if (read(&s, 1) && s & 0x80) return (!m || read(answer, m)) && !(s & 0x40);
    }
    return false;
}
#define SAY(...) say((const uint8_t[]){__VA_ARGS__}, sizeof (const uint8_t[]){__VA_ARGS__}, 0, 0)
static bool set(uint16_t property, uint16_t v) { return SAY(0x12, 0, (uint8_t)(property >> 8), (uint8_t)property, (uint8_t)(v >> 8), (uint8_t)v); }

void si_off(void) {
    if (address) { set(0x4001, 3); SAY(0x11); }
    address = 0; open = false;
    pin_out(P_RESET, false);
    pin_out(P_ANT_A, false); pin_out(P_ANT_B, false);
    pin_mode(P_SCL, M_FLOAT); pin_mode(P_SDA, M_FLOAT);
}
bool si_on(int kind, bool americas) {
    si_off();
    am = kind != SI_FM; side = 0;
    pin_out(P_ANT_A, am); pin_out(P_ANT_B, am);
    pin_out(P_SCL, true); sda(true);
    vTaskDelay(2);
    pin_hi(P_RESET);
    vTaskDelay(3);
    for (int i = 0; i < 2; i++) {
        address = i ? 0xC6 : ADDRESS;
        if (kind >= SI_LSB) {                                 /* it answers with an error until the first rows are there */
            uint8_t s = 0;
            if (!send((const uint8_t[]){0x01, 0x31, 0x05}, 3)) continue;
            for (int k = 0; k < 60 && !(s & 0x80); k++) { vTaskDelay(1); read(&s, 1); }
            if (!(s & 0x80)) continue;
            open = true; rows = 0;
            si_side(kind);
            return true;
        }
        if (SAY(0x01, am ? 0x11 : 0x10, 0x05)) {              /* its crystal; analogue sound */
            vTaskDelay(20);
            set(0x4001, 3); set(0x4000, 0);                   /* silent until there is something */
            if (!am) {
                set(0x1100, americas ? 2 : 1);                /* 75 or 50 us */
                set(0x1400, 6400); set(0x1401, 10800); set(0x1402, 10);
                set(0x1502, 0xFF01);                          /* RDS, all groups: it is told which blocks are bad */
            } else set(0x3102, 0x0102);                       /* 4 kHz wide, a notch for mains hum */
            return true;
        }
    }
    address = 0;
    si_off();
    return false;
}
/* The patch is sent faster, both lines driven: 1.5 MHz, after a failure 0.4 (the data sheet's limit). Only where the chip lets
   the data line go does it rise slowly, by the pull-up alone. */
static uint16_t pace = 36;                                    /* cycles of the CPU, half a bit */
static void cycles(uint32_t n) { uint32_t t = REG(0xE0001004); while (REG(0xE0001004) - t < n) {} }
static inline void tick(uint32_t before) { cycles(before); pin_hi(P_SCL); cycles(pace); }
static void start(void) { pin_hi(P_SDA); pin_mode(P_SDA, M_OUT_FAST); tick(pace); pin_lo(P_SDA); cycles(pace); pin_lo(P_SCL); }
static void stop(void) { pin_lo(P_SDA); pin_mode(P_SDA, M_OUT_FAST); tick(pace); pin_hi(P_SDA); cycles(pace); }
static bool quick(uint8_t b) {
    for (int i = 7; i >= 0; i--) { pin_wr(P_SDA, b >> i & 1); tick(pace); pin_lo(P_SCL); }
    pin_mode(P_SDA, M_PULLUP); tick(80);
    bool ok = !pin_rd(P_SDA);
    pin_lo(P_SCL);
    return ok;
}
static uint8_t ready(void) {                                  /* CTS and the error bit, the first two of the status */
    uint8_t s = 0;
    start();
    if (quick(address | 1)) for (int i = 7; i >= 0; i--) { tick(i > 5 ? 360 : pace); if (i > 5) s |= (uint8_t)(pin_rd(P_SDA) << i); pin_lo(P_SCL); }
    pin_hi(P_SDA); pin_mode(P_SDA, M_OUT_FAST); tick(pace); pin_lo(P_SCL);      /* no more */
    stop();
    return s;
}
/* AN332: a row is a command (0x15, 0x16) and its 7 bytes; the next one only after CTS. */
bool si_patch(const uint8_t *r, int n) {
    for (; n-- > 0; r += 8) {
        uint8_t s = 0;
        start();
        bool ok = open && quick(address);
        for (int i = 0; i < 8 && ok; i++) { pin_wr(P_SDA, r[i] >> 7); pin_mode(P_SDA, M_OUT_FAST); ok = quick(r[i]); }
        stop();
        for (int i = 0; i < 400 && ok && !(s & 0x80); i++) s = ready();
        if (!(s & 0x80) || (++rows > 4 && s & 0x40)) { pace = 300; return false; }
        patch = (uint16_t)(r[6] << 8 | r[7]);
    }
    return true;
}
bool si_patched(void) {
    uint8_t r[9];
    open = false;
    if (!say((const uint8_t[]){0x10}, 1, r, 9) || (r[4] << 8 | r[5]) != patch) { pace = 300; return false; }
    set(0x4001, 3); set(0x4000, 0);
    return set(0x3103, 0x7800);                               /* the most its volume control adds: weak stations are heard */
}
void si_side(int kind) { side = kind == SI_USB ? 0x80 : 0x40; }
void si_beat(int hz) { set(0x0100, (uint16_t)-hz); }          /* measured on a carrier: with more of it both sidebands go down */
bool si_tune(uint32_t khz) {
    if (!am) { uint32_t f = khz / 10; return SAY(0x20, 0, (uint8_t)(f >> 8), (uint8_t)f, 0); }
    return SAY(0x40, side, (uint8_t)(khz >> 8), (uint8_t)khz, 0, khz > 1800);      /* short waves: its own capacitors out of the way */
}
bool si_seek(bool up, uint32_t from, uint32_t to, uint32_t step) {      /* kHz; AM only where they are given */
    if (!am) return SAY(0x21, up ? 0x0C : 0x04);
    set(0x3400, (uint16_t)from); set(0x3401, (uint16_t)to); set(0x3402, (uint16_t)step);
    return SAY(0x41, up ? 0x0C : 0x04, 0, 0, 0, from > 1800);
}
void si_stop(void) { SAY(am ? 0x42 : 0x22, 2); }             /* a seek: it ends where it is */
bool si_look(struct si_state *s) {
    uint8_t r[8];
    if (!SAY(0x14) || !read(r, 1)) return false;              /* only this brings the status up to date */
    s->there = r[0] & 1;
    if (!say((const uint8_t[]){am ? 0x42 : 0x22, 0}, 2, r, 8)) return false;
    uint32_t f = (uint32_t)(r[2] << 8 | r[3]);
    s->khz = am ? f : f * 10;
    s->end = r[1] & 0x80; s->valid = r[1] & 1;
    s->rssi = r[4]; s->snr = r[5]; s->antenna = am ? (uint16_t)(r[6] << 8 | r[7]) : r[7];
    if (!s->there) return true;
    if (!say((const uint8_t[]){am ? 0x43 : 0x23, 0}, 2, r, 6)) return false;
    s->valid = r[2] & 1; s->stereo = !am && r[3] & 0x80; s->rssi = r[4]; s->snr = r[5];
    return true;
}
bool si_rds(uint16_t b[4], uint8_t *errors) {                 /* the next group; errors: 2 bits a block, the first highest, 3: not usable */
    uint8_t r[13];
    if (am || !say((const uint8_t[]){0x24, 1}, 2, r, 13) || !r[3]) return false;
    for (int i = 0; i < 4; i++) b[i] = (uint16_t)(r[4 + 2 * i] << 8 | r[5 + 2 * i]);
    *errors = r[12];
    return true;
}
void si_ways(int width, int gain, bool soft) {
    if (side) set(0x0101, (uint16_t)(0x9000 | (width >= 1 && width <= 3 ? 0x10 : 0) | width));      /* its volume control on, no AFC; narrow ones by a band filter */
    else set(am ? 0x3102 : 0x1102, (uint16_t)(am ? width | 0x100 : width));      /* AM: with the notch for mains hum */
    set(am ? 0x3302 : 0x1302, soft ? am ? 8 : 16 : 0);
    SAY(am ? 0x48 : 0x28, gain >= 0, (uint8_t)(gain < 0 ? 0 : gain));
}
void si_volume(int v) { set(0x4001, v ? 0 : 3); set(0x4000, (uint16_t)(v > 63 ? 63 : v)); }
bool si_ask(const uint8_t *c, int n, uint8_t *answer, int m) { return address && say(c, n, answer, m); }
