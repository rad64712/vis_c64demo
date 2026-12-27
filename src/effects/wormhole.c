/* Wormhole: a neon grid on a funnel, with a pulsar in its throat. The funnel is the surface
** x2 + y2 = throat2 + (FLARE * z)2, so one square root per pixel finds the grid, and the throat
** can have any width at any time. Drawn as in multicolor mode: double-wide pixels and three
** colors besides black in each 8x8 cell. */
#include "disco.h"
#include "effect.h"

#define COLUMNS (SCREEN_W / 2)
#define FLARE 2.6f      /* how flat the funnel gets outside */
#define DISTANCE 5.2f   /* from us to the middle */
#define ZOOM 250.0f     /* pixels */
#define MIDDLE_Y 90     /* screen line */
#define SPOKES 32
#define RINGS 5.6f      /* per e-fold of the radius: this makes the tiles square */
#define WRAP 64         /* rings until the pattern repeats; even, see faded */

static struct {
    int palette;
    float travel, spin, beam, sway, breath;  /* phases */
    float bass, energy, since_beat, sparkle;
    unsigned which;
} s;
static int dimmed;

/* From black up. Where light falls, the second row: the brightest color of the first comes
** third there, so 2/3 of a brightness looks the same in both. */
static const unsigned char palettes[3][2][4] = {
    { { C64_BLACK, C64_BLUE, C64_LIGHT_BLUE, C64_CYAN },
      { C64_BLACK, C64_BLUE, C64_CYAN, C64_WHITE } },
    { { C64_BLACK, C64_BLUE, C64_PURPLE, C64_LIGHT_RED },
      { C64_BLACK, C64_PURPLE, C64_LIGHT_RED, C64_WHITE } },
    { { C64_BLACK, C64_DARK_GREY, C64_GREEN, C64_LIGHT_GREEN },
      { C64_BLACK, C64_GREEN, C64_LIGHT_GREEN, C64_WHITE } }
};

/* Where on the funnel each pixel is. */
typedef struct {
    float ring, spoke;  /* the grid has its lines at whole numbers */
    float depth;        /* below the narrowest place, in throat widths; negative above it */
    int hit;            /* 0: we look through the throat */
} Place;
static Place places[SCREEN_H + 1][COLUMNS + 1];

static void init(unsigned seed)
{
    rng_next(&seed); /* similar seeds start alike */
    s.palette = (rng_next(&seed) >> 16) % 3;
    s.travel = rng_range(&seed, 0, WRAP);
    s.spin = rng_range(&seed, 0, SPOKES);
    s.beam = rng_range(&seed, 0, TAU);
    s.sway = rng_range(&seed, 0, TAU);
    s.breath = rng_range(&seed, 0, TAU);
    s.bass = s.energy = s.sparkle = 0;
    s.since_beat = 10;
    s.which = 0;
}

static void update(float dt, const Audio *audio)
{
    float energy = s.energy;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.3f);
    energy = (energy + s.energy) / 2 * dt;
    s.travel = fmodf(s.travel + 0.7f * dt + 1.1f * energy, WRAP);
    s.spin = fmodf(s.spin + 0.25f * dt, SPOKES);
    s.beam = turn(s.beam, 0.8f * dt + 1.2f * energy);
    s.sway = turn(s.sway, 0.23f * dt);
    s.breath = turn(s.breath, 0.9f * dt);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
    s.sparkle -= dt;
    if (audio->hit > 0) {
        s.sparkle = 0.08f + 0.1f * audio->hit;
        s.which++;
    }
}

void wormhole_dim(int on)
{
    dimmed = on;
}

static float throat_now(void)
{
    return 0.5f + 0.6f * s.bass + 0.06f * sinf(s.breath);
}

static float tilt_now(void)
{
    return 0.67f + 0.09f * sinf(s.sway);
}

