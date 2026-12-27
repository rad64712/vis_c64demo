/* Runs the whole demo without Winamp, faster than real time: audio analysis, beat
** clock, director, transitions. Checks when and what it changes, and how much it flashes.
**
** demo_test [--part 1..11]      with test signals; the parts can run side by side
** demo_test --wav FILE               with a track
** Either with --out FOLDER to save pictures, --list to show each change. */
#include "audio.h"
#include "beatclock.h"
#include "demo.h"
#include "flashguard.h"
#include "image.h"
#include "source.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CHANGES 200

static const char *folder;
static int failures, list;

static void check(int ok, const char *who, const char *what)
{
    if (!ok) {
        printf("FAIL %s: %s\n", who, what);
        failures++;
    }
}

/* ---- flashing, measured apart from the plugin's own guard ---- */

/* A large change: a quarter of the picture gets brighter (or darker) by a tenth of the
** full range within 60 ms. Two opposite ones make a flash, as in WCAG 2.3.1. Looks at
** every fourth pixel and line. */
#define SAMPLES (FB_W / 4 * (FB_H / 4))
#define MAX_LARGE 5000
typedef struct {
    float before[4][SAMPLES]; /* the last few pictures */
    double time[4];
    int frames;
    double when[MAX_LARGE];
    int large, most;          /* most: large changes within one second */
    double most_time;
} Flashes;

static void watch(Flashes *f, const Framebuffer *fb, double t)
{
    static float table[16];
    float *now = f->before[f->frames % 4];
    int i, k, changed[2] = {0};

    if (table[1] == 0)
        for (i = 0; i < 16; i++) {
            double c[3];
            for (k = 0; k < 3; k++) {
                double v = (fb_palette[i] >> 8 * k & 255) / 255.0;
                c[k] = v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
            }
            table[i] = (float)(0.0722 * c[0] + 0.7152 * c[1] + 0.2126 * c[2]);
        }
    for (i = 0; i < SAMPLES; i++) {
        int up = 0, down = 0;
        float v = table[fb->px[i / (FB_W / 4) * 4 + 1][i % (FB_W / 4) * 4 + 1]];
        for (k = 1; k < 4 && k <= f->frames; k++) {
            int at = (f->frames - k) % 4;
            if (t - f->time[at] > 0.065)
                break;
            up |= v - f->before[at][i] >= 0.1f;
            down |= f->before[at][i] - v >= 0.1f;
        }
        changed[0] += up && !down;
        changed[1] += down && !up;
        now[i] = v;
    }
    f->time[f->frames++ % 4] = t;
    for (k = 0; k < 2; k++) {
        static double last[2];
        if (f->frames == 1)
            last[0] = last[1] = -1;
        if (changed[k] < SAMPLES / 4 || t - last[k] < 0.065 || f->large == MAX_LARGE)
            continue;
        last[k] = f->when[f->large++] = t;
        for (i = f->large - 1; i >= 0 && t - f->when[i] < 1; i--)
            ;
        if (f->large - 1 - i > f->most) {
            f->most = f->large - 1 - i;
            f->most_time = t;
        }
    }
}

/* ---- running the demo ---- */

typedef struct {
    int layer, effect;
    double time;
    int locked, beats; /* the clock at that moment */
} Change;

typedef struct {
    Change change[MAX_CHANGES];
    int changes;
    int used[LAYER_COUNT][MOST_EFFECTS + 1]; /* effect + 1 */
    int bad_pairs;
    float shown[LAYER_COUNT];  /* seconds with an effect in the layer */
    double show_from, quiet_from, seconds, draw_ms, mixed_ms_average;
    int held, frames, mixed, held_by[MOST_EFFECTS + 2];
    Flashes flashes;
} Result;

static void save(const Framebuffer *fb, const char *name, double t)
{
    static DWORD rgb[FB_W * FB_H];
    Image im = { FB_W, FB_H, rgb };
    char path[MAX_PATH];

    if (!folder)
        return;
    fb_to_rgb(fb, rgb);
    snprintf(path, sizeof path, "%s\\%s_%06.2f.png", folder, name, t);
    check(save_png(path, &im), name, "could not save the picture");
}

