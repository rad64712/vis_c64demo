/* Sine scroller: 16x16 letters, moved up and down one pixel column at a time. */
#include "effect.h"
#include "font.h"
#include "scroller.h"
#include <string.h>

#define LETTER 16
#define CENTER_Y 158
#define MAX_TEXT 256
#define START (-SCREEN_W - 40.0f) /* a short pause before the text comes in */

static struct {
    char text[MAX_TEXT];
    int length;
    float position; /* text column at the left edge; negative: still coming in */
    float phase, speed, wave_length, energy;
    int ramp, step;
} s;

void scroller_set_text(const char *text)
{
    strncpy(s.text, text, MAX_TEXT - 1);
    s.text[MAX_TEXT - 1] = 0;
    s.length = (int)strlen(s.text);
    s.position = START;
}

const char *scroller_text(void)
{
    return s.text;
}

static void init(unsigned seed)
{
    s.position = START;
    s.phase = rng_range(&seed, 0, TAU);
    s.speed = rng_range(&seed, 85, 105); /* pixels per second */
    s.wave_length = rng_range(&seed, 150, 240);
    s.ramp = rng_next(&seed) % FB_RAMPS;
    s.step = 0;
    s.energy = 0;
}

static void update(float dt, const Audio *audio)
{
    s.energy += (audio->energy - s.energy) * approach(dt, 0.5f);
    s.phase = turn(s.phase, 2.2f * dt);
    s.position += s.speed * dt;
    if (s.position >= s.length * LETTER) /* the end has left the screen */
        s.position = START;
    if (audio->beat)
        s.step = (s.step + 1) % 1000;
}

/* Two passes: a black outline first, so the text stays readable on any background. */
static void draw_pass(Framebuffer *fb, int outline)
{
    static const unsigned char shades[4] = { 4, 5, 6, 5 }; /* the bright ones */
    float height = 6 + 20 * s.energy;
    int first = (int)floorf(s.position), x, row;

    for (x = -2; x < SCREEN_W + 2; x++) {
        int column = first + x, letter = column / LETTER, y, color;
        if (column < 0 || letter >= s.length)
            continue;
        y = CENTER_Y - LETTER / 2
          + (int)floorf(height * sinf(s.phase + x * TAU / s.wave_length) + 0.5f);
        color = outline ? C64_BLACK
                        : fb_ramps[s.ramp][shades[(letter + s.step) % 4]];
        for (row = 0; row < 8; row++) {
            if (!font_pixel(s.text[letter], column % LETTER / 2, row))
                continue;
            if (outline) /* 1 pixel to the top left, 2 to the bottom right */
                fb_rect(fb, x - 1, y + row * 2 - 1, 4, 5, color);
            else
                fb_rect(fb, x, y + row * 2, 1, 2, color);
        }
    }
}

static void draw(Framebuffer *fb)
{
    draw_pass(fb, 1);
    draw_pass(fb, 0);
}

const Effect fx_scroller = { "sine scroller", init, update, draw };
