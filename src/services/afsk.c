/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "afsk.h"

#define TABLE 48                                              /* 200 Hz a step at 9.6 kHz */
#define BIT   536870912u                                      /* 2^32 * 1200 / 9600 */
#define PULL  77                                              /* of 256: how far a change of tone moves the bits' clock */
#define FAR   ((int32_t)(BIT / 16))                           /* a sender's clock may be 6 % off */
#define FLAGS 45                                              /* 300 ms of them first: receivers open their squelch */
static const int16_t cosine[TABLE] = {16384, 16244, 15826, 15137, 14189, 12998, 11585, 9974, 8192, 6270, 4240, 2139, 0, -2139, -4240, -6270, -8192, -9974, -11585, -12998, -14189, -15137, -15826, -16244,
    -16384, -16244, -15826, -15137, -14189, -12998, -11585, -9974, -8192, -6270, -4240, -2139, 0, 2139, 4240, 6270, 8192, 9974, 11585, 12998, 14189, 15137, 15826, 16244};

uint16_t afsk_crc(const uint8_t *p, int n) {
    uint16_t c = 0xFFFF;
    while (n-- > 0) { c ^= *p++; for (int k = 0; k < 8; k++) c = (uint16_t)(c >> 1 ^ (c & 1 ? 0x8408 : 0)); }
    return c;
}

void afsk_init(struct afsk *a, void (*got)(const uint8_t *, int)) { memset(a, 0, sizeof *a); a->got = got; }

static void over(struct afsk *a, struct afsk_slicer *s) {     /* a flag: what was before it, if it is a frame */
    int bits = s->bits - 7, n = bits / 8;                     /* the flag's 0 and six 1s went in */
    if (!s->inside || bits % 8 || n < 17) return;
    if (afsk_crc(s->frame, n) != 0xF0B8) { a->bad++; return; }
    uint16_t crc = (uint16_t)(s->frame[n - 2] | s->frame[n - 1] << 8);
    if (crc == a->last && a->n - a->last_at < 4800) return;   /* another slicer's */
    a->last = crc; a->last_at = a->n;
    a->frames++;
    a->got(s->frame, n - 2);
}
static void bit(struct afsk *a, struct afsk_slicer *s, bool one) {
    if (one) {
        if (++s->ones >= 7) { s->ones = 7; s->inside = false; s->bits = 0; s->step = 0; return; }
    } else {
        uint8_t ones = s->ones;
        s->ones = 0;
        if (ones == 6) { over(a, s); s->inside = true; s->bits = 0; return; }
        if (ones == 5) return;                                /* stuffed */
    }
    if (!s->inside) return;
    if (s->bits >= (AFSK_MOST + 1) * 8) { s->inside = false; s->bits = 0; return; }
    uint8_t *b = &s->frame[s->bits >> 3], m = (uint8_t)(1u << (s->bits & 7));
    *b = (uint8_t)(one ? *b | m : *b & ~m);
    s->bits++;
}

void afsk_values(struct afsk *a, const float *y, int n) {
    for (int i = 0; i < n; i++) {
        int32_t in = y[i] > 30000 ? 30000 : y[i] < -30000 ? -30000 : (int32_t)y[i];
        a->middle += ((in << 8) - a->middle) >> 6;
        int32_t v = in - (a->middle >> 8);
        v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
        const uint8_t turn[4] = {a->mark, (uint8_t)((a->mark + 36) % TABLE), a->space, (uint8_t)((a->space + 36) % TABLE)};
        for (int k = 0; k < 4; k++) {
            int16_t p = (int16_t)(v * cosine[turn[k]] >> 17);
            a->sum[k] += p - a->late[k][a->at];
            a->late[k][a->at] = p;
        }
        a->at = (a->at + 1) & 7;
        a->mark = (uint8_t)((a->mark + 6) % TABLE); a->space = (uint8_t)((a->space + 11) % TABLE);
        uint32_t mark = (uint32_t)(a->sum[0] * a->sum[0]) + (uint32_t)(a->sum[1] * a->sum[1]), space = (uint32_t)(a->sum[2] * a->sum[2]) + (uint32_t)(a->sum[3] * a->sum[3]);
        a->n++;
        for (int k = 0; k < AFSK_SLICERS; k++) {
            struct afsk_slicer *s = &a->s[k];
            bool sign = k == 0 ? mark > space / 2 : k == 1 ? mark > space : mark / 2 > space;
            if (sign != s->sign) {                            /* a change belongs between two bits */
                int32_t off = (int32_t)s->phase;
                s->phase -= (uint32_t)((int64_t)off * PULL >> 8);
                if (s->inside) { s->step -= off >> (s->bits < 8 ? 8 : 12); s->step = s->step > FAR ? FAR : s->step < -FAR ? -FAR : s->step; }
                s->sign = sign;
            }
            uint32_t before = s->phase;
            s->phase += BIT + (uint32_t)s->step;
            if (before < 1u << 31 && s->phase >= 1u << 31) { bit(a, s, sign == s->tone); s->tone = sign; }
        }
    }
}

void afsk_out_begin(struct afsk_out *o, const uint8_t *frame, int n) { *o = (struct afsk_out){.frame = frame, .n = n, .flags = FLAGS, .crc = (uint16_t)~afsk_crc(frame, n)}; }
static int next(struct afsk_out *o) {                         /* the next bit on the air; -1: none */
    if (o->flags) {
        int b = 0x7E >> o->bit & 1;
        if (++o->bit == 8) { o->bit = 0; o->flags--; }
        o->ones = 0;
        return b;
    }
    if (o->ones == 5) { o->ones = 0; return 0; }              /* after the last bit, too */
    if (o->at == o->n + 2) { o->at++; o->flags = 3; return next(o); }
    if (o->at > o->n + 2) return -1;
    uint8_t c = o->at < o->n ? o->frame[o->at] : (uint8_t)(o->crc >> (o->at == o->n ? 0 : 8));
    int b = c >> o->bit & 1;
    if (++o->bit == 8) { o->bit = 0; o->at++; }
    o->ones = b ? (uint8_t)(o->ones + 1) : 0;
    return b;
}
bool afsk_out_values(struct afsk_out *o, float *to) {
    int b = next(o);
    if (b < 0) return false;
    if (!b) o->space = !o->space;
    for (int i = 0; i < 32; i++) {
        o->turn += o->space ? 246065835u : 134217728u;        /* 2200 and 1200 Hz of 38400 */
        float x = (float)(int32_t)o->turn * (1 / 2147483648.0f);      /* half turns */
        float p = 4 * x * (1 - __builtin_fabsf(x));           /* a sine, to 0.1 % */
        to[i] = p * (.775f + .225f * __builtin_fabsf(p));
    }
    return true;
}
