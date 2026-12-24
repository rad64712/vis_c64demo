/* A wireframe landscape that flies towards us. Each new row of hills at the horizon is
** as high as the bass at that moment, so the last seconds of music pass by. */
#include "effect.h"
#include "space.h"

#define ROWS 15
#define COLUMNS 17
#define HORIZON 84       /* screen line */
#define CAMERA 2.0f      /* height; no hill is higher, so none covers the sky */
#define LENS 118.0f
#define NEAREST 0.75f    /* distance of the row that leaves */

static struct {
    float height[ROWS][COLUMNS]; /* a ring buffer of rows */
    int newest;
    float travel;                /* rows since the newest one appeared, 0..1 */
    float speed, bass, energy, since_beat;
    int sky, ground;
    unsigned rng;
} s;

/* Hills on both sides, a flat valley in the middle. */
static void add_row(void)
{
    int i;

    s.newest = (s.newest + 1) % ROWS;
    for (i = 0; i < COLUMNS; i++) {
        float side = fabsf(i - (COLUMNS - 1) / 2.0f) / (COLUMNS / 2);
        float hill = (0.05f + 1.7f * side) * rng_range(&s.rng, 0.15f, 1);
        s.height[s.newest][i] = hill * (0.15f + 0.95f * s.bass);
    }
}

static void init(unsigned seed)
{
    int i;

    s.rng = seed;
    s.speed = rng_range(&s.rng, 2.6f, 3.4f); /* rows per second */
    s.sky = rng_next(&s.rng) >> 16 & 1 ? 0 : 3;
    s.ground = rng_next(&s.rng) % FB_RAMPS;
    s.travel = s.energy = 0;
    s.bass = 0.3f;
    s.since_beat = 10;
    for (i = 0; i < ROWS; i++)
        add_row();
    s.bass = 0;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.08f);
    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.travel += s.speed * dt;
    while (s.travel >= 1) {
        s.travel -= 1;
        add_row();
    }
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
}

/* Dark at the top, brighter towards the horizon. Two colors alternate from line to
** line in between. The glow over the horizon follows the beat. */
static void draw_sky(Framebuffer *fb)
{
    float glow = 9 + 5 * s.energy + 7 * expf(-s.since_beat / 0.15f);
    int bottom = SCREEN_Y + HORIZON, y;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    for (y = 0; y < bottom; y++) {
        int above = bottom - y;
        float shade = above < glow ? 5 - 2 * above / glow : 3 * (1 - (above - glow) / 95);
        int step = (int)(shade * 2 + 0.5f);
        int color = step <= 0 ? 0 : step / 2 + (step & y & 1);
        fb->border[y] = fb->background[y] = fb_ramps[s.sky][color];
    }
    fb_clear(fb);
}

/* The highest thing drawn so far in each screen column: near hills hide far ones. */
static int top[SCREEN_W];

static void hill_line(Framebuffer *fb, float x0, float y0, float x1, float y1, int color)
{
    float longest = max(fabsf(x1 - x0), fabsf(y1 - y0));
    int i, steps = (int)ceilf(longest);

    for (i = 0; i <= steps; i++) {
        float part = steps ? (float)i / steps : 0;
        int x = (int)floorf(x0 + (x1 - x0) * part), y = (int)floorf(y0 + (y1 - y0) * part);
        if (x >= 0 && x < SCREEN_W && y < top[x])
            bitmap_dot(fb, x, y, 1, color);
    }
}

static void raise_top(float x0, float y0, float x1, float y1)
{
    int x, last = min(SCREEN_W - 1, (int)floorf(x1));
    for (x = max(0, (int)floorf(x0)); x <= last; x++) {
        int y = (int)floorf(y0 + (y1 - y0) * (x - x0) / max(x1 - x0, 1));
        top[x] = min(top[x], y);
    }
}

static void draw(Framebuffer *fb)
{
    float x[ROWS][COLUMNS], y[ROWS][COLUMNS];
    int i, k;

    draw_sky(fb);
    for (i = 0; i < ROWS; i++) { /* 0 is the nearest */
        const float *height = s.height[(s.newest + 1 + i) % ROWS];
        float z = NEAREST + (i + 1 - s.travel) * 0.62f;
        for (k = 0; k < COLUMNS; k++) {
            x[i][k] = SCREEN_W / 2 + (k - (COLUMNS - 1) / 2.0f) * 0.85f * LENS / z;
            y[i][k] = HORIZON + (CAMERA - height[k]) * LENS / z;
        }
    }
    for (i = 0; i < SCREEN_W; i++)
        top[i] = SCREEN_H;
    bitmap_new_frame();
    for (i = 0; i < ROWS; i++) {
        int color = fb_ramps[s.ground][i < 3 ? 5 : i < 6 ? 4 : i < 10 ? 3 : 2];
        for (k = 0; k < COLUMNS; k++) {
            if (i > 0)
                hill_line(fb, x[i - 1][k], y[i - 1][k], x[i][k], y[i][k], color);
            if (k > 0)
                hill_line(fb, x[i][k - 1], y[i][k - 1], x[i][k], y[i][k], color);
        }
        for (k = 1; k < COLUMNS; k++)
            raise_top(x[i][k - 1], y[i][k - 1], x[i][k], y[i][k]);
    }
}

const Effect fx_landscape = { "landscape", init, update, draw };
