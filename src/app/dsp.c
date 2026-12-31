/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The receiver's sound: the raw discriminator from the ADC, FM or DMR in software, speech to the DAC.
   The DAC, the BK4829's output, the ADC and the amplifier share one wire. The DAC keeps the BK4829's part off it
   (drivers/wire.c), for which that plays 20 dB softer than it could; what the DAC did is taken out of what the ADC
   reads, and the raw signal is back.
   FM and DMR go a louder way: DAC1 to the microphone input of the chip that does not receive, which amplifies it
   (bk_speech). Then the raw signal stays on the wire. FM's is the same voice; DMR is received without the wire, from
   register 0x6F (size.c). The other digital modes need the wire, and their raw signal must not be heard: so their
   speech is DAC1's alone, some 4 dB softer. */
#include <string.h>
#include "app.h"
#include "ambe.h"
#include "modes_rx.h"
#include "modes_front.h"
#include "dmr_size.h"
#include "semphr.h"
#include "afsk.h"
#include "ssb_rx.h"
#include "tx.h"

struct dsp dsp = {.volume = 5, .muted = true, .even = 4000, .gather = 3 * AMBE_N, .wait = 1};
static volatile uint8_t want;                                /* the mode asked for */
DMR_ONLY static ambe_decoder vocoder;
RX_ONLY static int16_t tap[TAP];                                     /* what went to the DAC, for the cable */
volatile uint32_t dsp_tapped;

/* Below 250 Hz is cut: the speaker hardly plays it. The speech keeps its shape and its loud and soft: the gain follows how loud the talker is over
   seconds, not the syllables. Only the few peaks that would not fit bring it down for a moment, smoothly and before
   they are there (they are known 5 ms ahead); it is back at 60 dB a second. */
#define VOCODED    (dsp.mode >= DSP_SIZE)
/* The most. FM: what is played is heard again, about 1/300 of it; 13 times as loud a carrier without speech rang by itself. */
#define EVEN       (VOCODED ? 20.0f : 4.0f)
#define EVEN_MOST  (dsp.amp ? 21000.0f : 27000.0f)           /* the peaks: what the ADC takes; what the DAC gives, less what the raw signal needs */
#define TALKING    (VOCODED ? 3600.0f : 160000.0f)           /* 60 rms, FM 400, squared: less, or 20 dB under the talker, is no speech */
#define PIECE      40                                        /* 5 ms */
static struct { float late[2 * PIECE], gain, step, allowed, power, sum, peak; int at, put, known; } even;
static void evenly(int16_t *x, int n, float v) {             /* out comes the sound 10 ms ago */
    for (int i = 0; i < n; i++) {
        float in = x[i], a = in < 0 ? -in : in;
        x[i] = (int16_t)(even.late[even.put] * even.gain * v);
        even.gain += even.step;
        even.late[even.put] = in;
        if (++even.put == 2 * PIECE) even.put = 0;
        even.sum += in * in;
        if (a > even.peak) even.peak = a;
        if (++even.at < PIECE) continue;
        float power = even.sum / PIECE;                      /* a piece is in, the one before it goes out next: the gain at its end must do for both */
        /* How loud the talker is: found in the first half second of a call, then followed, up in 1 s, down in 5. */
        if (power > TALKING && (even.known < 200 || power > even.power * .01f)) {
            float fast = 1 / (float)(even.known + 1), slow = power > even.power ? .005f : .001f;
            even.power += (power - even.power) * (fast > slow ? fast : slow);
            if (even.known < 1000) even.known++;
        }
        float allowed = EVEN_MOST / (even.peak + 1), next = even.gain * 1.035f, wanted = dsp.even * (dsp.amp ? 1 : 1.67f) / __builtin_sqrtf(even.power);
        if (wanted > EVEN) wanted = EVEN;
        if (next > wanted) next = wanted;
        if (next > allowed) next = allowed;
        if (next > even.allowed) next = even.allowed;
        even.step = (next - even.gain) / PIECE;
        even.allowed = allowed;
        even.at = 0; even.sum = even.peak = 0;
        dsp.pieces++;
        if (next < wanted * .98f) dsp.held++;
    }
}
float dsp_gain(void) { return even.gain; }
#define SOUNDS     .02f                                     /* 34 dB under the talker is a pause */
static struct { uint8_t heard[16]; uint32_t put; } pauses;   /* for each AMBE_N values to the DAC: is there anything */
static struct { float x1, x2, y1, y2, last, e1, e2; } loud;
/* The idle chip plays the high tones softer (from 1 kHz: 2 kHz -5 dB, 2.8 kHz -8.5 dB, nothing above 3 kHz; no register
   changes that), the raising to 48 kHz too. This makes 300 Hz to 2.8 kHz even within 0.6 dB. b0 = b2, b1, a1, a2. */
