/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The console, one task for the cable and one for Bluetooth, each with its own state so neither can hold up the other:
   what tools/radio.py drives. A request is one line, "SEQ command args"; the answer is any
   number of text lines and then "=SEQ OK" or "=SEQ ERR why". `dump` sends "#LEN CRC32" and LEN raw bytes per chunk. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "app.h"
#include "si4732.h"
#include "tx.h"
#include "dmr_size.h"
#include "modes_rx.h"
#include "ctcss.h"
#include "build_id.h"
#include "res.h"
#include "ids.h"

struct con { int port; uint32_t rest; size_t size; uint8_t *chunk; };   /* rest: the baud rate it goes back to */

static volatile bool bt_want;                                 /* Bluetooth is off until `bt 1` on the cable */

static void out(const struct con *k, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void out(const struct con *k, const char *fmt, ...) {
    char s[128];
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(s, sizeof s - 1, fmt, a);
    va_end(a);
    if (n > (int)sizeof s - 2) n = sizeof s - 2;
    s[n++] = '\n';
    uart_write(k->port, s, n);
}

static uint32_t crc32_on(uint32_t c, const uint8_t *p, size_t n) {
    while (n--) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & -(c & 1)); }
    return c;
}
static uint32_t crc32(const uint8_t *p, size_t n) { return ~crc32_on(~0u, p, n); }

/* The cable's task feeds the watchdog, while every other task shows signs of life. */
static void alive(const struct con *k) {
    if (k->port == UART_BT) { beat_now(BEAT_BT); return; }
    TickType_t now = xTaskGetTickCount();
    for (int i = 0; i < BEAT_COUNT; i++) if (now - beat[i] > 3000) return;
    wdt_feed();
}

static const char *get(uint8_t *chunk, const char *what, uint32_t addr, uint32_t n) {
    if (!strcmp(what, "spi")) {
        if (addr >= 0x1000000 || n > 0x1000000 - addr) return "range";
        spiflash_read(addr, chunk, n);
    } else if (!strcmp(what, "mem")) {                       /* only what can be read without a fault */
        bool flash = addr >= 0x08000000 && addr < 0x08100000 && n <= 0x08100000 - addr;
        bool ram = addr >= 0x20000000 && addr < 0x20018000 && n <= 0x20018000 - addr;
        if (!flash && !ram) return "range";
        memcpy(chunk, (const void *)addr, n);
    } else return "spi or mem";
    return 0;
}

static const char *dump(const struct con *k, char *what, uint32_t addr, uint32_t len) {
    while (len) {
        uint32_t n = len < k->size ? len : k->size;
        const char *e = get(k->chunk, what, addr, n);
        if (e) return e;
        out(k, "#%lu %08lX", (unsigned long)n, (unsigned long)crc32(k->chunk, n));
        uart_write(k->port, k->chunk, n);
        addr += n; len -= n;
        alive(k);
    }
    return 0;
}

/* N blocks of receiver audio as dump chunks, two 12-bit samples in 3 bytes: 72 KB/s, so the cable must run at 921600. */
static const char *rec(const struct con *k, uint32_t blocks) {
    static uint16_t s[ADC_BLOCK];
    const char *e = 0;
    if (k->size < ADC_BLOCK * 3 / 2) return "cable only";
    adc_start();
    for (uint32_t n = 0; n < blocks && !e; n++) {
        if (!adc_block(n, s)) { e = "samples lost"; break; }
        uint8_t *p = k->chunk;
        for (int i = 0; i < ADC_BLOCK; i += 2, p += 3) {
            uint32_t w = s[i] | (uint32_t)s[i + 1] << 12;
            p[0] = (uint8_t)w; p[1] = (uint8_t)(w >> 8); p[2] = (uint8_t)(w >> 16);
        }
        out(k, "#%u %08lX", ADC_BLOCK * 3 / 2, (unsigned long)crc32(k->chunk, ADC_BLOCK * 3 / 2));
        uart_write(k->port, k->chunk, ADC_BLOCK * 3 / 2);
        alive(k);
    }
    adc_stop();
    return e;
}

/* How loud the ADC's pin is from about 300 Hz to 3 kHz, every 107 ms, hundredths of an ADC step rms: `ears N`. */
static const char *ears(const struct con *k, uint32_t windows) {
    uint16_t *s = (uint16_t *)k->chunk;
    if (k->size < ADC_BLOCK * 2) return "cable only";
    float low = 0, slow = 0, sum = 0;
    adc_start();
    for (uint32_t n = 0; n < windows * 10; n++) {
        if (!adc_block(n, s)) { adc_stop(); return "samples lost"; }
        for (int i = 0; i < ADC_BLOCK; i++) { low += ((float)s[i] - low) * .33f; slow += (low - slow) * .038f; if (n > 9) sum += (low - slow) * (low - slow); }
        if (n % 10 == 9) { if (n > 9) out(k, "%d", (int)(100 * __builtin_sqrtf(sum / (10 * ADC_BLOCK)))); sum = 0; alive(k); }
    }
    adc_stop();
    return 0;
}

/* The speech as decoded, N times 512 samples of 16 bits at 8 kHz, as dump chunks: 16 KB/s. */
static const char *pcm(const struct con *k, uint32_t chunks) {
    if (!dsp.mode) return "not listening";
    uint32_t at = dsp_tapped, have = 0;
    for (TickType_t last = xTaskGetTickCount(); chunks; ) {
        if (dsp_tapped - at > TAP) return "samples lost";
        uint32_t n = dsp_tap(at, (int16_t *)k->chunk + have, 512 - have);
        at += n; have += n;
        if (n) last = xTaskGetTickCount();
        else if (xTaskGetTickCount() - last > 1500) return "no speech";
        if (have < 512) { vTaskDelay(5); alive(k); continue; }
        out(k, "#%u %08lX", 1024, (unsigned long)crc32(k->chunk, 1024));
        uart_write(k->port, k->chunk, 1024);
        have = 0; chunks--;
    }
    return 0;
}

