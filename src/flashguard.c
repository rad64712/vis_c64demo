#include "flashguard.h"
#include <math.h>
#include <string.h>

/* As in the web accessibility guidelines (WCAG 2.3.1), a flash is a pair of opposite
** changes in brightness by at least a tenth of the full range, where the darker side
** is below 0.8, in a quarter of the view. Three flashes a second are therefore six
** changes. The effects stay below that by themselves; this is the safety net. */
#define CELL 8
#define COLUMNS (FB_W / CELL)
#define ROWS (FB_H / CELL)
#define CHANGE 0.1f
#define LARGE (COLUMNS * ROWS / 4)
#define TOGETHER 0.07 /* seconds: changes this close count as one */
#define LIMIT 6

typedef struct {
    float low, high; /* brightness since the last change */
    signed char direction;
    double when;     /* of the last change */
    int counted;     /* already part of a large change */
} Cell;

typedef struct {
    Cell cell[ROWS][COLUMNS];
    double changes[LIMIT]; /* the last large ones, oldest first */
    int started;
} State;

static State state;
static int off;

void flashguard_reset(void)
{
    memset(&state, 0, sizeof state);
}

void flashguard_enable(int on)
{
    if (off == !on)
        return;
    off = !on;
    flashguard_reset(); /* what was shown without it does not count */
}

/* Relative luminance, 0..1. */
static const float *brightness_table(void)
{
    static float table[16];
    int i, k;

    if (table[C64_WHITE] == 0)
        for (i = 0; i < 16; i++) {
            static const float weight[3] = { 0.0722f, 0.7152f, 0.2126f }; /* b, g, r */
            for (k = 0; k < 3; k++) {
                float v = (fb_palette[i] >> 8 * k & 255) / 255.0f;
                v = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
                table[i] += weight[k] * v;
            }
        }
    return table;
}

/* Every second pixel of every second line is enough. */
static float cell_brightness(const Framebuffer *fb, int row, int column, const float *table)
{
    float sum = 0;
    int x, y;

    for (y = 0; y < CELL; y += 2)
        for (x = 0; x < CELL; x += 2)
            sum += table[fb->px[row * CELL + y][column * CELL + x]];
    return sum / (CELL * CELL / 4);
}

int flashguard_allows(const Framebuffer *fb, double now)
{
    static State next;
    const float *table = brightness_table();
    int row, column, direction, count[3] = {0};

    if (off)
        return 1;
    next = state;
    for (row = 0; row < ROWS; row++)
        for (column = 0; column < COLUMNS; column++) {
            Cell *c = &next.cell[row][column];
            float v = cell_brightness(fb, row, column, table);
            if (!state.started) {
                c->low = c->high = v;
                c->when = -1;
                continue;
            }
            c->low = min(c->low, v);
            c->high = max(c->high, v);
            direction = v - c->low >= CHANGE && c->low < 0.8f ? 1
                      : c->high - v >= CHANGE && v < 0.8f ? -1 : 0;
            if (direction && direction != c->direction) {
                c->direction = (signed char)direction;
                c->when = now;
                c->counted = 0;
            }
            if (direction)
                c->low = c->high = v;
            if (!c->counted && c->when >= 0 && now - c->when < TOGETHER)
                count[c->direction + 1]++;
        }

    for (direction = -1; direction <= 1; direction += 2) {
        if (!state.started || count[direction + 1] < LARGE)
            continue;
        if (next.changes[0] > 0 && now - next.changes[0] < 1)
            return 0; /* the state stays as it was before this picture */
        memmove(next.changes, next.changes + 1, sizeof next.changes - sizeof *next.changes);
        next.changes[LIMIT - 1] = now;
        for (row = 0; row < ROWS; row++)
            for (column = 0; column < COLUMNS; column++)
                if (next.cell[row][column].direction == direction)
                    next.cell[row][column].counted = 1;
    }
    next.started = 1;
    state = next;
    return 1;
}