static double milliseconds(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000 / (double)f.QuadPart;
}

/* Every picture must follow the C64's rules that can be seen in it. */
static int border_is_clean(const Framebuffer *fb, int may_have_sprites)
{
    int x, y;
    for (y = 0; y < FB_H; y++) {
        int covered = 0;
        for (x = 0; x < FB_W; x++) {
            int screen = y >= SCREEN_Y && y < SCREEN_Y + SCREEN_H
                      && x >= SCREEN_X && x < SCREEN_X + SCREEN_W;
            if (fb->px[y][x] > 15)
                return 0;
            if (screen || fb->px[y][x] == fb->border[y])
                continue;
            covered++;
            if (x == 0 || x == FB_W - 1 || y == 0 || y == FB_H - 1)
                return 0; /* cut off at the edge of the picture */
        }
        if (covered > (may_have_sprites ? 8 * 24 : 0))
            return 0;
    }
    return 1;
}

static void run(const Source *src, const char *title, double seconds, double fps,
                const char *name, Result *r)
{
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    static Framebuffer fb;
    static Audio audio;
    static BeatClock clock;
    int layers[LAYER_COUNT], now[LAYER_COUNT], scene = -1, i, dirty = 0;
    double t = 0, dt = 1 / fps, mixed_ms = 0, last_save = 0, start, sprites_until = 0;

    memset(r, 0, sizeof *r);
    audio_reset(&audio);
    beatclock_reset(&clock);
    demo_init();
    demo_start(title);
    r->show_from = r->quiet_from = -1;
    for (i = 0; i < LAYER_COUNT; i++)
        layers[i] = demo_layer(i);
    while (t < seconds) {
        t += dt;
        source_fill(src, t, wave, 2, spectrum, 2);
        audio_update(&audio, spectrum, wave, src->channels, src->rate, (float)dt);
        beatclock_update(&clock, &audio, (float)dt);
        demo_update((float)dt, &audio, &clock);
        i = demo_pictures_held();
        start = milliseconds();
        demo_draw(&fb);
        start = milliseconds() - start;
        r->draw_ms += start;
        r->frames++;
        if (demo_pictures_held() > i)
            r->held_by[demo_scene() == SCENE_SHOW ? demo_layer(0) + 1 : 0]++;
        if (demo_changing()) {
            mixed_ms += start;
            r->mixed++;
        }
        /* Those of an old picture stay visible until the transition ends. */
        if (demo_scene() == SCENE_SHOW && demo_layer(LAYER_MAIN) == MAIN_BORDER)
            sprites_until = t + 1.1 + dt;
        dirty += !border_is_clean(&fb, t < sprites_until);
        watch(&r->flashes, &fb, t);

        if (demo_scene() != scene) {
            scene = demo_scene();
            if (list)
                printf("%7.2f s: %s\n", t, scene == SCENE_BOOT ? "boot screen"
                       : scene == SCENE_SHOW ? "show" : "quiet screen");
            if (scene == SCENE_SHOW && r->show_from < 0) {
                r->show_from = t;
                for (i = 0; i < LAYER_COUNT; i++)
                    layers[i] = demo_layer(i);
            }
            if (scene == SCENE_QUIET)
                r->quiet_from = t;
        }
        for (i = 0; i < LAYER_COUNT; i++)
            now[i] = demo_layer(i);
        r->bad_pairs += scene == SCENE_SHOW && !director_fits(now);
        if (scene != SCENE_BOOT)
            for (i = 0; i < LAYER_COUNT; i++) {
                r->used[i][demo_layer(i) + 1] = 1;
                if (demo_layer(i) >= 0)
                    r->shown[i] += (float)dt;
                if (demo_layer(i) == layers[i])
                    continue;
                layers[i] = demo_layer(i);
                if (r->changes < MAX_CHANGES) {
                    Change c = { 0 };
                    c.layer = i;
                    c.effect = layers[i];
                    c.time = t;
                    c.locked = clock.locked;
                    c.beats = clock.count;
                    r->change[r->changes++] = c;
                }
                if (list)
                    printf("%7.2f s: layer %d shows %d, %s\n", t, i, layers[i],
                           clock.locked ? "on the beat" : "no clear beat");
            }
        if (t - last_save > (demo_changing() ? 0.22 : 7)) {
            save(&fb, name, t);
            last_save = t;
        }
    }
    r->seconds = t;
    r->draw_ms /= r->frames;
    r->mixed_ms_average = r->mixed ? mixed_ms / r->mixed : 0;
    r->held = demo_pictures_held();
    check(!dirty, name, "something is drawn over the border");
}

