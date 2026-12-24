/* Rotozoomer: a wall of letters from the title turns and zooms. The letters are one
** color per 8x8 cell and the wall another. */
#include "effect.h"
#include "font.h"
#include "scroller.h"

#define SIZE 32  /* the wall repeats after 4 x 4 letters */
#define BLOCK 2  /* pixels per step */

static struct {
    unsigned char wall[SIZE][SIZE]; /* 1: part of a letter */
    float angle, rate, push, x, y, drift, breath, bass, stripes;
    int ramp;
} s;

static void init(unsigned seed)
{
    const char *text = scroller_text(), *p = text;
    int i, x, y, letters = 0;

    for (; *p; p++)
        letters += *p != ' ';
    if (!letters)
        text = "C64 "; /* nothing to show */
    p = text;
    for (i = 0; i < 16; i++, p++) {
        while (*p == ' ' || !*p)
            p = *p ? p + 1 : text;
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                s.wall[i / 4 * 8 + y][i % 4 * 8 + x] = (unsigned char)font_pixel(*p, x, y);
    }
    s.angle = rng_range(&seed, 0, TAU);
    s.rate = rng_range(&seed, 0.25f, 0.45f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.drift = rng_range(&seed, 0, TAU);
    s.breath = rng_range(&seed, 0, TAU);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.x = s.y = s.push = s.bass = s.stripes = 0;
}

static void update(float dt, const Audio *audio)
{
    float decay = expf(-dt / 0.25f);

    s.bass += (audio->bass - s.bass) * approach(dt, 0.15f);
    if (audio->beat)
        s.push = 1;
    /* The exact way that a decaying push goes in dt seconds. */
    s.angle = turn(s.angle, s.rate * (dt + 2.5f * s.push * 0.25f * (1 - decay)));
    s.push *= decay;
    s.drift = turn(s.drift, 0.23f * dt);
    s.breath = turn(s.breath, 0.41f * dt);
    s.x = fmodf(s.x + 5 * cosf(s.drift) * dt + SIZE, SIZE);
    s.y = fmodf(s.y + 5 * sinf(s.drift) * dt + SIZE, SIZE);
    s.stripes = fmodf(s.stripes + 9 * dt, 96);
}

static void draw(Framebuffer *fb)
{
    static const unsigned char shades[4] = { 4, 5, 5, 4 };
    const unsigned char *ramp = fb_ramps[s.ramp];
    float zoom = (0.21f + 0.09f * sinf(s.breath)) * (1 - 0.25f * s.bass); /* per pixel */
    int dx = (int)(cosf(s.angle) * zoom * BLOCK * 65536);
    int dy = (int)(sinf(s.angle) * zoom * BLOCK * 65536);
    /* The middle of the screen stays on the same spot of the wall. */
    int left = (int)(s.x * 65536) - dx * (SCREEN_W / BLOCK / 2) + dy * (SCREEN_H / BLOCK / 2);
    int top = (int)(s.y * 65536) - dy * (SCREEN_W / BLOCK / 2) - dx * (SCREEN_H / BLOCK / 2);
    int x, y;

    fb_set_colors(fb, ramp[1], ramp[1]);
    fb_clear(fb);
    for (y = 0; y < SCREEN_H; y += BLOCK) {
        unsigned char *out = &fb->px[SCREEN_Y + y][SCREEN_X];
        unsigned char color = ramp[shades[(y / 8 + (int)s.stripes / 8) / 3 % 4]];
        int u = left, v = top;
        for (x = 0; x < SCREEN_W; x += BLOCK) {
            if (s.wall[v >> 16 & (SIZE - 1)][u >> 16 & (SIZE - 1)])
                out[x] = out[x + 1] = out[x + FB_W] = out[x + FB_W + 1] = color;
            u += dx;
            v += dy;
        }
        left -= dy;
        top += dx;
    }
}

const Effect fx_rotozoom = { "rotozoomer", init, update, draw };
