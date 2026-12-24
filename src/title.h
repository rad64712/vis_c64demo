/* The title of the track that Winamp plays. */
#ifndef TITLE_H
#define TITLE_H

#include <windows.h>

#define TITLE_SIZE 256

/* Turns a title into characters that the font has: accents are removed, letters
** become capitals, everything unknown becomes a space. */
void title_clean(const wchar_t *in, char out[TITLE_SIZE]);

/* Asks Winamp. Returns 0 if it does not answer in time or has no title; out is then
** unchanged. Never blocks for long: Winamp may be waiting for our thread. */
int title_get(HWND winamp, char out[TITLE_SIZE]);

#endif
