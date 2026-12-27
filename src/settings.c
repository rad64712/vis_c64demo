#include "settings.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

const struct SettingsEffect settings_effects[SETTINGS_EFFECTS] = {
    { LAYER_BACKGROUND, BACKGROUND_RASTER, L"RasterBars" },
    { LAYER_BACKGROUND, BACKGROUND_PLASMA, L"Plasma" },
    { LAYER_BACKGROUND, BACKGROUND_LANDSCAPE, L"Landscape" },
    { LAYER_BACKGROUND, BACKGROUND_ROTOZOOM, L"Rotozoomer" },
    { LAYER_BACKGROUND, BACKGROUND_TUNNEL, L"Tunnel" },
    { LAYER_BACKGROUND, BACKGROUND_KALEIDO, L"Kaleidoscope" },
    { LAYER_BACKGROUND, BACKGROUND_FLOOR, L"Floor" },
    { LAYER_BACKGROUND, BACKGROUND_FIRE, L"Fire" },
    { LAYER_BACKGROUND, BACKGROUND_GLOW, L"GlowTrails" },
    { LAYER_BACKGROUND, BACKGROUND_CHARS, L"CharacterPlasma" },
    { LAYER_BACKGROUND, BACKGROUND_CITY, L"NightCity" },
    { LAYER_BACKGROUND, BACKGROUND_DOTS, L"DotTunnel" },
    { LAYER_BACKGROUND, BACKGROUND_MOIRE, L"InterferenceCircles" },
    { LAYER_BACKGROUND, BACKGROUND_WORMHOLE, L"Wormhole" },
    { LAYER_BACKGROUND, BACKGROUND_FIREWORKS, L"Fireworks" },
    { LAYER_BACKGROUND, BACKGROUND_MAZE, L"MazeGround" },
    { LAYER_MAIN, MAIN_CHAIN, L"SpriteChain" },
    { LAYER_MAIN, MAIN_STARFIELD, L"Starfield" },
    { LAYER_MAIN, MAIN_VECTOR, L"VectorShapes" },
    { LAYER_MAIN, MAIN_SPHERE, L"DotSphere" },
    { LAYER_MAIN, MAIN_TWISTER, L"Twister" },
    { LAYER_MAIN, MAIN_KEFRENS, L"KefrensBars" },
    { LAYER_MAIN, MAIN_BORDER, L"BorderSprites" },
    { LAYER_MAIN, MAIN_SOLID, L"SolidShapes" },
    { LAYER_MAIN, MAIN_KNOT, L"BallKnot" },
    { LAYER_MAIN, MAIN_DISCO, L"DiscoBall" },
    { LAYER_MAIN, MAIN_DANCER, L"Dancer" },
    { LAYER_TEXT, TEXT_SINE, L"SineScroller" },
    { LAYER_TEXT, TEXT_DYCP, L"WaveScroller" },
    { LAYER_TEXT, TEXT_BIG, L"BigScroller" },
    { LAYER_SCOPE, 0, L"Oscilloscope" },
    { LAYER_SHIFTER, 0, L"LineBending" }
};

extern IMAGE_DOS_HEADER __ImageBase; /* this DLL, whoever loaded it */

/* Our DLL's path with another extension. Returns 0 on failure. */
static int file_path(wchar_t path[MAX_PATH])
{
    DWORD length = GetModuleFileNameW((HMODULE)&__ImageBase, path, MAX_PATH);
    wchar_t *dot;

    if (!length || length >= MAX_PATH)
        return 0;
    dot = wcsrchr(path, L'.');
    if (!dot || dot + 5 > path + MAX_PATH)
        return 0;
    wcscpy(dot, L".ini");
    return 1;
}

/* A whole number, or the default for anything else. */
static int read_number(const wchar_t *path, const wchar_t *section, const wchar_t *key,
                       int low, int high, int default_value)
{
    wchar_t text[32], *end;
    long n;

    GetPrivateProfileStringW(section, key, L"", text, 32, path);
    n = wcstol(text, &end, 10);
    return end == text || *end || n < low || n > high ? default_value : (int)n;
}

void settings_load(Settings *s)
{
    enum { NONE = 1 << 20, FAR_AWAY = 100000 };
    wchar_t path[MAX_PATH];
    int i, has_path = file_path(path);

    memset(s, 0, sizeof *s);
    if (!has_path)
        path[0] = 0; /* finds nothing, so everything gets its default */
    for (i = 0; i < SETTINGS_EFFECTS; i++)
        if (!has_path || read_number(path, L"Effects", settings_effects[i].key, 0, 1, 1))
            s->effects[settings_effects[i].layer] |= 1u << settings_effects[i].effect;
    if (!s->effects[LAYER_BACKGROUND])
        s->effects[LAYER_BACKGROUND] = (1u << BACKGROUNDS) - 1;
    s->boot_screen = s->keep_window = 1;
    if (!has_path)
        return;
    s->boot_screen = read_number(path, L"Options", L"BootScreen", 0, 1, 1);
    s->on_top = read_number(path, L"Options", L"AlwaysOnTop", 0, 1, 0);
    s->keep_window = read_number(path, L"Options", L"KeepWindow", 0, 1, 1);

    s->window.left = read_number(path, L"Window", L"Left", -FAR_AWAY, FAR_AWAY, NONE);
    s->window.top = read_number(path, L"Window", L"Top", -FAR_AWAY, FAR_AWAY, NONE);
    s->window.right = read_number(path, L"Window", L"Right", -FAR_AWAY, FAR_AWAY, NONE);
    s->window.bottom = read_number(path, L"Window", L"Bottom", -FAR_AWAY, FAR_AWAY, NONE);
    s->maximized = read_number(path, L"Window", L"Maximized", 0, 1, 0);
    s->has_window = s->window.left != NONE && s->window.top != NONE
        && s->window.right != NONE && s->window.bottom != NONE
        && s->window.right > s->window.left && s->window.bottom > s->window.top;
}

/* Adds "key=value" to the list of a section, which ends with an empty string. */
static wchar_t *add(wchar_t *at, const wchar_t *key, int value)
{
    return at + swprintf(at, 40, L"%ls=%d", key, value) + 1;
}

int settings_save(const Settings *s)
{
    wchar_t path[MAX_PATH], list[SETTINGS_EFFECTS * 40 + 1] = {0}, *at = list;
    int i;

    if (!file_path(path))
        return 0;
    for (i = 0; i < SETTINGS_EFFECTS; i++)
        at = add(at, settings_effects[i].key,
                 s->effects[settings_effects[i].layer] >> settings_effects[i].effect & 1);
    *at = 0;
    if (!WritePrivateProfileSectionW(L"Effects", list, path))
        return 0;
    at = add(list, L"BootScreen", s->boot_screen);
    at = add(at, L"AlwaysOnTop", s->on_top);
    at = add(at, L"KeepWindow", s->keep_window);
    *at = 0;
    return WritePrivateProfileSectionW(L"Options", list, path) != 0;
}

int settings_save_window(const RECT *window, int maximized)
{
    wchar_t path[MAX_PATH], list[5 * 40 + 1], *at;

    if (!file_path(path))
        return 0;
    at = add(list, L"Left", window->left);
    at = add(at, L"Top", window->top);
    at = add(at, L"Right", window->right);
    at = add(at, L"Bottom", window->bottom);
    at = add(at, L"Maximized", maximized);
    *at = 0;
    return WritePrivateProfileSectionW(L"Window", list, path) != 0;
}
