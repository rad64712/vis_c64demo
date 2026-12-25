/* Indexed framebuffer that follows the VIC-II's main limits: 16 fixed colors, a
** 320x200 screen inside a border, border and background colors per raster line.
**
** Each frame: set the line colors, fb_clear, draw, fb_cover_border, sprite_uncover,
** fb_to_rgb.
** Drawing uses screen coordinates: 0,0 is the top left corner of the screen. */
#ifndef FB_H_INCLUDED
#define FB_H_INCLUDED

#include <windows.h>

#define FB_W 384
#define FB_H 272
#define SCREEN_W 320
#define SCREEN_H 200
#define SCREEN_X ((FB_W - SCREEN_W) / 2)
#define SCREEN_Y ((FB_H - SCREEN_H) / 2)

enum {
    C64_BLACK, C64_WHITE, C64_RED, C64_CYAN,
    C64_PURPLE, C64_GREEN, C64_BLUE, C64_YELLOW,
    C64_ORANGE, C64_BROWN, C64_LIGHT_RED, C64_DARK_GREY,
    C64_GREY, C64_LIGHT_GREEN, C64_LIGHT_BLUE, C64_LIGHT_GREY
};

typedef struct {
    unsigned char px[FB_H][FB_W];
    unsigned char border[FB_H];     /* one color per raster line, 0 = top of picture */
    unsigned char background[FB_H];
} Framebuffer;

extern const DWORD fb_palette[16]; /* 0x00RRGGBB */

/* Color ramps from black to white. Effects take their colors from these. */
#define FB_RAMPS 4
#define FB_RAMP_LEN 7
extern const unsigned char fb_ramps[FB_RAMPS][FB_RAMP_LEN];

/* Sets the same border and background color on every raster line. */
void fb_set_colors(Framebuffer *fb, int border, int background);

/* Fills the picture with the background colors. */
void fb_clear(Framebuffer *fb);

/* Clipped to the picture. Only the low 4 bits of the color count, as on the C64. */
void fb_rect(Framebuffer *fb, int x, int y, int w, int h, int color);

/* Draws the border over everything outside the screen. Only sprite_uncover may put
** something there again. */
void fb_cover_border(Framebuffer *fb);

/* Converts to FB_W * FB_H top-down 32-bit pixels. */
void fb_to_rgb(const Framebuffer *fb, DWORD *out);

#endif
