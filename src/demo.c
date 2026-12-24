#include "demo.h"
#include "effects/scroller.h"
#include "sprite.h"

static const char DEFAULT_TEXT[] = "C64 DEMO FOR WINAMP";

static const Effect *const effects[LAYER_COUNT][2] = {
    { &fx_raster, &fx_plasma },
    { &fx_chain, &fx_starfield },
    { &fx_scroller, 0 },
    { &fx_scope, 0 }
};

static int current[LAYER_COUNT] = { 0, 0, 0, -1 };
static int chosen_by_hand;

static int effect_count(int layer)
{
    return effects[layer][1] ? 2 : 1;
}

static unsigned hash(const char *text) /* FNV-1a */
{
    unsigned h = 2166136261u;
    for (; *text; text++)
        h = (h ^ (unsigned char)*text) * 16777619u;
    return h;
}

void demo_start(const char *title)
{
    unsigned seed;
    int layer, i;

    if (!title[0])
        title = DEFAULT_TEXT;
    seed = hash(title);
    if (!chosen_by_hand) {
        unsigned r = seed;
        current[LAYER_BACKGROUND] = rng_next(&r) >> 16 & 1;
        current[LAYER_MAIN] = rng_next(&r) >> 16 & 1;
        current[LAYER_TEXT] = 0;
        current[LAYER_SCOPE] = -1;
    }
    scroller_set_text(title);
    for (layer = 0; layer < LAYER_COUNT; layer++)
        for (i = 0; i < effect_count(layer); i++)
            effects[layer][i]->init(rng_next(&seed));
}

void demo_update(float dt, const Audio *audio)
{
    int layer;
    for (layer = 0; layer < LAYER_COUNT; layer++)
        if (current[layer] >= 0)
            effects[layer][current[layer]]->update(dt, audio);
}

void demo_draw(Framebuffer *fb)
{
    static const int order[LAYER_COUNT] = {
        LAYER_BACKGROUND, LAYER_MAIN, LAYER_SCOPE, LAYER_TEXT
    };
    int i;

    fb_set_colors(fb, C64_LIGHT_BLUE, C64_BLUE);
    fb_clear(fb);
    sprite_new_frame();
    for (i = 0; i < LAYER_COUNT; i++)
        if (current[order[i]] >= 0)
            effects[order[i]][current[order[i]]]->draw(fb);
}

int demo_layer(int layer)
{
    return current[layer];
}

void demo_set_layer(int layer, int effect)
{
    if (layer < 0 || layer >= LAYER_COUNT || effect < -1 || effect >= effect_count(layer))
        return;
    current[layer] = effect;
    chosen_by_hand = 1;
}

void demo_next(int layer)
{
    int next = current[layer] + 1;
    demo_set_layer(layer, next < effect_count(layer) ? next : -1);
}
