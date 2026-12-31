/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <stdio.h>
#include <string.h>
#include "view.h"
#include "text.h"
#include "ctcss.h"

const uint32_t param_steps[] = {2500, 5000, 6250, 10000, 12500, 20000, 25000, 50000, 100000, 10, 100, 1000};     /* the last three for a sideband */
const int param_step_count = sizeof param_steps / sizeof *param_steps;
static const uint8_t order[] = {MODE_FM, MODE_FM_WIDE, MODE_DMR, MODE_P25, MODE_YSF, MODE_NXDN48, MODE_NXDN96, MODE_DSTAR, MODE_M17, MODE_AM, MODE_USB, MODE_LSB};
#define ORDER (int)sizeof order

const char *mode_name(int m) {
    static const char *const n[MODE_COUNT] = {"", "NFM", "FM", "DMR", "", "P25", "YSF", "NXDN48", "NXDN96", "D-STAR", "M17", "AM", "USB", "LSB"};
    return m > 0 && m < MODE_COUNT ? n[m] : "";
}

/* The first six are the main screen's grid too. */
const uint8_t *params(int mode) {
    static const uint8_t fm[TILES] = {P_MODE, P_TONE, P_POWER, P_STEP, P_SHIFT, P_SQUELCH, P_NAME, P_NONE}, dmr[TILES] = {P_MODE, P_TG, P_SLOT, P_CODE, P_POWER, P_STEP, P_NAME, P_NONE},
        group[TILES] = {P_MODE, P_TG, P_CODE, P_STEP, P_POWER, P_SHIFT, P_NAME, P_NONE}, m17[TILES] = {P_MODE, P_CODE, P_POWER, P_STEP, P_SHIFT, P_NONE, P_NAME, P_NONE},
        call[TILES] = {P_MODE, P_POWER, P_STEP, P_SHIFT, P_NONE, P_NONE, P_NAME, P_NONE};
    return mode <= MODE_FM_WIDE ? fm : mode == MODE_DMR ? dmr : mode == MODE_M17 || mode == MODE_YSF ? m17 : mode == MODE_DSTAR || mode >= MODE_AM ? call : group;
}

const char *param_name(int p, int mode) {
    static const uint8_t n[] = {S_MODE, S_TONE, S_SHIFT, S_SLOT, S_CALL, S_COLOUR, S_POWER, S_STEP, S_SQUELCH, S_NAME};
    if (p == P_CODE && mode != MODE_DMR) return mode == MODE_P25 ? "NAC" : mode == MODE_M17 ? "CAN" : mode == MODE_YSF ? text(S_VOICE) : "RAN";
    return p < P_NONE ? text(n[p]) : "";
}

void param_value(const struct chan *c, int p, char *s, int n) {
    size_t z = (size_t)n;
    uint32_t k = param_steps[c->step % param_step_count];
    s[0] = 0;
    switch (p) {
    case P_MODE: snprintf(s, z, "%s", mode_name(c->mode)); break;
    case P_TONE: if (c->tone) snprintf(s, z, "%d.%d", ctcss_hz[c->tone] / 10, ctcss_hz[c->tone] % 10); else snprintf(s, z, text(S_OFF)); break;
    case P_SHIFT: {
        unsigned hz = (unsigned)(c->shift < 0 ? -c->shift : c->shift);
        if (!hz) { snprintf(s, z, text(S_NONE)); break; }
        int l = snprintf(s, z, "%c%u.%05u", c->shift < 0 ? '-' : '+', hz / 1000000, hz / 10 % 100000);
        while (l < n && l > 2 && s[l - 1] == '0' && s[l - 2] != '.') s[--l] = 0;
    } break;
    case P_SLOT: if (c->slot) snprintf(s, z, "%d", c->slot); else snprintf(s, z, text(S_ALL)); break;
    case P_TG: snprintf(s, z, "%lu", (unsigned long)c->tg); break;
    case P_CODE:
        if (c->mode == MODE_YSF) { snprintf(s, z, c->code == 1 ? "VW" : "DN"); break; }
        snprintf(s, z, c->mode == MODE_P25 ? "%03X" : "%d", c->code); break;
    case P_POWER: snprintf(s, z, c->power ? "50 mW" : text(S_NO_POWER)); break;
    case P_STEP: snprintf(s, z, k % 1000 ? k % 100 ? "%lu.%02luk" : "%lu.%luk" : "%luk", (unsigned long)(k / 1000), (unsigned long)(k % 100 ? k % 1000 / 10 : k % 1000 / 100)); break;
    case P_SQUELCH: if (c->squelch) snprintf(s, z, "%d", c->squelch); else snprintf(s, z, text(S_OPEN)); break;
    case P_NAME: snprintf(s, z, "%s", c->name[0] ? c->name : text(S_NONE)); break;
    }
}

/* What the radio itself can call a channel. */
#define NAMES (S_NAME_19 - S_NAME_1 + 2)
static const char *name(int i) { return i ? text(S_NAME_1 + i - 1) : ""; }

static int around(int v, int n) { return (v % n + n) % n; }
static int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
bool param_change(struct chan *c, int p, int d) {
    int i = 0;
    switch (p) {
    case P_MODE:
        while (i < ORDER - 1 && order[i] != c->mode) i++;
        c->mode = order[around(i + d, ORDER)];
        if (c->mode >= MODE_USB && param_steps[c->step % param_step_count] > 1000) c->step = 10;     /* 100 Hz */
        if (c->mode < MODE_AM && param_steps[c->step % param_step_count] <= 1000) c->step = 4;       /* 12.5 kHz */
        c->code = c->mode == MODE_P25 ? 0x293 : c->mode == MODE_M17 || c->mode == MODE_YSF ? 0 : 1;      /* NAC 293 is the usual one */
        return true;
    case P_TONE: c->tone = c->tone_rx = (uint8_t)around(c->tone + d, CTCSS_TONES + 1); break;
    case P_SHIFT:                                            /* by 100 kHz, up to 10 MHz; from farther away, typed, back to none */
        if (c->shift > 10000000 || c->shift < -10000000) c->shift = 0;
        else c->shift = within(c->shift / 100000 + d, -100, 100) * 100000;
        break;
    case P_SLOT: c->slot = (uint8_t)around(c->slot + d, 3); break;
    case P_TG: c->alone = false; c->tg = (uint32_t)within((int)c->tg + d, 1, c->mode == MODE_DMR ? 16777215 : 65535); break;
    case P_CODE:                                             /* a NAC by 16: most end in 3 */
        if (c->mode == MODE_P25) c->code = (uint16_t)around(c->code + 16 * d, 4096);
        else c->code = (uint16_t)around(c->code + d, c->mode == MODE_NXDN48 || c->mode == MODE_NXDN96 ? 64 : c->mode == MODE_YSF ? 2 : 16);
        break;
    case P_POWER: c->power = !c->power; break;
    case P_STEP: c->step = (uint8_t)((within((c->step + 3) % param_step_count + d, 0, param_step_count - 1) + param_step_count - 3) % param_step_count); break;     /* the smallest first */
    case P_SQUELCH: c->squelch = (uint8_t)within(c->squelch + d, 0, 9); break;
    case P_NAME:                                             /* one of ours; from another one, the first */
        while (i < NAMES - 1 && strcmp(name(i), c->name)) i++;
        if (strcmp(name(i), c->name)) i = 0;
        snprintf(c->name, sizeof c->name, "%s", name(around(i + d, NAMES)));
        break;
    }
    return false;
}
