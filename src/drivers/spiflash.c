/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "res.h"
static SemaphoreHandle_t bus;
#define TAKE() xSemaphoreTake(bus, portMAX_DELAY)
#define GIVE() xSemaphoreGive(bus)
#define S 0x40003800u
static uint8_t xfer(uint8_t b) {
    while (!(REG(S + 8) & 2)) {}
    REG(S + 12) = b;
    while (!(REG(S + 8) & 1)) {}
    return (uint8_t)REG(S + 12);
}
static void sel(bool on) { pin_wr(P_FLASH_CS, !on); delay_us(1); }

void spiflash_init(void) {
    bus = xSemaphoreCreateMutex();
    CRM_APB1EN |= 1u << 14;
    REG(S) = 0;
    pin_mode(PIN(GPIOB, 13), M_AF);
    pin_mode(PIN(GPIOB, 14), M_PULLUP);
    pin_mode(PIN(GPIOB, 15), M_AF);
    REG(S) = (1u << 9) | (1u << 8) | (1u << 3) | (1u << 2) | 3;   /* master, mode 3, APB1 / 4 = 15 MHz */
    REG(S) |= 1u << 6;
    sel(true); xfer(0xAB); sel(false);                            /* out of deep power-down */
    delay_us(50);
}
uint32_t spiflash_jedec(void) {
    TAKE();
    sel(true); xfer(0x9F);
    uint32_t v = xfer(0) << 16; v |= xfer(0) << 8; v |= xfer(0);
    sel(false);
    GIVE();
    return v;
}
void spiflash_read(uint32_t a, void *buf, size_t n) {
    uint8_t *p = buf;
    TAKE();
    sel(true);
    xfer(3); xfer(a >> 16); xfer(a >> 8); xfer(a);
    while (n--) *p++ = xfer(0);
    sel(false);
    GIVE();
}

/* Written is only the codeplug's part, 0x010000 to 0x05FFFF, and that of the fonts, languages and IDs (codeplug/res.c); a call
   for anything else does nothing. Below are the factory's settings and this radio's calibration. */
static bool ours(uint32_t a, size_t n) { return res_place(a, n) || (a >= SPI_OURS && n <= SPI_OURS_SIZE && a - SPI_OURS <= SPI_OURS_SIZE - n); }
static void order(uint8_t c) { sel(true); xfer(c); sel(false); }
static bool ready(uint32_t ms) {
    for (;; ms--) {
        sel(true); xfer(5);
        bool busy = xfer(0) & 1;
        sel(false);
        if (!busy) return true;
        if (!ms) return false;
        vTaskDelay(1);
    }
}
static bool erase(uint32_t a, size_t n, uint8_t c, uint32_t ms) {
    if (!ours(a, n) || a % n) return false;
    TAKE();
    order(6);
    sel(true); xfer(c); xfer(a >> 16); xfer(a >> 8); xfer(a); sel(false);
    bool ok = ready(ms);
    GIVE();
    return ok;
}
bool spiflash_erase(uint32_t a) { return erase(a, 4096, 0x20, 500); }
bool spiflash_erase_64k(uint32_t a) { return erase(a, 65536, 0xD8, 3000); }
bool spiflash_program(uint32_t a, const void *buf, size_t n) {
    const uint8_t *p = buf;
    bool ok = ours(a, n);
    if (!ok) return false;
    TAKE();
    while (n && ok) {
        size_t k = 256 - a % 256;
        if (k > n) k = n;
        order(6);
        sel(true); xfer(2); xfer(a >> 16); xfer(a >> 8); xfer(a);
        a += k; n -= k;
        while (k--) xfer(*p++);
        sel(false);
        ok = ready(10);
    }
    GIVE();
    return ok;
}
