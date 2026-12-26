/* A city at night that is an equalizer: each tower is one frequency band, from deep on the left
** to high on the right. The water below shows it upside down, wobbling line by line. */
#include "effect.h"
#include "sky.h"
#include <string.h>

#define TOWERS AUDIO_BANDS
#define TOWER_W (SCREEN_W / TOWERS)
#define SHORE 136            /* screen line where the water begins */
#define HIGHEST 92           /* lines */
#define FLOOR 6              /* lines of each floor */
#define FLOORS (HIGHEST / FLOOR)
#define WINDOWS 2            /* on each floor */
#define ALL_WINDOWS (TOWERS * FLOORS * WINDOWS)
#define ANTENNA 6
#define FALL 1.1f            /* of its height that a tower sinks in a second, at most */
#define SWITCHED 24          /* windows that a treble hit switches */
#define SWITCH_SECONDS 0.28f
#define STARS 24

#define BODY C64_DARK_GREY   /* no color of the sky */
#define EDGE C64_GREY
#define LIT C64_YELLOW
#define BEACON C64_WHITE

static struct {
    float height[TOWERS], least[TOWERS];
    unsigned char lit[ALL_WINDOWS], antenna[TOWERS];
    int switched[SWITCHED];
    int star[STARS], moon;
    float energy, bass, wave, since_beat, since_hit, time;
    int sky;
    unsigned rng;
} s;

static void init(unsigned seed)
{
    int i;

    memset(&s, 0, sizeof s);
    s.rng = seed;
    s.sky = rng_next(&s.rng) >> 16 & 1 ? 0 : 3;
    for (i = 0; i < TOWERS; i++) {
        s.least[i] = rng_range(&s.rng, 0.12f, 0.32f);
        s.height[i] = s.least[i];
        s.antenna[i] = (rng_next(&s.rng) >> 8) % 3 == 0;
    }
    for (i = 0; i < ALL_WINDOWS; i++)
        s.lit[i] = (rng_next(&s.rng) >> 8) % 100 < 45;
    for (i = 0; i < STARS; i++)
        s.star[i] = (int)(rng_next(&s.rng) >> 8) % (SCREEN_W * 34);
    s.moon = (int)rng_range(&s.rng, 30, 100); /* clear of what hovers in the middle */
    if (rng_next(&s.rng) >> 16 & 1)
        s.moon = SCREEN_W - s.moon;
    s.wave = rng_range(&s.rng, 0, TAU);
    s.since_beat = s.since_hit = 10;
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.wave = turn(s.wave, 3.2f * dt);
    s.time = fmodf(s.time + dt, 2);
    s.since_beat += dt;
    s.since_hit += dt;
    for (i = 0; i < TOWERS; i++) {
        float target = s.least[i] + (1 - s.least[i]) * audio->bands[i];
        if (target > s.height[i])
            s.height[i] += (target - s.height[i]) * approach(dt, 0.035f);
        else
            s.height[i] = max(target, s.height[i] - FALL * dt);
    }
    if (audio->beat) {
        s.since_beat = 0;
        for (i = 0; i < 12; i++) /* someone comes home, someone goes to bed */
            s.lit[(rng_next(&s.rng) >> 8) % ALL_WINDOWS] ^= 1;
    }
    if (audio->hit > 0) {
        unsigned rng = (unsigned)(s.since_hit * 1000) * 7919u + 1;
        s.since_hit = 0;
        for (i = 0; i < SWITCHED; i++)
            s.switched[i] = (int)(rng_next(&rng) >> 8) % ALL_WINDOWS;
    }
}