static const float level_8000[4] = {-.2686f, 1.8767f, .5489f, .1046f}, level_9600[4] = {-.3952f, 2.1791f, .4841f, .2378f};
static void sound(int16_t *x, int n, bool heard) {
    static const float volume[DSP_VOLUMES] = {0, .025f, .04f, .063f, .1f, .158f, .251f, .398f, .631f, 1};     /* 4 dB a step */
    if (heard) {
        if (!dsp.heard || xTaskGetTickCount() - dsp.heard > 1000) even.known = 0;     /* maybe someone else */
        dsp.heard = xTaskGetTickCount();
    }
    const float w = 1110.0f / (float)dsp.rate, k = 1 / (1 + w * 1.414f + w * w * .5f), c1 = -2 * (1 - w * w * .5f) * k, c2 = (1 - w * 1.414f + w * w * .5f) * k;
    float power = 0, v = volume[dsp.volume];       /* and the consonants a little up, 3 dB at 1.5 kHz, 5 at 3 */
    const float *q = dsp.rate == 8000 ? level_8000 : level_9600;
    for (int i = 0; i < n; i++) {
        if (!dsp.tap_clean) { tap[dsp_tapped % TAP] = dsp.tap_wire ? (int16_t)(x[i] & ~1) : x[i]; dsp_tapped++; }
        float in = x[i], y = k * (in - 2 * loud.x1 + loud.x2) - c1 * loud.y1 - c2 * loud.y2;
        loud.x2 = loud.x1; loud.x1 = in; loud.y2 = loud.y1; loud.y1 = y;
        if (dsp.amp) {
            float o = q[0] * y + loud.e1;
            loud.e1 = q[1] * y - q[2] * o + loud.e2;
            loud.e2 = q[0] * y - q[3] * o;
            y = o;
        }
        float bright = dsp.amp ? y - dsp.tilt * loud.last : y + .25f * (y - loud.last);     /* DAC1's own way loses 3 dB at 2.8 kHz */
        loud.last = y; y = bright;
        power += y * y;
        y = y < -30000 ? -30000 : y > 30000 ? 30000 : y;
        x[i] = (int16_t)y;
    }
    float now = __builtin_sqrtf(power / (float)n), pause = __builtin_sqrtf(even.power) * SOUNDS;
    if (dsp.amp) {
        bool sounds = heard;                                 /* FM: as long as the squelch is open */
        for (int i = 0; i < n; i++, pauses.put++) {
            uint8_t *h = &pauses.heard[pauses.put / AMBE_N % 16];
            if (pauses.put % AMBE_N == 0) *h = 0;
            *h |= sounds;
        }
    }
    if (dsp.mode == DSP_SIZE) {                              /* more waits than ever needed in a second: a silent piece is left out, or the delay would stay */
        static uint16_t least, spare; static uint8_t count;
        uint32_t q = dac_queued();
        if (count == 0 || q < least) least = (uint16_t)q;
        if (++count == 50) { spare = least; count = 0; }
        if (spare >= 320 && now < pause) { spare = 0; count = 0; dsp.dropped++; return; }
    }
    evenly(x, n, v);
    dac_put(x, n);
}

uint32_t dsp_tap(uint32_t from, int16_t *to, uint32_t n) {   /* samples copied; what was overwritten is left out */
    uint32_t have = dsp_tapped - from;
    if (have > TAP) return 0;
    if (n > have) n = have;
    for (uint32_t i = 0; i < n; i++) to[i] = tap[(from + i) % TAP];
    return n;
}

