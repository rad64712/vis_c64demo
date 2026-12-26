/* A tunnel of dots along a winding path. One sees through it, so where it bends away, it
** shows its outside. A beat sends a bright ring into the distance. */
#include "effect.h"
#include "space.h"

/* The tunnel is about 1 wide from its middle to the dots. */
#define RINGS 40
#define PER_RING 20
#define SPACING 0.42f
#define LENGTH (RINGS * SPACING)
#define NEAREST 0.35f
#define ZOOM 165
#define PULSES 4       /* bright rings that are on their way */
#define COLORS 7
#define WAVES 6

/* From near to far. */
static const unsigned char palettes[4][COLORS] = {
    { C64_CYAN, C64_LIGHT_BLUE, C64_BLUE, C64_PURPLE, C64_LIGHT_RED, C64_YELLOW, C64_GREEN },
    { C64_YELLOW, C64_LIGHT_RED, C64_ORANGE, C64_RED, C64_PURPLE, C64_LIGHT_BLUE, C64_BLUE },
    { C64_LIGHT_GREEN, C64_GREEN, C64_CYAN, C64_LIGHT_BLUE, C64_BLUE, C64_PURPLE, C64_RED },
    { C64_LIGHT_BLUE, C64_PURPLE, C64_LIGHT_RED, C64_ORANGE, C64_YELLOW, C64_LIGHT_GREEN, C64_GREEN }
};

/* The path turns left and right, up and down, and the rings turn against each other, each as a
** sum of two waves along the path. */
enum { YAW, PITCH = 2, TWIST = 4 };
static const float wave_length[WAVES] = { 0.31f, 0.13f, 0.23f, 0.37f, 0.17f, 0.071f };
static const float wave_height[WAVES] = { 0.75f, 0.60f, 0.50f, 0.22f, 1.0f, 3.2f };

static struct {
    float phase[WAVES];    /* where we are on each wave */
    float to_ring;         /* the way to the next ring */
    unsigned ring;         /* its number */
    float energy, bass, roll, roll_rate, sparkle;
    float pulse[PULSES];   /* how far away each one is */
    int next_pulse, palette;
    unsigned which;
} s;

static float wave_at(int first, float distance)
{
    float sum = 0;
    int i;
    for (i = first; i < first + 2; i++)
        sum += wave_height[i] * sinf(s.phase[i] + wave_length[i] * distance);
    return sum;
}

static void init(unsigned seed)
{
    int i;

    for (i = 0; i < WAVES; i++)
        s.phase[i] = rng_range(&seed, 0, TAU);
    for (i = 0; i < PULSES; i++)
        s.pulse[i] = 2 * LENGTH;
    s.next_pulse = 0;
    s.to_ring = SPACING;
    s.ring = 0;
    s.roll = rng_range(&seed, 0, TAU);
    s.roll_rate = rng_range(&seed, 0.1f, 0.25f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.palette = rng_next(&seed) >> 8 & 3;
    s.energy = s.bass = s.sparkle = 0;
    s.which = 0;
}

static void update(float dt, const Audio *audio)
{
    float step, energy = s.energy;
    int i;

    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.1f);
    /* Even at 25 pictures a second less than half a ring, or it would seem to run backward. */
    step = (1.8f + 1.6f * (energy + s.energy)) * dt;
    for (i = 0; i < WAVES; i++)
        s.phase[i] = turn(s.phase[i], wave_length[i] * step);
    for (s.to_ring -= step; s.to_ring < 0; s.to_ring += SPACING)
        s.ring++;
    s.roll = turn(s.roll, s.roll_rate * dt);
    for (i = 0; i < PULSES; i++)
        s.pulse[i] = min(s.pulse[i] + 13 * dt, 2 * LENGTH);
    if (audio->beat) {
        s.pulse[s.next_pulse] = 0;
        s.next_pulse = (s.next_pulse + 1) % PULSES;
    }
    s.sparkle -= dt;
    if (audio->hit > 0) {
        s.sparkle = 0.08f + 0.1f * audio->hit;
        s.which++;
    }
}

/* On a treble hit, some of the dots sparkle. */
static int sparkles(unsigned ring, int dot)
{
    unsigned h = (ring * 31 + dot * 7 + s.which * 13) * 2654435761u;
    return s.sparkle > 0 && (h >> 16) % 9 == 0;
}

/* The x, y and z axis of someone who looks along the path at this distance. */
static void axes(float distance, Vec3 *right, Vec3 *down, Vec3 *ahead)
{
    float yaw = wave_at(YAW, distance), pitch = wave_at(PITCH, distance);
    float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
    Vec3 x = { cy, 0, -sy }, y = { -sy * sp, cp, -cy * sp }, z = { sy * cp, sp, cy * cp };
    *right = x;
    *down = y;
    *ahead = z;
}

static float dot(Vec3 a, Vec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static void draw(Framebuffer *fb)
{
    Vec3 middle = { 0, 0, 0 }, eye_x, eye_y, eye_z, right, down, ahead;
    float before = 0;
    int i, k;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    fb_rect(fb, 0, 0, SCREEN_W, SCREEN_H, C64_BLACK);
    bitmap_new_frame();
    axes(2.2f, &eye_x, &eye_y, &eye_z); /* a little ahead, into the bend */
    for (i = 0; i < RINGS; i++) { /* near rings first */
        float distance = s.to_ring + i * SPACING, step = distance - before;
        float light = 0, radius, angle;
        int color = palettes[s.palette][min(COLORS - 1, (int)(distance / LENGTH * COLORS))];

        axes(before + step / 2, &right, &down, &ahead);
        middle.x += ahead.x * step;
        middle.y += ahead.y * step;
        middle.z += ahead.z * step;
        before = distance;
        axes(distance, &right, &down, &ahead);
        for (k = 0; k < PULSES; k++)
            light = max(light, 1 - fabsf(s.pulse[k] - distance) / 0.5f);
        radius = 1 + 0.2f * s.bass + 0.25f * light;
        angle = s.roll + wave_at(TWIST, distance);
        for (k = 0; k < PER_RING; k++) {
            float a = angle + k * TAU / PER_RING, c = radius * cosf(a), d = radius * sinf(a), z;
            int bright = sparkles(s.ring + i, k), size;
            Vec3 v;
            v.x = middle.x + right.x * c + down.x * d;
            v.y = middle.y + right.y * c + down.y * d;
            v.z = middle.z + right.z * c + down.z * d;
            z = dot(v, eye_z);
            if (z < NEAREST)
                continue;
            size = max(2, min(13, (int)(13 / z + 0.5f))) + bright;
            bitmap_ball(fb, (int)floorf(SCREEN_W / 2 + dot(v, eye_x) * ZOOM / z),
                        (int)floorf(SCREEN_H / 2 + dot(v, eye_y) * ZOOM / z), size,
                        bright || light > 0.4f ? C64_WHITE : color);
        }
    }
}

const Effect fx_dots = { "dot tunnel", init, update, draw };
