/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* From OpenDMR (src/services/mic_level.c, by the same author), with its numbers, which were set beside an IC-705, but for the most gain.
   The bass goes first: close to the mouth it has most of the power, and no small speaker plays it. Then the power of the
   speech is followed over the pieces that are speech, well over the noise, which is the quietest pieces' power. After a
   pause the first 0.15 s of speech set the level; within a phrase it moves slowly, and the stresses stay. Very quiet
   sounds never raise the gain, it is 20 dB at most, and in a pause it goes back to 1. It changes in a straight line
   within a piece; only a piece that would clip gets less at once. */
#include "miclevel.h"
#define TARGET  22000000.0f                                  /* the loud part of the speech; the whole is then at about -19 dBFS */
#define SPEECH  17000.0f                                     /* -48 dBFS: less is no speech */
#define OVER    8.0f                                         /* ... nor what is less than 9 dB over the noise */
#define MOST    10.0f                                        /* 20 dB; OpenDMR 10 */
#define LEAST   .1f
#define PEAK    29000.0f
#define ONSET   15                                           /* pieces that set the level after a pause */
#define PAUSE   20                                           /* pieces without speech */

void miclevel_begin(struct miclevel *m, float speech) { *m = (struct miclevel){.speech = speech > 0 ? speech : TARGET, .noise = 2000, .gain = 1, .end = 1, .quiet = PAUSE}; }

static void follow(struct miclevel *m, float power) {
    m->noise += power < m->noise ? (power - m->noise) * .25f : m->noise * (1 / 256.0f) + 1;      /* up 1.7 dB a second */
    if (power < SPEECH || power < OVER * m->noise) { if (m->quiet < PAUSE) m->quiet++; return; }
    if (m->quiet == PAUSE) m->onset = ONSET;
    m->quiet = 0;
    m->speech += (power - m->speech) * (power > m->speech ? m->onset ? .5f : 1 / 16.0f : m->onset ? .25f : 1 / 256.0f);
    if (m->onset) m->onset--;
}

void miclevel_run(struct miclevel *m, int16_t x[MIC_PIECE]) {
    float y[MIC_PIECE], sum = 0, peak = 1;
    for (int i = 0; i < MIC_PIECE; i++) {                    /* a Butterworth high-pass at 250 Hz */
        float in = x[i], o = .870300f * (in - 2 * m->x1 + m->x2) + 1.723755f * m->y1 - .757568f * m->y2, a = o < 0 ? -o : o;
        m->x2 = m->x1; m->x1 = in; m->y2 = m->y1; m->y1 = y[i] = o;
        sum += o * o;
        if (a > peak) peak = a;
    }
    follow(m, sum / MIC_PIECE);
    float gain = __builtin_sqrtf(TARGET / m->speech), most = PEAK / peak;
    if (gain > MOST) gain = MOST;
    if (gain < LEAST) gain = LEAST;
    if (m->quiet == PAUSE && gain > 1) gain = m->gain + (1 - m->gain) * .125f;
    m->gain = gain;
    float from = m->end < most ? m->end : most, to = gain < most ? gain : most, step = (to - from) / MIC_PIECE;
    for (int i = 0; i < MIC_PIECE; i++) x[i] = (int16_t)(y[i] * (from += step));
    m->end = to;
}
