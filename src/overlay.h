/* Debug view of the audio analysis: level bars, beat light, onset history.
** It never uses light green or yellow, so the host can tell the traces apart. */
#ifndef OVERLAY_H
#define OVERLAY_H

#include "audio.h"
#include "fb.h"

typedef struct {
    float onset[SCREEN_W], threshold[SCREEN_W];
    unsigned char beat[SCREEN_W];
    int next;    /* oldest column, overwritten next */
    float light; /* 1 on a beat, then fades */
} Overlay;

void overlay_update(Overlay *o, const Audio *a, float dt);
void overlay_draw(const Overlay *o, const Audio *a, Framebuffer *fb);

#endif