#define LEAD   20                        /* 48 kHz values the reference is ahead: the echo then starts a few taps in */
#define SOFT   8.8f                      /* what the BK4829 plays less than where the decoders were made */
/* How loud the BK4829 plays the other modes' raw signal (0x48: 0 to 4), and what brings it to the loudest, in half steps. */
static const uint8_t raw_wanted[DSP_COUNT] = {[DSP_P25] = 1, [DSP_YSF] = 1, [DSP_NXDN48] = 1, [DSP_NXDN96] = 1, [DSP_DSTAR] = 1, [DSP_M17] = 1};
static const float raw_scale[5] = {7.0f / 2, 4.0f / 2, 2.05f / 2, 1.37f / 2, 1.04f / 2};
static int raw_level;
#define WAITING 16
RX_ONLY static struct down from_adc, from_dac;
static struct echo echo[2];              /* of each chip; heard 0: not learned yet */
static bool echo_amp[2];                 /* ... learned through the idle chip */
static float echo_past[ECHO_TAPS];
float echo_more;                         /* part of the echo the model leaves */
DMR_ONLY static struct { uint8_t slot; int8_t soft[72]; } frames[WAITING];      /* voice frames still to be decoded */
static uint32_t frames_in, frames_out;
RX_ONLY static int16_t raw[LEAD + ADC_BLOCK], played[ADC_BLOCK];     /* the block at hand; the ADC's a little late */
static float d[DOWN_MAX / DOWN + 1];                         /* ... what was played, at 9.6 kHz */
static float y[DOWN_MAX / DOWN + 1];                         /* ... and at 9.6 kHz */

static void voice(int slot, const int8_t soft[72]) {
    if (frames_in - frames_out >= WAITING) return;
    frames[frames_in % WAITING].slot = (uint8_t)slot;
    memcpy(frames[frames_in++ % WAITING].soft, soft, 72);
}

/* Is this timeslot heard: the chosen one, or the first that talks, until it stops. Without a repeater there is one. */
static bool heard(int slot) {
    if (dsp.slot_wanted && !dmr_direct) { if (slot != dsp.slot_wanted - 1) return false; dsp.slot = (int8_t)slot; }
    else if (dsp.slot < 0 || !dmr_slot[dsp.slot].call) dsp.slot = (int8_t)slot;
    return slot == dsp.slot;
}

/* Six frames come with two bursts, every 5.6 blocks: up to two a block, one of them spoken, keep up, and the work
   never makes a block late. */
static void speak(void) {
    static int16_t s[AMBE_N];
    for (int i = 0; i < 2 && frames_out != frames_in; i++) {
        int slot = frames[frames_out % WAITING].slot;
        bool mine = heard(slot);
        if (!mine && !dsp.both) { frames_out++; continue; }
        struct dmr_frame_log *l = &dsp.log[dsp.logged % FRAME_LOG];
        l->slot = (uint8_t)slot;
        l->good = dmr_frame(slot, frames[frames_out++ % WAITING].soft, l->f);
        dsp.logged++;
        if (!mine) continue;
        static const uint8_t lost[DMR_AMBE_BYTES];
        uint32_t t = REG(0xE0001004);
        ambe_dec_frame(&vocoder, l->good ? l->f : lost, s);
        t = REG(0xE0001004) - t;
        if (t > dsp.vocoder_max) dsp.vocoder_max = t;
        sound(s, AMBE_N, true);
        return;
    }
}

static uint32_t begun;                                       /* when the work on this block did */
/* The n-th block, to 9.6 kHz: y the ADC's, d the DAC's. How many values; -1: too late. */
static int block(uint32_t n) {
    memmove(raw, raw + ADC_BLOCK, LEAD * sizeof *raw);
    if (!wire_block(n, raw + LEAD, played)) return -1;
    begun = REG(0xE0001004);
    down_run(&from_dac, played, ADC_BLOCK, d);
    return down_run(&from_adc, raw, ADC_BLOCK, y);
}