int wormhole_spot(float radius, float angle, float size, Spot *out)
{
    float throat = throat_now(), up = sinf(tilt_now()), along = cosf(tilt_now());
    float x = radius * sinf(angle), y = radius * cosf(angle), z, dy, dz, away, facing;

    if (radius <= throat)
        return 0;
    z = sqrtf(radius * radius - throat * throat) / FLARE;
    dy = y + DISTANCE * along;
    dz = z - DISTANCE * up;
    away = dy * along - dz * up; /* from us, straight into the picture */
    /* How much the surface there faces us. */
    facing = (x * x + y * dy - FLARE * FLARE * z * dz)
           / sqrtf((radius * radius + FLARE * FLARE * FLARE * FLARE * z * z)
                   * (x * x + dy * dy + dz * dz));
    if (away < 1 || facing < 0.05f)
        return 0;
    out->x = SCREEN_W / 2 + ZOOM * x / away;
    out->y = MIDDLE_Y - ZOOM * (dy * up + dz * along) / away;
    out->w = 2 * ZOOM * size / away;
    out->h = out->w * facing;
    return 1;
}

/* atan2, right to 0.0002: the real one takes too long for every pixel. */
static float angle(float y, float x)
{
    float a = fabsf(x), b = fabsf(y), q = min(a, b) / max(max(a, b), 1e-6f), q2 = q * q;
    float r = ((((-0.0117191f * q2 + 0.0520726f) * q2 - 0.1164287f) * q2 + 0.1935436f) * q2
               - 0.3326235f) * q2 * q + 0.9999779f * q;
    if (b > a)
        r = TAU / 4 - r;
    if (x < 0)
        r = TAU / 2 - r;
    return y < 0 ? -r : r;
}

/* Follows the view through each pixel to the funnel. */
static void find_places(float throat, float tilt)
{
    float up = sinf(tilt), along = cosf(tilt), eye_y = -DISTANCE * along, eye_z = DISTANCE * up;
    float c = eye_y * eye_y - throat * throat - FLARE * FLARE * eye_z * eye_z; /* below 0 */
    int x, y;

    for (y = 0; y <= SCREEN_H; y++) {
        float v = (MIDDLE_Y - y - 0.5f) / ZOOM;
        float dy = along + v * up, dz = -up + v * along;
        float b = eye_y * dy - FLARE * FLARE * eye_z * dz;
        for (x = 0; x <= COLUMNS; x++) {
            Place *p = &places[y][x];
            float dx = (2 * x + 1 - SCREEN_W / 2) / ZOOM;
            float a = dx * dx + dy * dy - FLARE * FLARE * dz * dz;
            float root = b * b - a * c, far_away, z;
            /* We are inside the funnel, so there is one way out in front of us, or none. This
            ** form of the solution also works where a is close to 0. */
            p->hit = 0;
            if (root < 0)
                continue;
            root = b + sqrtf(root);
            if (root <= 0.001f)
                continue;
            far_away = -c / root;
            z = eye_z + far_away * dz;
            dx *= far_away;
            p->ring = RINGS * logf(FLARE * z + sqrtf(throat * throat + FLARE * FLARE * z * z)
                                   + 0.0001f);
            p->spoke = angle(dx, eye_y + far_away * dy) * (SPOKES / TAU);
            p->depth = -z / throat;
            p->hit = 1;
        }
    }
}

/* The brightness of the nearest grid line, 0..1. step: lines per pixel. Where the lines are
** close together, every second one fades, then all of them. */
static float line_light(float at, float step, float *off)
{
    int nearest = (int)(at + 0.5f); /* at is positive */
    float away = fabsf(at - nearest), light, glow;
    float thick = max(0.04f, 0.7f * step);

    *off = away;
    light = max(0, min(1, (thick - away) / step + 0.5f));
    glow = 0.45f * max(0, 1 - away / 0.3f);
    light = max(light, glow);
    if (nearest & 1)
        light *= max(0, min(1, (0.34f - step) / 0.14f));
    return light * max(0.15f, min(1, (0.7f - step) / 0.35f));
}