static double shortest_gap(const Result *r, double *longest)
{
    double shortest = 1e9;
    int i;

    *longest = 0;
    for (i = 0; i < r->changes; i++) {
        double gap = r->change[i].time - (i ? r->change[i - 1].time : r->show_from);
        *longest = max(*longest, gap);
        shortest = min(shortest, gap);
    }
    return shortest;
}

static void report(const Result *r, const char *name)
{
    double longest, shortest = shortest_gap(r, &longest);

    printf("%-14s %3d changes, %.1f to %.1f s apart; title shown %.0f%% of the time; "
           "at most %d large changes a second (at %.1f s), %d of %d pictures held; "
           "%.2f ms per picture, %.2f in transitions\n", name, r->changes,
           r->changes ? shortest : 0, longest,
           r->shown[LAYER_TEXT] * 100 / (r->seconds - r->show_from),
           r->flashes.most, r->flashes.most_time, r->held, r->frames, r->draw_ms,
           r->mixed_ms_average);
    if (r->held)
        printf("   held: %d with raster bars, %d with plasma, %d without the show\n",
               r->held_by[1], r->held_by[2], r->held_by[3]);
    check(!r->changes || shortest > MIN_CHANGE_GAP - 0.1, name, "changes too quickly");
    check(!r->bad_pairs, name, "effects that do not fit together");
    check(r->flashes.most <= 6, name, "more than three large flashes in a second");
}

static int same_order(const Result *a, const Result *b)
{
    int i, n = min(a->changes, b->changes);
    for (i = 0; i < n; i++)
        if (a->change[i].layer != b->change[i].layer
            || a->change[i].effect != b->change[i].effect)
            return 0;
    return n > 0;
}

static void print_used(const Result *r)
{
    static const char *const names[LAYER_COUNT][MOST_EFFECTS] = {
        { "raster", "plasma", "landscape", "rotozoom", "tunnel", "kaleido", "floor", "fire",
          "glow", "chars", "city", "dots", "moire", "wormhole",
          "fireworks", "maze" },
        { "chain", "starfield", "vector", "sphere", "twister", "kefrens", "border", "solid",
          "knot", "disco", "dancer" },
        { "sine", "dycp", "big" }, { "scope" }, { "shifter" }
    };
    int i, k;
    printf("   shown:");
    for (i = 0; i < LAYER_COUNT; i++)
        for (k = 0; k < MOST_EFFECTS; k++)
            if (r->used[i][k + 1])
                printf(" %s", names[i][k]);
    printf("\n");
}

/* The director alone, for many titles of three minutes each. With fewer, the shares would
** depend on luck. */
#define SONGS 400
static void test_director(void)
{
    static BeatClock clock;
    static Audio audio;
    int shown[LAYER_COUNT][MOST_EFFECTS + 1] = {{0}}, all[LAYER_COUNT] = {
        BACKGROUNDS, MAINS, TEXTS, 1, 1
    };
    int title, n, i, k, changes = 0, bad = 0, wrong = 0, unseen = 0;

    audio.energy = 0.6f;
    clock.locked = 1;
    for (title = 1; title <= SONGS; title++) {
        int layers[LAYER_COUNT];
        Decision d;
        director_start(title * 7919u, layers);
        clock.count = 0;
        for (n = 1; n <= 50 * 180; n++) {
            clock.beat = n % 25 == 0;
            clock.count += clock.beat;
            director_update(0.02f, &audio, &clock, layers, &d);
            if (d.change) {
                wrong += layers[d.layer] == d.effect;
                unseen += d.layer == LAYER_TEXT && layers[0] == BACKGROUND_ROTOZOOM;
                layers[d.layer] = d.effect;
                changes++;
            }
            bad += !director_fits(layers);
            for (i = 0; i < LAYER_COUNT; i++)
                shown[i][layers[i] + 1]++;
        }
    }
    printf("director: %d changes in %d songs; share of the time:", changes, SONGS);
    for (i = 0; i < LAYER_COUNT; i++) {
        printf(" [");
        for (k = 0; k <= all[i]; k++) {
            int percent = (int)(shown[i][k] / (SONGS * 50 * 1.8));
            printf(k ? " %d" : "none %d,", percent);
            check(k == 0 || percent >= 5, "director", "an effect is hardly ever shown");
            check(i != LAYER_BACKGROUND || percent <= 25, "director",
                  "one background is shown too often");
        }
        printf("]");
    }
    printf("\n");
    fflush(stdout);
    check(!bad, "director", "it combines effects that do not fit");
    check(!wrong, "director", "a change that changes nothing");
    check(!unseen, "director", "the text changes while the rotozoomer hides it");
    check(changes > 10 * SONGS, "director", "too few changes");
}

