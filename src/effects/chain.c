/* Eight ball sprites that follow each other on a curved path. Eight is all the
** VIC-II can show on one raster line. */
#include "effect.h"
#include "sprite.h"

#define BALLS 8

static struct {
    float a, b, rate_a, rate_b, gap, width;
    float mid, since_beat, shine;
    int ramp, step, shining;
} s;

static void init(unsigned seed)
{
    static const float ratios[][2] = { { 1, 2 }, { 2, 3 }, { 3, 2 }, { 1, 3 }, { 3, 4 } };
    int k = rng_next(&seed) % 5;
    float speed = rng_range(&seed, 0.6f, 0.9f);

    s.rate_a = ratios[k][0] * speed;
    s.rate_b = ratios[k][1] * speed;
    s.a = rng_range(&seed, 0, TAU);
    s.b = rng_range(&seed, 0, TAU);
    s.gap = rng_range(&seed, 0.14f, 0.19f); /* seconds between two balls */
    s.width = rng_range(&seed, 120, 155);   /* the widest paths dip under the border */
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.step = 0;
    s.mid = s.shine = 0;
    s.shining = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.a = turn(s.a, s.rate_a * dt);
    s.b = turn(s.b, s.rate_b * dt);
    s.mid += (audio->mid - s.mid) * approach(dt, 0.3f);
    s.since_beat += dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.step = (s.step + 1) % FB_RAMPS;
    }
    s.shine -= dt;
    if (audio->hit > 0) { /* a treble hit lights up one ball after the other */
        s.shine = 0.08f + 0.12f * audio->hit;
        s.shining = (s.shining + 1) % BALLS;
    }
}

static void draw(Framebuffer *fb)
{
    int i;

    for (i = 0; i < BALLS; i++) {
        const unsigned char *ramp = fb_ramps[(s.ramp + s.step + i / 2) % FB_RAMPS];
        unsigned char colors[3];
        float back = i * s.gap;
        /* The bounce runs down the chain: each ball starts a little later. */
        float t = (s.since_beat - i * 0.025f) / 0.3f;
        float hop = t > 0 && t < 1 ? 22 * 4 * t * (1 - t) : 0;
        float x = SCREEN_W / 2 + s.width * sinf(s.a - s.rate_a * back);
        float y = 84 + (45 + 25 * s.mid) * sinf(s.b - s.rate_b * back) - hop;

        int shines = s.shine > 0 && i == s.shining;

        colors[0] = ramp[shines ? 4 : 2];
        colors[1] = ramp[shines ? 6 : 4];
        colors[2] = ramp[6];
        sprite_draw(fb, &sprite_ball, (int)floorf(x) - SPRITE_W / 2,
                    (int)floorf(y) - SPRITE_H_PX / 2, colors, 0);
    }
}

const Effect fx_chain = { "sprite chain", init, update, draw };
