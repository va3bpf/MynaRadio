/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Talking: the microphone through the idle chip to the ADC, the encoder, symbols, and their steps for the exciter
   (drivers/tx.c). DMR without a repeater (ETSI TS 102 361-1, direct mode) here, one burst of 27.5 ms every 60 ms; the other
   digital modes without pauses, their symbols from modes/modes_tx.c. FM is the chip's work alone.
   The memory is the receiver's: it is off meanwhile. The encoder needs more stack than any task has, so there is a task for it,
   its stack there too. */
#include <string.h>
#include "app.h"
#include "tx.h"
#include "ambe.h"
#include "dmr_l2.h"
#include "dmr_shape.h"
#include "modes_rx.h"
#include "modes_tx.h"
#include "afsk.h"
#include "miclevel.h"
#include "ssb_tx.h"

#define HEADERS 2
#define SLOTS   288                                          /* symbols in 60 ms */
#define LEAD_IN SHAPE_SPAN                                   /* 1.25 ms of carrier before the first symbol and after the last */
#define SYMBOLS 132
#define WARM    60                                           /* ms from keying to the first step: more than half the tones' size is there, send() gives the rest */
#define THIN    6                                            /* 48 kHz to 8 */
#define TAPS    96
#define HEARD   2048
#define BEGUN   3000                                         /* steps ready when a call without pauses goes on the air: 78 ms */
#define STACK   1900                                         /* words */

struct talk talk = {.dst = 91, .group = true, .cc = 1, .power = 50, .gain = 2};

static StaticTask_t task;                                    /* FreeRTOS still looks at it when the memory is cleared */
static TaskHandle_t handle;
static uint32_t while_keys;
static TickType_t last;                                      /* the talk's longest */
static volatile bool hearing;
static float spoke;                                          /* how loud the last talk's speech was */
TX_ONLY static StackType_t stack[STACK];
TX_ONLY static union { ambe_encoder dmr; uint64_t modes[1056]; uint8_t frame[PACKET_ROOM]; struct { uint8_t level[TX_RING], size[TX_RING / 32]; struct ssb_tx tx; } ssb; } encoder;       /* modes: modes_tx_size(), looked at when it begins */
TX_ONLY static struct {
    float low[TAPS];
    uint16_t block[ADC_BLOCK];
    int16_t before[TAPS + ADC_BLOCK], heard[HEARD], pcm[AMBE_N];
    volatile uint32_t put;
    uint32_t got, next, made;
    float middle;
    struct miclevel level;
    float pulse[2 * PULSE_SPAN * PULSE_STEPS + 1];
    int8_t line[2 * SHAPE_SPAN + 1];                         /* symbols, the one that is made in the middle */
    float sine[64];                                          /* 125 Hz at 8 kHz */
    uint8_t lc[9], full[12], emb[4][4], voice[3][DMR_AMBE_BYTES], burst[DMR_BURST_BYTES];
} t;

extern uint32_t _sbss, _shared_end;
static void clear(void) { memset(&_sbss, 0, (size_t)((char *)&_shared_end - (char *)&_sbss)); }

/* ---- the microphone: in dsp_task, whose priority is above the encoder's ---- */

