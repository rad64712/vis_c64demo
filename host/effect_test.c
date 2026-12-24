/* Tests the effects without Winamp or a window, with constant audio levels and a
** beat every 0.48 s. Usage: effect_test [folder for pictures]. Exit code 0: passed. */
#include "demo.h"
#include "effects/scroller.h"
#include "font.h"
#include "image.h"
#include "sprite.h"
#include "title.h"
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
}

static int beat_at(int frame, int fps)
{
    int every = (int)(BEAT_SECONDS * fps + 0.5);
    return frame % every == 0;
}

static void run_effect(const Effect *e, unsigned seed, int fps, float seconds, Framebuffer *fb)
{
    Audio a = make_audio(0.6f, 100);
    int i, n = (int)(seconds * fps + 0.5f);

    e->init(seed);
    for (i = 1; i <= n; i++) {
        a.beat = beat_at(i, fps);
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

static void test_plasma(void)
{
    static Framebuffer fb;
    int seed, cx, cy, x, y, wrong = 0;

    for (seed = 1; seed <= 20; seed++) {
        run_effect(&fx_plasma, seed, 50, seed * 0.7f, &fb);
        for (cy = 0; cy < SCREEN_H; cy += 8)
            for (cx = 0; cx < SCREEN_W; cx += 8) {
                unsigned seen = 0;
                int colors = 0;
                for (y = 0; y < 8; y++)
                    for (x = 0; x < 8; x++)
                        seen |= 1u << fb.px[SCREEN_Y + cy + y][SCREEN_X + cx + x];
                for (; seen; seen &= seen - 1)
                    colors++;
                wrong += colors > 2;
            }
    }
    check(wrong == 0, "plasma", "a cell has more than two colors");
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

/* Counts the screen rows and columns that contain part of a trace. */
static void test_scope(void)
{
    static Framebuffer fb;
    static const struct { int amplitude, low, high; } cases[] = {
        { 100, 50, 100 }, { 16, 5, 25 }, { 0, 1, 5 }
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

static void test_scroller(void)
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
        fx_scroller.init(5);
        scroller_set_text(texts[k]);
        fb_set_colors(&empty, C64_LIGHT_BLUE, C64_BLUE);
        fb_clear(&empty);
        fb_cover_border(&empty);
        for (n = 0; n < 60 * 25; n++) { /* long enough for 255 letters to pass */
            fx_scroller.update(0.04f, &a);
            if (n % 10 == 0) {
                draw_effect(&fx_scroller, &fb);
                if (differing_pixels(&fb, &empty))
                    visible++;
                else if (visible)
                    gone = 1;
            }
        }
        check(k == 0 ? !visible : visible, "sine scroller", "text missing, or shown when empty");
        check(k == 0 || gone, "sine scroller", "the text never leaves the screen");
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
    static wchar_t huge[3000];
    char out[TITLE_SIZE];
    int i;

    for (i = 0; i < (int)(sizeof cases / sizeof *cases); i++) {
        title_clean(cases[i].in, out);
        if (strcmp(out, cases[i].out))
            printf("got \"%s\", expected \"%s\"\n", out, cases[i].out);
        check(!strcmp(out, cases[i].out), "title", "wrong characters");
    }
    for (i = 0; i < 2999; i++)
        huge[i] = 0x2026; /* one character that becomes three */
    title_clean(huge, out);
    check(strlen(out) == TITLE_SIZE - 1, "title", "a long title is not cut off properly");
}

static void test_demo(void)
{
    static const char *const titles[] = {
        "BOUNCE BENEATH THE MOON", "OPERATION LIBERTY BELL", "FLUX", "RIFFLET",
        "ANTARCTICA", "REFRACTION", "DUST AND SLIDE", ""
    };
    static Framebuffer fb, again;
    Audio a = make_audio(0.6f, 100);
    LARGE_INTEGER t0, t1, freq;
    char name[32];
    int i, n, run, used[2][2] = {{0}};
    double ms;

    for (i = 0; i < 8; i++) {
        for (run = 0; run < 2; run++) {
            demo_start(titles[i]);
            for (n = 1; n <= 50 * 5; n++) {
                a.beat = beat_at(n, 50);
                demo_update(0.02f, &a);
            }
            demo_draw(run ? &again : &fb);
            fb_cover_border(run ? &again : &fb);
        }
        check(!differing_pixels(&fb, &again), "demo", "the same title looks different");
        used[0][demo_layer(LAYER_BACKGROUND)]++;
        used[1][demo_layer(LAYER_MAIN)]++;
        snprintf(name, sizeof name, "demo_%d", i + 1);
        save(&fb, name);
    }
    check(used[0][0] && used[0][1] && used[1][0] && used[1][1], "demo",
          "titles never choose some of the effects");

    demo_set_layer(LAYER_BACKGROUND, 1);
    demo_set_layer(LAYER_MAIN, 0);
    demo_set_layer(LAYER_TEXT, 0);
    demo_set_layer(LAYER_SCOPE, 0);
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    for (n = 0; n < 200; n++) {
        demo_update(0.02f, &a);
        demo_draw(&fb);
        fb_cover_border(&fb);
    }
    QueryPerformanceCounter(&t1);
    ms = (double)(t1.QuadPart - t0.QuadPart) * 1000 / freq.QuadPart / 200;
    printf("all layers together: %.2f ms per frame\n", ms);
    check(ms < 8, "demo", "too slow for 50 fps");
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
    if (argc > 1) {
        folder = argv[1];
        CreateDirectoryA(folder, NULL);
    }
    scroller_set_text("HELLO WORLD 1234");
    test_common(&fx_raster, "raster");
    test_common(&fx_plasma, "plasma");
    test_common(&fx_chain, "chain");
    test_common(&fx_starfield, "starfield");
    test_common(&fx_scroller, "scroller");
    test_common(&fx_scope, "scope");
    test_raster();
    test_plasma();
    test_sprites();
    test_scope();
    test_scroller();
    test_titles();
    test_demo();
    save_font();
    printf(failures ? "%d check(s) FAILED\n" : "effect_test OK\n", failures);
    return failures != 0;
}
