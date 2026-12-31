/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the GPS module says (NMEA 0183), the calendar, and what a place and a time tell: the locator, the sun. No OS and
   no hardware: tests/test_gps.py. Angles are in 1/100000 degree, north and east positive; times are UTC, seconds since 1970. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GPS_SATS 24
#define GPS_NEXT 20
struct gps_sat { uint8_t number, elevation, snr, system; uint16_t azimuth; };      /* snr: dB-Hz, 0: not received; system: the talker's second letter, 'P' GPS */
struct gps {
    char line[84]; uint8_t length;                            /* the sentence so far */
    uint8_t fix;                                              /* 0 none, 2 without the height, 3 */
    uint8_t mode;                                             /* ... as the last GSA has it */
    uint8_t used, count;                                      /* satellites in use, in sats */
    bool place, height_known, moves, course_known;            /* place: of the last fix, which may be gone */
    uint16_t hdop;                                            /* hundredths; 0: not known */
    int32_t latitude, longitude;
    int16_t height;                                           /* m */
    uint16_t speed, course;                                   /* tenths of km/h; degrees */
    uint32_t utc;                                             /* of the last fix; 0: none yet */
    uint32_t good, bad;                                       /* sentences */
    struct gps_sat sats[GPS_SATS];                            /* GPS first, then the others; whole lists only, the module takes most of a second for one */
    uint8_t part, coming; struct gps_sat next[GPS_NEXT];      /* one system's list on its way: sentences that are here, satellites in them */
};
bool gps_feed(struct gps *g, char c);                         /* true: utc is new, and it is now */
void gps_lost(struct gps *g);                                 /* the module is off: what is still known of the place stays */

struct date { int year; uint8_t month, day, hour, minute, second, weekday; };      /* weekday: 0 Sunday */
struct date date_of(uint32_t utc);
uint32_t date_utc(int year, int month, int day);              /* 0 o'clock */

void locator(int32_t latitude, int32_t longitude, char s[7]);
bool locator_place(const char *s, int32_t *latitude, int32_t *longitude);      /* its middle; 4 or 6 characters */
struct sun { float sin_declination, cos_declination, longitude, noon; };           /* where it is overhead, degrees; noon: UTC at 0 degrees, hours */
struct sun sun_at(uint32_t utc);
bool sun_day(int32_t latitude, int32_t longitude, uint32_t utc, uint32_t *rise, uint32_t *set);      /* of the day whose noon is the nearest; false: it does not rise or not set */
