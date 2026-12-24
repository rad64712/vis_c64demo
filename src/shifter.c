#include "shifter.h"
#include "effects/effect.h"
#include <string.h>

/* The gap takes the border color, so the border itself seems to bend. */
void shifter_wave(Framebuffer *fb, float phase, float pixels)
{
    int line;

    if (pixels > 7)
        pixels = 7;
    for (line = 0; line < SCREEN_H; line++) {
        unsigned char *p = fb->px[SCREEN_Y + line] + SCREEN_X;
        int color = fb->border[SCREEN_Y + line] & 15;
        int by = (int)floorf(pixels * sinf(phase + line * TAU / 90) + 0.5f);
        if (by > 0) {
            memmove(p + by, p, SCREEN_W - by);
            memset(p, color, by);
        } else if (by < 0) {
            memmove(p, p - by, SCREEN_W + by);
            memset(p + SCREEN_W + by, color, -by);
        }
    }
}

/* What leaves on one side comes in on the other, so the brightness stays the same. */
void shifter_tear(Framebuffer *fb, float seconds, unsigned seed)
{
    unsigned char row[SCREEN_W];
    float reach = 90 * (1 - seconds / TEAR_SECONDS);
    int line = 0;

    if (seconds < 0 || seconds >= TEAR_SECONDS)
        return;
    seed += (unsigned)(seconds / 0.06f) * 7919u; /* new strips, about 16 times a second */
    while (line < SCREEN_H) {
        int end = line + 3 + rng_next(&seed) % 18;
        int by = ((int)rng_range(&seed, -reach, reach) + SCREEN_W) % SCREEN_W;
        for (; line < end && line < SCREEN_H; line++) {
            unsigned char *p = fb->px[SCREEN_Y + line] + SCREEN_X;
            memcpy(row, p, SCREEN_W);
            memcpy(p + by, row, SCREEN_W - by);
            memcpy(p, row + SCREEN_W - by, by);
        }
    }
}