/* With the receiver silent and the amplifier off, 150 ms of noise through the DAC, and what the ADC hears of it. */
static void learn(struct echo *k) {
    DMR_ONLY static float p[ECHO_PERIOD], e[ECHO_PERIOD];     /* nothing of a mode is set up yet */
    memset(k, 0, sizeof *k);
    memset(e, 0, sizeof e);
    memset(p, 0, sizeof p);
    bk_audio(radio.chip, false, 0);
    dac_queue_noise(1, 1500);
    if (dsp.amp) fm_rx_filter(&from_adc); else modes_rx_filter(&from_adc);
    from_dac = from_adc;
    vTaskDelay(60);
    wire_start(false);
    uint32_t at = 0;
    for (uint32_t n = 0; at < 9 * ECHO_PERIOD; n++) {
        int m = block(n);
        if (m < 0) { wire_stop(); return; }
        for (int i = 0; i < m; i++, at++) if (at >= 2 * ECHO_PERIOD && at < 9 * ECHO_PERIOD) { e[at % ECHO_PERIOD] += y[i] / 7; p[at % ECHO_PERIOD] += d[i] / 7; }
    }
    wire_stop();
    echo_learn(k, p, e);
}

/* DMR from the discriminator's size: the wire is free of the raw signal. */
static uint32_t size_at;
static void sound_begin(void) {
    memset(&loud, 0, sizeof loud);
    memset(&even, 0, sizeof even);
    even.gain = even.allowed = 1; even.power = 2500 * 2500;
    dsp.pieces = dsp.held = 0;
    memset(&pauses, 0, sizeof pauses);
}
static void size_begin(void) {
    _Static_assert(DMR_SIZE_WORK <= WIRE_MEMORY, "");
    bk_audio(radio.chip, false, 0);
    bk_speech(!radio.chip, true);
    dsp.amp = true;
    dsp.rate = 8000;
    dsp.heard = 0;
    dsp.blocks = dsp.late = dsp.load = dsp.load_max = 0;
    dsp.dbm = -140;
    sound_begin();
    memset(&dsp.size, 0, sizeof dsp.size);
    dsp.vocoder_max = dsp.logged = 0;
    dsp.slot = -1;
    frames_in = frames_out = size_at = 0;
    ambe_dec_init(&vocoder);
    dmr_call_init(voice);
    dmr_size_init(wire_memory(), dmr_call_burst);
    dac_start(8000, dsp.gather, dsp.wait + 2u);              /* a burst takes up to 50 ms to decode */
    size_start(radio.chip);
}
static void size_run(void) {
    uint32_t n = size_count - size_at;
    static TickType_t asked;
    if (xTaskGetTickCount() - asked > 700 && dmr_size_middle(n)) { asked = xTaskGetTickCount(); dsp.dbm = bk_dbm(radio.chip); }
    if (n < 64 && frames_in == frames_out) { vTaskDelay(2); return; }
    uint32_t t = REG(0xE0001004), u;
    if (n > SIZE_RING - 64) { dsp.size.lost += n; size_at += n; n = 0; }     /* the decoder will find its place again */
    if (n >= 64) {
        uint8_t x[64];
        uint32_t before = dmr_size_stats.bursts;
        for (int i = 0; i < 64; i++) x[i] = size_ring[size_at++ % SIZE_RING];
        dmr_size_values(x, 64);
        u = REG(0xE0001004) - t;
        if (dmr_size_stats.bursts != before) { dsp.size.bursts++; dsp.size.in_bursts += u; if (u > dsp.size.most) dsp.size.most = u; }
    } else speak();
    u = REG(0xE0001004) - t;
    dsp.size.busy += u;
    dsp.size.values = size_at;
}

extern uint32_t _mode_start, _shared_end;                    /* startup/linker.ld */
static void empty(void) { memset(&_mode_start, 0, (size_t)((char *)&_shared_end - (char *)&_mode_start)); }

/* APRS, on every FM channel. */
FM_ONLY static struct afsk afsk;
FM_ONLY uint8_t aprs_frame[256];
volatile int aprs_got;
volatile uint32_t aprs_good, aprs_bad;
static void framed(const uint8_t *f, int n) {
    aprs_good++;
    if (aprs_got || n > (int)sizeof aprs_frame) return;       /* the UI has not read the last one */
    memcpy(aprs_frame, f, (size_t)n);
    aprs_got = n;
}

