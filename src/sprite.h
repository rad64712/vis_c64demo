/* Sprites under the VIC-II's rules: 24x21 pixels, one color, or three colors at
** double-width pixels, optional double size, at most 8 on any raster line. */
#ifndef SPRITE_H
#define SPRITE_H

#include "fb.h"

#define SPRITE_W 24
#define SPRITE_H_PX 21
#define SPRITES_PER_LINE 8

typedef struct {
    int multicolor;                          /* 1: 12 wide pixels per row, colors 1-3 */
    char rows[SPRITE_H_PX][SPRITE_W + 1];    /* '.' is transparent, '1'-'3' a color */
} Sprite;

/* Over the border: the sprite also shows outside the screen. The others end there, as
** they do on a C64 that leaves its border closed. */
enum { SPRITE_DOUBLE_W = 1, SPRITE_DOUBLE_H = 2, SPRITE_OVER_BORDER = 4 };

extern const Sprite sprite_ball, sprite_star_small, sprite_star_medium, sprite_star_big;

/* Call once per frame, before the first sprite. */
void sprite_new_frame(void);

/* Screen coordinates of the top left corner; colors[0] is used for '1'. Where a
** raster line already has 8 sprites, that line of the sprite is left out. */
void sprite_draw(Framebuffer *fb, const Sprite *s, int x, int y,
                 const unsigned char colors[3], int flags);

/* After fb_cover_border: brings back what it covered of the sprites over the border. */
void sprite_uncover(Framebuffer *fb);

/* Sprite lines left out since the start of the frame. */
int sprite_lines_dropped(void);

#endif
