/* Fireworks at night, and two fountains of sparks. A rocket starts some beats early, so that it
** bursts right on a beat.
**
** Nothing is moved step by step: where a star is follows from its age, so its glowing trail is
** just the same star a little younger. */
#include "effect.h"
#include "fireworks.h"
#include "space.h"
#include <string.h>

#define BURSTS 10
#define ROCKETS 8
#define DRAG 1.9f               /* how the air slows the stars down, per second */
#define FLIGHT 0.6f             /* seconds that a rocket needs at least */
#define PATIENCE 0.3f           /* seconds that it waits for a late beat */
#define NO_BEAT 2.0f            /* seconds without beats until a clock takes over */
#define VOLLEY_BEATS 16
#define VOLLEY_AT 8
#define VOLLEY 4
#define LARGE 90.0f             /* speed of a large burst */
#define MOST_LARGE 3            /* at once, or the older ones become patchy. The salute is extra. */
#define CALM 0.3f               /* energy below which the music is quiet */
#define CRACKLE_SECONDS 0.22f

/* The fountains */
#define TICK 0.01f              /* seconds from spark to spark */
#define SPARKS 160
#define WEIGHT 230.0f           /* pixels per second squared */
#define GROUND 199

#define STARS 28

enum { BALL, RING, STAR, HEART, WILLOW, SALUTE };

#define SETS 6
#define SHADES 4
static const unsigned char sets[SETS][SHADES] = { /* white-hot, burning, fading, nearly out */
    { C64_WHITE, C64_YELLOW, C64_LIGHT_RED, C64_RED },
    { C64_WHITE, C64_CYAN, C64_LIGHT_BLUE, C64_BLUE },
    { C64_WHITE, C64_LIGHT_GREEN, C64_GREEN, C64_DARK_GREY },
    { C64_WHITE, C64_LIGHT_RED, C64_PURPLE, C64_BLUE },
    { C64_WHITE, C64_LIGHT_GREY, C64_GREY, C64_DARK_GREY },
    { C64_WHITE, C64_YELLOW, C64_ORANGE, C64_BROWN }
};
#define GOLD 5

typedef struct {
    int kind, set, on;
    float x, y, speed, age, life;
    unsigned seed;
} Burst;

typedef struct {
    Burst load;                 /* what it carries, and where to */
    int on, beats, passed;      /* beats: how many it flies, 0: by the clock */
    float from, flown, seconds; /* flown: 0..1 */
} Rocket;

static struct {
    Burst burst[BURSTS];
    Rocket rocket[ROCKETS];
    float phase, period, since_beat, since_start; /* phase: seconds since the last beat */
    int count, planned;         /* beats so far, and those that have their rockets */
    float bass, energy, surge;
    float crackle, since_hit;
    unsigned hits;
    float thrown[SPARKS], waiting; /* the speed of each spark, a ring */
    unsigned ticks;
    int side, bursts;
    float last_x, missed;
    int star[STARS];
    unsigned rng;
} s;
static int crowded;

void fireworks_set_crowded(int on)
{
    crowded = on;
}

float fireworks_missed(void)
{
    return s.missed;
}

int fireworks_bursts(void)
{
    return s.bursts;
}

/* The large bursts that will be in the sky so many seconds from now. Those that have nearly faded
** do not count. */
static int large_in(float seconds)
{
    int i, n = 0;
    for (i = 0; i < BURSTS; i++)
        n += s.burst[i].on && s.burst[i].kind != SALUTE && s.burst[i].speed >= LARGE
          && s.burst[i].age + seconds < 0.85f * s.burst[i].life;
    for (i = 0; i < ROCKETS && seconds > 0; i++)
        n += s.rocket[i].on && s.rocket[i].load.speed >= LARGE;
    return n;
}

int fireworks_large(void)
{
    return large_in(0);
}

static float trail_of(const Burst *b)
{
    return b->kind == WILLOW ? 0.75f : 0.28f; /* seconds */
}

/* Always the same number for the same star, 0..1. */
static float chance(unsigned seed, unsigned i)
{
    unsigned x = seed + i * 2654435761u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    x *= 3266489917u;
    x ^= x >> 16;
    return (float)(x >> 8) / 16777216.0f;
}

/* ---- rockets and bursts ---- */

static void explode(const Burst *what)
{
    int i, pick = 0;

    for (i = 0; i < BURSTS; i++) { /* a free place, or the oldest */
        if (!s.burst[i].on) {
            pick = i;
            break;
        }
        if (s.burst[i].age > s.burst[pick].age)
            pick = i;
    }
    s.burst[pick] = *what;
    s.burst[pick].on = 1;
    s.burst[pick].age = 0;
    s.bursts++;
}

