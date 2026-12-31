/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A station's name and text (RDS, IEC 62106; RBDS). No OS and no hardware. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct rds { char name[9], text[65], said[33]; char next[8], line[64]; uint32_t got; uint8_t named, flag, other; bool whole; uint16_t pi; };      /* next, line: as they come in; said: the last names one after the other, for the stations that send a text in place of their name, empty while there was one alone; other: how often another station's number came one after the other; whole: all of the text has been there */
void rds_group(struct rds *r, const uint16_t b[4], uint8_t errors);      /* a new station: clear it */
