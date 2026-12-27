/* Tests the effects without Winamp or a window, with constant audio levels and a
** beat every 0.48 s. Exit code 0: passed.
**
** effect_test [--part 1|2|3] [folder for pictures]   the parts can run side by side */
#include "demo.h"
#include "effects/dancer.h"
#include "effects/disco.h"
#include "effects/fireworks.h"
#include "effects/maze.h"
#include "effects/screens.h"
#include "effects/scroller.h"
#include "effects/vector.h"
#include "font.h"
#include "image.h"
#include "shifter.h"
#include "sprite.h"
#include "title.h"
#include "transition.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BEAT_SECONDS 0.48

static int failures;
static const char *folder;

static void check(int ok, const char *who, const char *what)
{
    if (!ok) {
        printf("FAIL %s: %s\n", who, what);
        failures++;
    }
}

static void save(const Framebuffer *fb, const char *name)
{
    static DWORD rgb[FB_W * FB_H];
    Image im = { FB_W, FB_H, rgb };
    char path[MAX_PATH];

    if (!folder)
        return;
    fb_to_rgb(fb, rgb);
    snprintf(path, sizeof path, "%s\\%s.png", folder, name);
    check(save_png(path, &im), name, "could not save the picture");
}

/* ---- running effects ---- */

static unsigned char wave[2][AUDIO_SAMPLES];

static Audio make_audio(float level, int amplitude)
{
    Audio a = {0};
    int i;

    for (i = 0; i < AUDIO_SAMPLES; i++)
        wave[0][i] = wave[1][i] = (unsigned char)(signed char)(amplitude * sinf(i * 0.0627f));
    a.bass = a.mid = a.treble = a.energy = level;
    for (i = 0; i < AUDIO_BANDS; i++)
        a.bands[i] = level * (0.7f + 0.3f * sinf(i * 1.3f));
    a.waveform = wave;
    a.channels = 2;
    return a;
}

/* Draws one effect the way demo_draw would. */
static void draw_effect(const Effect *e, Framebuffer *fb)
{
    fb_set_colors(fb, C64_LIGHT_BLUE, C64_BLUE);
    fb_clear(fb);
    sprite_new_frame();
    e->draw(fb);
    fb_cover_border(fb);
    sprite_uncover(fb);
}

static int beat_at(int frame, int fps)
{
    int every = (int)(BEAT_SECONDS * fps + 0.5);
    return frame % every == 0;
}

/* Treble hits, between the beats. */
static int hit_at(int frame, int fps)
{
    int every = (int)(BEAT_SECONDS * fps + 0.5);
    return frame % every == (int)(BEAT_SECONDS * fps / 2.5 + 0.5);
}

static void run_effect(const Effect *e, unsigned seed, int fps, float seconds, Framebuffer *fb)
{
    Audio a = make_audio(0.6f, 100);
    int i, n = (int)(seconds * fps + 0.5f);

    e->init(seed);
    for (i = 1; i <= n; i++) {
        a.beat = beat_at(i, fps);
        a.hit = hit_at(i, fps) ? 0.7f : 0;
        e->update(1.0f / fps, &a);
    }
    draw_effect(e, fb);
}

static int differing_pixels(const Framebuffer *a, const Framebuffer *b)
{
    int i, n = 0;
    for (i = 0; i < FB_W * FB_H; i++)
        n += a->px[0][i] != b->px[0][i];
    return n;
}

/* ---- checks ---- */

static void test_common(const Effect *e, const char *file)
{
    static Framebuffer a, b;
    char name[64];
    int i, changed, moved = 0;

    run_effect(e, 1, 50, 6, &a);
    run_effect(e, 1, 50, 6, &b);
    check(differing_pixels(&a, &b) == 0, e->name, "the same seed gives another picture");

    run_effect(e, 1, 25, 6, &b);
    changed = differing_pixels(&a, &b);
    printf("%-13s 25 against 50 fps: %.2f%% of pixels differ", e->name,
           changed * 100.0 / (FB_W * FB_H));

    if (e != &fx_scope) {
        run_effect(e, 2, 50, 6, &b);
        check(differing_pixels(&a, &b) > 100, e->name, "another seed changes nothing");
        run_effect(e, 1, 50, 6.5f, &b);
        moved = differing_pixels(&a, &b);
        check(moved > 100, e->name, "it does not move");
    }
    printf(", half a second later: %.2f%%\n", moved * 100.0 / (FB_W * FB_H));
    /* Small effects cover few pixels, so compare with how much really changes. */
    check(changed <= moved / 4, e->name, "the motion depends on the frame rate");
    for (i = 1; i <= 3; i++) {
        run_effect(e, i, 50, 4.0f + i, &a);
        snprintf(name, sizeof name, "%s_%d", file, i);
        save(&a, name);
    }
}

/* Color changes only from line to line, across the whole picture. */
static void test_raster(void)
{
    static Framebuffer fb;
    int seed, x, y, wrong = 0;

    for (seed = 1; seed <= 20; seed++) {
        run_effect(&fx_raster, seed, 50, seed * 0.7f, &fb);
        for (y = 0; y < FB_H; y++)
            for (x = 1; x < FB_W; x++)
                wrong += fb.px[y][x] != fb.px[y][0];
    }
    check(wrong == 0, "raster bars", "a line has more than one color");
}

/* Full-screen patterns: two colors per cell. */
static void test_cells(void)
{
    static Framebuffer fb;
    static const Effect *const users[] = {
        &fx_plasma, &fx_rotozoom, &fx_tunnel, &fx_kaleido, &fx_fire,
        &fx_glow, &fx_chars, &fx_moire
    };
    int k, seed, cx, cy, x, y;

    for (k = 0; k < 8; k++) {
        int wrong = 0, most = 0;
        for (seed = 1; seed <= 20; seed++) {
            unsigned all = 0;
            int colors = 0;
            run_effect(users[k], seed, 50, seed * 0.7f, &fb);
            for (cy = 0; cy < SCREEN_H; cy += 8)
                for (cx = 0; cx < SCREEN_W; cx += 8) {
                    unsigned seen = 0;
                    for (y = 0; y < 8; y++)
                        for (x = 0; x < 8; x++)
                            seen |= 1u << fb.px[SCREEN_Y + cy + y][SCREEN_X + cx + x];
                    all |= seen;
                    seen &= seen - 1;
                    wrong += (seen & (seen - 1)) != 0;
                }
            for (; all; all &= all - 1)
                colors++;
            most = max(most, colors);
        }
        printf("%-13s up to %d colors, %d cells with more than two\n", users[k]->name,
               most, wrong);
        check(!wrong, users[k]->name, "a cell has more than two colors");
        check(most >= 3, users[k]->name, "almost no colors");
    }
}

static void test_floor(void)
{
    static Framebuffer fb;
    int seed, x, y, wrong = 0, tiled = 0;

    for (seed = 1; seed <= 20; seed++) {
        run_effect(&fx_floor, seed, 50, seed * 0.7f, &fb);
        for (y = 0; y < SCREEN_H; y++) {
            unsigned seen = 0;
            for (x = 0; x < SCREEN_W; x++)
                seen |= 1u << fb.px[SCREEN_Y + y][SCREEN_X + x];
            seen &= seen - 1;
            tiled += seen != 0;
            wrong += (seen & (seen - 1)) != 0;
        }
    }
    check(!wrong, "checkerboard", "a line has more than two colors");
    check(tiled > 20 * 60, "checkerboard", "hardly any tiles");
}

/* As in multicolor mode: double-wide pixels, and on each line three colors besides the
** background. The trails must never end before the bottom. */
static void test_kefrens(void)
{
    static Framebuffer fb;
    Audio a = make_audio(0, 100);
    int seed, n, x, y, narrow = 0, wrong = 0, ended = 0, covered = 0, pictures = 0;

    for (seed = 1; seed <= 20; seed++) {
        fx_kefrens.init(seed);
        for (n = 1; n <= 500; n++) {
            a.bass = n / 100 % 2 ? 1.0f : 0.0f;
            a.beat = beat_at(n, 50);
            fx_kefrens.update(0.02f, &a);
            if (n % 7)
                continue;
            fb_set_colors(&fb, C64_BLACK, C64_BLACK); /* no color of the ribbon */
            fb_clear(&fb);
            fx_kefrens.draw(&fb);
            pictures++;
            for (y = 0; y < SCREEN_H; y++) {
                const unsigned char *p = &fb.px[SCREEN_Y + y][SCREEN_X];
                unsigned seen = 1u << fb.background[SCREEN_Y + y];
                int colors = 0;
                for (x = 0; x < SCREEN_W; x++) {
                    int behind = p[x] == fb.background[SCREEN_Y + y];
                    seen |= 1u << p[x];
                    narrow += x % 2 && p[x] != p[x - 1];
                    covered += !behind;
                    if (y && behind)
                        ended += p[x - FB_W] != fb.background[SCREEN_Y + y - 1];
                }
                for (; seen; seen &= seen - 1)
                    colors++;
                wrong += colors > 4;
            }
        }
    }
    printf("Kefrens bars  cover %d%% of the screen, %d lines with more than four colors\n",
           (int)(covered * 100.0 / pictures / (SCREEN_W * SCREEN_H)), wrong);
    check(!wrong, "Kefrens bars", "a line has more than four colors");
    check(!narrow, "Kefrens bars", "a pixel is not double-wide");
    check(!ended, "Kefrens bars", "a trail ends above the bottom");
}

