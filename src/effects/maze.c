/* A ground covered with a maze that scrolls away from us. Each cell has a diagonal line one way or
** the other, like the old one-line program with random slashes. Such lines always form two mazes
** that are woven into each other and never touch, so each gets its own color. On some beats a ring
** spreads over the ground and turns every line by a quarter. */
#include "effect.h"
#include "maze.h"
#include "space.h"
#include <string.h>

#define W (SCREEN_W / 2)        /* double-wide pixels, as in multicolor mode */
#define HORIZON 46              /* screen line */
#define DEEP (SCREEN_H - HORIZON)
#define NEAR_W 31.0f            /* pixels: a cell at the lower edge of the screen */
#define DEPTH 440.0f            /* a line's distance in cells is this by its height */
#define GONE 4.5f               /* pixels: narrower cells are too far away to see */
#define CLEAR 13.0f             /* from this width on, lines are solid */
#define RINGS 5
#define RING_SECONDS 3.0f
#define RING_W 1.1f             /* cells */
#define RING_GAP 0.85f          /* seconds from one to the next, at least */
#define NO_BEAT 3.0f
#define FLASH_SECONDS 0.16f
#define STARS 44

typedef struct { float across, away, age; int on; } Ring; /* away counts like the rows */

static struct {
    unsigned char way[MAZE_ROWS][MAZE_COLUMNS]; /* which diagonal, a ring buffer of rows */
    int first;                  /* the nearest row there is */
    float scroll, push;         /* cells; push: still to go because of a beat */
    float energy, bass, since_hit, flash, since_ring;
    int beats;
    unsigned hits;
    Ring ring[RINGS];
    int colors, star[STARS];
    unsigned rng;
} s;

#define PAIRS 6
#define SHADES 3
static const unsigned char pairs[PAIRS][2][SHADES] = { /* from far to near */
    { { C64_BLUE, C64_LIGHT_BLUE, C64_CYAN }, { C64_BLUE, C64_PURPLE, C64_LIGHT_RED } },
    { { C64_BROWN, C64_ORANGE, C64_YELLOW }, { C64_RED, C64_RED, C64_LIGHT_RED } },
    { { C64_DARK_GREY, C64_GREEN, C64_LIGHT_GREEN }, { C64_BLUE, C64_BLUE, C64_LIGHT_BLUE } },
    { { C64_BLUE, C64_LIGHT_BLUE, C64_CYAN }, { C64_BROWN, C64_ORANGE, C64_YELLOW } },
    { { C64_DARK_GREY, C64_GREEN, C64_LIGHT_GREEN }, { C64_BLUE, C64_PURPLE, C64_LIGHT_RED } },
    { { C64_DARK_GREY, C64_GREY, C64_LIGHT_GREY }, { C64_RED, C64_RED, C64_LIGHT_RED } }
};

int maze_rings(void)
{
    int i, n = 0;
    for (i = 0; i < RINGS; i++)
        n += s.ring[i].on;
    return n;
}

static void add_row(void)
{
    int i;
    s.first--;
    for (i = 0; i < MAZE_COLUMNS; i++)
        s.way[s.first & (MAZE_ROWS - 1)][i] = rng_next(&s.rng) >> 16 & 1;
}

/* Whatever comes into the picture at its lower edge must exist. */
static void add_rows(void)
{
    while ((int)floorf(DEPTH / DEEP - s.scroll) - 1 < s.first)
        add_row();
}

/* A ring starts in the middle part of the ground. */
static void start_ring(void)
{
    int i;

    if (s.since_ring < RING_GAP)
        return;
    for (i = 0; i < RINGS; i++)
        if (!s.ring[i].on) {
            s.ring[i].on = 1;
            s.ring[i].age = 0;
            s.ring[i].across = rng_range(&s.rng, -3.5f, 3.5f);
            s.ring[i].away = rng_range(&s.rng, 4.2f, 7) - s.scroll;
            s.since_ring = 0;
            return;
        }
}

/* It gets faster: what is far away seems slow. */
static float radius(const Ring *r)
{
    return (4 + 6 * r->age) * r->age;
}

