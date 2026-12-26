/* Interference circles: two or three sets of rings, or rings and rays, on top of each other.
** Where two of them meet, the color flips. The music moves their middles, never the rings
** quickly: these patterns fill the screen, so fast rings would make all of it flicker. */
#include "effect.h"

#define REACH_X 130 /* how far a middle may leave the middle of the screen */
#define REACH_Y 90
#define TABLE_W (SCREEN_W + 2 * REACH_X)
#define TABLE_H (SCREEN_H + 2 * REACH_Y)
#define RING_W 8    /* and the gaps too */
#define RAYS 16
#define COLORS 5

static unsigned char ring[TABLE_H][TABLE_W]; /* 256 is a ring and a gap */
static unsigned char ray[TABLE_H][TABLE_W];  /* 256 is a ray and a gap */

enum { TWO_SETS, RINGS_AND_RAYS, THREE_SETS, STYLES };

/* Areas of these colors drift over the pattern: rings and gaps. */
static const unsigned char palettes[4][2][COLORS] = {
    { { C64_LIGHT_BLUE, C64_CYAN, C64_LIGHT_GREEN, C64_YELLOW, C64_LIGHT_RED },
      { C64_BLUE, C64_BLUE, C64_BLUE, C64_PURPLE, C64_PURPLE } },
    { { C64_ORANGE, C64_LIGHT_RED, C64_YELLOW, C64_LIGHT_RED, C64_LIGHT_BLUE },
      { C64_BROWN, C64_RED, C64_RED, C64_PURPLE, C64_BLUE } },
    { { C64_LIGHT_RED, C64_YELLOW, C64_LIGHT_GREEN, C64_CYAN, C64_LIGHT_BLUE },
      { C64_PURPLE, C64_RED, C64_BLUE, C64_BLUE, C64_PURPLE } },
    { { C64_GREEN, C64_LIGHT_GREEN, C64_YELLOW, C64_LIGHT_GREEN, C64_CYAN },
      { C64_BLUE, C64_DARK_GREY, C64_BROWN, C64_BLUE, C64_BLUE } }
};

static struct {
    int style, palette;
    float x, y, around, around_rate; /* where the sets are on their ways */
    float drift, spin, color[3];
    float energy, bass, since_beat, sparkle;
    unsigned which;
} s;

static void make_tables(void)
{
    int x, y;

    if (ring[0][0] || ring[0][1])
        return;
    for (y = 0; y < TABLE_H; y++)
        for (x = 0; x < TABLE_W; x++) {
            float dx = x - TABLE_W / 2 + 0.5f, dy = y - TABLE_H / 2 + 0.5f;
            ring[y][x] = (unsigned char)(int)(sqrtf(dx * dx + dy * dy) * 128 / RING_W);
            ray[y][x] = (unsigned char)(int)((atan2f(dy, dx) / TAU + 1) * 256 * RAYS);
        }
}

static void init(unsigned seed)
{
    int i;

    make_tables();
    s.style = (rng_next(&seed) >> 8) % STYLES;
    s.palette = rng_next(&seed) >> 8 & 3;
    s.x = rng_range(&seed, 0, TAU);
    s.y = rng_range(&seed, 0, TAU);
    s.around = rng_range(&seed, 0, TAU);
    s.around_rate = rng_range(&seed, 0.2f, 0.35f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    for (i = 0; i < 3; i++)
        s.color[i] = rng_range(&seed, 0, TAU);
    s.drift = s.spin = s.energy = s.bass = s.sparkle = 0;
    s.since_beat = 10;
    s.which = 0;
}

static void update(float dt, const Audio *audio)
{
    static const float color_rate[3] = { 0.5f, -0.37f, 0.61f };
    float speed = s.energy;
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.35f);
    speed = (0.6f + 0.4f * (speed + s.energy)) * dt;
    s.x = turn(s.x, 0.43f * speed);
    s.y = turn(s.y, 0.59f * speed);
    s.around = turn(s.around, s.around_rate * speed);
    s.drift = fmodf(s.drift + 200 * dt, 256);
    s.spin = fmodf(s.spin + 60 * dt, 256);
    for (i = 0; i < 3; i++)
        s.color[i] = turn(s.color[i], color_rate[i] * dt);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
    s.sparkle -= dt;
    if (audio->hit > 0) {
        s.sparkle = 0.08f + 0.1f * audio->hit;
        s.which++;
    }
}

/* The table, moved so that its middle is at this distance from the middle of the screen. */
static const unsigned char *moved(unsigned char table[TABLE_H][TABLE_W], float x, float y)
{
    int left = REACH_X - (int)floorf(x + 0.5f), top = REACH_Y - (int)floorf(y + 0.5f);
    return &table[max(0, min(2 * REACH_Y, top))][max(0, min(2 * REACH_X, left))];
}

static void draw(Framebuffer *fb)
{
    /* A beat pushes the middles apart, and they swing back. */
    float t = s.since_beat, push = 5 * expf(-t / 0.3f) * sinf(min(t, 3) * 9);
    float apart = 20 + 16 * s.bass + push;
    float x = 48 * sinf(s.x), y = 26 * sinf(s.y);
    const unsigned char *set[3] = {0};
    int offset[3] = {0}, sets = s.style == THREE_SETS ? 3 : 2, i, cx, cy, u, v;

    for (i = 0; i < sets; i++) {
        float at = s.around + i * TAU / sets;
        int rays = i == 1 && s.style == RINGS_AND_RAYS;
        set[i] = moved(rays ? ray : ring, x + apart * 1.3f * cosf(at), y + apart * sinf(at));
        offset[i] = rays ? (int)s.spin : 256 - (int)s.drift; /* the rings grow */
    }
    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    for (cy = 0; cy < SCREEN_H; cy += 8)
        for (cx = 0; cx < SCREEN_W; cx += 8) {
            float dx = cx + 4 - SCREEN_W / 2 - x, dy = cy + 4 - SCREEN_H / 2 - y;
            float wave = sqrtf(dx * dx + dy * dy) - t * 260; /* a bright ring runs outward */
            float tone = sinf(cx * 0.017f + s.color[0]) + sinf(cy * 0.026f + s.color[1])
                       + sinf((cx + cy) * 0.012f + s.color[2]);
            int k = max(0, min(COLORS - 1, (int)((tone + 2.2f) * COLORS / 4.4f)));
            unsigned h = (cx / 8 * 31 + cy / 8 * 57 + s.which * 13) * 2654435761u;
            unsigned char color[2];
            color[0] = palettes[s.palette][1][k];
            color[1] = palettes[s.palette][0][k];
            if (fabsf(wave) < 10 || (s.sparkle > 0 && (h >> 16) % 24 == 0))
                color[1] = C64_WHITE;
            for (v = cy; v < cy + 8; v++) {
                unsigned char *out = &fb->px[SCREEN_Y + v][SCREEN_X + cx];
                int from = v * TABLE_W + cx;
                for (u = 0; u < 8; u++) {
                    int flip = (set[0][from + u] + offset[0]) ^ (set[1][from + u] + offset[1]);
                    if (sets == 3)
                        flip ^= set[2][from + u] + offset[2];
                    out[u] = color[flip >> 7 & 1];
                }
            }
        }
}

const Effect fx_moire = { "interference", init, update, draw };