/* A burst with the size that fits the music, at x or, if that is 0, at a good place. */
static Burst make_burst(float x, float size)
{
    Burst b = {0};
    float dice = rng_range(&s.rng, 0, 1);

    b.kind = dice < 0.58f ? BALL : dice < 0.76f ? RING : dice < 0.90f ? WILLOW
           : dice < 0.95f ? STAR : HEART;
    b.set = (int)(rng_next(&s.rng) >> 8) % SETS;
    b.seed = rng_next(&s.rng);
    b.speed = size * (s.energy < CALM ? 70 : 85 + 85 * s.energy);
    b.y = rng_range(&s.rng, 44, 76);
    b.life = 1.7f;
    if (b.kind == WILLOW) {
        b.set = GOLD;
        b.life = 2.3f;
        b.y -= 8;
    }
    if (x <= 0) {
        s.side ^= 1;
        x = crowded ? (s.side ? rng_range(&s.rng, 48, 88) : rng_range(&s.rng, 232, 272))
                    : (s.side ? rng_range(&s.rng, 60, 145) : rng_range(&s.rng, 175, 260));
        if (!crowded && fabsf(x - s.last_x) < 60)
            x += x < s.last_x ? -35.0f : 35.0f;
        s.last_x = x;
    }
    b.x = x;
    return b;
}

static void launch(Burst load, int beats, float seconds)
{
    int i;

    for (i = 0; i < ROCKETS; i++)
        if (!s.rocket[i].on) {
            Rocket *r = &s.rocket[i];
            memset(r, 0, sizeof *r);
            r->load = load;
            r->on = 1;
            r->beats = beats;
            r->seconds = seconds;
            r->from = SCREEN_W / 2 + (load.x - SCREEN_W / 2) * rng_range(&s.rng, 0.7f, 0.95f);
            return;
        }
}

/* Where a rocket is after this part of its flight. */
static void on_way(const Rocket *r, float part, float *x, float *y)
{
    float left = 1 - part;
    *x = r->from + (r->load.x - r->from) * part + 2 * sinf(part * 14 + r->from) * left;
    *y = GROUND - (GROUND - r->load.y) * (1 - left * left);
}

static void burst_rocket(Rocket *r)
{
    float x, y;

    on_way(r, r->flown, &x, &y);
    s.missed = hypotf(x - r->load.x, y - r->load.y);
    r->load.x = x; /* where it really is, so nothing jumps */
    r->load.y = y;
    if (r->load.speed >= LARGE && large_in(0) >= MOST_LARGE)
        r->load.speed = LARGE * 0.9f; /* the beats came sooner than planned */
    explode(&r->load);
    r->on = 0;
}

/* Seconds between two single bursts. */
static float pause(void)
{
    return s.energy < CALM ? 2.4f : 1.1f - 0.4f * s.energy;
}

/* What is to burst on this beat. */
static void plan(int beat, int in_beats)
{
    int i, every = 1, place = beat % VOLLEY_BEATS - VOLLEY_AT;

    while (every < 8 && every * s.period < pause())
        every *= 2;
    if (place == 0 && s.energy >= CALM) {
        for (i = 0; i < VOLLEY; i++)
            launch(make_burst(44 + 77.3f * i, 0.52f), in_beats, 0);
    } else if (beat % every == 0 && (abs(place) > 1 || s.energy < CALM)) {
        launch(make_burst(0, large_in(in_beats * s.period) < MOST_LARGE ? 1 : 0.5f), in_beats, 0);
    } else if (abs(place) > 1 && s.energy > 0.4f && beat % every == every / 2) {
        launch(make_burst(0, 0.5f), in_beats, 0); /* a small one in between */
    }
}

static void hear_beat(void)
{
    int i, flight = 1;

    if (s.phase > 0.25f && s.phase < 1.5f)
        s.period = s.phase;
    s.phase = 0;
    s.surge = 1;
    s.count++;
    for (i = 0; i < ROCKETS; i++)
        if (s.rocket[i].on && s.rocket[i].beats && ++s.rocket[i].passed >= s.rocket[i].beats)
            burst_rocket(&s.rocket[i]);
    while (flight * s.period < FLIGHT)
        flight++;
    for (s.planned = max(s.planned, s.count); s.planned < s.count + flight; s.planned++)
        plan(s.planned + 1, s.planned + 1 - s.count);
}

void fireworks_salute(void)
{
    Burst b = make_burst(SCREEN_W / 2, 1);

    b.kind = SALUTE;
    b.y = 84;
    b.speed = 250;
    explode(&b);
}

