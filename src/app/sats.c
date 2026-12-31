/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The satellites' page: when each passes next, and one of them on the air, its frequencies corrected as it flies by. The list is in
   the memory that only FM leaves free, so it is read and worked out again after anything else was received or sent; the one that
   is open is kept. */
#include <string.h>
#include "app.h"
#include "res.h"

#define DAYS 2                                                /* looked ahead */
FM_ONLY static struct { bool there; struct sat sat[SATS]; struct sat_line line[SATS]; } list;
struct sats sats = {.line = list.line};
static struct sat one;
static struct spot spot;
static uint32_t retuned;

static bool file(struct sat_file *h, uint32_t *at) {
    struct res r;
    if (!res_find("SATS", 0, &r) || r.length < sizeof *h) return false;
    res_read(r.at, h, sizeof *h);
    *at = r.at + sizeof *h;
    return !memcmp(h->magic, "BT9S", 4) && h->version == 1 && h->size == sizeof(struct sat) && r.length >= sizeof *h + h->count * sizeof(struct sat);
}
static void load(void) {
    struct sat_file h;
    uint32_t at;
    list.there = true;
    sats.count = sats.done = 0;
    if (!file(&h, &at)) return;
    sats.count = h.count > SATS ? SATS : h.count; sats.made = h.made;
    res_read(at, list.sat, (uint32_t)sats.count * sizeof *list.sat);
    for (int i = 0; i < sats.count; i++) { list.sat[i].name[11] = 0; list.line[i] = (struct sat_line){.sat = (uint8_t)i}; memcpy(list.line[i].name, list.sat[i].name, 12); }
}
static bool before(const struct sat_line *a, const struct sat_line *b) { return a->known != b->known ? a->known : !a->from != !b->from ? a->from : a->from < b->from; }

static void doppler(const struct look *l) {
    const struct sat_way *w = &one.way[sats.way];
    sats.down = w->down; sats.up_hz = w->up; sats.tone = w->tone; sats.arm = w->arm;
    sats.off = (int)((float)w->down * l->doppler);
    sats.now_down = w->down ? w->down + (uint32_t)sats.off : 0;
    sats.now_up = w->up ? w->up - (uint32_t)(int)((float)w->up * l->doppler) : 0;
}
static void arc(void) {
    struct look l;
    for (int i = 0; i <= SAT_ARC; i++) {
        orbit_look(&one, &spot, sats.one.from + (sats.one.to - sats.one.from) * (uint32_t)i / SAT_ARC, &l);
        float r = 50 * (90 - (l.elevation < 0 ? 0 : l.elevation)) / 90, a = l.azimuth * .017453293f;
        sats.arc[i][0] = (int8_t)(r * __builtin_sinf(a)); sats.arc[i][1] = (int8_t)(-r * __builtin_cosf(a));
    }
}
static void listens(void) {                                   /* on the downlink of the open one, else on the first's */
    uint32_t hz = sats.now_down ? sats.now_down : 145800000;
    sats.shown = hz;
    listen(hz, MODE_FM_WIDE);
}

void sats_open(bool here, int32_t latitude, int32_t longitude) {
    sats.here = here;
    if (here) orbit_spot(&spot, latitude, longitude);
    listens();                                                /* clears the list */
}
void sats_moved(int32_t latitude, int32_t longitude) {        /* the place has become known, or is another */
    orbit_spot(&spot, latitude, longitude);
    if (!talk.state) for (int i = 0; i < sats.count; i++) list.line[i].known = false;
    sats.here = true;
}
void sats_choose(void) {
    if (!sats.count || !list.there || !list.line[sats.pick].known) return;
    sats.one = list.line[sats.pick];
    one = list.sat[sats.one.sat];
    sats.ways = 0;
    for (int i = SAT_WAYS; i--; ) if (one.way[i].down || one.way[i].up) { sats.ways |= (uint8_t)(1 << i); sats.way = (uint8_t)i; }
    sats.open = true; retuned = 0;
    if (sats.one.from) arc();
    sats_run(clock_utc());
    listens();
}
void sats_way(int d) {
    if (!sats.ways) return;
    do sats.way = (uint8_t)((sats.way + d + SAT_WAYS) % SAT_WAYS); while (!(sats.ways >> sats.way & 1));
    retuned = 0;
    sats_run(clock_utc());
    listens();
}
void sats_run(uint32_t utc) {
    if (!talk.state && !list.there) load();
    if (!utc || !sats.here) return;
    if (sats.open && retuned != utc) {
        struct look l;
        retuned = utc;
        if (utc > sats.one.to && sats.one.from) { struct pass p; if (orbit_pass(&one, &spot, utc + 30, utc + DAYS * 86400, &p)) { sats.one.from = p.from; sats.one.to = p.to; sats.one.top = p.top; arc(); } }
        orbit_look(&one, &spot, utc, &l);
        sats.elevation = l.elevation; sats.azimuth = l.azimuth; sats.range = l.range; sats.up = l.elevation >= 0;
        sats.age = (uint16_t)(utc > one.epoch ? (utc - one.epoch) / 86400 : 0);
        doppler(&l);
        int far = (int)(sats.now_down - sats.shown);
        if (!talk.state && sats.now_down && (far > 250 || far < -250) && radio_step(sats.now_down)) sats.shown = sats.now_down;
    }
    if (talk.state || sats.open) return;
    for (int n = 0, i = 0; i < sats.count && n < 2; i++) {    /* two a time: some 10 ms */
        struct sat_line *k = &list.line[i];
        if (k->known && (!k->from || k->to >= utc)) continue;
        struct pass p;
        n++;
        k->known = true; k->from = k->to = 0;
        if (orbit_pass(&list.sat[k->sat], &spot, utc, utc + DAYS * 86400, &p)) { k->from = p.from; k->to = p.to; k->top = p.top; }
        struct sat_line x = *k;
        int j = i;
        while (j > 0 && before(&x, &list.line[j - 1])) { list.line[j] = list.line[j - 1]; j--; }
        while (j + 1 < sats.count && before(&list.line[j + 1], &x)) { list.line[j] = list.line[j + 1]; j++; }
        list.line[j] = x;
        if (j > i) i--;
    }
    sats.done = 0;
    for (int i = 0; i < sats.count; i++) sats.done += list.line[i].known;
}
