/* PNG and BMP writers for the test programs. Both return 0 on failure. */
#ifndef IMAGE_H
#define IMAGE_H

#include <windows.h>

typedef struct { int w, h; DWORD *px; } Image; /* top-down 0x00RRGGBB */

int save_png(const char *path, const Image *im);
int save_bmp(const char *path, const Image *im);

#endif