/* 0x6F as the DMA reads it, N times 512 values, as dump chunks: 12.7 KB/s, so at 460800 baud. */
static const char *sizes(const struct con *k, uint32_t chunks) {
    const char *e = 0;
    ui_quiet = 1;
    size_start(radio.chip);
    for (uint32_t at = 0; chunks; at += 512, chunks--) {
        while (size_count - at < 512) { vTaskDelay(2); alive(k); }
        if (size_count - at > SIZE_RING - 64) { e = "values lost"; break; }
        for (int i = 0; i < 512; i++) k->chunk[i] = size_ring[(at + (uint32_t)i) % SIZE_RING];
        out(k, "#%u %08lX", 512, (unsigned long)crc32(k->chunk, 512));
        uart_write(k->port, k->chunk, 512);
    }
    size_stop();
    ui_quiet = 0;
    return e;
}

/* What is on the wire to the amplifier, over N blocks: rms in hundredths of an ADC step. */
static void heard(const struct con *k, uint32_t blocks) {
    dsp.wire_sum = dsp.wire_heard = 0; dsp.wire_n = 0;
    uint32_t from = dsp.blocks;
    while (dsp.mode && dsp.blocks - from < blocks) { vTaskDelay(5); alive(k); }
    float n = dsp.wire_n ? (float)dsp.wire_n : 1;
    out(k, "wire above500 %d rms %d", (int)(__builtin_sqrtf(dsp.wire_heard / n) * 100), (int)(__builtin_sqrtf(dsp.wire_sum / n) * 100));
}

#define streamed size_ring
static void dsp_info(const struct con *k) {
    out(k, "mode %d volume %d muted %d talking %d", dsp.mode, dsp.volume, dsp.muted, dsp.talking);
    out(k, "blocks %lu late %lu load %lu%% max %lu%% vocoder %lu us starved %lu queued %lu least %lu", (unsigned long)dsp.blocks, (unsigned long)dsp.late,
        (unsigned long)(dsp.load / (12800 * CPU_MHZ / 120)), (unsigned long)(dsp.load_max / (12800 * CPU_MHZ / 120)), (unsigned long)(dsp.vocoder_max / CPU_MHZ),
        (unsigned long)dac_starved, (unsigned long)dac_queued(), (unsigned long)dac_least);
    out(k, "wire %s clipped %lu resets %lu slips %lu", dsp.amp ? "amp" : dsp.raw ? "raw" : "clean", (unsigned long)wire_clipped, (unsigned long)wire_resets, (unsigned long)bk_turns_slips);
    extern float echo_more;
    out(k, "gain %d hundredths", (int)(dsp_gain() * 100));
    out(k, "rate %lu echo %d left %d (hundredths) more %d (1e-5)", (unsigned long)dsp.rate, (int)(dsp.echo_heard * 100), (int)(dsp.echo_left * 100), (int)(echo_more * 1e5f));
    if (dsp.mode == DSP_SIZE) {
        out(k, "dropped %lu dbm %d", (unsigned long)dsp.dropped, dsp.dbm);
        uint32_t per = dsp.size.values / 100 * (9452 * CPU_MHZ / 120) + 1;     /* clocks of a hundredth of the time */
        out(k, "size values %lu lost %lu missed %lu load %lu%% bursts %lu each %lu us most %lu us passes %lu paths %lu turned %lu tried %lu", (unsigned long)dsp.size.values, (unsigned long)dsp.size.lost,
            (unsigned long)size_late, (unsigned long)(dsp.size.busy / per), (unsigned long)dsp.size.bursts, (unsigned long)(dsp.size.in_bursts / (dsp.size.bursts + 1) / CPU_MHZ),
            (unsigned long)(dsp.size.most / CPU_MHZ), (unsigned long)dmr_size_stats.passes, (unsigned long)(dmr_size_stats.paths / 140 / (dmr_size_stats.passes + 1)), (unsigned long)dmr_size_stats.turned, (unsigned long)dmr_size_stats.tried);
        out(k, "dmr locked %d syncs %lu lost %lu error %d gain %d", dmr_size_stats.locked, (unsigned long)dmr_size_stats.syncs, (unsigned long)dmr_size_stats.lost,
            (int)(dmr_size_stats.error * 1000), (int)(dmr_size_stats.gain * 100));
    } else if (dsp.mode < DSP_DMR) { out(k, "fm open %d noise %d audio %d squelch %d", fm_rx.open, (int)(fm_rx.noise * 100), (int)fm_rx.audio, fm_rx.squelch);
        out(k, "ctcss %d ratio %d dev %d wanted %d", ctcss_hz[ctcss_tone], (int)ctcss_ratio, (int)ctcss_dev, ctcss_hz[fm_rx.tone]); return; }
    out(k, "speech even %d tilt %d pieces %lu held %lu", (int)dsp.even, (int)(dsp.tilt * 10 + .5f), (unsigned long)dsp.pieces, (unsigned long)dsp.held);
    if (dsp.mode != DSP_SIZE) {
        out(k, "digital syncs %lu lost %lu frames %lu bad %lu dropped %lu error %d", (unsigned long)modes_stats.syncs, (unsigned long)modes_stats.lost, (unsigned long)modes_stats.frames,
            (unsigned long)modes_stats.bad, (unsigned long)modes_stats.dropped, (int)(modes_error() * 1000));
        out(k, "call %lu active %d from '%s' to '%s' code %d rate %d text '%s'", (unsigned long)mode_call.count, mode_call.active, mode_call.from, mode_call.to, mode_call.code, mode_call.rate, mode_call.text);
        return;
    }
    for (int i = 0; i < 2; i++) {
        const struct dmr_slot *s = &dmr_slot[i];
        out(k, "ts%d call %d cc %d dst %lu src %lu calls %lu frames %lu bad %lu fixed %lu", i + 1, s->call, s->cc, (unsigned long)s->lc.dst, (unsigned long)s->lc.src,
            (unsigned long)s->calls, (unsigned long)s->frames, (unsigned long)s->bad, (unsigned long)s->fixed);
        out(k, "ts%d emb %lu/%lu lcs %lu headers %lu ends %lu", i + 1, (unsigned long)s->emb_ok, (unsigned long)(s->emb_ok + s->emb_bad), (unsigned long)s->lcs,
            (unsigned long)s->headers, (unsigned long)s->terminators);
    }
}

