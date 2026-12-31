/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "app.h"

QueueHandle_t ui_queue;
volatile TickType_t beat[BEAT_COUNT];

void vApplicationGetIdleTaskMemory(StaticTask_t **t, StackType_t **s, uint32_t *n) {
    static StaticTask_t task;
    static StackType_t stack[configMINIMAL_STACK_SIZE];
    *t = &task; *s = stack; *n = configMINIMAL_STACK_SIZE;
}

int main(void) {
    crash_init();
    clock_init();
    board_init();
    uart_init(UART_CABLE, 115200);
    spiflash_init();
    bk_init();
    radio_init();
    ui_queue = xQueueCreate(16, sizeof(struct event));
    /* The monitor outranks the rest, so a busy loop elsewhere can't take the cable away. */
    xTaskCreate(monitor_task, "monitor", 768, 0, 6, 0);
    xTaskCreate(dsp_task, "dsp", 1440, 0, 5, 0);                 /* NXDN's and M17's frames and Codec 2 take 4 KB */
    xTaskCreate(bt_task, "bt", 640, 0, 3, 0);
    xTaskCreate(input_task, "input", 256, 0, 4, 0);
    xTaskCreate(ui_task, "ui", 768, 0, 2, 0);
    vTaskStartScheduler();
    crash_now(CRASH_ASSERT, 0, 0, "scheduler returned");
}
