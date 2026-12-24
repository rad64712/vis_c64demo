/* Vector morph: a wireframe that turns into another one. Every shape has 12 edges, so
** each edge flies to a new place and none appears or vanishes. */
#include "vector.h"
#include "effect.h"
#include <string.h>

#define MORPH_BEATS 8
#define MORPH_AFTER 6.0f   /* seconds, if there are no beats */
#define MORPH_SECONDS 1.4f
#define DISTANCE 4.5f

static struct {
    float x, y, z, rate_x, rate_y, rate_z;
    float since_beat, since_morph, energy;
    int beats, from, to, ramp;
    unsigned rng;
} s;

/* Corners of the shapes, then two for each edge. A corner "m" halfway along an edge
** splits it in two, for shapes with fewer than 12 edges. */
typedef struct {
    Vec3 corner[12];
    unsigned char edge[VECTOR_EDGES][2];
} Shape;

#define T 1.25f
static const Shape shapes[VECTOR_SHAPES] = {
    { { { -.8f, -.8f, -.8f }, { .8f, -.8f, -.8f }, { .8f, .8f, -.8f }, { -.8f, .8f, -.8f }, /* cube */
        { -.8f, -.8f, .8f }, { .8f, -.8f, .8f }, { .8f, .8f, .8f }, { -.8f, .8f, .8f } },
      { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
        { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } } },
    { { { 0, -T, 0 }, { 0, T, 0 }, { -T, 0, 0 }, { 0, 0, -T }, { T, 0, 0 }, { 0, 0, T } }, /* octahedron */
      { { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 }, { 1, 2 }, { 1, 3 }, { 1, 4 }, { 1, 5 },
        { 2, 3 }, { 3, 4 }, { 4, 5 }, { 5, 2 } } },
    { { { 0, -1.2f, 0 }, { -1, .7f, -1 }, { 1, .7f, -1 }, { 1, .7f, 1 }, { -1, .7f, 1 }, /* pyramid */
        { -.5f, -.25f, -.5f }, { .5f, -.25f, -.5f }, { .5f, -.25f, .5f }, { -.5f, -.25f, .5f } },
      { { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 1 }, { 0, 5 }, { 0, 6 }, { 0, 7 }, { 0, 8 },
        { 5, 1 }, { 6, 2 }, { 7, 3 }, { 8, 4 } } },
    { { { -.9f, -.9f, -.9f }, { .9f, .9f, -.9f }, { .9f, -.9f, .9f }, { -.9f, .9f, .9f }, /* tetrahedron */
        { 0, 0, -.9f }, { 0, -.9f, 0 }, { -.9f, 0, 0 }, { .9f, 0, 0 }, { 0, .9f, 0 },
        { 0, 0, .9f } },
      { { 0, 4 }, { 4, 1 }, { 0, 5 }, { 5, 2 }, { 0, 6 }, { 6, 3 }, { 1, 7 }, { 7, 2 },
        { 1, 8 }, { 8, 3 }, { 2, 9 }, { 9, 3 } } },
    { { { 0, -1.1f, -.9f }, { 1, .6f, -.9f }, { -1, .6f, -.9f }, /* prism */
        { 0, -1.1f, .9f }, { 1, .6f, .9f }, { -1, .6f, .9f },
        { 0, -1.1f, 0 }, { 1, .6f, 0 }, { -1, .6f, 0 } },
      { { 0, 1 }, { 1, 2 }, { 2, 0 }, { 3, 4 }, { 4, 5 }, { 5, 3 },
        { 0, 6 }, { 6, 3 }, { 1, 7 }, { 7, 4 }, { 2, 8 }, { 8, 5 } } },
    { { { 0, -1.4f, .35f }, { 1.4f, 0, -.35f }, { 0, 1.4f, .35f }, { -1.4f, 0, -.35f }, /* star */
        { .42f, -.42f, 0 }, { .42f, .42f, 0 }, { -.42f, .42f, 0 }, { -.42f, -.42f, 0 } },
      { { 0, 4 }, { 4, 1 }, { 1, 5 }, { 5, 2 }, { 2, 6 }, { 6, 3 }, { 3, 7 }, { 7, 0 },
        { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 } } },
    { { { -.8f, -1.1f, -.8f }, { .8f, -1.1f, -.8f }, { .8f, -1.1f, .8f }, { -.8f, -1.1f, .8f }, /* hourglass */
        { -.8f, 1.1f, -.8f }, { .8f, 1.1f, -.8f }, { .8f, 1.1f, .8f }, { -.8f, 1.1f, .8f } },
      { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
        { 0, 6 }, { 1, 7 }, { 2, 4 }, { 3, 5 } } },
};
#undef T

