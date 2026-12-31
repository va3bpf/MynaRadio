/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "dmr_call.h"

struct dmr_slot dmr_slot[2];
static dmr_voice_fn voice_out;
static int phase, vote;                  /* bursts alternate between the slots; vote > 0: phase 0 is timeslot 1 */
bool dmr_direct;

/* AMBE+2's interleave (as in ambe_frame.c): air bits 2i and 2i + 1 are bit X[i] of vector W[i] and Z[i] of Y[i]. */
static const uint8_t W[36] = {0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,2,0,2,0,2,0,2,0,2,0,2,0,2};
static const uint8_t X[36] = {23,10,22,9,21,8,20,7,19,6,18,5,17,4,16,3,15,2,14,1,13,0,12,10,11,9,10,8,9,7,8,6,7,5,6,4};
static const uint8_t Y[36] = {0,2,0,2,0,2,0,2,0,3,0,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3,1,3};
static const uint8_t Z[36] = {5,3,4,2,3,1,2,0,1,13,0,12,22,11,21,10,20,9,19,8,18,7,17,6,16,5,15,4,14,3,13,2,12,1,11,0};
static const uint16_t rows[12] = {0x63A, 0x31D, 0x7B4, 0x3DA, 0x1ED, 0x6CC, 0x366, 0x1B3, 0x6E3, 0x54B, 0x49F, 0x475};

/* The likeliest of the 4096 words, each a step from the one before (Gray code): s[23] .. s[1] the word, s[0] its
   parity bit (0: there is none). > 0 is a 0. The word: bits 23-1, the parity in bit 0. What a word scores is looked
   up, 8 bits at a time. */
static uint32_t golay_soft(const int8_t s[24]) {
    static int16_t t[3][256];
    static uint32_t step[12];
    if (!step[0]) for (int r = 0; r < 12; r++) { step[r] = (1u << (r + 11) | rows[11 - r]) << 1; step[r] |= (uint32_t)__builtin_parity(step[r]); }
    uint32_t w = 0, best = 0;
    for (int i = 0; i < 24; i++) if (s[i] < 0) w |= 1u << i;
    uint32_t c = 0;                                      /* received a word already: the usual case */
    for (int r = 0; r < 12; r++) if (w >> (r + 12) & 1) c ^= step[r];
    if (!((c ^ w) >> 1 & 0x7FFFFF)) return c;
    for (int k = 0; k < 3; k++) {
        t[k][0] = 0;
        for (int i = 0; i < 8; i++) t[k][0] = (int16_t)(t[k][0] + s[8 * k + i]);
        for (int v = 1; v < 256; v++) t[k][v] = (int16_t)(t[k][v & (v - 1)] - 2 * s[8 * k + __builtin_ctz(v)]);
    }
    int top = t[0][0] + t[1][0] + t[2][0];
    w = 0;
    for (unsigned n = 1; n < 4096; n++) {
        w ^= step[__builtin_ctz(n)];
        int sum = t[0][w & 255] + t[1][w >> 8 & 255] + t[2][w >> 16];
        if (sum > top) { top = sum; best = w; }
    }
    return best;
}

/* Its two codes decoded; how many bits that changed. */
static int frame_soft(const int8_t in[72], uint8_t f[9]) {
    int8_t s[4][24] = {{0}};
    for (int i = 0; i < 36; i++) { s[W[i]][X[i]] = in[2 * i]; s[Y[i]][Z[i]] = in[2 * i + 1]; }
    uint32_t c0 = golay_soft(s[0]), pr = 16 * (c0 >> 12), pn = 0;
    int8_t c1[24] = {0};
    for (int j = 22; j >= 0; j--) {
        pr = (173 * pr + 13849) & 0xFFFF;
        pn |= (pr >> 15) << j;
        c1[j + 1] = pr >> 15 ? (int8_t)-s[1][j] : s[1][j];
    }
    uint32_t w[2] = {c0, (golay_soft(c1) >> 1) ^ pn};
    int changed = 0;
    memset(f, 0, 9);
    for (int i = 0; i < 72; i++) {
        int row = i & 1 ? Y[i / 2] : W[i / 2], col = i & 1 ? Z[i / 2] : X[i / 2], hard = in[i] < 0;
        int bit = row < 2 ? (int)(w[row] >> col & 1) : hard;
        changed += bit != hard;
        f[i >> 3] |= (uint8_t)(bit << (7 - (i & 7)));
    }
    return changed;
}