static float distance_to(const Place *a, const Place *b, int spokes)
{
    float d;
    if (!b->hit)
        return 0;
    d = fabsf(spokes ? a->spoke - b->spoke : a->ring - b->ring);
    return spokes && d > SPOKES / 2 ? SPOKES - d : d;
}

static void draw(Framebuffer *fb)
{
    static const unsigned char bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    float t = s.since_beat;
    float throat = throat_now();
    float star_y = MIDDLE_Y + 2 + 4 * throat, star = 21 * (1 + 0.4f * expf(-t / 0.18f));
    float wave = RINGS * logf(throat) - 1 + 17 * t, wave_light = 1.3f * expf(-t / 0.7f);
    int cx, cy, x, y;

    find_places(throat, tilt_now());
    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    for (cy = 0; cy < SCREEN_H; cy += 8)
        for (cx = 0; cx < COLUMNS; cx += 4) {
            float grid[8][4], extra[8][4];
            int lit = 0;
            const unsigned char *colors;
            for (y = 0; y < 8; y++)
                for (x = 0; x < 4; x++) {
                    const Place *p = &places[cy + y][cx + x];
                    float light = 0, more = 0;
                    if (p->hit) {
                        const Place *right = p + 1, *down = p + COLUMNS + 1;
                        float a, b, off_ring, off_spoke, turned, dim;
                        a = max(distance_to(p, right, 0), distance_to(p, down, 0));
                        b = max(distance_to(p, right, 1), distance_to(p, down, 1));
                        a = line_light(p->ring + s.travel + WRAP, max(a, 0.001f), &off_ring);
                        b = line_light(p->spoke + s.spin + SPOKES, max(b, 0.001f), &off_spoke);
                        light = max(a, b);
                        dim = p->depth > 0 ? max(0, 1 - 1.6f * p->depth) : 1;
                        /* The two beams of the pulsar sweep over the grid. */
                        turned = p->spoke * (2.0f / SPOKES) - s.beam / (TAU / 2) + 4; /* half turns */
                        turned = fabsf(turned - (int)(turned + 0.5f)) * (TAU / 2);
                        more = dimmed ? 0 : max(0, 1 - turned / 0.25f);
                        more = max(more, wave_light * max(0, 1 - fabsf(p->ring - wave) / 1.3f));
                        more *= 0.15f + light;
                        if (s.sparkle > 0 && off_ring * off_ring + off_spoke * off_spoke < 0.035f) {
                            unsigned h = ((int)(p->ring + s.travel + WRAP + 0.5f) * 31
                                          + (int)(p->spoke + s.spin + SPOKES + 0.5f)
                                            % SPOKES * 57 + s.which * 13) * 2654435761u;
                            if ((h >> 16) % 12 == 0)
                                more = 1.5f;
                        }
                        light *= dim;
                        more *= dim;
                    }
                    if (!p->hit || p->depth > 0) {
                        float dx = 2 * (cx + x) + 1 - SCREEN_W / 2.0f, dy = cy + y + 0.5f - star_y;
                        float glow = 1.25f - sqrtf(dx * dx + dy * dy) / star;
                        more = max(more, (dimmed ? 0.5f : 1.1f) * glow);
                    }
                    grid[y][x] = light;
                    extra[y][x] = more;
                    lit |= more > 0.08f;
                }
            colors = palettes[s.palette][lit];
            for (y = 0; y < 8; y++)
                for (x = 0; x < 4; x++) {
                    float v = lit ? min(3, 2 * grid[y][x] + 3 * extra[y][x]) : 3 * grid[y][x];
                    int shade = (int)(v * 16 + 15.5f - bayer[y & 3][x]) >> 4;
                    unsigned char *out = &fb->px[SCREEN_Y + cy + y][SCREEN_X + 2 * (cx + x)];
                    out[0] = out[1] = colors[min(3, shade)];
                }
        }
}

const Effect fx_wormhole = { "wormhole", init, update, draw };
