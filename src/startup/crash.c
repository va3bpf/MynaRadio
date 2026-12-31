/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"

#define MAGIC 0xC4A5B900u
__attribute__((section(".keep"))) static struct crash keep;
struct crash last_crash;
uint32_t reset_cause;

void crash_init(void) {
    reset_cause = CRM_CTRLSTS >> 26;
    CRM_CTRLSTS |= 1u << 24;
    if (keep.magic == MAGIC && !(reset_cause & 2)) last_crash = keep;
    last_crash.what[sizeof last_crash.what - 1] = 0;
    keep.magic = 0;
}

void crash_now(uint32_t kind, uint32_t pc, uint32_t lr, const char *what) {
    __asm volatile("cpsid i");
    board_early();                                           /* RF off first */
    keep.kind = kind; keep.pc = pc; keep.lr = lr;
    keep.cfsr = REG(0xE000ED28);
    keep.count = last_crash.count + 1;
    strncpy(keep.what, what, sizeof keep.what - 1);
    keep.what[sizeof keep.what - 1] = 0;
    keep.magic = MAGIC;
    sys_reset();
}

__attribute__((used)) static void fault_c(uint32_t *sp) { crash_now(CRASH_FAULT, sp[6], sp[5], "fault"); }
void Fault_Handler(void);
__attribute__((naked)) void Fault_Handler(void) {
    __asm volatile("tst lr, #4\n ite eq\n mrseq r0, msp\n mrsne r0, psp\n b fault_c");
}

void rtos_assert(const char *file, int line) {
    const char *s = strrchr(file, '/');
    crash_now(CRASH_ASSERT, (uint32_t)line, (uint32_t)__builtin_return_address(0), s ? s + 1 : file);
}
void vApplicationStackOverflowHook(TaskHandle_t t, char *name) { (void)t; crash_now(CRASH_STACK, 0, 0, name); }
void vApplicationMallocFailedHook(void) { crash_now(CRASH_MALLOC, 0, (uint32_t)__builtin_return_address(0), "malloc"); }