/* The towers in double-wide pixels, 0 where the sky shows. */
static void build(unsigned char city[HIGHEST + ANTENNA + 1][SCREEN_W / 2])
{
    static unsigned char lit[ALL_WINDOWS];
    int i, x, up, k;

    memset(city, 0, (HIGHEST + ANTENNA + 1) * (SCREEN_W / 2));
    memcpy(lit, s.lit, sizeof lit);
    for (i = 0; i < SWITCHED && s.since_hit < SWITCH_SECONDS; i++)
        lit[s.switched[i]] ^= 1;
    for (i = 0; i < TOWERS; i++) {
        int tall = (int)(s.height[i] * HIGHEST + 0.5f), left = i * TOWER_W / 2;
        for (up = 0; up < tall; up++) {
            unsigned char *out = &city[up][left];
            int floor_at = up / FLOOR, in_floor = up % FLOOR;
            for (x = 0; x < TOWER_W / 2 - 1; x++)
                out[x] = x == 0 || up == tall - 1 ? EDGE : BODY;
            /* The top floor is dark, so the beacon and a window are never in the same cell. */
            if (in_floor < 2 || in_floor > 4 || (floor_at + 1) * FLOOR + 3 > tall)
                continue;
            for (k = 0; k < WINDOWS; k++)
                if (lit[(i * FLOORS + floor_at) * WINDOWS + k])
                    out[2 + 2 * k] = LIT;
        }
        if (s.antenna[i]) {
            for (up = tall; up < tall + ANTENNA; up++)
                city[up][left + 3] = EDGE;
            if (fmodf(s.time + i * 0.37f, 2) < 1)
                city[tall + ANTENNA - 1][left + 3] = city[tall + ANTENNA - 2][left + 3] = BEACON;
        }
    }
}

static void draw_sky(Framebuffer *fb)
{
    int i, x, y;

    sky_draw(fb, fb_ramps[s.sky], SHORE, s.energy, s.since_beat);
    for (i = 0; i < STARS; i++)
        fb_rect(fb, s.star[i] % SCREEN_W, s.star[i] / SCREEN_W, 1, 1, i % 3 ? C64_GREY : C64_WHITE);
    for (y = -10; y <= 10; y++) /* a crescent moon */
        for (x = -10; x <= 10; x++)
            if (x * x + y * y <= 105 && (x + 6) * (x + 6) + (y + 3) * (y + 3) > 90)
                fb_rect(fb, s.moon + x, 18 + y, 1, 1, C64_LIGHT_GREY);
}

/* One step darker, as water reflects it. */
static int darker(int color)
{
    const unsigned char *ramp = fb_ramps[s.sky];
    int i;

    for (i = 1; i < FB_RAMP_LEN; i++)
        if (ramp[i] == color)
            return ramp[i - 1];
    return C64_BLACK;
}

static void draw(Framebuffer *fb)
{
    static unsigned char city[HIGHEST + ANTENNA + 1][SCREEN_W / 2];
    int x, y;

    build(city);
    draw_sky(fb);
    for (y = 0; y < HIGHEST + ANTENNA; y++)
        for (x = 0; x < SCREEN_W / 2; x++)
            if (city[y][x])
                fb_rect(fb, x * 2, SHORE - 1 - y, 2, 1, city[y][x]);

    for (y = SHORE; y < SCREEN_H; y++) {
        float deep = (float)(y - SHORE), ripple = deep - s.since_beat * 130;
        /* As far as the VIC-II can shift a line. The ripple of a beat runs towards us. */
        float sway = (0.8f + 3.2f * s.bass) * (0.35f + 0.65f * deep / (SCREEN_H - SHORE))
                   * sinf(s.wave + deep * (0.75f - 0.004f * deep))
                   + 3.5f * expf(-ripple * ripple / 40) * sinf(ripple * 0.9f);
        int shift = (int)floorf(max(-7, min(sway, 7)) + 0.5f);
        int up = (int)(deep * 1.5f), line = SCREEN_Y + y;
        int back = darker(fb->background[SCREEN_Y + SHORE - 1 - up]);
        fb->background[line] = fb->border[line] = (unsigned char)back;
        fb_rect(fb, -SCREEN_X, y, FB_W, 1, back);
        for (x = 0; x < SCREEN_W && up < HIGHEST + ANTENNA; x++) {
            int from = (x + shift + SCREEN_W) % SCREEN_W / 2, color = city[up][from];
            if (color)
                fb->px[line][SCREEN_X + x] = color == LIT ? C64_ORANGE
                                           : color == BODY ? C64_BLACK : C64_DARK_GREY;
        }
    }
}

const Effect fx_city = { "night city", init, update, draw };
