/* A private copy of the plugin for each run. The plugin keeps its settings next to the
** DLL, so otherwise runs side by side would read each other's. */
#ifndef SANDBOX_H
#define SANDBOX_H

#include <windows.h>

/* Copies the DLL and puts the path of the copy into its place. Returns 0 on failure. */
int sandbox_enter(char dll[MAX_PATH]);

/* The settings file next to the copy. */
const char *sandbox_ini(void);

/* Deletes the copy, once the DLL is unloaded. If it cannot be unloaded, a later run
** deletes it. */
void sandbox_leave(void);

#endif
