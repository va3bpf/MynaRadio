/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The fonts, languages and IDs as the firmware finds them in build/res/flash.bin: tests/test_res.py.
   test_res FLASH IDS: every line of IDS, "number nxdn callsign|more", is looked for; then with a damaged flash. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "ids.h"
#include "res.h"
#include "text.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static uint8_t flash[4 << 20], whole[4 << 20];
static uint32_t r = 1;
static uint64_t bytes, most;
static uint32_t rnd(void) { r ^= r << 13; r ^= r >> 17; return r ^= r << 5; }
void spiflash_read(uint32_t a, void *to, size_t n) { bytes += n + 4; CHECK(n <= 4096); for (uint8_t *p = to; n--; a++) *p++ = flash[a & 0x3FFFFF]; }      /* as the chip: round at its end */
void lcd_window(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
void lcd_pixels(const uint16_t *p, int n) { (void)p; (void)n; }
void lcd_done(void) {}

static void use(const char *language) { res_load(); font_load(); text_language(language); }
static void everything(void) {                                /* must come back, whatever the flash holds */
    char call[16], also[40];
    for (int i = 0; i < S_COUNT; i++) { const char *s = text(i); CHECK(strlen(s) <= TEXT_MOST); boxes_forget(0, 0); box(0, 0, 0, 240, 40, 0, (struct item[]){TEXT(font_roboto26, s, 0, 0, 1, LEFT)}, 1); }
    for (int i = 0; i < 40; i++) { memset(call, 'x', 16); memset(also, 'x', 40); if (ids_find(rnd() % 3 ? 3020000 + rnd() % 9999 : 1000000 + rnd() % 7000000, false, call, also)) CHECK(memchr(call, 0, 16) && memchr(also, 0, 40)); }
    for (int i = 0; i < text_languages() && i < 40; i++) { CHECK(strlen(text_language_code(i)) < 8); text_language_name(i); }
}

int main(int c, char **v) {
    char line[200], call[16], also[40];
    CHECK(c == 3);
    FILE *f = fopen(v[1], "rb"); CHECK(f && fread(whole, 1, sizeof whole, f) == sizeof whole); fclose(f);
    memcpy(flash, whole, sizeof flash);
    use("zh");
    CHECK(res_count() && !strcmp(text(S_MENU), "菜单") && text_whole(&font_roboto14, "鑫Жñ€，α") && text_whole(&font_roboto16, "鑫Жñ€，α") && text_whole(&font_roboto26, "菜单Жñ") && !text_whole(&font_roboto14, "\xEA\xB0\x80"));
    CHECK(text_languages() == 2);
    const char *kept = text(S_MENU);                          /* good while 11 others are asked for, whichever was asked for before */
    for (int n = 0; n < 2000; n++) { kept = text(S_MENU); for (int i = 0; i < 11; i++) text((int)(rnd() % S_COUNT)); CHECK(!strcmp(kept, "菜单")); }
    uint32_t a = 0x62000;                                     /* every sector that may be written, each once, in order */
    for (uint32_t s = 0x62; s < 0x400; s++) if (res_place(s << 12, 4096)) { CHECK(res_where(a) == s << 12 && res_where(a + 4095) == (s << 12) + 4095); a += 4096; }
    CHECK(a == RES_END);
    use("xx"); CHECK(!strcmp(text(S_MENU), "Menu"));

    unsigned found = 0;
    f = fopen(v[2], "rb"); CHECK(f);
    while (fgets(line, sizeof line, f)) {
        char *p; unsigned id = strtoul(line, &p, 10), nxdn = strtoul(p, &p, 10);
        line[strcspn(line, "\n")] = 0; p++;
        bytes = 0;
        bool ok = ids_find(id, nxdn, call, also);
        if (bytes > most) most = bytes;
        char got[60] = "-"; if (ok) snprintf(got, sizeof got, "%s|%s", call, also);
        if (strcmp(got, p)) { printf("%u %u: %s, not %s\n", id, nxdn, got, p); return 1; }
        found += ok;
    }
    fclose(f);

    /* where may be written */
    CHECK(!res_place(0, 4096) && !res_place(0xF000, 4096) && !res_place(0x5F000, 4096) && res_place(0x60000, 4096) && res_place(0x2FF000, 4096) && !res_place(0x2FF000, 4097) && !res_place(0x300000, 4096)
        && !res_place(0x300FFF, 1) && res_place(0x301000, 0xFF000) && !res_place(0xE1000, 4096) && !res_place(0xE0FFF, 2) && res_place(0xE2000, 0x3000) && !res_place(0xE0000, 65536) && !res_place(0x150000, 65536) && res_place(0xD0000, 65536) && !res_place(0x301000, 0xFF001) && !res_place(0x2F0000, 0x20000) && !res_place(0xFFFFF000, 0x2000) && !res_place(0x400000, 1));

    /* a directory cut off: the one before counts; none: English */
    memcpy(flash + 0x61000, whole + 0x60000, 4096); flash[0x61000 + 200] ^= 1; use("zh"); CHECK(res_count());
    flash[0x60000 + 20] ^= 1; use("zh"); CHECK(!res_count() && !strcmp(text(S_MENU), "Menu") && !ids_count() && !ids_find(1234567, false, call, also)); everything();
    /* files that are damaged though the directory is right */
    for (int n = 0; n < 400; n++) {
        memcpy(flash, whole, sizeof flash);
        for (int k = 0; res_nth(k, &(struct res){0}); k++) {}
        res_load();
        struct res x;
        for (int k = 0; res_nth(k, &x); k++) { for (int m = 0; m < 30; m++) flash[res_where(x.at + rnd() % (m < 20 ? 300 : x.length))] = (uint8_t)rnd(); }
        use(n % 2 ? "zh" : "en"); everything();
    }
    printf("%u found, %u bytes read at most\n", found, (unsigned)most);
    return 0;
}
