/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The BK4829's output, the DAC, the ADC and the amplifier are on one wire. What the receiver needs of the BK4829, the
   raw discriminator, is louder there than the speech: measured, DMR 33 ADC steps rms, speech 26 at the most. So a
   control loop, 96,000 times a second: the ADC reads the wire, and the DAC drives it to be the speech and nothing else.
   The receiver gets the raw signal back as what the ADC read less what the DAC did (dsp.c, echo_clean).
   The controller has a model of the way from the DAC to the ADC (it inverts, -13 dB at 1 kHz, 2 dB more than without the DAC's buffer, less below 200 Hz and
   above 2 kHz): what the ADC read less what the model says is the raw signal, and the DAC plays its opposite
   (tools/wire.py measures and designs). Above 500 Hz the raw signal is 31 dB less, 0.5 steps, about the ADC's own noise;
   it stands 1.5 or 0.7 times the gain. The older loop without a model took off 20 dB, and the rest was heard.
   No RTOS calls here: its interrupt is above them. */
#include "hw.h"
#define DAC(o) REG(0x40007400 + (o))
#define ADC_ODT REG(0x4001244C)
#define IRQ    18
#define VOICE  0.22f                                         /* of the speech's 12 bits to ADC steps */

#define BLOCKS 4                                             /* so the receiver may be three late */

RX_ONLY static struct { _Alignas(8) int16_t heard[BLOCKS][ADC_BLOCK], played[BLOCKS][ADC_BLOCK]; } mem;     /* at 48 kHz: sums of two, 0 in the middle */
#define heard  mem.heard
#define played mem.played
_Static_assert(sizeof mem >= WIRE_MEMORY, "");
void *wire_memory(void) { return &mem; }                     /* for others while it is stopped */
static volatile uint32_t done;
#define SETTLE 4800                                          /* 50 ms to find the ADC's middle, the loop still open */
static struct {
    float middle, l1, l2, l3, h1, h2, model, p1, p2, past[5];     /* the way's model, what it says of the next value; the controller */
    int32_t in, out;                                         /* the first of the two values that make one at 48 kHz */
    uint32_t at, block, slot, turn;                          /* 96 kHz values, up to SETTLE; where in heard and in dac_ring */
    int32_t stuck;
    bool loop, second;
    uint8_t how;
} w;                                                         /* together, so the interrupt needs one address */
volatile uint32_t wire_clipped, wire_resets;
/* tools/wire.py design: the model b0-b3, a1, a2, its high-pass a1, a2; the controller's a1, a2 and six taps */
float wire_law[16] = {
    -0.020366259f, -0.037444581f, -0.0075661675f, 0.024615885f, -0.81114815f, -0.0038909125f, -1.9842296f, 0.98437589f,
    -1.9962602f, 0.99626699f, -22.455613f, 19.46789f, -8.5941789f, 7.517785f, 3.9361408f, -4.2929674f,
};

static uint32_t to_mic, to_wire;                             /* what the DAC does in its two parts of a period */
uint16_t wire_time[4] = {600, 800, 1190, 500};

