/* Rubber blinds: a solid, dithered object is cut into slats that hang from each other on
** rubber strings. The strings are not drawn. On a C64, choosing the picture line for each
** raster line is called FPP (flexible pixel position). */
#include "blinds.h"
#include "effect.h"
#include "space.h"
#include <string.h>

#define PARTS 15            /* of the rubber, which has a weight each */
#define PART_H (H / PARTS)  /* lines: one row of 8x8 cells */
#define W 72                /* double-wide pixels, as in multicolor mode */
#define H BLINDS_HEIGHT
#define CELL_W 4            /* an 8x8 cell, in such pixels */
#define LEFT ((SCREEN_W - W * 2) / 2)
#define MIDDLE 97           /* screen line of the middle */
#define SIZE 222            /* objects have radius 1 and are 4 away */
#define MARGIN 3            /* lines that stay free above and below */
#define ROOM (SCREEN_H - 2 * MARGIN - H) /* for all gaps together */

/* The rubber, per unit of mass. */
#define STEP 0.002f         /* seconds */
#define STIFF 1500.0f
#define LONG 16.0f          /* lines: twice as stiff from here on, as rubber is */
#define TOUCH 4.0f          /* so much stiffer when two parts press on each other */
#define WEIGHT 420.0f       /* of a part, at full bass */
#define RAIL 6              /* the lowest one pulls like so many */
#define PULL 700.0f         /* holds the object together when it is quiet */
#define FRICTION 6.0f       /* between neighbors */
#define CLACK 80.0f         /* the same when they hit each other */
#define AIR 1.5f
#define KICK 700.0f         /* lines per second */

#define CHANGE_BEATS 8
#define CHANGE_AFTER 7.0f   /* seconds, if there are no beats */
#define TURN_OVER 0.025f    /* seconds from one part to the next, as fast as the wave */

enum { CUBE, PYRAMID, TORUS, DIAMOND, OBJECTS };

/* Thickness of the slats from top to bottom, H lines in all. The last one repeats. */
#define CUTS 7
static const unsigned char cuts[CUTS][16] = {
    { 8 },
    { 4 },
    { 12 },
    { 2, 2, 3, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 12, 13, 13 },
    { 13, 13, 12, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 3, 2, 2 },
    { 2, 3, 4, 6, 8, 10, 13, 14, 14, 13, 10, 8, 6, 4, 3, 2 },
    { 14, 13, 10, 8, 6, 4, 3, 2, 2, 3, 4, 6, 8, 10, 13, 14 }
};

static struct {
    float at[PARTS], speed[PARTS]; /* lines below its place in the whole object */
    float follow;                  /* keeps the middle in the middle */
    float rest;                    /* time not simulated yet */
    float bass, x, y, rate_x, rate_y;
    float since_change;
    int object, last, cut, last_cut, beats, ramp;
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
    s.cut = s.last_cut = (int)(rng_next(&seed) >> 8) % CUTS;
    s.since_change = 10;
    s.rng = seed;
}

/* ---- the rubber strings ---- */

/* The force of the rubber above part i, positive if it pulls the part up. */
static float string_force(int i)
{
    float gap = s.at[i] - (i ? s.at[i - 1] : 0);
    float closing = s.speed[i] - (i ? s.speed[i - 1] : 0);

    return gap * STIFF * (gap < 0 ? TOUCH : 1 + gap * gap / (LONG * LONG)) + closing * (gap < 0 ? CLACK : FRICTION)
         + (gap > 0 ? min(1, gap) * PULL : 0);
}

static void simulate(void)
{
    float force[PARTS + 1];
    int i;

    for (i = 0; i < PARTS; i++)
        force[i] = string_force(i);
    force[PARTS] = WEIGHT * s.bass * RAIL;
    for (i = 0; i < PARTS; i++) {
        s.speed[i] += (WEIGHT * s.bass + force[i + 1] - force[i] - AIR * s.speed[i]) * STEP;
        s.at[i] += s.speed[i] * STEP;
    }
    s.follow += ((s.at[0] + s.at[PARTS - 1]) / 2 - s.follow) * STEP / 0.35f;
}

/* The first line that belongs to the new object: it comes in from below. */
static int new_from(void)
{
    int parts = (int)(s.since_change / TURN_OVER) + 1;
    return parts >= PARTS ? 0 : (PARTS - parts) * PART_H;
}

/* How far the rubber is stretched at a line of the object. */
static float stretched(const float at[PARTS], float line)
{
    float part = (line - PART_H / 2) / PART_H;
    int i = max(0, min(PARTS - 2, (int)floorf(part)));
    return at[i] + (at[i + 1] - at[i]) * (part - i);
}

/* Marks the lines where a slat begins. */
static void mark(char begins[H], int cut, int from, int to)
{
    int line = 0, i = 0;
    while (line < to) {
        if (line >= from)
            begins[line] = 1;
        line += cuts[cut][i];
        i += i < 15 && cuts[cut][i + 1];
    }
}