static const unsigned ALL[LAYER_COUNT] = {
    (1u << BACKGROUNDS) - 1, (1u << MAINS) - 1, (1u << TEXTS) - 1, 1, 1
};

/* 1 if this pair can appear when only these effects are allowed. */
static int pair_fits(int background, int main)
{
    int layers[LAYER_COUNT] = { background, main, -1, -1, -1 };
    return director_fits(layers);
}

static int has_partner(unsigned backgrounds, int main)
{
    int i;
    for (i = 0; i < BACKGROUNDS; i++)
        if ((backgrounds >> i & 1) && pair_fits(i, main))
            return 1;
    return 0;
}

/* 1 if all has been seen that can appear with these backgrounds and main effects. */
static int all_shown(unsigned b, unsigned m, const unsigned *allowed, const unsigned *seen)
{
    unsigned text = allowed[LAYER_TEXT];
    int k;
    /* The big letters go with none of these. */
    if (!(b & ~(1u << BACKGROUND_ROTOZOOM | 1u << BACKGROUND_CITY | 1u << BACKGROUND_FIREWORKS)))
        text &= ~(1u << TEXT_BIG);
    /* The rotozoomer hides the text. */
    if (seen[LAYER_BACKGROUND] != b
        || (seen[LAYER_TEXT] != text && b != 1u << BACKGROUND_ROTOZOOM)
        || seen[LAYER_SHIFTER] != allowed[LAYER_SHIFTER])
        return 0;
    for (k = 0; k < MAINS; k++)
        if ((m >> k & 1) && !(seen[LAYER_MAIN] >> k & 1) && has_partner(b, k))
            return 0;
    return 1;
}

/* Whether exactly the same goes with both backgrounds, or both main effects. */
static int same_partners(int layer, int a, int b)
{
    int l[LAYER_COUNT], other, from = layer == LAYER_MAIN ? 0 : -1;

    for (other = from; other < (layer == LAYER_MAIN ? BACKGROUNDS : MAINS); other++)
        for (l[2] = -1; l[2] < TEXTS; l[2]++)
            for (l[3] = -1; l[3] < 1; l[3]++)
                for (l[4] = -1; l[4] < 1; l[4]++) {
                    int fits;
                    l[LAYER_BACKGROUND + LAYER_MAIN - layer] = other;
                    l[layer] = a;
                    fits = director_fits(l);
                    l[layer] = b;
                    if (fits != director_fits(l))
                        return 0;
                }
    return 1;
}

/* Whether a selection is like one with an earlier effect instead of a later one. */
static int is_alike(unsigned chosen, const unsigned *needs, int count)
{
    int i;
    for (i = 0; i < count; i++)
        if ((chosen >> i & 1) && (needs[i] & ~chosen))
            return 1;
    return 0;
}