void ADC1_2_IRQHandler(void);
void ADC1_2_IRQHandler(void) {
    int32_t a = (int32_t)(ADC_ODT & 0xFFF), u = dac_ring[w.turn] - 2048;
    int32_t s = u;
    float e = (float)a - w.middle;
    if (!w.loop && (uint32_t)(a - 4) > 4087) wire_clipped++;    /* the ADC's end */
    if (w.at < SETTLE) w.middle += e / (float)++w.at;
    else {
        w.middle += e * 0.0001832f;                          /* 3 Hz */
        if (w.loop) {
            if (w.how == WIRE_LOOP) e += (float)u * VOICE;                           /* the way inverts: so the wire becomes the speech */
            const float *c = wire_law;
            float d = e - w.model;                           /* the raw signal alone, less the speech */
            float p = d + w.p1;
            w.p1 = c[6] * d - c[8] * p + w.p2;
            w.p2 = c[7] * d - c[9] * p;
            float o = -(c[10] * p + c[11] * w.past[0] + c[12] * w.past[1] + c[13] * w.past[2] + c[14] * w.past[3] + c[15] * w.past[4]);
            w.past[4] = w.past[3]; w.past[3] = w.past[2]; w.past[2] = w.past[1]; w.past[1] = w.past[0]; w.past[0] = p;
            u = (int32_t)(o + 4096.5f) - 4096;
            if ((uint32_t)(u + 1900) > 3800) {               /* the DAC's end: go on from what it does, not what it should */
                u = u < 0 ? -1900 : 1900;                   /* the buffer gives no more */
                wire_clipped++;
                w.stuck += 8;
            } else if (w.stuck) w.stuck--;
            float x = (float)u, l = c[0] * x + w.l1;         /* what the DAC does now, the ADC reads from the next value on */
            w.l1 = c[1] * x - c[4] * l + w.l2;
            w.l2 = c[2] * x - c[5] * l + w.l3;
            w.l3 = c[3] * x;
            float h = l + w.h1;
            w.h1 = -2 * l - c[6] * h + w.h2;
            w.h2 = l - c[7] * h;
            w.model = h;
            if (w.stuck > 4000) { w.l1 = w.l2 = w.l3 = w.h1 = w.h2 = w.model = w.p1 = w.p2 = 0; __builtin_memset(w.past, 0, sizeof w.past); w.stuck = 0; wire_resets++; }     /* 5 ms: it oscillates */
        }
    }
    if (w.how < SHARE_MIC) DAC(0x08) = (uint32_t)(2048 + u);
    else if (w.how == SHARE_WIRE) { to_mic = 2048; to_wire = (uint32_t)(2048 + u); }
    else { to_mic = (uint32_t)(2048 + s); to_wire = w.loop ? (uint32_t)(2048 + u) : 2048; }
    if (!w.second) { w.second = true; w.in = a - 2 * 1234; w.out = u; return; }
    w.second = false;
    uint32_t i = w.slot++;
    heard[w.block][i] = (int16_t)(w.in + a);
    played[w.block][i] = (int16_t)(w.out + u);
    if (i == ADC_BLOCK - 1) { w.slot = 0; w.block = (w.block + 1) % BLOCKS; done++; }
    if (++w.turn == DAC_RING / 2) dac_refill(0);
    else if (w.turn == DAC_RING) { w.turn = 0; dac_refill(1); }
}

/* After dac_queue() or dac_queue_noise(). on: false leaves the DAC playing its ring, the raw signal beside it. */
void wire_start(int how) {
    __builtin_memset(&w, 0, sizeof w);
    w.how = (uint8_t)how;
    w.loop = how == WIRE_LOOP || how == SHARE_LOOP;
    done = 0;
    wire_clipped = wire_resets = 0;
    pin_mode(PIN(GPIOA, 4), M_ANALOG);
    CRM_APB1EN |= 1u << 29;
    CRM_APB1RST &= ~(1u << 29);
    DAC(0x08) = 2048;
    DAC(0x00) = 1;                                           /* channel 1 with its output buffer, a value counts when written; channel 2 off */
    *(volatile uint8_t *)(0xE000E400 + IRQ) = 0x10;
    adc_each(2 * ADC_HZ);
    if (how >= SHARE_MIC) { to_mic = to_wire = 2048; adc_shared(&to_mic, &to_wire, wire_time); }
}

void wire_stop(void) { adc_stop(); dac_stop(); if (w.how >= SHARE_MIC) pin_lo(PIN(GPIOC, 12)); w.how = 0; }

/* The n-th block since the start: what the ADC heard and the DAC played, in half steps. false: too late. */
bool wire_block(uint32_t n, int16_t *h, int16_t *p) {
    if (!adc_wait(&done, n)) return false;
    for (int i = 0; i < ADC_BLOCK; i++) { h[i] = heard[n % BLOCKS][i]; p[i] = played[n % BLOCKS][i]; }
    return done - n < BLOCKS;
}
uint32_t wire_slot(void) { return w.slot << 1 | w.second; }   /* 96 kHz values into the block */
uint32_t wire_next(void) { return done; }                    /* the first block still to come */
