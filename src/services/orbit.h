/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Where a satellite is, seen from a place, and when it passes: Plan 13 by James Miller, G3RUH, by way of OpenDMR's satellite.c. In
   float, for low orbits and for elements some weeks old. No OS and no hardware. What takes doubles tools/sats.py has done. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define SAT_WAYS 3                                            /* voice; APRS; another */
struct sat_way { uint32_t down, up; uint16_t tone, arm; };    /* Hz, 0: none; CTCSS for the uplink, and the one that switches it on, tenths of a Hz */
struct sat {                                                  /* a record of the file, as it is there */
    char name[12];
    uint32_t epoch; float part;                               /* UTC, and the rest of the second */
    float sin_i, cos_i, node, e, perigee, anomaly;            /* radians */
    float motion, a, b, node_way, perigee_way, drag, aries;   /* radians a day, km; aries: the sidereal angle at the epoch */
    struct sat_way way[SAT_WAYS];
    uint32_t spare;
};
_Static_assert(sizeof(struct sat) == 112, "tools/sats.py");
struct sat_file { char magic[4]; uint8_t version, count; uint16_t size; uint32_t made; uint32_t zero; };      /* "BT9S", 1; the records follow */
struct spot { float up[3], east[2], north[3], at[3], moves[2]; };
struct look { float elevation, azimuth, range, doppler; };    /* degrees, km; doppler: what a frequency sent to us or from us is off, a part of it */
struct pass { uint32_t from, to, top_at; float top; };        /* top: the highest, degrees */
void orbit_spot(struct spot *s, int32_t latitude, int32_t longitude);      /* 1/100000 degree */
void orbit_look(const struct sat *k, const struct spot *s, uint32_t utc, struct look *l);
bool orbit_pass(const struct sat *k, const struct spot *s, uint32_t from, uint32_t until, struct pass *p);      /* the one that is on, or the next; false: none begins before then */
