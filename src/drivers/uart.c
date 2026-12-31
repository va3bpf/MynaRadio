/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stream_buffer.h"

#define STS(u)   REG((u)->base + 0x00)
#define DT(u)    REG((u)->base + 0x04)
#define BAUDR(u) REG((u)->base + 0x08)
#define CTRL1(u) REG((u)->base + 0x0C)
#define CTRL3(u) REG((u)->base + 0x14)
#define TDBEIEN  (1u << 7)
#define TXSIZE   1024u
/* The cable's bytes go into a ring by DMA2's channel 5: an interrupt for each comes too late above 115200 baud while DMR is
   received (drivers/size.c keeps them all off for 0.1 ms). */
#define DMA2(o)  REG(0x40020400 + (o))
#define RXRING   2048u
static uint8_t *ring;
static volatile uint32_t taken, seen;                        /* places in the ring: read, looked at for the way out */
static uint32_t came(void) { return (RXRING - DMA2(0x5C)) % RXRING; }

static struct uart {
    uint32_t base;
    uint8_t irq;
    pin_t tx, rx;
    uint8_t burst, gap_ms;                                   /* send this many, then rest; 0: no pacing */
    StreamBufferHandle_t in;
    volatile uint32_t put, got;
    uint32_t match, sent;
    uint8_t buf[TXSIZE];
} U[2] = {
    [UART_CABLE] = {.base = 0x40004C00, .irq = 52, .tx = PIN(GPIOC, 10), .rx = PIN(GPIOC, 11)},
    [UART_BT] = {.base = 0x40013800, .irq = 37, .tx = PIN(GPIOA, 9), .rx = PIN(GPIOA, 10)},
};
volatile uint32_t uart_rx_lost[2];
struct uart_stat uart_stat[2];

/* The way out that needs no task: this string on either port resets the radio, from the interrupt or the tick. */
static const char RESCUE[] = "@@BT9000-RESET@@";

void uart_set_baud(int port, uint32_t baud) {
    uint32_t apb = SystemCoreClock == CPU_MHZ * 1000000u ? 60000000 : SystemCoreClock;
    BAUDR(&U[port]) = (apb + baud / 2) / baud;
}

void uart_set_pace(int port, uint8_t burst, uint8_t gap_ms) { U[port].burst = burst; U[port].gap_ms = gap_ms; }

void uart_init(int port, uint32_t baud) {
    struct uart *u = &U[port];
    if (port == UART_BT && !u->in) u->in = xStreamBufferCreate(512, 1);
    if (port == UART_CABLE) CRM_APB1EN |= 1u << 19; else CRM_APB2EN |= 1u << 14;
    CTRL1(u) = 0;
    pin_mode(u->rx, M_PULLUP);
    pin_hi(u->tx);
    pin_mode(u->tx, M_AF);
    uart_set_baud(port, baud);
    if (port == UART_CABLE) {
        if (!ring) ring = pvPortMalloc(RXRING);
        REG(0x40021014) |= 2;                                /* DMA2 */
        DMA2(0x58) = 0;
        DMA2(0xA0) = 0x67u << 24 | 0x05u << 16;              /* whose requests: channel 4 TMR7 and 3 DAC1 as they are without this (dac.c), */
        DMA2(0xA4) = 1u << 24 | 0x1F;                        /* 5 UART4's receiver */
        DMA2(0x5C) = RXRING; DMA2(0x60) = (uint32_t)&DT(u); DMA2(0x64) = (uint32_t)ring;
        DMA2(0x58) = 3u << 12 | 1u << 7 | 1u << 5 | 1;       /* round and round */
        taken = seen = 0;
        CTRL3(u) = 1u << 6;
    }
    CTRL1(u) = (1u << 13) | (port == UART_BT ? 1u << 5 : 0) | (1u << 3) | (1u << 2);
    *(volatile uint8_t *)(0xE000E400 + u->irq) = 0x60;
    REG(0xE000E100 + 4 * (u->irq / 32)) = 1u << (u->irq % 32);
}

static void look(struct uart *u, uint8_t b) {
    struct uart_stat *t = &uart_stat[u - U];
    t->last[t->rx++ % 32] = b;
    u->match = b == (uint8_t)RESCUE[u->match] ? u->match + 1 : b == '@' ? (u->match == 2 ? 2 : 1) : 0;
    if (u->match == sizeof RESCUE - 1) sys_reset();
}
void vApplicationTickHook(void) {                            /* 92 of them in a ms at most */
    if (ring) for (uint32_t to = came(); seen != to; seen = (seen + 1) % RXRING) look(&U[UART_CABLE], ring[seen]);
}

static void isr(int port) {
    struct uart *u = &U[port];
    BaseType_t woke = pdFALSE;
    uint32_t s = STS(u);
    if (port == UART_BT && s & ((1u << 5) | (1u << 3))) {
        uint8_t b = (uint8_t)DT(u);
        if (s & (1u << 3)) uart_rx_lost[port]++;
        if (s & 6) uart_stat[port].bad++;
        look(u, b);
        if (xStreamBufferSendFromISR(u->in, &b, 1, &woke) != 1) uart_rx_lost[port]++;
    }
    if ((CTRL1(u) & TDBEIEN) && (STS(u) & (1u << 7))) {
        if (u->got != u->put) { DT(u) = u->buf[u->got % TXSIZE]; u->got++; uart_stat[port].tx++; }
        else CTRL1(u) &= ~TDBEIEN;
    }
    portYIELD_FROM_ISR(woke);
}
void UART4_IRQHandler(void);
void USART1_IRQHandler(void);
void UART4_IRQHandler(void) { isr(UART_CABLE); }
void USART1_IRQHandler(void) { isr(UART_BT); }

size_t uart_read(int port, uint8_t *buf, size_t n, uint32_t wait_ms) {
    if (port == UART_CABLE) {
        for (TickType_t from = xTaskGetTickCount(); taken == came(); vTaskDelay(1)) if (xTaskGetTickCount() - from >= pdMS_TO_TICKS(wait_ms)) return 0;
        size_t k = 0;
        for (uint32_t to = came(); k < n && taken != to; taken = (taken + 1) % RXRING) buf[k++] = ring[taken];
        return k;
    }
    return xStreamBufferReceive(U[port].in, buf, n, pdMS_TO_TICKS(wait_ms));
}

void uart_flush(int port) {
    struct uart *u = &U[port];
    while (u->got != u->put) vTaskDelay(1);
    while (!(STS(u) & (1u << 6))) vTaskDelay(1);
}

void uart_write(int port, const void *buf, size_t n) {       /* one writer a port: its monitor task */
    struct uart *u = &U[port];
    const uint8_t *p = buf;
    while (n--) {
        while (u->put - u->got >= TXSIZE) vTaskDelay(1);
        u->buf[u->put % TXSIZE] = *p++;
        __asm volatile("dmb");
        u->put++;
        if (!(CTRL1(u) & TDBEIEN)) { taskENTER_CRITICAL(); CTRL1(u) |= TDBEIEN; taskEXIT_CRITICAL(); }
        if (u->burst && ++u->sent >= u->burst) { u->sent = 0; uart_flush(port); vTaskDelay(u->gap_ms); }
    }
}