/* F4 in Debug builds can turn the background off. Then the next change brings one. */
static void test_no_background(void)
{
    static BeatClock clock;
    static Audio audio;
    int main, n;

    for (main = -1; main < MAINS; main++) {
        demo_init();
        demo_change_now(); /* ends the boot screen */
        for (n = 0; n < 100; n++)
            demo_update(0.02f, &audio, &clock);
        demo_set_layer(LAYER_BACKGROUND, -1);
        demo_set_layer(LAYER_MAIN, main);
        demo_change_now();
        demo_update(0.02f, &audio, &clock);
        check(demo_layer(LAYER_BACKGROUND) >= 0, "no background", "the next change brings none");
    }
}

/* Every selection of backgrounds and main effects that the user can make, with random
** others: the director must always end, show only what is allowed, and show all of it
** that has a partner. Effects with the same partners can stand in for each other, so of
** selections that differ only in that, one is enough. There are still so many that each eighth
** is a part of its own. */
static void test_selections(int eighth)
{
    static BeatClock clock;
    static Audio audio;
    unsigned b, m, rng = 1 + eighth, needs[2][MOST_EFFECTS] = {{0}};
    int n, i, k, sets = 0, skipped = 0, forbidden = 0, bad = 0, missing = 0, lonely = 0;
    int slow = 0, most = 0;

    director_allow(ALL);
    for (n = 0; n < 2; n++)
        for (i = 0; i < (n ? MAINS : BACKGROUNDS); i++)
            for (k = 0; k < i; k++)
                if (same_partners(n, i, k))
                    needs[n][i] |= 1u << k;
    for (b = eighth ? eighth : 8; b <= ALL[0]; b += 8) {
        for (m = 0; m <= ALL[1]; m++) {
            unsigned allowed[LAYER_COUNT] = { b, m }, seen[LAYER_COUNT] = {0};
            int layers[LAYER_COUNT];

            if (is_alike(b, needs[0], BACKGROUNDS) || is_alike(m, needs[1], MAINS)) {
                skipped++;
                continue;
            }
            for (i = LAYER_TEXT; i < LAYER_COUNT; i++)
                allowed[i] = rng_next(&rng) >> 8 & ALL[i];
            director_allow(allowed);
            director_start(rng_next(&rng), layers);
            /* 30 changes, and more only while something has not been shown yet: then it may
            ** just be bad luck. */
            for (n = 0; n < 5000 && (n < 30 || !all_shown(b, m, allowed, seen)); n++) {
                Decision d;
                for (i = 0; i < LAYER_COUNT; i++)
                    if (layers[i] >= 0) {
                        forbidden += !(allowed[i] >> layers[i] & 1);
                        seen[i] |= 1u << layers[i];
                    }
                bad += !director_fits(layers);
                director_go(); /* the next change at once */
                director_update(0.02f, &audio, &clock, layers, &d);
                if (d.change)
                    layers[d.layer] = d.effect;
            }
            slow += n > 60; /* most need about 35 */
            most = max(most, n);
            missing += !all_shown(b, m, allowed, seen);
            for (k = 0; k < MAINS; k++)
                lonely += (m >> k & 1) && !has_partner(b, k);
            sets++;
        }
    }
    director_allow(ALL);
    printf("selections: %d, and %d alike; %d forbidden effects, %d bad pairs, %d effects never shown; "
           "%d times a main effect had no partner; %d needed more than 60 changes, at most %d\n",
           sets, skipped, forbidden, bad, missing, lonely, slow, most);
    check(!forbidden, "selections", "an effect appears that is not allowed");
    check(!bad, "selections", "effects that do not fit");
    check(!missing, "selections", "an allowed effect never appears");
}

