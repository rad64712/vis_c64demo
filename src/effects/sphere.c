/* A sphere of dots. Bass swells it, and a beat sends a ripple from pole to pole. */
#include "effect.h"
#include "space.h"

#define DOTS 250

static struct {
    Vec3 dot[DOTS];
    float x, y, rate_x, rate_y;
    float bass, since_beat;
    int ramp;
} s;

static void init(unsigned seed)
{
    int i;

    for (i = 0; i < DOTS; i++) { /* a spiral that covers the sphere evenly */
        float height = 1 - (i + 0.5f) * 2 / DOTS, around = i * 2.39996f;
        float r = sqrtf(1 - height * height);
        s.dot[i].x = r * cosf(around);
        s.dot[i].y = height;
        s.dot[i].z = r * sinf(around);
    }
    s.x = rng_range(&seed, 0, TAU);
    s.y = rng_range(&seed, 0, TAU);
    s.rate_x = rng_range(&seed, 0.25f, 0.5f);
    s.rate_y = rng_range(&seed, 0.6f, 1.0f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.bass = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.x = turn(s.x, s.rate_x * dt);
    s.y = turn(s.y, s.rate_y * dt);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
}

/* How far the ripple lifts a dot at an angle from the pole. */
static float ripple(float angle)
{
    float d = (angle - s.since_beat * 6.5f) / 0.4f;
    return d * d > 9 ? 0 : 0.28f * expf(-d * d);
}

static void draw(Framebuffer *fb)
{
    static const signed char shade[4] = { 6, 5, 4, 3 };
    Rotation r = rotation(s.x, s.y, 0);
    Vec3 v[DOTS];
    int layer, i;

    for (i = 0; i < DOTS; i++) {
        float size = 1 + 0.2f * s.bass + ripple(acosf(s.dot[i].y));
        v[i] = rotate(&r, s.dot[i]);
        v[i].x *= size;
        v[i].y *= size;
    }
    bitmap_new_frame();
    for (layer = 0; layer < 4; layer++) /* near dots first */
        for (i = 0; i < DOTS; i++) {
            int at = (int)((v[i].z + 1) * 2);
            float scale = 178 * space_size / (3.2f + v[i].z);
            if ((at < 0 ? 0 : at > 3 ? 3 : at) != layer)
                continue;
            bitmap_dot(fb, (int)floorf(SCREEN_W / 2 + v[i].x * scale),
                       (int)floorf(space_middle - 2 + v[i].y * scale), layer < 1 ? 3 : layer < 3 ? 2 : 1,
                       fb_ramps[s.ramp][shade[layer]]);
        }
}

const Effect fx_sphere = { "dot sphere", init, update, draw };
