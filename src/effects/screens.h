/* The text screens in C64 style: loading a track, waiting for music, and About. */
#ifndef SCREENS_H
#define SCREENS_H

#include "fb.h"

/* Types a LOAD command for the title, then "loads" it. */
void boot_start(const char *title);
int boot_update(float dt); /* 1 when it has finished */
void boot_draw(Framebuffer *fb);

/* READY. and a cursor that blinks; seconds is how long it has been shown. */
void quiet_draw(Framebuffer *fb, float seconds);

/* The keys, and who made this. */
void about_draw(Framebuffer *fb);

#endif
