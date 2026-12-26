/* Big scroller: each pixel of a letter becomes an 8x8 block, with the corners cut round. The
** raster line decides the color, so bars seem to run through the letters. */
#include "effect.h"
#include "font.h"
#include "scroller.h"
#include <string.h>

#define BLOCK 8
#define LETTER (8 * BLOCK)
#define TOP 126                          /* screen line, when at rest */
#define START (-SCREEN_W - 90.0f)        /* a short pause before the text comes in */
#define BOUNCE_SECONDS 0.36f
#define BOUNCE 11                        /* lines */
#define LATER 0.05f                      /* seconds that each letter bounces after the last */
#define SHADES 10
#define BAR 5                            /* lines of the same color */
#define PERIOD (SHADES * BAR)

static struct {
    float position, phase, speed, bass, since[2], colors, target;
    int ramp;
    Hops lights;                         /* these letters do not hop but light up */
} s;

static void init(unsigned seed)
{
    memset(&s, 0, sizeof s);
    s.position = START;
    s.phase = rng_range(&seed, 0, TAU);
    s.speed = rng_range(&seed, 165, 195); /* pixels per second */
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.since[0] = s.since[1] = 100;
    hops_reset(&s.lights);
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.15f);
    s.phase = turn(s.phase, 2.6f * dt);
    s.position += s.speed * dt;
    if (s.position >= (int)strlen(scroller_text()) * LETTER)
        s.position = START;
    s.since[0] += dt;
    s.since[1] += dt;
    s.target += 14 * dt;
    if (audio->beat) {
        s.since[1] = s.since[0];
        s.since[0] = 0;
        s.target += 10; /* the bars move on */
    }
    s.colors += (s.target - s.colors) * approach(dt, 0.08f);
    if (s.colors >= PERIOD) {
        s.colors -= PERIOD;
        s.target -= PERIOD;
    }
    hops_update(&s.lights, dt, audio, (int)floorf(s.position / LETTER) + 1,
                (int)floorf((s.position + SCREEN_W) / LETTER) - 1);
}

static int is_set(char c, int column, int row)
{
    return column >= 0 && column < 8 && row >= 0 && row < 8 && font_pixel(c, column, row);
}

/* 1 if the letter covers this pixel, 0..LETTER-1 each way. */
static int covers(char c, int x, int y)
{
    int column = x / BLOCK, row = y / BLOCK, set = is_set(c, column, row), corner;

    for (corner = 0; corner < 4; corner++) {
        int right = corner & 1, down = corner >> 1;
        int beside = is_set(c, column + 2 * right - 1, row);
        int above = is_set(c, column, row + 2 * down - 1);
        int across = is_set(c, column + 2 * right - 1, row + 2 * down - 1);
        int away = (right ? BLOCK - 1 - x % BLOCK : x % BLOCK)
                 + (down ? BLOCK - 1 - y % BLOCK : y % BLOCK);
        if (set && !beside && !above && !across && away < 3)
            return 0; /* round off what sticks out */
        if (!set && beside && above && !across && away < BLOCK - 1)
            return 1; /* fill the steps of slanted lines */
    }
    return set;
}

static int top_of(int letter, int x)
{
    float bounce = 0;
    int i;

    for (i = 0; i < 2; i++) {
        float t = (s.since[i] - LATER * x / LETTER) / BOUNCE_SECONDS;
        if (t > 0 && t < 1)
            bounce = max(bounce, 4 * t * (1 - t));
    }
    return TOP + (int)floorf((2 + 8 * s.bass) * sinf(s.phase + letter * 0.9f)
                             - BOUNCE * bounce + 0.5f);
}

static void draw(Framebuffer *fb)
{
    static const unsigned char shades[SHADES] = { 2, 3, 4, 5, 6, 6, 5, 4, 3, 2 };
    const char *text = scroller_text();
    int i, x, y, outline;

    for (i = 0; text[i]; i++) {
        int left = i * LETTER - (int)floorf(s.position), top = top_of(i, max(left, 0));
        int lit = hops_lift(&s.lights, i) > 0;
        if (left <= -LETTER - 3 || left >= SCREEN_W + 3 || text[i] == ' ')
            continue;
        for (outline = 1; outline >= 0; outline--)
            for (y = 0; y < LETTER; y++) {
                int from = -1, shade = shades[(top + y + 4 * PERIOD - (int)s.colors) / BAR % SHADES];
                int color = outline ? C64_BLACK
                                    : fb_ramps[s.ramp][min(shade + 2 * lit, FB_RAMP_LEN - 1)];
                for (x = 0; x <= LETTER; x++) {
                    int on = x < LETTER && covers(text[i], x, y);
                    if (on && from < 0) {
                        from = x;
                    } else if (!on && from >= 0) {
                        if (outline)
                            fb_rect(fb, left + from - 2, top + y - 2, x - from + 5, 6, color);
                        else
                            fb_rect(fb, left + from, top + y, x - from, 1, color);
                        from = -1;
                    }
                }
            }
    }
}

const Effect fx_big = { "big scroller", init, update, draw };
