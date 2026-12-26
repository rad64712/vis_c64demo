/* Glow trails, or "shade bobs": soft lights fly along looping curves and leave a glow behind
** that fades. It moves in fixed time steps, because each step adds to what is there. */
#include "effect.h"
#include "field.h"
#include <string.h>

#define CELL 4
#define GRID_W (SCREEN_W / CELL + 1)
#define GRID_H (SCREEN_H / CELL + 1)
#define STEP 0.02f
#define LIGHTS 3
#define FADE 1.0f                       /* seconds */
#define CURVE_BEATS 16
#define CURVE_AFTER 9.0f                /* seconds, if there are no beats */
#define CURVE_CHANGE 2.0f               /* seconds from one curve to the next */
#define HOTTEST ((FB_RAMP_LEN - 1) * FIELD_STEPS - 1)
#define SHINE_SECONDS 0.16f

typedef struct { int x, y; float turn; } Curve; /* turns in each direction */

static struct {
    float glow[GRID_H][GRID_W];
    float waiting, phase, bass, flare, since_change;
    float shine, since_hit;             /* a treble hit: the lights themselves shine */
    int curve, last, beats;
    const unsigned char *ramp;
    unsigned rng;
} s;

static const Curve curves[] = {
    { 1, 2, 0 }, { 3, 2, 0.6f }, { 2, 3, 0.4f }, { 1, 3, 0.8f }, { 3, 4, 0.3f }, { 2, 1, 0.7f }
};
#define CURVES (int)(sizeof curves / sizeof *curves)

static void on_curve(int curve, float phase, float *x, float *y)
{
    const Curve *c = &curves[curve];
    *x = SCREEN_W / 2 + 122 * sinf(c->x * phase + c->turn);
    *y = SCREEN_H / 2 + 68 * sinf(c->y * phase);
}

static void place(int light, float *x, float *y)
{
    float phase = s.phase + light * 2.4f, part = min(1, s.since_change / CURVE_CHANGE);
    float x0, y0;

    on_curve(s.last, phase, &x0, &y0);
    on_curve(s.curve, phase, x, y);
    part = part * part * (3 - 2 * part);
    *x = x0 + (*x - x0) * part;
    *y = y0 + (*y - y0) * part;
}

static void step(void)
{
    float left = expf(-STEP / FADE), width = 11 + 7 * s.bass + 4 * s.flare;
    float strength = 0.13f + 0.1f * s.flare;
    int i, x, y;

    s.phase = turn(s.phase, 1.25f * STEP);
    s.since_change += STEP;
    s.flare *= expf(-STEP / 0.16f);
    for (y = 0; y < GRID_H; y++)
        for (x = 0; x < GRID_W; x++)
            s.glow[y][x] *= left;
    for (i = 0; i < LIGHTS; i++) {
        float cx, cy, reach = 2.6f * width;
        int x0, x1, y0, y1;
        place(i, &cx, &cy);
        x0 = max(0, (int)((cx - reach) / CELL));
        x1 = min(GRID_W - 1, (int)((cx + reach) / CELL) + 1);
        y0 = max(0, (int)((cy - reach) / CELL));
        y1 = min(GRID_H - 1, (int)((cy + reach) / CELL) + 1);
        for (y = y0; y <= y1; y++)
            for (x = x0; x <= x1; x++) {
                float dx = x * CELL - cx, dy = y * CELL - cy;
                float light = expf(-(dx * dx + dy * dy) / (2 * width * width));
                s.glow[y][x] += (1 - s.glow[y][x]) * strength * light;
            }
    }
}

static void init(unsigned seed)
{
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.ramp = fb_ramps[rng_next(&s.rng) % FB_RAMPS];
    s.phase = rng_range(&s.rng, 0, TAU);
    s.curve = s.last = (int)(rng_next(&s.rng) >> 8) % CURVES;
    s.since_hit = SHINE_SECONDS;
    s.bass = 0.4f;
    for (i = 0; i < 100; i++)
        step(); /* it glows already when it appears */
    s.since_change = CURVE_CHANGE;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    if (audio->beat) {
        s.flare = 1;
        s.beats++;
    }
    if (s.beats >= CURVE_BEATS || s.since_change > CURVE_AFTER) {
        s.last = s.curve;
        s.curve = (s.curve + 1 + (int)(rng_next(&s.rng) >> 8) % (CURVES - 1)) % CURVES;
        s.since_change = 0;
        s.beats = 0;
    }
    for (s.waiting += dt; s.waiting >= STEP; s.waiting -= STEP)
        step();
    s.since_hit += dt;
    if (audio->hit > 0) {
        s.shine = 0.25f + 0.25f * audio->hit;
        s.since_hit = 0;
    }
}

static void draw(Framebuffer *fb)
{
    static float seen[GRID_H][GRID_W];
    float shine = s.shine * max(0, 1 - s.since_hit / SHINE_SECONDS);
    int x, y, i;

    memcpy(seen, s.glow, sizeof seen);
    for (i = 0; i < LIGHTS && shine > 0; i++) {
        float cx, cy;
        place(i, &cx, &cy);
        for (y = 0; y < GRID_H; y++)
            for (x = 0; x < GRID_W; x++) {
                float dx = x * CELL - cx, dy = y * CELL - cy, away = dx * dx + dy * dy;
                if (away < 40 * 40)
                    seen[y][x] += shine * expf(-away / (2 * 13 * 13));
            }
    }
    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    fb_clear(fb);
    for (y = 0; y < SCREEN_H; y++) {
        const float *a = seen[y / CELL], *b = seen[y / CELL + 1];
        float down = y % CELL / (float)CELL, edge[GRID_W];
        for (x = 0; x < GRID_W; x++)
            edge[x] = (a[x] + (b[x] - a[x]) * down) * HOTTEST;
        for (x = 0; x < SCREEN_W; x++) {
            float left = edge[x / CELL], right = edge[x / CELL + 1];
            field[y][x] = (short)field_limit((int)(left + (right - left) * (x % CELL) / CELL),
                                             0, HOTTEST);
        }
    }
    field_draw(fb, s.ramp, FB_RAMP_LEN, 0);
}

const Effect fx_glow = { "glow trails", init, update, draw };
