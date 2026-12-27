/* The interface of all effects. Each keeps its own state, one instance of each.
** Motion depends on elapsed time only, and the seed decides everything else. */
#ifndef EFFECT_H
#define EFFECT_H

#include "audio.h"
#include "fb.h"
#include <math.h>

typedef struct {
    const char *name;
    void (*init)(unsigned seed);
    void (*update)(float dt, const Audio *audio);
    void (*draw)(Framebuffer *fb);
} Effect;

/* Backgrounds. Raster bars and skies reach through the border. */
extern const Effect fx_raster, fx_plasma, fx_landscape, fx_rotozoom, fx_tunnel, fx_kaleido,
                    fx_floor, fx_fire, fx_glow, fx_chars, fx_city, fx_dots, fx_moire,
                    fx_wormhole, fx_fireworks, fx_maze;
/* Main */
extern const Effect fx_chain, fx_starfield, fx_vector, fx_sphere, fx_twister, fx_kefrens,
                    fx_border, fx_solid, fx_knot, fx_disco, fx_dancer,
                    fx_scope;
/* Text */
extern const Effect fx_scroller, fx_dycp, fx_big;

#define TAU 6.2831853f

static inline unsigned rng_next(unsigned *state)
{
    unsigned x = *state ? *state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

static inline float rng_range(unsigned *state, float low, float high)
{
    return low + (high - low) * (float)(rng_next(state) >> 8) / 16777216.0f;
}

/* How far a value moves towards its target in dt seconds. */
static inline float approach(float dt, float seconds)
{
    return 1.0f - expf(-dt / seconds);
}

/* Advances a phase and keeps it small, so it stays precise for hours. */
static inline float turn(float phase, float step)
{
    return fmodf(phase + step, TAU);
}

#endif
