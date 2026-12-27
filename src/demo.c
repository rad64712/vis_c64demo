#include "demo.h"
#include "effects/dancer.h"
#include "effects/disco.h"
#include "effects/fireworks.h"
#include "effects/screens.h"
#include "effects/scroller.h"
#include "effects/space.h"
#include "flashguard.h"
#include "shifter.h"
#include "sprite.h"
#include "transition.h"
#include <stdio.h>
#include <string.h>

#define QUIET_AFTER 2.0f       /* seconds of silence */
#define BOOT_ONLY_AFTER 10.0f  /* seconds since the last title */

static const char DEFAULT_TEXT[] = "C64 DEMO FOR WINAMP";

/* The shifter is no effect of its own: it bends what the others have drawn. */
static const Effect *const effects[LAYER_COUNT][MOST_EFFECTS] = {
    { &fx_raster, &fx_plasma, &fx_landscape, &fx_rotozoom, &fx_tunnel, &fx_kaleido, &fx_floor,
      &fx_fire, &fx_glow, &fx_chars, &fx_city, &fx_dots, &fx_moire,
      &fx_wormhole, &fx_fireworks, &fx_maze },
    { &fx_chain, &fx_starfield, &fx_vector, &fx_sphere, &fx_twister, &fx_kefrens,
      &fx_border, &fx_solid, &fx_knot, &fx_disco, &fx_dancer },
    { &fx_scroller, &fx_dycp, &fx_big },
    { &fx_scope },
    { 0 }
};
static const int effect_count[LAYER_COUNT] = { BACKGROUNDS, MAINS, TEXTS, 1, 1 };

typedef struct {
    int kind;                /* SCENE_... or FROZEN */
    int layers[LAYER_COUNT]; /* for SCENE_SHOW */
} Scene;

enum { FROZEN = SCENE_QUIET + 1 }; /* the picture that was shown last */

static struct {
    Scene scene, before;     /* before: what a transition leaves */
    int first[LAYER_COUNT];  /* the layers the song starts with */
    float part;              /* of the transition, 0..1; 1: there is none */
    int transition;
    unsigned transition_seed;
    float since_title, quiet_time;
    float bass, wave;        /* for the shifter */
    float tear;              /* seconds since the picture was torn */
    unsigned tear_seed;
    double now;
    int held;
} s;

static char title_now[256];
static int no_boot; /* an option, so it outlives demo_init */

static Framebuffer shown;    /* the last finished picture */
static Framebuffer frozen;   /* a copy of it to leave from */

static const Effect *effect_of(const Scene *scene, int layer)
{
    if (scene->kind != SCENE_SHOW || scene->layers[layer] < 0)
        return NULL;
    return effects[layer][scene->layers[layer]];
}

static unsigned hash(const char *text) /* FNV-1a */
{
    unsigned h = 2166136261u;
    for (; *text; text++)
        h = (h ^ (unsigned char)*text) * 16777619u;
    return h;
}

/* The disco ball also comes to the dance floor, where it hangs over the dancer. */
static int is_party(const Scene *scene)
{
    return scene->kind == SCENE_SHOW && scene->layers[LAYER_MAIN] == MAIN_DANCER
        && scene->layers[LAYER_BACKGROUND] == BACKGROUND_FLOOR
        && director_allows(LAYER_MAIN, MAIN_DISCO);
}

/* Leaves the current scene for another one. A picture that cannot go on moving, or that
** is itself a transition, is left as it was shown last. */
static void go_to(const Scene *next, int transition, unsigned seed, int freeze)
{
    s.before = s.scene;
    if (freeze || s.part < 1) {
        frozen = shown;
        s.before.kind = FROZEN;
    }
    s.scene = *next;
    s.part = 0;
    s.transition = transition;
    s.transition_seed = seed;
}

void demo_init(void)
{
    memset(&s, 0, sizeof s);
    memset(&shown, 0, sizeof shown);
    flashguard_reset();
    s.since_title = BOOT_ONLY_AFTER;
    demo_start("");
    s.since_title = BOOT_ONLY_AFTER; /* the first real title gets a boot screen too */
}

/* Prepares all that the title decides. Returns the seed for more. */
static unsigned prepare(Scene *show)
{
    unsigned seed = hash(title_now);
    int layer, i;

    show->kind = SCENE_SHOW;
    director_start(rng_next(&seed), show->layers);
    memcpy(s.first, show->layers, sizeof s.first);
    scroller_set_text(title_now);
    for (layer = 0; layer < LAYER_COUNT; layer++)
        for (i = 0; i < effect_count[layer]; i++)
            if (effects[layer][i])
                effects[layer][i]->init(rng_next(&seed));
    s.tear = TEAR_SECONDS;
    return seed;
}