static const char *sweep(const struct con *k, uint32_t hz, uint32_t step, uint32_t n) {
    if (radio.chip < 0) return "tune first";
    for (uint32_t i = 0; i < n; i++, hz += step) {
        if (!radio_step(hz)) return "leaves the chip's band";
        vTaskDelay(i ? 12 : 200);                            /* the gain control settles after the jump */
        struct bk_signal s = bk_signal(radio.chip);
        out(k, "%lu %d %u %u %d", (unsigned long)hz, s.dbm, s.noise, s.glitch, s.locked);
        alive(k);
    }
    return 0;
}

static void info(const struct con *k) {
    static const char *const kinds[] = {"none", "fault", "assert", "stack", "malloc"};
    out(k, "fw bt9000 %s", BUILD_ID);
    out(k, "clock %lu", (unsigned long)SystemCoreClock);
    out(k, "uptime_ms %lu", (unsigned long)xTaskGetTickCount());
    out(k, "reset_cause %02lX (1 pin, 2 power, 4 software, 8 watchdog)", (unsigned long)reset_cause);
    out(k, "mcu %08lX flash_kb %lu", (unsigned long)REG(0xE0042000), (unsigned long)(REG(0x1FFFF7E0) & 0xFFFF));
    out(k, "uid %08lX%08lX%08lX", (unsigned long)REG(0x1FFFF7E8), (unsigned long)REG(0x1FFFF7EC), (unsigned long)REG(0x1FFFF7F0));
    out(k, "spi_jedec %06lX", (unsigned long)spiflash_jedec());
    out(k, "bk %04X %04X", bk_read(0, 0), bk_read(1, 0));
    out(k, "heap_free %u min %u", (unsigned)xPortGetFreeHeapSize(), (unsigned)xPortGetMinimumEverFreeHeapSize());
    out(k, "rx_lost %lu bt %lu", (unsigned long)uart_rx_lost[0], (unsigned long)uart_rx_lost[1]);
    out(k, "battery_mv %d percent %u", battery_mv, home.battery);
    out(k, "bt_power %d", (int)!!(GPIO_ODT(PIN_PORT(P_BT_POWER)) & PIN_BIT(P_BT_POWER)));
    out(k, "crash %s pc %08lX lr %08lX cfsr %08lX n %lu %s", kinds[last_crash.kind % 5], (unsigned long)last_crash.pc,
        (unsigned long)last_crash.lr, (unsigned long)last_crash.cfsr, (unsigned long)last_crash.count, last_crash.what);
}

/* ---- fonts, languages, IDs: tools/res.py ---- */
static uint32_t flash_crc(const struct con *k, uint32_t a, uint32_t n) {
    uint32_t c = ~0u;
    for (uint32_t i = 0, m; i < n; i += m) {
        m = n - i < k->size ? n - i : k->size;
        spiflash_read(a + i, k->chunk, m);
        c = crc32_on(c, k->chunk, m);
        if (!(i & 0xFFFF)) { vTaskDelay(1); alive(k); }
    }
    return ~c;
}
/* res ADDRESS CRC32: 4096 bytes for one sector, after "#ready". Whether they got there `sum` tells. */
static const char *res_put(const struct con *k, uint32_t at, uint32_t crc) {
    if (k->size < 512) return "cable only";
    if (at % 4096 || !res_place(at, 4096)) return "not there";
    cable_files = xTaskGetTickCount() | 1;
    bool blank = true;
    for (uint32_t i = 0; i < 4096 && blank; i += 512) { spiflash_read(at + i, k->chunk, 512); for (int j = 0; j < 512; j++) blank &= k->chunk[j] == 0xFF; }
    if (!blank && !spiflash_erase(at)) return "the flash";
    out(k, "#ready");
    uint32_t c = ~0u, n = 0;
    while (n < 4096) {
        size_t got = uart_read(k->port, k->chunk, 256 - n % 256, 1000);
        if (!got) return "cut short";
        c = crc32_on(c, k->chunk, got);
        if (!spiflash_program(at + n, k->chunk, got)) return "the flash";
        n += got;
        alive(k);
    }
    return ~c == crc ? 0 : "CRC";
}

/* put TABLE PAGE CRC32: "#ready" comes back when the 4080 bytes may be sent. The old page counts until all is there and right. */
static const char *put(const struct con *k, uint32_t t, uint32_t page, uint32_t crc) {
    if (k->size < 512) return "cable only";
    cable_put = xTaskGetTickCount();
    const char *e = 0;
    uint32_t c = ~0u, n = 0;
    config_lock(true);
    if (!cp_page_open((enum cp_table)t, page)) e = "no such page, or the flash";
    else out(k, "#ready");
    while (!e && n < CP_CONTENT) {
        size_t got = uart_read(k->port, k->chunk, CP_CONTENT - n < 256 ? CP_CONTENT - n : 256, 1000);
        if (!got) { e = "cut short"; break; }
        c = crc32_on(c, k->chunk, got);
        if (!cp_page_add(k->chunk, got)) e = "the flash";
        n += got;
        alive(k);
    }
    if (!e && ~c != crc) e = "CRC";
    if (!e && !cp_page_close()) e = "the flash";
    config_lock(false);
    return e;
}