static void init(unsigned seed)
{
    Burst first;
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.energy = 0.5f;
    s.bass = 0.4f;
    s.period = 0.5f;
    s.side = (int)(rng_next(&s.rng) >> 16 & 1);
    s.since_hit = 10;
    s.last_x = -100;
    for (i = 0; i < SPARKS; i++)
        s.thrown[i] = 160;
    s.ticks = SPARKS;
    for (i = 0; i < STARS; i++)
        s.star[i] = (int)(rng_next(&s.rng) >> 8) % (SCREEN_W * 130);
    first = make_burst(0, 0.8f); /* it has begun already when it appears */
    explode(&first);
    s.burst[0].age = 0.3f;
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.energy += (audio->energy - s.energy) * approach(dt, 0.6f);
    s.phase += dt;
    s.since_beat += dt;
    s.since_start += dt;
    s.since_hit += dt;
    /* Before the beat is heard: these sparks are from the time before it. */
    for (s.waiting += dt; s.waiting >= TICK; s.waiting -= TICK) {
        s.surge *= expf(-TICK / 0.12f);
        s.thrown[++s.ticks % SPARKS] = 118 + 105 * s.bass + 38 * s.surge * s.bass;
    }
    for (i = 0; i < BURSTS; i++) {
        s.burst[i].age += dt;
        if (s.burst[i].age > s.burst[i].life + trail_of(&s.burst[i]))
            s.burst[i].on = 0;
    }
    for (i = 0; i < ROCKETS; i++) {
        Rocket *r = &s.rocket[i];
        float target;
        if (!r->on)
            continue;
        if (!r->beats) {
            r->flown = min(1, r->flown + dt / r->seconds);
            if (r->flown >= 1)
                burst_rocket(r);
            continue;
        }
        /* It hurries or waits when a beat does not come as foreseen, but never jumps. */
        target = (r->passed + min(1, s.phase / s.period)) / r->beats;
        r->flown = max(r->flown, min(target, r->flown + 2.2f * dt / (r->beats * s.period)));
        if (target >= 1 && s.phase > s.period + PATIENCE)
            burst_rocket(r);
    }
    if (audio->beat) {
        hear_beat();
        s.since_beat = 0;
    } else if (s.since_beat > NO_BEAT && s.since_start > pause() + 0.4f) {
        launch(make_burst(0, 1), 0, 0.9f);
        s.since_start = 0;
    }
    if (audio->hit > 0) {
        s.crackle = 0.5f + 0.5f * audio->hit;
        s.since_hit = 0;
        s.hits++;
    }
}

/* ---- drawing ---- */

typedef struct { float x, y, life; } Way; /* how a star flies */

static Way star_of(const Burst *b, int i, int count, const Rotation *turned)
{
    float at = (i + 0.5f) / count, angle = at * TAU, ring;
    Way w;
    Vec3 v = { 0, 0, 0 };

    if (b->kind == RING && i % 3 == 0) { /* a small ball in the middle of the ring */
        v.z = 1 - 2 * at;
        ring = sqrtf(1 - v.z * v.z);
        v.x = 0.42f * ring * cosf(i * 0.8f);
        v.y = 0.42f * ring * sinf(i * 0.8f);
        v.z *= 0.42f;
        v = rotate(turned, v);
    } else if (b->kind == RING) {
        v.x = cosf(angle);
        v.z = sinf(angle);
        v = rotate(turned, v);
    } else if (b->kind == STAR) {
        float point = fabsf(2 * fmodf(at * 5, 1) - 1);
        ring = 0.42f + 0.58f * point;
        v.x = sinf(angle) * ring;
        v.y = -cosf(angle) * ring;
    } else if (b->kind == HEART) {
        float up = sinf(angle);
        v.x = up * up * up;
        v.y = -(13 * cosf(angle) - 5 * cosf(2 * angle) - 2 * cosf(3 * angle) - cosf(4 * angle)) / 16;
    } else { /* evenly over a ball */
        v.z = 1 - 2 * at;
        ring = sqrtf(1 - v.z * v.z);
        v.x = ring * cosf(i * 2.39996f);
        v.y = ring * sinf(i * 2.39996f);
        v = rotate(turned, v);
        ring = 0.93f + 0.14f * chance(b->seed, i);
        if (b->kind == SALUTE && i % 3 == 0)
            ring *= 0.5f;
        v.x *= ring;
        v.y *= ring;
    }
    w.x = v.x * b->speed;
    w.y = v.y * b->speed;
    w.life = b->life * (0.62f + 0.38f * chance(b->seed + 1, i));
    return w;
}

