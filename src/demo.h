/* Combines the effects into layers. The title decides how a song's demo looks. */
#ifndef DEMO_H
#define DEMO_H

#include "effects/effect.h"

enum { LAYER_BACKGROUND, LAYER_MAIN, LAYER_TEXT, LAYER_SCOPE, LAYER_COUNT };

/* Starts the demo for a title. An empty title shows the name of the plugin. */
void demo_start(const char *title);
void demo_update(float dt, const Audio *audio);
/* Draws everything except the border, so that a debug view can follow. */
void demo_draw(Framebuffer *fb);

/* Which effect a layer shows, -1 for none. Setting one switches off the choice by
** title for the rest of the session. */
int demo_layer(int layer);
void demo_set_layer(int layer, int effect);
void demo_next(int layer); /* the next effect, after the last one none */

#endif
