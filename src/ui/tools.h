/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the pages of the tools show, as plain data: the broadcast radio, APRS, the satellites. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "rds.h"

enum { TUNER_AM, TUNER_LSB, TUNER_USB };                      /* outside of FM */
enum { TUNER_FM, TUNER_LW, TUNER_MW, TUNER_SW, TUNER_BANDS };
extern const struct tuner_band { uint32_t from, to; } tuner_bands[TUNER_BANDS];      /* kHz */
/* The parts of the short waves. V/M goes through the first TUNER_STOPS of them; the rest only have a name. first: kHz, before one was there */
#define TUNER_STOPS 18
#define TUNER_PARTS 23
extern const struct tuner_part { uint16_t from, to, first; uint8_t metres; bool ham; } tuner_parts[TUNER_PARTS];
#define TUNER_PAST 58
#define TUNER_BARS 75
struct tuner_more {
    uint8_t past[TUNER_PAST];                                 /* how strong it was, each half second, the last one last */
    struct { uint32_t hz; uint8_t mode; char name[25]; } near[2];      /* the stored ones below and above; 0: none */
    uint8_t bars[TUNER_BARS];                                 /* the sweep: dBuV + 1, 0 not measured */
};
struct tuner {
    bool on, fault, valid, stereo;                            /* fault: the chip does not answer */
    uint8_t band, rssi, snr;                                  /* dBuV, dB */
    int8_t seeking;                                           /* up, down; 0: not */
    uint8_t stored, count;                                    /* the number of this station, 0: it is not; how many there are */
    uint32_t khz, groups;
    uint16_t hz; uint8_t mode, loading;                       /* above khz, sidebands only; TUNER_AM ...; the patch: percent + 1, 0: not now */
    int16_t beat;                                             /* Hz, for a crystal that is off */
    char name[25];                                            /* as it is stored */
    struct rds rds;
    uint8_t tab; int8_t edit;                                 /* the part below, TAB_; the setting that the knob changes, CELL_, -1: the frequency */
    uint16_t step, antenna; const char *width;                /* kHz, with a sideband Hz; the capacitor's step; "4k", 0: by itself */
    int8_t gain; bool soft; uint8_t volume;                   /* -1: by itself, else the steps taken away */
    struct tuner_more *more;                                  /* only while `on` */
    uint32_t from, swept;                                     /* a sweep: its first kHz; when, seconds since the start, 0: none */
    uint16_t each; int8_t sweeping;                           /* its kHz a bar; the bar that is measured, -1: none */
};
enum { TAB_BARS, TAB_STATIONS, TAB_TEXT, TABS };
enum { CELL_STEP, CELL_WIDTH, CELL_GAIN, CELL_VOLUME, CELL_BFO, CELL_SOFT, CELL_SNR, CELL_ANTENNA, CELL_COUNT };

#define APRS_HEARD 12
struct aprs_heard {
    char call[10], symbol[2];
    int32_t latitude, longitude;
    uint32_t utc, at;                                         /* 0: not known; seconds since the start */
    uint16_t course; uint8_t speed, how;                      /* km/h; how: APRS_ */
    char text[40];
};
enum { APRS_PLACE = 1, APRS_MOVES = 2 };
struct aprs {
    uint32_t hz;
    int count, pick;
    bool open;                                                /* the picked one's own page */
    const struct aprs_heard *heard;                           /* the last first */
    bool here;                                                /* our own place is known */
    int32_t latitude, longitude;
    char call[14];                                            /* our own, with the SSID; empty: not set */
    uint16_t each;                                            /* a beacon every so many s; 0: only by PTT */
    uint32_t sent;                                            /* seconds since the start; 0: none */
    uint32_t frames;
};

#define SATS 32
struct sat_line { char name[12]; uint32_t from, to; float top; uint8_t sat; bool known; };
#define SAT_ARC 24
struct sats {
    int count, pick, done;                                    /* done: of so many the next pass is known */
    bool open, here, up;                                      /* up: the open one is above the horizon */
    uint32_t made;                                            /* the orbits' date, UTC */
    const struct sat_line *line;                              /* the next to rise first; not while it sends */
    struct sat_line one;                                      /* the open one: this, and all below */
    float elevation, azimuth, range;
    int8_t arc[SAT_ARC + 1][2];                               /* its way over the sky, 50 is the horizon: east, south */
    uint32_t down, now_down, up_hz, now_up; int off;          /* nominal and with the Doppler shift; that of the downlink, Hz */
    uint16_t tone, arm;
    uint8_t way, ways;                                        /* which of its frequencies, voice, APRS, other; a bit for each it has */
    uint32_t shown;                                           /* where the receiver is */
    uint16_t age;                                             /* days since its orbit was measured */
};
