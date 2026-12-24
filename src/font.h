/* An original 8x8 character set: space to underscore, so capital letters only. */
#ifndef FONT_H
#define FONT_H

/* 1 if the pixel (0..7, 0..7) of the character is set. Unknown ones are empty. */
int font_pixel(char c, int x, int y);

#endif
