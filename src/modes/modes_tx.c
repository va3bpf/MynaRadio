/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "modes_tx.h"
#include "modes_rx.h"
#include "ambe.h"
#include "imbe.h"
#include "c2enc.h"
#include "p25_frame.h"
#include "nxdn_core.h"
#include "ysf_core.h"
#include "dstar_core.h"
#include "m17_core.h"

#define OUT 1000
#define LDU 864
#define TEXT "Myna"
struct modes_tx modes_tx;
static struct tx_mode {
    union { ambe_encoder ambe; imbe_encoder imbe; c2enc_t c2; } enc;
    struct modes_who who;
    char call[11];
    uint8_t mode, need, bytes;                               /* voice frames a block, bytes of one */
    uint8_t frames;                                          /* in voice */
    bool open, ending, last, over;                           /* open: P25, a block that is sent while its voice still comes */
    uint8_t voice[9][MODE_FRAME];
    int8_t out[OUT];
    int at, ready, len;                                      /* sent; may be sent; all of it */
    uint32_t k;
    union {
        struct { p25_lc lc; p25_es es; } p25;
        nxdn_tx nxdn;
        ysf_fich_t ysf;
        uint8_t dstar[DSTAR_HEADER_BYTES], m17[M17_LSF_BYTES];
    } u;
} *t;
size_t modes_tx_size(void) { return sizeof *t; }

static uint8_t *room(void) { return (uint8_t *)t->out + t->len; }
static void dibits(int n) {
    static const int8_t level[4] = {1, 3, -1, -3};
    for (int8_t *p = t->out + t->len, *e = p + n; p < e; p++) *p = level[*p & 3];
    t->ready = t->len += n;
}
static void bits(int n) {
    for (int8_t *p = t->out + t->len, *e = p + n; p < e; p++) *p = *p ? 1 : -1;
    t->ready = t->len += n;
}
static void sync(int n, uint8_t a, uint8_t b) { uint8_t *p = room(); for (int i = 0; i < n; i++) p[i] = i & 1 ? b : a; dibits(n); }
static uint16_t nac(void) { return t->who.code & 0xFFF; }
static void ysf_frame(int fi) { ysf_tx_hc_tc(&t->u.ysf, fi, "**********", t->call, room()); dibits(YSF_FRAME_DIBITS); }

void modes_tx_begin(void *memory, int mode, const struct modes_who *who) {
    t = memory;
    memset(t, 0, sizeof *t);
    memset(&modes_tx, 0, sizeof modes_tx);
    t->who = *who;
    t->mode = (uint8_t)mode;
    bool wide = mode == MR_YSF && who->code == 1;
    t->bytes = mode == MR_P25 || wide ? 18 : mode == MR_M17 ? 8 : 9;
    memset(t->call, ' ', 10);
    memcpy(t->call, who->call, strnlen(who->call, sizeof who->call));
    char call[9] = "";
    memcpy(call, who->call, strnlen(who->call, 8));
    if (t->bytes == 18) imbe_enc_init(&t->enc.imbe);
    else if (mode == MR_M17) c2enc_init(&t->enc.c2);
    else if (mode == MR_DSTAR) ambe_enc_init_dstar(&t->enc.ambe);
    else ambe_enc_init(&t->enc.ambe);
    switch (mode) {
    case MR_P25:
        t->need = 9;
        t->u.p25.lc = (p25_lc){.lco = 0, .tgid = (uint16_t)who->dst, .src = who->src};
        p25_lc_pack(&t->u.p25.lc);
        t->u.p25.es.algid = P25_ALGID_CLEAR;
        for (int i = 0; i < 48; i++) room()[i] = i & 2 ? 3 : 1;
        dibits(48);
        dibits(p25_tx_hdu(room(), nac(), &t->u.p25.es, 0, (uint16_t)who->dst, 0));
        break;
    case MR_YSF:
        t->need = 5;
        t->u.ysf = (ysf_fich_t){.fi = YSF_FI_HC, .cs = 2, .ft = wide ? 7 : 6, .dt = wide ? YSF_DT_VFR : YSF_DT_VD2};
        ysf_tx_preamble(room(), 96);
        dibits(96);
        ysf_frame(YSF_FI_HC);
        break;
    case MR_NXDN48: case MR_NXDN96:
        t->need = 4;
        sync(mode == MR_NXDN96 ? 96 : 48, 1, 3);
        dibits(nxdn_tx_begin(&t->u.nxdn, (uint16_t)who->src, (uint16_t)who->dst, who->code, NXDN_CALL_GROUP, mode == MR_NXDN96, room()));
        break;
    case MR_DSTAR:
        t->need = 1;
        dstar_header_make(t->u.dstar, call, "", "CQCQCQ", "DIRECT", "DIRECT");
        for (int i = 0; i < 128; i++) room()[i] = !(i & 1);
        bits(128);
        memcpy(room(), dstar_frame_sync, DSTAR_SYNC_BITS);
        bits(DSTAR_SYNC_BITS);
        dstar_header_encode(t->u.dstar, room());
        bits(DSTAR_HEADER_BITS);
        break;
    case MR_M17:
        t->need = 2;
        m17_lsf_make(t->u.m17, "", call, who->code);
        m17_tx_preamble(room()); dibits(M17_FRAME_DIBITS);
        m17_tx_lsf(t->u.m17, room()); dibits(M17_FRAME_DIBITS);
        break;
    }
}

