/* Tests the framebuffer on its own and saves a test picture.
** Usage: fb_test [picture.png]. Exit code 0 means that every check passed. */
#include "fb.h"
#include "image.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(ok) \
    do { if (!(ok)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #ok); failures++; } } while (0)

/* Guard bytes around the framebuffer catch writes outside it. */
static struct {
    unsigned char before[4096];
    Framebuffer fb;
    unsigned char after[4096];
} mem;
#define GUARD 0xA5

static DWORD rgb[FB_W * FB_H];

static int count_color(const Framebuffer *fb, int color)
{
    int x, y, n = 0;
    for (y = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++)
            n += fb->px[y][x] == color;
    return n;
}

static int guards_intact(void)
{
    int i;
    for (i = 0; i < (int)sizeof mem.before; i++)
        if (mem.before[i] != GUARD || mem.after[i] != GUARD)
            return 0;
    return 1;
}

static void test_palette(void)
{
    int i, k;
    for (i = 0; i < 16; i++) {
        CHECK(fb_palette[i] <= 0xFFFFFF);
        for (k = 0; k < i; k++)
            CHECK(fb_palette[i] != fb_palette[k]);
    }
    CHECK(fb_palette[C64_BLACK] == 0x000000 && fb_palette[C64_WHITE] == 0xFFFFFF);
}

static void test_clipping(Framebuffer *fb)
{
    static const int edge[] = { INT_MIN, INT_MIN + 1, -1000, -33, -1, 0, 1, 351, 352, 1000,
                                INT_MAX - 1, INT_MAX };
    enum { N = sizeof edge / sizeof *edge };
    int a, b, c, d;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    for (a = 0; a < N; a++)
        for (b = 0; b < N; b++)
            for (c = 0; c < N; c++)
                for (d = 0; d < N; d++)
                    if (edge[c] < 2 || edge[d] < 2 || (a + b + c + d) % 7 == 0)
                        fb_rect(fb, edge[a], edge[b], edge[c], edge[d], C64_WHITE);
    CHECK(guards_intact());

    fb_clear(fb);
    fb_rect(fb, 0, 0, 0, 10, C64_WHITE);
    fb_rect(fb, 0, 0, 10, -5, C64_WHITE);
    CHECK(count_color(fb, C64_WHITE) == 0);
    fb_rect(fb, 0, 0, 1, 1, C64_WHITE);
    CHECK(count_color(fb, C64_WHITE) == 1 && fb->px[SCREEN_Y][SCREEN_X] == C64_WHITE);
    fb_clear(fb);
    fb_rect(fb, -SCREEN_X - 5, -SCREEN_Y - 5, 10, 10, C64_WHITE); /* 5x5 is inside */
    CHECK(count_color(fb, C64_WHITE) == 25 && fb->px[4][4] == C64_WHITE);
    fb_clear(fb);
    /* Ends at screen position -2, which is still 31x35 pixels into the picture. */
    fb_rect(fb, INT_MIN, INT_MIN, INT_MAX, INT_MAX, C64_WHITE);
    CHECK(count_color(fb, C64_WHITE) == 31 * 35 && fb->px[34][30] == C64_WHITE);
    fb_rect(fb, 0, 0, 1, 1, 0xF0 | C64_RED);
    CHECK(fb->px[SCREEN_Y][SCREEN_X] == C64_RED);
}

static void test_border(Framebuffer *fb)
{
    int x, y, wrong = 0;

    fb_set_colors(fb, C64_GREEN, C64_BLACK);
    fb_clear(fb);
    fb_rect(fb, -SCREEN_X, -SCREEN_Y, FB_W, FB_H, C64_WHITE); /* over everything */
    fb_cover_border(fb);
    for (y = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++) {
            int inside = x >= 32 && x < 352 && y >= 36 && y < 236;
            wrong += fb->px[y][x] != (inside ? C64_WHITE : C64_GREEN);
        }
    CHECK(wrong == 0);
}

/* 16 color bars, a background and border that change on every 8th raster line,
** and squares that must disappear under the border. */
static void draw_test_picture(Framebuffer *fb)
{
    int i;
    for (i = 0; i < FB_H; i++) {
        fb->border[i] = (unsigned char)(i / 8 % 16);
        fb->background[i] = (unsigned char)(15 - i / 8 % 16);
    }
    fb_clear(fb);
    for (i = 0; i < 16; i++)
        fb_rect(fb, 32 + i * 16, 40, 16, 120, i);
    fb_rect(fb, -12, 88, 24, 24, C64_WHITE);
    fb_rect(fb, SCREEN_W - 12, 88, 24, 24, C64_WHITE);
    fb_rect(fb, 148, -12, 24, 24, C64_WHITE);
    fb_rect(fb, 148, SCREEN_H - 12, 24, 24, C64_WHITE);
    fb_cover_border(fb);
}

int main(int argc, char **argv)
{
    Framebuffer *fb = &mem.fb;
    Image im = { FB_W, FB_H, rgb };
    int y, wrong = 0;

    memset(&mem, GUARD, sizeof mem);
    test_palette();
    test_clipping(fb);
    test_border(fb);

    draw_test_picture(fb);
    fb_to_rgb(fb, rgb);
    for (y = 0; y < FB_H; y++) {
        wrong += rgb[y * FB_W] != fb_palette[y / 8 % 16];
        wrong += rgb[y * FB_W + FB_W - 1] != fb_palette[y / 8 % 16];
        if (y >= SCREEN_Y && y < SCREEN_Y + SCREEN_H && (y < 124 || y >= 148))
            wrong += rgb[y * FB_W + SCREEN_X] != fb_palette[15 - y / 8 % 16];
    }
    CHECK(wrong == 0);
    CHECK(guards_intact());
    if (argc > 1)
        CHECK(save_png(argv[1], &im));

    printf(failures ? "%d check(s) FAILED\n" : "fb_test OK\n", failures);
    return failures != 0;
}
