#include "sprite.h"
#include <string.h>

static unsigned char used[FB_H]; /* sprites on each raster line */
static int dropped;

const Sprite sprite_ball = { 1, {
    "....2222....",
    "...332222...",
    "..33332221..",
    "..33332222..",
    ".3333322221.",
    ".3333222221.",
    ".3333222211.",
    "233322222111",
    "233322222111",
    "222222222111",
    "222222221111",
    "222222221111",
    "222222211111",
    "222222211111",
    ".2222211111.",
    ".2222111111.",
    ".1111111111.",
    "..11111111..",
    "..11111111..",
    "...111111...",
    "....1111....",
} };

const Sprite sprite_star_small = { 0, {
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "...........11...........",
    "...........11...........",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
} };

const Sprite sprite_star_medium = { 0, {
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "...........11...........",
    "...........11...........",
    ".........111111.........",
    ".........111111.........",
    "...........11...........",
    "...........11...........",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
} };

const Sprite sprite_star_big = { 0, {
    "........................",
    "........................",
    "........................",
    "........................",
    "...........11...........",
    "...........11...........",
    "...........11...........",
    "...........11...........",
    "..........1111..........",
    "......111111111111......",
    "......111111111111......",
    "..........1111..........",
    "...........11...........",
    "...........11...........",
    "...........11...........",
    "...........11...........",
    "........................",
    "........................",
    "........................",
    "........................",
    "........................",
} };

#define MOST_OVER 64

/* What was drawn over the border in this frame. */
static struct {
    const Sprite *sprite;
    int x, y, flags;
    unsigned char colors[3];
    unsigned char hidden[SPRITE_H_PX * 2]; /* 1: this line of it was left out */
} over[MOST_OVER];
static int over_count;

void sprite_new_frame(void)
{
    memset(used, 0, sizeof used);
    dropped = 0;
    over_count = 0;
}

int sprite_lines_dropped(void)
{
    return dropped;
}

static int height(int flags)
{
    return SPRITE_H_PX * (flags & SPRITE_DOUBLE_H ? 2 : 1);
}

static void draw_row(Framebuffer *fb, const Sprite *s, int x, int y, int row,
                     const unsigned char colors[3], int flags)
{
    const char *p = s->rows[row / (flags & SPRITE_DOUBLE_H ? 2 : 1)];
    int wide = (flags & SPRITE_DOUBLE_W ? 2 : 1) * (s->multicolor ? 2 : 1), i;

    for (i = 0; p[i]; i++)
        if (p[i] >= '1' && p[i] <= '3')
            fb_rect(fb, x + i * wide, y + row, wide, 1, colors[p[i] - '1']);
}

void sprite_draw(Framebuffer *fb, const Sprite *s, int x, int y,
                 const unsigned char colors[3], int flags)
{
    int row, n = flags & SPRITE_OVER_BORDER && over_count < MOST_OVER ? over_count++ : -1;

    if (n >= 0) {
        memset(&over[n], 0, sizeof over[n]);
        over[n].sprite = s;
        over[n].x = x;
        over[n].y = y;
        over[n].flags = flags;
        memcpy(over[n].colors, colors, 3);
    }
    for (row = 0; row < height(flags); row++) {
        int line = y + row + SCREEN_Y;
        if (line < 0 || line >= FB_H)
            continue;
        if (used[line] >= SPRITES_PER_LINE) {
            dropped++;
            if (n >= 0)
                over[n].hidden[row] = 1;
            continue;
        }
        used[line]++;
        draw_row(fb, s, x, y, row, colors, flags);
    }
}

void sprite_uncover(Framebuffer *fb)
{
    static unsigned char screen[SCREEN_H][SCREEN_W];
    int i, row;

    if (!over_count)
        return;
    /* The screen stays as it is: there, other things may be in front of the sprites. */
    for (row = 0; row < SCREEN_H; row++)
        memcpy(screen[row], &fb->px[SCREEN_Y + row][SCREEN_X], SCREEN_W);
    for (i = 0; i < over_count; i++)
        for (row = 0; row < height(over[i].flags); row++)
            if (!over[i].hidden[row])
                draw_row(fb, over[i].sprite, over[i].x, over[i].y, row, over[i].colors,
                         over[i].flags);
    for (row = 0; row < SCREEN_H; row++)
        memcpy(&fb->px[SCREEN_Y + row][SCREEN_X], screen[row], SCREEN_W);
}
