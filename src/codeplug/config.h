/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The codeplug as the firmware uses it: channels, zones and contacts by their numbers, the settings in the RAM. No OS:
   only one task writes, or what writes holds config_lock(). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "codeplug.h"
#include "view.h"

struct settings {
    struct chan ch[CHANNELS];                                 /* the three in use, wherever they are from */
    uint16_t zone;                                            /* 0: all channels */
    uint32_t id;                                              /* DMR's and P25's */
    uint16_t nxdn;                                            /* NXDN's */
    char call[13];
    char language[9];                                         /* "zh"; empty: English */
    uint8_t station;                                          /* whose the three above are */
    uint8_t volume, light;                                    /* light: seconds until the screen goes dark, 0: never */
    uint8_t bright;                                           /* of both lights, 1 to 10 */
    bool muted, gps;                                          /* gps: it sets the clock */
    bool placed; int32_t latitude, longitude;                 /* where the radio was last, or is; 1/100000 degree */
    int8_t offset;                                            /* the time zone, quarters of an hour from UTC; NO_OFFSET: not set */
};
extern struct settings settings;

void config_load(void);                                       /* at the start; the settings of the builds before are taken over once */
void config_again(void);                                      /* after the cable changed the codeplug: all but the VFOs */
extern volatile bool config_partial;                          /* the cable writes it, or was cut off while it did: nothing is sent, nothing is stored */
bool config_begin(void), config_end(void);                    /* that write */
bool config_save(void);                                       /* writes what changed */

/* Which numbers of a table have something in them: channels, contacts, zones. */
int config_count(enum cp_table t);
unsigned config_nth(enum cp_table t, int row);                /* the row-th's number; 0: none */
int config_row(enum cp_table t, unsigned number);             /* its row, 0 if it is not there */
void config_name(enum cp_table t, unsigned number, char s[25]);

bool channel_get(unsigned number, struct chan *c);            /* false: it is empty */
bool channel_put(unsigned number, const struct chan *c);      /* what a struct chan does not have stays as it was */
bool channel_delete(unsigned number);                         /* from the zones and lists, too */
unsigned channel_free(void);                                  /* the first empty one; 0: none */
unsigned channel_next(unsigned number, int d);                /* in the zone in use, round; 0: it is empty. number 0: from its begin or end */
bool zone_has(unsigned zone, unsigned channel);
bool zone_add(unsigned zone, unsigned channel);

struct person { uint32_t number; uint8_t kind; uint16_t modes; char name[25]; };
bool contact_get(unsigned number, struct person *p);
unsigned contact_find(uint32_t number, uint8_t kind, uint8_t mode);     /* CP_CONTACT_KIND_; 0: not known */
unsigned contact_of(const struct chan *c);                    /* the one that it calls */
bool contact_use(unsigned number, struct chan *c);            /* false: not for this mode */

void config_lock(bool on);                                    /* app/ui.c's; nothing on the PC */
