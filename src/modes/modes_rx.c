/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "modes_rx.h"
#include "modes_front.h"
#include "ambe.h"
#include "imbe.h"
#include "c2dec.h"
#include "p25_demod.h"
#include "p25_frame.h"
#include "ysf_core.h"
#include "nxdn_core.h"
#include "dstar_demod.h"
#include "dstar_core.h"
#include "m17_demod_fast.h"
#include "m17_core.h"

#define WAITING 20                       /* voice frames not yet spoken */
enum { V_AMBE, V_DSTAR, V_IMBE, V_C2, V_SILENCE };
static struct rx {
    int mode;
    struct { uint8_t kind, f[MODE_FRAME]; } wait[WAITING];
    uint32_t in, out;
    struct front front;
    int speaks;                          /* the vocoder that is set up; -1 none */
    union vocoder { ambe_decoder ambe; imbe_decoder imbe; c2dec_t c2; } *voice;       /* the mode's below */
    union {
        struct { p25_demod d; p25_rx rx; int said; imbe_decoder voice; } p25;
        struct { p25_demod d; ysf_rx rx; bool taken; union vocoder voice; } ysf;
        struct { nxdn_rx d; nxdn_sacch_super super; ambe_decoder voice; } nxdn;
        struct { dstar_demod d; dstar_rx rx; bool header; ambe_decoder voice; } dstar;
        struct { m17_fast d; m17_rx rx; c2dec_t voice; } m17;
    } u;
} *r;
struct mode_call mode_call;
struct modes_stats modes_stats;

static void begin(void) {
    if (mode_call.active) return;
    uint32_t n = mode_call.count + 1;
    memset(&mode_call, 0, sizeof mode_call);
    mode_call.count = n; mode_call.code = -1;
    mode_call.active = true;
}
static void end(void) { mode_call.active = false; }

static void voice(int kind, const uint8_t *f, int n) {
    modes_stats.frames++;
    if (mode_call.encrypted) return;
    if (r->in - r->out >= WAITING) { modes_stats.dropped++; return; }
    r->wait[r->in % WAITING].kind = (uint8_t)kind;
    if (f) memcpy(r->wait[r->in % WAITING].f, f, (size_t)n);
    r->in++;
}

static void number(char *to, uint32_t v) { snprintf(to, 12, "%lu", (unsigned long)v); }

/* ---- P25: each voice frame as soon as it is in, not with the whole unit 180 ms later ---- */
static void p25_unit(int kind) {
    const p25_frame *f = &r->u.p25.rx.frame;
    switch (kind) {
    case P25_DUID_HDU: case P25_DUID_LDU1: case P25_DUID_LDU2:
        begin();
        mode_call.code = f->nac;
        if (kind != P25_DUID_LDU1 && f->es.ok) mode_call.encrypted = f->es.algid != P25_ALGID_CLEAR && f->es.algid;
        if (kind == P25_DUID_HDU && f->es.ok) { mode_call.group = true; number(mode_call.to, f->tgid); }
        if (kind == P25_DUID_LDU1) {
            const p25_lc *l = &f->lc;
            if (!l->ok) modes_stats.bad++;
            else if (!l->protect && (l->mfid < 2 || (l->mfid == 0x90 && !l->lco)) && (l->lco == 0 || l->lco == 3)) {
                mode_call.group = l->lco == 0;
                number(mode_call.to, l->lco ? l->dst : l->tgid);
                number(mode_call.from, l->src);
            }
        }
        if (kind != P25_DUID_HDU) for (int k = r->u.p25.said; k < 9; k++) voice(V_IMBE, f->imbe[k], 18);
        break;
    case P25_DUID_TDU: case P25_DUID_TDULC: end(); break;
    }
}
static void p25_dibit(void *c, int d) {
    (void)c;
    if (d == P25_DEMOD_LOST) { p25_rx_init(&r->u.p25.rx, P25_NAC_ANY); r->u.p25.said = 0; end(); return; }
    int kind = p25_rx_dibit(&r->u.p25.rx, (uint8_t)d);
    if (kind >= 0) { p25_unit(kind); r->u.p25.said = 0; return; }
    int ready = p25_rx_ldu_frames(&r->u.p25.rx);
    if (ready < 0) { r->u.p25.said = 0; return; }
    while (r->u.p25.said < ready) {
        uint8_t f[18];
        begin();
        p25_rx_ldu_frame(&r->u.p25.rx, r->u.p25.said++, f);
        voice(V_IMBE, f, 18);
    }
}

