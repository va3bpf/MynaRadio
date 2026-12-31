/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the screens show, as plain data. One channel in a card, which also has the call that is received or
   sent, and the two others in a line each; or a page, with the channel in one line above it. Below, what the keys do. */
#pragma once
#include "gfx.h"
#include "gps.h"
#include "tools.h"

enum { MODE_FM = 1, MODE_FM_WIDE, MODE_DMR, MODE_P25 = 5, MODE_YSF, MODE_NXDN48, MODE_NXDN96, MODE_DSTAR, MODE_M17, MODE_AM, MODE_USB, MODE_LSB, MODE_COUNT };      /* as DSP_* */
#define CHANNELS 3
struct chan {
    uint32_t hz, tg;                     /* tg: DMR, P25, NXDN; 0: everything is called */
    int32_t shift;                       /* what is added to transmit, Hz */
    uint8_t mode, slot, tone, tone_rx;   /* slot: DMR, 0 either, 1, 2; tones: FM, of ctcss_hz, sent and waited for */
    uint16_t code;                       /* DMR's colour code, P25's NAC, NXDN's RAN, M17's CAN; YSF: 1 sends wide voice */
    uint16_t memory;                     /* 0: a VFO, else a channel's number */
    uint8_t squelch, step, power;        /* step: of param_steps; power: 0 none, 1 50 mW */
    bool alone;                          /* tg is one radio's number, not a group's */
    char name[25];
};

static inline uint32_t chan_tx(const struct chan *c) { return c->hz + (uint32_t)c->shift; }

/* params.c: what a channel can have, for the grid, the tiles and the keys */
enum { P_MODE, P_TONE, P_SHIFT, P_SLOT, P_TG, P_CODE, P_POWER, P_STEP, P_SQUELCH, P_NAME, P_NONE };
#define TILES 8
extern const uint32_t param_steps[];
extern const int param_step_count;
const uint8_t *params(int mode);                              /* TILES of them */
const char *mode_name(int mode);
const char *param_name(int p, int mode);
void param_value(const struct chan *c, int p, char *s, int n);
bool param_change(struct chan *c, int p, int d);              /* true: the receiver must start again */

enum { PAGE_HOME, PAGE_TILES, PAGE_HEARD, PAGE_SCOPE, PAGE_ENTRY, PAGE_MORE, PAGE_MENU, PAGE_PICK, PAGE_GPS, PAGE_RADIO, PAGE_APRS, PAGE_SATS };      /* PICK: a list to choose from */
enum { MENU_SCAN, MENU_ZONE, MENU_CONTACT, MENU_HEARD, MENU_SCOPE, MENU_TOOLS, MENU_EDIT, MENU_CHANNEL, MENU_SOUND, MENU_SCREEN, MENU_SELF, MENU_ABOUT, MENUS };      /* the system menu: icons, three a row; S_MENU_SCAN and on are their names */
struct heard { char who[25], to[25]; uint32_t at; uint8_t mode; };     /* at: seconds since the start */
#define HEARDS 12
#define SCOPE 57                                              /* bars, a step apart; the middle one is the channel */

struct home {
    const struct chan *ch;                                    /* CHANNELS of them, the first is the main one */
    uint8_t page, pick;                                       /* pick: the tile, the line */
    uint8_t battery;                                          /* percent, 255 not known */
    bool muted, receiving, scanning, monitor, bluetooth, gps_on;
    bool on_tx;                                               /* a VFO: the knob and the digits change where it transmits */
    bool sending; uint8_t sends;                              /* and which channel */
    int dbm;
    uint32_t utc;                                             /* 0: not known */
    int8_t offset;                                            /* the time zone's, quarters of an hour; NO_OFFSET: not set */
    const struct gps *gps;
    const struct tuner *tuner;                                /* the pages of tools.h */
    const struct aprs *aprs;
    const struct sats *sats;
    char entry[12];                                           /* the digits typed so far */
    const char *zone, *callee;                                /* the zone's name; whom the main channel calls, if it has a name; else empty */
    char who[25], to[25];                                     /* who talks, or talked last; empty: not known */
    char also[40];                                            /* his name and country, from the list of IDs */
    uint8_t slot; int code;                                   /* the signal's; -1 not known */
    uint32_t seconds, now;                                    /* of the call or the talk; since the start */
    uint16_t tone;                                            /* CTCSS heard, tenths of a Hz; 0: none */
    uint8_t note;                                             /* shown for a moment, S_; 0: none */
    const struct heard *heard; int heards;                    /* the last first */
    const int16_t *scope;                                     /* dBm; 0: not measured */
};
#define NO_OFFSET 127
#define TALK_MOST 120                                         /* s */
struct list { int title; int count, at; const char *(*name)(int); void (*value)(int, char *, int); int edit; };      /* title: S_; edit: the place in the value that the knob changes; -1 none */
#define LIST_ROWS 6
void view_home(const struct home *h, const struct list *more);
void view_gps(const struct home *h);                          /* gpsview.c */
void view_radio(const struct home *h);                        /* radioview.c */
void view_aprs(const struct home *h);                         /* aprsview.c */
void view_sats(const struct home *h);                         /* satview.c */
void clock_text(char *s, int n, uint32_t utc);                /* 14:32; 0: --:-- */
void view_start(const char *call);                            /* logo.c: before the first view_home, which clears it */
