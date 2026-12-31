/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The flashing program. tools/radio.py sends it into the RAM through the running firmware (startup/ramrun.c); from there
   it writes the new firmware over the old one and shows how far it is. The stock bootloader is never touched: it still
   listens for ~200 ms at every start, before it looks at what is behind it, so a flash without a firmware is repaired
   from there.

   The first page (vectors and model tag) is erased first and written last, after the rest was checked: a half written
   firmware never runs. Nothing interrupts; the cable's bytes come through DMA into a ring.

   To us:   A5 46 cmd 0 index16 length16 data crc32       crc32 over everything before it, little endian
   Answer:  5A 46 cmd result index16 crc32
   H hello; T a test of the cable; B data: the new rate, u32, which must bring a good frame within 0.4 s or the old one
   is back; S pages u16, 1 to write what is there already, too, u16, crc32 of all pages but the first, the version[32];
   P index: a page, 2 KB; E the end: checks everything and resets; R resets now. */
#include <string.h>
#include "hw.h"
#include "screen.h"

#define BASE   0x08003000u
#define PAGE   2048u
#define PAGES  250u                                          /* 500 KB: below stock's icons at 0x08080000 */
#define MHZ    240u
#define NOW    REG(0xE0001004)
#define U4(o)  REG(0x40004C00 + (o))
#define FL(o)  REG(0x40022000 + (o))
#define DMA2(o) REG(0x40020400 + (o))
enum { OK, BAD_FRAME, BAD_ARG, BAD_FLASH, BAD_SUM, BAD_TURN };
enum { RATE = 115200, RING = 8192 };

extern uint32_t _sbss, _ebss, _estack;
static uint8_t ring[RING], page[PAGE + 16];
static uint32_t got, rate;                                   /* where in the ring we read */
static struct { uint32_t pages, crc; bool erased, all; char version[33]; uint8_t done[PAGES]; } job;
static struct progress show = {FL_WAIT, 0, 0, 0, job.version};

void Reset_Handler(void);
static void go(void);
static _Noreturn void reset(void) { REG(0xE000ED0C) = 0x05FA0004; for (;;) {} }
static void fault(void) { reset(); }
typedef void (*vec)(void);
__attribute__((section(".vectors"), used)) static const vec vectors[16] = {(vec)&_estack, Reset_Handler, fault, fault, fault, fault, fault};
__attribute__((naked, used)) void Reset_Handler(void) {
    __asm volatile("cpsid i\n movs r0, #0\n msr control, r0\n isb\n ldr r0, =_estack\n msr msp, r0\n b go");
}

