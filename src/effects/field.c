#include "field.h"
#include <math.h>

short field[SCREEN_H][SCREEN_W];

static const unsigned char bayer[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

void field_draw(Framebuffer *fb, const unsigned char *colors, int count, int top)
{
    int cx, cy, x, y;

    for (cy = top; cy < SCREEN_H; cy += 8)
        for (cx = 0; cx < SCREEN_W; cx += 8) {
            int base = field[cy + 4][cx + 4] / FIELD_STEPS;
            unsigned char dark = colors[base % count], light = colors[(base + 1) % count];
            for (y = cy; y < cy + 8; y++) {
                unsigned char *out = &fb->px[SCREEN_Y + y][SCREEN_X + cx];
                const short *in = &field[y][cx];
                for (x = 0; x < 8; x++)
                    out[x] = in[x] - base * FIELD_STEPS > bayer[y & 3][x & 3] ? light : dark;
            }
        }
}

void field_cycle(unsigned char *colors, const unsigned char *ramp)
{
    int i;
    for (i = 0; i < FIELD_CYCLE; i++)
        colors[i] = ramp[i < FB_RAMP_LEN ? i : FIELD_CYCLE - i];
}

void field_wave(int *table, int count, float scale, float phase, float strength)
{
    int i;
    for (i = 0; i < count; i++)
        table[i] = (int)(sinf(i * scale + phase) * strength * 256);
}