/* How far a ring has turned the line in a cell, 0..1. */
static float turned(const Ring *r, int row, int column)
{
    float dx = column + 0.5f - MAZE_COLUMNS / 2 - r->across, dy = row + 0.5f - r->away;
    return max(0, min((radius(r) - sqrtf(dx * dx + dy * dy)) / RING_W, 1));
}

static void init(unsigned seed)
{
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.colors = (int)(rng_next(&s.rng) >> 8) % PAIRS;
    s.since_hit = s.since_ring = 10;
    s.energy = 0.4f;
    s.first = MAZE_ROWS;
    for (i = 0; i < MAZE_ROWS; i++)
        add_row();
    add_rows();
    for (i = 0; i < STARS; i++)
        s.star[i] = (int)(rng_next(&s.rng) >> 8) % (SCREEN_W * (HORIZON + 8));
}

static void update(float dt, const Audio *audio)
{
    float energy = s.energy, step = s.push * approach(dt, 0.13f);
    int i, x, y;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.1f);
    s.push -= step;
    s.scroll += step + (0.6f + 0.7f * (energy + s.energy)) * dt;
    s.since_hit += dt;
    s.since_ring += dt;
    for (i = 0; i < RINGS; i++) {
        s.ring[i].age += dt;
        if (!s.ring[i].on || s.ring[i].age < RING_SECONDS)
            continue;
        for (y = 0; y < MAZE_ROWS; y++) /* it is far away: all lines stay as it has left them */
            for (x = 0; x < MAZE_COLUMNS; x++)
                s.way[y][x] ^= 1;
        s.ring[i].on = 0;
    }
    add_rows();
    if (s.scroll >= 2 * MAZE_ROWS) { /* counts from here again, or it would get imprecise */
        s.scroll -= 2 * MAZE_ROWS;
        s.first += 2 * MAZE_ROWS;
        for (i = 0; i < RINGS; i++)
            s.ring[i].away += 2 * MAZE_ROWS;
    }
    if (audio->beat) {
        int every = s.energy > 0.65f ? 2 : s.energy > 0.3f ? 4 : 8;
        s.push = 0.12f + 0.3f * s.bass;
        if (s.beats++ % every == 0)
            start_ring();
    } else if (s.since_ring > NO_BEAT + (s.energy > 0.3f ? 0 : NO_BEAT)) {
        start_ring();
    }
    if (audio->hit > 0) {
        s.flash = 0.5f + 0.5f * audio->hit;
        s.since_hit = 0;
        s.hits++;
    }
}

typedef struct {
    float across, along;        /* the line's normal: how a step to the right and one away count */
    unsigned char maze, hot, turns;
} Line;

/* The line of a cell as it is now. */
static Line find_line(int row, int column)
{
    int way = s.way[row & (MAZE_ROWS - 1)][column], i;
    float angle = (way ? 0.125f : -0.125f) * TAU;
    unsigned h = (unsigned)(row * 57 + column * 131) * 2654435761u + s.hits * 2246822519u;
    Line l;

    l.hot = l.turns = 0;
    for (i = 0; i < RINGS; i++)
        if (s.ring[i].on) {
            float t = turned(&s.ring[i], row, column);
            angle += t * t * (3 - 2 * t) * TAU / 4;
            way ^= t >= 0.5f;
            l.turns |= t > 0 && t < 1;
            if (t > 0 && t < 1)
                l.hot = t > 0.2f && t < 0.9f ? 2 : max(l.hot, 1);
        }
    if (s.since_hit < FLASH_SECONDS * s.flash && (h ^ h >> 15) % 100 < 7)
        l.hot = 2;
    l.across = sinf(angle);
    l.along = cosf(angle);
    l.maze = (unsigned char)((row + column + way) & 1);
    return l;
}

int maze_lines(unsigned char out[MAZE_ROWS][MAZE_COLUMNS])
{
    int x, y, i;

    for (y = 0; y < MAZE_ROWS; y++)
        for (x = 0; x < MAZE_COLUMNS; x++) {
            int way = s.way[(s.first + y) & (MAZE_ROWS - 1)][x], turning = 0;
            for (i = 0; i < RINGS; i++)
                if (s.ring[i].on) {
                    float t = turned(&s.ring[i], s.first + y, x);
                    way ^= t >= 0.5f;
                    turning |= t > 0 && t < 1;
                }
            out[y][x] = (unsigned char)(way | turning << 1 | find_line(s.first + y, x).maze << 2);
        }
    return s.first;
}

