/* Decides when the demo changes, and what: one layer at a time. The title decides the
** order, the music the moment. Draws nothing. */
#ifndef DIRECTOR_H
#define DIRECTOR_H

#include "audio.h"
#include "beatclock.h"

/* The slots of the picture. Each shows one of its effects, or -1 for none. */
enum { LAYER_BACKGROUND, LAYER_MAIN, LAYER_TEXT, LAYER_SCOPE, LAYER_SHIFTER, LAYER_COUNT };

/* The effects of each layer. */
enum { BACKGROUND_RASTER, BACKGROUND_PLASMA, BACKGROUND_LANDSCAPE, BACKGROUND_ROTOZOOM,
       BACKGROUND_TUNNEL, BACKGROUND_KALEIDO, BACKGROUND_FLOOR, BACKGROUND_FIRE, BACKGROUND_GLOW,
       BACKGROUND_CHARS, BACKGROUND_CITY, BACKGROUND_DOTS, BACKGROUND_MOIRE,
       BACKGROUND_WORMHOLE, BACKGROUND_FIREWORKS, BACKGROUND_MAZE,
       BACKGROUNDS };
enum { MAIN_CHAIN, MAIN_STARFIELD, MAIN_VECTOR, MAIN_SPHERE, MAIN_TWISTER, MAIN_KEFRENS,
       MAIN_BORDER, MAIN_SOLID, MAIN_KNOT, MAIN_DISCO, MAIN_DANCER, MAINS };
enum { TEXT_SINE, TEXT_DYCP, TEXT_BIG, TEXTS };
#define MOST_EFFECTS BACKGROUNDS /* that any layer has */

#define MIN_CHANGE_GAP 8.0f /* seconds between two changes */

typedef struct {
    int change;        /* 1: give the layer another effect */
    int layer, effect, transition;
    unsigned seed;     /* for the new effect and the transition */
    int tear;          /* 1: the music got much louder, tear the picture */
} Decision;

/* Which effects may appear: for each layer one bit per effect, at least one background.
** Stays until the next call; without one, all of them may. Returns 1 if this is new. */
int director_allow(const unsigned effects[LAYER_COUNT]);

int director_allows(int layer, int effect);

/* 1 if these effects look good together. */
int director_fits(const int layers[LAYER_COUNT]);

/* Chooses the first effects of a song. */
void director_start(unsigned seed, int layers[LAYER_COUNT]);
void director_update(float dt, const Audio *audio, const BeatClock *clock,
                     const int layers[LAYER_COUNT], Decision *out);

/* Someone chose a layer by hand: change nothing until director_go. */
void director_pause(void);
void director_go(void); /* the next change comes at once */

/* Counts from here again, for example after a pause in the music. */
void director_restart_phrase(void);

#endif
