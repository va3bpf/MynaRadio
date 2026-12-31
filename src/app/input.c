/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include "app.h"
#include "tx.h"

volatile uint32_t keys_down, keys_test;                      /* keys_test: held by the cable */

static uint32_t scan(void) {
    static const pin_t drive[4] = {PIN(GPIOC, 0), PIN(GPIOC, 1), PIN(GPIOC, 2), PIN(GPIOC, 3)};
    static const pin_t sense[4] = {PIN(GPIOD, 7), PIN(GPIOD, 6), PIN(GPIOD, 5), PIN(GPIOD, 4)};
    static const pin_t direct[5] = {PIN(GPIOE, 5), PIN(GPIOA, 12), PIN(GPIOE, 3), PIN(GPIOE, 2), PIN(GPIOE, 6)};
    static bool ready;
    if (!ready) {
        for (int i = 0; i < 4; i++) { pin_hi(drive[i]); pin_mode(drive[i], M_OUT_OD); pin_mode(sense[i], M_PULLUP); }
        for (int i = 0; i < 5; i++) pin_mode(direct[i], M_PULLUP);
        ready = true;
        delay_us(20);
    }
    /* The 1 4 7 * keys pull their column down whatever is driven, and hide the others in it. */
    uint32_t v = keys_test, low = 0;
    for (int s = 0; s < 4; s++) if (!pin_rd(sense[s])) low |= 1u << s;
    v |= low << KEY_1;
    for (int d = 0; d < 4; d++) {
        pin_lo(drive[d]);
        delay_us(20);
        for (int s = 0; s < 4; s++) if (!(low >> s & 1) && !pin_rd(sense[s])) v |= 1u << (d * 4 + s);
        pin_hi(drive[d]);
        delay_us(20);                                        /* the pull-ups are slow: else the next row sees this key too */
    }
    for (int i = 0; i < 5; i++) if (!pin_rd(direct[i])) v |= 1u << (16 + i);
    return v;
}

volatile int knob_steps;
volatile uint32_t knob_clicks, key_presses;

/* Two changes a click: it rests with both pins high and, at the next click, both low. If a fast turn hides the change
   between, it goes on the way it went. */
static void knob(void) {
    static const int8_t way[16] = {0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0};
    static int was = -1, sum, dir;
    int now = pin_rd(P_KNOB_B) << 1 | pin_rd(P_KNOB_A);     /* this way round, clockwise is up */
    if (was < 0 || now == was) { was = now; return; }
    sum += (was ^ now) == 3 ? 2 * dir : way[was << 2 | now];
    was = now;
    if (now != 0 && now != 3) return;
    if (sum >= 2 || sum <= -2) {
        dir = sum > 0 ? 1 : -1;
        knob_clicks++;
        knob_turn(dir);
    }
    sum = 0;
}
/* Counted, not queued: none is lost while the UI draws or tunes. */
void knob_turn(int n) {
    __atomic_add_fetch(&knob_steps, n, __ATOMIC_RELAXED);
    xQueueSend(ui_queue, &((struct event){EV_KNOB, 0}), 0);
}

void input_task(void *arg) {
    (void)arg;
    uint32_t last = 0, same = 0, off = 0;
    bool seen_on = false;
    pin_mode(P_KNOB_A, M_PULLUP);
    pin_mode(P_KNOB_B, M_PULLUP);
    for (uint32_t n = 0; ; n++) {
        beat_now(BEAT_INPUT);
        knob();
        exciter_check();
        vTaskDelay(2);
        if (n % 5) continue;
        uint32_t v = scan();
        same = v == last ? same + 1 : 0;
        if (same >= (keys_down & ~v ? 5u : 2u)) {            /* down after 20 ms without a change, up after 50 */
            uint32_t diff = v ^ keys_down;
            keys_down = v;
            for (uint8_t k = 0; diff; k++, diff >>= 1)
                if (diff & 1) { if (v >> k & 1) key_presses++; xQueueSend(ui_queue, &((struct event){v >> k & 1 ? EV_KEY_DOWN : EV_KEY_UP, k}), 0); }
        }
        last = v;
        /* The power switch: the radio holds its own power, so the firmware must let go. */
        if (!pin_rd(P_POWER_SW)) { seen_on = true; off = 0; }
        else if (seen_on && ++off >= 6) power_off();
    }
}
