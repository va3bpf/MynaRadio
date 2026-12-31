/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "gfx.h"

#define NOP4 "nop\n nop\n nop\n nop\n"

/* Stock's order: WR low, then the byte on PD8-15, then WR high; each write read back so none merge. */
static inline void wr(uint8_t b) {
    pin_lo(P_LCD_WR); (void)GPIO_ODT(GPIOD);
    __asm volatile(NOP4 NOP4 "nop\n nop");
    GPIO_SCR(GPIOD) = (uint32_t)b << 8 | (uint32_t)(uint8_t)~b << 24; (void)GPIO_ODT(GPIOD);
    __asm volatile(NOP4 NOP4 NOP4 NOP4 "nop\n nop");
    pin_hi(P_LCD_WR); (void)GPIO_ODT(GPIOD);
    __asm volatile(NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4 NOP4);
}
/* The same for pixels, about 1.5 times as fast. Measured on the radio by bands of colour, each with other times (2026-12-30): WR has to
   be low for some 105 ns (at 95 bytes are lost, at 40 all of them) and high for some 80 (at 65 bytes are lost), whatever the
   order of WR and data and however strong the pin drives. Here both have some 40 % more. */
static inline void quick(uint8_t b) {
    _Static_assert((P_LCD_WR & ~15u) == (PIN(GPIOD, 0) & ~15u), "one port");
    GPIO_SCR(GPIOD) = (uint32_t)b << 8 | (uint32_t)(uint8_t)~b << 24 | 1u << ((P_LCD_WR & 15) + 16); (void)GPIO_ODT(GPIOD);
    __asm volatile(".rept 28\n nop\n .endr");
    GPIO_SCR(GPIOD) = 1u << (P_LCD_WR & 15); (void)GPIO_ODT(GPIOD);
    __asm volatile(".rept 22\n nop\n .endr");
}
static void sel(bool on) { pin_wr(P_LCD_CS, !on); (void)GPIO_ODT(GPIOD); __asm volatile(NOP4 NOP4); }
static void cmd(uint8_t c, int n, const uint8_t *d) {
    pin_lo(P_LCD_DC); sel(true); wr(c); sel(false); pin_hi(P_LCD_DC);
    if (n) { sel(true); while (n--) wr(*d++); sel(false); }
}
static void area(int x, int y, int w, int h) {
    int x1 = x + w - 1, y1 = y + h - 1;
    cmd(0x2A, 4, (uint8_t[]){x >> 8, x, x1 >> 8, x1});
    cmd(0x2B, 4, (uint8_t[]){y >> 8, y, y1 >> 8, y1});
    cmd(0x2C, 0, 0);
}
void lcd_window(int x, int y, int w, int h) { area(x, y, w, h); sel(true); }
void lcd_pixels(const uint16_t *p, int n) { while (n--) { quick(*p >> 8); quick((uint8_t)*p++); } }
void lcd_done(void) { sel(false); }

void lcd_init(void) {
    pin_t fast[] = {P_LCD_CS, P_LCD_WR, P_LCD_DC};
    for (int i = 0; i < 3; i++) { pin_hi(fast[i]); pin_mode(fast[i], M_OUT_FAST); }
    for (int n = 8; n < 16; n++) pin_mode(PIN(GPIOD, n), M_OUT_FAST);
    pin_out(P_LCD_RST, true); vTaskDelay(2);
    pin_lo(P_LCD_RST); vTaskDelay(10);
    pin_hi(P_LCD_RST); vTaskDelay(120);
    cmd(0x01, 0, 0); vTaskDelay(150);
    cmd(0x11, 0, 0); vTaskDelay(120);
    cmd(0x3A, 1, (uint8_t[]){0x55});
    cmd(0x36, 1, (uint8_t[]){0xC0});
    cmd(0x21, 0, 0);
    cmd(0x13, 0, 0);
    static const uint16_t black[LCD_W];
    lcd_window(0, 0, LCD_W, LCD_H);
    for (int y = 0; y < LCD_H; y++) lcd_pixels(black, LCD_W);
    lcd_done();
    cmd(0x29, 0, 0);
}
