/* A dancer with moves of the seventies. It foresees the next beat from the time between the last
** two, so each pose is reached right on the beat, and not some time after it.
**
** The body is made of round limbs. Poses say where hands and feet are; elbows and knees follow. */
#include "effect.h"
#include "dancer.h"
#include "space.h"
#include "sprite.h"
#include <string.h>

#define W (SCREEN_W / 2)        /* double-wide pixels, as in multicolor mode */
#define H SCREEN_H
#define TALL 76.0f              /* pixels for one unit; the dancer is 1.65 units tall */
#define THIGH 0.43f
#define SHIN 0.43f
#define UPPER_ARM 0.29f
#define FOREARM 0.27f
/* Seconds between beats. With faster ones only every other counts, until they are slow again: a
** tempo in between must not make it change its mind all the time. */
#define FAST 0.34f
#define SLOW 0.40f
#define LONGEST 1.2f

/* x to the right on the screen, y up from the floor, z towards us. [0] is what is on the left. */
typedef struct {
    float hip_x, hip_y, lean, bow;   /* lean, bow: how far the chest is to the side and in front */
    float tilt, sway;                /* the right shoulder and the right hip are higher */
    float yaw, head, at, knees;      /* turned; head to the side; place on the stage; knees apart */
    float hand[2][3], elbow[2];      /* elbow: 0 hangs down, 1 points up */
    float point[2];                  /* the finger is out */
    float foot[2][3];
} Pose;
#define NUMBERS (int)(sizeof(Pose) / sizeof(float))

typedef union { Pose p; float f[sizeof(Pose) / sizeof(float)]; } AnyPose;

enum { GROOVE, POINT_UP, ROLL, HIPS, ROBOT, CHICKEN, KNEES, STRUT, SPIN, SPLITS, MOVES };

#define DOWN_L { -.30f, .84f, .16f }
#define DOWN_R { .30f, .84f, .16f }
#define HIP_L { -.25f, .93f, .10f }
#define HIP_R { .25f, .93f, .10f }
#define FOOT_L { -.17f, .1f, 0 }
#define FOOT_R { .17f, .1f, 0 }

static const Pose groove[] = {
    { -.07f, .84f, -.04f, 0, .03f, -.03f, -.2f, -.03f, 0, .5f,
      { { -.36f, .98f, .22f }, { .20f, .94f, .26f } }, { 0, 0 }, { 0, 0 }, { { -.18f, .1f, 0 }, { .06f, .12f, .06f } } },
    { .07f, .84f, .04f, 0, -.03f, .03f, .2f, .03f, 0, .5f,
      { { -.20f, .94f, .26f }, { .36f, .98f, .22f } }, { 0, 0 }, { 0, 0 }, { { -.06f, .12f, .06f }, { .18f, .1f, 0 } } }
};
static const Pose point[] = {
    { -.07f, .84f, .05f, 0, .07f, -.05f, 0, .03f, 0, .5f,
      { HIP_L, { .62f, 1.86f, .05f } }, { 0, 0 }, { 0, 1 }, { { -.16f, .1f, 0 }, { .40f, .1f, .05f } } },
    { .06f, .79f, -.05f, .05f, -.05f, .05f, -.15f, -.04f, 0, .5f,
      { HIP_L, { -.20f, .84f, .28f } }, { 0, 0 }, { 0, 1 }, { { -.16f, .1f, 0 }, { .30f, .1f, .05f } } }
};
/* The hands go around each other, see hands_roll. Then one points away. */
static const Pose roll[] = {
    { -.08f, .80f, -.07f, .08f, -.03f, 0, -.15f, 0, 0, .5f,
      { { -.05f, 1.12f, .34f }, { .05f, 1.12f, .34f } }, { .3f, .3f }, { 0, 0 }, { { -.32f, .1f, 0 }, { .16f, .1f, 0 } } },
    { .08f, .80f, .07f, .08f, .03f, 0, .15f, 0, 0, .5f,
      { { -.05f, 1.12f, .34f }, { .05f, 1.12f, .34f } }, { .3f, .3f }, { 0, 0 }, { { -.16f, .1f, 0 }, { .32f, .1f, 0 } } },
    { -.08f, .80f, -.07f, .08f, -.03f, 0, -.15f, 0, 0, .5f,
      { { -.05f, 1.12f, .34f }, { .05f, 1.12f, .34f } }, { .3f, .3f }, { 0, 0 }, { { -.32f, .1f, 0 }, { .16f, .1f, 0 } } },
    { .12f, .82f, .10f, 0, .05f, .03f, .1f, .04f, 0, .5f,
      { HIP_L, { .74f, 1.52f, .1f } }, { 0, .2f }, { 0, 1 }, { { -.22f, .1f, 0 }, { .36f, .1f, 0 } } }
};
/* left, right, then twice to each side */
#define BUMP(side) { side * .13f, .81f, side * -.07f, 0, side * -.04f, side * .07f, side * -.12f, \
      side * -.03f, 0, .5f, { { -.25f + side * .10f, .93f, .10f }, { .25f + side * .10f, .93f, .10f } }, \
      { .1f, .1f }, { 0, 0 }, { { -.22f, .1f, 0 }, { .22f, .1f, 0 } } }
