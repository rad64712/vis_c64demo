/* Debug view of the audio analysis: level bars, beat light, tempo, onset history. */
#ifndef OVERLAY_H
#define OVERLAY_H

#include "audio.h"
#include "beatclock.h"
#include "fb.h"

typedef struct {
    float onset[SCREEN_W], threshold[SCREEN_W];
    unsigned char beat[SCREEN_W], clock[SCREEN_W], hit[SCREEN_W];
    int next;    /* oldest column, overwritten next */
    float light; /* 1 on a beat, then fades */
} Overlay;

void overlay_update(Overlay *o, const Audio *a, const BeatClock *c, float dt);
void overlay_draw(const Overlay *o, const Audio *a, const BeatClock *c,
                  Framebuffer *fb);

#endif
