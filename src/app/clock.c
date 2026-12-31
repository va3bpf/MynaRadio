/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The time. No crystal runs while the radio is off, so it begins unknown; it survives a reset in the memory that nothing clears. */
#include "app.h"

#define MAGIC 0x54494D45u
__attribute__((section(".keep"))) static struct { uint32_t utc, check; TickType_t at; } now;      /* `at`: the tick at which it was utc */

static void put(uint32_t utc, TickType_t at) { now.utc = utc; now.check = utc ^ MAGIC; now.at = at; }
void clock_init(void) { if (now.check != (now.utc ^ MAGIC) || reset_cause & 2) now.utc = 0; if (now.utc) now.utc++; put(now.utc, 0); }     /* the bootloader's second */
void clock_set(uint32_t utc) { taskENTER_CRITICAL(); put(utc, xTaskGetTickCount()); taskEXIT_CRITICAL(); }
uint32_t clock_utc(void) {
    taskENTER_CRITICAL();
    if (now.utc) { uint32_t s = (xTaskGetTickCount() - now.at) / 1000; if (s) put(now.utc + s, now.at + s * 1000); }
    uint32_t t = now.utc;
    taskEXIT_CRITICAL();
    return t;
}
