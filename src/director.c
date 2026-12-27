#include "director.h"
#include "effects/effect.h"
#include "transition.h"
#include <string.h>

/* What the director can do, and how much it likes to. An effect that fits with few others needs a
** larger number to be shown as often. */
static const struct { int layer, effect; float weight; } options[] = {
    { LAYER_BACKGROUND, BACKGROUND_RASTER, 1 }, { LAYER_BACKGROUND, BACKGROUND_PLASMA, 4.1f },
    { LAYER_BACKGROUND, BACKGROUND_LANDSCAPE, 3.5f }, { LAYER_BACKGROUND, BACKGROUND_ROTOZOOM, 44 },
    { LAYER_BACKGROUND, BACKGROUND_TUNNEL, 2.6f }, { LAYER_BACKGROUND, BACKGROUND_KALEIDO, 13.5f },
    { LAYER_BACKGROUND, BACKGROUND_FLOOR, 1.1f }, { LAYER_BACKGROUND, BACKGROUND_FIRE, 1.05f },
    { LAYER_BACKGROUND, BACKGROUND_GLOW, 3 },
    { LAYER_BACKGROUND, BACKGROUND_CHARS, 13.5f }, { LAYER_BACKGROUND, BACKGROUND_CITY, 3.2f },
    { LAYER_BACKGROUND, BACKGROUND_DOTS, 21 }, { LAYER_BACKGROUND, BACKGROUND_MOIRE, 39 },
    { LAYER_BACKGROUND, BACKGROUND_WORMHOLE, 12 }, { LAYER_BACKGROUND, BACKGROUND_FIREWORKS, 5.6f },
    { LAYER_BACKGROUND, BACKGROUND_MAZE, 3.6f },
    { LAYER_MAIN, MAIN_CHAIN, 2 }, { LAYER_MAIN, MAIN_STARFIELD, 5.9f },
    { LAYER_MAIN, MAIN_VECTOR, 55 }, { LAYER_MAIN, MAIN_SPHERE, 55 },
    { LAYER_MAIN, MAIN_TWISTER, 1.4f }, { LAYER_MAIN, MAIN_KEFRENS, 3.4f }, { LAYER_MAIN, MAIN_BORDER, 0.8f },
    { LAYER_MAIN, MAIN_SOLID, 62 }, { LAYER_MAIN, MAIN_KNOT, 4.6f }, { LAYER_MAIN, MAIN_DISCO, 3.9f },
    { LAYER_MAIN, MAIN_DANCER, 7 },
    { LAYER_MAIN, -1, 1 },
    { LAYER_TEXT, -1, 0.7f }, { LAYER_TEXT, TEXT_SINE, 3 }, { LAYER_TEXT, TEXT_DYCP, 3 },
    { LAYER_TEXT, TEXT_BIG, 3 },
    { LAYER_SCOPE, -1, 4 }, { LAYER_SCOPE, 0, 33 },
    { LAYER_SHIFTER, -1, 3 }, { LAYER_SHIFTER, 0, 1.5f }
};
#define OPTIONS (int)(sizeof options / sizeof *options)

static struct {
    unsigned rng;
    int age[OPTIONS];   /* changes since the option was last shown */
    int last_layer;
    int paused, now;    /* now: change at the next opportunity */
    int phrase, beats;  /* beats until a change, and how many have passed */
    float timer;        /* seconds until a change without a clear beat */
    float since_change, since_tear;
    float fast, slow;   /* loudness over a short and a long time */
    int calm;           /* it was not loud lately, so a jump may come */
} s;

static unsigned allowed_effects[LAYER_COUNT] = { ~0u, ~0u, ~0u, ~0u, ~0u };

int director_allows(int layer, int effect)
{
    return effect < 0 || allowed_effects[layer] >> effect & 1;
}