/* The wall of letters must work with any title. */
static void test_rotozoom(void)
{
    static Framebuffer fb;
    static char longest[2000];
    static const char *const titles[] = { "", "   ", "A", "AB C", "\x7f\x01", longest };
    int k, x, y;

    memset(longest, 'W', sizeof longest - 1);
    for (k = 0; k < 6; k++) {
        int letters = 0;
        scroller_set_text(titles[k]);
        run_effect(&fx_rotozoom, 3, 50, 2, &fb);
        for (y = 0; y < SCREEN_H; y++)
            for (x = 0; x < SCREEN_W; x++)
                letters += fb.px[SCREEN_Y + y][SCREEN_X + x] != fb.background[SCREEN_Y + y];
        letters = letters * 100 / (SCREEN_W * SCREEN_H);
        check(k == 4 || (letters > 15 && letters < 70), "rotozoomer", "no letters");
    }
    scroller_set_text("HELLO WORLD 1234");
}

/* Bitmap effects on a black background: one color per cell besides it. The sky of the
** landscape is made of line colors, so there only the ground counts. */
static void test_bitmaps(void)
{
    static Framebuffer fb;
    static const Effect *const users[] = { &fx_vector, &fx_sphere, &fx_landscape, &fx_dots };
    int k, seed, cx, cy, x, y;

    for (k = 0; k < 4; k++) {
        int wrong = 0, fewest = FB_W * FB_H;
        for (seed = 1; seed <= 30; seed++) {
            int pixels = 0;
            Audio a = make_audio(seed % 3 * 0.5f, 100);
            int n;
            users[k]->init(seed);
            for (n = 0; n < seed * 30; n++) {
                a.beat = beat_at(n, 50);
                users[k]->update(0.02f, &a);
            }
            fb_set_colors(&fb, C64_BLACK, C64_BLACK);
            fb_clear(&fb);
            users[k]->draw(&fb);
            for (cy = users[k] == &fx_landscape ? 88 : 0; cy < SCREEN_H; cy += 8)
                for (cx = 0; cx < SCREEN_W; cx += 8) {
                    unsigned seen = 0;
                    for (y = 0; y < 8; y++)
                        for (x = 0; x < 8; x++) {
                            int c = fb.px[SCREEN_Y + cy + y][SCREEN_X + cx + x];
                            if (c != C64_BLACK) {
                                seen |= 1u << c;
                                pixels++;
                            }
                        }
                    wrong += (seen & (seen - 1)) != 0;
                }
            fewest = min(fewest, pixels);
        }
        printf("%-13s at least %d pixels, %d cells with too many colors\n",
               users[k]->name, fewest, wrong);
        check(!wrong, users[k]->name, "a cell has more than two colors");
        check(fewest > 400, users[k]->name, "almost nothing is drawn");
    }

    /* Lines that start or end far outside. Writing past the screen would show. */
    fb_set_colors(&fb, C64_BLACK, C64_BLACK);
    fb_clear(&fb);
    bitmap_new_frame();
    bitmap_line(&fb, -5000, 100, 5000, 100, 2, C64_WHITE);
    bitmap_line(&fb, 100, -3000, 100, 9000, 2, C64_WHITE);
    bitmap_line(&fb, -900, -900, 1200, 1200, 2, C64_WHITE);
    bitmap_line(&fb, -500, -10, -400, 900, 2, C64_WHITE);
    bitmap_line(&fb, 50, 50, 50, 50, 1, C64_WHITE);
    for (y = 0, k = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++)
            if (y < SCREEN_Y || y >= SCREEN_Y + SCREEN_H || x < SCREEN_X
                || x >= SCREEN_X + SCREEN_W)
                k += fb.px[y][x] != C64_BLACK;
    check(!k, "lines", "drawn outside the screen");
    for (x = 0, k = 0; x < SCREEN_W; x++)
        k += fb.px[SCREEN_Y + 100][SCREEN_X + x] == C64_WHITE;
    check(k == SCREEN_W && fb.px[SCREEN_Y + 199][SCREEN_X + 100] == C64_WHITE
          && fb.px[SCREEN_Y + 150][SCREEN_X + 150] == C64_WHITE, "lines",
          "clipping moves a line");
}

/* Every shape has 12 real, different edges, and nothing jumps while they fly. */
static void test_morph(void)
{
    Vec3 e[VECTOR_EDGES][2], last[VECTOR_EDGES][2];
    Audio a = make_audio(0.6f, 100);
    float farthest = 0, moved = 0;
    int shape, i, j, k, n;

    for (shape = 0; shape < VECTOR_SHAPES; shape++) {
        vector_shape(shape, e);
        for (i = 0; i < VECTOR_EDGES; i++) {
            check(fabsf(e[i][0].x - e[i][1].x) + fabsf(e[i][0].y - e[i][1].y)
                  + fabsf(e[i][0].z - e[i][1].z) > 0.3f, "vector morph", "an edge is missing");
            for (j = 0; j < i; j++)
                check(memcmp(e[i], e[j], sizeof e[i]) != 0, "vector morph", "an edge twice");
        }
    }
    fx_vector.init(4);
    vector_edges(last);
    for (n = 1; n < 50 * 120; n++) {
        a.beat = beat_at(n, 50);
        fx_vector.update(0.02f, &a);
        vector_edges(e);
        for (i = 0; i < VECTOR_EDGES; i++)
            for (k = 0; k < 2; k++) {
                float step = fabsf(e[i][k].x - last[i][k].x) + fabsf(e[i][k].y - last[i][k].y)
                           + fabsf(e[i][k].z - last[i][k].z);
                farthest = max(farthest, step);
                moved += step;
            }
        memcpy(last, e, sizeof last);
    }
    printf("vector morph  corners move at most %.3f per frame, the cube is 1.6 wide\n",
           farthest);
    check(moved > 100, "vector morph", "it never changes");
    check(farthest < 0.15f, "vector morph", "a corner jumps");
}

static void test_sprites(void)
{
    static Framebuffer fb;
    static const unsigned char white[3] = { C64_WHITE, C64_WHITE, C64_WHITE };
    static const Effect *const users[] = { &fx_chain, &fx_starfield };
    Audio a = make_audio(1, 100);
    int i, k, n, seed, dropped = 0;

    fb_set_colors(&fb, C64_BLACK, C64_BLACK);
    fb_clear(&fb);
    sprite_new_frame();
    for (i = 0; i < 10; i++)
        sprite_draw(&fb, &sprite_ball, i * 30, 50, white, 0);
    check(fb.px[SCREEN_Y + 60][SCREEN_X + 7 * 30 + 12] == C64_WHITE, "sprites",
          "the 8th on a line is missing");
    check(fb.px[SCREEN_Y + 60][SCREEN_X + 8 * 30 + 12] == C64_BLACK, "sprites",
          "a 9th on a line is shown");
    check(sprite_lines_dropped() == 2 * SPRITE_H_PX, "sprites", "wrong count of dropped lines");

    sprite_new_frame();
    fb_clear(&fb);
    sprite_draw(&fb, &sprite_ball, 100, 50, white, SPRITE_DOUBLE_W | SPRITE_DOUBLE_H);
    check(fb.px[SCREEN_Y + 71][SCREEN_X + 124] == C64_WHITE
          && fb.px[SCREEN_Y + 71][SCREEN_X + 146] == C64_WHITE
          && fb.px[SCREEN_Y + 71][SCREEN_X + 149] == C64_BLACK
          && fb.px[SCREEN_Y + 90][SCREEN_X + 124] == C64_WHITE, "sprites", "double size");

    for (k = 0; k < 2; k++)
        for (seed = 1; seed <= 30; seed++) {
            users[k]->init(seed);
            for (n = 0; n < 500; n++) {
                a.beat = beat_at(n, 50);
                users[k]->update(0.02f, &a);
                if (n % 5 == 0) {
                    draw_effect(users[k], &fb);
                    dropped += sprite_lines_dropped();
                }
            }
        }
    check(dropped == 0, "sprite effects", "more than 8 sprites on a raster line");
}

/* A treble hit shows in these effects, but only for a moment. */
static void test_hits(void)
{
    static const Effect *const effects[] = {
        &fx_starfield, &fx_chain, &fx_border, &fx_scroller, &fx_dycp, &fx_big,
        &fx_glow, &fx_chars, &fx_city, &fx_dots, &fx_moire,
        &fx_wormhole, &fx_disco, &fx_dancer, &fx_fireworks, &fx_maze
    };
    static Framebuffer pictures[2][2];
    Audio a = make_audio(0.6f, 100);
    int e, with, n;

    for (e = 0; e < 16; e++) {
        int during, after;
        char name[40];
        for (with = 0; with < 2; with++) {
            effects[e]->init(5);
            for (n = 1; n <= 50 * 5; n++) {
                a.hit = with && n == 50 * 4 ? 0.7f : 0;
                effects[e]->update(0.02f, &a);
                if (n == 50 * 4 + 5) {
                    draw_effect(effects[e], &pictures[with][0]);
                    snprintf(name, sizeof name, "hit_%d_%d", e, with);
                    save(&pictures[with][0], name);
                }
            }
            draw_effect(effects[e], &pictures[with][1]);
        }
        during = differing_pixels(&pictures[0][0], &pictures[1][0]);
        after = differing_pixels(&pictures[0][1], &pictures[1][1]);
        printf("treble hit     %-14s changes %d pixels, a second later %d\n", effects[e]->name,
               during, after);
        check(during > 40, effects[e]->name, "a treble hit does not show");
        check(during < 4000, effects[e]->name, "a treble hit is more than an accent");
        check(!after, effects[e]->name, "a treble hit leaves something behind");
    }
}

