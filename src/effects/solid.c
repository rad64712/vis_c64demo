/* Solid, dithered objects that turn, and a ball of glass. Each beat pushes them, and now and then
** one shrinks away and another one comes. */
#include "effect.h"
#include "space.h"
#include <string.h>

#define W (SCREEN_W / 2)     /* double-wide pixels, as in multicolor mode */
#define H SCREEN_H
#define MIDDLE 95            /* screen line */
#define FAR_AWAY 4.0f        /* objects have radius 1 */
#define SIZE 296.0f          /* at the most, with the loudest bass and on a beat */

#define PUSH_TIME 0.22f      /* seconds that a push lasts */
#define PUSH 4.0f            /* so much faster it turns at first */
#define CHANGE_BEATS 8
#define CHANGE_AFTER 7.0f    /* seconds, if there are no beats */
#define SHRINK 0.22f         /* seconds */
#define GROW 0.35f

enum { CUBE, PYRAMID, TORUS, DIAMOND, GLASS, OBJECTS };

static struct {
    float x, y, rate_x, rate_y;
    float bass, push, shine, since_change;
    int object, last, beats, ramp;
    unsigned rng;
} s;

static void init(unsigned seed)
{
    memset(&s, 0, sizeof s);
    s.x = rng_range(&seed, 0, TAU);
    s.y = rng_range(&seed, 0, TAU);
    s.rate_x = rng_range(&seed, 0.45f, 0.75f);
    s.rate_y = rng_range(&seed, 0.7f, 1.1f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.object = s.last = (int)(rng_next(&seed) >> 8) % OBJECTS;
    s.since_change = SHRINK + GROW;
    s.rng = seed;
}

static void update(float dt, const Audio *audio)
{
    float left = expf(-dt / PUSH_TIME);
    float time = dt + PUSH * PUSH_TIME * s.push * (1 - left); /* a push makes it run faster */

    s.x = turn(s.x, s.rate_x * time);
    s.y = turn(s.y, s.rate_y * time);
    s.push *= left;
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.shine -= dt;
    s.since_change += dt;
    if (audio->hit > 0)
        s.shine = 0.05f + 0.06f * audio->hit;
    if (audio->beat) {
        s.push = 1;
        s.beats++;
    }
    if (s.beats >= CHANGE_BEATS || s.since_change > CHANGE_AFTER) {
        s.last = s.object;
        s.object = (s.object + 1 + (int)(rng_next(&s.rng) >> 8) % (OBJECTS - 1)) % OBJECTS;
        s.since_change = 0;
        s.beats = 0;
    }
}

/* Louder is larger, a beat gives a jolt, and in a change it goes down to nothing. */
static float size_now(void)
{
    float size = SIZE * (0.8f + 0.12f * s.bass + 0.08f * s.push), part;

    if (s.since_change < SHRINK) {
        part = s.since_change / SHRINK;
        return size * (1 - part * part);
    }
    part = min(1, (s.since_change - SHRINK) / GROW);
    return size * (1 - (1 - part) * (1 - part));
}

typedef struct { float x, y, z, light; } Corner;

typedef struct {
    unsigned char shade[H][W]; /* step of the color ramp, 0: nothing */
    float depth[H][W];
} Solid;

static float light_on(Vec3 normal)
{
    /* A treble hit makes the lamp a little brighter. */
    float toward = -0.45f * normal.x - 0.65f * normal.y - 0.61f * normal.z;
    return 0.1f + 0.9f * max(0, toward) + (s.shine > 0 ? 0.12f : 0);
}

static Corner project(Vec3 v, float light)
{
    float zoom = size_now() / (FAR_AWAY + v.z);
    Corner c;

    c.x = (SCREEN_W / 2 + v.x * zoom) / 2;
    c.y = MIDDLE + v.y * zoom;
    c.z = v.z;
    c.light = light;
    return c;
}

static void triangle(Solid *out, const Corner *a, const Corner *b, const Corner *c)
{
    static const unsigned char bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    int x0 = max(0, (int)floorf(min(a->x, min(b->x, c->x))));
    int x1 = min(W - 1, (int)ceilf(max(a->x, max(b->x, c->x))));
    int y0 = max(0, (int)floorf(min(a->y, min(b->y, c->y))));
    int y1 = min(H - 1, (int)ceilf(max(a->y, max(b->y, c->y))));
    int x, y;

    if (fabsf(area) < 1e-4f)
        return;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f, z, value;
            float v = ((px - a->x) * (c->y - a->y) - (py - a->y) * (c->x - a->x)) / area;
            float w = ((b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x)) / area;
            float u = 1 - v - w;
            int step;
            if (u < -0.001f || v < -0.001f || w < -0.001f)
                continue;
            z = u * a->z + v * b->z + w * c->z;
            if (out->shade[y][x] && z >= out->depth[y][x])
                continue;
            value = 1 + 5 * (u * a->light + v * b->light + w * c->light);
            step = (int)value;
            step += (value - step) * 16 > bayer[y & 3][x & 3];
            out->shade[y][x] = (unsigned char)max(1, min(step, FB_RAMP_LEN - 1));
            out->depth[y][x] = z;
        }
}

