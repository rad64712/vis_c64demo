/* Points and lines in space, and drawing them the way a C64 bitmap allows. */
#ifndef SPACE_H
#define SPACE_H

#include "fb.h"

typedef struct { float x, y, z; } Vec3;     /* x right, y down, z away from us */
typedef struct { float m[3][3]; } Rotation;

Rotation rotation(float x, float y, float z); /* angles, applied in this order */
Vec3 rotate(const Rotation *r, Vec3 v);
Vec3 mix(Vec3 a, Vec3 b, float part);

/* Where the 3D objects stand: the screen line of their middle, and their size. */
void space_set_view(float middle, float size);
extern float space_middle, space_size;

/* Bitmap graphics have one color per 8x8 cell besides the background: the first one
** drawn there. So draw what is near first. Call this once per picture and effect. */
void bitmap_new_frame(void);

/* All are clipped to the screen. size: pixels are size * size blocks. */
void bitmap_dot(Framebuffer *fb, int x, int y, int size, int color);
/* A round one with this middle. */
void bitmap_ball(Framebuffer *fb, int x, int y, int size, int color);
void bitmap_line(Framebuffer *fb, float x0, float y0, float x1, float y1, int size,
                 int color);

/* Multicolor bitmaps have double-wide pixels and three colors per 8x8 cell besides the
** background. The pixels are steps of a color ramp, 0: what is behind. Changes them where a
** cell has too many colors. */
void multicolor_draw(Framebuffer *fb, unsigned char shade[SCREEN_H][SCREEN_W / 2],
                     const unsigned char *ramp);
/* The same with any colors: each pixel is a color + 1, 0: what is behind. */
void multicolor_draw_colors(Framebuffer *fb, unsigned char color[SCREEN_H][SCREEN_W / 2]);

#endif
