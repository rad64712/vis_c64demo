/* The user's choices, in vis_c64demo.ini next to the DLL. */
#ifndef SETTINGS_H
#define SETTINGS_H

#include "director.h"
#include <windows.h>

typedef struct {
    unsigned effects[LAYER_COUNT]; /* for each layer one bit per effect that may appear */
    int boot_screen, on_top, keep_window;
    int has_window;                /* a window position is stored */
    RECT window;                   /* as in WINDOWPLACEMENT.rcNormalPosition */
    int maximized;
} Settings;

/* The number of effects that the user can choose from, and each one's place. */
#define SETTINGS_EFFECTS 31
extern const struct SettingsEffect {
    int layer, effect;
    const wchar_t *key;
} settings_effects[SETTINGS_EFFECTS];

/* What is missing or damaged gets its default. */
void settings_load(Settings *s);

/* Both return 0 if the file cannot be written. The window has its own function, because
** it is stored when the window closes, and the rest when the dialog does. */
int settings_save(const Settings *s);
int settings_save_window(const RECT *window, int maximized);

#endif