/* Settings that change in each scene of a running demo. */
static void test_options(void)
{
    static const unsigned few[LAYER_COUNT] = { 1u << BACKGROUND_FIRE, 1u << MAIN_SPHERE };
    static BeatClock clock;
    static Audio loud, silent;
    static Framebuffer fb;
    int n, before[LAYER_COUNT], i, same = 1;

    loud.energy = 0.5f;
    silent.silence = 10;
    demo_set_options(ALL, 0);
    demo_init();
    demo_start("OPTIONS");
    check(demo_scene() == SCENE_SHOW, "options", "a boot screen although it is turned off");
    demo_set_options(ALL, 1);
    demo_init();
    demo_start("OPTIONS");
    check(demo_scene() == SCENE_BOOT, "options", "no boot screen although it is turned on");
    demo_set_options(few, 1);
    check(demo_scene() == SCENE_BOOT, "options", "new settings end the boot screen");
    demo_change_now();
    check(demo_layer(LAYER_BACKGROUND) == BACKGROUND_FIRE, "options",
          "new settings are forgotten after the boot screen");
    demo_set_options(ALL, 1);
    for (i = 0; i < LAYER_COUNT; i++)
        before[i] = demo_layer(i);
    demo_set_options(ALL, 1);
    for (i = 0; i < LAYER_COUNT; i++)
        same &= before[i] == demo_layer(i);
    check(same, "options", "the same settings again change the demo");
    demo_set_options(few, 1);
    check(demo_layer(LAYER_BACKGROUND) == BACKGROUND_FIRE && demo_layer(LAYER_TEXT) < 0,
          "options", "a running demo ignores new settings");
    for (n = 0; n < 200; n++) {
        demo_update(0.02f, n < 100 ? &loud : &silent, &clock);
        demo_draw(&fb);
    }
    check(demo_scene() == SCENE_QUIET, "options", "no quiet screen");
    demo_set_options(ALL, 1);
    demo_set_options(few, 1);
    check(demo_scene() == SCENE_QUIET, "options", "new settings end the quiet screen");
    demo_update(0.02f, &loud, &clock);
    check(demo_scene() == SCENE_SHOW && demo_layer(LAYER_BACKGROUND) == BACKGROUND_FIRE,
          "options", "new settings are forgotten after the quiet screen");
    demo_set_options(ALL, 1);
}

static int track(const char *path)
{
    static Result a;
    Source src;
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path, *error;
    char title[64], *dot;

    source_init(&src, SIG_WAV);
    error = source_open_wav(&src, path);
    if (error) {
        fprintf(stderr, "FAIL: %s: %s\n", path, error);
        source_close(&src);
        return 1;
    }
    snprintf(title, sizeof title, "%.50s", name);
    if ((dot = strchr(title, '.')) != NULL)
        *dot = 0;
    CharUpperA(title);
    run(&src, title, (double)src.length / src.rate, 47, title, &a);
    source_close(&src);
    title[13] = 0;
    report(&a, title);
    print_used(&a);
    return failures != 0;
}

/* The kick signal: changes come on every 16th or 32nd beat. */
static void test_beat(void)
{
    static Result a, b, c;
    Source src;
    int i, wrong = 0;

    source_init(&src, SIG_KICK);
    source_render(&src, 120.1);
    run(&src, "FIRST TITLE", 120, 50, "kick", &a);
    run(&src, "FIRST TITLE", 120, 25, "kick25", &b);
    run(&src, "ANOTHER TITLE", 120, 50, "kick2", &c);
    source_close(&src);
    report(&a, "kick");
    report(&b, "kick, 25 fps");
    report(&c, "kick, title 2");
    check(a.show_from > 3 && a.show_from < 4, "kick", "the boot screen does not take 3 to 4 s");
    for (i = 1; i < a.changes; i++) {
        double beats = (a.change[i].time - a.change[i - 1].time) * 2;
        if (fabs(beats - 16) > 0.2 && fabs(beats - 32) > 0.2) {
            printf("change %d after %.2f beats\n", i, beats);
            wrong++;
        }
        wrong += !a.change[i].locked;
    }
    check(a.changes >= 5, "kick", "too few changes");
    check(!wrong, "kick", "changes are not on the 16th or 32nd beat");
    check(same_order(&a, &b), "kick", "another order at another frame rate");
    check(!same_order(&a, &c), "kick", "two titles have the same order");
}

static void test_no_beat(void)
{
    static Result a;
    Source src;
    int i, wrong = 0;

    source_init(&src, SIG_NOISE);
    run(&src, "NOISE", 100, 50, "noise", &a);
    source_close(&src);
    report(&a, "noise");
    for (i = 0; i < a.changes; i++) {
        double gap = a.change[i].time - (i ? a.change[i - 1].time : a.show_from);
        wrong += gap < 14.9 || gap > 20.1;
    }
    check(a.changes >= 4 && !wrong, "noise", "changes are not 15 to 20 s apart");
}

