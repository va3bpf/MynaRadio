/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
#include "hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "dmr_call.h"
#include "fm_rx.h"
#include "view.h"
#include "config.h"
#include "text.h"
#include "packet.h"
#include "orbit.h"

/* Events to the UI task: from the keypad or, for tests, from the cable (`key N`). */
enum { EV_KEY_DOWN, EV_KEY_UP, EV_KNOB };                     /* EV_KNOB: see knob_steps */
struct event { uint8_t type, code; };
extern QueueHandle_t ui_queue;

/* Each task marks itself alive; the monitor feeds the watchdog only while all of them do. */
enum { BEAT_INPUT, BEAT_UI, BEAT_BT, BEAT_DSP, BEAT_COUNT };
extern volatile TickType_t beat[BEAT_COUNT];
static inline void beat_now(int i) { beat[i] = xTaskGetTickCount(); }

void monitor_task(void *);
void bt_task(void *);
void input_task(void *);
void ui_task(void *);
void dsp_task(void *);

/* Key codes: matrix 0-15 = drive line * 4 + sense column, the direct keys, then the column that is wired to ground. */
enum { KEY_OK, KEY_AB, KEY_BACK, KEY_VM, KEY_3, KEY_6, KEY_9, KEY_HASH, KEY_2, KEY_5, KEY_8, KEY_0, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
       KEY_SIDE1, KEY_SIDE2, KEY_PTT_A, KEY_PTT_B, KEY_PTT_EXT, KEY_1, KEY_4, KEY_7, KEY_STAR, KEY_COUNT };
extern volatile uint32_t keys_test, keys_down, key_presses, knob_clicks;
extern volatile int knob_steps;                                /* turned and not yet acted on, up is positive */
void knob_turn(int n);

/* radio.c */
struct radio { int chip; uint32_t hz; enum bk_mode mode; };   /* chip -1: off */
extern struct radio radio;
void radio_init(void);
bool radio_tune(uint32_t hz, enum bk_mode m);
bool radio_step(uint32_t hz);
void radio_off(void);

/* dsp.c */
enum { DSP_OFF, DSP_FM, DSP_FM_WIDE, DSP_DMR, DSP_SIZE,      /* DSP_SIZE is how DMR is received: from register 0x6F, the wire free for loud speech */
       DSP_P25, DSP_YSF, DSP_NXDN48, DSP_NXDN96, DSP_DSTAR, DSP_M17, DSP_AM, DSP_USB, DSP_LSB, DSP_COUNT };           /* in the order of modes_rx.h */
#define DSP_VOLUMES 10
#define TAP         1024
#define FRAME_LOG   128
struct dmr_frame_log { uint8_t slot, good, f[DMR_AMBE_BYTES]; };
struct dsp {
    volatile uint8_t mode, volume;                            /* DSP_*; 0 to DSP_VOLUMES - 1 */
    volatile bool muted, talking;                             /* the amplifier kept off; something is heard */
    bool both;                                                /* for tests: also decode the timeslot nobody hears */
    uint8_t slot_wanted;                                      /* DMR: 0 either, 1, 2 */
    int8_t slot;                                              /* the one heard, 0 or 1; -1 none yet */
    TickType_t heard;
    uint32_t blocks, late, load, load_max, vocoder_max;       /* CPU clocks; a block is 10.7 ms */
    uint32_t logged, rate;                                    /* rate: of the speech, a second */
    float echo_heard, echo_left;                              /* learning the DAC's way to the ADC: rms before and after */
    float wire_sum, wire_heard; uint32_t wire_n;                          /* squares of what the amplifier gets, ADC steps, at 9.6 kHz */
    bool raw;                                                 /* from the next start on: the raw signal left on the wire */
    float even, tilt;                                         /* DMR speech: its rms, 21000 is full; how much of the low tones is taken out, 0 to 1 */
    uint32_t pieces, held;                                    /* ... 5 ms pieces, and those with a peak that held the gain down */
    uint16_t gather; uint8_t wait;                            /* DMR: samples queued before the sound starts, and then so many 10 ms; from the next start on */
    bool tap_wire;                                            /* `pcm` brings the wire too, 9.6 kHz, 16 to a step, those values odd, the speech's even */
    bool tap_clean;                                           /* `pcm` brings what the other digital modes' receiver gets, 9.6 kHz, 16 to a step */
    uint8_t raw_level;                                        /* for tests: how loud the other modes' raw signal is, 1 to 5; 0: as the mode wants it */
    bool ungated;                                             /* for tests: the speaker stays on in the pauses */
    uint32_t dropped;                                         /* ... 20 ms pieces of silence left out */
    int16_t dbm;                                              /* DSP_SIZE: how strong, while a signal is there */
    bool amp;                                                 /* the speech goes through the idle chip */
    struct { uint32_t values, lost, bursts, most; uint64_t busy, in_bursts; } size;     /* DSP_SIZE: clocks; busy: all the work */
    bool learn;                                               /* do it again at the next start */
    struct dmr_frame_log log[FRAME_LOG];                      /* the voice frames, for comparing with what was sent */
};
extern struct dsp dsp;
extern volatile uint32_t dsp_tapped;
float dsp_gain(void);                                       /* of the speech now, the volume aside */
uint32_t dsp_tap(uint32_t from, int16_t *to, uint32_t n);     /* the speech at dsp.rate, before the volume */
void dsp_mode(int m);
void dsp_beep(void);                                          /* a key's; not over speech */
bool listen(uint32_t hz, int m);
void dsp_rest(void);
bool dsp_give(void);                                          /* talk.c's */