/* The solid shapes: in one piece, clear of the edges, and drawn as in multicolor mode. A beat
** makes them larger for a moment, and all of them take turns. */
static void test_solid(void)
{
    static Framebuffer fb;
    int seed, n, x, y, i, k, colors = 0, narrow = 0, cut = 0, split = 0, hidden = 0, longest = 0;
    int before = 0, after = 0;

    for (seed = 1; seed <= 24; seed++) {
        Audio a = make_audio(1, 100);
        int gone = 0;
        fx_solid.init(seed);
        for (n = 1; n <= 50 * 40; n++) {
            int covered = 0, top = -1, bottom = 0, lines = 0;
            a.bass = n / 200 % 2 ? 1.0f : 0.4f;
            a.beat = n % (10 + seed) == 0;
            fx_solid.update(0.02f, &a);
            if (n % 5 && !a.beat && (n + 1) % (10 + seed))
                continue;
            fb_set_colors(&fb, C64_BLACK, C64_BLACK);
            fb_clear(&fb);
            fx_solid.draw(&fb);
            if (seed == 6 && n % 80 == 60 && n < 80 * 12) {
                char name[32];
                snprintf(name, sizeof name, "shape_%d", n / 80);
                save(&fb, name);
            }
            for (y = 0; y < SCREEN_H; y += 8)
                for (x = 0; x < SCREEN_W; x += 8) {
                    int used = 0, count = 0;
                    for (i = 0; i < 64; i++) {
                        const unsigned char *px = &fb.px[SCREEN_Y + y + i / 8][SCREEN_X + x];
                        used |= 1 << px[i % 8];
                        narrow += px[i % 8] != px[i % 8 & ~1];
                    }
                    for (k = 0; k < 16; k++)
                        count += k != C64_BLACK && used >> k & 1;
                    colors += count > 3;
                }
            for (y = 0; y < SCREEN_H; y++) {
                int here = 0;
                for (x = 0; x < SCREEN_W; x++)
                    here += fb.px[SCREEN_Y + y][SCREEN_X + x] != C64_BLACK;
                cut += here && (y == 0 || y == SCREEN_H - 1);
                cut += fb.px[SCREEN_Y + y][SCREEN_X] != C64_BLACK
                     || fb.px[SCREEN_Y + y][SCREEN_X + SCREEN_W - 1] != C64_BLACK;
                covered += here;
                if (here) {
                    top = top < 0 ? y : top;
                    bottom = y;
                    lines++;
                }
            }
            split += bottom - top + 1 - lines > 1 && lines; /* a tip may be too thin for a line */
            if (n % 5 == 0) {
                gone = covered < 1500 ? gone + 1 : 0;
                hidden += covered < 1500;
                longest = max(longest, gone);
            }
            if (a.beat)
                after += covered / 1000;
            else if ((n + 1) % (10 + seed) == 0)
                before += covered / 1000;
        }
    }
    printf("solid shapes  almost gone for at most %.1f s, %.1f%% of the time; %.0f%% larger on a beat\n",
           longest * 0.1, hidden * 100.0 / (24 * 400), (after - before) * 100.0 / before);
    check(!colors, "solid shapes", "a cell has more than three colors");
    check(!narrow, "solid shapes", "a pixel is not double-wide");
    check(!cut, "solid shapes", "a shape touches the edge of the screen");
    check(!split, "solid shapes", "a shape is in pieces");
    check(longest <= 4, "solid shapes", "the screen stays empty in a change");
    check(after > before * 1.03, "solid shapes", "a beat does nothing");
}

/* The ball knot: always whole, and drawn as in multicolor mode. Each beat sends a bright pulse
** along it, bass makes it larger, and it does not stay the same knot. */
static void test_knot(void)
{
    static Framebuffer fb;
    int seed, n, x, y, k, colors = 0, narrow = 0, cut = 0, lit = 0, least = SCREEN_W * SCREEN_H;
    int size[2] = { 0, 0 };
    LARGE_INTEGER t0, t1, freq;
    double ms = 0;

    QueryPerformanceFrequency(&freq);
    for (seed = 1; seed <= 24; seed++) {
        Audio a = make_audio(1, 100);
        int white[2] = { 0, 0 };
        fx_knot.init(seed);
        for (n = 1; n <= 50 * 40; n++) {
            int covered = 0, part = n / 200 % 2; /* four seconds of loud bass, then four without */
            a.bass = part ? 1.0f : 0;
            a.beat = n % (10 + seed) == 0 && n > 50 * 8; /* up to 270 a minute */
            fx_knot.update(0.02f, &a);
            if (n % 10)
                continue;
            fb_set_colors(&fb, C64_BLACK, C64_BLACK);
            fb_clear(&fb);
            QueryPerformanceCounter(&t0);
            fx_knot.draw(&fb);
            QueryPerformanceCounter(&t1);
            ms += (double)(t1.QuadPart - t0.QuadPart) * 1000 / freq.QuadPart / (24 * 200);
            for (y = 0; y < SCREEN_H; y += 8)
                for (x = 0; x < SCREEN_W; x += 8) {
                    int used = 0, count = 0, i;
                    for (i = 0; i < 64; i++) {
                        const unsigned char *px = &fb.px[SCREEN_Y + y + i / 8][SCREEN_X + x];
                        used |= 1 << px[i % 8];
                        narrow += px[i % 8] != px[i % 8 & ~1];
                        covered += px[i % 8] != C64_BLACK;
                        if (n > 50 * 4 && n <= 50 * 12) /* before the first beat, and after */
                            white[n > 50 * 8] += px[i % 8] == C64_WHITE;
                    }
                    for (k = 0; k < 16; k++)
                        count += k != C64_BLACK && used >> k & 1;
                    colors += count > 3;
                }
            for (x = 0; x < SCREEN_W; x++)
                cut += fb.px[SCREEN_Y][SCREEN_X + x] != C64_BLACK
                     || fb.px[SCREEN_Y + SCREEN_H - 1][SCREEN_X + x] != C64_BLACK;
            for (y = 0; y < SCREEN_H; y++)
                cut += fb.px[SCREEN_Y + y][SCREEN_X] != C64_BLACK
                     || fb.px[SCREEN_Y + y][SCREEN_X + SCREEN_W - 1] != C64_BLACK;
            least = min(least, covered);
            if (n % 200 > 100) {
                int left = SCREEN_W, right = 0;
                for (y = 0; y < SCREEN_H; y++)
                    for (x = 0; x < SCREEN_W; x++)
                        if (fb.px[SCREEN_Y + y][SCREEN_X + x] != C64_BLACK) {
                            left = min(left, x);
                            right = max(right, x);
                        }
                size[part] += right - left;
            }
        }
        lit += white[1] > white[0] + 1000;
    }
    printf("ball knot     covers at least %d%% of the screen, %.0f%% wider with loud bass, "
           "%.2f ms to draw\n", least * 100 / (SCREEN_W * SCREEN_H),
           (size[1] - size[0]) * 100.0 / size[0], ms);
    check(!colors, "ball knot", "a cell has more than three colors");
    check(!narrow, "ball knot", "a pixel is not double-wide");
    check(!cut, "ball knot", "it touches the edge of the screen");
    check(least > SCREEN_W * SCREEN_H / 12, "ball knot", "hardly anything to see");
    check(size[1] > size[0] * 1.05, "ball knot", "bass does not make it larger");
    check(lit == 24, "ball knot", "beats send no pulses");
}

/* The wormhole: drawn as in multicolor mode. A beat sends light over the grid, and bass widens
** the throat. */
static void test_wormhole(void)
{
    static Framebuffer fb, beat[2];
    int seed, n, x, y, i, k, colors = 0, narrow = 0, hole[2] = {0}, least = FB_W * FB_H;

    for (seed = 1; seed <= 24; seed++) {
        Audio a = make_audio(1, 100);
        fx_wormhole.init(seed);
        for (n = 1; n <= 50 * 20; n++) {
            int loud = n / 200 % 2, at = n % 50;
            a.bass = (float)loud;
            a.beat = at == 0;
            a.hit = at == 20 ? 0.7f : 0;
            fx_wormhole.update(0.02f, &a);
            if (n % 7 && at != 49)
                continue;
            draw_effect(&fx_wormhole, &fb);
            for (y = 0; y < SCREEN_H; y += 8)
                for (x = 0; x < SCREEN_W; x += 8) {
                    int used = 0, count = 0;
                    for (i = 0; i < 64; i++) {
                        const unsigned char *px = &fb.px[SCREEN_Y + y + i / 8][SCREEN_X + x];
                        used |= 1 << px[i % 8];
                        narrow += px[i % 8] != px[i % 8 & ~1];
                    }
                    for (k = 0; k < 16; k++)
                        count += k != C64_BLACK && used >> k & 1;
                    colors += count > 3;
                }
            for (y = 0; y < SCREEN_H; y++)
                for (x = 0; x < SCREEN_W; x++) {
                    int c = fb.px[SCREEN_Y + y][SCREEN_X + x];
                    if (at == 49 && n % 200 > 100 && x > 90 && x < 230 && y > 70 && y < 120)
                        hole[loud] += c == C64_BLACK;
                }
        }
        for (k = 0; k < 2; k++) { /* the same moment without and with a beat before it */
            fx_wormhole.init(seed);
            for (n = 1; n <= 110; n++) {
                a.beat = k && n == 100;
                a.hit = 0;
                fx_wormhole.update(0.02f, &a);
            }
            draw_effect(&fx_wormhole, &beat[k]);
        }
        least = min(least, differing_pixels(&beat[0], &beat[1]));
    }
    printf("wormhole       a beat changes at least %d pixels, the hole is %.2f times as dark with "
           "bass\n", least, hole[1] / (double)hole[0]);
    check(!colors, "wormhole", "a cell has more than three colors");
    check(!narrow, "wormhole", "a pixel is not double-wide");
    check(least > 1000, "wormhole", "a beat does nothing");
    check(hole[1] > hole[0] * 1.1, "wormhole", "the bass does not widen the throat");
}

