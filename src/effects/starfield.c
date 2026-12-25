/* Stars in three depths, made of sprites. Reusing sprites further down the screen
** gives 36 stars, but no raster line ever needs more than 8. */
#include "effect.h"
#include "sprite.h"

#define ROWS 9
#define PER_ROW 4
#define ROW_H 22
#define TRACK (SCREEN_W + SPRITE_W) /* distance until a star comes round again */

static struct {
    struct { float x; int y, depth; } star[ROWS * PER_ROW];
    float energy, flash, twinkle;
    int direction, which;
} s;

static void init(unsigned seed)
{
    int i;

    for (i = 0; i < ROWS * PER_ROW; i++) {
        s.star[i].x = rng_range(&seed, 0, TRACK);
        s.star[i].y = i / PER_ROW * ROW_H + (int)rng_range(&seed, -8, 9);
        s.star[i].depth = i % PER_ROW == 0 ? 2 : i % PER_ROW == 1 ? 1 : 0;
    }
    s.direction = rng_next(&seed) & 1 ? 1 : -1;
    s.energy = s.flash = s.twinkle = 0;
    s.which = 0;
}

static void update(float dt, const Audio *audio)
{
    static const float speed[3] = { 25, 60, 125 }; /* pixels per second */
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    for (i = 0; i < ROWS * PER_ROW; i++) {
        float x = s.star[i].x
                + s.direction * speed[s.star[i].depth] * (0.5f + 1.3f * s.energy) * dt;
        s.star[i].x = x < 0 ? x + TRACK : x >= TRACK ? x - TRACK : x;
    }
    s.flash = audio->beat ? 0.12f : s.flash - dt;
    s.twinkle -= dt;
    if (audio->hit > 0) {
        s.twinkle = 0.08f + 0.12f * audio->hit;
        s.which = (s.which + 1) % 3;
    }
}

static void draw(Framebuffer *fb)
{
    static const Sprite *const shape[4] = {
        &sprite_star_small, &sprite_star_small, &sprite_star_medium, &sprite_star_big
    };
    static const unsigned char color[3] = { C64_GREY, C64_LIGHT_GREY, C64_WHITE };
    int i;

    for (i = 0; i < ROWS * PER_ROW; i++) {
        int depth = s.star[i].depth;
        /* On a treble hit, a third of the distant stars twinkle. */
        int twinkles = depth == 0 && s.twinkle > 0 && (i / 2 + s.which) % 3 == 0;
        unsigned char colors[3];
        colors[0] = colors[1] = colors[2] = twinkles ? C64_WHITE : color[depth];
        /* On a beat the nearer stars flare up. */
        sprite_draw(fb, twinkles ? &sprite_star_medium : shape[depth + (s.flash > 0 && depth > 0)],
                    (int)floorf(s.star[i].x) - SPRITE_W, s.star[i].y, colors, 0);
    }
}

const Effect fx_starfield = { "starfield", init, update, draw };