void demo_start(const char *title)
{
    Scene show;
    unsigned seed;

    snprintf(title_now, sizeof title_now, "%s", title[0] ? title : DEFAULT_TEXT);
    seed = prepare(&show);
    if (s.since_title >= BOOT_ONLY_AFTER && !no_boot) {
        boot_start(title_now);
        s.scene.kind = SCENE_BOOT;
        s.part = 1;
    } else {
        go_to(&show, TRANSITION_WIPE, seed, 1);
    }
    s.since_title = 0;
}

void demo_set_options(const unsigned allowed[LAYER_COUNT], int boot_screen)
{
    Scene show;
    unsigned seed;

    no_boot = !boot_screen;
    if (!director_allow(allowed) || !title_now[0])
        return;
    seed = prepare(&show);
    if (s.scene.kind == SCENE_SHOW)
        go_to(&show, TRANSITION_WIPE, seed, 1);
    else if (s.scene.kind == SCENE_QUIET)
        memcpy(s.scene.layers, show.layers, sizeof show.layers); /* for later */
}

static void end_boot(void)
{
    Scene show = { SCENE_SHOW };
    memcpy(show.layers, s.first, sizeof show.layers);
    go_to(&show, TRANSITION_WIPE, hash("RUN"), 0);
    director_restart_phrase();
}

static void change(const Decision *d)
{
    Scene next = s.scene;

    next.layers[d->layer] = d->effect;
    if (d->effect >= 0 && effects[d->layer][d->effect])
        effects[d->layer][d->effect]->init(d->seed);
    go_to(&next, d->transition, d->seed, 0);
}

static void direct(float dt, const Audio *audio, const BeatClock *clock)
{
    Decision d;

    director_update(dt, audio, clock, s.scene.layers, &d);
    if (d.tear) {
        s.tear = 0;
        s.tear_seed = d.seed;
    }
    if (d.change)
        change(&d);
}

/* Starts and ends the quiet screen. */
static void follow_silence(const Audio *audio)
{
    Scene quiet = { SCENE_QUIET };

    if (s.scene.kind == SCENE_SHOW && audio->silence >= QUIET_AFTER) {
        memcpy(quiet.layers, s.scene.layers, sizeof quiet.layers); /* to come back to */
        go_to(&quiet, TRANSITION_WIPE, 1, 0);
        s.quiet_time = 0;
    } else if (s.scene.kind == SCENE_QUIET && audio->silence == 0) {
        Scene show = s.scene;
        show.kind = SCENE_SHOW;
        go_to(&show, TRANSITION_WIPE, 2, 0);
        director_restart_phrase();
    }
}

void demo_update(float dt, const Audio *audio, const BeatClock *clock)
{
    Audio heard = *audio;
    int layer;

    heard.beat = clock->beat; /* the effects follow the clock */
    s.now += dt;
    s.since_title += dt;
    s.quiet_time += dt;
    s.tear += dt;
    s.part = min(1, s.part + dt / TRANSITION_SECONDS);
    s.bass += (audio->bass - s.bass) * approach(dt, 0.12f);
    s.wave = turn(s.wave, 3.5f * dt);

    if (s.scene.kind == SCENE_BOOT) {
        if (boot_update(dt))
            end_boot();
    } else {
        follow_silence(audio);
        if (s.scene.kind == SCENE_SHOW)
            direct(dt, audio, clock);
    }
    for (layer = 0; layer < LAYER_COUNT; layer++) {
        const Effect *e = effect_of(&s.scene, layer);
        const Effect *old = s.part < 1 ? effect_of(&s.before, layer) : NULL;
        if (e)
            e->update(dt, &heard);
        if (old && old != e)
            old->update(dt, &heard);
    }
    if ((is_party(&s.scene) || (s.part < 1 && is_party(&s.before)))
        && effect_of(&s.scene, LAYER_MAIN) != &fx_disco
        && !(s.part < 1 && effect_of(&s.before, LAYER_MAIN) == &fx_disco))
        fx_disco.update(dt, &heard);
    if (s.scene.kind == SCENE_SHOW && s.scene.layers[LAYER_BACKGROUND] == BACKGROUND_FIREWORKS
        && s.scene.layers[LAYER_MAIN] == MAIN_DANCER && dancer_struck())
        fireworks_salute();
}