/* The disco ball in each place: no raster line needs more than eight sprites, the ball is drawn
** as in multicolor mode, a beat shows, and the floor's light stays on the floor. */
static void test_disco(void)
{
    static const char *const names[DISCO_PLACES] = { "wall", "floor", "funnel", "roofs", "party" };
    static Framebuffer fb, beat[2];
    int p, seed, n, x, y, i, k, dropped = 0, colors = 0, narrow = 0, astray = 0;
    float ball_x, ball_y;

    for (p = 0; p < DISCO_PLACES; p++) {
        int least = FB_W * FB_H, lit = 0, pictures = 0;
        for (seed = 1; seed <= 12; seed++) {
            Audio a = make_audio(1, 100);
            fx_disco.init(seed);
            fx_wormhole.init(seed);
            for (n = 1; n <= 50 * 30; n++) {
                a.bass = n / 200 % 2 ? 1.0f : 0;
                a.beat = n % (10 + seed) == 0;
                a.hit = n % 7 == 0 ? 0.7f : 0;
                fx_disco.update(0.02f, &a);
                fx_wormhole.update(0.02f, &a);
                if (n % 3)
                    continue;
                fb_set_colors(&fb, C64_BLACK, C64_BLACK);
                fb_clear(&fb);
                sprite_new_frame();
                disco_set_place(p);
                fx_disco.draw(&fb);
                dropped += sprite_lines_dropped();
                pictures++;
                disco_middle(&ball_x, &ball_y);
                for (y = 0; y < SCREEN_H; y++)
                    for (x = 0; x < SCREEN_W; x++) {
                        int on = fb.px[SCREEN_Y + y][SCREEN_X + x] != C64_BLACK;
                        int aside = fabs(x - ball_x) > 50;
                        lit += on && (aside || y > 110);
                        astray += (p == DISCO_FLOOR || p == DISCO_PARTY) && on && aside && y < 112;
                    }
            }
            for (k = 0; k < 2; k++) { /* the same moment without and with a beat before it */
                fx_disco.init(seed);
                for (n = 1; n <= 110; n++) {
                    a.beat = k && n == 105;
                    a.hit = 0;
                    fx_disco.update(0.02f, &a);
                }
                draw_effect(&fx_disco, &beat[k]);
            }
            least = min(least, differing_pixels(&beat[0], &beat[1]));
            disco_middle(&ball_x, &ball_y);
            for (y = (int)ball_y / 8 * 8 - 8; y < (int)ball_y / 8 * 8 + 8; y += 8)
                for (x = (int)ball_x / 8 * 8 - 8; x < (int)ball_x / 8 * 8 + 16; x += 8) {
                    int used = 0, count = 0;
                    for (i = 0; i < 64; i++) {
                        const unsigned char *px = &beat[1].px[SCREEN_Y + y + i / 8][SCREEN_X + x];
                        used |= 1 << px[i % 8];
                        narrow += px[i % 8] != px[i % 8 & ~1];
                    }
                    for (k = 0; k < 16; k++)
                        count += used >> k & 1;
                    /* The small one leaves the corners free. */
                    colors += count > 3 + (p == DISCO_PARTY);
                }
            if (seed == 1) {
                char name[32];
                snprintf(name, sizeof name, "disco_%s", names[p]);
                save(&fb, name);
            }
        }
        printf("disco ball     %-6s %d pixels of light, a beat changes at least %d\n", names[p],
               lit / pictures, least);
        check(lit / pictures > 400, "disco ball", "there is hardly any light");
        check(least > 300, "disco ball", "a beat does nothing");
    }
    disco_set_place(DISCO_WALL);
    printf("disco ball     %d sprite lines left out\n", dropped);
    check(!dropped, "disco ball", "more than 8 sprites on a raster line");
    check(!colors, "disco ball", "a cell of the ball has more than three colors");
    check(!narrow, "disco ball", "a pixel of the ball is not double-wide");
    check(!astray, "disco ball", "the floor's light is not on the floor");
}

/* The colors in a cell of the screen, and the pixels in it that are not double-wide. */
static int cell_colors(const Framebuffer *fb, int cx, int cy, int *narrow)
{
    int i, used = 0, count = 0;

    for (i = 0; i < 64; i++) {
        const unsigned char *px = &fb->px[SCREEN_Y + cy + i / 8][SCREEN_X + cx];
        used |= 1 << px[i % 8];
        *narrow += px[i % 8] != px[i % 8 & ~1];
    }
    for (i = 0; i < 16; i++)
        count += used >> i & 1;
    return count;
}

/* The dancer with even beats at many tempos, and with quite uneven ones: every pose is reached on
** the beat, hands and feet never jump, and all is drawn as in multicolor mode. */
static void test_dancer(void)
{
    static Framebuffer fb, last;
    int seed, n, i, cx, cy, bpm, uneven, colors = 0, narrow = 0, outside = 0, moves = 0, quiet = 0;
    int pictures = 0, lit = 0, most_lit = 0, dropped = 0;
    float missed = 0, fastest[2] = {0};

    dancer_set_place(DANCER_PODIUM);
    for (uneven = 0; uneven < 2; uneven++)
        for (bpm = 60; bpm <= 200; bpm += 10)
            for (seed = 1; seed <= 3; seed++) {
                Audio a = make_audio(0.8f, 100);
                unsigned rng = seed * 100 + bpm;
                float next = 0.5f, x[2][4], y[2][4];
                int beats = 0;
                fx_dancer.init(seed + bpm);
                for (n = 1; n <= 50 * 60; n++) {
                    a.beat = n * 0.02f >= next;
                    if (a.beat) {
                        next += 60.0f / bpm * (uneven ? rng_range(&rng, 0.3f, 2.5f) : 1);
                        beats++;
                    }
                    fx_dancer.update(0.02f, &a);
                    moves |= 1 << dancer_move();
                    if (a.beat && !uneven && beats > 4)
                        missed = max(missed, dancer_missed());
                    dancer_places(x[n % 2], y[n % 2]);
                    for (i = 0; i < 4; i++) {
                        if (n > 1)
                            fastest[uneven] = max(fastest[uneven], hypotf(x[0][i] - x[1][i], y[0][i] - y[1][i]));
                        outside += x[n % 2][i] < 8 || x[n % 2][i] > SCREEN_W - 8 || y[n % 2][i] < 4
                                || y[n % 2][i] > SCREEN_H - 2;
                    }
                    if (n % 97 || seed > 1)
                        continue;
                    fb_set_colors(&fb, C64_BLACK, C64_BLACK);
                    fb_clear(&fb);
                    sprite_new_frame();
                    fx_dancer.draw(&fb);
                    dropped += sprite_lines_dropped();
                    pictures++;
                    for (cy = 0; cy < SCREEN_H; cy += 8)
                        for (cx = 0; cx < SCREEN_W; cx += 8)
                            colors += cell_colors(&fb, cx, cy, &narrow) > 4;
                }
            }
    for (n = 1; n <= 50 * 30; n++) { /* quiet music: after a while only small steps */
        Audio a = make_audio(0.1f, 10);
        a.beat = n % 25 == 0;
        fx_dancer.update(0.02f, &a);
        quiet += n > 50 * 15 && dancer_move() != 0;
    }
    for (seed = 1; seed <= 20; seed++) { /* the dance floor: colors, and what a beat changes */
        fx_floor.init(seed);
        for (n = 1; n <= 40; n++) {
            Audio a = make_audio(0.6f, 100);
            a.beat = n % 4 == 0;
            fx_floor.update(0.02f, &a);
            floor_dance(1);
            last = fb;
            draw_effect(&fx_floor, &fb);
            floor_dance(0);
            for (cy = 112; cy < SCREEN_H; cy += 8)
                for (cx = 0; cx < SCREEN_W; cx += 8)
                    colors += cell_colors(&fb, cx, cy, &narrow) > 4;
            if (n > 1 && a.beat) {
                for (lit = 0, i = FB_W * (SCREEN_Y + 112); i < FB_W * FB_H; i++)
                    lit += fb.px[0][i] != last.px[0][i];
                most_lit = max(most_lit, lit);
            }
        }
    }
    printf("dancer         at most %.1f pixels away on a beat; fastest hand or foot %.1f pixels in a "
           "picture, %.1f with uneven beats; a beat changes up to %.0f%% of the floor\n",
           missed, fastest[0], fastest[1], most_lit * 100.0 / (SCREEN_W * (SCREEN_H - 112)));
    check(missed < fastest[0], "dancer", "it is late by more than a picture");
    check(fastest[0] < 40 && fastest[1] < 60, "dancer", "it jumps instead of moving");
    check(moves == (1 << DANCER_MOVES) - 2 || moves == (1 << DANCER_MOVES) - 1, "dancer",
          "a move never comes");
    check(!quiet, "dancer", "it dances wildly to quiet music");
    check(!outside, "dancer", "a hand or foot leaves the screen");
    check(!colors, "dancer", "a cell has more than four colors");
    check(narrow < pictures * 20, "dancer", "a pixel is not double-wide"); /* the glint is a sprite */
    check(!dropped, "dancer", "more than 8 sprites on a raster line");
    check(most_lit < SCREEN_W * (SCREEN_H - 112) / 2, "dancer", "the floor flashes");
}