/* A P25 block as far as its voice goes: 180 ms would be too long to wait for all of it. */
static __attribute__((noinline)) void ldu(void) {
    t->len = 0;
    dibits(p25_tx_ldu(room(), nac(), t->k & 1 ? P25_DUID_LDU2 : P25_DUID_LDU1, (const uint8_t (*)[18])t->voice, &t->u.p25.lc, &t->u.p25.es, 0, 0));
    t->ready = t->frames < 9 ? p25_tx_ldu_ready(t->frames) : t->len;
}
static __attribute__((noinline)) void block(void) {
    uint8_t f9[5][9];
    modes_tx.blocks++;
    t->at = t->len = 0;
    if (t->mode != MR_P25 && t->bytes == 9) for (int i = 0; i < t->need; i++) memcpy(f9[i], t->voice[i], 9);
    switch (t->mode) {
    case MR_YSF:
        t->u.ysf.fi = YSF_FI_CC;
        t->u.ysf.fn = (uint8_t)(t->k % (t->u.ysf.ft + 1u));
        if (t->bytes == 18) {
            uint8_t csd[20];
            ysf_vw_csd3(YSF_RADIO_ID, csd);
            ysf_fich_t f = t->u.ysf;
            if (!t->k) { f.fn = 0; f.ft = 1; memset(t->voice, 0, 3 * 18); }     /* the first one has the CSD3 there */
            ysf_tx_vw(&f, csd, (const uint8_t (*)[18])t->voice, room());
        } else {
            uint8_t d[10];
            ysf_vd2_dch(t->u.ysf.fn, "**********", t->call, YSF_RADIO_ID, d);
            ysf_tx_vd2(&t->u.ysf, d, (const uint8_t (*)[9])f9, room());
        }
        dibits(YSF_FRAME_DIBITS);
        break;
    case MR_NXDN48: case MR_NXDN96: dibits(nxdn_tx_voice(&t->u.nxdn, (const uint8_t (*)[9])f9, room())); break;
    case MR_DSTAR: {
        uint8_t f[12];
        memcpy(f, f9[0], 9);
        dstar_tx_slow_data(t->u.dstar, TEXT, t->k, f + 9);
        dstar_bits_of(f, 12, room());
        bits(96);
        break; }
    case MR_M17: {
        uint8_t f[16];
        memcpy(f, t->voice[0], 8); memcpy(f + 8, t->voice[1], 8);
        t->last = t->ending;
        m17_tx_stream(t->u.m17, (uint16_t)t->k, t->last, f, room());
        dibits(M17_FRAME_DIBITS);
        break; }
    }
    t->frames = 0;
    t->k++;
}
static __attribute__((noinline)) void tail(void) {
    t->at = t->len = 0;
    t->over = true;
    switch (t->mode) {
    case MR_P25: dibits(p25_tx_tdu(room(), nac(), 0)); break;
    case MR_YSF: t->u.ysf.fn = 0; ysf_frame(YSF_FI_TC); break;
    case MR_NXDN48: case MR_NXDN96: dibits(nxdn_tx_end(&t->u.nxdn, room())); break;
    case MR_DSTAR: memcpy(room(), dstar_end_pattern, DSTAR_END_BITS); bits(DSTAR_END_BITS); break;
    case MR_M17: m17_tx_eot(room()); dibits(M17_FRAME_DIBITS); break;
    }
}

static bool begun(void) { return t->mode == MR_P25 ? t->open : t->mode == MR_M17 ? !t->last : t->frames; }
bool modes_tx_hungry(void) {
    if (t->over || t->frames >= t->need || (t->ending && !begun())) return false;
    return t->mode != MR_P25 || t->open;
}
void modes_tx_speech(const int16_t *pcm) {
    static const int16_t none[160];
    uint8_t *f = t->voice[t->frames];
    if (!pcm) pcm = none;
    if (t->bytes == 18 ? !imbe_enc_frame18(&t->enc.imbe, pcm, f) : t->mode != MR_M17 && !ambe_enc_frame(&t->enc.ambe, pcm, f)) return;     /* the first: it looks a frame ahead */
    if (t->mode == MR_M17) c2enc_encode(&t->enc.c2, pcm, f);
    modes_tx.frame = f; modes_tx.bytes = t->bytes; modes_tx.frames++;
    t->frames++;
    if (t->mode == MR_P25) ldu();
}
bool modes_tx_over(void) { return t->over && t->at == t->len; }
void modes_tx_end(void) { t->ending = true; }

int modes_tx_symbol(void) {
    if (t->at == t->len && !t->over) {
        if (t->mode == MR_P25) {
            if (t->open) { t->open = false; t->k++; }
            if (t->ending) tail();
            else { modes_tx.blocks++; t->open = true; t->frames = 0; t->at = 0; ldu(); }
        }
        else if (t->frames == t->need) block();
        else if (t->ending && !begun()) tail();
    }
    if (t->at < t->ready) return t->out[t->at++];
    return t->over ? MODES_TX_OVER : MODES_TX_WAIT;
}
