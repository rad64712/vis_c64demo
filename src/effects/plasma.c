/* Plasma on the 320x200 screen. */
#include "effect.h"
#include "field.h"

#define SPAN ((FB_RAMP_LEN - 1) * FIELD_STEPS)

static struct {
    float phase[4], rate[4], scale[4];
    float energy, bass, offset, target;
    unsigned char cycle[FIELD_CYCLE];
    unsigned short distance[SCREEN_H][SCREEN_W];
} s;

static void init(unsigned seed)
{
    const unsigned char *ramp = fb_ramps[rng_next(&seed) % FB_RAMPS];
    float cx = rng_range(&seed, 60, SCREEN_W - 60), cy = rng_range(&seed, 40, SCREEN_H - 40);
    int i, x, y;

    for (i = 0; i < 4; i++) {
        s.phase[i] = rng_range(&seed, 0, TAU);
        s.rate[i] = rng_range(&seed, 0.5f, 1.3f) * (rng_next(&seed) & 1 ? 1 : -1);
    }
    s.scale[0] = 1 / rng_range(&seed, 28, 50); /* columns */
    s.scale[1] = 1 / rng_range(&seed, 18, 34); /* rows */
    s.scale[2] = 1 / rng_range(&seed, 38, 60); /* diagonals */
    s.scale[3] = 1 / rng_range(&seed, 16, 28); /* rings */
    field_cycle(s.cycle, ramp);
    for (y = 0; y < SCREEN_H; y++)
        for (x = 0; x < SCREEN_W; x++)
            s.distance[y][x] =
                (unsigned short)sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
    s.energy = s.bass = s.offset = s.target = 0;
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    for (i = 0; i < 4; i++)
        s.phase[i] = turn(s.phase[i], s.rate[i] * (0.4f + 1.2f * s.energy) * dt);
    if (audio->beat)
        s.target += 1; /* one color further */
    s.offset += (s.target - s.offset) * approach(dt, 0.08f);
    if (s.offset >= FIELD_CYCLE) {
        s.offset -= FIELD_CYCLE;
        s.target -= FIELD_CYCLE;
    }
}

static void draw(Framebuffer *fb)
{
    static int columns[SCREEN_W], rows[SCREEN_H], diagonals[SCREEN_W + SCREEN_H], rings[400];
    int offset = (int)(s.offset * FIELD_STEPS), x, y;

    field_wave(columns, SCREEN_W, s.scale[0], s.phase[0], 15);
    field_wave(rows, SCREEN_H, s.scale[1], s.phase[1], 15);
    field_wave(diagonals, SCREEN_W + SCREEN_H, s.scale[2], s.phase[2], 15);
    field_wave(rings, 400, s.scale[3], s.phase[3], 10 + 14 * s.bass);

    for (y = 0; y < SCREEN_H; y++)
        for (x = 0; x < SCREEN_W; x++)
            field[y][x] = (short)(field_limit((columns[x] + rows[y] + diagonals[x + y]
                              + rings[s.distance[y][x]]) / 256 + SPAN / 2, 0, SPAN - 1)
                          + offset);
    field_draw(fb, s.cycle, FIELD_CYCLE, 0);
    /* The border takes the ramp's dark colors. */
    fb_set_colors(fb, s.cycle[1], C64_BLACK);
}

const Effect fx_plasma = { "plasma", init, update, draw };
