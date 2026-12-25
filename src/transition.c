#include "transition.h"
#include "effects/effect.h"
#include <string.h>

#define TILE 16
#define BAR_H 28

static void copy_line(Framebuffer *out, const Framebuffer *in, int y)
{
    memcpy(out->px[y], in->px[y], FB_W);
    out->border[y] = in->border[y];
    out->background[y] = in->background[y];
}

/* One tile after the other, in random order, turns into a single color and then into
** the new picture. The border changes in rows, because each line has one color. */
static void mosaic(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                   float part, unsigned seed)
{
    int x, y, row;

    rng_next(&seed);
    for (y = 0; y < FB_H; y += TILE) {
        float start = rng_range(&seed, 0, 0.8f);
        for (row = y; row < y + TILE; row++)
            copy_line(out, part < start + 0.1f ? from : to, row);
    }
    for (y = 0; y < SCREEN_H; y += TILE)
        for (x = 0; x < SCREEN_W; x += TILE) {
            float age = (part - rng_range(&seed, 0, 0.8f)) / 0.2f;
            const Framebuffer *in = age < 0.5f ? from : to;
            int h = min(TILE, SCREEN_H - y);
            if (age > 0 && age < 1) {
                fb_rect(out, x, y, TILE, h,
                        in->px[SCREEN_Y + y + h / 2][SCREEN_X + x + TILE / 2]);
                continue;
            }
            for (row = SCREEN_Y + y; row < SCREEN_Y + y + h; row++)
                memcpy(out->px[row] + SCREEN_X + x, in->px[row] + SCREEN_X + x, TILE);
        }
}

/* A raster bar runs down the whole picture and leaves the new one behind. It skips the
** outermost lines: in a large window their color fills all the space above and below. */
static void wipe(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                 float part, unsigned seed)
{
    const unsigned char *ramp = fb_ramps[rng_next(&seed) % FB_RAMPS];
    int bar = (int)floorf(part * (FB_H + BAR_H)) - BAR_H, y;

    for (y = 0; y < FB_H; y++) {
        int at = y - bar;
        if (y == 0 || y == FB_H - 1) {
            copy_line(out, at < BAR_H / 2 ? to : from, y);
        } else if (at < 0) {
            copy_line(out, to, y);
        } else if (at >= BAR_H) {
            copy_line(out, from, y);
        } else {
            int edge = at < BAR_H / 2 ? at : BAR_H - 1 - at;
            int color = ramp[min(edge / 2, FB_RAMP_LEN - 1)];
            memset(out->px[y], color, FB_W);
            out->border[y] = out->background[y] = (unsigned char)color;
        }
    }
}

void transition_mix(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                    int kind, float part, unsigned seed)
{
    if (kind == TRANSITION_MOSAIC)
        mosaic(out, from, to, part, seed);
    else
        wipe(out, from, to, part, seed);
}
