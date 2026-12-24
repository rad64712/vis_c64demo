#include "overlay.h"

#define BAR_H 40
#define HISTORY_H 40

void overlay_update(Overlay *o, const Audio *a, float dt)
{
    o->onset[o->next] = a->onset;
    o->threshold[o->next] = a->threshold;
    o->beat[o->next] = (unsigned char)a->beat;
    o->next = (o->next + 1) % SCREEN_W;
    o->light = a->beat ? 1.0f : max(0.0f, o->light - dt / 0.2f);
}

void overlay_draw(const Overlay *o, const Audio *a, Framebuffer *fb)
{
    static const unsigned char fade[] = {
        C64_BLACK, C64_DARK_GREY, C64_GREY, C64_LIGHT_GREY, C64_WHITE
    };
    static const unsigned char colors[] = { C64_LIGHT_RED, C64_ORANGE, C64_CYAN, C64_WHITE };
    const float levels[] = { a->bass, a->mid, a->treble, a->energy };
    float top = 1;
    int i, x;

    for (i = 0; i < 4; i++) {
        int h = (int)(levels[i] * BAR_H + 0.5f);
        fb_rect(fb, 4 + i * 14, 4, 12, BAR_H, C64_BLACK);
        fb_rect(fb, 4 + i * 14, 4 + BAR_H - h, 12, h, colors[i]);
    }
    fb_rect(fb, SCREEN_W - 28, 4, 24, 24, fade[(int)(o->light * 4 + 0.5f)]);

    /* Oldest on the left. White column: beat. Bars: onset. Red: threshold. */
    for (i = 0; i < SCREEN_W; i++)
        top = max(top, max(o->onset[i], o->threshold[i]));
    fb_rect(fb, 0, SCREEN_H - HISTORY_H, SCREEN_W, HISTORY_H, C64_BLACK);
    for (x = 0; x < SCREEN_W; x++) {
        int k = (o->next + x) % SCREEN_W;
        int h = (int)(o->onset[k] / top * (HISTORY_H - 1));
        int t = (int)(o->threshold[k] / top * (HISTORY_H - 1));
        if (o->beat[k])
            fb_rect(fb, x, SCREEN_H - HISTORY_H, 1, HISTORY_H, C64_WHITE);
        fb_rect(fb, x, SCREEN_H - h, 1, h, C64_LIGHT_BLUE);
        fb_rect(fb, x, SCREEN_H - 1 - t, 1, 1, C64_LIGHT_RED);
    }
}
