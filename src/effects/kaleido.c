/* Kaleidoscope: one slice of a moving pattern, mirrored into eight. */
#include "effect.h"
#include "field.h"

#define HALF_W (SCREEN_W / 2)
#define HALF_H (SCREEN_H / 2)

static struct {
    unsigned char colors[FIELD_CYCLE];
    float phase[4], rate[4], scale[4];
    float mid, energy, offset, target;
} s;

static void init(unsigned seed)
{
    int i;

    field_cycle(s.colors, fb_ramps[rng_next(&seed) % FB_RAMPS]);
    for (i = 0; i < 4; i++) {
        s.phase[i] = rng_range(&seed, 0, TAU);
        s.rate[i] = rng_range(&seed, 0.5f, 1.0f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    }
    s.scale[0] = 1 / rng_range(&seed, 13, 19);
    s.scale[1] = 1 / rng_range(&seed, 9, 14);
    s.scale[2] = 1 / rng_range(&seed, 15, 22);
    s.scale[3] = 1 / rng_range(&seed, 20, 30);
    s.mid = s.energy = s.offset = s.target = 0;
}

static void update(float dt, const Audio *audio)
{
    int i;

    s.mid += (audio->mid - s.mid) * approach(dt, 0.25f);
    s.energy += (audio->energy - s.energy) * approach(dt, 0.4f);
    for (i = 0; i < 4; i++)
        s.phase[i] = turn(s.phase[i], s.rate[i] * (0.5f + 0.9f * s.energy) * dt);
    if (audio->beat)
        s.target += 1; /* one color further */
    s.offset += (s.target - s.offset) * approach(dt, 0.08f);
    if (s.offset >= FIELD_CYCLE) {
        s.offset -= FIELD_CYCLE;
        s.target -= FIELD_CYCLE;
    }
}

static void draw(Framebuffer *fb)
{
    static int along[HALF_W], across[HALF_W], sum[HALF_W * 2], difference[HALF_W];
    float zoom = 1.15f - 0.3f * s.mid;
    int offset = (int)(s.offset * FIELD_STEPS), x, y;

    field_wave(along, HALF_W, s.scale[0] * zoom, s.phase[0], 20);
    field_wave(across, HALF_W, s.scale[1] * zoom, s.phase[1], 20);
    field_wave(sum, HALF_W * 2, s.scale[2] * zoom, s.phase[2], 20);
    field_wave(difference, HALF_W, s.scale[3] * zoom, s.phase[3], 20);
    for (y = 0; y < HALF_H; y++)
        for (x = 0; x < HALF_W; x++) {
            int a = x > y ? x : y, b = x > y ? y : x; /* mirrored at the diagonal */
            int v = (along[a] + across[b] + sum[a + b] + difference[a - b]) / 256 + 80;
            short value = (short)(field_limit(v, 0, 159) + offset);
            field[HALF_H + y][HALF_W + x] = value;
            field[HALF_H + y][HALF_W - 1 - x] = value;
            field[HALF_H - 1 - y][HALF_W + x] = value;
            field[HALF_H - 1 - y][HALF_W - 1 - x] = value;
        }
    fb_set_colors(fb, s.colors[1], C64_BLACK);
    field_draw(fb, s.colors, FIELD_CYCLE, 0);
}

const Effect fx_kaleido = { "kaleidoscope", init, update, draw };
