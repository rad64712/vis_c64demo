/* Sprites that fly out over the border, as in demos that open it. A multiplexer shows the
** eight sprites again and again further down: 12 rows of 4 make 48 balls. */
#include "effect.h"
#include "sprite.h"

#define ROWS 12
#define PER_ROW 4
#define BALLS (ROWS * PER_ROW)
#define ROW_H 22     /* one line more than a sprite, so the rows can also bounce */
#define HOP 10       /* lines; no two rows but neighbors may meet on a line */
#define REACH 178.0f /* from the middle, so that no ball leaves the picture */
#define BEATS 8      /* until the next formation */
#define LONGEST 8.0f /* seconds until then without beats */
#define GLIDE 1.4f   /* seconds from one to the next */

enum { HELIX, WAVES, GLOBE, HOURGLASS, FORMATIONS };

static struct {
    float turn, sway, rate, sway_rate, twist, wave;
    float bass, since_beat, in_formation, shine;
    int formation, last, step, beats, ramp, shining;
} s;

static void init(unsigned seed)
{
    s.turn = rng_range(&seed, 0, TAU);
    s.sway = rng_range(&seed, 0, TAU);
    s.rate = rng_range(&seed, 1.1f, 1.7f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.sway_rate = rng_range(&seed, 1.8f, 2.5f);
    s.twist = rng_range(&seed, 0.28f, 0.42f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.wave = rng_range(&seed, 0.45f, 0.65f);
    s.formation = s.last = (int)(rng_next(&seed) >> 8) % FORMATIONS;
    s.step = 1 + (int)(rng_next(&seed) >> 8) % (FORMATIONS - 1);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.beats = 0;
    s.bass = s.shine = 0;
    s.shining = 0;
    s.since_beat = 10;
    s.in_formation = GLIDE;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.turn = turn(s.turn, s.rate * dt);
    s.sway = turn(s.sway, s.sway_rate * dt);
    s.since_beat += dt;
    s.in_formation += dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.beats++;
    }
    s.shine -= dt;
    if (audio->hit > 0) {
        s.shine = 0.08f + 0.12f * audio->hit;
        s.shining = (s.shining + 1) % 6;
    }
    if (s.in_formation > GLIDE && (s.beats >= BEATS || s.in_formation > LONGEST)) {
        s.last = s.formation;
        s.formation = (s.formation + s.step) % FORMATIONS;
        s.in_formation = 0;
        s.beats = 0;
    }
}

/* Where a ball is in a formation: sideways -1..1, and in front (1) or behind (-1). */
static void place(int formation, int row, int k, float *x, float *depth)
{
    float down = (row + 0.5f) / ROWS * 2 - 1; /* -1 at the top, 1 at the bottom */
    float angle = s.turn + k * TAU / PER_ROW, width = 1;

    if (formation == WAVES) {
        float phase = s.sway - row * s.wave;
        *x = (k - 1.5f) * 0.47f + 0.29f * sinf(phase);
        *depth = 0.8f * cosf(phase + k * 0.8f);
        return;
    }
    if (formation == HELIX)
        angle += row * s.twist;
    else if (formation == GLOBE)
        width = sqrtf(1 - down * down);
    else
        width = 0.16f + 0.84f * fabsf(down);
    *x = width * sinf(angle);
    *depth = cosf(angle);
}

static void draw(Framebuffer *fb)
{
    /* None as dark as the borders, or a ball would seem to have a piece missing. */
    static const unsigned char shades[3][3] = { { 2, 3, 4 }, { 2, 3, 5 }, { 2, 4, 6 } };
    float wide = REACH * (0.8f + 0.2f * s.bass);
    float mix = min(1, s.in_formation / GLIDE);
    int pass, row, k;

    mix = mix * mix * (3 - 2 * mix);
    for (pass = 0; pass < 2; pass++) /* first the balls behind, then those in front */
        for (row = 0; row < ROWS; row++) {
            /* A beat runs through the rows from top to bottom. The outer ones have no
            ** room to bounce. */
            float t = (s.since_beat - row * 0.018f) / 0.3f;
            float hop = t > 0 && t < 1 ? HOP * 4 * t * (1 - t) : 0;
            int y = -SCREEN_Y + (FB_H - (ROWS - 1) * ROW_H - SPRITE_H_PX) / 2 + row * ROW_H
                  - (int)(hop * sinf(row * TAU / 2 / (ROWS - 1)) + 0.5f);

            for (k = 0; k < PER_ROW; k++) {
                const unsigned char *ramp = fb_ramps[(s.ramp + k) % FB_RAMPS];
                unsigned char colors[3];
                float x, depth, old_x, old_depth;
                int light, i;

                place(s.formation, row, k, &x, &depth);
                place(s.last, row, k, &old_x, &old_depth);
                x = old_x + (x - old_x) * mix;
                depth = old_depth + (depth - old_depth) * mix;
                if ((depth > 0) != pass)
                    continue;
                light = depth > 0.3f ? 2 : depth > -0.3f ? 1 : 0;
                for (i = 0; i < 3; i++)
                    colors[i] = ramp[shades[light][i]];
                /* A treble hit lights up every sixth ball, not always the same ones. */
                if (s.shine > 0 && (row * 5 + k * 2 + s.shining * 5) % 6 == 0) {
                    colors[0] = ramp[4];
                    colors[1] = colors[2] = ramp[6];
                }
                sprite_draw(fb, &sprite_ball,
                            (int)floorf(SCREEN_W / 2 + wide * x + 0.5f) - SPRITE_W / 2, y,
                            colors, SPRITE_OVER_BORDER);
            }
        }
}

const Effect fx_border = { "border sprites", init, update, draw };
