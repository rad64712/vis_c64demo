/* Shows an old and a new picture together while one replaces the other. */
#ifndef TRANSITION_H
#define TRANSITION_H

#include "fb.h"

#define TRANSITION_SECONDS 1.0f

enum { TRANSITION_MOSAIC, TRANSITION_WIPE, TRANSITION_PORTAL, TRANSITION_MELT,
       TRANSITION_COUNT };

/* part goes from 0 (all old) to 1 (all new). */
void transition_mix(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                    int kind, float part, unsigned seed);

#endif