/* For choosing between ways to read a frame: the bits its codes change. */
#define LOST (-128)                      /* a frame's first soft bit: there was only noise */
int dmr_frame_cost(const int8_t soft[72], int *sure) {     /* sure: ... and how sure they were, all together */
    uint8_t f[9];
    int n = frame_soft(soft, f);
    *sure = 0;
    for (int i = 0; i < 72; i++) if ((f[i >> 3] >> (7 - (i & 7)) & 1) != (soft[i] < 0)) *sure += soft[i] < 0 ? -soft[i] : soft[i];
    return n;
}

bool dmr_frame(int n, const int8_t soft[72], uint8_t f[DMR_AMBE_BYTES]) {
    struct dmr_slot *s = &dmr_slot[n];
    if (soft[0] == LOST) { s->frames++; s->bad++; memset(f, 0, DMR_AMBE_BYTES); return false; }
    int changed = frame_soft(soft, f);
    bool good = changed <= 11;                           /* of 47; noise: about 12 to 20 */
    s->frames++;
    if (good) s->fixed += (uint32_t)changed;
    else {
        s->bad++;
        memset(f, 0, DMR_AMBE_BYTES);
        for (int k = 0; k < 72; k++) f[k >> 3] |= (uint8_t)((soft[k] < 0) << (7 - (k & 7)));
    }
    return good;
}

/* An LC may carry other things than who calls whom: the talker's name, a position. */
static void who(struct dmr_slot *s, const uint8_t lc[9]) {
    dmr_lc_t l;
    dmr_lc_parse(lc, &l);
    if (l.flco == DMR_FLCO_GROUP || l.flco == DMR_FLCO_UNIT) s->lc = l;
}

/* The likeliest word of a Hamming code: the received one with up to two bits turned. The n values are apart by step;
   check: which parity equations each is in. */
static void hamming_soft(int32_t *v, int step, int n, const uint8_t *check) {
    int wrong = 0, a = -1, b = -1;
    int32_t least = INT32_MAX, sure[16];
    for (int i = 0; i < n; i++) { int32_t x = v[step * i]; sure[i] = x < 0 ? -x : x; if (x < 0) wrong ^= check[i]; }
    if (!wrong) return;
    for (int i = 0; i < n; i++) {
        if (check[i] == wrong && sure[i] < least) { least = sure[i]; a = b = i; }
        for (int j = 0; j < i; j++) if ((check[i] ^ check[j]) == wrong && sure[i] + sure[j] < least) { least = sure[i] + sure[j]; a = i; b = j; }
    }
    if (a < 0) return;
    v[step * a] = v[step * a] < 0 ? 1 : -1;
    if (b != a) v[step * b] = v[step * b] < 0 ? 1 : -1;
}

/* BPTC (196,96) of a data burst: 13 rows of 15, in turns the rows and the columns decoded, each told what the others
   found, with growing trust. The caller has a checksum. */