/* The first screen line with a spark of the left fountain, with this much bass. */
static int fountain_top(float bass)
{
    static Framebuffer fb;
    Audio a = make_audio(0.2f, 50);
    int n, i, top = SCREEN_H;

    a.bass = bass;
    fx_fireworks.init(3);
    for (n = 1; n <= 50 * 12; n++) {
        fx_fireworks.update(0.02f, &a);
        if (n < 100 || n % 10)
            continue;
        draw_effect(&fx_fireworks, &fb);
        for (i = 60; i < top; i++) /* only above the nozzle, where no burst reaches */
            if (fb.px[SCREEN_Y + i][SCREEN_X + 26] == C64_YELLOW)
                top = i;
    }
    return top;
}

/* The fireworks: with even beats, each rocket is where it should burst when its beat comes. With
** uneven ones or none, the bursts go on. Each cell has one color besides black. */
static void test_fireworks(void)
{
    static Framebuffer fb, with;
    int kind, bpm, seed, n, x, y, colors = 0, narrow = 0, off_beat = 0, most_large = 0, most_together = 0;
    int bursts[2] = {0}, slowest = 0, low, high, k;
    float missed = 0;

    fireworks_set_crowded(0);
    for (kind = 0; kind < 3; kind++) /* even beats, uneven beats, none */
        for (bpm = 60; bpm <= 200; bpm += 20)
            for (seed = 1; seed <= 3; seed++) {
                Audio a = make_audio(seed == 1 ? 1 : 0.6f, 100);
                unsigned rng = seed * 100 + bpm;
                float next = 0.5f;
                int beats = 0, waited = 0;
                fx_fireworks.init(seed + bpm);
                for (n = 1; n <= 50 * 40; n++) {
                    int had = fireworks_bursts(), together;
                    a.beat = kind < 2 && n * 0.02f >= next;
                    if (a.beat) {
                        next += 60.0f / bpm * (kind ? rng_range(&rng, 0.3f, 2.5f) : 1);
                        beats++;
                    }
                    fx_fireworks.update(0.02f, &a);
                    together = fireworks_bursts() - had;
                    waited = together ? 0 : waited + 1;
                    slowest = max(slowest, waited);
                    most_together = max(most_together, together);
                    most_large = max(most_large, fireworks_large());
                    if (together && !kind && beats > 4) {
                        off_beat += !a.beat;
                        missed = max(missed, fireworks_missed());
                    }
                    if (n % 47)
                        continue;
                    draw_effect(&fx_fireworks, &fb);
                    for (y = 0; y < SCREEN_H; y += 8)
                        for (x = 0; x < SCREEN_W; x += 8)
                            colors += cell_colors(&fb, x, y, &narrow) > 2;
                }
            }
    for (k = 0; k < 2; k++) { /* quiet and loud music */
        Audio a = make_audio(k ? 0.9f : 0.1f, 100);
        fx_fireworks.init(7);
        for (n = 1; n <= 50 * 40; n++) {
            a.beat = n % 24 == 0;
            fx_fireworks.update(0.02f, &a);
        }
        bursts[k] = fireworks_bursts();
    }
    low = fountain_top(0.1f);
    high = fountain_top(0.9f);
    for (k = 0; k < 2; k++) { /* the one behind the dancer */
        Audio a = make_audio(0.6f, 100);
        fx_fireworks.init(4);
        for (n = 1; n <= 40; n++) {
            if (k && n == 20)
                fireworks_salute();
            fx_fireworks.update(0.02f, &a);
        }
        draw_effect(&fx_fireworks, k ? &with : &fb);
    }
    save(&with, "salute");
    n = differing_pixels(&fb, &with);
    printf("fireworks      rockets at most %.1f pixels away on their beat, %d bursts off it; at most %d "
           "at once, %d large; never more than %.1f s without; %d in 40 s of quiet music, %d of loud; "
           "fountains %d and %d lines high; the salute changes %d pixels\n",
           missed, off_beat, most_together, most_large, slowest * 0.02, bursts[0], bursts[1],
           SCREEN_H - low, SCREEN_H - high, n);
    check(missed < 4 && !off_beat, "fireworks", "a rocket does not burst on the beat");
    check(!colors, "fireworks", "a cell has more than two colors");
    check(most_large <= 3, "fireworks", "too many large bursts at once");
    check(most_together == 4, "fireworks", "there is no volley");
    check(slowest * 0.02 < 5, "fireworks", "the sky stays empty");
    check(bursts[1] > 2 * bursts[0] && bursts[0] > 5, "fireworks", "it does not follow the loudness");
    check(high < low - 25, "fireworks", "the bass does not raise the fountains");
    check(n > 1000, "fireworks", "the salute does not show");
}

/* Lines of the maze that end at the same corner but have different colors. */
static int maze_mixed(unsigned char lines[MAZE_ROWS][MAZE_COLUMNS])
{
    int x, y, i, wrong = 0;

    for (y = 1; y < MAZE_ROWS; y++)
        for (x = 1; x < MAZE_COLUMNS; x++) {
            int seen = 0;
            for (i = 0; i < 4; i++) { /* the cells around the corner between x - 1 and x */
                int line = lines[y - (i >> 1)][x - (i & 1)];
                /* 1 goes from the near left to the far right corner, 0 the other way. */
                int ends_here = (line & 1) == ((i >> 1) == (i & 1));
                if (ends_here && !(line & 2))
                    seen |= 1 << (line >> 2);
            }
            wrong += seen == 3;
        }
    return wrong;
}

/* The maze ground: a ring turns every line once, the two mazes never touch, it scrolls away from
** us, faster to loud music, and far away it does not flicker. */
static void test_maze(void)
{
    static unsigned char before[MAZE_ROWS][MAZE_COLUMNS], now[MAZE_ROWS][MAZE_COLUMNS];
    static unsigned char turns[MAZE_ROWS][MAZE_COLUMNS];
    static Framebuffer fb[3];
    int seed, n, x, y, k, colors = 0, narrow = 0, mixed = 0, not_once = 0, most_rings = 0;
    int rows[2], ink[2], wraps = 0, usual = 0, at_wrap = 0;
    double flicker = 0;

    for (seed = 1; seed <= 6; seed++) { /* without a beat, one ring starts at once */
        Audio a = make_audio(0.6f, 100);
        int first, last;
        fx_maze.init(seed);
        fx_maze.update(0.02f, &a);
        first = maze_lines(before);
        check(maze_rings() == 1, "maze", "no ring starts");
        memset(turns, 0, sizeof turns);
        for (n = 2; n < 50 * 3 - 2; n++) {
            fx_maze.update(0.02f, &a);
            last = maze_lines(now);
            mixed += maze_mixed(now);
            for (y = first; y < last + MAZE_ROWS; y++)
                for (x = 0; x < MAZE_COLUMNS; x++) {
                    int is = now[y - last][x] & 1;
                    turns[y - first][x] += is != (before[y - first][x] & 1);
                    before[y - first][x] = (unsigned char)is;
                }
        }
        for (y = 0; y < 24; y++)
            for (x = MAZE_COLUMNS / 2 - 40; x < MAZE_COLUMNS / 2 + 40; x++)
                not_once += turns[y][x] != 1;
    }
    for (seed = 1; seed <= 6; seed++) { /* a loud song */
        Audio a = make_audio(0.9f, 100);
        int first = 0, last;
        fx_maze.init(seed);
        for (n = 1; n <= 50 * 60; n++) {
            int changed;
            a.beat = n % 20 == 0;
            a.hit = n % 20 == 10 ? 0.7f : 0;
            fx_maze.update(0.02f, &a);
            most_rings = max(most_rings, maze_rings());
            if (seed > 2 && n % 53)
                continue;
            last = maze_lines(now);
            mixed += maze_mixed(now);
            draw_effect(&fx_maze, &fb[n % 2]);
            changed = differing_pixels(&fb[0], &fb[1]);
            if (seed <= 2 && n > 1) { /* it counts from the start again: nobody must see that */
                wraps += last > first;
                if (last > first)
                    at_wrap = max(at_wrap, changed);
                else
                    usual = max(usual, changed);
            }
            first = last;
            if (n % 53 == 0)
                for (y = 64; y < SCREEN_H; y += 8)
                    for (x = 0; x < SCREEN_W; x += 8)
                        colors += cell_colors(&fb[n % 2], x, y, &narrow) > 4;
        }
    }
    for (k = 0; k < 2; k++) { /* quiet and loud, with much bass and little */
        Audio a = make_audio(k ? 0.9f : 0.1f, 100);
        fx_maze.init(3);
        ink[k] = 0;
        rows[k] = maze_lines(now);
        for (n = 1; n <= 50 * 10; n++) {
            fx_maze.update(0.02f, &a);
            if (n % 25)
                continue;
            draw_effect(&fx_maze, &fb[0]);
            for (y = 60; y < SCREEN_H; y++)
                for (x = 0; x < SCREEN_W; x++)
                    ink[k] += fb[0].px[SCREEN_Y + y][SCREEN_X + x] != C64_BLACK;
        }
        rows[k] -= maze_lines(now);
    }
    for (seed = 1; seed <= 3; seed++) { /* far away: pixels that change and change back */
        Audio a = make_audio(0.6f, 100);
        int back = 0, lit = 0;
        fx_maze.init(seed);
        for (n = 0; n < 50 * 10; n++) {
            fx_maze.update(0.02f, &a);
            draw_effect(&fx_maze, &fb[n % 3]);
            if (n < 2)
                continue;
            for (y = 84; y < 108; y++) /* where it begins */
                for (x = 0; x < SCREEN_W; x++) {
                    int new_one = fb[n % 3].px[SCREEN_Y + y][SCREEN_X + x];
                    int middle = fb[(n + 2) % 3].px[SCREEN_Y + y][SCREEN_X + x];
                    int old = fb[(n + 1) % 3].px[SCREEN_Y + y][SCREEN_X + x];
                    lit += new_one != C64_BLACK;
                    back += new_one == old && new_one != middle;
                }
        }
        flicker = max(flicker, (double)back / lit);
    }
    printf("maze ground    %d lines do not turn once, %d corners with both colors; at most %d rings; "
           "%d rows in 10 s of quiet music, %d of loud; bass draws %.2f times as much; %.1f%% of the "
           "far pixels flicker; counting anew (%d times) changes %d pixels, usually up to %d\n",
           not_once, mixed, most_rings, rows[0], rows[1], (double)ink[1] / ink[0], flicker * 100, wraps,
           at_wrap, usual);
    check(!not_once, "maze", "a ring does not turn every line once");
    check(!mixed, "maze", "the two mazes touch");
    check(!colors, "maze", "a cell has more than four colors");
    check(!narrow, "maze", "a pixel is not double-wide");
    check(most_rings >= 2 && most_rings <= 4, "maze", "too few or too many rings");
    check(rows[0] > 3 && rows[1] > rows[0] * 1.3, "maze", "it does not scroll faster to loud music");
    check(ink[1] > ink[0] * 1.15, "maze", "the bass does not make the lines thicker");
    check(wraps && at_wrap <= usual, "maze", "it jumps");
    check(flicker > 0 && flicker < 0.05, "maze", "it flickers far away");
}