/* The lines have round ends that reach a little into the next cells, or there would be gaps where
** they meet. Returns the line that ends here, if there is one. */
static const Line *corner(Line all[MAZE_ROWS][MAZE_COLUMNS], int row, int column, float across,
                          float down, float thick)
{
    int right = across > 0, away = down > 0, i;
    float dx = 0.5f - fabsf(across), dy = 0.5f - fabsf(down);

    if (dx * dx + dy * dy > thick * thick)
        return NULL;
    for (i = 0; i < 4; i++) { /* the four cells around the corner */
        int r = row + away - (i >> 1), c = column + right - (i & 1);
        const Line *l = &all[r & (MAZE_ROWS - 1)][c];
        if (r >= s.first && r < s.first + MAZE_ROWS && !l->turns
            && l->maze == ((row + away + column + right + 1) & 1))
            return l;
    }
    return NULL;
}

static void draw(Framebuffer *fb)
{
    static const unsigned char bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    static unsigned char ground[SCREEN_H][W];
    static Line all[MAZE_ROWS][MAZE_COLUMNS];
    int x, y, i;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    fb_clear(fb);
    for (i = 0; i < STARS; i++)
        fb_rect(fb, s.star[i] % SCREEN_W, s.star[i] / SCREEN_W, 1, 1,
                i % 4 == 0 ? C64_LIGHT_GREY : i % 4 == 1 ? C64_GREY : C64_DARK_GREY);
    memset(ground, 0, sizeof ground);
    for (y = 0; y < MAZE_ROWS; y++) {
        /* As far as a line of the screen reaches at this distance, and one more on each side. */
        float width = NEAR_W * DEPTH / DEEP / max(1, s.first + y + s.scroll);
        int half = min(MAZE_COLUMNS / 2, (int)(SCREEN_W / 2 / max(width, 1)) + 5);
        for (i = MAZE_COLUMNS / 2 - half; width > GONE * 0.8f && i < MAZE_COLUMNS / 2 + half; i++)
            all[(s.first + y) & (MAZE_ROWS - 1)][i] = find_line(s.first + y, i);
    }
    for (y = SCREEN_H - 1; y > HORIZON; y--) {
        float below = y - HORIZON + 0.5f, width = NEAR_W * below / DEEP;
        float away = DEPTH / below, at = away - s.scroll;
        int row = (int)floorf(at);
        float down = at - row - 0.5f, near_by = (width - GONE) / (NEAR_W - GONE);
        /* The size of a pixel, in cells, and how thick the lines are. */
        float wide = 2 / width, high = away / below, thick = 0.095f + 0.055f * s.bass;
        float seen = min(1, (width - GONE) / (CLEAR - GONE));
        if (width < GONE || row >= s.first + MAZE_ROWS)
            break;
        for (x = 0; x < W; x++) {
            float across = (2 * x + 1 - SCREEN_W / 2) / width + MAZE_COLUMNS / 2, off, blur, cover;
            float order = (bayer[y & 3][x & 3] + 0.5f) / 16;
            int column = (int)across, shade;
            const Line *l = &all[row & (MAZE_ROWS - 1)][column];
            across -= column + 0.5f;
            off = fabsf(across * l->across - down * l->along);
            blur = fabsf(l->across) * wide + fabsf(l->along) * high;
            cover = (thick + (l->hot == 2 ? 0.03f : 0) - off) / blur + 0.5f;
            if (cover * seen < (seen < 1 ? 0.25f + 0.5f * order : 0.5f)) {
                l = seen < 1 ? NULL : corner(all, row, column, across, down, thick);
                if (!l)
                    continue;
            }
            shade = (int)(sqrtf(near_by) * SHADES + (order - 0.5f) * 0.9f);
            shade = max(0, min(shade, SHADES - 1));
            if (l->hot == 1)
                shade = SHADES - 1;
            ground[y][x] = (unsigned char)(1 + (l->hot == 2 ? C64_WHITE
                                                            : pairs[s.colors][l->maze][shade]));
        }
    }
    multicolor_draw_colors(fb, ground);
}

const Effect fx_maze = { "maze ground", init, update, draw };