void blinds_lines(int out[H])
{
    char begins[H] = {0};
    float at[PARTS], gap[H] = {0}, before = 0, sum = 0, fit, first;
    int i, k, limit = new_from();

    mark(begins, s.last_cut, 0, limit);
    mark(begins, s.cut, limit, H);
    begins[0] = begins[limit] = 1;

    at[0] = 0;
    for (i = 1; i < PARTS; i++)
        at[i] = at[i - 1] + max(0, s.at[i] - s.at[i - 1]);
    for (i = 0; i < H; i = k) { /* each slat moves as the rubber behind its middle */
        float here;
        for (k = i + 1; k < H && !begins[k]; k++)
            ;
        here = stretched(at, (i + k) * 0.5f);
        gap[i] = i ? max(0, here - before) : 0;
        before = here;
        sum += gap[i];
    }
    /* The wider, the harder to stretch further, so that everything stays on the screen. */
    fit = sum > 0 ? ROOM * (1 - expf(-sum / ROOM)) / sum : 0;
    sum *= fit;
    first = MIDDLE - (H + sum) / 2 + ((s.at[0] + s.at[PARTS - 1]) / 2 - s.follow);
    first = max(MARGIN, min(first, SCREEN_H - MARGIN - H - sum));
    for (i = 0; i < H; i++) {
        first += gap[i] * fit;
        out[i] = (int)floorf(first + 0.5f) + i;
    }
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.x = turn(s.x, s.rate_x * dt);
    s.y = turn(s.y, s.rate_y * dt);
    s.since_change += dt;
    for (s.rest += dt; s.rest >= STEP; s.rest -= STEP) {
        s.bass += (audio->bass - s.bass) * STEP / 0.1f;
        simulate();
    }
    if (audio->beat) {
        s.beats++;
        /* Only the lowest parts are pulled down. The rubber passes it on to the others. */
        for (i = 1; i <= 3; i++)
            s.speed[PARTS - i] = max(s.speed[PARTS - i], KICK * (0.4f + 0.6f * s.bass));
    }
    if (s.beats >= CHANGE_BEATS || s.since_change > CHANGE_AFTER) {
        s.last = s.object;
        s.last_cut = s.cut;
        s.cut = (s.cut + 1 + (int)(rng_next(&s.rng) >> 8) % (CUTS - 1)) % CUTS;
        s.object = (s.object + 1 + (int)(rng_next(&s.rng) >> 8) % (OBJECTS - 1)) % OBJECTS;
        s.since_change = 0;
        s.beats = 0;
    }
}

/* ---- solid objects ---- */

typedef struct { float x, y, z, light; } Corner;

typedef struct {
    unsigned char shade[H][W]; /* step of the color ramp, 0: nothing */
    float depth[H][W];
} Solid;

static float light_on(Vec3 normal)
{
    float toward = -0.45f * normal.x - 0.65f * normal.y - 0.61f * normal.z;
    return 0.1f + 0.9f * max(0, toward);
}

static Corner project(Vec3 v, float light)
{
    Corner c;
    c.x = W / 2 + v.x * SIZE / (4 + v.z) / 2;
    c.y = H / 2 + v.y * SIZE / (4 + v.z);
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

static void solid(Solid *out, int object)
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
        { diamond, { "023", "034", "045", "052", "123", "134", "145", "152" } }
    };
    Rotation r = rotation(s.x, s.y, 0);
    int i;

    memset(out->shade, 0, sizeof out->shade);
    if (object == TORUS)
        torus(out, &r);
    else
        for (i = 0; shapes[object].faces[i]; i++)
            face(out, &r, shapes[object].corner, shapes[object].faces[i]);
}

/* An 8x8 cell has only three colors besides the background: rare ones give way to the
** closest of the others. */
static void limit_colors(unsigned char shade[PART_H][W])
{
    int cell, x, y, k;

    for (cell = 0; cell < W; cell += CELL_W) {
        int count[FB_RAMP_LEN] = {0}, colors = 0;
        for (y = 0; y < PART_H; y++)
            for (x = cell; x < cell + CELL_W; x++)
                count[shade[y][x]]++;
        for (k = 1; k < FB_RAMP_LEN; k++)
            colors += count[k] > 0;
        for (; colors > 3; colors--) {
            int rare = 0, to;
            for (k = 1; k < FB_RAMP_LEN; k++)
                if (count[k] && (!rare || count[k] < count[rare]))
                    rare = k;
            for (k = 1, to = 0; k < FB_RAMP_LEN; k++)
                if (k != rare && count[k] && (!to || abs(k - rare) < abs(to - rare)))
                    to = k;
            for (y = 0; y < PART_H; y++)
                for (x = cell; x < cell + CELL_W; x++)
                    if (shade[y][x] == rare)
                        shade[y][x] = (unsigned char)to;
            count[to] += count[rare];
            count[rare] = 0;
        }
    }
}

static void draw(Framebuffer *fb)
{
    static Solid now, old;
    int at[H], x, y, limit = new_from();

    solid(&now, s.object);
    if (limit > 0)
        solid(&old, s.last);
    blinds_lines(at);
    for (y = 0; y < H; y++) {
        Solid *from = y < limit ? &old : &now;
        const unsigned char *line = from->shade[y];
        if (y % PART_H == 0)
            limit_colors(&from->shade[y]);
        for (x = 0; x < W; x++)
            if (line[x])
                fb_rect(fb, LEFT + x * 2, at[y], 2, 1, fb_ramps[s.ramp][line[x]]);
    }
}

const Effect fx_blinds = { "rubber blinds", init, update, draw };
