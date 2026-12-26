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

static void copy_screen(Framebuffer *out, const Framebuffer *in, int x, int y, int w)
{
    if (w > 0)
        memcpy(&out->px[SCREEN_Y + y][SCREEN_X + x], &in->px[SCREEN_Y + y][SCREEN_X + x], w);
}

/* Half the width of a circle around the middle of the screen, 0 outside of it. */
static int half_width(float radius, float down)
{
    float left = radius * radius - down * down;
    return radius > 0 && left > 0 ? min(SCREEN_W / 2, (int)sqrtf(left)) : 0;
}

/* A round portal with a shining rim opens in the middle. The border has one color per line, so
** each line of it changes when the portal reaches it. */
static void portal(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                   float part, unsigned seed)
{
    enum { RIM = 2 };                       /* pixels of each color */
    const unsigned char *ramp = fb_ramps[rng_next(&seed) % FB_RAMPS];
    float corner = hypotf(SCREEN_W / 2, FB_H / 2), shine = RIM * (FB_RAMP_LEN - 1);
    float radius = part * part * (3 - 2 * part) * (corner + shine + 1) - shine;
    int y, i;

    for (y = 0; y < FB_H; y++)
        copy_line(out, radius > hypotf(SCREEN_W / 2, y + 0.5f - FB_H / 2) ? to : from, y);
    for (y = 0; y < SCREEN_H; y++) {
        float down = y + 0.5f - SCREEN_H / 2;
        int half;
        copy_screen(out, from, 0, y, SCREEN_W);
        for (i = 1; i < FB_RAMP_LEN; i++) { /* from the dark outside to white inside */
            half = part > 0 ? half_width(radius + RIM * (FB_RAMP_LEN - i), down) : 0;
            fb_rect(out, SCREEN_W / 2 - half, y, half * 2, 1, ramp[i]);
        }
        half = half_width(radius, down);
        copy_screen(out, to, SCREEN_W / 2 - half, y, half * 2);
    }
}

/* The old picture melts: it runs down in columns, some sooner than others. */
static void melt(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                 float part, unsigned seed)
{
    enum { COLUMN = 8, LATEST = 10 };
    int x, y, wait = (int)(rng_next(&seed) >> 8) % (LATEST + 1);

    for (y = 0; y < FB_H; y++)
        copy_line(out, y < part * part * FB_H ? to : from, y);
    for (x = 0; x < SCREEN_W; x += COLUMN) {
        /* The neighbours start at about the same time, so tongues form. */
        float start = 0.035f * wait, t = max(0, part - start) / (1 - 0.035f * LATEST);
        int down = min(SCREEN_H, (int)(SCREEN_H * t * (0.25f + 0.75f * t)));
        for (y = 0; y < SCREEN_H; y++)
            if (y < down)
                copy_screen(out, to, x, y, COLUMN);
            else
                memcpy(&out->px[SCREEN_Y + y][SCREEN_X + x],
                       &from->px[SCREEN_Y + y - down][SCREEN_X + x], COLUMN);
        wait += (int)(rng_next(&seed) >> 8) % 5 - 2;
        wait = max(0, min(wait, LATEST));
    }
}

void transition_mix(Framebuffer *out, const Framebuffer *from, const Framebuffer *to,
                    int kind, float part, unsigned seed)
{
    if (kind == TRANSITION_MOSAIC)
        mosaic(out, from, to, part, seed);
    else if (kind == TRANSITION_PORTAL)
        portal(out, from, to, part, seed);
    else if (kind == TRANSITION_MELT)
        melt(out, from, to, part, seed);
    else
        wipe(out, from, to, part, seed);
}