/* The border sprites: all 48 are complete, no line needs more than 8, and what is in front
** of them on the screen stays there. */
static void test_border(void)
{
    static Framebuffer fb, before;
    Audio a = make_audio(1, 100);
    int seed, n, x, y, dropped = 0, cut = 0, outside = 0, pictures = 0, fewest = FB_W * FB_H;

    for (seed = 1; seed <= 30; seed++) {
        fx_border.init(seed);
        for (n = 1; n <= 50 * 40; n++) {
            int pixels = 0;
            a.beat = seed % 3 ? beat_at(n, 50) : 0;
            a.bass = n / 100 % 2 ? 1.0f : 0.0f;
            fx_border.update(0.02f, &a);
            if (n % 5)
                continue;
            fb_set_colors(&fb, C64_BLACK, C64_BLACK);
            fb_clear(&fb);
            sprite_new_frame();
            fx_border.draw(&fb);
            dropped += sprite_lines_dropped();
            fb_rect(&fb, 100, 0, 9, SCREEN_H, C64_WHITE); /* like the scroller, in front */
            before = fb;
            fb_cover_border(&fb);
            sprite_uncover(&fb);
            check(!differing_pixels(&fb, &before), "border sprites",
                  "the border or the screen is not as it was drawn");
            for (y = 0; y < FB_H; y++)
                for (x = 0; x < FB_W; x++) {
                    if (fb.px[y][x] == C64_BLACK)
                        continue;
                    pixels++;
                    cut += x == 0 || x == FB_W - 1 || y == 0 || y == FB_H - 1;
                    outside += x < SCREEN_X || x >= SCREEN_X + SCREEN_W;
                }
            fewest = min(fewest, pixels);
            pictures++;
        }
    }
    printf("border sprites %d lines dropped, %d pixels at the edge, %d in the side borders on "
           "average, at least %d in all\n", dropped, cut, outside / pictures, fewest);
    check(!dropped, "border sprites", "more than 8 sprites on a raster line");
    check(!cut, "border sprites", "a ball reaches the edge of the picture");
    check(outside / pictures > 500, "border sprites", "they hardly use the border");

    /* An ordinary sprite still ends at the border. */
    sprite_new_frame();
    fb_set_colors(&fb, C64_BLACK, C64_BLACK);
    fb_clear(&fb);
    sprite_draw(&fb, &sprite_ball, -12, 50, (const unsigned char *)"\1\1\1", 0);
    fb_cover_border(&fb);
    sprite_uncover(&fb);
    for (y = 0, n = 0; y < FB_H; y++)
        for (x = 0; x < SCREEN_X; x++)
            n += fb.px[y][x] != C64_BLACK;
    check(!n, "sprites", "the border no longer covers ordinary sprites");
}

/* The big scroller: on each line a single color, besides the outline and letters that light up.
** It stays in the lower part of the screen, also with the loudest bass, and a beat lifts it. */
static void test_big(void)
{
    static Framebuffer fb;
    int seed, n, x, y, wrong = 0, top = SCREEN_H, bottom = 0, most = 0, lifted = 0, beats = 0;

    scroller_set_text("WHQ AMGJ (#$) 0123456789 \"XYZ_");
    for (seed = 1; seed <= 20; seed++) {
        Audio a = make_audio(1, 100);
        int before = 0;
        fx_big.init(seed);
        for (n = 1; n <= 50 * 14; n++) {
            int first = -1, covered = 0;
            a.beat = n % 40 == 0;
            fx_big.update(0.02f, &a);
            if (n % 40 && n % 40 != 9)
                continue;
            fb_set_colors(&fb, C64_DARK_GREY, C64_DARK_GREY); /* in none of the ramps used */
            fb_clear(&fb);
            fx_big.draw(&fb);
            for (y = 0; y < SCREEN_H; y++) {
                unsigned seen = 0;
                for (x = 0; x < SCREEN_W; x++)
                    if (fb.px[SCREEN_Y + y][SCREEN_X + x] != C64_DARK_GREY)
                        seen |= 1u << fb.px[SCREEN_Y + y][SCREEN_X + x];
                    else
                        covered--;
                covered += SCREEN_W;
                if (!seen)
                    continue;
                first = first < 0 ? y : first;
                bottom = max(bottom, y);
                seen &= ~1u;
                wrong += (seen & (seen - 1)) != 0;
            }
            most = max(most, covered);
            if (first < 0) {
                before = 0;
                continue;
            }
            top = min(top, first);
            if (n % 40 == 0) {
                before = first;
            } else if (before) {
                lifted += before - first;
                beats++;
            }
        }
    }
    printf("big scroller  lines %d to %d, up to %d%% of the screen, a beat lifts it by %.1f lines\n",
           top, bottom, most * 100 / (SCREEN_W * SCREEN_H), (double)lifted / beats);
    check(!wrong, "big scroller", "a line has more than one color");
    check(top >= 96 && bottom < SCREEN_H - 1, "big scroller", "it leaves the lower half");
    check(lifted > beats * 3, "big scroller", "a beat does nothing");
    scroller_set_text("HELLO WORLD 1234");
}

/* The night city: one tower per band, that is as tall as the band is strong. Double-wide pixels
** and at most three colors per cell besides the sky, and the same in the shifted water. */
static void test_city(void)
{
    static Framebuffer fb;
    int seed, n, x, y, i, k, colors = 0, narrow = 0, wrong = 0, border = 0, tall[2] = { 0, 0 };

    for (seed = 1; seed <= 20; seed++) {
        Audio a = make_audio(1, 100);
        fx_city.init(seed);
        for (n = 1; n <= 50 * 20; n++) {
            int band = n / 50 % AUDIO_BANDS;
            for (i = 0; i < AUDIO_BANDS; i++) /* one is loud, all others are silent */
                a.bands[i] = i == band ? 1.0f : 0;
            a.beat = beat_at(n, 50);
            a.hit = hit_at(n, 50) ? 0.7f : 0;
            fx_city.update(0.02f, &a);
            if (n % 10)
                continue;
            fb_clear(&fb);
            fx_city.draw(&fb);
            for (y = 0; y < SCREEN_H; y += 8)
                for (x = 0; x < SCREEN_W; x += 8) {
                    int used = 0, count = 0;
                    for (i = 0; i < 64; i++) {
                        int line = SCREEN_Y + y + i / 8;
                        const unsigned char *px = &fb.px[line][SCREEN_X + x];
                        if (px[i % 8] != fb.background[line])
                            used |= 1 << px[i % 8];
                        narrow += y >= 40 && y < 136 && px[i % 8] != px[i % 8 & ~1];
                    }
                    for (k = 0; k < 16; k++)
                        count += used >> k & 1;
                    colors += count > 3;
                }
            for (y = 0; y < FB_H; y++)
                border += fb.px[y][0] != fb.border[y] || fb.px[y][FB_W - 1] != fb.border[y];
            if (n % 50 < 40) /* the last one has not come down yet */
                continue;
            for (i = 0; i < AUDIO_BANDS; i++) {
                for (y = 40; fb.px[SCREEN_Y + y][SCREEN_X + i * 16 + 4]
                             == fb.background[SCREEN_Y + y]; y++)
                    ;
                tall[i == band] += 136 - y;
                wrong += i == band ? y > 60 : y < 90;
            }
        }
    }
    printf("night city     a loud band is %d lines tall, a silent one %d; %d cells with more than "
           "three colors\n", tall[1] / 400, tall[0] / 400 / (AUDIO_BANDS - 1), colors);
    check(!colors, "night city", "a cell has more than three colors");
    check(!narrow, "night city", "a pixel is not double-wide");
    check(!wrong, "night city", "a tower does not follow its band");
    check(!border, "night city", "the border does not match its lines");
}

