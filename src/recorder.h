/* Saves the raw data that Winamp delivers to %TEMP%\vis_c64demo_rec.bin, for
** audio_test --replay. Used in Debug builds only. */
#ifndef RECORDER_H
#define RECORDER_H

#include "vis_api.h"

void recorder_toggle(void); /* a new recording replaces the old one */
void recorder_add(const winampVisModule *mod, float dt, int beat);
void recorder_stop(void);
int recorder_active(void);

#endif