static const char *run(const struct con *k, int c, char **v, uint32_t *baud) {
    uint32_t a = c > 1 ? strtoul(v[1], 0, 0) : 0, b = c > 2 ? strtoul(v[2], 0, 0) : 0;
    if (!strcmp(v[0], "ping")) return 0;
    if (!strcmp(v[0], "info")) { info(k); return 0; }
    if (!strcmp(v[0], "tasks")) {
        TaskStatus_t t[10];
        UBaseType_t n = uxTaskGetSystemState(t, 10, 0);
        for (UBaseType_t i = 0; i < n; i++)
            out(k, "%-12s prio %lu stack_free %u", t[i].pcTaskName, (unsigned long)t[i].uxCurrentPriority, (unsigned)t[i].usStackHighWaterMark * 4);
        return 0;
    }
    if (!strcmp(v[0], "screen")) { for (int r = 0; r < BOXES; r++) if (box_text[r][0]) out(k, "%d %s", r, box_text[r]); return 0; }
    if (!strcmp(v[0], "profile") && c == 3 && a < KEY_COUNT) {   /* KEY MS: press it, and then where the UI's task is, each ms: its place and who called */
        TaskStatus_t t[10];
        const uint32_t *const *ui = 0;
        for (UBaseType_t n = uxTaskGetSystemState(t, 10, 0); n--; ) if (!strcmp(t[n].pcTaskName, "ui")) ui = (const uint32_t *const *)t[n].xHandle;
        if (!ui) return "no task";
        xQueueSend(ui_queue, &((struct event){EV_KEY_DOWN, a}), 100);
        xQueueSend(ui_queue, &((struct event){EV_KEY_UP, a}), 100);
        for (uint32_t i = 0; i < b && i < 1000; i++) {
            vTaskDelay(1);
            const uint32_t *s = *ui;                         /* what the switch saved: r4-r11 and the kind, maybe s16-s31, r0-r3, r12, lr, pc */
            s += s[8] & 16 ? 9 : 25;
            out(k, "%lX %lX", (unsigned long)s[6], (unsigned long)s[5]);
        }
        return 0;
    }
    if (!strcmp(v[0], "keys")) { out(k, "%06lX presses %lu clicks %lu", (unsigned long)keys_down, (unsigned long)key_presses, (unsigned long)knob_clicks); return 0; }
    if (!strcmp(v[0], "key") && c == 2 && a < KEY_COUNT) {
        xQueueSend(ui_queue, &((struct event){EV_KEY_DOWN, a}), 100);
        xQueueSend(ui_queue, &((struct event){EV_KEY_UP, a}), 100);
        return 0;
    }
    if (!strcmp(v[0], "knob") && c == 2) { knob_turn(a ? 1 : -1); return 0; }
    if (!strcmp(v[0], "quiet") && c == 2) { ui_quiet = a; return 0; }
    if (!strcmp(v[0], "bench")) {                            /* clocks for 1000 reads: flash near, flash far, RAM */
        static const uint32_t *const where[] = {(const uint32_t *)0x08004000, (const uint32_t *)0x08060000, (const uint32_t *)0x20001000};
        for (int w = 0; w < 3; w++) {
            volatile const uint32_t *p = where[w];
            uint32_t t = REG(0xE0001004);
            for (int i = 0; i < 125; i++, p += 8) { (void)p[0]; (void)p[1]; (void)p[2]; (void)p[3]; (void)p[4]; (void)p[5]; (void)p[6]; (void)p[7]; }
            out(k, "%08lX %lu", (unsigned long)(uintptr_t)where[w], (unsigned long)(REG(0xE0001004) - t));
        }
        return 0;
    }
    if (!strcmp(v[0], "home")) { ui_resume = true; return 0; }
    if (!strcmp(v[0], "light") && c == 1) {                  /* what the two pins do, over 10 ms */
        uint32_t t = REG(0xE0001004), n = 0, on[2] = {0, 0}, edges[2] = {0, 0}; bool was[2] = {pin_rd(P_BACKLIGHT), pin_rd(P_KEYLIGHT)};
        for (; REG(0xE0001004) - t < CPU_MHZ * 10000u; n++) {
            bool now[2] = {pin_rd(P_BACKLIGHT), pin_rd(P_KEYLIGHT)};
            for (int i = 0; i < 2; i++) { on[i] += now[i]; edges[i] += now[i] && !was[i]; was[i] = now[i]; }
        }
        out(k, "screen %lu keys %lu thousandths, %lu %lu periods in 10 ms", (unsigned long)(on[0] * 1000 / n), (unsigned long)(on[1] * 1000 / n), (unsigned long)edges[0], (unsigned long)edges[1]);
        return 0;
    }
    if (!strcmp(v[0], "light") && c == 3) { light_set(a, b); return 0; }     /* the screen's, the keys', thousandths, until they next change */
    if (!strcmp(v[0], "led") && c == 3) { pin_wr(P_LED_RED, a); pin_wr(P_LED_GREEN, b); return 0; }
    if (!strcmp(v[0], "size") && c >= 2) {                   /* HOW TRIM: 0x6F read by the DMA until the ring is full (stops then), the DSP at work beside it */
        if (a == 2) { size_start(radio.chip); return 0; }    /* 2: on until 3 */
        if (a == 3) { out(k, "count %lu missed %lu", (unsigned long)size_count, (unsigned long)size_late); size_stop(); return 0; }
        size_trim = c > 2 ? (int32_t)strtol(v[2], 0, 0) : 0;
        ui_quiet = 1;
        uint32_t t = REG(0xE0001004), late = dsp.late, late2;
        size_start(radio.chip);
        while (size_count < SIZE_RING && REG(0xE0001004) - t < CPU_MHZ * 500000u) vTaskDelay(1);
        size_stop();
        ui_quiet = 0;
        t = REG(0xE0001004) - t; late2 = size_late;
        out(k, "at %lx clocks %lu count %lu missed %lu dsp late %lu load %lu", (unsigned long)size_ring, (unsigned long)t, (unsigned long)size_count, (unsigned long)late2,
            (unsigned long)(dsp.late - late), (unsigned long)(dsp.load / (12800 * CPU_MHZ / 120)));
        return 0;
    }
    if (!strcmp(v[0], "stream") && c == 4 && a < 128) {     /* REG LOW EACH (clocks): its low byte 2048 times on end */
        uint32_t t = bk_stream(radio.chip, (uint8_t)a, streamed, sizeof streamed, b, strtoul(v[3], 0, 0));
        out(k, "at %lx clocks %lu", (unsigned long)streamed, (unsigned long)t);
        return 0;
    }
    if (!strcmp(v[0], "bk") && c == 3 && a < 2 && b < 128) { out(k, "%04X", bk_read(a, b)); return 0; }
    if (!strcmp(v[0], "bk") && c == 4 && a < 2 && b < 128)
        return bk_write_safe(a, b, strtoul(v[3], 0, 0)) ? 0 : "that register could transmit";
    if (!strcmp(v[0], "tune") && c == 3) dsp_rest();
    if (!strcmp(v[0], "tune") && c == 3) return radio_tune(a, b) ? 0 : "108-660 MHz, mode 0 wide, 1 narrow, 2-4 raw";
    if (!strcmp(v[0], "tx") && c >= 2) {                     /* the exciter alone, no power: tx HZ MS [LEVEL]; tx 0; then `bk` for its registers */
        dsp_rest(); vTaskDelay(30); ui_quiet = a ? 1 : 0;
        if (!a) { exciter_off(); return 0; }
        return exciter_on(a >= 300000000, a, c > 2 ? b : 5000, c > 3 ? (uint8_t)strtoul(v[3], 0, 0) : 0, 0) ? 0 : "not locked";
    }
    if (!strcmp(v[0], "txturn") && c == 4) { exciter_turn((int)a & 1, (uint16_t)b, strtoul(v[3], 0, 0)); return 0; }
    if (!strcmp(v[0], "txhold") && c == 2) { exciter_hold((int8_t)strtol(v[1], 0, 0)); return 0; }
    if (!strcmp(v[0], "fmtx") && (c == 4 || c == 5)) return talk_begin(a, 0, b, (int)strtoul(v[3], 0, 0), c > 4 ? strtoul(v[4], 0, 0) : 0) ? 0 : "no";     /* HZ MS MODE [CTCSS, tenths] */
    if (!strcmp(v[0], "fmtest") && c == 3) { if (a > 1500) return "0 to 1500"; tx.tone = (uint16_t)a; tx.mic = (uint8_t)(b & 0x3F); return 0; }     /* 1 kHz on the microphone's wire, this high, 0 the microphone; the sensitivity (36) */
    if (!strcmp(v[0], "talk")) {                             /* talk HZ MS FROM [MODE]; talk 0; talk: how it went */
        extern uint32_t _sbss, _shared_end;
        if (c == 2) { talk.stop = true; return 0; }
        if (c == 4 || c == 5) { talk.from = (uint8_t)strtoul(v[3], 0, 0); return talk_begin(a, 0, b, c > 4 ? (int)strtoul(v[4], 0, 0) : MODE_DMR, 0) ? 0 : "no"; }
        out(k, "stack_left talk %lu", (unsigned long)talk.stack);
        out(k, "power_mw %u drive %u", talk.power, talk.drive);
        out(k, "state %d bursts %lu frames %lu starved %lu lost %lu", talk.state, (unsigned long)talk.bursts, (unsigned long)talk.frames, (unsigned long)talk.starved, (unsigned long)talk.lost);
        out(k, "encode_us %lu step_max_ns %lu rms %d peak %d level %d shared %u", (unsigned long)(talk.longest / CPU_MHZ), (unsigned long)(tx.longest * 1000 / CPU_MHZ), (int)talk.rms, (int)talk.peak, (int)(talk.level * 100),
            (unsigned)((uint32_t)&_shared_end - (uint32_t)&_sbss));
        return 0;
    }
    if (!strcmp(v[0], "hold") && c == 2) { keys_test = a < KEY_COUNT ? 1u << a : 0; return 0; }     /* a key kept down; 99 none */
    if (!strcmp(v[0], "talkto") && c == 4) { talk.dst = a; talk.src = b; talk.cc = (uint16_t)strtoul(v[3], 0, 0); return 0; }     /* TG ID CODE */
    if (!strcmp(v[0], "power") && c == 2) { if (a && a != 50) return "0 or 50 mW"; talk.power = (uint16_t)a; return 0; }
    if (!strcmp(v[0], "drive") && c == 2) { if (a > TX_DRIVE_MAX) return "too much"; talk.test_drive = (uint16_t)a; exciter_power((uint16_t)a); return 0; }     /* 1/16 of the factory's steps; 0: by the power */
    if (!strcmp(v[0], "micgain") && c == 2) { talk.gain = (float)a * .01f; return 0; }
    if (!strcmp(v[0], "rxoff")) { dsp_rest(); return 0; }
    if (!strcmp(v[0], "rx")) {
        if (radio.chip < 0) return "off";
        struct bk_signal s = bk_signal(radio.chip);
        out(k, "chip %d hz %lu mode %d dbm %d noise %u glitch %u locked %d", radio.chip, (unsigned long)radio.hz, radio.mode,
            s.dbm, s.noise, s.glitch, s.locked);
        return 0;
    }
    if (!strcmp(v[0], "sweep") && c == 4) return sweep(k, a, b, strtoul(v[3], 0, 0));
    if (!strcmp(v[0], "rec") && c == 2) return dsp.mode ? "listening: tune first" : rec(k, a);
    if (!strcmp(v[0], "ears") && c == 2) return dsp.mode ? "listening" : ears(k, a);
    if (!strcmp(v[0], "listen") && c == 3) { if (b >= MODE_FM && b < DSP_COUNT && b != DSP_SIZE) settings.ch[0].mode = (uint8_t)b; settings.ch[0].hz = a; return listen(a, b) ? 0 : "108-660 MHz, mode 1 FM, 2 wide FM, 3 DMR, 5 P25, 6 YSF, 7 NXDN48, 8 NXDN96, 9 D-STAR, 10 M17"; }
    if (!strcmp(v[0], "dsp") && c == 1) { dsp_info(k); return 0; }
    if (!strcmp(v[0], "volume") && c == 2 && a < DSP_VOLUMES) { dsp.volume = a; return 0; }
    if (!strcmp(v[0], "mute") && c == 2) { dsp.muted = a; return 0; }
    if (!strcmp(v[0], "squelch") && c == 2 && a < 10) { fm_rx.squelch = a; return 0; }
    if (!strcmp(v[0], "tone") && c == 2 && a <= CTCSS_TONES) { fm_rx.tone = (int)a; return 0; }
    if (!strcmp(v[0], "gate") && c == 2) { dsp.ungated = !a; return 0; }    /* the speaker cut in the pauses of DMR speech */
    if (!strcmp(v[0], "even") && c == 2 && a >= 500 && a <= 8000) { dsp.even = (float)a; return 0; }    /* DMR speech: its rms */
    if (!strcmp(v[0], "gather") && c == 3 && a >= 160 && a <= 960 && b <= 9) { dsp.gather = (uint16_t)a; dsp.wait = (uint8_t)b; dac_least = 9999; return 0; }     /* samples, 10 ms */
    if (!strcmp(v[0], "hammer") && c == 2) {                 /* a register A times on end, as fast as it goes: does the reading of 0x6F stand it */
        for (uint32_t i = 0; i < a; i++) { bk_dbm(radio.chip); if (i % 16 == 0) { vTaskDelay(1); alive(k); } }
        out(k, "count %lu missed %lu", (unsigned long)size_count, (unsigned long)size_late);
        return 0;
    }
    if (!strcmp(v[0], "tilt") && c == 2 && a <= 9) { dsp.tilt = (float)a * .1f; return 0; }              /* ... and the low tones out, tenths */
    if (!strcmp(v[0], "learn")) { dsp.learn = true; return 0; }
    if (!strcmp(v[0], "slot") && c == 2 && a < 3) { dsp.slot_wanted = a; return 0; }
    if (!strcmp(v[0], "sizes") && c == 2) return sizes(k, a);
    if (!strcmp(v[0], "pcm") && c == 2) return pcm(k, a);
    if (!strcmp(v[0], "frames") && c == 1) {                 /* the last voice frames: number, slot, good, 9 bytes */
        uint32_t end = dsp.logged;
        for (uint32_t i = end > FRAME_LOG ? end - FRAME_LOG : 0; i < end; i++) {
            const struct dmr_frame_log *l = &dsp.log[i % FRAME_LOG];
            out(k, "%lu %d %d %02X%02X%02X%02X%02X%02X%02X%02X%02X", (unsigned long)i, l->slot, l->good, l->f[0], l->f[1], l->f[2], l->f[3], l->f[4], l->f[5], l->f[6], l->f[7], l->f[8]);
            alive(k);
        }
        return 0;
    }
    if (!strcmp(v[0], "dac") && c == 3) {                    /* a tone on DAC1, the amplifier as it is (off): `rec` tells who hears it */
        if (dsp.mode) return "listening";
        if (a) dac_tone(a, b); else dac_stop();
        return 0;
    }
    if (!strcmp(v[0], "dacnoise") && c == 3 && b) { if (dsp.mode) return "listening"; dac_noise(a, (int32_t)b); return 0; }
    if (!strcmp(v[0], "both") && c == 2) { dsp.both = a; return 0; }
    if (!strcmp(v[0], "wire") && c == 2) { dsp.raw = !a; return 0; }      /* 0: the raw signal stays beside the speech; from the next listen */
    if (!strcmp(v[0], "way") && (c == 3 || c == 4) && b) {               /* noise to the DAC in the loop's own timing, the loop open; then read heard and played */
        if (dsp.mode) return "listening";
        dac_queue_noise(a, (int32_t)b);
        wire_start(c == 4 ? (int)strtoul(v[3], 0, 0) % 4 : WIRE_OPEN);
        vTaskDelay(150);
        wire_stop();
        out(k, "blocks %lu", (unsigned long)wire_next());
        return 0;
    }
    if (!strcmp(v[0], "si") && c >= 3) {                     /* si ANSWER BYTE ...: a command to the broadcast receiver while its page is open; so many bytes back */
        uint8_t q[8], r[16] = {0};
        int n = 0;
        for (; n < 8 && n + 2 < c; n++) q[n] = (uint8_t)strtoul(v[n + 2], 0, 16);
        if (a > 16 || !si_ask(q, n, r, (int)a)) return "no answer";
        for (uint32_t i = 0; i < a; i++) out(k, "%02X", r[i]);
        return 0;
    }
    if (!strcmp(v[0], "tools") && c == 1) {
        out(k, "tuner on %d fault %d khz %lu hz %u mode %u loading %u rssi %u snr %u valid %d stereo %d groups %lu pi %04X name '%s' text '%s'", tuner.on, tuner.fault, (unsigned long)tuner.khz, tuner.hz, tuner.mode, tuner.loading, tuner.rssi, tuner.snr, tuner.valid, tuner.stereo, (unsigned long)tuner.groups, tuner.rds.pi, tuner.rds.name, tuner.rds.text);
        if (tuner.on && tuner.swept) for (int i = 0; i < TUNER_BARS; i += 15) {      /* dBuV + 1 */
            const uint8_t *b = tuner.more->bars + i;
            out(k, "sweep %lu: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u", (unsigned long)(tuner.from + (uint32_t)i * tuner.each), b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14]);
        }
        out(k, "aprs hz %lu good %lu bad %lu stations %d last '%s' '%s'", (unsigned long)aprs.hz, (unsigned long)aprs_good, (unsigned long)aprs_bad, aprs.count, aprs.count ? aprs.heard[0].call : "", aprs.count ? aprs.heard[0].text : "");
        out(k, "sats %d done %d open %d here %d shown %lu off %d", sats.count, sats.done, sats.open, sats.here, (unsigned long)sats.shown, sats.off);
        return 0;
    }
    if (!strcmp(v[0], "aprs") && c == 2) { if (a) aprs.hz = a; else aprs_forget(); return 0; }      /* where PTT sends the beacon, while the page is open: for the bench */
    if (!strcmp(v[0], "place") && c == 3) { settings.placed = a || b; settings.latitude = strtol(v[1], 0, 0); settings.longitude = strtol(v[2], 0, 0); return 0; }      /* 1/100000 degree, stored with the next setting that is; 0 0: none */
    if (!strcmp(v[0], "times") && c == 3 && a < 4 && b && b < 1250) { wire_time[a] = (uint16_t)b; return 0; }     /* while not listening */
    if (!strcmp(v[0], "law") && c == 3 && a < 16) { wire_law[a] = (float)(int32_t)b * 1e-7f; return 0; }     /* while not listening */
    if (!strcmp(v[0], "level") && c == 2) {                  /* the same with DMR from 0x6F, which has no ADC at work */
        if (dsp.mode != DSP_SIZE) return "not in that mode";
        uint16_t *x = (uint16_t *)k->chunk;
        float l = 0, h = 0, mid = 0, a1 = 0, b1 = 0; uint32_t n = 0; int low = 4095, high = 0;
        adc_start();
        for (uint32_t i = 0; i < a; i++) {
            adc_part(i, x, ADC_BLOCK / 4);
            for (int j = 0; j < ADC_BLOCK / 4; j++) {
                float s = x[j];
                if (!mid) mid = s;
                mid += (s - mid) * .0004f;                   /* 3 Hz */
                if (x[j] < low) low = x[j];
                if (x[j] > high) high = x[j];
                s -= mid; a1 += (s - a1) * .063f;            /* 500 Hz twice, as dsp.c does */
                float t = s - a1; b1 += (t - b1) * .063f; t -= b1;
                if (i > 4) { l += s * s; h += t * t; n++; }
            }
            alive(k);
        }
        adc_stop();
        out(k, "wire above500 %d rms %d (hundredths) from %d to %d", (int)(__builtin_sqrtf(h / (float)n) * 100), (int)(__builtin_sqrtf(l / (float)n) * 100), low, high);
        return 0;
    }
    if (!strcmp(v[0], "heard") && c == 2) { heard(k, a); return 0; }
    if (!strcmp(v[0], "rawlevel") && c == 2 && a <= 5) { dsp.raw_level = (uint8_t)a; return 0; }
    if (!strcmp(v[0], "tapwire") && c == 2) { dsp.tap_wire = a == 1; dsp.tap_clean = a == 2; return 0; }
    if (!strcmp(v[0], "chop") && c == 2 && (!a || (a >= 1000 && a <= 400000))) { if (dsp.mode) return "listening"; dac_chop(a); return 0; }    /* DAC1 to the wire and to the idle chip in turns */
    if (!strcmp(v[0], "pin") && c == 3) {                    /* the audio switches, for finding out what they do; no RF path among them */
        static const struct { const char *name; pin_t p; } pins[] = {{"pa15", PIN(GPIOA, 15)}, {"pc9", PIN(GPIOC, 9)}, {"pe9", PIN(GPIOE, 9)}, {"pe1", PIN(GPIOE, 1)},
            {"pb8", PIN(GPIOB, 8)}, {"pe4", PIN(GPIOE, 4)}, {"pc12", PIN(GPIOC, 12)}};
        for (unsigned i = 0; i < sizeof pins / sizeof *pins; i++) if (!strcmp(v[1], pins[i].name)) { pin_wr(pins[i].p, b); return 0; }
        return "pa15 pc9 pe9 pe1 pb8 pe4 pc12";
    }
    if (!strcmp(v[0], "micline") && c == 2) { pin_wr(PIN(GPIOC, 12), a); return 0; }    /* PC12: DAC1's other way out */
    if (!strcmp(v[0], "adc") && c == 2) { if (a) adc_start(); else adc_stop(); return 0; }   /* does it disturb the receiver */
    if (!strcmp(v[0], "dump") && c == 4) return dump(k, v[1], b, strtoul(v[3], 0, 0));
    if (!strcmp(v[0], "clock") && c >= 2) { if (a < 1767225600) return "UTC, seconds since 1970"; clock_set(a); clock_synced = true; if (c > 2) { int q = (int)strtol(v[2], 0, 0); if (q >= -48 && q <= 56) zone_offered = (int8_t)q; } return 0; }     /* clock UTC [QUARTERS]: the computer's */
    if (!strcmp(v[0], "clock")) { out(k, "utc %lu offset %d synced %d", (unsigned long)clock_utc(), home.offset, clock_synced); return 0; }
    if (!strcmp(v[0], "gps") && c == 2 && a <= 2) { gps_test = (uint8_t)a; return 0; }
    if (!strcmp(v[0], "gps")) {                              /* and the last half second of what the module said */
        const struct gps *g = home.gps;
        char s[65];
        out(k, "power %d fix %d used %d seen %d good %lu bad %lu utc %lu", gps_powered(), g->fix, g->used, g->count, (unsigned long)g->good, (unsigned long)g->bad, (unsigned long)g->utc);
        for (int i = 0; i < g->count; i++) out(k, "sat %c %u elevation %u azimuth %u snr %u", g->sats[i].system, g->sats[i].number, g->sats[i].elevation, g->sats[i].azimuth, g->sats[i].snr);
        int n = 0;
        for (int i = 511; i >= 0; i--) {
            int b = gps_last((uint32_t)i);
            if (b >= ' ' && b <= '~') s[n++] = (char)b;
            if (n == 64 || (n && (b == '\n' || !i))) { s[n] = 0; out(k, "| %s", s); n = 0; }
        }
        return 0;
    }
    if (!strcmp(v[0], "baud") && c == 2 && a >= 9600 && a <= 2000000) { *baud = a; return 0; }
    if (!strcmp(v[0], "crash") && c == 2) {                  /* tests of the way back */
        if (!strcmp(v[1], "fault")) REG(0xF0000000) = 1;
        if (!strcmp(v[1], "assert")) configASSERT(0);
        if (!strcmp(v[1], "hang")) { taskENTER_CRITICAL(); for (;;) {} }
        return "fault, assert or hang";
    }
    if (!strcmp(v[0], "reboot")) { out(k, "=reboot"); uart_flush(k->port); sys_reset(); }
    if (!strcmp(v[0], "ramrun") && c == 3) {                 /* the flashing program, src/flasher */
        if (k->port != UART_CABLE) return "only over the cable";
        if (a < 64 || a > 0x10000) return "length";
        dsp_rest();
        if (talk.state) return "it transmits";
        clock_set(0); out(k, "=ramrun"); uart_flush(k->port); ram_run(a, b);
    }
    if (!strcmp(v[0], "uart") && c == 2 && a < 2) {
        const struct uart_stat *u = &uart_stat[a];
        char h[65];
        for (int i = 0; i < 32; i++) snprintf(h + 2 * i, 3, "%02X", u->last[(u->rx + i) % 32]);
        out(k, "rx %lu tx %lu bad %lu", (unsigned long)u->rx, (unsigned long)u->tx, (unsigned long)u->bad);
        out(k, "last %s", h);
        return 0;
    }
    if (!strcmp(v[0], "bt") && c == 2 && a < 2) { bt_want = a; return 0; }
    if (!strcmp(v[0], "btpace") && c == 3 && a < 256 && b < 256) { uart_set_pace(UART_BT, a, b); return 0; }
    if (!strcmp(v[0], "cps")) {                              /* what the programming software has to know: cps/js */
        out(k, "protocol 3 format %d base %06X sectors %d pages %d", CP_VERSION, (unsigned)CP_BASE, CP_SECTORS, CP_PAGES);
        out(k, "channels %d contacts %d zones %d", config_count(CP_CHANNEL), config_count(CP_CONTACT), config_count(CP_ZONE));
        return 0;
    }
    if (!strcmp(v[0], "page") && c == 3) {                   /* TABLE PAGE: its content as dump chunks */
        if (k->size < 512) return "cable only";
        for (unsigned i = 0, n; i < CP_CONTENT; i += n) {
            n = CP_CONTENT - i < 512 ? CP_CONTENT - i : 512;
            if (!cp_page_read((enum cp_table)a, b, i, k->chunk, n)) return "no such page";
            out(k, "#%u %08lX", n, (unsigned long)crc32(k->chunk, n));
            uart_write(k->port, k->chunk, n);
        }
        return 0;
    }
    if (!strcmp(v[0], "put") && c == 4) return put(k, a, b, strtoul(v[3], 0, 0));
    if (!strcmp(v[0], "begin") || !strcmp(v[0], "end")) {    /* around the pages of one write; cut off in between, the radio says so and does not send until a whole one */
        bool begin = v[0][0] == 'b';
        if (k->size < 512) return "cable only";
        if (begin && talk.state) return "transmitting";
        config_lock(true);
        bool ok = begin ? config_begin() : config_end();
        config_lock(false);
        cable_put = xTaskGetTickCount();
        if (ok && !begin) ui_reload = true;
        return ok ? 0 : "the flash";
    }
    if (!strcmp(v[0], "res") && c == 1) {
        struct res r;
        for (int i = 0; res_nth(i, &r); i++) out(k, "%.4s %s %06lX %lu %08lX %lu", r.kind, r.name, (unsigned long)r.at, (unsigned long)r.length, (unsigned long)r.crc, (unsigned long)r.stamp);
        return 0;
    }
    if (!strcmp(v[0], "res") && c == 3) return res_put(k, a, b);
    if (!strcmp(v[0], "resload")) {                          /* and from then on nothing of what the directory left out is used */
        ui_files = true;
        for (int i = 0; i < 200 && ui_files; i++) { vTaskDelay(10); alive(k); }
        return ui_files ? "busy" : 0;
    }
    if (!strcmp(v[0], "wipe") && c == 2) { cable_files = xTaskGetTickCount() | 1; return res_place(a, 65536) && spiflash_erase_64k(a) ? 0 : "not there, or the flash"; }
    if (!strcmp(v[0], "sum") && c == 3) { if (a > 0x400000 || b > 0x400000 - a) return "range"; out(k, "%08lX", (unsigned long)flash_crc(k, a, b)); return 0; }
    if (!strcmp(v[0], "who") && (c == 2 || c == 3)) {        /* ID, or an NXDN ID and 1 */
        char call[16], also[40];
        uint32_t t0 = REG(0xE0001004);
        bool there = ids_find(a, c == 3, call, also);
        t0 = REG(0xE0001004) - t0;
        if (there) out(k, "%s|%s", call, also);
        out(k, "%lu us", (unsigned long)(t0 / CPU_MHZ));
        return 0;
    }
    if (!strcmp(v[0], "lang") && c == 2) { snprintf(settings.language, sizeof settings.language, "%.8s", v[1]); ui_files = true; return 0; }      /* until it is off, for tests */
    if (!strcmp(v[0], "reload")) { ui_reload = true; return 0; }
    if (!strcmp(v[0], "help")) { out(k, "ping info tasks screen keys key knob quiet home light led bk tune rx rxoff sweep rec lna adc listen dsp volume mute squelch tone learn slot pcm frames wire heard both dac dacnoise micline dump baud bt btpace uart crash ramrun cps page begin put end reload res resload wipe sum who lang clock gps reboot"); return 0; }
    return "unknown command";
}