static void begin(int m) {
    empty();
    aprs_got = 0;
    if (m == DSP_SIZE) { size_begin(); return; }
    bool fm = m == DSP_FM || m == DSP_FM_WIDE || m >= DSP_AM;      /* all that is not vocoded */
    struct echo *k = &echo[radio.chip > 0];
    dsp.amp = fm;
    if (dsp.amp) bk_speech(!radio.chip, true);
    if (k->heard == 0 || dsp.learn || echo_amp[radio.chip > 0] != dsp.amp) { learn(k); empty(); }
    echo_amp[radio.chip > 0] = dsp.amp;
    dsp.learn = false;
    dsp.echo_heard = k->heard / 2; dsp.echo_left = k->left / 2;
    raw_level = fm ? 0 : dsp.raw_level ? dsp.raw_level - 1 : raw_wanted[m];
    if (m < DSP_AM) bk_audio(radio.chip, true, raw_level); else bk_linear(radio.chip, m == DSP_AM);
    dsp.blocks = dsp.late = dsp.load = dsp.load_max = dsp.vocoder_max = 0;
    dsp.logged = 0;
    dsp.heard = 0;
    memset(echo_past, 0, sizeof echo_past);
    echo_more = 0;
    if (m >= DSP_AM) { fm_rx_filter(&from_adc); ssb_init(m == DSP_LSB); }
    else if (fm) { fm_rx_init(m == DSP_FM_WIDE); fm_rx_filter(&from_adc); afsk_init(&afsk, framed); }
    else {
        configASSERT(modes_rx_size() <= (size_t)((char *)&_shared_end - (char *)&_mode_start));
        modes_rx_init(&_mode_start, m - DSP_P25);
        modes_rx_filter(&from_adc);
    }
    from_dac = from_adc;
    sound_begin();
    dsp.rate = fm ? FM_RATE : 8000;
    /* FM: every 11 ms. The others: up to four frames at a time, for 80 ms, each decoded in a block of its own. */
    if (fm) dac_queue(dsp.rate, 240, 0); else dac_queue(dsp.rate, dsp.gather, dsp.wait);
    memset(raw, 0, sizeof raw);
    wire_start(!dsp.raw && !dsp.amp);
    if (m >= DSP_USB) bk_turns_with(radio.chip);
}

/* A voice frame of the other digital modes, if there is one. */
static void speak_mode(void) {
    static int16_t s[AMBE_N];
    static uint8_t f[MODE_FRAME];
    uint32_t t = REG(0xE0001004);
    if (dac_queued() > 900 || !modes_voice(s, f)) return;
    t = REG(0xE0001004) - t;
    if (t > dsp.vocoder_max) dsp.vocoder_max = t;
    for (int i = 0; i < 2; i++) {                            /* two entries a frame: P25's has 18 bytes */
        struct dmr_frame_log *l = &dsp.log[dsp.logged++ % FRAME_LOG];
        l->slot = (uint8_t)i; l->good = 1;
        memcpy(l->f, f + 9 * i, 9);
    }
    sound(s, AMBE_N, true);
}

static const int16_t *steps(const int16_t *x) {
    static int16_t to[ADC_BLOCK];
    for (int i = 0; i < ADC_BLOCK; i++) to[i] = (int16_t)((x[i] + 1) >> 1);
    return to;
}

/* The amplifier thumps when it gets its supply and when it loses it. The speaker is cut off it (PE1) then, and whenever
   there is nothing to hear. It stays on for a while after a sound, so that keys pressed one after another sound at once. */
#define SETTLE 60                                            /* ms, from its supply on until the speaker may have it; no thump is heard with it, less was not tried */
#define LINGER 2000
#define FADE   300                                           /* the speaker still cut after its supply is off */
static volatile bool amp_on;
static volatile TickType_t amp_at;                           /* when it went on, or off */
static void cut(bool on) {
    static bool is;
    if (on != is) { is = on; speaker_cut(on); }
}

/* A key's. */
#define BEEP 50
static volatile TickType_t beep_from, beep_until;
void dsp_beep(void) {
    if (!dsp.mode || dsp.talking) return;
    TickType_t now = xTaskGetTickCount(), wait = amp_on && now - amp_at >= SETTLE ? 10 : SETTLE + 10;
    beep_from = now + wait;                                  /* the ring plays it 10 to 20 ms after that */
    beep_until = (now + wait + BEEP + 25) | 1;
    dac_beep(wait, BEEP);
}