/* ---- System Fusion ---- */
static const p25_demod_sync ysf_sync = {YSF_SYNC, YSF_SYNC_DIBITS, 17, 259, 13};
static void ysf_fich(void) {
    const ysf_rx *x = &r->u.ysf.rx;
    const ysf_fich_t *f = &x->fich;
    r->u.ysf.taken = false;
    if (!x->fich_ok) modes_stats.bad++;
    if (f->fi == YSF_FI_TC) { end(); return; }
    if ((f->fi != YSF_FI_HC && f->fi != YSF_FI_CC) || (!mode_call.active && !x->fich_ok)) return;
    begin();
    r->u.ysf.taken = true;
    mode_call.rate = f->dt == YSF_DT_VFR;
    mode_call.code = f->sc;
}
static void ysf_voice(void) {
    const ysf_rx *x = &r->u.ysf.rx;
    int j = x->voice_j, most = x->fich.dt == YSF_DT_VD1 ? 6 : 9;
    if (!r->u.ysf.taken) return;
    if (x->fich.dt == YSF_DT_VFR) voice(V_IMBE, x->imbe[j], 18);
    else if (x->fich.dt == YSF_DT_VD1 || x->fich.dt == YSF_DT_VD2) {
        static const uint8_t lost[9];
        voice(V_AMBE, x->voice_err[j] <= most ? x->voice[j] : lost, 9);
    }
}
static void ysf_dibit(void *c, int d) {
    (void)c;
    ysf_rx *x = &r->u.ysf.rx;
    if (d == P25_DEMOD_LOST) { ysf_rx_reset(x); end(); return; }
    switch (ysf_rx_dibit(x, (uint8_t)d)) {
    case YSF_RX_FICH: ysf_fich(); break;
    case YSF_RX_VOICE: ysf_voice(); break;
    case YSF_RX_FRAME:
        if (x->voices == 5) ysf_voice();
        if (!mode_call.active || !x->dch_ok[0] || (x->fich.fi != YSF_FI_HC && !r->u.ysf.taken)) break;
        int from = ysf_caller_offset(&x->fich);
        if (from >= 0) ysf_callsign(x->dch[0] + from, mode_call.from);
        if (from == YSF_CALL_LEN || (x->fich.dt == YSF_DT_VD2 && x->fich.fn == 0)) ysf_callsign(x->dch[0], mode_call.to);
        break;
    case YSF_RX_LOST: end(); break;
    default: break;
    }
}

/* ---- NXDN ---- */
static bool nxdn_message(const uint8_t *m, int n) {          /* false: the call is over */
    uint8_t type; uint16_t src, dst;
    if ((m[0] & 0x3F) == 0x08) { end(); return false; }      /* TX_REL */
    if (!nxdn_msg_call(m, n, &type, &src, &dst)) return true;
    begin();
    mode_call.group = type <= 1;
    number(mode_call.from, src); number(mode_call.to, dst);
    return true;
}
static void nxdn_frame(void *c, const nxdn_frame_t *f) {
    (void)c;
    bool on = true;
    if (!f->lich_ok) { modes_stats.bad++; if (!mode_call.active || !f->halves) return; }
    if (f->cac_ok) return;
    for (int h = 0; h < 2; h++) if (f->facch_ok & (1u << h)) on = nxdn_message(f->facch[h], 10) && on;
    uint8_t m[9];
    if (nxdn_sacch_add(&r->u.nxdn.super, f, m)) on = nxdn_message(m, 9) && on;
    if (!on) return;
    if (f->sacch_ok) { begin(); mode_call.code = f->sacch_sr & 0x3F; }
    if (f->halves && (mode_call.active || f->sacch_ok || f->facch_ok)) {
        begin();
        for (int k = 0; k < 4; k++) if (f->halves & (1u << (k / 2))) voice(V_AMBE, f->vch[k], 9);
    }
}

/* ---- D-STAR ---- */
static void dstar_names(void) {
    dstar_rx *x = &r->u.dstar.rx;
    dstar_field(x->header + DSTAR_H_MY1, 8, mode_call.from);
    dstar_field(x->header + DSTAR_H_YOUR, 8, mode_call.to);
}
static void dstar_bit(void *c, int bit) {
    (void)c;
    dstar_rx *x = &r->u.dstar.rx;
    if (bit == DSTAR_DEMOD_LOST) { dstar_rx_reset(x); r->u.dstar.header = false; end(); return; }
    switch (dstar_rx_bit(x, bit)) {
    case DSTAR_RX_HEADER:
        r->u.dstar.header = x->header_ok;
        if (x->header_ok) { begin(); dstar_names(); } else modes_stats.bad++;
        break;
    case DSTAR_RX_VOICE: {
        int n = (x->voice_n + 20) % 21;
        if (!mode_call.active) {                             /* a late entry, once a second sync confirms the frames; noise looks like one every 10 s */
            uint8_t d49[49];
            bool sure = n == 1 && !x->late_sync_errors && ambe_dstar_decode_frame(x->voice, d49) <= 1;
            if (!r->u.dstar.header && !(n == 0 && x->sync_ok) && !sure) break;
            begin();
            if (x->header_ok) dstar_names();
        }
        voice(V_DSTAR, x->voice, 9);
        if (x->header_resent) dstar_names();
        if (x->msg_new) memcpy(mode_call.text, x->msg, DSTAR_MSG_LEN + 1);
        break;
    }
    case DSTAR_RX_END: case DSTAR_RX_LOST: r->u.dstar.header = false; end(); break;
    default: break;
    }
}

