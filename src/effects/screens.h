/* The two text screens in C64 colors: loading a track, and waiting for music. */
#ifndef SCREENS_H
#define SCREENS_H

#include "fb.h"

/* Types a LOAD command for the title, then "loads" it. */
void boot_start(const char *title);
int boot_update(float dt); /* 1 when it has finished */
void boot_draw(Framebuffer *fb);

/* READY. and a cursor that blinks; seconds is how long it has been shown. */
void quiet_draw(Framebuffer *fb, float seconds);

#endif