static void hear_begin(void) {
    float sum = 0;
    for (int i = 0; i < TAPS; i++) {
        float x = 3.14159265f * ((float)i - (TAPS - 1) * .5f), w = 6.2831853f * ((float)i + .5f) / TAPS;
        sum += t.low[i] = __builtin_sinf(x * (2 * 3500.0f / ADC_HZ)) / x * (.42f - .5f * __builtin_cosf(w) + .08f * __builtin_cosf(2 * w));
    }
    for (int i = 0; i < TAPS; i++) t.low[i] /= sum;
}
bool talk_hear(void) {
    if (!hearing) return false;
    if (!adc_block(t.next, t.block)) { talk.lost++; t.next = adc_count(); return true; }
    if (!t.next++) { uint32_t sum = 0; for (int i = 0; i < ADC_BLOCK; i++) sum += t.block[i]; t.middle = (float)sum / ADC_BLOCK; }
    memmove(t.before, t.before + ADC_BLOCK, TAPS * sizeof *t.before);
    for (int i = 0; i < ADC_BLOCK; i++) {
        t.middle += ((float)t.block[i] - t.middle) * .0005f;
        t.before[TAPS + i] = (int16_t)(((float)t.block[i] - t.middle) * 8);
    }
    static int phase;                                        /* 512 is no multiple of 6 */
    for (; phase < ADC_BLOCK; phase += THIN) {
        float v = 0;
        const int16_t *x = t.before + phase + 1;
        for (int i = 0; i < TAPS; i++) v += (float)x[i] * t.low[i];
        v *= talk.gain;
        t.heard[t.put % HEARD] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
        t.put++;
    }
    phase -= ADC_BLOCK;
    return true;
}

