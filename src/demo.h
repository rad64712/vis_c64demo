/* The whole demo: boot screen, effects in layers, transitions, and the quiet screen.
** The title decides how a song's demo looks. */
#ifndef DEMO_H
#define DEMO_H

#include "director.h"
#include "effects/effect.h"

/* Forgets everything and starts with the name of the plugin. */
void demo_init(void);

/* Starts the demo for a title: with the boot screen, or without it if the last title
** came only a few seconds ago. */
void demo_start(const char *title);
void demo_update(float dt, const Audio *audio, const BeatClock *clock);
/* Draws the finished picture. It must be called once per update, because it also makes
** sure that nothing flashes too often. */
void demo_draw(Framebuffer *fb);

enum { SCENE_BOOT, SCENE_SHOW, SCENE_QUIET };
int demo_scene(void);
int demo_changing(void);    /* 1 during a transition */
int demo_pictures_held(void); /* pictures the flash guard has kept back so far */

/* Which effect a layer shows, -1 for none. Setting one stops the director until
** demo_change_now. */
int demo_layer(int layer);
void demo_set_layer(int layer, int effect);
void demo_next(int layer); /* the next effect, after the last one none */
void demo_change_now(void); /* the director's next change, or the end of the boot screen */

#endif
