/* Character plasma: 40x25 characters, as real C64 plasmas had. Between two colors of the ramp, a
** shape grows in each cell until it fills it. The waves run in circles, diamonds, squares or
** swirls, and the shapes match them. */
#include "effect.h"
#include "field.h"
#include <string.h>

#define COLUMNS (SCREEN_W / 8)
#define ROWS (SCREEN_H / 8)
#define CHANGE_BEATS 16
#define CHANGE_AFTER 10.0f  /* seconds, if there are no beats */
#define CHANGE 1.6f         /* seconds from one pattern to the next */
#define TWINKLES 14
#define TWINKLE_SECONDS 0.16f

enum { CIRCLES, DIAMONDS, SQUARES, SWIRLS, PATTERNS };

static struct {
    float phase[4], rate[4], scale[3];  /* the last phase moves the middles of the waves */
    float energy, bass, colors, since_beat[2], since_change, since_hit;
    int pattern, last, beats;
    int twinkle[TWINKLES];              /* cells that light up on a treble hit */
    unsigned char cycle[FIELD_CYCLE];
    float grows[PATTERNS][8][8];        /* how full a cell is when the shape gets to a pixel */
    unsigned rng;
} s;

/* How far it is in this pattern: the lines of the same distance are its shape. */
static float distance(int pattern, float x, float y)
{
    x = fabsf(x);
    y = fabsf(y);
    return pattern == DIAMONDS ? 0.75f * (x + y) : pattern == SQUARES ? max(x, y)
         : sqrtf(x * x + y * y);
}

static void make_shapes(void)
{
    int k, i, j;

    for (k = 0; k < PATTERNS; k++) {
        float away[64];
        for (i = 0; i < 64; i++) /* the swirls get slanted lines */
            away[i] = k == SWIRLS ? fabsf(i % 8 + i / 8 - 7.0f)
                                  : distance(k, i % 8 - 3.5f, i / 8 - 3.5f);
        for (i = 0; i < 64; i++) {
            float before = 0;
            for (j = 0; j < 64; j++)
                before += away[j] < away[i] - 0.01f ? 1 : away[j] < away[i] + 0.01f ? 0.5f : 0;
            s.grows[k][i / 8][i % 8] = before / 64;
        }
    }
}

static void init(unsigned seed)
{
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    field_cycle(s.cycle, fb_ramps[rng_next(&s.rng) % FB_RAMPS]);
    for (i = 0; i < 4; i++) {
        s.phase[i] = rng_range(&s.rng, 0, TAU);
        s.rate[i] = rng_range(&s.rng, 0.9f, 1.5f) * (rng_next(&s.rng) >> 16 & 1 ? 1 : -1);
    }
    for (i = 0; i < 3; i++)
        s.scale[i] = 1 / rng_range(&s.rng, 17, 25);
    s.pattern = s.last = (int)(rng_next(&s.rng) >> 8) % PATTERNS;
    s.since_change = CHANGE;
    s.since_beat[0] = s.since_beat[1] = s.since_hit = 100;
    make_shapes();
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    for (i = 0; i < 4; i++)
        s.phase[i] = turn(s.phase[i], s.rate[i] * (i < 3 ? 0.6f + 1.2f * s.energy : 0.5f) * dt);
    s.colors = fmodf(s.colors + (0.4f + 0.8f * s.energy) * dt, FIELD_CYCLE);
    s.since_beat[0] += dt;
    s.since_beat[1] += dt;
    s.since_change += dt;
    s.since_hit += dt;
    if (audio->beat) {
        s.since_beat[1] = s.since_beat[0];
        s.since_beat[0] = 0;
        s.beats++;
    }
    if (s.beats >= CHANGE_BEATS || s.since_change > CHANGE_AFTER) {
        s.last = s.pattern;
        s.pattern = (s.pattern + 1 + (int)(rng_next(&s.rng) >> 8) % (PATTERNS - 1)) % PATTERNS;
        s.since_change = 0;
        s.beats = 0;
    }
    if (audio->hit > 0) {
        s.since_hit = 0;
        for (i = 0; i < TWINKLES; i++)
            s.twinkle[i] = (int)(rng_next(&s.rng) >> 8) % (COLUMNS * ROWS);
    }
}

/* The plasma at one place, in steps of the color cycle. */
static float height(int pattern, float x, float y)
{
    float x1 = x - SCREEN_W / 2 - 90 * sinf(s.phase[3]), y1 = y - SCREEN_H / 2 - 50 * cosf(s.phase[3]);
    float x2 = x - SCREEN_W / 2 + 110 * cosf(s.phase[3]), y2 = y - SCREEN_H / 2 + 60 * sinf(s.phase[3]);
    float zoom = 1.12f - 0.25f * s.bass, d1 = distance(pattern, x1, y1), v;
    int i;

    if (pattern == SWIRLS) { /* waves whose places are moved by other waves */
        float u = x * s.scale[0] * 0.6f * zoom + 1.5f * sinf(y * s.scale[1] * 0.8f + s.phase[0]);
        float w = y * s.scale[1] * 0.8f * zoom + 1.5f * sinf(x * s.scale[2] * 0.6f + s.phase[1]);
        v = 2.3f * sinf(u + s.phase[2]) + 2.3f * sinf(w + 0.7f * u);
    } else {
        v = 2.4f * sinf(d1 * s.scale[0] * zoom - s.phase[0])
          + 2.2f * sinf(distance(pattern, x2, y2) * s.scale[1] * zoom - s.phase[1]);
    }
    for (i = 0; i < 2; i++) { /* each beat sends out a ripple */
        float t = s.since_beat[i], from = (d1 - 330 * t) / 26;
        if (t < 1)
            v += 2.2f * (1 - t) * expf(-from * from);
    }
    return v + 6;
}

static void draw(Framebuffer *fb)
{
    float part = min(1, s.since_change / CHANGE), grows[8][8];
    int row, column, x, y, i;

    part = part * part * (3 - 2 * part);
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            grows[y][x] = s.grows[s.last][y][x]
                        + (s.grows[s.pattern][y][x] - s.grows[s.last][y][x]) * part;
    fb_set_colors(fb, s.cycle[1], C64_BLACK);
    for (row = 0; row < ROWS; row++)
        for (column = 0; column < COLUMNS; column++) {
            float at_x = column * 8 + 4.0f, at_y = row * 8 + 4.0f, v, full;
            unsigned char under, shape;
            int step;
            v = height(s.pattern, at_x, at_y);
            if (part < 1)
                v = height(s.last, at_x, at_y) * (1 - part) + v * part;
            v = max(0, v + s.colors);
            for (i = 0; i < TWINKLES && s.since_hit < TWINKLE_SECONDS; i++)
                if (s.twinkle[i] == row * COLUMNS + column) {
                    v += 3;
                    break;
                }
            step = (int)v;
            full = v - step;
            under = s.cycle[step % FIELD_CYCLE];
            shape = s.cycle[(step + 1) % FIELD_CYCLE];
            for (y = 0; y < 8; y++) {
                unsigned char *out = &fb->px[SCREEN_Y + row * 8 + y][SCREEN_X + column * 8];
                for (x = 0; x < 8; x++)
                    out[x] = full > grows[y][x] ? shape : under;
            }
        }
}

const Effect fx_chars = { "character plasma", init, update, draw };
