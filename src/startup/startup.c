/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "hw.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
int main(void);
void Reset_Handler(void);
void SVC_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void UART4_IRQHandler(void);
void USART1_IRQHandler(void);
void USART3_IRQHandler(void);
void DMA1_Channel1_IRQHandler(void);
void DMA1_Channel6_IRQHandler(void);
void DMA2_Channel3_IRQHandler(void);
void TMR7_GLOBAL_IRQHandler(void);
void ADC1_2_IRQHandler(void);
void Fault_Handler(void);

__attribute__((section(".model_tag0"), used)) const char model_tag0[16] = "RT-950      ";
__attribute__((section(".model_tag1"), used)) const char model_tag1[16] = "RT-950      ";

__attribute__((used)) static void start(void) {
    board_early();
    for (uint32_t *s = &_sidata, *d = &_sdata; d < &_edata;) *d++ = *s++;
    for (uint32_t *d = &_sbss; d < &_ebss;) *d++ = 0;
    REG(0xE000ED08) = 0x08003000;                            /* VTOR */
    REG(0xE000ED88) |= 0xF << 20;                            /* FPU */
    __asm volatile("dsb\n isb");
    main();
}

/* Entered by a jump from the bootloader, not a reset. */
__attribute__((naked, noreturn)) void Reset_Handler(void) {
    __asm volatile("cpsid i\n movs r0, #0\n msr control, r0\n isb\n ldr r0, =_estack\n msr msp, r0\n b start");
}

#define F Fault_Handler
#define F8 F, F, F, F, F, F, F, F
typedef void (*vec)(void);
__attribute__((section(".vectors"), used)) const vec vectors[16 + 96] = {
    (vec)&_estack, Reset_Handler, F, F, F, F, F, 0, 0, 0, 0, SVC_Handler, F, 0, PendSV_Handler, SysTick_Handler,
    F8, F, F, F, DMA1_Channel1_IRQHandler, F, F, F, F, DMA1_Channel6_IRQHandler, F, ADC1_2_IRQHandler, F, F, F, F, F, F8, F, F, F, F, F, USART1_IRQHandler, F, USART3_IRQHandler, F8, F, F, F, F, UART4_IRQHandler, F, F, TMR7_GLOBAL_IRQHandler, F, F, DMA2_Channel3_IRQHandler, F, F, F, F, F, F8, F8, F8, F8,
};
