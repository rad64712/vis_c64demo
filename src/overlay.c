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

/* The outline of a box, so that whatever is behind it stays visible. */
static void frame(Framebuffer *fb, int x, int y, int w, int h, int color)
{
    fb_rect(fb, x, y, w, 1, color);
    fb_rect(fb, x, y + h - 1, w, 1, color);
    fb_rect(fb, x, y, 1, h, color);
    fb_rect(fb, x + w - 1, y, 1, h, color);
}

/* No background: only outlines keep it readable in front of the demo. */
void overlay_draw(const Overlay *o, const Audio *a, Framebuffer *fb)
{
    static const unsigned char fade[] = { C64_DARK_GREY, C64_GREY, C64_LIGHT_GREY, C64_WHITE };
    static const unsigned char colors[] = { C64_LIGHT_RED, C64_ORANGE, C64_CYAN, C64_WHITE };
    const float levels[] = { a->bass, a->mid, a->treble, a->energy };
    float top = 1;
    int i, x, outline;

    for (i = 0; i < 4; i++) {
        int h = (int)(levels[i] * BAR_H + 0.5f);
        frame(fb, 3 + i * 14, 3, 14, BAR_H + 2, C64_DARK_GREY);
        fb_rect(fb, 4 + i * 14, 3 + BAR_H - h, 12, 1, C64_BLACK);
        fb_rect(fb, 4 + i * 14, 4 + BAR_H - h, 12, h, colors[i]);
    }
    frame(fb, SCREEN_W - 29, 3, 26, 26, C64_DARK_GREY);
    if (o->light > 0)
        fb_rect(fb, SCREEN_W - 28, 4, 24, 24, fade[(int)(o->light * 3 + 0.5f)]);

    /* Oldest on the left. White column: beat. Bars: onset. Red: threshold. */
    for (i = 0; i < SCREEN_W; i++)
        top = max(top, max(o->onset[i], o->threshold[i]));
    for (outline = 1; outline >= 0; outline--)
        for (x = 0; x < SCREEN_W; x++) {
            int k = (o->next + x) % SCREEN_W;
            int h = (int)(o->onset[k] / top * (HISTORY_H - 1));
            int t = (int)(o->threshold[k] / top * (HISTORY_H - 1));
            int left = x - outline, width = 1 + 2 * outline;
            if (o->beat[k])
                fb_rect(fb, left, SCREEN_H - HISTORY_H - outline, width,
                        HISTORY_H + outline, outline ? C64_BLACK : C64_WHITE);
            if (h > 0)
                fb_rect(fb, left, SCREEN_H - h - outline, width, h + outline,
                        outline ? C64_BLACK : C64_LIGHT_BLUE);
            fb_rect(fb, left, SCREEN_H - 1 - t - outline, width, width,
                    outline ? C64_BLACK : C64_LIGHT_RED);
        }
}
