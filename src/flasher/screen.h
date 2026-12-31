/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
enum { FL_WAIT, FL_WRITE, FL_CHECK, FL_DONE, FL_BROKEN };    /* BROKEN: the flash is half written and nobody sends */
struct progress { int state, page, pages, ms; const char *version; };      /* ms: since the first page */
void screen(const struct progress *p);
