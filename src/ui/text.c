/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A language file (tools/res.py): a header, for each text the hash of its name and its place, in the order of the hashes, then
   the texts. There is no room in the RAM for all of them, so those in use are kept and the rest is looked for in the flash. */
#include <stdio.h>
#include <string.h>
#include "gfx.h"
#include "text.h"
#include "res.h"

static const char *const english[] = {
#define X(name, english) english,
    TEXTS(X)
#undef X
};
static const char *const key[] = {
#define X(name, english) #name,
    TEXTS(X)
#undef X
};
struct head { char magic[4]; uint8_t version, zero; uint16_t count; char code[8], name[24], english[16]; };
struct place { uint32_t hash; uint16_t at, zero; };
_Static_assert(sizeof(struct head) == 56 && sizeof(struct place) == 8, "tools/res.py");

#define KEPT 12
static struct { uint8_t id; char s[TEXT_MOST + 1]; } kept[KEPT];     /* id: from 1, 0 nothing */
static uint16_t used[KEPT], now;
_Static_assert(S_COUNT < 255, "");
static uint32_t file, length;                                 /* the language in use; 0: English */
static uint16_t count;

static bool open(const struct res *r, struct head *h) {
    res_read(r->at, h, sizeof *h);
    h->code[7] = h->name[23] = h->english[15] = 0;
    return !memcmp(h->magic, "BT9L", 4) && h->version == 1 && sizeof *h + h->count * sizeof(struct place) <= r->length;
}
void text_language(const char *code) {
    struct res r;
    struct head h;
    memset(kept, 0, sizeof kept);
    file = 0;
    if (res_find("LANG", code, &r) && open(&r, &h)) { file = r.at; length = r.length; count = h.count; }
}

/* A printf format must ask for what the English one does. */
static const char *next(const char *s, size_t *n) {
    for (; (s = strchr(s, '%')); s++) { *n = 1 + strspn(s + 1, "-+ #0123456789.l"); if (s[*n]) { ++*n; return s; } }
    return 0;
}
static bool alike(const char *a, const char *b) {
    for (size_t n = 0, m = 0;; a += n, b += m) {
        a = next(a, &n); b = next(b, &m);
        if (!a || !b) return !a && !b;
        if (n != m || memcmp(a, b, n)) return false;
    }
}
static bool fetch(int id, char s[TEXT_MOST + 1]) {
    uint32_t hash = 2166136261u;
    for (const char *p = key[id]; *p; ) hash = (hash ^ (uint8_t)*p++) * 16777619u;
    for (int lo = 0, hi = count - 1; lo <= hi; ) {
        int m = (lo + hi) / 2;
        struct place p;
        res_read(file + sizeof(struct head) + (uint32_t)m * sizeof p, &p, sizeof p);
        if (p.hash < hash) lo = m + 1;
        else if (p.hash > hash) hi = m - 1;
        else {
            if (p.at >= length) return false;
            uint32_t n = length - p.at < TEXT_MOST ? length - p.at : TEXT_MOST;
            res_read(file + p.at, s, n);
            s[n] = 0;
            return alike(s, english[id]);
        }
    }
    return false;
}
const char *text(int id) {
    if (!file) return english[id];
    int old = 0;
    now++;
    for (int i = 0; i < KEPT; i++) {
        if (kept[i].id == id + 1) { used[i] = now; return kept[i].s; }
        if ((uint16_t)(now - used[i]) > (uint16_t)(now - used[old])) old = i;
    }
    kept[old].id = (uint8_t)(id + 1);
    used[old] = now;
    if (!fetch(id, kept[old].s)) snprintf(kept[old].s, sizeof kept[old].s, "%s", english[id]);
    return kept[old].s;
}

/* ---- the choice ---- */
static bool nth(int i, struct head *h) {
    struct res r;
    for (int k = 0; res_nth(k, &r); k++) if (!memcmp(r.kind, "LANG", 4) && open(&r, h) && !--i) return true;
    return false;
}
int text_languages(void) { struct head h; int n = 1; while (nth(n, &h)) n++; return n; }
const char *text_language_code(int i) {
    static char s[8];
    struct head h;
    snprintf(s, sizeof s, "%s", i && nth(i, &h) ? h.code : "en");
    return s;
}
const char *text_language_name(int i) {
    static char s[24];
    struct head h;
    if (!i || !nth(i, &h)) return "English";
    snprintf(s, sizeof s, "%s", text_whole(&font_roboto16, h.name) ? h.name : h.english);
    return s;
}
