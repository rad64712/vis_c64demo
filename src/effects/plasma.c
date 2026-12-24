/* Plasma on the 320x200 screen. As in a hires bitmap, each 8x8 cell has only two
** colors: neighbours on the color ramp, dithered pixel by pixel. */
#include "effect.h"

#define CYCLE (2 * FB_RAMP_LEN - 2) /* up the ramp and down again */
#define SPAN ((FB_RAMP_LEN - 1) * 16) /* sixteen dither steps per color */

static const unsigned char bayer[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

static struct {
    float phase[4], rate[4], scale[4];
    float energy, bass, offset, target;
    unsigned char cycle[CYCLE];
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
    for (i = 0; i < CYCLE; i++)
        s.cycle[i] = ramp[i < FB_RAMP_LEN ? i : CYCLE - i];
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
    if (s.offset >= CYCLE) {
        s.offset -= CYCLE;
        s.target -= CYCLE;
    }
}

static void fill_wave(int *table, int n, float scale, float phase, float strength)
{
    int i;
    for (i = 0; i < n; i++)
        table[i] = (int)(sinf(i * scale + phase) * strength * 256);
}

static int limit(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

static void draw(Framebuffer *fb)
{
    static int columns[SCREEN_W], rows[SCREEN_H], diagonals[SCREEN_W + SCREEN_H], rings[400];
    int offset = (int)(s.offset * 16), cx, cy, x, y;

    fill_wave(columns, SCREEN_W, s.scale[0], s.phase[0], 15);
    fill_wave(rows, SCREEN_H, s.scale[1], s.phase[1], 15);
    fill_wave(diagonals, SCREEN_W + SCREEN_H, s.scale[2], s.phase[2], 15);
    fill_wave(rings, 400, s.scale[3], s.phase[3], 10 + 14 * s.bass);

#define VALUE(x, y) (limit((columns[x] + rows[y] + diagonals[(x) + (y)] \
        + rings[s.distance[y][x]]) / 256 + SPAN / 2, 0, SPAN - 1) + offset)
    for (cy = 0; cy < SCREEN_H; cy += 8)
        for (cx = 0; cx < SCREEN_W; cx += 8) {
            int base = VALUE(cx + 4, cy + 4) / 16;
            int dark = s.cycle[base % CYCLE], light = s.cycle[(base + 1) % CYCLE];
            for (y = cy; y < cy + 8; y++) {
                unsigned char *out = &fb->px[SCREEN_Y + y][SCREEN_X + cx];
                for (x = cx; x < cx + 8; x++)
                    *out++ = (unsigned char)(VALUE(x, y) - base * 16 > bayer[y & 3][x & 3]
                                             ? light : dark);
            }
        }
#undef VALUE
    /* The border takes the ramp's dark colors. */
    fb_set_colors(fb, s.cycle[1], C64_BLACK);
}

const Effect fx_plasma = { "plasma", init, update, draw };
