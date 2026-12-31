/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The receiver: which chip, which antenna path, where it is tuned. It never raises a transmit path: drivers/tx.c alone does, for a talk (talk.c). */
#include "app.h"
#include "semphr.h"

struct radio radio = {.chip = -1};
static SemaphoreHandle_t lock;

void radio_init(void) { lock = xSemaphoreCreateMutex(); }

/* Chip 0 behind the VHF front end up to 300 MHz, chip 1 behind the UHF one above. HF (relay, SI4732) comes later. */
static int chip_for(uint32_t hz) {
    if (hz < 108000000 || hz > 660000000) return -1;
    return hz >= 300000000;
}

static void path(int chip) {                                 /* break before make */
    pin_wr(chip == 1 ? P_VHF_RX : P_UHF_RX, false);
    if (chip < 0) pin_lo(P_VHF_RX);
    else pin_hi(chip ? P_UHF_RX : P_VHF_RX);
}

bool radio_tune(uint32_t hz, enum bk_mode m) {
    int c = chip_for(hz);
    if (c < 0 || m >= BK_MODES) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (radio.chip == !c) bk_off(!c);
    path(c);
    bk_rx(c, hz, m, true);
    radio = (struct radio){c, hz, m};
    xSemaphoreGive(lock);
    return true;
}

void radio_off(void) {
    xSemaphoreTake(lock, portMAX_DELAY);
    if (radio.chip >= 0) bk_off(radio.chip);
    path(-1);
    radio.chip = -1;
    xSemaphoreGive(lock);
}

bool radio_step(uint32_t hz) {                               /* for a sweep: the same chip and mode elsewhere */
    bool ok = false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (radio.chip >= 0 && chip_for(hz) == radio.chip) { bk_retune(radio.chip, hz); radio.hz = hz; ok = true; }
    xSemaphoreGive(lock);
    return ok;
}
