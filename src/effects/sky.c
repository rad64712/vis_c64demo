#include "sky.h"
#include <math.h>

void sky_draw(Framebuffer *fb, const unsigned char *ramp, int horizon, float energy,
              float since_beat)
{
    float glow = 9 + 5 * energy + 7 * expf(-since_beat / 0.15f);
    int bottom = SCREEN_Y + horizon, y;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    for (y = 0; y < bottom; y++) {
        int above = bottom - y;
        float shade = above < glow ? 5 - 2 * above / glow : 3 * (1 - (above - glow) / 95);
        int step = (int)(shade * 2 + 0.5f);
        /* Two colors alternate from line to line in between. */
        int color = step <= 0 ? 0 : step / 2 + (step & y & 1);
        fb->border[y] = fb->background[y] = ramp[color];
    }
    fb_clear(fb);
}
