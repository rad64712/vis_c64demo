/* A rope of shiny balls, tied into a knot, after the "unlimited bobs" of old demos. Each beat
** sends a bright pulse along it, so the last beats can still be seen. */
#include "effect.h"
#include "space.h"
#include <stdlib.h>
#include <string.h>

#define BALLS 120
#define W (SCREEN_W / 2)    /* double-wide pixels, as in multicolor mode */
#define H SCREEN_H
#define MIDDLE 95           /* screen line */
#define WIDE 122.0f         /* pixels from the middle to the end of a knot */
#define HIGH 75.0f
#define FAR_AWAY 3.2f       /* knots have radius 1 */
#define BALL 17.0f          /* lines */
#define SMALLEST 9
#define BIGGEST 32

#define POINTS 256          /* of a knot's line, before it is divided evenly */
#define CHANGE_BEATS 8
#define CHANGE_AFTER 8.0f   /* seconds, if there are no beats */
#define GLIDE 1.6f          /* seconds from one knot to the next */

#define PULSES 16           /* more than fit on the rope at the fastest tempo */
#define PULSE_TIME 3.0f     /* seconds from one end to the other */
#define PULSE_WIDE 2.6f     /* balls */

enum { TREFOIL, FIGURE_EIGHT, CINQUEFOIL, WICKER, KNOTS };

static struct {
    float x, y, z, rate_x, rate_y, rate_z, flow, flow_rate;
    float bass, since_change, shine;
    float pulse[PULSES];    /* seconds since each beat */
    int next_pulse, knot, last, beats, ramp, shining;
    unsigned rng;
} s;

/* The balls' places on each knot, at equal distances. One more to close the ring. */
static Vec3 path[KNOTS][BALLS + 1];

static Vec3 knot_point(int knot, float t)
{
    Vec3 v;
    float r;

    switch (knot) {
    case TREFOIL:
    case CINQUEFOIL: {
        float turns = knot == TREFOIL ? 3.0f : 5.0f;
        r = (1 + 0.45f * cosf(turns * t)) / 1.45f;
        v.x = r * cosf(2 * t);
        v.y = r * sinf(2 * t);
        v.z = 0.31f * sinf(turns * t);
        return v;
    }
    case FIGURE_EIGHT:
        r = (2 + cosf(2 * t)) / 3;
        v.x = r * cosf(3 * t);
        v.y = r * sinf(3 * t);
        v.z = 0.33f * sinf(4 * t);
        return v;
    default:
        v.x = 0.95f * cosf(3 * t + 0.7f);
        v.y = 0.85f * cosf(2 * t + 0.2f);
        v.z = 0.3f * cosf(7 * t);
        return v;
    }
}

static float distance(Vec3 a, Vec3 b)
{
    a.x -= b.x;
    a.y -= b.y;
    a.z -= b.z;
    return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
}

static void divide(int knot)
{
    const Vec3 middle = { 0, 0, 0 };
    float at[POINTS + 1], radius = 0;
    int i, k = 0;

    at[0] = 0;
    for (i = 1; i <= POINTS; i++)
        at[i] = at[i - 1] + distance(knot_point(knot, i * TAU / POINTS),
                                     knot_point(knot, (i - 1) * TAU / POINTS));
    for (i = 0; i <= BALLS; i++) {
        float want = at[POINTS] * i / BALLS;
        while (k < POINTS - 1 && at[k + 1] < want)
            k++;
        path[knot][i] = knot_point(knot, (k + (want - at[k]) / (at[k + 1] - at[k]))
                                         * TAU / POINTS);
        radius = max(radius, distance(path[knot][i], middle));
    }
    for (i = 0; i <= BALLS; i++) /* all of them the same size */
        path[knot][i] = mix(middle, path[knot][i], 1 / radius);
}