static const Pose hips[] = {
    BUMP(-1), BUMP(-.8f), BUMP(1), BUMP(.8f), BUMP(-1), BUMP(1), BUMP(-1), BUMP(1)
};
static const Pose robot[] = {
    { 0, .84f, 0, 0, 0, 0, .5f, -.03f, 0, .3f, /* one forearm up, the other one down */
      { { -.44f, 1.62f, .10f }, { .44f, 1.08f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, 0, 0, 0, 0, .5f, .05f, 0, .3f,
      { { -.44f, 1.62f, .10f }, { .44f, 1.08f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, 0, 0, 0, 0, -.5f, .05f, 0, .3f,
      { { -.44f, 1.62f, .10f }, { .44f, 1.08f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, 0, 0, 0, 0, -.5f, -.05f, 0, .3f,
      { { -.44f, 1.08f, .10f }, { .44f, 1.62f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, 0, .20f, 0, 0, 0, 0, 0, .3f, /* bows stiffly */
      { { -.20f, 1.05f, .42f }, { .20f, 1.05f, .42f } }, { .1f, .1f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, 0, 0, 0, 0, 0, 0, 0, .3f,
      { { -.20f, 1.25f, .42f }, { .20f, 1.05f, .42f } }, { .1f, .1f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, .10f, 0, .08f, 0, 0, .04f, 0, .3f, /* tips to the side */
      { { -.44f, 1.02f, .10f }, { .44f, 1.18f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } },
    { 0, .84f, -.10f, 0, -.08f, 0, 0, -.04f, 0, .3f,
      { { -.44f, 1.18f, .10f }, { .44f, 1.02f, .10f } }, { .5f, .5f }, { 0, 0 }, { FOOT_L, FOOT_R } }
};
/* Elbows flap, knees go out and in. */
#define FLAP(side, up, apart) { side * .05f, .76f, side * .05f, .10f, 0, 0, side * .1f, side * .03f, 0, \
      apart, { { -.21f, 1.22f, .16f }, { .21f, 1.22f, .16f } }, { up, up }, { 0, 0 }, \
      { { -.20f, .1f, 0 }, { .20f, .1f, 0 } } }
static const Pose chicken[] = {
    FLAP(-1, 1, 1.2f), FLAP(-1, 0, -.5f), FLAP(1, 1, 1.2f), FLAP(1, 0, -.5f)
};
static const Pose knees[] = {
    { .05f, .86f, .05f, 0, .04f, .05f, .1f, .03f, 0, .3f,
      { { -.40f, 1.86f, .02f }, { .44f, 1.86f, .02f } }, { .2f, .2f }, { 0, 0 }, { { -.12f, .34f, .22f }, { .08f, .1f, 0 } } },
    { 0, .77f, 0, .08f, 0, 0, 0, 0, 0, .7f,
      { { -.03f, 1.18f, .40f }, { .03f, 1.18f, .40f } }, { .3f, .3f }, { 0, 0 }, { { -.20f, .1f, 0 }, { .20f, .1f, 0 } } },
    { -.05f, .86f, -.05f, 0, -.04f, -.05f, -.1f, -.03f, 0, .3f,
      { { -.44f, 1.86f, .02f }, { .40f, 1.86f, .02f } }, { .2f, .2f }, { 0, 0 }, { { -.08f, .1f, 0 }, { .12f, .34f, .22f } } },
    { 0, .77f, 0, .08f, 0, 0, 0, 0, 0, .7f,
      { { -.03f, 1.18f, .40f }, { .03f, 1.18f, .40f } }, { .3f, .3f }, { 0, 0 }, { { -.20f, .1f, 0 }, { .20f, .1f, 0 } } }
};
/* Three steps across the stage and a clap. The foot that stands stays where it is, because it
** goes back as far as the body goes on. Half beats: the other foot passes it. */
#define STEP 0.46f
#define TURNED 1.15f
#define STRIDE (STEP * .5f * .913f) /* sine of TURNED, for half a step */
#define ON_L(at) { 0, .90f, 0, .03f, .03f, .04f, TURNED, 0, at, .15f, \
      { { -.27f, .95f, -.26f }, { .27f, 1.05f, .32f } }, { 0, 0 }, { 0, 0 }, \
      { { -.09f, .1f, STEP / 2 }, { .09f, .13f, -STEP / 2 } } }
#define ON_R(at) { 0, .90f, 0, .03f, -.03f, -.04f, TURNED, 0, at, .15f, \
      { { -.27f, 1.05f, .32f }, { .27f, .95f, -.26f } }, { 0, 0 }, { 0, 0 }, \
      { { -.09f, .13f, -STEP / 2 }, { .09f, .1f, STEP / 2 } } }
#define OVER_L(at) { 0, .94f, 0, .02f, 0, .02f, TURNED, 0, at, .15f, \
      { { -.29f, .92f, .02f }, { .29f, .92f, .08f } }, { 0, 0 }, { 0, 0 }, \
      { { -.09f, .1f, 0 }, { .09f, .26f, .05f } } }
#define OVER_R(at) { 0, .94f, 0, .02f, 0, -.02f, TURNED, 0, at, .15f, \
      { { -.29f, .92f, .08f }, { .29f, .92f, .02f } }, { 0, 0 }, { 0, 0 }, \
      { { -.09f, .26f, .05f }, { .09f, .1f, 0 } } }
static const Pose strut[] = {
    ON_L(-3 * STRIDE), OVER_L(-2 * STRIDE), ON_R(-1 * STRIDE), OVER_R(0),
    ON_L(1 * STRIDE), OVER_L(2 * STRIDE), ON_R(3 * STRIDE),
    { 0, .80f, 0, .06f, 0, 0, .5f, 0, 3 * STRIDE, .5f,
      { { -.03f, 1.25f, .40f }, { .03f, 1.25f, .40f } }, { .3f, .3f }, { 0, 0 }, { { -.18f, .1f, 0 }, { .18f, .1f, .05f } } }
};
#define TURNING(yaw) { 0, .87f, 0, 0, 0, 0, yaw, 0, 0, .2f, \
      { { .10f, 1.22f, .24f }, { -.10f, 1.16f, .26f } }, { 0, 0 }, { 0, 0 }, \
      { { -.07f, .13f, 0 }, { .07f, .16f, .03f } } }
#define STAR { 0, .74f, 0, 0, 0, 0, 0, 0, 0, .8f, \
      { { -.64f, 1.74f, .05f }, { .64f, 1.74f, .05f } }, { .2f, .2f }, { 0, 0 }, \
      { { -.40f, .1f, 0 }, { .40f, .1f, 0 } } }
static const Pose spin[] = {
    { 0, .78f, 0, .05f, 0, 0, -.5f, 0, 0, .5f, /* winds up */
      { { -.42f, 1.15f, .15f }, { .10f, 1.10f, .34f } }, { .3f, .3f }, { 0, 0 }, { { -.20f, .1f, 0 }, { .20f, .1f, 0 } } },
    TURNING(1.2f), TURNING(3.3f), TURNING(5.2f), STAR, STAR,
    { 0, .80f, 0, 0, 0, 0, 0, 0, 0, .6f,
      { HIP_L, HIP_R }, { 0, 0 }, { 0, 0 }, { { -.28f, .1f, 0 }, { .28f, .1f, 0 } } },
    STAR
};
static const Pose splits[] = {
    { 0, 1.02f, 0, 0, 0, 0, 0, 0, 0, .8f, /* jumps */
      { { -.50f, 1.98f, .02f }, { .50f, 1.98f, .02f } }, { .2f, .2f }, { 0, 0 }, { { -.26f, .30f, 0 }, { .26f, .30f, 0 } } },
    { 0, .24f, 0, 0, 0, 0, 0, 0, 0, .3f,
      { { -.62f, .92f, .05f }, { .62f, .92f, .05f } }, { .2f, .2f }, { 0, 0 }, { { -.90f, .1f, .02f }, { .90f, .1f, .02f } } },
    { 0, .24f, .06f, 0, .04f, 0, .2f, .04f, 0, .3f,
      { { -.28f, .34f, .20f }, { .56f, 1.24f, .05f } }, { 0, .2f }, { 0, 1 }, { { -.90f, .1f, .02f }, { .90f, .1f, .02f } } },
    { 0, .80f, 0, .05f, 0, 0, 0, 0, 0, .6f,
      { HIP_L, HIP_R }, { 0, 0 }, { 0, 0 }, { { -.24f, .1f, 0 }, { .24f, .1f, 0 } } }
};

/* hold: the part of each step that a pose stays. again: a second time, mirrored. */
#define KEYS(name) name, sizeof name / sizeof *name
static const struct {
    const Pose *key;
    int keys, per_beat, times;
    float hold;
    int stiff, again;
} moves[MOVES] = {
    { KEYS(groove), 1, 2, 0.1f, 0, 0 },
    { KEYS(point), 1, 2, 0.35f, 0, 1 },
    { KEYS(roll), 1, 1, 0.1f, 0, 1 },
    { KEYS(hips), 2, 1, 0.1f, 0, 1 },
    { KEYS(robot), 2, 1, 0.45f, 1, 1 },
    { KEYS(chicken), 2, 2, 0, 0, 1 },
    { KEYS(knees), 1, 2, 0.2f, 0, 0 },
    { KEYS(strut), 2, 1, 0, 1, 1 },
    { KEYS(spin), 2, 1, 0, 1, 0 },
    { KEYS(splits), 1, 1, 0.15f, 0, 0 }
};

enum { SHIRT, TROUSERS, SHOE, SKIN, HAIR, GLASSES, MATERIALS };
#define OUTFITS 5
static const unsigned char outfits[OUTFITS][3][3] = { /* shirt, trousers, shoes: dark to light */
    { { C64_LIGHT_BLUE, C64_CYAN, C64_WHITE }, { C64_BLUE, C64_LIGHT_BLUE, C64_CYAN },
      { C64_GREY, C64_LIGHT_GREY, C64_WHITE } },
    { { C64_GREY, C64_LIGHT_GREY, C64_WHITE }, { C64_GREY, C64_LIGHT_GREY, C64_WHITE },
      { C64_RED, C64_LIGHT_RED, C64_YELLOW } },
    { { C64_RED, C64_LIGHT_RED, C64_YELLOW }, { C64_BLUE, C64_PURPLE, C64_LIGHT_BLUE },
      { C64_GREY, C64_LIGHT_GREY, C64_WHITE } },
    { { C64_ORANGE, C64_YELLOW, C64_WHITE }, { C64_BROWN, C64_ORANGE, C64_YELLOW },
      { C64_GREY, C64_LIGHT_GREY, C64_WHITE } },
    { { C64_GREEN, C64_LIGHT_GREEN, C64_WHITE }, { C64_PURPLE, C64_LIGHT_RED, C64_LIGHT_GREY },
      { C64_ORANGE, C64_YELLOW, C64_WHITE } }
};
#define SKINS 3
static const unsigned char skins[SKINS][3] = {
    { C64_BROWN, C64_ORANGE, C64_ORANGE }, { C64_ORANGE, C64_LIGHT_RED, C64_LIGHT_RED },
    { C64_RED, C64_LIGHT_RED, C64_LIGHT_GREY }
};
#define HAIRS 3
static const unsigned char hairs[HAIRS][3] = {
    { C64_BROWN, C64_BROWN, C64_ORANGE }, { C64_DARK_GREY, C64_DARK_GREY, C64_GREY },
    { C64_RED, C64_RED, C64_ORANGE }
};

static struct {
    AnyPose from, to, shown;
    float phase, period;    /* since the last beat that counts, in beats; seconds per beat */
    float since_beat;       /* any beat */
    int half, skipped;      /* every other beat counts; this one did not */
    int step;               /* of this beat */
    int move, key, mirrored, times;
    float bass, energy, shine;
    float roll;             /* how much the hands go around each other, 0..1 */
    int lamps;
    int struck;             /* see dancer_struck */
    float missed;           /* see dancer_missed */
    int outfit, skin, hair;
    unsigned rng;
} s;
static int place;

void dancer_set_place(int p)
{
    place = p;
}

int dancer_move(void)
{
    return s.move;
}

int dancer_struck(void)
{
    return s.struck;
}

float dancer_missed(void)
{
    return s.missed;
}

static AnyPose mirror(const Pose *p)
{
    AnyPose out;
    int i, k;

    out.p = *p;
    out.p.hip_x = -p->hip_x;
    out.p.lean = -p->lean;
    out.p.tilt = -p->tilt;
    out.p.sway = -p->sway;
    out.p.yaw = -p->yaw;
    out.p.head = -p->head;
    out.p.at = -p->at;
    for (i = 0; i < 2; i++) {
        out.p.elbow[i] = p->elbow[1 - i];
        out.p.point[i] = p->point[1 - i];
        for (k = 0; k < 3; k++) {
            out.p.hand[i][k] = k ? p->hand[1 - i][k] : -p->hand[1 - i][k];
            out.p.foot[i][k] = k ? p->foot[1 - i][k] : -p->foot[1 - i][k];
        }
    }
    return out;
}

static AnyPose key_pose(void)
{
    AnyPose p;
    if (s.mirrored)
        return mirror(&moves[s.move].key[s.key]);
    p.p = moves[s.move].key[s.key];
    return p;
}

/* Another move, and in quiet music just a little swaying. */
static void choose_move(void)
{
    int last = s.move;

    if (s.energy < 0.3f)
        s.move = GROOVE;
    else
        s.move = (max(last, 1) + (int)(rng_next(&s.rng) >> 8) % (MOVES - 2)) % (MOVES - 1) + 1;
    s.mirrored = (int)(rng_next(&s.rng) >> 16 & 1);
    s.key = s.times = 0;
}

/* The pose that comes after the one that was just reached. */
static void next_pose(void)
{
    float turns;

    s.from = s.to;
    if (++s.key >= moves[s.move].keys) {
        s.key = 0;
        if (++s.times >= moves[s.move].times * (1 + moves[s.move].again))
            choose_move();
        else if (moves[s.move].again && s.times == moves[s.move].times)
            s.mirrored ^= 1;
    }
    s.to = key_pose();
    /* Turn the shorter way, so after a spin nothing turns back. */
    turns = floorf((s.from.p.yaw - s.to.p.yaw) / TAU + 0.5f);
    s.from.p.yaw -= turns * TAU;
}

static void init(unsigned seed)
{
    memset(&s, 0, sizeof s);
    rng_next(&seed);
    s.outfit = (int)(rng_next(&seed) >> 8) % OUTFITS;
    s.skin = (int)(rng_next(&seed) >> 8) % SKINS;
    s.hair = (int)(rng_next(&seed) >> 8) % HAIRS;
    s.rng = seed;
    s.energy = 0.6f;
    s.period = 0.5f;
    s.since_beat = 1;
    s.from.p = s.to.p = s.shown.p = groove[0];
    choose_move();
    s.to = key_pose();
}

/* How far the way to the next pose is done, after this part of the time. */
static float eased(float part)
{
    float hold = moves[s.move].hold, t = max(0, min((part - hold) / (1 - hold), 1));

    if (moves[s.move].stiff)
        return t;
    return 0.5f * t * t * (3 - 2 * t) + 0.5f * t * t; /* fast at the end: it lands on the beat */
}

static void show_pose(void)
{
    int per_beat = moves[s.move].per_beat, i;
    float part = eased(min(1, max(0, s.phase * per_beat - s.step)));

    for (i = 0; i < NUMBERS; i++)
        s.shown.f[i] = s.from.f[i] + (s.to.f[i] - s.from.f[i]) * part;
}

static void hear_beat(void)
{
    int i;

    if (s.since_beat < FAST)
        s.half = 1;
    else if (s.since_beat > SLOW)
        s.half = 0;
    if (s.half && !s.skipped) {
        s.skipped = 1;
        return;
    }
    if (s.phase * s.period > 0.25f && s.phase * s.period < LONGEST)
        s.period = max(s.phase * s.period, FAST);
    s.skipped = 0;
    show_pose();
    s.missed = 0;
    for (i = 0; i < 2; i++)
        s.missed = max(s.missed, TALL * hypotf(s.shown.p.hand[i][0] - s.to.p.hand[i][0],
                                               s.shown.p.hand[i][1] - s.to.p.hand[i][1]));
    s.to = s.shown; /* already there, if the beat came as foreseen */
    s.phase = 0;
    s.step = 0;
    s.lamps ^= 1;
    s.struck = (s.move == SPIN && s.key == 5) || (s.move == SPLITS && s.key == 1);
    next_pose();
}

static void update(float dt, const Audio *audio)
{
    float rolling;

    s.struck = 0;
    s.bass += (audio->bass - s.bass) * approach(dt, 0.15f);
    s.energy += (audio->energy - s.energy) * approach(dt, 0.8f);
    s.shine -= dt;
    s.phase += dt / s.period;
    s.since_beat += dt;
    if (audio->hit > 0)
        s.shine = 0.06f + 0.08f * audio->hit;
    if (audio->beat) {
        hear_beat();
        s.since_beat = 0;
    }
    /* The poses between beats. The one on the beat waits for it. */
    while (s.step + 1 < moves[s.move].per_beat && s.phase * moves[s.move].per_beat >= s.step + 1) {
        next_pose();
        s.step++;
    }
    show_pose();
    rolling = s.move == ROLL && s.key < 3 ? 1.0f : 0;
    s.roll += (rolling - s.roll) * approach(dt, 0.07f);
}

/* ---- the body ---- */

static Vec3 vec(float x, float y, float z)
{
    Vec3 v = { x, y, z };
    return v;
}

static Vec3 add(Vec3 a, Vec3 b, float times)
{
    return vec(a.x + b.x * times, a.y + b.y * times, a.z + b.z * times);
}

static float dot(Vec3 a, Vec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/* Where the elbow or knee is. Pulls the end closer if it is out of reach. */
static Vec3 joint(Vec3 start, Vec3 *end, float first, float second, Vec3 toward)
{
    Vec3 way = add(*end, start, -1), out;
    float length = sqrtf(dot(way, way)), most = first + second - 0.002f, along, aside, size;

    if (length > most) {
        *end = add(start, way, most / length);
        length = most;
        way = add(*end, start, -1);
    }
    length = max(length, 0.05f);
    way = add(vec(0, 0, 0), way, 1 / length);
    along = (first * first - second * second + length * length) / (2 * length);
    aside = sqrtf(max(0, first * first - along * along));
    out = add(toward, way, -dot(toward, way));
    size = sqrtf(max(dot(out, out), 1e-6f));
    return add(add(start, way, along), out, aside / size);
}

typedef struct {
    Vec3 a, b;
    float ra, rb;       /* how thick at each end */
    int material;
} Limb;
#define MOST_LIMBS 28

static Limb limbs[MOST_LIMBS];
static int limb_count;
static int ends[4];     /* the limbs that end in a hand or foot */

static void limb(Vec3 a, Vec3 b, float ra, float rb, int material)
{
    Limb *l = &limbs[limb_count++];
    l->a = a;
    l->b = b;
    l->ra = ra;
    l->rb = rb;
    l->material = material;
}

static void build(void)
{
    const Pose *p = &s.shown.p;
    /* On each beat the knees give way, the more the louder the bass. */
    float dip = (0.015f + 0.05f * s.bass) * (0.5f + 0.5f * cosf(TAU * min(s.phase, 1)));
    Vec3 hip = vec(p->hip_x, max(0.2f, p->hip_y - dip), 0);
    Vec3 chest = add(hip, vec(p->lean, 0.50f - 0.3f * fabsf(p->bow), p->bow), 1);
    Vec3 head = add(chest, vec(p->lean * 0.3f + p->head, 0.27f, 0.02f + p->bow * 0.3f), 1);
    Vec3 face = vec(p->head * 0.6f, 0, 0);
    int i;

    limb_count = 0;
    limb(add(hip, vec(0, 0.02f, 0), 1), add(chest, vec(0, -0.08f, 0), 1), 0.125f, 0.155f, SHIRT);
    limb(add(chest, vec(-0.20f, -p->tilt, 0), 1), add(chest, vec(0.20f, p->tilt, 0), 1), 0.075f,
         0.075f, SHIRT);
    limb(add(hip, vec(-0.095f, -p->sway, 0), 1), add(hip, vec(0.095f, p->sway, 0), 1), 0.105f,
         0.105f, TROUSERS);
    for (i = 0; i < 2; i++) {
        float side = i ? 1.0f : -1.0f, round = turn(0, s.phase * TAU * 1.5f) + (i ? TAU / 2 : 0);
        float up = p->elbow[i] * 2.0f - 0.93f;
        Vec3 from = add(hip, vec(side * 0.095f, side * p->sway, 0), 1);
        Vec3 foot = vec(p->foot[i][0], p->foot[i][1], p->foot[i][2]);
        Vec3 knee = joint(from, &foot, THIGH, SHIN, vec(side * p->knees, 0, 1));
        Vec3 hand = vec(p->hand[i][0], p->hand[i][1] - dip, p->hand[i][2]), elbow, on;
        limb(from, knee, 0.105f, 0.07f, TROUSERS);
        ends[2 + i] = limb_count;
        limb(knee, foot, 0.065f, 0.125f, TROUSERS);
        limb(add(foot, vec(0, -0.03f, 0.02f), 1), add(foot, vec(side * 0.07f, -0.05f, 0.13f), 1),
             0.05f, 0.045f, SHOE);

        hand.y += 0.13f * s.roll * sinf(round);
        hand.z += 0.11f * s.roll * cosf(round);
        from = add(chest, vec(side * 0.20f, side * p->tilt, 0), 1);
        elbow = joint(from, &hand, UPPER_ARM, FOREARM,
                      vec(side * (1 - 0.4f * fabsf(up)), up, -0.35f));
        limb(from, elbow, 0.068f, 0.055f, SHIRT);
        ends[i] = limb_count;
        limb(elbow, hand, 0.055f, 0.075f, SHIRT);
        on = add(hand, elbow, -1);
        on = add(vec(0, 0, 0), on, 1 / sqrtf(max(dot(on, on), 1e-6f)));
        limb(add(hand, on, 0.03f), add(hand, on, 0.09f), 0.05f, 0.045f, SKIN);
        if (p->point[i] > 0.5f)
            limb(add(hand, on, 0.09f), add(hand, on, 0.20f), 0.022f, 0.02f, SKIN);
    }
    limb(chest, head, 0.05f, 0.05f, SKIN);
    limb(add(head, vec(0, -0.07f, 0.05f), 1), add(add(head, vec(0, 0, 0.06f), 1), face, 1), 0.08f,
         0.105f, SKIN);
    limb(add(head, vec(0, 0.05f, -0.05f), 1), add(head, vec(0, 0.07f, -0.05f), 1), 0.185f, 0.185f,
         HAIR);
    limb(add(add(head, vec(-0.065f, 0, 0.13f), 1), face, 1),
         add(add(head, vec(0.065f, 0, 0.13f), 1), face, 1), 0.04f, 0.04f, GLASSES);
}

/* ---- drawing ---- */

typedef struct {
    unsigned char color[H][W];  /* color + 1, 0: nothing */
    signed char limb[H][W];
    float depth[H][W];
} Canvas;

static const struct { float middle, floor; } stage[DANCER_PLACES] = {
    { SCREEN_W / 2, 184 }, { SCREEN_W / 2, 189 }
};

static Vec3 on_screen(Vec3 v)
{
    float c = cosf(s.shown.p.yaw), n = sinf(s.shown.p.yaw);
    return vec(stage[place].middle + (v.x * c + v.z * n + s.shown.p.at) * TALL,
               stage[place].floor - v.y * TALL, (v.z * c - v.x * n) * TALL);
}

void dancer_places(float x[4], float y[4])
{
    int i;

    build();
    for (i = 0; i < 4; i++) {
        /* a hand is the end of a forearm, a foot of a shin */
        const Limb *l = &limbs[ends[i]];
        Vec3 at = on_screen(l->b);
        x[i] = at.x;
        y[i] = at.y;
    }
}

static void draw_limb(Canvas *out, const Limb *l, int index, const unsigned char *colors)
{
    static const unsigned char bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    Vec3 a = on_screen(l->a), b = on_screen(l->b);
    float ra = l->ra * TALL, rb = l->rb * TALL, most = max(ra, rb);
    float dx = b.x - a.x, dy = b.y - a.y, length = max(dx * dx + dy * dy, 0.001f);
    int x0 = max(0, (int)((min(a.x, b.x) - most) / 2)), y0 = max(0, (int)(min(a.y, b.y) - most));
    int x1 = min(W - 1, (int)((max(a.x, b.x) + most) / 2)), y1 = min(H - 1, (int)(max(a.y, b.y) + most));
    int x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            float px = 2 * x + 1 - a.x, py = y + 0.5f - a.y;
            float along = max(0, min((px * dx + py * dy) / length, 1)), r = ra + (rb - ra) * along;
            float nx = px - along * dx, ny = py - along * dy, rest = r * r - nx * nx - ny * ny;
            float nz, z, light;
            int step;
            if (rest <= 0)
                continue;
            nz = sqrtf(rest);
            z = a.z + along * (b.z - a.z) + nz;
            if (out->color[y][x] && z <= out->depth[y][x])
                continue;
            light = max(0, (-0.45f * nx - 0.7f * ny + 0.55f * nz) / r);
            light = light * 2.3f + (bayer[y & 3][x & 3] / 16.0f - 0.5f) * 0.75f + 0.35f;
            step = max(0, min((int)light, 2));
            out->color[y][x] = (unsigned char)(colors[step] + 1);
            out->limb[y][x] = (signed char)index;
            out->depth[y][x] = z;
        }
}

/* A dark seam where one limb passes in front of another, and around the whole body, so it stands
** out from whatever is behind it. */
static void draw_seams(Canvas *c)
{
    static unsigned char seam[H][W];
    static const signed char next[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    int x, y, i;

    memset(seam, 0, sizeof seam);
    for (y = 1; y < H - 1; y++)
        for (x = 1; x < W - 1; x++)
            for (i = 0; i < 4; i++) {
                int v = y + next[i][1], u = x + next[i][0];
                if (c->limb[v][u] && (!c->limb[y][x] || (c->limb[v][u] != c->limb[y][x]
                                      && c->depth[v][u] - c->depth[y][x] > 0.1f * TALL)))
                    seam[y][x] = 1;
            }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            if (seam[y][x])
                c->color[y][x] = C64_BLACK + 1;
}

static void put(Canvas *c, int x, int y, int color)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        c->color[y][x] = (unsigned char)(color + 1);
}

#define PODIUM_TOP 174
#define PODIUM_EDGE 188
#define LAMP 4                  /* double-wide pixels: one 8x8 cell */

/* A low stage with a row of lamps that swap on each beat. */
static void draw_podium(Canvas *c)
{
    int x, y;

    for (y = PODIUM_TOP; y < H; y++) {
        int half = y < PODIUM_EDGE ? 42 + (y - PODIUM_TOP) * 14 / (PODIUM_EDGE - PODIUM_TOP) : 56;
        for (x = W / 2 - half; x < W / 2 + half; x++) {
            int color = C64_DARK_GREY, in = x % LAMP;
            if (y < PODIUM_EDGE)
                color = y == PODIUM_TOP || (x + y) % 2 ? C64_GREY : C64_DARK_GREY;
            else if (y == PODIUM_EDGE)
                color = C64_LIGHT_GREY;
            else if (y >= 192 && in >= 1 && in <= 2 && y % 8 >= 1 && y % 8 <= 5)
                color = s.shine > 0 ? C64_WHITE
                      : (x / LAMP + s.lamps) % 2 ? C64_YELLOW : C64_RED;
            put(c, x, y, color);
        }
    }
}

static void draw_shadow(Canvas *c)
{
    const Pose *p = &s.shown.p;
    float left = on_screen(vec(p->foot[0][0], 0, p->foot[0][2])).x;
    float right = on_screen(vec(p->foot[1][0], 0, p->foot[1][2])).x;
    float middle = (left + right) / 4, wide = fabsf(right - left) / 4 + 9;
    int x, y;

    for (y = -5; y <= 5; y++)
        for (x = (int)(middle - wide); x <= middle + wide; x++) {
            float dx = (x + 0.5f - middle) / wide, dy = y / 5.5f;
            if (dx * dx + dy * dy < 1 && (x + y) % 2)
                put(c, x, (int)stage[place].floor - 2 + y, C64_BLACK);
        }
}

static void draw(Framebuffer *fb)
{
    static Canvas now;
    const unsigned char *colors[MATERIALS];
    static const unsigned char shades[3] = { C64_CYAN, C64_WHITE, C64_WHITE };
    int i;

    for (i = 0; i < 3; i++)
        colors[i] = outfits[s.outfit][i];
    colors[SKIN] = skins[s.skin];
    colors[HAIR] = hairs[s.hair];
    colors[GLASSES] = shades;
    memset(&now, 0, sizeof now);
    build();
    for (i = 0; i < limb_count; i++)
        draw_limb(&now, &limbs[i], i + 1, colors[limbs[i].material]);
    draw_seams(&now);
    {   /* what is under the feet goes behind them */
        static Canvas under;
        int x, y;
        memset(&under, 0, sizeof under);
        if (place == DANCER_PODIUM)
            draw_podium(&under);
        draw_shadow(&under);
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++)
                if (!now.color[y][x])
                    now.color[y][x] = under.color[y][x];
    }
    multicolor_draw_colors(fb, now.color);
    if (s.shine > 0) { /* the glasses glint, and so do the lamps */
        static const unsigned char white[3] = { C64_WHITE, C64_WHITE, C64_WHITE };
        Vec3 at = on_screen(limbs[limb_count - 1].b);
        if (cosf(s.shown.p.yaw) > 0)
            sprite_draw(fb, s.shine > 0.05f ? &sprite_star_big : &sprite_star_medium,
                        (int)at.x - 12, (int)at.y - 10, white, 0);
    }
}

const Effect fx_dancer = { "dancer", init, update, draw };
