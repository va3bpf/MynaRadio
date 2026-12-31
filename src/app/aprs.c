/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* APRS: who was heard, and our own beacon. The frames come from dsp.c on every FM channel, whatever page is seen. A beacon goes out
   when PTT is pressed on the page, or, if that was asked for there, every so many minutes as long as the page is seen. */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "tx.h"

#define MAGIC 0x41505253u
__attribute__((section(".keep"))) static struct { uint32_t magic, count; struct aprs_heard h[APRS_HEARD]; } heard;      /* it survives a reset */
struct aprs aprs = {.heard = heard.h};
static char path[25], symbol[2];
static uint32_t due;                                          /* the next one by itself, s since the start */

void aprs_start(void) {
    if (heard.magic != MAGIC || heard.count > APRS_HEARD || reset_cause & 2) memset(&heard, 0, sizeof heard);
    heard.magic = MAGIC;
    for (int i = 0; i < APRS_HEARD; i++) { heard.h[i].at = 0; heard.h[i].call[9] = 0; heard.h[i].text[39] = 0; }
    aprs.count = (int)heard.count;
}
void aprs_forget(void) { heard.count = 0; aprs.count = aprs.pick = 0; aprs.open = false; }
static void take(const struct packet *p) {
    struct aprs_heard n = {.latitude = p->latitude, .longitude = p->longitude, .utc = clock_utc(), .at = xTaskGetTickCount() / 1000 + 1, .course = p->course, .speed = p->speed > 255 ? 255 : (uint8_t)p->speed, .how = (uint8_t)((p->place ? APRS_PLACE : 0) | (p->moves ? APRS_MOVES : 0))};
    memcpy(n.call, p->call, sizeof n.call); memcpy(n.symbol, p->symbol, 2); memcpy(n.text, p->text, sizeof n.text);
    int i = 0, picked = aprs.pick;
    while (i < aprs.count && strcmp(heard.h[i].call, n.call)) i++;
    if (i == aprs.count) { if (aprs.count < APRS_HEARD) aprs.count++; else i--; }
    else {                                                    /* what this one does not say, the one before did */
        const struct aprs_heard *was = &heard.h[i];
        if (!p->place && was->how) { n.latitude = was->latitude; n.longitude = was->longitude; n.how = was->how; n.course = was->course; n.speed = was->speed; memcpy(n.symbol, was->symbol, 2); }
        if (!n.text[0]) memcpy(n.text, was->text, sizeof n.text);
    }
    if (aprs.open || picked) aprs.pick = picked == i ? 0 : picked < i ? picked + 1 : picked;      /* the same one stays picked */
    if (aprs.pick >= aprs.count) aprs.pick = aprs.count - 1;
    memmove(heard.h + 1, heard.h, (size_t)i * sizeof n);
    heard.h[0] = n;
    heard.count = (uint32_t)aprs.count;
}
void aprs_run(void) {
    struct packet p;
    int n = aprs_got;
    if (!n || talk.state) return;
    bool good = packet_read(aprs_frame, n, &p);
    aprs_got = 0;
    if (!good) return;
    aprs.frames++;
    take(&p);
}

/* Its record of the codeplug, the first; what is not there is as usual. */
static void record(struct cp_aprs *r) { cp_read(CP_APRS, 1, r); }
void aprs_config(void) {
    struct cp_aprs r;
    struct cp_station s;
    record(&r);
    aprs.hz = r.hz >= 108000000 && r.hz <= 660000000 ? r.hz : 144390000;
    memcpy(path, r.path[0] ? r.path : "WIDE1-1,WIDE2-1", r.path[0] ? sizeof r.path : 16); path[24] = 0;
    memcpy(symbol, r.symbol[0] && r.symbol[1] ? r.symbol : "/[", 2);
    aprs.each = r.interval_s;
    cp_read(CP_STATION, settings.station, &s);
    aprs_ssid = s.ssid <= 15 && s.ssid ? s.ssid : 7;          /* a handheld's */
    if (settings.call[0]) snprintf(aprs.call, sizeof aprs.call, "%.7s-%u", settings.call, aprs_ssid); else aprs.call[0] = 0;
}
uint8_t aprs_ssid;
static void store(void) {
    struct cp_aprs r;
    if (config_partial) return;
    record(&r);
    r.hz = aprs.hz;
    if (!r.name[0]) memcpy(r.name, "APRS", 5);
    config_lock(true); cp_write(CP_APRS, 1, &r); config_lock(false);
}
void aprs_channel(int d) {                                    /* where it is common: North America, China, Europe, Australia, Japan, Brazil, by satellite; and what the codeplug has */
    static const uint32_t hz[] = {144390000, 144640000, 144800000, 145175000, 144660000, 145570000, 145825000};
    int i = 0, all = sizeof hz / sizeof *hz;
    while (i < all && hz[i] != aprs.hz) i++;
    aprs.hz = hz[i == all ? 0 : (i + d + all) % all];
    store();
}
void aprs_often(void) {
    static const uint16_t each[] = {0, 120, 300, 600, 1800};
    int i = 0;
    while (i < 4 && each[i] <= aprs.each) i++;
    aprs.each = each[aprs.each >= 1800 ? 0 : i];              /* until the page is left: the codeplug keeps its own */
    due = xTaskGetTickCount() / 1000 + aprs.each;
}
bool aprs_due(void) { return aprs.each && (int32_t)(xTaskGetTickCount() / 1000 - due) >= 0; }

/* 0: it is on the air; else what is missing, S_ */
int aprs_send(uint32_t hz, const char *by, const struct gps *g) {
    uint8_t f[PACKET_ROOM];
    due = xTaskGetTickCount() / 1000 + aprs.each;
    if (config_partial) return S_CANNOT_SEND;
    if (!settings.call[0]) return S_NO_CALL;
    if (!aprs.here) return S_NO_PLACE;
    if (!exciter_band(hz)) return S_OUT_OF_BAND;
    if (!exciter_drive(hz, 50)) return S_NO_CALIBRATION;
    bool moves = g->fix && g->moves && g->course_known;
    int n = packet_beacon(f, settings.call, aprs_ssid, by ? by : path, symbol, aprs.latitude, aprs.longitude, moves ? g->speed / 10 : 0, moves ? g->course : -1, "Myna");
    if (!n) return S_NO_CALL;
    talk.power = 50;
    if (!talk_data(hz, f, n)) return S_CANNOT_SEND;
    aprs.sent = xTaskGetTickCount() / 1000 + 1;
    return 0;
}