/* For tests: a voice at 125 Hz that goes round three vowels; every second half a second of it. */
static void made_up(int16_t *x) {
    static const float formant[3][3] = {{730, 1090, 2440}, {270, 2290, 3010}, {300, 870, 2240}};
    for (int i = 0; i < AMBE_N; i++, t.made++) {
        if (talk.from > 2) { x[i] = (int16_t)(t.sine[t.made * talk.from % 64] * 8000); continue; }      /* 125 Hz times that */
        uint32_t ms = t.made / 8;
        float v = 0;
        const float *f = formant[ms / 160 % 3];
        if (ms % 1000 < 700) for (int k = 1; k < 28; k++) {
            float hz = 125.0f * (float)k, a = 0;
            for (int j = 0; j < 3; j++) { float o = (hz - f[j]) * (1 / 90.0f); a += 1 / (1 + o * o) / (float)(j + 1); }
            v += a * t.sine[(t.made * (uint32_t)k + (uint32_t)(k * k) * 3) % 64];
        }
        v *= 2250 * talk.gain;
        x[i] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
}

/* ---- the encoder: a voice frame of 20 ms when there is one ---- */

/* 20 ms of speech in t.pcm, if there are; even: the microphone at an even level, for the vocoders. */
static bool speech(bool even) {
    if (talk.from) { if (t.got >= t.put + (tx.gone * 5 / 24)) return false; t.got += AMBE_N; made_up(t.pcm); }
    else {
        if (t.put - t.got < AMBE_N) return false;
        if (t.put - t.got > HEARD - 160) t.got = t.put - AMBE_N;
        for (int i = 0; i < AMBE_N; i++) t.pcm[i] = t.heard[t.got++ % HEARD];
    }
    if (even && talk.from != 1 && talk.from < 3) for (int i = 0; i < AMBE_N; i += MIC_PIECE) { miclevel_run(&t.level, t.pcm + i); spoke = t.level.speech; talk.level = t.level.gain; }
    float sum = 0;
    for (int i = 0; i < AMBE_N; i++) {
        float v = t.pcm[i];
        sum += v * v;
        if (__builtin_fabsf(v) > talk.peak) talk.peak = __builtin_fabsf(v);
    }
    talk.rms = __builtin_sqrtf(sum / AMBE_N);
    return true;
}
static void took(uint32_t since) {
    talk.encode = REG(0xE0001004) - since;
    if (talk.encode > talk.longest) talk.longest = talk.encode;
}
static void keep(const uint8_t *f, int n, int part) {
    struct dmr_frame_log *l = &dsp.log[dsp.logged % FRAME_LOG];
    l->slot = (uint8_t)part; l->good = 1;
    memset(l->f, 0, sizeof l->f);
    memcpy(l->f, f, (size_t)n);
    dsp.logged++;
}
static int frames;                                           /* in t.voice */
static bool encode(void) {
    if (!speech(true)) return false;
    uint32_t c = REG(0xE0001004);
    bool ok = ambe_enc_frame(&encoder.dmr, t.pcm, t.voice[frames]);
    took(c);
    if (!ok) return true;                                    /* the first: it looks a frame ahead */
    keep(t.voice[frames], DMR_AMBE_BYTES, 0);
    talk.frames++; frames++;
    return true;
}

/* ---- symbols to steps ---- */

static struct { float hz; int steps; float decay; } way;      /* of a level of 1; a symbol; missing's, a symbol */
static float missing;                                        /* of the tones' size, at the next symbol */
static void way_is(const float *pulse, float hz, int steps) {
    memcpy(t.pulse, pulse, sizeof(float) * (size_t)(2 * SHAPE_SPAN * steps + 1));
    way.hz = hz; way.steps = steps;
    way.decay = 1 - (float)steps / (4800 * TX_STEPS * TX_SWELL);
}
static void shape(int8_t *s) {
    float hz = way.hz / (1 - missing);
    missing *= way.decay;
    for (int j = 0; j < way.steps; j++) {
        float v = 0;
        const float *p = t.pulse + j;                        /* the last symbol's place; the first has none but at j = 0 */
        for (int m = 2 * SHAPE_SPAN; m > 0; m--, p += way.steps) v += (float)t.line[m] * *p;
        if (!j) v += (float)t.line[0] * *p;
        s[j] = exciter_step(v * hz);
    }
}

/* ---- DMR: a burst ---- */

static int slot = SLOTS;                                     /* the next symbol's time to be made, of the burst's 60 ms */
static int symbol(int i) {
    static const int8_t level[4] = {1, 3, -1, -3};
    return i < 0 || i >= SYMBOLS ? 0 : level[t.burst[i / 4] >> (6 - 2 * (i % 4)) & 3];
}
/* As far as there is room; true: all of it is in. */
static bool send(void) {
    while (slot < SLOTS && tx.put - tx.gone <= TX_FULL - TX_STEPS) {
        int8_t s[TX_STEPS];
        for (int m = -SHAPE_SPAN; m <= SHAPE_SPAN; m++) t.line[SHAPE_SPAN + m] = (int8_t)symbol(slot - LEAD_IN + m);
        shape(s);
        if (slot >= SYMBOLS + 2 * LEAD_IN) memset(s, TX_OFF, sizeof s);
        exciter_put(s, TX_STEPS);
        slot++;
    }
    return slot >= SLOTS;
}
static void next(void) { slot = 0; talk.bursts++; }

static bool held(void) {
    static uint8_t up;
    if (talk.stop || tx.chip < 0 || (int32_t)(xTaskGetTickCount() - last) >= 0) return false;
    up = !while_keys || keys_down & while_keys ? 0 : up + 1;
    return up < 5;
}

/* ---- the modes without pauses ---- */

static int after;                                            /* symbols since the last one */
/* As far as there are symbols and room; true: it is all in. */
static bool send_on(void) {
    int8_t s[PULSE_STEPS];
    while (tx.put - tx.gone <= TX_FULL - PULSE_STEPS) {
        int v = after ? 0 : modes_tx_symbol();
        if (v == MODES_TX_WAIT) return false;
        if (v == MODES_TX_OVER) v = 0;
        if (after || modes_tx_over()) after++;
        if (after > 2 * SHAPE_SPAN + 200 / way.steps) return true;       /* the chip and the power have been told */
        memmove(t.line, t.line + 1, 2 * SHAPE_SPAN);
        t.line[2 * SHAPE_SPAN] = (int8_t)v;
        shape(s);
        if (after > 2 * SHAPE_SPAN) memset(s, TX_OFF, sizeof s);
        exciter_put(s, way.steps);
    }
    return false;
}
static void talk_on(void) {
    bool ending = false, clocked = false;
    uint32_t seen = 0;
    after = 0;
    while (tx.chip >= 0) {
        bool idle = true;
        if (send_on()) break;
        if (!clocked && tx.put - tx.gone > BEGUN && REG(0xE0001004) - tx.keyed >= WARM * 1000u * CPU_MHZ) { exciter_clock(true); clocked = true; }
        if (!ending && !held()) { ending = true; modes_tx_end(); }
        if (modes_tx_hungry() && (ending || speech(true))) {
            uint32_t c = REG(0xE0001004);
            modes_tx_speech(ending ? 0 : t.pcm);
            took(c);
            idle = false;
            if (modes_tx.frames != seen) {
                seen = talk.frames = modes_tx.frames;
                keep(modes_tx.frame, modes_tx.bytes < 9 ? modes_tx.bytes : 9, 0);
                if (modes_tx.bytes > 9) keep(modes_tx.frame + 9, modes_tx.bytes - 9, 1); else keep(0, 0, 1);
            }
        }
        talk.bursts = modes_tx.blocks;
        if (idle) vTaskDelay(1);
    }
}

/* ---- a sideband or AM ---- */

static void talk_side(void) {
    TX_ONLY static int8_t step[SSB_TX_OUT];
    TX_ONLY static uint8_t level[SSB_TX_OUT];
    bool clocked = false;
    float most = 0;
    int left = 0, tail = 0;                                  /* values still to send; blocks since the end */
    if (talk.from) t.put = 5 * AMBE_N;                       /* the made-up voice comes as fast as it is sent, but for a start */
    while (tx.chip >= 0) {
        if (left && tx.put - tx.gone <= TX_FULL - 32) {
            int at = SSB_TX_OUT - left;
            encoder.ssb.size[tx.put % TX_RING / 32] = encoder.ssb.tx.size[at / 32];
            for (int i = 0; i < 32; i++) encoder.ssb.level[(tx.put + (uint32_t)i) % TX_RING] = level[at + i];
            exciter_put(step + at, 32);
            left -= 32;
            continue;
        }
        if (!clocked && ((tail == 2 && !left) || tx.put - tx.gone > BEGUN) && REG(0xE0001004) - tx.keyed >= WARM * 1000u * CPU_MHZ) { exciter_clock(true); clocked = true; }
        if (!left) {
            if (tail == 2) { if (clocked) break; vTaskDelay(1); continue; }     /* a short press has not begun yet */
            if (tail || !held()) tail++;
            if (tail) memset(t.pcm, 0, sizeof t.pcm); else if (!speech(false)) { vTaskDelay(1); continue; }
            uint32_t c = REG(0xE0001004);
            if (tail < 2) ssb_tx_run(&encoder.ssb.tx, t.pcm, 1 - missing, step, level);      /* the first gets the rest out of the filters */
            else { memset(step, TX_OFF, sizeof step); memset(level, 0, sizeof level); memset(encoder.ssb.tx.size, 0, sizeof encoder.ssb.tx.size); }
            for (int i = 0; i < SSB_TX_OUT / 32; i++) {      /* the power follows the words' loudness, not the waves: down in 15 ms */
                uint8_t *s = &encoder.ssb.tx.size[i];
                most *= .946f;
                if (*s > most) most = *s;
                *s = tail == 2 ? 0 : (uint8_t)most;
            }
            missing *= 1 - SSB_TX_OUT / (4800 * TX_STEPS * TX_SWELL);
            took(c);
            left = SSB_TX_OUT;
            talk.frames++;
        } else vTaskDelay(1);
    }
}

/* ---- a frame in tones, for APRS: the voice's way through the microphone is not needed ---- */

static int data_n;
static const uint8_t *data;                                   /* talk_data()'s, until it is in `encoder` */
static int data_size;                                         /* 0: a talk */
static void send_data(void) {
    struct afsk_out o;
    bool clocked = false;
    int tail = 0;
    afsk_out_begin(&o, encoder.frame, data_size);
    while (tx.chip >= 0 && tail < 7) {                        /* 224 steps without a carrier: the chip and the power have been told */
        if (tx.put - tx.gone <= TX_FULL - 32) {
            float x[32];
            int8_t s[32];
            if (!tail && afsk_out_values(&o, x)) {
                float hz = (o.space ? 3300 : 2500) / (1 - missing);      /* the high tone a little more, as a microphone's */
                for (int i = 0; i < 32; i++) s[i] = exciter_step(x[i] * hz);
                missing *= 1 - 32 / (4800 * TX_STEPS * TX_SWELL);
                talk.bursts++;
            } else { memset(s, TX_OFF, sizeof s); tail++; }
            exciter_put(s, 32);
        } else vTaskDelay(1);
        if (!clocked && tx.put - tx.gone > BEGUN && REG(0xE0001004) - tx.keyed >= WARM * 1000u * CPU_MHZ) { exciter_clock(true); clocked = true; }
    }
}

/* ---- */

static int talks;                                            /* MR_*, -1 DMR */
static void over(void) {
    while (tx.chip >= 0 && tx.gone != tx.put) vTaskDelay(1);
    talk.starved = tx.starved;
    talk.stack = uxTaskGetStackHighWaterMark(0);
    exciter_off();
    hearing = false;
    talk.state = TALK_OVER;
    for (;;) vTaskDelay(1000);
}
static void talk_task(void *arg) {
    (void)arg;
    if (tx.fm) {                                             /* the chip does the rest */
        while (held()) { exciter_fm_alive(true); vTaskDelay(5); }
        exciter_fm_alive(false);
        vTaskDelay(4);
        talk.stack = uxTaskGetStackHighWaterMark(0);
        exciter_off();
        talk.state = TALK_OVER;
        for (;;) vTaskDelay(1000);
    }
    missing = __builtin_expf(-WARM * .001f / TX_SWELL);
    if (data_size) { send_data(); over(); }
    if (tx.levels) { talk_side(); over(); }
    if (talks >= 0) { talk_on(); over(); }
    static const uint8_t silence[DMR_AMBE_BYTES] = {0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B};
    static const uint8_t lcss[5] = {DMR_LCSS_FIRST, DMR_LCSS_CONT, DMR_LCSS_CONT, DMR_LCSS_LAST, DMR_LCSS_SINGLE}, none[4];
    int headers = 0, at = 0;
    bool ending = false, clocked = false, last_one = false;
    dmr_lc_make(t.lc, talk.group ? DMR_FLCO_GROUP : DMR_FLCO_UNIT, 0, talk.dst, talk.src);
    dmr_emb_lc_make(t.lc, t.emb);
    ambe_enc_init(&encoder.dmr);
    frames = 0;
    slot = SLOTS;
    while (tx.chip >= 0) {
        bool idle = true;
        if (send()) {
            if (last_one) break;
            if (headers < HEADERS) {
                dmr_full_lc_make(t.lc, DMR_MASK_VOICE_LC_HEADER, t.full);
                dmr_burst_data(t.burst, t.full, talk.cc, DMR_DT_VOICE_LC_HEADER, DMR_SYNC_MS_DATA);
                headers++; next(); idle = false;
            } else if (ending && !at && !frames) {
                dmr_full_lc_make(t.lc, DMR_MASK_TERMINATOR_LC, t.full);
                dmr_burst_data(t.burst, t.full, talk.cc, DMR_DT_TERMINATOR_LC, DMR_SYNC_MS_DATA);
                last_one = true; next(); idle = false;
            } else if (frames == 3) {
                const uint8_t (*voice)[DMR_AMBE_BYTES] = (const uint8_t (*)[DMR_AMBE_BYTES])t.voice;
                if (!at) dmr_burst_voice_sync(t.burst, voice, DMR_SYNC_MS_VOICE);
                else dmr_burst_voice_emb(t.burst, voice, talk.cc, 0, lcss[at - 1], at < 5 ? t.emb[at - 1] : none);
                at = (at + 1) % 6;
                frames = 0; next(); idle = false;
            }
        }
        if (!clocked && tx.put - tx.gone > TX_FULL - 2 * TX_STEPS && REG(0xE0001004) - tx.keyed >= WARM * 1000u * CPU_MHZ) { exciter_clock(true); clocked = true; }
        if (!ending && !held()) ending = true;
        if (frames < 3) {
            if (ending) { if (frames || at) { memcpy(t.voice[frames++], silence, DMR_AMBE_BYTES); idle = false; } }
            else if (encode()) idle = false;
        }
        if (idle) vTaskDelay(1);
    }
    over();
}

bool talk_begin(uint32_t hz, uint32_t keys, uint32_t ms, int mode, uint32_t dhz) {
    talks = mode >= MODE_P25 && mode <= MODE_M17 ? mode - MODE_P25 : -1;
    if (hz < 136000000 || hz > 520000000 || (talks < 0 && mode != MODE_FM && mode != MODE_FM_WIDE && mode != MODE_DMR && mode < MODE_AM) || mode > MODE_LSB || modes_tx_size() > sizeof encoder || !dsp_give()) return false;
    clear();
    int chip = hz >= 300000000;
    talk.stop = false;
    talk.bursts = talk.frames = talk.starved = talk.lost = talk.longest = 0;
    talk.rms = talk.peak = talk.level = 0;
    miclevel_begin(&t.level, spoke);
    dsp.logged = 0;
    while_keys = keys;
    if (ms > TX_MOST - 2000) ms = TX_MOST - 2000;
    last = xTaskGetTickCount() + ms;
    bool fm = mode <= MODE_FM_WIDE;
    if (!fm && !data) bk_mic(!chip);
    talk.drive = !talk.power ? 0 : talk.test_drive ? talk.test_drive : exciter_drive(hz, talk.power);
    uint8_t level = mode >= MODE_AM ? 0 : talk.drive ? 0x57 : 0x7F;                /* 0x57: as stock on Low and Middle */
    if (fm ? !exciter_fm(chip, hz, ms + 2000, level, talk.drive, mode == MODE_FM_WIDE, dhz) : !exciter_on(chip, hz, ms + 2000, level, talk.drive)) {
        if (!fm) bk_speech(!chip, false);
        clear();
        talk.state = TALK_IDLE;
        return false;
    }
    for (int i = 0; i < 64; i++) t.sine[i] = __builtin_sinf(6.2831853f / 64 * (float)i);
    if (talks >= 0) {
        struct modes_who w = {.src = talk.src, .dst = talk.dst, .code = talk.cc};
        memcpy(w.call, settings.call, sizeof w.call);
        w.call[sizeof w.call - 1] = 0;
        modes_tx_begin(&encoder, talks, &w);
        if (talks == MR_NXDN48) way_is(nxdn48_pulse, mode_hz[talks], 2 * TX_STEPS); else way_is(mode_pulse[talks], mode_hz[talks], TX_STEPS);
    } else if (mode >= MODE_AM) {
        ssb_tx_begin(&encoder.ssb.tx, mode - MODE_AM, tx.unit);
        tx.sizes = encoder.ssb.size;
        tx.levels = encoder.ssb.level;
    } else if (!fm) way_is(dmr_shape, 648, TX_STEPS);
    data_size = data ? data_n : 0;
    if (data) memcpy(encoder.frame, data, (size_t)data_n);
    if (!fm && !talk.from && !data) { hear_begin(); adc_start(); hearing = true; }
    pin_hi(P_LED_RED);
    handle = xTaskCreateStatic(talk_task, "talk", STACK, 0, 3, stack, &task);
    return true;
}

bool talk_data(uint32_t hz, const uint8_t *frame, int n) {
    if (n < 1 || n > PACKET_ROOM) return false;
    data = frame; data_n = n;
    bool ok = talk_begin(hz, 0, 10000, MODE_DMR, 0);
    data = 0;
    return ok;
}

void talk_end(void) {
    if (talk.state == TALK_IDLE) return;
    talk.stop = true;
    while (talk.state != TALK_OVER) vTaskDelay(5);
    vTaskDelete(handle);
    vTaskDelay(20);                                          /* dsp_task is out of talk_hear() */
    adc_stop();
    bk_speech(0, false);
    bk_speech(1, false);
    pin_lo(P_LED_RED);
    clear();
    talk.state = TALK_IDLE;
}