/* Counts the screen rows and columns that contain part of a trace. */
static void test_scope(void)
{
    static Framebuffer fb;
    static const struct { int amplitude, low, high; } cases[] = {
        { 100, 35, 60 }, { 16, 5, 15 }, { 0, 1, 5 }
    };
    int k, x, y;

    for (k = 0; k < 3; k++) {
        Audio a = make_audio(0.5f, cases[k].amplitude);
        int rows = 0, columns = 0;
        fx_scope.init(1);
        fx_scope.update(0.02f, &a);
        draw_effect(&fx_scope, &fb);
        for (y = 0; y < SCREEN_H; y++) {
            for (x = 0; x < SCREEN_W && fb.px[SCREEN_Y + y][SCREEN_X + x] == C64_BLUE; x++)
                ;
            rows += x < SCREEN_W;
        }
        for (x = 0; x < SCREEN_W; x++) {
            for (y = 0; y < SCREEN_H && fb.px[SCREEN_Y + y][SCREEN_X + x] == C64_BLUE; y++)
                ;
            columns += y < SCREEN_H;
        }
        rows = rows * 100 / SCREEN_H;
        printf("oscilloscope  amplitude %3d: %d%% of rows, %d of %d columns\n",
               cases[k].amplitude, rows, columns, SCREEN_W);
        check(columns == SCREEN_W, "oscilloscope", "the trace has gaps");
        check(rows >= cases[k].low && rows <= cases[k].high, "oscilloscope",
              "wrong height (sign error in the samples?)");
    }
}

static void test_scroller(const Effect *e)
{
    static Framebuffer fb, empty;
    static char longest[2000];
    static const char *const texts[] = { "", "A", longest };
    Audio a = make_audio(1, 100);
    int k, n;

    memset(longest, 'W', sizeof longest - 1);
    a.beat = 0;
    for (k = 0; k < 3; k++) {
        int visible = 0, gone = 0;
        e->init(5);
        scroller_set_text(texts[k]);
        fb_set_colors(&empty, C64_LIGHT_BLUE, C64_BLUE);
        fb_clear(&empty);
        fb_cover_border(&empty);
        for (n = 0; n < 60 * 45; n++) { /* long enough for 255 letters to pass */
            e->update(0.04f, &a);
            if (n % 10 == 0) {
                draw_effect(e, &fb);
                if (differing_pixels(&fb, &empty))
                    visible++;
                else if (visible)
                    gone = 1;
            }
        }
        check(k == 0 ? !visible : visible, e->name, "text missing, or shown when empty");
        check(k == 0 || gone, e->name, "the text never leaves the screen");
    }
}

static void test_titles(void)
{
    static const struct { const wchar_t *in; const char *out; } cases[] = {
        { L"Artist - Title (Remix) #1", "ARTIST - TITLE (REMIX) #1" },
        { L"\x017B\x00F3\x0142\x0107 \x0105\x0119\x015B\x017A\x0144", "ZOLC AESZN" },
        { L"M\x00F6t\x00F6rhead \x2013 \x00DC\x00DF", "MOTORHEAD - USS" },
        { L"Bj\x00F6rk \x00C6 \x00F8", "BJORK AE O" },
        { L"e\x0301t\x00E9", "ETE" },
        { L"\x65E5\x672C\tA_b", "   A_B" },
        { L"", "" }
    };
    static const struct { const wchar_t *title, *file; const char *out; } files[] = {
        { L"Artist - Title", L"C:\\Music\\x.mp3", "ARTIST - TITLE" },
        { L"-", L"C:\\My Music\\Retro Trip.m4a", "RETRO TRIP" },
        { L" - ", L"http://radio.example/live/chip.tunes.mp3", "CHIP.TUNES" },
        { L"7", L"C:\\a.mp3", "7" }, { L"-", L"plain", "PLAIN" }, { L"-", L"", "" },
        { L"\x65E5\x672C", L"D:\\\x65E5.mp3", "" }, { L"...", L"C:\\Music\\", "" }
    };
    static wchar_t huge[3000];
    char out[TITLE_SIZE];
    int i;

    for (i = 0; i < (int)(sizeof cases / sizeof *cases); i++) {
        title_clean(cases[i].in, out);
        if (strcmp(out, cases[i].out))
            printf("got \"%s\", expected \"%s\"\n", out, cases[i].out);
        check(!strcmp(out, cases[i].out), "title", "wrong characters");
    }
    for (i = 0; i < (int)(sizeof files / sizeof *files); i++) {
        title_choose(files[i].title, files[i].file, out);
        if (strcmp(out, files[i].out))
            printf("got \"%s\", expected \"%s\"\n", out, files[i].out);
        check(!strcmp(out, files[i].out), "title", "not the right choice of title or file");
    }
    for (i = 0; i < 2999; i++)
        huge[i] = 0x2026; /* one character that becomes three */
    title_clean(huge, out);
    check(strlen(out) == TITLE_SIZE - 1, "title", "a long title is not cut off properly");
}

/* The text screens: the longest title must fit, and the cursor must blink. */
static void test_screens(void)
{
    static Framebuffer fb, last;
    static const struct { const char *name, *title; } cases[] = {
        { "boot", "FLUX - A \"QUOTED\" TITLE" },
        { "bootlong", "A VERY LONG ARTIST NAME - AND A TITLE THAT GOES ON AND ON AND NEVER ENDS" }
    };
    char name[32];
    float t;
    int k, y, done, tall, blinks = 0;

    for (k = 0; k < 2; k++) {
        boot_start(cases[k].title);
        for (t = 0, done = 0, tall = 0; !done && t < 10; t += 0.1f) {
            boot_draw(&fb);
            fb_cover_border(&fb);
            snprintf(name, sizeof name, "%s_%02d", cases[k].name, (int)(t * 10 + 0.5f));
            if ((int)(t * 10 + 0.5f) % 7 == 0)
                save(&fb, name);
            for (y = 0; y < SCREEN_H; y++)
                if (fb.px[SCREEN_Y + y][SCREEN_X + 4] == C64_LIGHT_BLUE)
                    tall = y;
            done = boot_update(0.1f);
        }
        check(t > 3 && t < 4, "boot screen", "it does not take 3 to 4 seconds");
        check(tall < 150, "boot screen", "too many lines");
    }
    quiet_draw(&last, 0);
    for (t = 0; t < 4; t += 0.02f) {
        quiet_draw(&fb, t);
        blinks += differing_pixels(&fb, &last) > 0;
        last = fb;
    }
    check(blinks >= 9 && blinks <= 11, "quiet screen", "wrong blinking");
    fb_cover_border(&last);
    save(&last, "quiet");
}

static void test_shifter(void)
{
    static Framebuffer fb, before;
    int count[2][16] = {{0}}, y, x, i, reach = 0;

    run_effect(&fx_plasma, 3, 50, 4, &before);
    fx_scroller.init(5);
    scroller_set_text("OPERATION LIBERTY BELL");
    run_effect(&fx_scroller, 5, 50, 6, &fb);
    fb_set_colors(&before, C64_BLUE, C64_BLACK);
    fb_clear(&before);
    fx_plasma.draw(&before);
    fx_scroller.draw(&before);
    fb_cover_border(&before);
    fb = before;
    shifter_wave(&fb, 1, 7);
    save(&fb, "shifter_wave");

    /* A tear only moves pixels: every line keeps its colors. */
    fb = before;
    shifter_tear(&fb, 0.1f, 5);
    save(&fb, "shifter_tear");
    check(differing_pixels(&fb, &before) > 5000, "tear", "it changes nothing");
    for (y = 0; y < SCREEN_H; y++) {
        memset(count, 0, sizeof count);
        for (x = 0; x < SCREEN_W; x++) {
            count[0][before.px[SCREEN_Y + y][SCREEN_X + x]]++;
            count[1][fb.px[SCREEN_Y + y][SCREEN_X + x]]++;
        }
        check(!memcmp(count[0], count[1], sizeof count[0]), "tear", "a line has other colors");
    }
    for (y = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++)
            if (x < SCREEN_X || x >= SCREEN_X + SCREEN_W)
                reach += fb.px[y][x] != before.px[y][x];
    check(!reach, "tear", "it reaches into the border");

    /* A vertical line shows how far the wave moves things. */
    fb_set_colors(&fb, C64_BLACK, C64_BLACK);
    fb_clear(&fb);
    fb_rect(&fb, 100, 0, 1, SCREEN_H, C64_WHITE);
    shifter_wave(&fb, 0, 100);
    for (y = 0; y < SCREEN_H; y++)
        for (i = 0; i < SCREEN_W; i++)
            if (fb.px[SCREEN_Y + y][SCREEN_X + i] == C64_WHITE)
                reach = max(reach, abs(i - 100));
    check(reach == 7, "wave", "it must reach 7 pixels, the most the VIC-II can scroll");
}

