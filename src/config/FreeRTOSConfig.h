/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
#include <stdint.h>
extern uint32_t SystemCoreClock;
void rtos_assert(const char *file, int line);
#define configCPU_CLOCK_HZ                 (SystemCoreClock)
#define configTICK_RATE_HZ                 1000
#define configTICK_TYPE_WIDTH_IN_BITS      TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION               1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configMAX_PRIORITIES               8
#define configMINIMAL_STACK_SIZE           128
#define configMAX_TASK_NAME_LEN            12
#define configTOTAL_HEAP_SIZE              (19 * 1024 + 640)
#define configSUPPORT_DYNAMIC_ALLOCATION   1
#define configSUPPORT_STATIC_ALLOCATION    1
#define configUSE_MUTEXES                  1
#define configUSE_TASK_NOTIFICATIONS       1
#define configUSE_TIMERS                   0
#define configUSE_IDLE_HOOK                0
#define configUSE_TICK_HOOK                1
#define configUSE_TRACE_FACILITY           1
#define configCHECK_FOR_STACK_OVERFLOW     2
#define configUSE_MALLOC_FAILED_HOOK       1
#define configPRIO_BITS                    4
#define configKERNEL_INTERRUPT_PRIORITY    0xF0
#define configMAX_SYSCALL_INTERRUPT_PRIORITY 0x50
#define configASSERT(x) do { if (!(x)) rtos_assert(__FILE__, __LINE__); } while (0)
#define INCLUDE_vTaskDelay                 1
#define INCLUDE_vTaskDelete 1
#define INCLUDE_xTaskDelayUntil            1
#define INCLUDE_vTaskSuspend               1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetSchedulerState     1
#define vPortSVCHandler    SVC_Handler
#define xPortPendSVHandler PendSV_Handler
#define xPortSysTickHandler SysTick_Handler