static void bt_stop(void) {
    pin_out(PIN(GPIOA, 9), false);                           /* or the module would be fed through it */
    pin_lo(P_BT_POWER);
}

static void bt_start(void) {
    bt_stop();                                               /* it keeps an unlocked 115200 until it loses power */
    vTaskDelay(300);
    pin_hi(P_BT_POWER);
    vTaskDelay(20);
    uart_init(UART_BT, 9600);
    uart_set_pace(UART_BT, 20, 50);
}

static void set_rate(const struct con *k, uint32_t baud) {
    if (k->port == UART_BT && baud == k->rest) { bt_start(); return; }
    if (k->port == UART_BT) uart_set_pace(UART_BT, 80, 50);   /* measured: no loss, 1.2 KB/s; 160/100 lost some */
    uart_set_baud(k->port, baud);
}

static void console(const struct con *k) {
    char line[128];
    size_t n = 0;
    uint32_t baud = k->rest;
    TickType_t heard = 0;
    while (k->port == UART_CABLE || bt_want) {
        alive(k);
        /* Back to the resting rate when a faster session goes quiet, so a lost PC never leaves the radio deaf. */
        if (baud != k->rest && xTaskGetTickCount() - heard > 5000) set_rate(k, baud = k->rest);
        uint8_t ch;
        if (!uart_read(k->port, &ch, 1, 100)) continue;
        if (ch != '\n') {
            if (n < sizeof line - 1) line[n++] = ch >= ' ' && ch < 0x7F ? ch : ' ';
            else n = 0;
            continue;
        }
        line[n] = 0;
        n = 0;
        char *v[12], *rest;
        int c = 0;
        for (char *p = strtok_r(line, " ", &rest); p && c < 12; p = strtok_r(0, " ", &rest)) v[c++] = p;
        if (c < 2 || v[0][0] < '0' || v[0][0] > '9') continue;
        uint32_t nb = baud;
        const char *e = run(k, c - 1, v + 1, &nb);
        if (e) out(k, "=%s ERR %s", v[0], e); else out(k, "=%s OK", v[0]);
        heard = xTaskGetTickCount();
        if (nb != baud) { uart_flush(k->port); set_rate(k, baud = nb); }
    }
}

void monitor_task(void *arg) {
    (void)arg;
    static uint8_t chunk[2048];
    console(&(struct con){UART_CABLE, 115200, sizeof chunk, chunk});
}

/* The module (a BLE serial bridge: service FFE0, characteristic FFE1) rests at 9600 baud and forwards 20 bytes a
   notification; faster than it can forward, it drops bytes, so what we send is paced. We never configure it. */
void bt_task(void *arg) {
    (void)arg;
    static uint8_t chunk[256];
    for (;;) {
        beat_now(BEAT_BT);
        if (!bt_want) { vTaskDelay(100); continue; }
        bt_start();
        console(&(struct con){UART_BT, 9600, sizeof chunk, chunk});
        bt_stop();
    }
}
