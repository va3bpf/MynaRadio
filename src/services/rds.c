/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#include <string.h>
#include "rds.h"
static char sign(unsigned c) { return c >= 32 && c < 127 ? (char)c : ' '; }      /* its own letters beyond ASCII are left out */
static void trimmed(char *to, const char *s, int n) {
    int from = 0;
    while (from < n && s[from] == ' ') from++;
    while (n > from && s[n - 1] == ' ') n--;
    memcpy(to, s + from, (size_t)(n - from)); to[n - from] = 0;
}
/* Another name: after the last ones, or, if it only moved on by some letters, those that are new. */
static void add(struct rds *r, const char *name) {
    char all[33 + 9];
    if (!r->said[0]) strcpy(r->said, r->name);
    size_t n = strlen(r->said), m = strlen(name), k = n < m ? n : m;
    while (k > 2 && memcmp(r->said + n - k, name, k)) k--;
    memcpy(all, r->said, n);
    if (k <= 2) { k = 0; if (n) all[n++] = ' '; }
    strcpy(all + n, name + k);
    n = strlen(all);
    const char *from = all;
    if (n > sizeof r->said - 1) { from += n - (sizeof r->said - 1); while (*from && from[-1] != ' ') from++; if (!*from) from = name; }      /* whole words */
    strcpy(r->said, from);
}
void rds_group(struct rds *r, const uint16_t b[4], uint8_t errors) {
    #define BAD(i) ((errors >> (6 - 2 * (i)) & 3) > 1)
    if (!BAD(0)) {
        if (!r->pi) r->pi = b[0];
        if (r->pi == b[0]) r->other = 0;
        else { if (++r->other < 4) return; memset(r, 0, sizeof *r); r->pi = b[0]; }      /* one alone was heard wrong */
    }
    if (BAD(1)) return;
    int kind = b[1] >> 12;
    if (kind == 0 && !BAD(3)) {                               /* the name, two letters at a time; it counts when all four came twice alike */
        int at = (b[1] & 3) * 2;
        char v[2] = {sign(b[3] >> 8), sign(b[3] & 255)};
        if (memcmp(r->next + at, v, 2)) { memcpy(r->next + at, v, 2); r->named = 0; }
        else if ((r->named |= (uint8_t)(1u << at / 2)) == 15) {
            char name[9];
            trimmed(name, r->next, 8);
            if (r->name[0] && name[0] && strcmp(name, r->name)) add(r, name);
            if (name[0]) strcpy(r->name, name);
        }
    } else if (kind == 2) {
        bool b_type = b[1] >> 11 & 1;
        uint8_t flag = (uint8_t)(1 + (b[1] >> 4 & 1));
        if (flag != r->flag) { r->flag = flag; r->got = 0; r->whole = false; memset(r->line, ' ', sizeof r->line); }
        int n = b_type ? 2 : 4, at = (b[1] & 15) * n;
        for (int i = 0; i < n; i++) {
            int k = b_type ? 3 : 2 + i / 2;
            if (BAD(k)) return;
            unsigned c = i & 1 ? b[k] & 255 : b[k] >> 8;
            if (c == 13) { memset(r->line + at + i, ' ', (size_t)(64 - at - i)); r->got |= ~0u << (b[1] & 15); break; }      /* the end */
            r->line[at + i] = sign(c);
        }
        r->got |= 1u << (b[1] & 15);
        if ((r->got & 0xFFFF) == 0xFFFF) { trimmed(r->text, r->line, 64); r->got = 0; r->whole = true; }
        else if (!r->whole) {                                 /* the beginning of a new one, as far as it is there */
            int k = 0;
            while (r->got >> k & 1) k++;
            if (k * n >= 12) trimmed(r->text, r->line, k * n);
        }
    }
}