/* The raw signal is on the wire beside the speech: in the pauses the speaker is cut. From up to 20 ms before a sound to
   200 ms after it is on. */
static bool pausing(void) {
    if (!dsp.amp || dsp.mode == DSP_SIZE || dsp.ungated || beep_until) return false;
    uint32_t at = dac_gone() / AMBE_N;
    for (uint32_t i = at < 10 ? 0 : at - 10; i <= at + 1; i++) if (i < pauses.put / AMBE_N && pauses.heard[i % 16]) return false;
    return true;
}

/* sound: there is or soon will be one; open: it is there. */
static void amplifier(bool sound, bool open) {
    static TickType_t last;
    TickType_t now = xTaskGetTickCount();
    if (sound) {
        last = now;
        if (!amp_on) { cut(true); amp_at = now; amp_on = true; speaker(true); }
    } else if (amp_on && (now - last > LINGER || dsp.muted)) { cut(true); speaker(false); amp_at = now; amp_on = false; }
    cut(amp_on ? !open || now - amp_at < SETTLE || pausing() : now - amp_at < FADE);
}
static void amplifier_off(void) {                            /* for a talk: the microphone is on PE1's switch too */
    if (amp_on) { cut(true); speaker(false); amp_at = xTaskGetTickCount(); amp_on = false; vTaskDelay(20); }
    cut(false);
}

static void audible(void) {
    dsp.talking = dsp.heard && xTaskGetTickCount() - dsp.heard < 300;
    if (beep_until && (int32_t)(xTaskGetTickCount() - beep_until) >= 0) beep_until = 0;
    bool may = !dsp.muted && dsp.volume, beeps = beep_until && (int32_t)(xTaskGetTickCount() - beep_from) >= 0;
    amplifier((dsp.talking || beep_until) && may, (dsp.talking || beeps) && may);
}

void dsp_task(void *arg) {
    (void)arg;
    static int16_t speech[DOWN_MAX / DOWN + 1];
    uint32_t n = 0;
    for (;;) {
        beat_now(BEAT_DSP);
        if (want != dsp.mode) {
            if (dsp.mode) { bk_turns_with(-1); beep_until = 0; if (talk.state) amplifier_off(); else amplifier(false, false); if (dsp.mode == DSP_SIZE) { size_stop(); dac_stop(); } else wire_stop(); if (dsp.amp) bk_speech(!radio.chip, false); dsp.amp = false; }
            if (want) begin(want);
            dsp.mode = want;
            n = 0;
        }
        if (!dsp.mode) { if (!talk.state) { dsp.amp = false; amplifier(bcast_sounds, bcast_sounds); } if (!talk_hear()) vTaskDelay(10); continue; }
        if (dsp.mode == DSP_SIZE) { size_run(); audible(); continue; }
        int m = block(n++);
        if (m < 0) { dsp.late++; n = wire_next(); continue; }     /* too late: some are lost */
        uint32_t t;
        for (int i = 0; i < m; i++) {
            static float a, b;                               /* two high-passes at 500 Hz: the part one hears */
            a += (y[i] - a) * 0.28f;
            float v = y[i] - a;
            b += (v - b) * 0.28f;
            v -= b;
            dsp.wire_sum += y[i] * y[i] / 4; dsp.wire_heard += v * v / 4;
        }
        dsp.wire_n += (uint32_t)m;
        static float all[DOWN_MAX / DOWN + 1];
        memcpy(all, y, (size_t)m * sizeof *y);
        if (dsp.tap_wire) for (int i = 0; i < m; i++) { tap[dsp_tapped % TAP] = (int16_t)((int)(y[i] * 8) | 1); dsp_tapped++; }
        echo_clean(&echo[radio.chip], echo_past, d, y, m);
        /* The echo was learned with the receiver silent; with its output on the way has 0.1 dB another gain, which would
           leave 1 % of the speech. So how much of the echo is still there, over some seconds of speech. */
        float same = 0, size = 0;
        for (int i = 0; i < m; i++) { float e = all[i] - y[i]; y[i] -= echo_more * e; same += y[i] * e; size += e * e; }
        if (dsp.amp && size > 2500.0f * (float)m) { echo_more += .01f * same / size; echo_more = echo_more > .05f ? .05f : echo_more < -.05f ? -.05f : echo_more; }
        if (dsp.mode >= DSP_AM) {
            static float c[DOWN_MAX / DOWN + 1], s[DOWN_MAX / DOWN + 1];
            if (dsp.mode == DSP_AM) { memset(c, 0, sizeof c); memset(s, 0, sizeof s); } else ssb_split(raw, ADC_BLOCK, c, s);
            static bool tapping;
            if (dsp.tap_clean && !tapping) { dsp_tapped += 2; dsp_tapped -= dsp_tapped % 3; }      /* the first of three */
            tapping = dsp.tap_clean;
            if (dsp.tap_clean) for (int i = 0; i < m; i++) { const float *q[3] = {y, c, s}; for (int k = 0; k < 3; k++) { tap[dsp_tapped % TAP] = (int16_t)(q[k][i] * 8); dsp_tapped++; } }
            ssb_values(y, c, s, m, speech); sound(speech, m, true); }
        else if (dsp.mode >= DSP_P25) {
            for (int i = 0; i < m; i++) y[i] *= raw_scale[raw_level];
            if (dsp.tap_clean) for (int i = 0; i < m; i++) { tap[dsp_tapped % TAP] = (int16_t)(y[i] * 16); dsp_tapped++; }
            modes_rx_values(y, m); speak_mode(); }
        else {
            for (int i = 0; i < m; i++) { y[i] *= SOFT / 2; all[i] = y[i] * 30; }
            afsk_values(&afsk, all, m);
            aprs_bad = afsk.bad;
            m = fm_rx_values(steps(raw), ADC_BLOCK, y, m, speech); sound(speech, m, fm_rx.open); }
        t = REG(0xE0001004) - begun;
        dsp.load = (dsp.load * 15 + t) / 16;
        if (t > dsp.load_max) dsp.load_max = t;
        dsp.blocks++;
        audible();
    }
}

