/* A checkerboard floor under a raster sky. Each line of it has two colors. */
#include "dancer.h"
#include "disco.h"
#include "effect.h"
#include "sky.h"
#include "space.h"
#include <string.h>

#define HORIZON 112      /* screen line */
#define DEPTH 30.0f      /* tiles from us to the first line under the horizon */
#define TILE_W 0.95f     /* pixels, for each line under the horizon */

static struct {
    float travel, sway, sway_rate, reach, energy, since_beat;
    int sky, ramp, beats;
} s;
static int dancing;

void floor_dance(int on)
{
    dancing = on;
}

static void init(unsigned seed)
{
    s.travel = rng_range(&seed, 0, 2);
    s.sway = rng_range(&seed, 0, TAU);
    s.sway_rate = rng_range(&seed, 0.35f, 0.6f);
    s.reach = rng_range(&seed, 1.2f, 2.2f); /* tiles */
    s.sky = rng_next(&seed) >> 16 & 1 ? 0 : 3;
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.energy = 0;
    s.beats = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.travel = fmodf(s.travel + (1.0f + 1.4f * s.energy) * dt, 2); /* tiles */
    s.sway = turn(s.sway, s.sway_rate * dt);
    s.since_beat += dt;
    if (audio->beat) {
        s.since_beat = 0;
        s.beats = (s.beats + 1) % 3000;
    }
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

/* Every other tile shines in some color, and with each beat a third of them get another one. */
static int tile_color(int across, int away)
{
    static const unsigned char lit[8] = {
        C64_PURPLE, C64_LIGHT_BLUE, C64_RED, C64_LIGHT_RED, C64_BLUE, C64_GREEN, C64_PURPLE,
        C64_ORANGE
    };
    static const unsigned char dark[4] = { C64_BLACK, C64_BLUE, C64_BLACK, C64_DARK_GREY };
    unsigned h = (unsigned)(across * 31 + away * 57 + 1000) * 2654435761u;

    h ^= h >> 15;
    if ((across + away) & 1)
        return dark[h >> 8 & 3];
    h = (h + (s.beats + (h >> 4) % 3) / 3) * 2246822519u;
    return lit[h >> 20 & 7];
}

/* The dance floor stands still under the feet. Its far tiles are too small to have a color each. */
static void draw_dance_floor(Framebuffer *fb)
{
    static unsigned char tiles[SCREEN_H][SCREEN_W / 2];
    int x, y;

    sky_draw(fb, fb_ramps[s.sky], HORIZON, s.energy, s.since_beat);
    memset(tiles, 0, sizeof tiles);
    for (y = HORIZON; y < SCREEN_H; y++) {
        float below = y - HORIZON + 6.0f, width = below * 0.55f;
        int away = (int)(130 / below);
        for (x = 0; x < SCREEN_W / 2; x++) {
            int across = (int)floorf((x * 2 + 1 - SCREEN_W / 2) / width + 0.5f), color;
            if (width < 9)
                color = (across + away) & 1 ? C64_BLACK : C64_BLUE;
            else
                color = tile_color(across, away);
            tiles[y][x] = (unsigned char)(color == C64_BLACK ? 0 : color + 1);
        }
    }
    multicolor_draw_colors(fb, tiles);
}

static void draw(Framebuffer *fb)
{
    static const unsigned char order[4] = { 1, 5, 3, 7 }; /* eighths */
    const unsigned char *ramp = fb_ramps[s.ramp];
    int y, x;

    if (dancing) {
        draw_dance_floor(fb);
        return;
    }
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