static void bptc_soft(const int8_t soft[264], uint8_t out[12]) {
    static const uint8_t row[15] = {0x9, 0xD, 0xF, 0xE, 0x7, 0xA, 0x5, 0xB, 0xC, 0x6, 0x3, 8, 4, 2, 1};
    static const uint8_t column[13] = {0xF, 0xE, 0x7, 0xA, 0x5, 0xB, 0xC, 0x6, 0x3, 8, 4, 2, 1};
    static int32_t in[195], v[195];
    for (int i = 0; i < 195; i++) { int k = (i + 1) * 181 % 196; v[i] = in[i] = soft[k < 98 ? k : k + 68]; }
    for (int turn = 1; turn <= 8; turn++) {
        if (turn & 1) for (int c = 0; c < 15; c++) hamming_soft(v + c, 15, 13, column);
        else for (int r = 0; r < 13; r++) hamming_soft(v + 15 * r, 1, 15, row);
        if (turn < 8) for (int i = 0; i < 195; i++) v[i] = in[i] + (v[i] < 0 ? -3 : 3) * turn;
    }
    memset(out, 0, 12);
    for (int k = 0; k < 96; k++) {                           /* the first row has 8 (3 reserved before them) */
        int i = k < 8 ? 3 + k : 15 * (1 + (k - 8) / 11) + (k - 8) % 11;
        if (v[i] < 0) out[k >> 3] |= (uint8_t)(0x80 >> (k & 7));
    }
}

/* The embedded LC from its 128 soft bits (transmitted bit k is row k % 8, column k / 8). The last row is the columns'
   parity: how many of its 16 are wrong; > 1: no LC (strong neighbours of
   the right one have 2 wrong, seen on the air). */
static int emb_soft(const int32_t *soft, uint8_t lc[9]) {
    static const uint8_t check[16] = {0x13, 0x1A, 0x1F, 0x1C, 0x0E, 0x15, 0x0B, 0x16, 0x19, 0x0D, 0x07, 16, 8, 4, 2, 1};     /* Hamming (16,11,4) */
    int32_t v[128];
    uint8_t frag[4][4] = {{0}};
    int wrong = 0;
    for (int c = 0; c < 128; c += 8) for (int r = 0; r < 8; r++) {     /* what the rest of its column says of a bit */
        int32_t least = INT32_MAX;
        bool odd = false;
        for (int q = 0; q < 8; q++) if (q != r) {
            int32_t a = soft[c + q];
            odd ^= a < 0;
            if (a < 0) a = -a;
            if (a < least) least = a;
        }
        v[c + r] = soft[c + r] + (odd ? -least : least) * 3 / 4;
    }
    for (int r = 0; r < 7; r++) hamming_soft(v + r, 8, 16, check);
    for (int c = 7; c < 128; c += 8) v[c] = soft[c];
    for (int c = 0; c < 16; c++) {
        int p = 0;
        for (int r = 0; r < 7; r++) p ^= v[8 * c + r] < 0;
        wrong += p != (v[8 * c + 7] < 0);
        v[8 * c + 7] = p ? -1 : 1;
    }
    if (wrong > 1) return wrong;
    for (int k = 0; k < 128; k++) if (v[k] < 0) frag[k / 32][k % 32 >> 3] |= (uint8_t)(0x80 >> (k & 7));
    dmr_emb_lc e;
    dmr_emb_lc_reset(&e);
    for (int i = 0; i < 3; i++) dmr_emb_lc_add(&e, i ? DMR_LCSS_CONT : DMR_LCSS_FIRST, frag[i], lc);
    return dmr_emb_lc_add(&e, DMR_LCSS_LAST, frag[3], lc) ? wrong : 16;
}

/* Bursts B to E (at 1 to 4) carry it. It is the same in every superframe, or nearly: what is too weak alone is added up. */
static void embedded(struct dmr_slot *s, const int8_t *soft) {
    if (s->at == 1) s->emb_n = 0;
    if (s->at < 1 || s->at > 4 || s->emb_n != s->at - 1) return;
    for (int i = 0; i < 32; i++) s->emb[32 * s->emb_n + i] = soft[116 + i];
    if (++s->emb_n < 4) return;
    int32_t v[128];
    uint8_t lc[9];
    for (int i = 0; i < 128; i++) { v[i] = s->emb[i]; s->emb_sum[i] = (int16_t)(s->emb_sum[i] * 3 / 4 + s->emb[i]); }
    int wrong = emb_soft(v, lc);
    if (wrong > 1) { for (int i = 0; i < 128; i++) v[i] = s->emb_sum[i]; wrong = emb_soft(v, lc); }
    if (wrong > 1) return;
    bool same = !memcmp(lc, s->emb_lc, 9);
    memcpy(s->emb_lc, lc, 9);
    if (wrong && !same) return;                          /* a doubtful one must come twice */
    s->lcs++;
    who(s, lc);
}

