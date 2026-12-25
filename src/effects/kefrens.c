/* Kefrens bars: a single line of pixels is shown on every raster line and never cleared.
** Each line adds one short bar to it, so the bars leave trails down to the bottom and
** together look like a ribbon. */
#include "effect.h"
#include <string.h>

#define COLUMNS (SCREEN_W / 2) /* double-wide pixels, as in multicolor mode */
#define BAR_W 14
#define STEPS 16               /* between two lines */
#define PAIRS 4
#define RIPPLE_SPEED 480.0f    /* lines per second */
#define STRIPES 6              /* lines, along the ribbon, for a dark and a light one */

static struct {
    float a, b, rate_a, rate_b, long_a, long_b, sway;
    float bass, since_beat, scroll;
    int pair, beats, side;
} s;

static void init(unsigned seed)
{
    s.a = rng_range(&seed, 0, TAU);
    s.b = rng_range(&seed, 0, TAU);
    s.sway = rng_range(&seed, 0, TAU);
    s.rate_a = rng_range(&seed, 1.3f, 2.0f);
    s.rate_b = rng_range(&seed, 0.7f, 1.2f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.long_a = rng_range(&seed, 0.036f, 0.052f); /* 120 to 175 lines per swing */
    s.long_b = rng_range(&seed, 0.015f, 0.024f);
    s.pair = rng_next(&seed) % PAIRS;
    s.side = 1;
    s.beats = 0;
    s.bass = s.scroll = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.2f);
    s.a = turn(s.a, s.rate_a * dt);
    s.b = turn(s.b, s.rate_b * dt);
    s.sway = turn(s.sway, 0.5f * dt);
    /* The stripes travel down with the big swing, as if they were part of the ribbon. */
    s.scroll = fmodf(s.scroll + s.rate_a / s.long_a * dt, STRIPES);
    s.since_beat += dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.beats = (s.beats + 1) % 4;
        if (s.beats == 0)
            s.pair = (s.pair + 1) % PAIRS;
        s.side = -s.side;
    }
}

/* The middle of the bar on a line, in double-wide pixels. */
static float middle(float y)
{
    float swing = 30 + 16 * s.bass, from_ripple = (y - s.since_beat * RIPPLE_SPEED) / 20;

    return COLUMNS / 2 + 8 * sinf(s.sway) + swing * sinf(s.a - y * s.long_a)
         + 0.55f * swing * sinf(s.b - y * s.long_b)
         + s.side * 9 * expf(-from_ripple * from_ripple);
}

/* The four colors of a line: what is behind, and three shades. */
enum { BEHIND, DARK, MEDIUM, LIGHT };

static void add_bar(unsigned char line[COLUMNS], float at, int shade, const char *front)
{
    int left = (int)floorf(at + 0.5f) - BAR_W / 2, i;

    for (i = 0; i < BAR_W; i++)
        if (left + i >= 0 && left + i < COLUMNS)
            line[left + i] = (unsigned char)(!front || front[i] == ' ' ? shade
                                             : front[i] == '#' ? LIGHT
                                             : front[i] == '+' ? MEDIUM : DARK);
}

static void draw(Framebuffer *fb)
{
    static const char front[BAR_W + 1] = " ++#.####.#++ ";
    static const unsigned char pairs[PAIRS][2] = {
        { C64_RED, C64_YELLOW }, { C64_BLUE, C64_CYAN },
        { C64_GREEN, C64_LIGHT_GREEN }, { C64_PURPLE, C64_LIGHT_RED }
    };
    unsigned char line[COLUMNS];
    float before = middle(-1);
    int x, y, i;

    memset(line, BEHIND, sizeof line);
    for (y = 0; y < SCREEN_H; y++) {
        float at = middle((float)y);
        /* New colors roll down with the ripple, so nothing flashes. */
        int is_new = s.beats || y < s.since_beat * RIPPLE_SPEED;
        const unsigned char *pair = pairs[(s.pair + (is_new ? 0 : PAIRS - 1)) % PAIRS];
        const unsigned char colors[4] = { 0, pair[0], pair[1], C64_WHITE };

        /* The bar may move by several pixels from one line to the next. Small steps in
        ** between let the stripes move by single pixels too, not by whole lines. */
        for (i = y ? 1 : STEPS; i <= STEPS; i++) {
            float part = (float)i / STEPS;
            float stripe = fmodf(y - 1 + part + 2 * STRIPES - s.scroll, STRIPES);
            /* The side that faces away is dark and medium, the other one medium with thin
            ** white stripes, or the scroller in front would be hard to read. */
            int shade = at < before ? (stripe < 3 ? MEDIUM : DARK)
                                    : (stripe < 2 ? LIGHT : MEDIUM);
            add_bar(line, before + (at - before) * part, shade, i == STEPS ? front : NULL);
        }
        before = at;
        for (x = 0; x < COLUMNS; x++)
            if (line[x] != BEHIND)
                fb_rect(fb, x * 2, y, 2, 1, colors[line[x]]);
    }
}

const Effect fx_kefrens = { "Kefrens bars", init, update, draw };