/* A flat face with three or four corners, which seen from outside may turn either way. */
static void face(Solid *out, const Rotation *r, const Vec3 *corner, const char *index)
{
    Vec3 v[4], normal;
    Corner c[4];
    int i, n = (int)strlen(index);
    float length, light;

    for (i = 0; i < n; i++)
        v[i] = rotate(r, corner[index[i] - '0']);
    normal.x = (v[1].y - v[0].y) * (v[2].z - v[0].z) - (v[1].z - v[0].z) * (v[2].y - v[0].y);
    normal.y = (v[1].z - v[0].z) * (v[2].x - v[0].x) - (v[1].x - v[0].x) * (v[2].z - v[0].z);
    normal.z = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[1].y - v[0].y) * (v[2].x - v[0].x);
    length = sqrtf(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    /* The middle of every object is at 0, so outwards is where the corners are. */
    if (normal.x * v[0].x + normal.y * v[0].y + normal.z * v[0].z < 0)
        length = -length;
    normal.x /= length;
    normal.y /= length;
    normal.z /= length;
    light = light_on(normal);
    for (i = 0; i < n; i++)
        c[i] = project(v[i], light);
    for (i = 2; i < n; i++)
        triangle(out, &c[0], &c[i - 1], &c[i]);
}

static void torus(Solid *out, const Rotation *r)
{
    enum { AROUND = 24, TUBE = 12 };
    Corner c[AROUND][TUBE];
    int i, k;

    for (i = 0; i < AROUND; i++)
        for (k = 0; k < TUBE; k++) {
            float a = i * TAU / AROUND, b = k * TAU / TUBE;
            Vec3 normal = { cosf(a) * cosf(b), sinf(b), sinf(a) * cosf(b) }, v;
            v.x = 0.68f * cosf(a) + 0.32f * normal.x;
            v.y = 0.32f * normal.y;
            v.z = 0.68f * sinf(a) + 0.32f * normal.z;
            c[i][k] = project(rotate(r, v), light_on(rotate(r, normal)));
        }
    for (i = 0; i < AROUND; i++)
        for (k = 0; k < TUBE; k++) {
            const Corner *next = c[(i + 1) % AROUND];
            int up = (k + 1) % TUBE;
            triangle(out, &c[i][k], &next[k], &next[up]);
            triangle(out, &c[i][k], &next[up], &c[i][up]);
        }
}

/* Marks a facet of the glass ball: what it puts in place of the bits in mask. */
static void pane(Solid *out, const Corner c[3], int bits, int mask)
{
    float area = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x);
    int x0 = max(0, (int)floorf(min(c[0].x, min(c[1].x, c[2].x))));
    int x1 = min(W - 1, (int)ceilf(max(c[0].x, max(c[1].x, c[2].x))));
    int y0 = max(0, (int)floorf(min(c[0].y, min(c[1].y, c[2].y))));
    int y1 = min(H - 1, (int)ceilf(max(c[0].y, max(c[1].y, c[2].y))));
    int x, y;

    if (fabsf(area) < 1e-4f)
        return;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            float px = x + 0.5f - c[0].x, py = y + 0.5f - c[0].y;
            float v = (px * (c[2].y - c[0].y) - py * (c[2].x - c[0].x)) / area;
            float w = ((c[1].x - c[0].x) * py - (c[1].y - c[0].y) * px) / area;
            if (v >= -0.001f && w >= -0.001f && v + w <= 1.001f)
                out->shade[y][x] = (unsigned char)((out->shade[y][x] & ~mask) | bits);
        }
}

