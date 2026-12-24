#include "screens.h"
#include "font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLUMNS 40
#define LINES 25
#define MAX_TITLE 60 /* longer ones are cut, so the command fits on two lines */

/* When each part begins, in seconds. */
#define TYPE_LOAD 0.4f
#define SEARCH 1.6f
#define LOADING 2.1f
#define LOADED 3.1f
#define TYPE_RUN 3.2f
#define END 3.6f

static struct {
    char load[MAX_TITLE + 16], search[MAX_TITLE + 16];
    float time;
} s;

typedef struct {
    Framebuffer *fb;
    int column, line, color;
} Cursor;

static void print(Cursor *c, const char *text, int count)
{
    int x, y;

    for (; *text && count > 0; text++, count--) {
        if (*text == '\n' || c->column == COLUMNS) {
            c->column = 0;
            c->line++;
            if (*text == '\n')
                continue;
        }
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                if (font_pixel(*text, x, y))
                    fb_rect(c->fb, c->column * 8 + x, c->line * 8 + y, 1, 1, c->color);
        c->column++;
    }
}

static void draw_cursor(const Cursor *c, float seconds)
{
    if (fmodf(seconds, 0.8f) < 0.4f)
        fb_rect(c->fb, c->column % COLUMNS * 8, (c->line + c->column / COLUMNS) * 8, 8, 8,
                c->color);
}

/* How many characters of a text are typed by now. */
static int typed(const char *text, float begin, float end)
{
    float part = (s.time - begin) / (end - begin);
    int length = (int)strlen(text);
    return part <= 0 ? 0 : part >= 1 ? length : (int)(part * length);
}

void boot_start(const char *title)
{
    snprintf(s.load, sizeof s.load, "LOAD\"%.*s\",8,1", MAX_TITLE, title);
    snprintf(s.search, sizeof s.search, "SEARCHING FOR %.*s", MAX_TITLE, title);
    s.time = 0;
}

int boot_update(float dt)
{
    s.time += dt;
    return s.time >= END;
}

/* Stripes of uneven height that drift through the border, like a tape loader's. */
static void draw_loader(Framebuffer *fb)
{
    static const unsigned char colors[] = {
        C64_BROWN, C64_ORANGE, C64_BLUE, C64_PURPLE, C64_LIGHT_BLUE, C64_RED, C64_GREY
    };
    int offset = (int)((s.time - LOADING) * 70), y;

    for (y = 0; y < FB_H; y++) {
        int at = y + offset;
        fb->border[y] = colors[(at / 13 + (at + 40) / 29) % (int)sizeof colors];
    }
}

void boot_draw(Framebuffer *fb)
{
    Cursor c = { fb, 0, 1, C64_LIGHT_BLUE };

    fb_set_colors(fb, C64_LIGHT_BLUE, C64_BLUE);
    if (s.time >= LOADING && s.time < LOADED)
        draw_loader(fb);
    fb_clear(fb);
    print(&c, "     **** C64 DEMO FOR WINAMP ****\n\n", 100);
    print(&c, "  16 COLORS  8 SPRITES  576 BYTES FREE\n\nREADY.\n", 100);
    print(&c, s.load, typed(s.load, TYPE_LOAD, SEARCH - 0.2f));
    if (s.time >= SEARCH) {
        print(&c, "\n\n", 2);
        print(&c, s.search, 100);
    }
    if (s.time >= LOADING)
        print(&c, "\nLOADING", 100);
    if (s.time >= LOADED) {
        print(&c, "\nREADY.\n", 100);
        print(&c, "RUN", typed("RUN", TYPE_RUN, END - 0.1f));
    }
    if (s.time < SEARCH || s.time >= LOADED)
        draw_cursor(&c, 0);
}

void quiet_draw(Framebuffer *fb, float seconds)
{
    Cursor c = { fb, 0, 1, C64_LIGHT_BLUE };

    fb_set_colors(fb, C64_LIGHT_BLUE, C64_BLUE);
    fb_clear(fb);
    print(&c, "GREETINGS FROM CLAUDE AND RADEK\n\n", 100);
    print(&c, "READY.\n", 100);
    draw_cursor(&c, seconds);
}

static void print_at(Framebuffer *fb, int column, int line, int color, const char *text)
{
    Cursor c = { fb, 0, 0, C64_BLACK };
    c.column = column;
    c.line = line;
    c.color = color;
    print(&c, text, COLUMNS);
}

/* A raster bar, bright in the middle, that crosses the border too. */
static void draw_bar(Framebuffer *fb, int middle, const unsigned char ramp[FB_RAMP_LEN])
{
    int i;
    for (i = 1 - FB_RAMP_LEN; i < FB_RAMP_LEN; i++)
        fb->border[SCREEN_Y + middle + i] = fb->background[SCREEN_Y + middle + i] =
            ramp[FB_RAMP_LEN - 1 - abs(i)];
}

void about_draw(Framebuffer *fb)
{
    static const char *const keys[][2] = {
        { "F1", "THIS PAGE" },
        { "F9", "WHAT THE PLUGIN HEARS" },
        { "ALT+ENTER", "FULL SCREEN" },
        { "2X CLICK", "FULL SCREEN TOO" },
        { "ESC", "BACK TO WINDOW, CLOSE" },
        { "OTHERS", "GO TO WINAMP" }
    };
    int i;

    fb_set_colors(fb, C64_BLACK, C64_BLACK);
    draw_bar(fb, 12, fb_ramps[0]);
    draw_bar(fb, 60, fb_ramps[0]);
    draw_bar(fb, 188, fb_ramps[1]);
    fb_clear(fb);
    print_at(fb, 10, 3, C64_WHITE, "C64 DEMO FOR WINAMP 2");
    print_at(fb, 13, 5, C64_GREY, "VERSION " PLUGIN_VERSION);
    for (i = 0; i < 6; i++) {
        print_at(fb, 5, 9 + i, C64_YELLOW, keys[i][0]);
        print_at(fb, 17, 9 + i, C64_LIGHT_GREY, keys[i][1]);
    }
    print_at(fb, 9, 17, C64_WHITE, "MADE BY RADEK AND CLAUDE");
    print_at(fb, 5, 19, C64_LIGHT_RED, "RADEK");
    print_at(fb, 13, 19, C64_LIGHT_GREY, "IDEAS, EARS AND TESTING");
    print_at(fb, 5, 20, C64_LIGHT_RED, "CLAUDE");
    print_at(fb, 13, 20, C64_LIGHT_GREY, "CODE, PIXELS AND BUGS");
}
