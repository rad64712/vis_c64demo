/* DYCP, "different y character position": upright letters on a wave almost as tall as
** the screen. The raster line decides their color. */
#include "effect.h"
#include "font.h"
#include "scroller.h"
#include <string.h>

#define LETTER 16
#define SPACING 18
#define START (-SCREEN_W - 40.0f) /* a short pause before the text comes in */

static struct {
    float position, phase, speed, wave_length, energy, colors, target;
    int ramp;
    Hops hops;
} s;

static void init(unsigned seed)
{
    s.position = START;
    s.phase = rng_range(&seed, 0, TAU);
    s.speed = rng_range(&seed, 90, 115); /* pixels per second */
    s.wave_length = rng_range(&seed, 240, 340);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.energy = s.colors = s.target = 0;
    hops_reset(&s.hops);
}

static void update(float dt, const Audio *audio)
{
    s.energy += (audio->energy - s.energy) * approach(dt, 0.5f);
    s.phase = turn(s.phase, 1.7f * dt);
    s.position += s.speed * dt;
    if (s.position >= (int)strlen(scroller_text()) * SPACING)
        s.position = START;
    if (audio->beat)
        s.target += 6; /* the colors move on by some lines */
    s.colors += (s.target - s.colors) * approach(dt, 0.08f);
    if (s.colors >= 48) {
        s.colors -= 48;
        s.target -= 48;
    }
    hops_update(&s.hops, dt, audio, (int)floorf(s.position / SPACING) + 1,
                (int)floorf((s.position + SCREEN_W) / SPACING) - 1);
}

static void draw(Framebuffer *fb)
{
    static const unsigned char shades[6] = { 4, 5, 6, 6, 5, 4 };
    const char *text = scroller_text();
    float height = 46 + 32 * s.energy;
    int outline, i, row, column;

    for (outline = 1; outline >= 0; outline--)
        for (i = 0; text[i]; i++) {
            int x = i * SPACING - (int)floorf(s.position), y;
            if (x <= -LETTER - 2 || x >= SCREEN_W + 2)
                continue;
            y = SCREEN_H / 2 - LETTER / 2
              + (int)floorf(height * sinf(s.phase + x * TAU / s.wave_length) + 0.5f)
              - hops_lift(&s.hops, i);
            for (row = 0; row < LETTER; row++) {
                int color = shades[(y + row + 480 - (int)s.colors) / 8 % 6];
                for (column = 0; column < 8; column++) {
                    if (!font_pixel(text[i], column, row / 2))
                        continue;
                    if (outline)
                        fb_rect(fb, x + column * 2 - 1, y + row - 1, 4, 3, C64_BLACK);
                    else
                        fb_rect(fb, x + column * 2, y + row, 2, 1, fb_ramps[s.ramp][color]);
                }
            }
        }
}

const Effect fx_dycp = { "DYCP", init, update, draw };