static void voice(int n, const struct dmr_burst *b) {
    int8_t soft[216];
    memcpy(soft, b->soft, 108);
    memcpy(soft + 108, b->soft + 156, 108);
    for (int i = 0; b->poor && i < 3; i++) soft[72 * i] = LOST;
    for (int i = 0; i < 3; i++) voice_out(n, soft + 72 * i);
}

void dmr_call_init(dmr_voice_fn fn) {
    memset(dmr_slot, 0, sizeof dmr_slot);
    voice_out = fn;
    phase = vote = 0;
    dmr_direct = false;
}

static void start(struct dmr_slot *s) {
    if (!s->call) { s->calls++; memset(&s->lc, 0, sizeof s->lc); memset(s->emb_sum, 0, sizeof s->emb_sum); memset(s->emb_lc, 0xFF, 9); s->emb_n = 0; s->at = -1; }
    s->call = true;
    s->missed = 0;
}

void dmr_call_burst(const struct dmr_burst *b) {
    uint8_t at, tc, ls, cc;
    phase ^= 1;
    if (b->first) { vote = 0; dmr_slot[0].call = dmr_slot[1].call = false; }     /* which slot is which: from anew */
    if (b->since_sync == 0) dmr_direct = !DMR_SYNC_IS_BS(b->sync);
    if (b->empty) { dmr_slot[vote >= 0 ? phase : !phase].call = false; return; }
    if (!dmr_direct && dmr_tact(b->cach, &at, &tc, &ls)) {
        vote += tc == phase ? 1 : -1;
        if (vote > 8) vote = 8;
        if (vote < -8) vote = -8;
    }
    int n = vote >= 0 ? phase : !phase;
    struct dmr_slot *s = &dmr_slot[n];

    if (DMR_SYNC_IS_DATA(b->sync)) {
        uint8_t type, lc[12];
        if (!dmr_slot_type(b->bits, &cc, &type)) return;
        bool head = type == DMR_DT_VOICE_LC_HEADER, end = type == DMR_DT_TERMINATOR_LC;
        s->cc = cc;
        if (head) { s->headers++; start(s); }
        if ((head || end) && (dmr_bptc196(b->bits, lc) || (bptc_soft(b->soft, lc), true)) && dmr_full_lc_check(lc, head ? DMR_MASK_VOICE_LC_HEADER : DMR_MASK_TERMINATOR_LC))
            who(s, lc);
        if (!head) {
            if (end) s->terminators++;
            s->call = false;
        }
        return;
    }
    if (DMR_SYNC_IS_VOICE(b->sync) && !s->call && b->doubt) return;
    if (DMR_SYNC_IS_VOICE(b->sync)) { start(s); s->at = 0; voice(n, b); return; }
    if (!s->call || s->at < 0) return;
    s->at = (int8_t)((s->at + 1) % 6);
    if (s->at) {
        uint8_t pi, lcss;
        if (dmr_emb(b->bits, &cc, &pi, &lcss)) {
            s->emb_ok++;
            s->missed = 0;
            if (cc == s->cc_seen) s->cc = cc;
            s->cc_seen = cc;
        } else { s->emb_bad++; s->missed++; }
        embedded(s, b->soft);
    } else s->missed++;                                  /* the sync not found */
    if (b->poor) s->missed++;
    if (s->missed > 8) { s->call = false; return; }
    voice(n, b);
}
