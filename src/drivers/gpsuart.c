/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The GPS module: power by PA8 (low: on), 9600 baud to PB11, USART3. Nothing is sent to it: PB10 stays an input. */
#include "hw.h"
#include "FreeRTOS.h"

#define U(o) REG(0x40004800 + (o))
#define RING 512u                                             /* half a second */
static struct gps_ring { volatile uint32_t put; uint32_t got; uint8_t b[RING]; } *ring;

void gps_power(bool on) {
    if (on == gps_powered()) return;
    if (on) {
        if (!ring && !(ring = pvPortMalloc(sizeof *ring))) return;
        ring->put = ring->got = 0;
        CRM_APB1EN |= 1u << 18;
        pin_mode(PIN(GPIOB, 11), M_PULLUP); pin_hi(PIN(GPIOB, 11));
        U(0x08) = 60000000 / 9600;
        U(0x0C) = 1u << 13 | 1u << 5 | 1u << 2;
        *(volatile uint8_t *)(0xE000E400 + 39) = 0x60;
        REG(0xE000E104) = 1u << 7;
    } else {
        U(0x0C) = 0;
        pin_mode(PIN(GPIOB, 11), M_FLOAT);
    }
    pin_wr(P_GPS_OFF, !on);
}
bool gps_powered(void) { return !(GPIO_ODT(PIN_PORT(P_GPS_OFF)) & PIN_BIT(P_GPS_OFF)); }

void USART3_IRQHandler(void);
void USART3_IRQHandler(void) {
    uint32_t s = U(0);
    uint8_t c = (uint8_t)U(4);                                /* takes the flags away, too */
    if (s & 1u << 5) { ring->b[ring->put % RING] = c; ring->put++; }
}
int gps_read(void) {
    if (!ring || ring->got == ring->put) return -1;
    if (ring->put - ring->got > RING) ring->got = ring->put - RING;
    return ring->b[ring->got++ % RING];
}
int gps_last(uint32_t back) { return ring && back < RING && back < ring->put ? ring->b[(ring->put - 1 - back) % RING] : -1; }
