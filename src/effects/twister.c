/* A square column that twists: each raster line shows it at another angle. */
#include "effect.h"

#define HALF_WIDTH 52

static struct {
    float phase, wave, rate, sway, scroll;
    float bass, since_beat;
    int ramp;
} s;

static void init(unsigned seed)
{
    s.phase = rng_range(&seed, 0, TAU);
    s.wave = rng_range(&seed, 0, TAU);
    s.sway = rng_range(&seed, 0, TAU);
    s.rate = rng_range(&seed, 0.7f, 1.2f) * (rng_next(&seed) >> 16 & 1 ? 1 : -1);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.scroll = s.bass = 0;
    s.since_beat = 10;
}

static void update(float dt, const Audio *audio)
{
    s.bass += (audio->bass - s.bass) * approach(dt, 0.2f);
    s.phase = turn(s.phase, s.rate * dt);
    s.wave = turn(s.wave, 1.3f * dt);
    s.sway = turn(s.sway, 0.6f * dt);
    s.scroll = fmodf(s.scroll + 30 * dt, 48);
    s.since_beat += dt;
    if (audio->beat)
        s.since_beat = 0;
}

static void draw(Framebuffer *fb)
{
    float half = HALF_WIDTH * (1 + 0.18f * expf(-s.since_beat / 0.15f));
    float twist = 0.7f + 2.2f * s.bass;
    int y, k;

    for (y = 0; y < SCREEN_H; y++) {
        float angle = s.phase + twist * sinf(s.wave + y * 0.017f);
        float middle = SCREEN_W / 2 + 34 * sinf(s.sway + y * 0.012f);
        int band = ((y + (int)s.scroll) / 24) & 1;
        for (k = 0; k < 4; k++) {
            float a = angle + k * TAU / 4;
            /* Double-wide pixels, as in multicolor mode. */
            int x0 = (int)floorf((middle + half * cosf(a + TAU / 4)) / 2) * 2;
            int x1 = (int)floorf((middle + half * cosf(a)) / 2) * 2;
            int shade;
            if (x1 <= x0)
                continue; /* this side faces away */
            /* The more it faces us, the brighter. Bands show the twist. */
            shade = 2 + (int)(3.4f * max(0, cosf(a - TAU / 8))) - band;
            shade = shade < 1 ? 1 : shade > 5 ? 5 : shade;
            fb_rect(fb, x0, y, x1 - x0, 1, fb_ramps[s.ramp][shade]);
            fb_rect(fb, x0, y, 2, 1, C64_BLACK);
            fb_rect(fb, x1 - 2, y, 2, 1, C64_BLACK);
        }
    }
}

const Effect fx_twister = { "twister", init, update, draw };
