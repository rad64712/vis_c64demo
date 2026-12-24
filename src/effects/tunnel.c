/* Tunnel: angle and distance of each pixel come from a table, larger than the screen,
** so that the middle can wander. */
#include "effect.h"
#include "field.h"

#define REACH_X 56 /* how far the middle wanders */
#define REACH_Y 30
#define TABLE_W (SCREEN_W + 2 * REACH_X)
#define TABLE_H (SCREEN_H + 2 * REACH_Y)

static unsigned char angle[TABLE_H][TABLE_W];   /* 256 is a full turn */
static unsigned short depth[TABLE_H][TABLE_W];  /* 256 is one ring */
static unsigned char light[TABLE_H][TABLE_W];   /* 0..128, dark in the distance */
static short wave[256];

static struct {
    unsigned char colors[FB_RAMP_LEN];
    float travel, spin, spin_rate, path_x, path_y, energy, since_beat;
    int sides;
} s;

static void make_tables(void)
{
    int x, y;

    if (depth[0][0])
        return;
    for (y = 0; y < TABLE_H; y++)
        for (x = 0; x < TABLE_W; x++) {
            float dx = x - TABLE_W / 2 + 0.5f, dy = y - TABLE_H / 2 + 0.5f;
            float r = sqrtf(dx * dx + dy * dy);
            angle[y][x] = (unsigned char)(int)(atan2f(dy, dx) / TAU * 256 + 256);
            depth[y][x] = (unsigned short)(256 * 60 / (r + 3));
            light[y][x] = (unsigned char)(128 * min(1, max(0, r - 9) / 85));
        }
    for (x = 0; x < 256; x++) {
        float v = sinf(x * TAU / 256) * 1.6f; /* flat tops look like tiles */
        wave[x] = (short)(max(-1, min(1, v)) * 128);
    }
}

static void init(unsigned seed)
{
    const unsigned char *ramp = fb_ramps[rng_next(&seed) % FB_RAMPS];
    int i;

    make_tables();
    for (i = 0; i < FB_RAMP_LEN; i++)
        s.colors[i] = ramp[i];
    s.travel = s.energy = 0;
    s.since_beat = 10;
    s.spin = rng_range(&seed, 0, 256);
    s.spin_rate = rng_range(&seed, 9, 16) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.path_x = rng_range(&seed, 0, TAU);
    s.path_y = rng_range(&seed, 0, TAU);
    s.sides = 3 + rng_next(&seed) % 3;
}

static void update(float dt, const Audio *audio)
{
    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.travel = fmodf(s.travel + (130 + 190 * s.energy) * dt, 256);
    s.spin = fmodf(s.spin + s.spin_rate * dt + 256, 256);
    s.path_x = turn(s.path_x, 0.53f * dt);
    s.path_y = turn(s.path_y, 0.71f * dt);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
}

static void draw(Framebuffer *fb)
{
    int left = (int)(REACH_X * (1 + 0.98f * sinf(s.path_x)));
    int top = (int)(REACH_Y * (1 + 0.96f * sinf(s.path_y)));
    int travel = (int)s.travel, spin = (int)(s.spin * s.sides), x, y;
    int bright = 300 + (int)(50 * expf(-s.since_beat / 0.15f));

    for (y = 0; y < SCREEN_H; y++) {
        const unsigned char *a = &angle[top + y][left], *l = &light[top + y][left];
        const unsigned short *d = &depth[top + y][left];
        for (x = 0; x < SCREEN_W; x++) {
            /* Tiles: rings times spokes, half a tile further from ring to ring. */
            int tile = wave[(d[x] + travel) & 255] * wave[(a[x] * s.sides + spin) & 255];
            int v = (128 + tile / 128) * l[x] / 256 * bright / 512; /* 0..87 */
            field[y][x] = (short)v;
        }
    }
    fb_set_colors(fb, s.colors[1], C64_BLACK);
    field_draw(fb, s.colors, FB_RAMP_LEN, 0);
}

const Effect fx_tunnel = { "tunnel", init, update, draw };
