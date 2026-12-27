/* Disco ball, floating freely: mirrors in rows, each with one brightness, and the spots of light that it throws on
** the background. The spots are sprites, so they can have any color anywhere, but no raster
** line may need more than eight. */
#include "effect.h"
#include "disco.h"
#include "space.h"
#include "sprite.h"
#include <string.h>

#define W (SCREEN_W / 2)    /* double-wide pixels, as in multicolor mode */
#define ROWS 9
#define MOST 22             /* mirrors in the widest row */
#define BIGGEST_SPOT 44.0f  /* pixels, a sprite of double width */
#define WALL 95.0f          /* pixels from the ball to the wall behind it */

enum { NONE, GAP, SHADE, GREY, LIGHT, BRIGHT }; /* what a mirror can look like */

static const unsigned char ramps[3][FB_RAMP_LEN] = {
    { 0, C64_BLACK, C64_DARK_GREY, C64_GREY, C64_LIGHT_GREY, C64_WHITE, C64_WHITE },
    { 0, C64_BLACK, C64_BROWN, C64_ORANGE, C64_YELLOW, C64_WHITE, C64_WHITE },
    { 0, C64_BLACK, C64_BLUE, C64_LIGHT_BLUE, C64_CYAN, C64_WHITE, C64_WHITE }
};
static const unsigned char lights[5] = {
    C64_WHITE, C64_YELLOW, C64_CYAN, C64_LIGHT_RED, C64_LIGHT_GREEN
};

/* The ball in each place: its screen line, its radius, and how far it floats to each side. */
static const struct { float y, radius, reach; } where[DISCO_PLACES] = {
    { 74, 36, 48 }, { 54, 34, 44 }, { 56, 36, 20 }, { 44, 27, 60 }, { 25, 18, 14 }
};
#define RISE 7.0f           /* lines that it floats up and down */

static struct {
    float turn, energy, since_beat, shine;
    float across, rise, rock;   /* phases of its floating */
    int ramp, color;
    unsigned which, pattern;
} s;
static int place;

void disco_set_place(int p)
{
    place = p;
}

static void init(unsigned seed)
{
    rng_next(&seed);
    s.ramp = (rng_next(&seed) >> 16) % 3;
    s.turn = rng_range(&seed, 0, TAU);
    s.across = rng_range(&seed, 0, TAU);
    s.rise = rng_range(&seed, 0, TAU);
    s.rock = rng_range(&seed, 0, TAU);
    s.pattern = rng_next(&seed);
    s.color = (rng_next(&seed) >> 16) % 5;
    s.energy = s.shine = 0;
    s.since_beat = 10;
    s.which = 0;
}

static void update(float dt, const Audio *audio)
{
    float energy = s.energy;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.turn = turn(s.turn, (0.35f + 0.2f * (energy + s.energy)) * dt);
    s.across = turn(s.across, 0.37f * dt);
    s.rise = turn(s.rise, 0.83f * dt);
    s.rock = turn(s.rock, 0.59f * dt);
    s.since_beat += dt;
    s.shine -= dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.color = (s.color + 1) % 5;
    }
    if (audio->hit > 0) {
        s.shine = 0.1f + 0.1f * audio->hit;
        s.which++;
    }
}

static unsigned mirror_hash(int row, int column)
{
    unsigned h = (row * 31 + column + 1) * 2654435761u ^ s.pattern;
    h ^= h >> 15;
    return h * 2246822519u >> 8;
}