static void draw_scene(Framebuffer *fb, const Scene *scene)
{
    static const int orders[2][4] = {
        { LAYER_BACKGROUND, LAYER_MAIN, LAYER_SCOPE, LAYER_TEXT },
        { LAYER_BACKGROUND, LAYER_SCOPE, LAYER_TEXT, LAYER_MAIN } /* the text would hide the legs */
    };
    int dancer = scene->layers[LAYER_MAIN] == MAIN_DANCER, i;
    const int *order = orders[dancer];

    if (scene->kind == FROZEN) {
        *fb = frozen;
    } else if (scene->kind == SCENE_BOOT) {
        boot_draw(fb);
    } else if (scene->kind == SCENE_QUIET) {
        quiet_draw(fb, s.quiet_time);
    } else {
        fb_set_colors(fb, C64_LIGHT_BLUE, C64_BLUE);
        fb_clear(fb);
        sprite_new_frame();
        /* The floor and the fire leave only the upper half free. */
        if (scene->layers[LAYER_BACKGROUND] == BACKGROUND_FLOOR
            || scene->layers[LAYER_BACKGROUND] == BACKGROUND_FIRE)
            space_set_view(62, 0.72f);
        else if (scene->layers[LAYER_BACKGROUND] == BACKGROUND_CITY)
            space_set_view(38, 0.45f); /* above the roofs */
        else
            space_set_view(90, 1);
        disco_set_place(is_party(scene) ? DISCO_PARTY
                        : scene->layers[LAYER_BACKGROUND] == BACKGROUND_FLOOR
                          || scene->layers[LAYER_BACKGROUND] == BACKGROUND_MAZE ? DISCO_FLOOR
                        : scene->layers[LAYER_BACKGROUND] == BACKGROUND_WORMHOLE ? DISCO_FUNNEL
                        : scene->layers[LAYER_BACKGROUND] == BACKGROUND_CITY ? DISCO_ROOFS
                        : DISCO_WALL);
        floor_dance(dancer);
        dancer_set_place(scene->layers[LAYER_BACKGROUND] == BACKGROUND_FLOOR ? DANCER_FLOOR
                                                                             : DANCER_PODIUM);
        fireworks_set_crowded(dancer || scene->layers[LAYER_MAIN] == MAIN_SOLID
                              || scene->layers[LAYER_MAIN] == MAIN_KNOT);
        wormhole_dim(scene->layers[LAYER_MAIN] == MAIN_DISCO);
        for (i = 0; i < 4; i++) {
            const Effect *e = effect_of(scene, order[i]);
            /* The wall of the rotozoomer is the title already. The director knows. */
            if (order[i] == LAYER_TEXT
                && scene->layers[LAYER_BACKGROUND] == BACKGROUND_ROTOZOOM)
                continue;
            if (order[i] == LAYER_MAIN && is_party(scene))
                fx_disco.draw(fb);
            if (e)
                e->draw(fb);
        }
        if (scene->layers[LAYER_SHIFTER] >= 0)
            shifter_wave(fb, s.wave, 1.5f + 7 * s.bass);
        fb_cover_border(fb);
        sprite_uncover(fb);
        return;
    }
    fb_cover_border(fb);
}

void demo_draw(Framebuffer *fb)
{
    static Framebuffer from, to;

    if (s.part < 1) {
        draw_scene(&from, &s.before);
        draw_scene(&to, &s.scene);
        transition_mix(fb, &from, &to, s.transition, s.part, s.transition_seed);
    } else {
        draw_scene(fb, &s.scene);
    }
    if (s.scene.kind == SCENE_SHOW)
        shifter_tear(fb, s.tear, s.tear_seed);

    if (flashguard_allows(fb, s.now)) {
        shown = *fb;
    } else {
        *fb = shown;
        s.held++;
    }
}

int demo_scene(void)
{
    return s.scene.kind;
}

int demo_changing(void)
{
    return s.part < 1;
}

int demo_pictures_held(void)
{
    return s.held;
}

int demo_layer(int layer)
{
    return s.scene.layers[layer];
}

void demo_set_layer(int layer, int effect)
{
    if (s.scene.kind != SCENE_SHOW || layer < 0 || layer >= LAYER_COUNT || effect < -1
        || effect >= effect_count[layer])
        return;
    s.scene.layers[layer] = effect;
    director_pause();
}

void demo_next(int layer)
{
    int next = demo_layer(layer) + 1;
    demo_set_layer(layer, next < effect_count[layer] ? next : -1);
}

void demo_change_now(void)
{
    if (s.scene.kind == SCENE_BOOT)
        end_boot();
    else
        director_go();
}
