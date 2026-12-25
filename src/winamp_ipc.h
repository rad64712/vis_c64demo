/* The few Winamp 2.x messages this plugin uses. Send them to the main window:
**   SendMessage(module->hwndParent, WM_WA_IPC, parameter, IPC_...) */
#ifndef WINAMP_IPC_H
#define WINAMP_IPC_H

#include <windows.h>

#define WM_WA_IPC WM_USER

/* Index of the current playlist entry. The parameter is 0. */
#define IPC_GETLISTPOS 125

/* Title of the playlist entry given as the parameter: a char pointer owned by
** Winamp, or NULL. Works only inside Winamp's process, so copy it right away. */
#define IPC_GETPLAYLISTTITLE 212

/* The same for its file name with the path. */
#define IPC_GETPLAYLISTFILE 211

#endif
