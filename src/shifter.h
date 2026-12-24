/* Moves finished raster lines sideways, inside the border. */
#ifndef SHIFTER_H
#define SHIFTER_H

#include "fb.h"

/* A wave of at most 7 pixels, as far as the VIC-II can scroll a line. */
void shifter_wave(Framebuffer *fb, float phase, float pixels);

#define TEAR_SECONDS 0.45f

/* Rips the picture into strips, less and less until TEAR_SECONDS. */
void shifter_tear(Framebuffer *fb, float seconds, unsigned seed);

#endif