/* What a mirror shows of the room: a few lamps, and it is lighter above. */
static int mirror_shade(int row, int column, int columns)
{
    static const Vec3 lamps[4] = {
        { -0.62f, -0.55f, -0.56f }, { 0.75f, -0.35f, -0.56f }, { 0.1f, 0.6f, -0.79f },
        { -0.15f, -0.95f, 0.27f }
    };
    unsigned h = mirror_hash(row, column);
    /* None of them is glued on quite straight. */
    float up = ((row + 0.5f) / ROWS - 0.5f) * TAU / 2 + ((h & 63) / 63.0f - 0.5f) * 0.22f;
    float around = (column + 0.5f) * TAU / columns - s.turn + ((h >> 6 & 63) / 63.0f - 0.5f) * 0.3f;
    float x = cosf(up) * sinf(around), y = sinf(up), z = -cosf(up) * cosf(around); /* outward */
    float best = 0, light;
    int i;

    for (i = 0; i < 4; i++) { /* the view, reflected, against each lamp */
        float at = -2 * z * (x * lamps[i].x + y * lamps[i].y + z * lamps[i].z) + lamps[i].z;
        best = max(best, at);
    }
    light = 1.5f - 0.8f * y - 0.5f * x + (h >> 12 & 63) / 63.0f * 1.2f;
    light += best > 0.9f ? 3 : best > 0.6f ? 1 : 0;
    if (s.shine > 0 && (h >> 4) % 9 == s.which % 9)
        light = 5;
    return max(SHADE, min(BRIGHT, (int)(light + 0.5f)));
}

void disco_middle(float *x, float *y)
{
    float t = s.since_beat;
    *x = SCREEN_W / 2 + where[place].reach * sinf(s.across);
    /* A beat makes it bounce. */
    *y = where[place].y + RISE * sinf(s.rise) + 7 * expf(-t / 0.22f) * sinf(min(t, 3) * 12);
}

static void draw_ball(Framebuffer *fb, float across, float middle, float radius)
{
    float lean = 0.22f * sinf(s.rock), lean_x = cosf(lean), lean_y = sinf(lean);
    static unsigned char shade[SCREEN_H][W];
    unsigned char mirrors[ROWS][MOST];
    int row, k, x, y, columns[ROWS];

    memset(shade, 0, sizeof shade);
    for (row = 0; row < ROWS; row++) {
        columns[row] = max(5, (int)(MOST * cosf(((row + 0.5f) / ROWS - 0.5f) * TAU / 2) + 0.5f));
        for (k = 0; k < columns[row]; k++)
            mirrors[row][k] = (unsigned char)mirror_shade(row, k, columns[row]);
    }
    for (y = max(0, (int)(middle - radius)); y <= middle + radius && y < SCREEN_H; y++)
        for (x = max(0, (int)((across - radius) / 2)); x < min(W, (across + radius) / 2 + 1); x++) {
            float right = (2 * x + 1 - across) / radius, below = (y + 0.5f - middle) / radius;
            float dx = right * lean_x + below * lean_y, dy = below * lean_x - right * lean_y;
            float out = dx * dx + dy * dy, down, around, gap;
            if (out > 1)
                continue;
            down = (asinf(dy) / (TAU / 2) + 0.5f) * ROWS;
            row = max(0, min(ROWS - 1, (int)down));
            around = (atan2f(dx, sqrtf(1 - out)) + s.turn + TAU) * columns[row] / TAU;
            k = (int)around;
            gap = 1.3f / radius * columns[row] / TAU; /* one pixel */
            shade[y][x] = down - row < 0.17f || around - k < 2 * gap || out > 0.95f
                        ? GAP : mirrors[row][k % columns[row]];
        }
    multicolor_draw(fb, shade, ramps[s.ramp]);
}

/* A spot is solid in the middle, and at its rim every other pixel lets the background through. */
static void draw_spot(Framebuffer *fb, const Spot *spot, int color)
{
    Sprite sprite;
    unsigned char colors[3];
    float w = min(BIGGEST_SPOT, spot->w), h = min(SPRITE_H_PX, spot->h);
    int wide = w > SPRITE_W ? 2 : 1, x, y;
    int left = (int)floorf(spot->x - SPRITE_W * wide / 2 + 0.5f);
    int top = (int)floorf(spot->y - SPRITE_H_PX / 2.0f + 0.5f);
    int from = SPRITE_H_PX, to = -1;

    sprite.multicolor = 0;
    for (y = 0; y < SPRITE_H_PX; y++) {
        for (x = 0; x < SPRITE_W; x++) {
            float dx = (left + (x + 0.5f) * wide - spot->x) * 2 / w;
            float dy = (top + y + 0.5f - spot->y) * 2 / h, out = dx * dx + dy * dy;
            int on = out < 0.45f || (out < 1 && (left + x + top + y) % 2 == 0);
            sprite.rows[y][x] = on ? '1' : '.';
            if (on)
                from = min(from, y), to = y;
        }
        sprite.rows[y][SPRITE_W] = 0;
    }
    if (to < 0 || left > SCREEN_W || left + SPRITE_W * wide < 0 || top + from >= SCREEN_H
        || top + to < 0)
        return;
    colors[0] = colors[1] = colors[2] = (unsigned char)color;
    sprite_draw(fb, &sprite, left, top, colors, wide == 2 ? SPRITE_DOUBLE_W : 0);
}