/* Which main effects go in front of each background, as bits. NONE: it may stand alone. */
#define BIT(effect) (1 << ((effect) + 1))
#define NONE BIT(-1)
#define SOLID (BIT(MAIN_CHAIN) | BIT(MAIN_TWISTER) | BIT(MAIN_BORDER))
#define RIBBON BIT(MAIN_KEFRENS) /* covers the lower part of the screen */
#define KNOT BIT(MAIN_KNOT)
#define DISCO BIT(MAIN_DISCO) /* its light gets lost in full-screen patterns, and it is no dot */
#define DANCER BIT(MAIN_DANCER) /* has a dark outline, so it stands out from most */
#define THIN (BIT(MAIN_VECTOR) | BIT(MAIN_SPHERE)) /* gets lost in full-screen patterns */
static const int fitting[BACKGROUNDS] = {
    SOLID | RIBBON | BIT(MAIN_SOLID) | KNOT | BIT(MAIN_STARFIELD) | THIN | DISCO | DANCER, /* raster bars */
    SOLID | RIBBON | BIT(MAIN_STARFIELD) | DANCER, /* plasma */
    SOLID | BIT(MAIN_SOLID) | KNOT | DISCO | DANCER | NONE, /* landscape: has lines of its own */
    SOLID | NONE,                        /* rotozoomer */
    SOLID | RIBBON | KNOT | BIT(MAIN_STARFIELD) | DISCO | DANCER | NONE, /* tunnel */
    SOLID | RIBBON | NONE,               /* kaleidoscope */
    SOLID | BIT(MAIN_SOLID) | KNOT | THIN | DISCO | DANCER | NONE, /* checkerboard floor */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | BIT(MAIN_SOLID) | KNOT | THIN | DISCO | DANCER | NONE, /* fire */
    SOLID | RIBBON | BIT(MAIN_STARFIELD) | DISCO | DANCER | NONE, /* glow trails */
    SOLID | RIBBON | NONE,               /* character plasma */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | THIN | DISCO | DANCER | NONE, /* night city: the others would hide it */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | KNOT | NONE, /* dot tunnel: other dots would get lost */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | NONE, /* interference circles: busy enough */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | KNOT | DISCO | NONE, /* wormhole: solid shapes would hide the star */
    BIT(MAIN_CHAIN) | BIT(MAIN_BORDER) | BIT(MAIN_SOLID) | KNOT | DANCER | NONE,
    /* fireworks: other dots would get lost, and the light of the disco ball needs a wall */
    SOLID | BIT(MAIN_SOLID) | KNOT | DISCO | DANCER | NONE /* maze: has lines of its own */
};

int director_allow(const unsigned effects[LAYER_COUNT])
{
    int layer, is_new = 0;

    for (layer = 0; layer < LAYER_COUNT; layer++) {
        is_new |= allowed_effects[layer] != effects[layer];
        allowed_effects[layer] = effects[layer];
    }
    return is_new;
}

int director_fits(const int layers[LAYER_COUNT])
{
    int background = layers[LAYER_BACKGROUND], main = layers[LAYER_MAIN];

    /* The chain goes with everything, so it leads from any pair to any other. Without
    ** it, each background may stand alone, or some effects could never be reached. */
    if (background >= 0 && !(fitting[background] & BIT(main))
        && !(main < 0 && !director_allows(LAYER_MAIN, MAIN_CHAIN)))
        return 0;
    /* Line bending moves the screen but not the border, so it would cut these in two. */
    if (main == MAIN_BORDER && layers[LAYER_SHIFTER] >= 0)
        return 0;
    /* The rotozoomer hides them anyway, and its text never changes, so from there the city could
    ** not follow. The big letters cover the lower third, where the city has its water and the
    ** fireworks have their fountains. Over the floor and the fire, the thin objects are smaller and
    ** further up. */
    if (layers[LAYER_TEXT] == TEXT_BIG
        && (layers[LAYER_SCOPE] >= 0 || background == BACKGROUND_CITY
            || background == BACKGROUND_ROTOZOOM || background == BACKGROUND_FIREWORKS
            || main == MAIN_SOLID || main == MAIN_KNOT
            || main == MAIN_DANCER
            || ((main == MAIN_VECTOR || main == MAIN_SPHERE) && background != BACKGROUND_FLOOR
                && background != BACKGROUND_FIRE)))
        return 0;
    /* The oscilloscope needs a simple picture. */
    return layers[LAYER_SCOPE] < 0
        || ((background == BACKGROUND_RASTER || background == BACKGROUND_PLASMA
             || background == BACKGROUND_TUNNEL || background == BACKGROUND_FIRE
             || background == BACKGROUND_GLOW)
            && (main == MAIN_CHAIN || main == MAIN_STARFIELD || main == -1));
}

static void plan_next(void)
{
    s.phrase = rng_next(&s.rng) >> 16 & 1 ? 16 : 32;
    s.timer = rng_range(&s.rng, 15, 20);
    s.since_change = 0;
    s.beats = 0;
}

void director_restart_phrase(void)
{
    s.since_change = 0;
    s.beats = 0;
    s.fast = s.slow = 1; /* the music's return is no jump */
}

