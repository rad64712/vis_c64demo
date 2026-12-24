/* Oscilloscope: one trace per channel. */
#include "effect.h"
#include <string.h>

static unsigned char wave[2][AUDIO_SAMPLES];
static int channels;

static void init(unsigned seed)
{
    (void)seed;
    memset(wave, 0, sizeof wave);
    channels = 2;
}

static void update(float dt, const Audio *audio)
{
    (void)dt;
    if (audio->waveform) {
        memcpy(wave, audio->waveform, sizeof wave);
        channels = audio->channels;
    }
}

/* Each column spans every sample it covers plus the last one of the column
** before, so the trace has no gaps and no peak is skipped. */
static void draw_trace(Framebuffer *fb, const unsigned char *data, int center, int half,
                       int color)
{
    int x, i = 0;

    for (x = 0; x < SCREEN_W; x++) {
        int last = x * (AUDIO_SAMPLES - 1) / (SCREEN_W - 1);
        int lo = 127, hi = -128, y0, y1;

        for (;; i++) {
            /* Declared unsigned in vis.h, but the samples are signed. */
            int v = (signed char)data[i];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
            if (i >= last)
                break;
        }
        y0 = center - hi * half / 128;
        y1 = center - lo * half / 128;
        fb_rect(fb, x, y0, 1, y1 - y0 + 1, color);
    }
}

/* Loud noise fills the whole height of a trace and flickers, so the traces must cover
** only a part of the screen. */
#define HALF 26

static void draw(Framebuffer *fb)
{
    if (channels < 2) {
        draw_trace(fb, wave[0], SCREEN_H / 2, 2 * HALF, C64_LIGHT_GREEN);
    } else {
        draw_trace(fb, wave[0], SCREEN_H / 4, HALF, C64_LIGHT_GREEN);
        draw_trace(fb, wave[1], SCREEN_H * 3 / 4, HALF, C64_YELLOW);
    }
}

const Effect fx_scope = { "oscilloscope", init, update, draw };