static void init(unsigned seed)
{
    int i;

    for (i = 0; i < KNOTS; i++)
        divide(i);
    memset(&s, 0, sizeof s);
    s.x = rng_range(&seed, 0, TAU);
    s.y = rng_range(&seed, 0, TAU);
    s.z = rng_range(&seed, 0, TAU);
    s.rate_x = rng_range(&seed, 0.5f, 0.8f);
    s.rate_y = rng_range(&seed, 0.35f, 0.6f);
    s.rate_z = rng_range(&seed, 0.25f, 0.45f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.flow_rate = rng_range(&seed, 5, 8); /* balls per second */
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.knot = s.last = (int)(rng_next(&seed) >> 8) % KNOTS;
    s.since_change = GLIDE;
    s.rng = seed;
    for (i = 0; i < PULSES; i++)
        s.pulse[i] = PULSE_TIME;
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.x = turn(s.x, s.rate_x * dt);
    s.y = turn(s.y, s.rate_y * dt);
    s.z = turn(s.z, s.rate_z * dt);
    s.flow = fmodf(s.flow + s.flow_rate * dt, BALLS);
    s.since_change += dt;
    s.shine -= dt;
    for (i = 0; i < PULSES; i++)
        s.pulse[i] = min(PULSE_TIME, s.pulse[i] + dt);
    if (audio->beat) {
        s.pulse[s.next_pulse] = 0;
        s.next_pulse = (s.next_pulse + 1) % PULSES;
        s.beats++;
    }
    if (audio->hit > 0) { /* a treble hit lights up single balls, each time others */
        s.shine = 0.08f + 0.12f * audio->hit;
        s.shining = (s.shining + 7) % 24;
    }
    if (s.since_change > GLIDE && (s.beats >= CHANGE_BEATS || s.since_change > CHANGE_AFTER)) {
        s.last = s.knot;
        s.knot = (s.knot + 1 + (int)(rng_next(&s.rng) >> 8) % (KNOTS - 1)) % KNOTS;
        s.since_change = 0;
        s.beats = 0;
    }
}

/* How much of a pulse is at a place on the rope, 0..1. */
static float pulse_at(float ball)
{
    float most = 0;
    int i;

    for (i = 0; i < PULSES; i++) {
        float part = s.pulse[i] / PULSE_TIME, off, here;
        if (part >= 1)
            continue;
        off = (ball - part * BALLS) / PULSE_WIDE;
        here = expf(-off * off) * min(1, (1 - part) * 8);
        most = max(most, here);
    }
    return most;
}

typedef struct { float x, y, z, size; int bright; } Ball;

static int compare(const void *a, const void *b)
{
    float d = ((const Ball *)b)->z - ((const Ball *)a)->z;
    return (d > 0) - (d < 0); /* the farthest first */
}

/* Light comes from the top left. The dark rim keeps the balls apart. */
static void draw_ball(unsigned char shade[H][W], const Ball *b)
{
    static const unsigned char steps[3][3] = { { 1, 2, 3 }, { 1, 3, 5 }, { 2, 5, 6 } };
    int size = max(SMALLEST, min(BIGGEST, (int)(b->size + 0.5f)));
    float radius = size * 0.5f;
    int left = (int)floorf((b->x - radius) / 2 + 0.5f), top = (int)floorf(b->y - radius + 0.5f);
    int x, y, wide = (size + 1) / 2;

    for (y = 0; y < size; y++)
        for (x = 0; x < wide; x++) {
            float dx = (x + 0.5f - wide * 0.5f) * 2 / radius, dy = (y + 0.5f) / radius - 1;
            float out = dx * dx + dy * dy, light;
            int px = left + x, py = top + y;
            if (out > 1.02f || px < 0 || px >= W || py < 0 || py >= H)
                continue;
            light = (dx + 0.35f) * (dx + 0.35f) + (dy + 0.4f) * (dy + 0.4f);
            shade[py][px] = steps[b->bright][out > 0.72f && dx + dy > -0.9f ? 0
                                             : light < 0.16f ? 2 : 1];
        }
}

static void draw(Framebuffer *fb)
{
    static unsigned char shade[H][W];
    Ball balls[BALLS];
    /* It never turns its narrow side to us. */
    Rotation r = rotation(0.75f * sinf(s.x), 0.7f * sinf(s.y), 0), spin = rotation(0, 0, s.z);
    float part = min(1, s.since_change / GLIDE), swell = 0.82f + 0.18f * s.bass;
    float between = s.flow - floorf(s.flow);
    int i;

    part = part * part * (3 - 2 * part);
    for (i = 0; i < BALLS; i++) {
        Vec3 now = mix(path[s.knot][i], path[s.knot][i + 1], between);
        Vec3 old = mix(path[s.last][i], path[s.last][i + 1], between);
        Vec3 v = rotate(&r, rotate(&spin, mix(old, now, part)));
        float zoom = FAR_AWAY / (FAR_AWAY + v.z), pulse = pulse_at(i + between);
        int number = (i - (int)s.flow + BALLS) % BALLS; /* of the ball that is here now */

        balls[i].x = SCREEN_W / 2 + v.x * WIDE * swell * zoom;
        balls[i].y = MIDDLE + v.y * HIGH * swell * zoom;
        balls[i].z = v.z;
        balls[i].size = BALL * zoom * (1 + 0.35f * pulse);
        balls[i].bright = pulse > 0.4f || (s.shine > 0 && number % 24 == s.shining) ? 2
                        : v.z > 0.15f ? 0 : 1;
    }
    qsort(balls, BALLS, sizeof *balls, compare);

    memset(shade, 0, sizeof shade);
    for (i = 0; i < BALLS; i++)
        draw_ball(shade, &balls[i]);
    multicolor_draw(fb, shade, fb_ramps[s.ramp]);
}

const Effect fx_knot = { "ball knot", init, update, draw };
