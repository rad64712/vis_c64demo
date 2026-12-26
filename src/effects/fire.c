/* Fire: heat rises through a grid and cools. It moves in fixed time steps, because each
** step depends on the one before. */
#include "effect.h"
#include "field.h"
#include <string.h>

#define CELL 4
#define GRID_W (SCREEN_W / CELL)
#define TOP 72                          /* screen line; black above */
#define HIDDEN 5                        /* rows below the screen; the lowest two feed it */
#define GRID_H ((SCREEN_H - TOP) / CELL + HIDDEN)
#define LOST 0.12f                      /* so much it cools on its way to the screen */
#define STEP (1 / 30.0f)
#define HOTTEST ((FB_RAMP_LEN - 1) * FIELD_STEPS - 1)

static struct {
    float heat[GRID_H + 1][GRID_W];
    float ember[GRID_W];                /* how hot each place of the bottom is */
    float waiting, bass, since_beat;
    const unsigned char *ramp;
    unsigned rng;
} s;

static void burn(void)
{
    float strength = 0.5f + 0.4f * s.bass + 0.35f * expf(-s.since_beat / 0.2f);
    int x, y;

    for (x = 0; x < GRID_W; x++) {
        float spark = rng_range(&s.rng, 0, 1);
        s.ember[x] += ((spark < 0.6f ? 0 : 2.0f) - s.ember[x]) * 0.25f;
        s.heat[GRID_H - 1][x] = s.heat[GRID_H - 2][x] = s.ember[x] > 0.05f
            ? min(1.2f, s.ember[x] * strength * 1.35f) + LOST : 0;
    }
    for (y = 0; y < GRID_H - 2; y++)
        for (x = 0; x < GRID_W; x++) {
            const float *below = s.heat[y + 1];
            /* Mostly from straight below, so that separate tongues form. */
            float heat = (below[x ? x - 1 : 0] + 4 * below[x]
                          + below[x < GRID_W - 1 ? x + 1 : x] + 2 * s.heat[y + 2][x]) / 8;
            heat -= 0.02f + 0.045f * rng_range(&s.rng, 0, 1);
            s.heat[y][x] = heat > 0 ? heat : 0;
        }
}

static void init(unsigned seed)
{
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.ramp = fb_ramps[rng_next(&s.rng) % 4 ? 1 : 0]; /* now and then it is blue */
    s.since_beat = 10;
    s.bass = 0.4f;
    for (i = 0; i < 60; i++)
        burn(); /* it burns already when it appears */
    s.bass = 0;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.1f);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
    s.waiting += dt;
    while (s.waiting >= STEP) {
        s.waiting -= STEP;
        burn();
    }
}

static void draw(Framebuffer *fb)
{
    int x, y;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    fb_clear(fb);
    for (y = TOP; y < SCREEN_H; y++) {
        const float *a = s.heat[(y - TOP) / CELL], *b = s.heat[(y - TOP) / CELL + 1];
        float down = (y - TOP) % CELL / (float)CELL;
        float edge[GRID_W + 1];
        for (x = 0; x < GRID_W; x++)
            edge[x] = (a[x] + (b[x] - a[x]) * down) * HOTTEST;
        edge[GRID_W] = edge[GRID_W - 1];
        for (x = 0; x < SCREEN_W; x++) {
            float left = edge[x / CELL], right = edge[x / CELL + 1];
            field[y][x] = (short)field_limit((int)(left + (right - left) * (x % CELL) / CELL),
                                             0, HOTTEST);
        }
    }
    field_draw(fb, s.ramp, FB_RAMP_LEN, TOP);
}

const Effect fx_fire = { "fire", init, update, draw };