/* Each background alone, then the main effects that cover the most, with the signals that make them move and flash the most. */
static void test_backgrounds(int first, int last)
{
    static const struct { const char *name; int signal; double bpm; } cases[] = {
        { "kick, 170 BPM", SIG_KICK, 170 }, { "loud noise", SIG_NOISE, 120 },
        { "kick, hats, noise", SIG_MIX, 140 }
    };
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    static Framebuffer fb;
    static Flashes seen;
    static BeatClock clock;
    static Audio audio;
    int picture, k, n, seed;

    for (k = first; k <= last; k++) {
        Source src;
        source_init(&src, cases[k].signal);
        src.bpm = cases[k].bpm;
        printf("flashes with %-17s large changes a second / pictures held of 1000:",
               cases[k].name);
        for (picture = 0; picture < BACKGROUNDS + 13; picture++) {
            /* The last twelve: Kefrens bars, border sprites, solid shapes, ball knot, disco ball
            ** and dancer, each over raster bars and over the tunnel (from solid shapes on: the floor).
            ** Then the dancer once more, with the fireworks. */
            int bars = picture >= BACKGROUNDS, held = 0, most = 0;
            static const int mains[7] = { MAIN_KEFRENS, MAIN_BORDER, MAIN_SOLID, MAIN_KNOT,
                                          MAIN_DISCO, MAIN_DANCER, MAIN_DANCER };
            int main = !bars ? -1 : mains[(picture - BACKGROUNDS) / 2];
            int other = main >= MAIN_SOLID ? BACKGROUND_FLOOR : BACKGROUND_TUNNEL;
            int background = !bars ? picture : picture == BACKGROUNDS + 12 ? BACKGROUND_FIREWORKS
                           : (picture - BACKGROUNDS) % 2 ? other : BACKGROUND_RASTER;
            for (seed = 0; seed < 2; seed++) {
                memset(&seen, 0, sizeof seen);
                audio_reset(&audio);
                beatclock_reset(&clock);
                demo_init();
                demo_start(seed ? "FLASHING" : "OPERATION LIBERTY BELL");
                demo_change_now();
                demo_set_layer(LAYER_BACKGROUND, background);
                demo_set_layer(LAYER_MAIN, main);
                demo_set_layer(LAYER_TEXT, -1);
                for (n = 1; n <= 500; n++) {
                    source_fill(&src, n * 0.02, wave, 2, spectrum, 2);
                    audio_update(&audio, spectrum, wave, 2, src.rate, 0.02f);
                    beatclock_update(&clock, &audio, 0.02f);
                    demo_update(0.02f, &audio, &clock);
                    demo_draw(&fb);
                    watch(&seen, &fb, n * 0.02);
                }
                held += demo_pictures_held();
                most = max(most, seen.most);
            }
            printf(" %d/%d", most, held);
            check(most <= 6, bars ? "main effect" : "background", "more than three large flashes in a second");
            check(held <= 10, bars ? "main effect" : "background", "the flash guard makes it stutter");
        }
        printf("\n");
        source_close(&src);
    }
}

/* The worst case for flicker: both traces of the oscilloscope full of loud noise. */
static void test_noisy_scope(void)
{
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    static Framebuffer fb;
    static Flashes seen;
    static BeatClock clock;
    static Audio audio;
    Source src;
    int background, n;

    source_init(&src, SIG_NOISE);
    for (background = 0; background < BACKGROUNDS; background++) {
        int layers[LAYER_COUNT] = { background, -1, 0, 0, -1 };
        if (background < 2)
            layers[LAYER_MAIN] = MAIN_STARFIELD;
        if (!director_fits(layers))
            continue;
        memset(&seen, 0, sizeof seen);
        audio_reset(&audio);
        beatclock_reset(&clock);
        demo_init();
        demo_change_now();
        demo_set_layer(LAYER_BACKGROUND, background);
        demo_set_layer(LAYER_MAIN, layers[LAYER_MAIN]);
        demo_set_layer(LAYER_SCOPE, 0);
        for (n = 1; n <= 50 * 20; n++) {
            source_fill(&src, n * 0.02, wave, 2, spectrum, 2);
            audio_update(&audio, spectrum, wave, 2, src.rate, 0.02f);
            beatclock_update(&clock, &audio, 0.02f);
            demo_update(0.02f, &audio, &clock);
            demo_draw(&fb);
            watch(&seen, &fb, n * 0.02);
        }
        printf("noisy scope, background %d: at most %d large changes a second, "
               "%d of 1000 pictures held\n", background, seen.most, demo_pictures_held());
        check(seen.most <= 6, "noisy scope", "more than three large flashes in a second");
        check(demo_pictures_held() < 20, "noisy scope", "the flash guard makes it stutter");
    }
    source_close(&src);
}