/* ---- M17 ---- */
static void m17_begin(void) {
    const uint8_t *l = r->u.m17.rx.lsf;
    begin();
    m17_address(l, mode_call.to); m17_address(l + 6, mode_call.from);
    mode_call.code = (l[12] << 8 | l[13]) >> 7 & 15;
}
static void m17_symbol(void *c, int z) {
    (void)c;
    m17_rx *x = &r->u.m17.rx;
    if (z == M17_DEMOD_LOST) { m17_rx_reset(x); end(); return; }
    switch (m17_rx_symbol(x, (int8_t)z)) {
    case M17_RX_LSF:
        if (!m17_lsf_voice(x->lsf)) break;
        m17_begin();
        break;
    case M17_RX_STREAM:
        if (!mode_call.active && !x->lsf_valid) break;
        if (!m17_lsf_voice(x->lsf)) break;
        if (!mode_call.active) m17_begin();
        voice(V_C2, x->stream, 8); voice(V_C2, x->stream + 8, 8);
        if (x->eos) end();
        break;
    case M17_RX_EOT: end(); break;
    default: break;
    }
}

size_t modes_rx_size(void) { return sizeof *r; }
void modes_rx_init(void *memory, int mode) {
    r = memory;
    memset(r, 0, sizeof *r);
    memset(&modes_stats, 0, sizeof modes_stats);
    mode_call.active = false;
    r->mode = mode; r->speaks = -1;
    front_start(&r->front, mode);
    switch (mode) {
    case MR_P25: r->voice = (union vocoder *)&r->u.p25.voice; p25_demod_init(&r->u.p25.d, p25_dibit, NULL); p25_rx_init(&r->u.p25.rx, P25_NAC_ANY); break;
    case MR_YSF: r->voice = (union vocoder *)&r->u.ysf.voice; p25_demod_init_sync(&r->u.ysf.d, ysf_dibit, NULL, &ysf_sync); ysf_rx_init(&r->u.ysf.rx); break;
    case MR_NXDN48: case MR_NXDN96: r->voice = (union vocoder *)&r->u.nxdn.voice; nxdn_rx_init(&r->u.nxdn.d, nxdn_frame, NULL, mode == MR_NXDN96); break;
    case MR_DSTAR: r->voice = (union vocoder *)&r->u.dstar.voice; dstar_demod_init(&r->u.dstar.d, dstar_bit, NULL); dstar_rx_init(&r->u.dstar.rx); break;
    case MR_M17: r->voice = (union vocoder *)&r->u.m17.voice; m17_fast_init(&r->u.m17.d, m17_symbol, NULL); m17_rx_init(&r->u.m17.rx); break;
    }
}

void modes_rx_19k2(const int16_t *x, int n) {
    switch (r->mode) {
    case MR_P25: p25_demod_samples(&r->u.p25.d, x, n); modes_stats.syncs = r->u.p25.d.syncs; modes_stats.lost = r->u.p25.d.lost; break;
    case MR_YSF: p25_demod_samples(&r->u.ysf.d, x, n); modes_stats.syncs = r->u.ysf.d.syncs; modes_stats.lost = r->u.ysf.d.lost; break;
    case MR_NXDN48: case MR_NXDN96: nxdn_rx_samples(&r->u.nxdn.d, x, n); modes_stats.syncs = r->u.nxdn.d.frames; modes_stats.lost = r->u.nxdn.d.lost_sync; break;
    case MR_DSTAR: dstar_demod_samples(&r->u.dstar.d, x, n); modes_stats.syncs = r->u.dstar.d.syncs; modes_stats.lost = r->u.dstar.d.lost; break;
    case MR_M17: m17_fast_samples(&r->u.m17.d, x, n); modes_stats.syncs = r->u.m17.d.syncs; modes_stats.lost = r->u.m17.d.lost; break;
    }
}

bool modes_voice_ready(void) { return r->in != r->out; }
bool modes_voice(int16_t out[160], uint8_t *frame) {
    if (r->in == r->out) return false;
    int kind = r->wait[r->out % WAITING].kind;
    const uint8_t *f = r->wait[r->out % WAITING].f;
    if (kind != r->speaks) {
        r->speaks = kind;
        if (kind == V_IMBE) imbe_dec_init(&r->voice->imbe);
        else if (kind == V_C2) c2dec_init(&r->voice->c2);
        else ambe_dec_init(&r->voice->ambe);
    }
    if (kind == V_IMBE) imbe_dec_frame(&r->voice->imbe, f, out);
    else if (kind == V_C2) c2dec_decode(&r->voice->c2, f, out);
    else if (kind == V_DSTAR) ambe_dec_frame_dstar(&r->voice->ambe, f, out);
    else ambe_dec_frame(&r->voice->ambe, f, out);
    if (frame) memcpy(frame, f, MODE_FRAME);
    r->out++;
    return true;
}

void modes_rx_values(const float *y, int n) {
    int16_t x[40];
    while (n > 0) {
        int m = n < 16 ? n : 16;
        modes_rx_19k2(x, front_run(&r->front, y, m, x));
        y += m; n -= m;
    }
}
float modes_error(void) { return r ? front_error(&r->front) : 1; }
