/* Draws smooth patterns the way a hires bitmap allows: each 8x8 cell has only two
** colors, neighbours in a list, dithered pixel by pixel. */
#ifndef FIELD_H
#define FIELD_H

#include "fb.h"

#define FIELD_STEPS 16                      /* dither steps from one color to the next */
#define FIELD_CYCLE (2 * FB_RAMP_LEN - 2)   /* up a ramp and down again */

/* One value per pixel, never negative. Fill it, then call field_draw. */
extern short field[SCREEN_H][SCREEN_W];

/* Value v shows color v / FIELD_STEPS of the list, which repeats after count colors.
** Draws the screen from line top (a multiple of 8) down. */
void field_draw(Framebuffer *fb, const unsigned char *colors, int count, int top);

/* Fills FIELD_CYCLE colors from a ramp. */
void field_cycle(unsigned char *colors, const unsigned char *ramp);

/* table[i] = strength * sin(i * scale + phase), in 1/256 */
void field_wave(int *table, int count, float scale, float phase, float strength);

static inline int field_limit(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

#endif