/* A kick that stops: the quiet screen comes. */
static void test_silence(void)
{
    static Result a;
    Source src;

    source_init(&src, SIG_KICK);
    src.change_at = 20.1;
    run(&src, "SILENCE", 30, 50, "silence", &a);
    source_close(&src);
    report(&a, "then silence");
    check(a.quiet_from > 21.9 && a.quiet_from < 23.5, "silence",
          "the quiet screen does not come after 2 s");
}

/* A black and white strobe must be stopped, a slow one not. */
static void test_guard(void)
{
    static Framebuffer fb, last;
    static Flashes seen;
    static const double hz[] = { 1, 2.5, 5, 12, 25 };
    int k, n, held;

    for (k = 0; k < 5; k++) {
        memset(&seen, 0, sizeof seen);
        flashguard_reset();
        held = 0;
        for (n = 1; n <= 50 * 6; n++) {
            double t = n * 0.02;
            int color = fmod(t * hz[k], 1) < 0.5 ? C64_WHITE : C64_BLUE;
            fb_set_colors(&fb, color, color);
            fb_clear(&fb);
            if (flashguard_allows(&fb, t))
                last = fb;
            else
                held++;
            watch(&seen, &last, t);
        }
        printf("flash guard, %4.1f flashes a second: %d of 300 pictures held, "
               "at most %d changes a second\n", hz[k], held, seen.most);
        check(seen.most <= 6, "flash guard", "lets too many flashes through");
        check(hz[k] > 3 || !held, "flash guard", "stops harmless changes");
    }

    /* Turned off, it lets everything through. Turned on again, it works at once. */
    for (k = 0; k < 2; k++) {
        flashguard_enable(k);
        flashguard_reset();
        for (n = 1, held = 0; n <= 50 * 6; n++) {
            fb_set_colors(&fb, n / 2 % 2 ? C64_WHITE : C64_BLUE, C64_BLUE);
            fb_set_colors(&fb, fb.border[0], fb.border[0]);
            fb_clear(&fb);
            held += !flashguard_allows(&fb, n * 0.02);
        }
        check(k ? held > 50 : !held, "flash guard", "cannot be turned off and on");
    }
}

int main(int argc, char **argv)
{
    const char *wav = NULL;
    int i, part = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--list")) {
            list = 1;
        } else if (!strcmp(argv[i], "--wav") && i + 1 < argc) {
            wav = argv[++i];
        } else if (!strcmp(argv[i], "--part") && i + 1 < argc
                   && atoi(argv[i + 1]) >= 1 && atoi(argv[i + 1]) <= 11) {
            part = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--out") && i + 1 < argc) {
            folder = argv[++i];
            CreateDirectoryA(folder, NULL);
        } else {
            fprintf(stderr, "demo_test [--part 1..11 | --wav FILE] [--out FOLDER] [--list]\n");
            return 2;
        }
    }
    if (wav)
        return track(wav);
    if (!part || part == 1) {
        test_guard();
        test_director();
        test_selections(0);
        test_options();
        test_no_background();
        test_no_beat();
        test_silence();
    }
    if (!part || part == 2)
        test_beat();
    if (!part || part == 3)
        test_backgrounds(0, 1);
    if (!part || part == 4) {
        test_backgrounds(2, 2);
        test_noisy_scope();
    }
    for (i = 1; i < 8; i++)
        if (!part || part == 4 + i)
            test_selections(i);
    printf(failures ? "%d check(s) FAILED\n" : "demo_test OK\n", failures);
    return failures != 0;
}
