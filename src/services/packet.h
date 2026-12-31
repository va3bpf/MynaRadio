/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* APRS 1.0.1 in AX.25 frames, after OpenDMR's parser: who, where (plain, compressed, Mic-E, objects), how fast, and the text. And a
   station's own beacon. No OS and no hardware. Places are in 1/100000 degree, as the GPS has them. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct packet {
    char call[10];                                            /* "N0CALL-15", or an object's name */
    char symbol[2];                                           /* '/' or '\\' or an overlay, and the sign: "/>" a car */
    bool place, moves;
    int32_t latitude, longitude;
    uint16_t speed, course;                                   /* km/h, degrees; if it moves */
    char text[40];                                            /* UTF-8, cut at a character */
};
bool packet_read(const uint8_t *frame, int n, struct packet *p);      /* false: broken, or of a kind that tells nothing here */
/* "!4903.50N/07201.75W>": into `to`, at most 128 bytes; its length, 0: no such callsign. path: "WIDE1-1,WIDE2-1". course -1: it stands. */
#define PACKET_ROOM 128
int packet_beacon(uint8_t *to, const char *call, int ssid, const char *path, const char symbol[2], int32_t latitude, int32_t longitude, int speed, int course, const char *text);
uint32_t place_way(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, int *bearing);     /* metres, and the direction there, degrees */
