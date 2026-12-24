/* Raster bars: only the background and border color of each line change, so the
** bars run through the border to the window edges. */
#include "effect.h"

#define BARS 5
#define BAR_H 26

static struct {
    float phase, sway, speed, spacing, bass;
    int ramp, step;
} s;

static void init(unsigned seed)
{
    s.phase = rng_range(&seed, 0, TAU);
    s.sway = rng_range(&seed, 0, TAU);
    s.speed = rng_range(&seed, 0.9f, 1.5f);
    s.spacing = rng_range(&seed, 0.5f, 1.1f);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.step = 0;
    s.bass = 0;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.15f);
    s.phase = turn(s.phase, s.speed * dt);
    s.sway = turn(s.sway, 0.37f * s.speed * dt);
    if (audio->beat)
        s.step = (s.step + 1) % FB_RAMPS;
}

static void draw_bar(Framebuffer *fb, float center, const unsigned char *ramp)
{
    int top = (int)floorf(center) - BAR_H / 2, i;

    for (i = 0; i < BAR_H; i++) {
        int y = top + i, edge = i < BAR_H / 2 ? i : BAR_H - 1 - i;
        int shade = edge / 2 < FB_RAMP_LEN - 1 ? edge / 2 : FB_RAMP_LEN - 1;
        if (y >= 0 && y < FB_H)
            fb->border[y] = fb->background[y] = ramp[shade];
    }
}

static void draw(Framebuffer *fb)
{
    float amplitude = 45 + 60 * s.bass;
    int pass, i;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    /* The bars circle around the middle: first those behind, then those in front. */
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < BARS; i++) {
            float a = s.phase + i * s.spacing;
            if ((cosf(a) > 0) == pass)
                draw_bar(fb, FB_H / 2 + 18 * sinf(s.sway) + amplitude * sinf(a),
                         fb_ramps[(s.ramp + s.step + i) % FB_RAMPS]);
        }
    fb_clear(fb);
}

const Effect fx_raster = { "raster bars", init, update, draw };