static void draw_burst(Framebuffer *fb, const Burst *b)
{
    int count = b->kind == WILLOW ? 64 : b->kind == SALUTE ? 132 : b->kind == RING ? 72
              : b->kind == BALL ? 56 + (int)(b->speed * 0.25f) : 66;
    float trail = trail_of(b), pull = b->kind == WILLOW ? 85.0f : 44.0f;
    int steps = b->kind == WILLOW ? 15 : 9, i, k;
    Rotation turned = rotation(chance(b->seed, 900) * TAU, chance(b->seed, 901) * TAU, 0);
    /* Seen from the side, a ring would be a line. */
    if (b->kind == RING)
        turned = rotation(0.5f + 0.5f * chance(b->seed, 900), 0, 1.2f * chance(b->seed, 901) - 0.6f);

    for (k = 0; k < steps; k++) {
        float back = (float)k / steps, age = b->age - back * trail, gone, fall;
        if (age <= 0)
            break;
        gone = (1 - expf(-DRAG * age)) / DRAG;
        fall = pull * (age - gone) / DRAG;
        for (i = 0; i < count; i++) {
            Way w = star_of(b, i, count, &turned);
            float heat = b->age / b->life + 0.3f * back;
            int shade = heat < 0.15f ? 0 : heat < 0.62f ? 1 : heat < 0.92f ? 2 : 3;
            int set = b->kind == SALUTE && i % 3 == 0 ? (b->set + 1) % SETS : b->set;
            int x = (int)floorf(b->x + w.x * gone), y = (int)floorf(b->y + w.y * gone + fall);
            if (age > w.life)
                continue; /* burnt out, but its trail still glows */
            /* A treble hit makes some of the falling stars crackle. */
            if (!k && heat > 0.3f && s.since_hit < CRACKLE_SECONDS * s.crackle
                && chance(s.hits, i) < 0.3f) {
                bitmap_dot(fb, x - 2, y, 1, C64_WHITE);
                bitmap_dot(fb, x + 3, y, 1, C64_WHITE);
                bitmap_dot(fb, x, y - 2, 1, C64_WHITE);
                bitmap_dot(fb, x, y + 3, 1, C64_WHITE);
                shade = 0;
            }
            bitmap_dot(fb, x, y, k < 2 ? 2 : 1, sets[set][shade]);
        }
    }
}

static void draw_rocket(Framebuffer *fb, const Rocket *r)
{
    int k;

    for (k = 0; k < 14; k++) {
        float part = r->flown - k * 0.022f, x, y;
        if (part <= 0)
            break;
        on_way(r, part, &x, &y);
        if (k > 2) /* the sparks scatter */
            x += (chance(r->load.seed, k) - 0.5f) * k * 0.5f;
        bitmap_dot(fb, (int)x, (int)y, k < 5 ? 2 : 1,
                   k < 2 ? C64_WHITE : k < 7 ? C64_YELLOW : C64_ORANGE);
    }
}

static void draw_fountains(Framebuffer *fb)
{
    int i, side, k;

    for (i = 0; i < SPARKS; i++) {
        unsigned tick = s.ticks - i;
        float age = i * TICK + s.waiting, most = s.thrown[tick % SPARKS];
        for (side = 0; side < 2; side++) {
            float speed = most * (1 - 0.36f * chance(tick, side + 4) * chance(tick, side + 6));
            float aside = (chance(tick, side) + chance(tick, side + 2) - 1) * 0.17f;
            int crackles = s.since_hit < CRACKLE_SECONDS * s.crackle
                        && chance(s.hits + side, tick) < 0.25f && i > 25;
            for (k = 0; k < 2; k++) {
                float t = age - k * 0.016f, x, y;
                if (t < 0)
                    break;
                x = (side ? SCREEN_W - 27.0f : 26.0f) + aside * speed * t;
                y = GROUND - speed * t + 0.5f * WEIGHT * t * t;
                if (y > GROUND)
                    break;
                bitmap_dot(fb, (int)x, (int)y, 2,
                           crackles || age < 0.18f ? C64_WHITE : age < 0.62f ? C64_YELLOW
                           : age < 0.95f ? C64_ORANGE : C64_BROWN);
            }
        }
    }
}

static void draw(Framebuffer *fb)
{
    int order[BURSTS], n = 0, i, k;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    fb_clear(fb);
    bitmap_new_frame();
    /* The youngest first: a cell has only one color, and it gets it. */
    for (i = 0; i < BURSTS; i++)
        if (s.burst[i].on) {
            for (k = n++; k > 0 && s.burst[order[k - 1]].age > s.burst[i].age; k--)
                order[k] = order[k - 1];
            order[k] = i;
        }
    for (i = 0; i < n; i++)
        draw_burst(fb, &s.burst[order[i]]);
    for (i = 0; i < ROCKETS; i++)
        if (s.rocket[i].on)
            draw_rocket(fb, &s.rocket[i]);
    draw_fountains(fb);
    for (i = 0; i < STARS; i++)
        bitmap_dot(fb, s.star[i] % SCREEN_W, s.star[i] / SCREEN_W, 1,
                   i % 3 ? C64_DARK_GREY : C64_GREY);
}

const Effect fx_fireworks = { "fireworks", init, update, draw };