void vector_shape(int shape, Vec3 out[VECTOR_EDGES][2])
{
    int i, k;
    for (i = 0; i < VECTOR_EDGES; i++)
        for (k = 0; k < 2; k++)
            out[i][k] = shapes[shape].corner[shapes[shape].edge[i][k]];
}

void vector_edges(Vec3 out[VECTOR_EDGES][2])
{
    Vec3 old[VECTOR_EDGES][2];
    float part = s.since_morph / MORPH_SECONDS;
    int i, k;

    part = part > 1 ? 1 : part * part * (3 - 2 * part);
    vector_shape(s.from, old);
    vector_shape(s.to, out);
    for (i = 0; i < VECTOR_EDGES; i++)
        for (k = 0; k < 2; k++)
            out[i][k] = mix(old[i][k], out[i][k], part);
}

static void init(unsigned seed)
{
    s.x = rng_range(&seed, 0, TAU);
    s.y = rng_range(&seed, 0, TAU);
    s.z = rng_range(&seed, 0, TAU);
    s.rate_x = rng_range(&seed, 0.5f, 0.9f);
    s.rate_y = rng_range(&seed, 0.7f, 1.2f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.rate_z = rng_range(&seed, 0.1f, 0.4f);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.from = s.to = (rng_next(&seed) >> 8) % VECTOR_SHAPES;
    s.since_beat = 10;
    s.since_morph = MORPH_SECONDS;
    s.energy = 0;
    s.beats = 0;
    s.rng = seed;
}

static void update(float dt, const Audio *audio)
{
    float speed;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    speed = (0.6f + 0.9f * s.energy) * dt;
    s.x = turn(s.x, s.rate_x * speed);
    s.y = turn(s.y, s.rate_y * speed);
    s.z = turn(s.z, s.rate_z * speed);
    s.since_beat += dt;
    s.since_morph += dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.beats++;
    }
    if (s.since_morph >= MORPH_SECONDS
        && (s.beats >= MORPH_BEATS || s.since_morph >= MORPH_AFTER)) {
        s.from = s.to;
        s.to = (s.to + 1 + (rng_next(&s.rng) >> 8) % (VECTOR_SHAPES - 1)) % VECTOR_SHAPES;
        s.since_morph = 0;
        s.beats = 0;
    }
}

static void draw(Framebuffer *fb)
{
    Vec3 edge[VECTOR_EDGES][2];
    Rotation r = rotation(s.x, s.y, s.z);
    float size = 275 * space_size * (1 + 0.22f * expf(-s.since_beat / 0.16f));
    int order[VECTOR_EDGES], i, k;

    vector_edges(edge);
    for (i = 0; i < VECTOR_EDGES; i++) {
        float z;
        for (k = 0; k < 2; k++)
            edge[i][k] = rotate(&r, edge[i][k]);
        /* Near edges first: they decide the color of a cell. */
        z = edge[i][0].z + edge[i][1].z;
        for (k = i; k > 0; k--) {
            const Vec3 *other = edge[order[k - 1]];
            if (other[0].z + other[1].z <= z)
                break;
            order[k] = order[k - 1];
        }
        order[k] = i;
    }
    bitmap_new_frame();
    for (i = 0; i < VECTOR_EDGES; i++) {
        const Vec3 *e = edge[order[i]];
        float x[2], y[2], z = (e[0].z + e[1].z) / 2;
        for (k = 0; k < 2; k++) {
            x[k] = SCREEN_W / 2 + e[k].x * size / (DISTANCE + e[k].z);
            y[k] = space_middle + e[k].y * size / (DISTANCE + e[k].z);
        }
        bitmap_line(fb, x[0], y[0], x[1], y[1], 2,
                    fb_ramps[s.ramp][z < -0.35f ? 6 : z < 0.35f ? 5 : 4]);
    }
}

const Effect fx_vector = { "vector morph", init, update, draw };
