/* A checkerboard floor under a raster sky. Each line of it has two colors. */
#include "disco.h"
#include "effect.h"
#include "sky.h"

#define HORIZON 112      /* screen line */
#define DEPTH 30.0f      /* tiles from us to the first line under the horizon */
#define TILE_W 0.95f     /* pixels, for each line under the horizon */

static struct {
    float travel, sway, sway_rate, reach, energy, since_beat;
    int sky, ramp;
} s;

static void init(unsigned seed)
{
    s.travel = rng_range(&seed, 0, 2);
    s.sway = rng_range(&seed, 0, TAU);
    s.sway_rate = rng_range(&seed, 0.35f, 0.6f);
    s.reach = rng_range(&seed, 1.2f, 2.2f); /* tiles */
    s.sky = rng_next(&seed) >> 16 & 1 ? 0 : 3;
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.energy = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.travel = fmodf(s.travel + (1.0f + 1.4f * s.energy) * dt, 2); /* tiles */
    s.sway = turn(s.sway, s.sway_rate * dt);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
}

int floor_spot(float across, float away, float size, Spot *out)
{
    float below = DEPTH / away, width = below * TILE_W;

    out->x = SCREEN_W / 2 + across * width;
    out->y = HORIZON + below;
    out->w = size * width;
    out->h = out->w * 0.38f;
    return below < SCREEN_H - HORIZON + 10;
}

static void draw(Framebuffer *fb)
{
    static const unsigned char order[4] = { 1, 5, 3, 7 }; /* eighths */
    const unsigned char *ramp = fb_ramps[s.ramp];
    int y, x;

    sky_draw(fb, fb_ramps[s.sky], HORIZON, s.energy, s.since_beat);
    for (y = HORIZON; y < SCREEN_H; y++) {
        float below = y - HORIZON + 1.0f, distance = DEPTH / below;
        float width = below * TILE_W;  /* of a tile, in pixels */
        float left = s.reach * sinf(s.sway) + 1000 - SCREEN_W / 2 / width;
        int row = (int)(distance + s.travel);
        /* Brighter towards us. In between, lines of the two nearest colors alternate, so no
        ** edge runs across the tiles. */
        float near_by = below / (SCREEN_H - HORIZON), mix = order[y & 3] / 8.0f;
        int light = (int)(2 + 3 * near_by + mix), dark = max(1, (int)(0.6f + near_by + mix));
        unsigned char *out = &fb->px[SCREEN_Y + y][SCREEN_X];
        int at, step;
        if (width < 5) { /* too small to see */
            fb_rect(fb, 0, y, SCREEN_W, 1, ramp[1]);
            continue;
        }
        at = (int)((left - floorf(left / 2) * 2) * 65536);
        step = (int)(65536 / width);
        for (x = 0; x < SCREEN_W; x++) {
            out[x] = ramp[((at >> 16) + row) & 1 ? light : dark];
            at += step;
        }
    }
}

const Effect fx_floor = { "checkerboard", init, update, draw };
