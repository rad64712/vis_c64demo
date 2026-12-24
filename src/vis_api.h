/* Wraps sdk/vis.h, which has no include guard and does not include windows.h,
** and checks at compile time that the layout is the one Winamp 2.x uses. */
#ifndef VIS_API_H
#define VIS_API_H

#include <windows.h>
#include <stddef.h>
#include "vis.h"

_Static_assert(sizeof(void *) == 4, "Winamp 2 plugins must be 32-bit x86");
_Static_assert(sizeof(winampVisModule) == 2360, "winampVisModule size");
_Static_assert(offsetof(winampVisModule, waveformData) == 1188, "waveformData offset");
_Static_assert(offsetof(winampVisModule, Render) == 2348, "Render offset");

#endif