/* In a large window, the outermost lines fill all the space above and below the picture,
** so there a transition may show only the old and the new color. */
static void test_transitions(void)
{
    static Framebuffer from, to, fb;
    int kind, seed, n, k, wrong = 0;

    fb_set_colors(&from, C64_BLACK, C64_BLACK);
    fb_clear(&from);
    fb_set_colors(&to, C64_BLUE, C64_BLUE);
    fb_clear(&to);
    for (kind = 0; kind < TRANSITION_COUNT; kind++)
        for (seed = 1; seed <= 10; seed++)
            for (n = 0; n <= 100; n++) {
                transition_mix(&fb, &from, &to, kind, n / 100.0f, seed);
                fb_cover_border(&fb);
                for (k = 0; k < 2; k++) {
                    int color = fb.px[k * (FB_H - 1)][0];
                    wrong += color != C64_BLACK && color != C64_BLUE;
                    wrong += n == 0 && color != C64_BLACK;
                    wrong += n == 100 && color != C64_BLUE;
                }
            }
    check(!wrong, "transitions", "another color fills the space around the picture");

    /* Each begins with all of the old picture and ends with all of the new one. */
    run_effect(&fx_plasma, 3, 50, 4, &from);
    run_effect(&fx_floor, 3, 50, 4, &to);
    for (kind = 0; kind < TRANSITION_COUNT; kind++)
        for (seed = 1; seed <= 10; seed++) {
            transition_mix(&fb, &from, &to, kind, 0, seed);
            check(!differing_pixels(&fb, &from), "transitions", "one begins too early");
            transition_mix(&fb, &from, &to, kind, 1, seed);
            check(!differing_pixels(&fb, &to), "transitions", "one ends too late");
            for (n = 1; n <= 5 && seed == 1; n++) {
                char name[32];
                transition_mix(&fb, &from, &to, kind, n / 6.0f, seed);
                snprintf(name, sizeof name, "transition_%d_%d", kind, n);
                save(&fb, name);
            }
        }
}

static void run_demo(Audio *a, BeatClock *clock, const char *title, float seconds)
{
    int n;

    demo_init();
    demo_start(title);
    for (n = 1; n <= (int)(50 * seconds); n++) {
        clock->beat = beat_at(n, 50);
        demo_update(0.02f, a, clock);
    }
}

static void test_demo(void)
{
    static const char *const titles[] = {
        "BOUNCE BENEATH THE MOON", "OPERATION LIBERTY BELL", "FLUX", "RIFFLET",
        "ANTARCTICA", "REFRACTION", "DUST AND SLIDE", ""
    };
    static Framebuffer fb, again;
    static BeatClock clock;
    Audio a = make_audio(0.6f, 100);
    LARGE_INTEGER t0, t1, freq;
    char name[32];
    int i, n, used[2][MOST_EFFECTS + 1] = {{0}};
    double ms;

    for (i = 0; i < 8; i++) {
        run_demo(&a, &clock, titles[i], 9);
        check(demo_scene() == SCENE_SHOW, "demo", "still not started after 9 seconds");
        used[0][demo_layer(LAYER_BACKGROUND) + 1]++;
        used[1][demo_layer(LAYER_MAIN) + 1]++;
        demo_draw(&fb);
        run_demo(&a, &clock, titles[i], 9);
        demo_draw(&again);
        check(!differing_pixels(&fb, &again), "demo", "the same title looks different");
        snprintf(name, sizeof name, "demo_%d", i + 1);
        save(&fb, name);
    }
    for (i = 0, n = 0; i <= MOST_EFFECTS; i++)
        n += (used[0][i] > 0) + (used[1][i] > 0);
    check(n >= 5, "demo", "the titles all begin alike");

    /* A second title soon after the first gets no boot screen, a later one does. */
    demo_start("NEXT");
    check(demo_scene() == SCENE_SHOW, "demo", "a boot screen right after a track change");
    for (n = 0; n < 50 * 11; n++)
        demo_update(0.02f, &a, &clock);
    demo_start("LATER");
    check(demo_scene() == SCENE_BOOT, "demo", "no boot screen for a new track");
    demo_change_now();
    check(demo_scene() == SCENE_SHOW, "demo", "the boot screen cannot be skipped");

    /* A layer chosen by hand stays until the director gets the word again. */
    demo_set_layer(LAYER_BACKGROUND, 1);
    demo_set_layer(LAYER_MAIN, 0);
    demo_set_layer(LAYER_TEXT, 0);
    demo_set_layer(LAYER_SCOPE, 0);
    demo_set_layer(LAYER_SHIFTER, 0);
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    for (n = 0; n < 50 * 40; n++) {
        demo_update(0.02f, &a, &clock);
        demo_draw(&fb);
    }
    QueryPerformanceCounter(&t1);
    ms = (double)(t1.QuadPart - t0.QuadPart) * 1000 / freq.QuadPart / n;
    printf("all layers together: %.2f ms per frame\n", ms);
    check(ms < 8, "demo", "too slow for 50 fps");
    check(demo_layer(0) == 1 && demo_layer(1) == 0 && demo_layer(2) == 0
          && demo_layer(3) == 0 && demo_layer(4) == 0 && !demo_changing(),
          "demo", "the director changed a layer chosen by hand");
    demo_change_now();
    demo_update(0.02f, &a, &clock);
    check(demo_changing(), "demo", "no change on request");
}

/* A picture of every combination that the director may choose. */
static void save_pairs(void)
{
    static Framebuffer fb;
    static BeatClock clock;
    Audio a = make_audio(0.6f, 60);
    int layers[LAYER_COUNT] = { 0, 0, 0, -1, -1 }, b, m, t, n, pairs = 0;
    char name[32];

    for (b = 0; b < BACKGROUNDS; b++)
        for (m = -1; m < MAINS; m++) {
            layers[LAYER_BACKGROUND] = b;
            layers[LAYER_MAIN] = m;
            if (!director_fits(layers))
                continue;
            t = pairs++ % 2;
            demo_init();
            demo_start("C64 DEMO FOR WINAMP"); /* the README shows some of them */
            demo_change_now();
            demo_set_layer(LAYER_BACKGROUND, b);
            demo_set_layer(LAYER_MAIN, m);
            demo_set_layer(LAYER_TEXT, t);
            for (n = 1; n <= 50 * 4; n++) {
                clock.beat = beat_at(n, 50);
                demo_update(0.02f, &a, &clock);
            }
            demo_draw(&fb);
            snprintf(name, sizeof name, "pair_%d_%d", b, m + 1);
            save(&fb, name);
            layers[LAYER_TEXT] = TEXT_BIG;
            if (director_fits(layers)) {
                demo_set_layer(LAYER_TEXT, TEXT_BIG);
                for (n = 1; n <= 50 * 4; n++)
                    demo_update(0.02f, &a, &clock);
                demo_draw(&fb);
                snprintf(name, sizeof name, "big_%d_%d", b, m + 1);
                save(&fb, name);
            }
            layers[LAYER_TEXT] = 0;
        }
    printf("%d pairs of background and main effect\n", pairs);
}

static void save_font(void)
{
    static Framebuffer fb;
    int c, x, y;

    fb_set_colors(&fb, C64_LIGHT_BLUE, C64_BLUE);
    fb_clear(&fb);
    for (c = 0; c < 64; c++)
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                if (font_pixel((char)(' ' + c), x, y))
                    fb_rect(&fb, 16 + c % 16 * 18 + x * 2, 40 + c / 16 * 30 + y * 2, 2, 2, C64_WHITE);
    fb_cover_border(&fb);
    save(&fb, "font");
}

int main(int argc, char **argv)
{
    int i, part = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--part") && i + 1 < argc && argv[i + 1][0] >= '1'
            && argv[i + 1][0] <= '3' && !argv[i + 1][1]) {
            part = atoi(argv[++i]);
        } else if (argv[i][0] != '-' && !folder) {
            folder = argv[i];
            CreateDirectoryA(folder, NULL);
        } else {
            fprintf(stderr, "effect_test [--part 1|2|3] [folder for pictures]\n");
            return 2;
        }
    }
    scroller_set_text("HELLO WORLD 1234");
    if (!part || part == 1) {
        test_common(&fx_raster, "raster");
        test_common(&fx_plasma, "plasma");
        test_common(&fx_chain, "chain");
        test_common(&fx_starfield, "starfield");
        test_common(&fx_scroller, "scroller");
        test_common(&fx_vector, "vector");
        test_common(&fx_sphere, "sphere");
        test_common(&fx_twister, "twister");
        test_common(&fx_kefrens, "kefrens");
        test_common(&fx_border, "border");
        test_common(&fx_solid, "solid");
        test_common(&fx_knot, "knot");
        test_common(&fx_disco, "disco");
        test_common(&fx_dancer, "dancer");
        test_common(&fx_landscape, "landscape");
        test_common(&fx_dycp, "dycp");
        test_common(&fx_rotozoom, "rotozoom");
        test_common(&fx_tunnel, "tunnel");
        test_common(&fx_kaleido, "kaleido");
        test_common(&fx_floor, "floor");
        test_common(&fx_fire, "fire");
        test_common(&fx_scope, "scope");
        test_common(&fx_glow, "glow");
        test_common(&fx_chars, "chars");
        test_common(&fx_city, "city");
        test_common(&fx_dots, "dots");
        test_common(&fx_moire, "moire");
        test_common(&fx_wormhole, "wormhole");
        test_common(&fx_fireworks, "fireworks");
        test_common(&fx_maze, "maze");
        test_common(&fx_big, "big");
        test_raster();
        test_cells();
        test_floor();
    }
    if (!part || part == 2) {
        test_kefrens();
        test_border();
        test_solid();
        test_wormhole();
        test_disco();
        test_dancer();
        test_fireworks();
        test_maze();
        test_knot();
        test_city();
    }
    if (!part || part == 3) {
        test_rotozoom();
        test_bitmaps();
        test_morph();
        test_sprites();
        test_hits();
        test_scope();
        test_scroller(&fx_scroller);
        test_scroller(&fx_dycp);
        test_scroller(&fx_big);
        test_big();
        test_titles();
        test_screens();
        test_shifter();
        test_transitions();
        test_demo();
        save_pairs();
        save_font();
    }
    printf(failures ? "%d check(s) FAILED\n" : "effect_test OK\n", failures);
    return failures != 0;
}
