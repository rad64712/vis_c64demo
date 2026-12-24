#include "fb.h"
#include <string.h>

/* The "Pepto" palette, calculated from the VIC-II's video signal. */
const DWORD fb_palette[16] = {
    0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
    0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595
};

const unsigned char fb_ramps[FB_RAMPS][FB_RAMP_LEN] = {
    { C64_BLACK, C64_BLUE, C64_PURPLE, C64_LIGHT_BLUE, C64_CYAN, C64_LIGHT_GREEN, C64_WHITE },
    { C64_BLACK, C64_BROWN, C64_RED, C64_ORANGE, C64_LIGHT_RED, C64_YELLOW, C64_WHITE },
    { C64_BLACK, C64_BLUE, C64_DARK_GREY, C64_GREEN, C64_CYAN, C64_LIGHT_GREEN, C64_WHITE },
    { C64_BLACK, C64_BLUE, C64_RED, C64_PURPLE, C64_LIGHT_RED, C64_LIGHT_GREY, C64_WHITE }
};

void fb_set_colors(Framebuffer *fb, int border, int background)
{
    memset(fb->border, border & 15, sizeof fb->border);
    memset(fb->background, background & 15, sizeof fb->background);
}

void fb_clear(Framebuffer *fb)
{
    int y;
    for (y = 0; y < FB_H; y++)
        memset(fb->px[y], fb->background[y] & 15, FB_W);
}

void fb_rect(Framebuffer *fb, int x, int y, int w, int h, int color)
{
    /* 64 bits, so that no input can overflow. */
    __int64 x0 = max((__int64)x + SCREEN_X, 0), x1 = min((__int64)x + SCREEN_X + w, FB_W);
    __int64 y0 = max((__int64)y + SCREEN_Y, 0), y1 = min((__int64)y + SCREEN_Y + h, FB_H);

    if (x0 >= x1)
        return;
    for (; y0 < y1; y0++)
        memset(&fb->px[y0][x0], color & 15, (size_t)(x1 - x0));
}

void fb_cover_border(Framebuffer *fb)
{
    int y;
    for (y = 0; y < FB_H; y++) {
        int c = fb->border[y] & 15;
        if (y < SCREEN_Y || y >= SCREEN_Y + SCREEN_H) {
            memset(fb->px[y], c, FB_W);
        } else {
            memset(fb->px[y], c, SCREEN_X);
            memset(fb->px[y] + SCREEN_X + SCREEN_W, c, FB_W - SCREEN_X - SCREEN_W);
        }
    }
}

void fb_to_rgb(const Framebuffer *fb, DWORD *out)
{
    const unsigned char *p = &fb->px[0][0];
    int i;
    for (i = 0; i < FB_W * FB_H; i++)
        out[i] = fb_palette[p[i] & 15];
}
