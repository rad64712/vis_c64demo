#ifndef SKY_H
#define SKY_H

#include "fb.h"

/* A raster sky down to a screen line, black below, through the border too. Dark at the
** top; the glow over the horizon follows energy (0..1) and the last beat. Clears the
** picture. */
void sky_draw(Framebuffer *fb, const unsigned char *ramp, int horizon, float energy,
              float since_beat);

#endif
