#include "space.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

float space_middle = 90, space_size = 1;

void space_set_view(float middle, float size)
{
    space_middle = middle;
    space_size = size;
}

static unsigned char cell_color[SCREEN_H / 8][SCREEN_W / 8]; /* color + 1, 0 if free */

Rotation rotation(float x, float y, float z)
{
    float sx = sinf(x), cx = cosf(x), sy = sinf(y), cy = cosf(y), sz = sinf(z), cz = cosf(z);
    Rotation r = { {
        { cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz },
        { cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz },
        { -sy, sx * cy, cx * cy }
    } };
    return r;
}

Vec3 rotate(const Rotation *r, Vec3 v)
{
    Vec3 out;
    out.x = r->m[0][0] * v.x + r->m[0][1] * v.y + r->m[0][2] * v.z;
    out.y = r->m[1][0] * v.x + r->m[1][1] * v.y + r->m[1][2] * v.z;
    out.z = r->m[2][0] * v.x + r->m[2][1] * v.y + r->m[2][2] * v.z;
    return out;
}

Vec3 mix(Vec3 a, Vec3 b, float part)
{
    a.x += (b.x - a.x) * part;
    a.y += (b.y - a.y) * part;
    a.z += (b.z - a.z) * part;
    return a;
}

void bitmap_new_frame(void)
{
    memset(cell_color, 0, sizeof cell_color);
}

static void plot(Framebuffer *fb, int x, int y, int color)
{
    unsigned char *cell;

    if (x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H)
        return;
    cell = &cell_color[y / 8][x / 8];
    if (!*cell)
        *cell = (unsigned char)(color + 1);
    fb->px[SCREEN_Y + y][SCREEN_X + x] = (unsigned char)(*cell - 1);
}

void bitmap_dot(Framebuffer *fb, int x, int y, int size, int color)
{
    int dx, dy;
    for (dy = 0; dy < size; dy++)
        for (dx = 0; dx < size; dx++)
            plot(fb, x + dx, y + dy, color);
}

void bitmap_ball(Framebuffer *fb, int x, int y, int size, int color)
{
    int dx, dy;
    for (dy = 0; dy < size; dy++)
        for (dx = 0; dx < size; dx++) {
            int u = 2 * dx + 1 - size, v = 2 * dy + 1 - size; /* half pixels from the middle */
            if (size < 3 || u * u + v * v <= size * size - 2)
                plot(fb, x - size / 2 + dx, y - size / 2 + dy, color);
        }
}

/* Shortens the line to the part with low <= a <= high; b is the other coordinate. */
static int clip(float *a0, float *b0, float *a1, float *b1, float low, float high)
{
    int i;
    for (i = 0; i < 2; i++) {
        float edge = i ? high : low, sign = i ? -1.0f : 1.0f;
        float d0 = (*a0 - edge) * sign, d1 = (*a1 - edge) * sign;
        if (d0 < 0 && d1 < 0)
            return 0;
        if (d0 < 0) {
            *b0 += (*b1 - *b0) * d0 / (d0 - d1);
            *a0 = edge;
        } else if (d1 < 0) {
            *b1 += (*b0 - *b1) * d1 / (d1 - d0);
            *a1 = edge;
        }
    }
    return 1;
}

void bitmap_line(Framebuffer *fb, float x0, float y0, float x1, float y1, int size,
                 int color)
{
    float longest;
    int i, steps;

    /* A little outside the screen, so that thick lines do not end early. */
    if (!clip(&x0, &y0, &x1, &y1, -4, SCREEN_W + 4) || !clip(&y0, &x0, &y1, &x1, -4, SCREEN_H + 4))
        return;
    longest = max(fabsf(x1 - x0), fabsf(y1 - y0));
    steps = (int)ceilf(longest);
    for (i = 0; i <= steps; i++) {
        float part = steps ? (float)i / steps : 0;
        bitmap_dot(fb, (int)floorf(x0 + (x1 - x0) * part), (int)floorf(y0 + (y1 - y0) * part),
                   size, color);
    }
}

/* Rare colors give way to the closest of the others until each cell has only three. */
static void limit_colors(unsigned char *shade, int width)
{
    int cell, x, y, k;

    for (cell = 0; cell < width; cell += 4) {
        int count[FB_RAMP_LEN] = {0}, colors = 0;
        for (y = 0; y < 8; y++)
            for (x = cell; x < cell + 4; x++)
                count[shade[y * width + x]]++;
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
            for (y = 0; y < 8; y++)
                for (x = cell; x < cell + 4; x++)
                    if (shade[y * width + x] == rare)
                        shade[y * width + x] = (unsigned char)to;
            count[to] += count[rare];
            count[rare] = 0;
        }
    }
}

void multicolor_draw(Framebuffer *fb, unsigned char shade[SCREEN_H][SCREEN_W / 2],
                     const unsigned char *ramp)
{
    int x, y;

    for (y = 0; y < SCREEN_H; y++) {
        if (y % 8 == 0)
            limit_colors(shade[y], SCREEN_W / 2);
        for (x = 0; x < SCREEN_W / 2; x++)
            if (shade[y][x])
                fb_rect(fb, x * 2, y, 2, 1, ramp[shade[y][x]]);
    }
}

static int difference(int a, int b)
{
    int i, sum = 0;
    for (i = 0; i < 24; i += 8) {
        int d = (int)(fb_palette[a] >> i & 255) - (int)(fb_palette[b] >> i & 255);
        sum += d * d;
    }
    return sum;
}

/* As above: rare colors give way to the most similar of the others. */
static void limit_any_colors(unsigned char *color, int width)
{
    int cell, x, y, k;

    for (cell = 0; cell < width; cell += 4) {
        int count[17] = {0}, colors = 0;
        for (y = 0; y < 8; y++)
            for (x = cell; x < cell + 4; x++)
                count[color[y * width + x]]++;
        for (k = 1; k < 17; k++)
            colors += count[k] > 0;
        for (; colors > 3; colors--) {
            int rare = 0, to = 0;
            for (k = 1; k < 17; k++)
                if (count[k] && (!rare || count[k] < count[rare]))
                    rare = k;
            for (k = 1; k < 17; k++)
                if (k != rare && count[k]
                    && (!to || difference(k - 1, rare - 1) < difference(to - 1, rare - 1)))
                    to = k;
            for (y = 0; y < 8; y++)
                for (x = cell; x < cell + 4; x++)
                    if (color[y * width + x] == rare)
                        color[y * width + x] = (unsigned char)to;
            count[to] += count[rare];
            count[rare] = 0;
        }
    }
}

void multicolor_draw_colors(Framebuffer *fb, unsigned char color[SCREEN_H][SCREEN_W / 2])
{
    int x, y;

    for (y = 0; y < SCREEN_H; y++) {
        if (y % 8 == 0)
            limit_any_colors(color[y], SCREEN_W / 2);
        for (x = 0; x < SCREEN_W / 2; x++)
            if (color[y][x])
                fb_rect(fb, x * 2, y, 2, 1, color[y][x] - 1);
    }
}