/* talk.c: DMR or FM from the microphone (drivers/tx.c). */
enum { TALK_IDLE, TALK_ON, TALK_OVER };                      /* OVER: talk_end() is due */
struct talk {
    volatile uint8_t state;
    volatile bool stop;                                       /* asks for the end; the superframe is finished first */
    uint32_t src, dst; bool group; uint16_t cc;                /* who calls whom */
    uint16_t power;                                           /* mW, 0: the amplifier stays off */
    uint16_t drive, test_drive;                               /* the amplifier's in this talk; for tests: this instead */
    uint8_t from;                                             /* 0 the microphone, 1 a made-up voice, 2 the same through the automatic level (both as loud as `gain` says, 2 is usual), from 3 on a tone of that times 125 Hz, for tests */
    uint32_t bursts, frames, starved, lost, encode, longest;  /* lost: ADC blocks; encode: clocks for the last voice frame, the most */
    uint32_t stack;                                           /* words its task never used */
    float gain, level, rms, peak;                             /* the microphone's, the automatic one after it, and what the encoder got, 32767 is full */
};
extern struct talk talk;
bool talk_begin(uint32_t hz, uint32_t keys, uint32_t ms, int mode, uint32_t dhz);      /* keys: goes on while one of them is down; 0: until talk.stop. mode: a VFO's; dhz: FM's tone, tenths of a Hz */
void talk_end(void);                                          /* stops and waits; then listen() again */
bool talk_hear(void);                                         /* dsp_task's, while it does not listen */

/* bcast.c: the SI4732, for its page */
extern struct tuner tuner;
extern volatile bool bcast_sounds;                            /* the amplifier is its */
void bcast_open(void), bcast_close(void);
void bcast_run(void);                                         /* often */
bool bcast_hurry(void);                                       /* ... very often */
void bcast_band(int d), bcast_step(int n), bcast_seek(int d), bcast_next(int d);
bool bcast_go(uint32_t khz);
int bcast_mode(void);                                         /* AM, LSB, USB; S_ why not, 0 */
void bcast_tab(void), bcast_cell(int d), bcast_change(int n);  /* the next part below; another setting, 0 the first; the picked one */
void bcast_sweep(void);                                       /* silent, 4 s on FM, 13 on short waves; again: stop */
int bcast_store(void);                                        /* S_ */

/* aprs.c */
extern struct aprs aprs;
extern uint8_t aprs_ssid;
extern uint8_t aprs_frame[256];                               /* dsp.c's: a frame that was heard; aprs_got: its length, 0 when it was read */
extern volatile int aprs_got;
extern volatile uint32_t aprs_good, aprs_bad;
void aprs_start(void);                                        /* once */
void aprs_forget(void);
void aprs_run(void);                                          /* often */
void aprs_config(void);                                       /* the codeplug's, for its page */
void aprs_channel(int d), aprs_often(void);
bool aprs_due(void);
int aprs_send(uint32_t hz, const char *by, const struct gps *g);      /* by: the path, 0 the codeplug's; 0, or S_ why not */
bool talk_data(uint32_t hz, const uint8_t *frame, int n);     /* talk.c: a frame in tones; talk_end() is due after it, too */

/* sats.c */
extern struct sats sats;
void sats_open(bool here, int32_t latitude, int32_t longitude);
void sats_moved(int32_t latitude, int32_t longitude);
void sats_choose(void), sats_way(int d);
void sats_run(uint32_t utc);                                  /* often, also while it sends */

/* clock.c: UTC, seconds since 1970; 0: not known */
void clock_init(void);
void clock_set(uint32_t utc);
uint32_t clock_utc(void);

/* ui.c */
extern volatile uint8_t gps_test;                             /* 0 as the settings and the page want it, 1 on, 2 off */
extern volatile int8_t zone_offered;                          /* the computer's, taken if none is set */
extern volatile bool clock_synced;                            /* set since the start, by GPS or the cable */
extern struct home home;                                      /* what the main screen shows; the VFOs are kept here */
extern volatile int battery_mv;                               /* smoothed; 0: not measured yet */
extern volatile TickType_t cable_put;                         /* when the cable last wrote to it */
extern volatile TickType_t cable_files;                       /* ... or to the fonts, languages and IDs */
extern volatile bool ui_reload;                               /* the cable changed the codeplug */
extern volatile bool ui_files;                                /* the cable changed their directory; false again when it was read */
extern volatile bool ui_resume;                               /* back to the VFO in use, after tests over the cable */
extern volatile uint8_t ui_quiet;                             /* for tests: 1 no signal readings, 2 no drawing, 4 after a talk the receiver stays off, and what was sent can be read */