void dsp_mode(int m) {
    want = (uint8_t)m;
    while (dsp.mode != want) vTaskDelay(1);
}

static SemaphoreHandle_t lock;
/* The memory from the receiver to a talk: no listen() is half way, and none begins until talk.state is TALK_IDLE. */
bool dsp_give(void) {
    if (!lock) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool free = talk.state == TALK_IDLE;
    if (free) { talk.state = TALK_ON; dsp_mode(DSP_OFF); radio_off(); }
    xSemaphoreGive(lock);
    return free;
}

/* Off, for tests over the cable. dsp_mode() alone would wait for ever if a listen() came between. */
void dsp_rest(void) {
    while (!lock) vTaskDelay(5);
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!talk.state) { dsp_mode(DSP_OFF); radio_off(); }
    xSemaphoreGive(lock);
}

/* The receiver on hz, and its sound from the speaker. */
bool listen(uint32_t hz, int m) {
    static const uint8_t filter[DSP_COUNT] = {[DSP_FM] = BK_RAW_NARROW, [DSP_FM_WIDE] = BK_RAW_WIDE, [DSP_SIZE] = BK_RAW, [DSP_P25] = BK_RAW, [DSP_YSF] = BK_RAW,
        [DSP_NXDN48] = BK_RAW, [DSP_NXDN96] = BK_RAW, [DSP_DSTAR] = BK_RAW, [DSP_M17] = BK_RAW, [DSP_AM] = BK_AM, [DSP_USB] = BK_LINEAR, [DSP_LSB] = BK_LINEAR};
    if (m == DSP_DMR) m = DSP_SIZE;
    if (m < DSP_FM || m >= DSP_COUNT) return false;
    if (!lock) lock = xSemaphoreCreateMutex();               /* the UI calls first, at its start */
    xSemaphoreTake(lock, portMAX_DELAY);
    if (talk.state) { xSemaphoreGive(lock); return false; }  /* it has the memory */
    dsp_mode(DSP_OFF);
    bool ok = radio_tune(hz, filter[m]);
    if (ok) dsp_mode(m);
    xSemaphoreGive(lock);
    return ok;
}