/* The spots go around the ball in rings: how far out, and how many. More than these would need
** more than eight sprites on some raster lines. */
static const struct { float at; int count; } rings[DISCO_PLACES][5] = {
    { { -0.58f, 8 }, { -0.19f, 7 }, { 0.19f, 8 }, { 0.52f, 8 }, { 0.8f, 8 } },
    { { 0.45f, 4 }, { 0.95f, 8 } },
    { { 1.5f, 3 }, { 2.2f, 5 }, { 3.0f, 6 }, { 4.0f, 6 } },
    { { -0.08f, 8 }, { 0.19f, 7 }, { 0.52f, 8 }, { 0.8f, 8 } }, /* none in the sky */
    { { 0.45f, 4 }, { 0.95f, 8 } }
};

/* across, rise: how far the ball is from its usual place. Its light moves with it, but the funnel
** is round, so there it stays around the hole. */
static int find_spot(int ring, float angle, float swell, float across, float rise, Spot *out)
{
    float at = rings[place][ring].at, c = cosf(angle);

    if (place == DISCO_FUNNEL)
        return wormhole_spot(at, angle, 0.2f * swell, out);
    if (place == DISCO_FLOOR || place == DISCO_PARTY)
        return floor_spot(4.6f * at * sinf(angle) + across / 26, 1.1f * expf(at * c), 0.95f * swell, out);
    if (c < 0.42f) /* it goes to the walls that we cannot see */
        return 0;
    out->x = SCREEN_W / 2 + across + WALL * sinf(angle) / c;
    out->y = 88 + rise + WALL * tanf(at) / c;
    out->w = 17 * swell / c;
    out->h = 14 * swell / sqrtf(c);
    return 1;
}

static void draw(Framebuffer *fb)
{
    float t = s.since_beat, swell = 1 + 0.35f * expf(-t / 0.15f);
    float radius = where[place].radius, across, middle;
    int ring, k;

    disco_middle(&across, &middle);
    for (ring = 0; ring < 5; ring++)
        for (k = 0; k < rings[place][ring].count; k++) {
            unsigned h = mirror_hash(ring + 20, k);
            float uneven = ((h & 63) / 63.0f - 0.5f) * 0.5f;
            float angle = turn(s.turn + ring * 0.9f, (k + uneven) * TAU / rings[place][ring].count);
            Spot spot;
            if (find_spot(ring, angle, swell, across - SCREEN_W / 2, RISE * sinf(s.rise), &spot)
                && hypotf(spot.x - across, spot.y - middle) > radius - 4)
                draw_spot(fb, &spot, lights[(k + ring * 2 + s.color) % 5]);
        }
    draw_ball(fb, across, middle, radius);
    if (s.shine > 0) { /* one mirror glints */
        static const unsigned char white[3] = { C64_WHITE, C64_WHITE, C64_WHITE };
        static const signed char at[5][2] = { { -5, -6 }, { 4, -7 }, { -7, 1 }, { 6, -2 }, { 0, -4 } };
        const signed char *a = at[s.which % 5];
        sprite_draw(fb, s.shine > 0.07f ? &sprite_star_big : &sprite_star_medium,
                    (int)(across + a[0] * radius / 10) - 12,
                    (int)(middle + a[1] * radius / 10) - 10, white, 0);
    }
}

const Effect fx_disco = { "disco ball", init, update, draw };