/* A "glenz" ball: a cube with a low pyramid on each side. Its 24 facets are tinted and clear in
** turn, and each pixel shows the one in front together with the one behind it. */
static void glass(Solid *out, const Rotation *r)
{
    enum { FRONT_CLEAR = 1, FRONT_TINTED, FRONT, BACK_CLEAR, BACK_TINTED = 8, BACK = 12 };
    /* [front is tinted][back is tinted] */
    static const unsigned char shades[2][2] = { { 2, 3 }, { 5, 6 } };
    static const float turns[5][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 } };
    const float edge = 0.57735f; /* so all corners are on a ball of radius 1 */
    int side, i, k, x, y;

    for (side = 0; side < 6; side++)
        for (i = 0; i < 4; i++) {
            float v[3][3] = {{0}};
            Corner c[3];
            int axis = side / 2, sign = side % 2 ? 1 : -1, tinted, front;
            v[0][axis] = (float)sign;
            for (k = 0; k < 2; k++) {
                v[k + 1][axis] = sign * edge;
                v[k + 1][(axis + 1) % 3] = turns[i + k][0] * edge;
                v[k + 1][(axis + 2) % 3] = turns[i + k][1] * edge;
            }
            for (k = 0; k < 3; k++) {
                Vec3 corner = { v[k][0], v[k][1], v[k][2] };
                c[k] = project(rotate(r, corner), 0);
            }
            /* Which way round the corners go on the screen tells if we see it from outside. */
            front = ((c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x) > 0)
                == (sign > 0);
            tinted = i % 2 == side % 2;
            pane(out, c, front ? tinted ? FRONT_TINTED : FRONT_CLEAR
                               : tinted ? BACK_TINTED : BACK_CLEAR, front ? FRONT : BACK);
        }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            int bits = out->shade[y][x];
            if (bits)
                out->shade[y][x] = shades[(bits & FRONT) == FRONT_TINTED][(bits & BACK) == BACK_TINTED];
        }
}

static void draw_object(Solid *out, int object)
{
    static const Vec3 cube[8] = {
        { -.6f, -.6f, -.6f }, { .6f, -.6f, -.6f }, { .6f, .6f, -.6f }, { -.6f, .6f, -.6f },
        { -.6f, -.6f, .6f }, { .6f, -.6f, .6f }, { .6f, .6f, .6f }, { -.6f, .6f, .6f }
    };
    static const Vec3 pyramid[5] = {
        { 0, -1, 0 }, { -.6f, .55f, -.6f }, { .6f, .55f, -.6f }, { .6f, .55f, .6f }, { -.6f, .55f, .6f }
    };
    static const Vec3 diamond[6] = {
        { 0, -1, 0 }, { 0, 1, 0 }, { -.8f, 0, 0 }, { 0, 0, -.8f }, { .8f, 0, 0 }, { 0, 0, .8f }
    };
    static const struct { const Vec3 *corner; const char *faces[9]; } shapes[OBJECTS] = {
        { cube, { "0123", "4567", "0154", "3267", "0374", "1265" } },
        { pyramid, { "012", "023", "034", "041", "1234" } },
        { NULL },
        { diamond, { "023", "034", "045", "052", "123", "134", "145", "152" } },
        { NULL }
    };
    Rotation r = rotation(s.x, s.y, 0);
    int i;

    memset(out->shade, 0, sizeof out->shade);
    if (object == TORUS)
        torus(out, &r);
    else if (object == GLASS)
        glass(out, &r);
    else
        for (i = 0; shapes[object].faces[i]; i++)
            face(out, &r, shapes[object].corner, shapes[object].faces[i]);
}

static void draw(Framebuffer *fb)
{
    static Solid now;

    draw_object(&now, s.since_change < SHRINK ? s.last : s.object);
    multicolor_draw(fb, now.shade, fb_ramps[s.ramp]);
}

const Effect fx_solid = { "solid shapes", init, update, draw };