void director_start(unsigned seed, int layers[LAYER_COUNT])
{
    int paused = s.paused, i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.paused = paused;
    s.last_layer = -1;
    s.since_tear = 100;
    layers[LAYER_TEXT] = (rng_next(&s.rng) >> 8) % TEXTS;
    for (i = 0; i < TEXTS && !director_allows(LAYER_TEXT, layers[LAYER_TEXT]); i++)
        layers[LAYER_TEXT] = (layers[LAYER_TEXT] + 1) % TEXTS;
    if (i == TEXTS)
        layers[LAYER_TEXT] = -1;
    layers[LAYER_SCOPE] = layers[LAYER_SHIFTER] = -1;
    /* There may be no pair at all, or none for this text, so this must end by itself. */
    for (i = 0; i < 2000; i++) {
        if (i == 1000)
            layers[LAYER_TEXT] = -1;
        layers[LAYER_BACKGROUND] = (rng_next(&s.rng) >> 8) % BACKGROUNDS;
        layers[LAYER_MAIN] = (rng_next(&s.rng) >> 8) % MAINS;
        if (director_allows(LAYER_BACKGROUND, layers[LAYER_BACKGROUND])
            && director_allows(LAYER_MAIN, layers[LAYER_MAIN]) && director_fits(layers))
            break;
    }
    if (i == 2000) {
        layers[LAYER_MAIN] = -1;
        for (i = 1; i < BACKGROUNDS && !director_allows(LAYER_BACKGROUND, layers[LAYER_BACKGROUND]);
             i++)
            layers[LAYER_BACKGROUND] = (layers[LAYER_BACKGROUND] + 1) % BACKGROUNDS;
    }
    plan_next();
    director_restart_phrase();
}

void director_pause(void)
{
    s.paused = 1;
}

void director_go(void)
{
    s.paused = 0;
    s.now = 1;
}

static int allowed(const int layers[LAYER_COUNT], int option)
{
    int next[LAYER_COUNT];

    if (options[option].layer == s.last_layer
        || !director_allows(options[option].layer, options[option].effect))
        return 0;
    /* Someone has chosen none by hand, so that comes first. */
    if (layers[LAYER_BACKGROUND] < 0 && options[option].layer != LAYER_BACKGROUND)
        return 0;
    /* The rotozoomer hides the text, so nobody would see that it changes. */
    if (options[option].layer == LAYER_TEXT
        && layers[LAYER_BACKGROUND] == BACKGROUND_ROTOZOOM)
        return 0;
    memcpy(next, layers, sizeof next);
    next[options[option].layer] = options[option].effect;
    return director_fits(next);
}

/* A random option for another layer than last time. What has not been seen for long
** gets more likely, so nothing is left out. */
static void choose(const int layers[LAYER_COUNT], Decision *out)
{
    float weight[OPTIONS], total = 0, at;
    int i, tries, pick = -1;

    for (i = 0; i < OPTIONS; i++)
        s.age[i] = layers[options[i].layer] == options[i].effect ? 0 : s.age[i] + 1;
    for (tries = 0; tries < 2 && total <= 0; tries++) {
        if (tries)
            s.last_layer = -1; /* few effects are allowed: the same layer again */
        for (i = 0; i < OPTIONS; i++) {
            weight[i] = allowed(layers, i) ? options[i].weight * s.age[i] : 0;
            total += weight[i];
        }
    }
    at = rng_range(&s.rng, 0, total);
    for (i = 0; i < OPTIONS; i++) {
        if (weight[i] <= 0)
            continue;
        pick = i;
        if ((at -= weight[i]) < 0)
            break;
    }
    if (pick < 0)
        return;
    out->change = 1;
    out->layer = s.last_layer = options[pick].layer;
    out->effect = options[pick].effect;
    out->transition = (int)(rng_next(&s.rng) >> 8) % TRANSITION_COUNT;
    out->seed = rng_next(&s.rng);
}

/* 1 when the music suddenly gets much louder than it was. */
static int jump(float dt, const Audio *a)
{
    s.fast += (a->energy - s.fast) * approach(dt, 0.35f);
    s.slow += (a->energy - s.slow) * approach(dt, 4.0f);
    if (s.fast < s.slow + 0.1f)
        s.calm = 1;
    if (!s.calm || s.fast < s.slow + 0.35f)
        return 0;
    s.calm = 0;
    return 1;
}

void director_update(float dt, const Audio *audio, const BeatClock *clock,
                     const int layers[LAYER_COUNT], Decision *out)
{
    int due;

    memset(out, 0, sizeof *out);
    s.since_change += dt;
    s.since_tear += dt;
    if (jump(dt, audio)) {
        if (s.since_tear > 4) {
            out->tear = 1;
            out->seed = rng_next(&s.rng);
            s.since_tear = 0;
        }
        s.beats = 0; /* a new part of the song starts here */
        due = 1;
    } else if (clock->locked) {
        if (clock->beat && clock->count == 1)
            s.beats = 0; /* it has just locked */
        s.beats += clock->beat;
        due = clock->beat && s.beats >= s.phrase && s.beats % 16 == 0;
    } else {
        due = s.since_change >= s.timer;
    }
    if (s.paused || !(s.now || (due && s.since_change >= MIN_CHANGE_GAP)))
        return;
    s.now = 0;
    choose(layers, out);
    plan_next();
}