static void feed(void) {                                     /* the watchdog, and our clock */
    static uint32_t last, rest;
    REG(0x40003000) = 0xAAAA;
    rest += NOW - last;
    last = NOW;
    show.ms += (int)(rest / (MHZ * 1000));
    rest %= MHZ * 1000;
}
static uint32_t crc32(uint32_t c, const uint8_t *p, uint32_t n) {      /* begins with ~0, ends with ~ */
    static const uint32_t t[16] = {0, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    while (n--) { c ^= *p++; c = c >> 4 ^ t[c & 15]; c = c >> 4 ^ t[c & 15]; }
    return c;
}

/* The cable: UART4, in through DMA2 channel 3. */
static void listen_at(uint32_t baud) {
    rate = baud;
    DMA2(0x30) = 0;
    U4(0x0C) = 0;
    U4(0x08) = (60000000 + baud / 2) / baud;
    U4(0x14) = 1u << 6;
    (void)U4(0); (void)U4(4);
    DMA2(0x04) = 0xF << 8;
    DMA2(0x34) = RING;
    DMA2(0x38) = 0x40004C04;
    DMA2(0x3C) = (uint32_t)ring;
    DMA2(0x30) = 1u << 7 | 1u << 5 | 2u << 12 | 1;           /* a ring of bytes */
    got = 0;
    U4(0x0C) = 1u << 13 | 1u << 3 | 1u << 2;
}
static bool byte(uint8_t *b, uint32_t ms) {
    uint32_t t = NOW;
    while (got == (RING - DMA2(0x34)) % RING) if (NOW - t > ms * MHZ * 1000) return false;
    *b = ring[got];
    got = (got + 1) % RING;
    return true;
}
static void answer(uint8_t cmd, uint8_t result, uint16_t index) {
    uint8_t a[10] = {0x5A, 0x46, cmd, result, (uint8_t)index, (uint8_t)(index >> 8)};
    uint32_t c = ~crc32(~0u, a, 6);
    memcpy(a + 6, &c, 4);
    for (int i = 0; i < 10; i++) { while (!(U4(0) & 1u << 7)) {} U4(4) = a[i]; }
    while (!(U4(0) & 1u << 6)) {}
}

/* The flash's first bank. Every address goes through here, and none outside the firmware's own place gets by. */
static bool idle(void) {
    for (uint32_t t = NOW; FL(0x0C) & 1; ) if (NOW - t > 2000 * MHZ * 1000) return false;
    return !(FL(0x0C) & (1u << 2 | 1u << 4));
}
static bool erase(uint32_t n) {
    if (n >= PAGES) return false;
    feed();
    FL(0x0C) = 1u << 2 | 1u << 4 | 1u << 5;
    if (!idle()) return false;
    FL(0x10) = 1u << 1;
    FL(0x14) = BASE + n * PAGE;
    FL(0x10) = 1u << 1 | 1u << 6;
    bool ok = idle();
    FL(0x10) = 0;
    return ok;
}
static bool program(uint32_t n, const uint8_t *data) {
    if (n >= PAGES) return false;
    volatile uint32_t *to = (volatile uint32_t *)(BASE + n * PAGE);
    if (!job.all && !memcmp((const void *)to, data, PAGE)) return true;  /* as it was */
    if (!erase(n)) return false;
    bool ok = true;
    FL(0x10) = 1;
    for (uint32_t i = 0; ok && i < PAGE / 4; i++) {
        uint32_t w;
        memcpy(&w, data + 4 * i, 4);
        to[i] = w;
        ok = idle();
    }
    FL(0x10) = 0;
    return ok && !memcmp((const void *)to, data, PAGE);
}
static bool whole(void) {
    uint32_t c = ~0u;
    for (uint32_t i = 1; i < job.pages; i++) { feed(); c = crc32(c, (const uint8_t *)(BASE + i * PAGE), PAGE); }
    return ~c == job.crc;
}

static uint8_t obey(uint8_t cmd, uint32_t index, const uint8_t *d, uint32_t n) {
    if (cmd == 'H' || cmd == 'T') return OK;
    if (cmd == 'S') {
        uint16_t pages;
        if (n != 40) return BAD_ARG;
        memcpy(&pages, d, 2);
        if (pages < 2 || pages > PAGES) return BAD_ARG;
        memset(&job, 0, sizeof job);
        job.pages = pages;
        job.all = d[2];
        memcpy(&job.crc, d + 4, 4);
        memcpy(job.version, d + 8, 32);
        for (char *s = job.version; *s; s++) if (*s < ' ' || *s > '~') *s = ' ';
        FL(0x04) = 0x45670123; FL(0x04) = 0xCDEF89AB;
        show = (struct progress){FL_WRITE, 0, pages, 0, job.version};
        screen(&show);
        job.erased = true;
        return erase(0) ? OK : BAD_FLASH;
    }
    if (cmd == 'P') {
        if (!job.erased) return BAD_TURN;
        if (n != PAGE || index >= job.pages) return BAD_ARG;
        if (!index) {
            show.state = FL_CHECK; screen(&show);
            if (!whole()) return BAD_SUM;
        }
        if (!program(index, d)) return BAD_FLASH;
        if (!job.done[index]) { job.done[index] = 1; show.page++; }
        static int shown;                                    /* four times a second: drawing takes time as well */
        if (index) show.state = FL_WRITE;
        if (show.ms - shown > 250 || show.ms < shown) { shown = show.ms; screen(&show); }
        return OK;
    }
    if (cmd == 'E') {
        if (!job.erased || !job.done[0] || !whole()) return BAD_SUM;
        show.state = FL_DONE; show.page = show.pages;
        screen(&show);
        return OK;
    }
    return BAD_ARG;
}

__attribute__((used)) static void go(void) {
    for (uint32_t *p = &_sbss; p < &_ebss; ) *p++ = 0;
    REG(0xE000ED08) = 0x20000000;                            /* a fault here is a reset */
    __asm volatile("dsb\n isb");
    feed();
    REG(0x40021014) |= 2;                                    /* DMA2, its channels as after a reset */
    REG(0x400204A4) = REG(0x400204A0) = 0;
    CRM_CTRL |= 1;                                           /* the flash is written by the internal clock */
    uint32_t apb = 60000000, was = (apb + U4(0x08) / 2) / U4(0x08);
    listen_at(was);
    screen(&show);
    answer('!', OK, 1);
    static const char rescue[] = "@@BT9000-RESET@@";         /* the same way out as the firmware's */
    uint32_t match = 0, heard = NOW, quiet = 0, before = 0;  /* quiet: seconds without a frame; before: the rate before one on trial */
    for (;;) {
        feed();
        uint8_t b, h[8];
        if (before && NOW - heard > 400 * MHZ * 1000) { listen_at(before); before = 0; heard = NOW; }
        if (NOW - heard > 1000 * MHZ * 1000) {
            heard = NOW;
            quiet++;
            if (quiet == 2 && rate != RATE) listen_at(RATE);     /* where a new session begins */
            if (quiet == 4 && job.erased && show.state != FL_DONE) { show.state = FL_BROKEN; screen(&show); }
            if (quiet == 15 && !job.erased) reset();             /* nothing was changed: back to the firmware */
            if (quiet >= 4 && pin_rd(P_POWER_SW)) { REG(0x40013434) = 0; pin_lo(P_POWER_HOLD); }      /* the screen's light, then the power */
        }
        if (!byte(&b, 50)) continue;
        match = b == (uint8_t)rescue[match] ? match + 1 : b == '@' ? (match == 2 ? 2 : 1) : 0;
        if (match == sizeof rescue - 1) reset();
        if (b != 0xA5 || !byte(&b, 20) || b != 0x46) continue;
        h[0] = 0xA5; h[1] = 0x46;
        bool ok = true;
        for (int i = 2; ok && i < 8; i++) ok = byte(&h[i], 20);
        uint32_t index = h[4] | h[5] << 8, n = h[6] | (uint32_t)h[7] << 8, sum;
        if (!ok || n > PAGE) continue;
        for (uint32_t i = 0; ok && i < n + 4; i++) ok = byte(&page[i], 20);
        if (!ok) continue;
        memcpy(&sum, page + n, 4);
        if (~crc32(crc32(~0u, h, 8), page, n) != sum) { answer(h[2], BAD_FRAME, (uint16_t)index); continue; }
        heard = NOW; quiet = 0; before = 0;
        if (h[2] == 'R') { answer('R', OK, 0); reset(); }
        if (h[2] == 'B') {
            uint32_t baud;
            memcpy(&baud, page, 4);
            bool good = n == 4 && baud >= 9600 && baud <= 3750000;
            answer('B', good ? OK : BAD_ARG, 0);
            if (good) { before = rate; listen_at(baud); }
            continue;
        }
        uint8_t r = obey(h[2], index, page, n);
        answer(h[2], r, (uint16_t)index);
        heard = NOW;
        if (h[2] == 'E' && r == OK) { for (uint32_t t = NOW; NOW - t < 800 * MHZ * 1000; ) feed(); reset(); }
    }
}
