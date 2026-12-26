/* The settings dialog, and the About page behind its button. */
#ifndef DIALOG_H
#define DIALOG_H

#include <windows.h>

/* Returns 1 if the user has stored new settings. */
int dialog_settings(HWND parent);

/* 1 unless the user has turned the limit off. This is stored nowhere, so it is 1 again when
** Winamp starts the next time. Any thread may ask. */
int dialog_limits_flashes(void);

#endif
