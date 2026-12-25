#ifndef SCROLLER_H
#define SCROLLER_H

#include "audio.h"

/* Sets the text of fx_scroller and fx_dycp, and starts it at the right edge. Only characters of
** the font are shown. Call it before fx_scroller.init or at any later time. */
void scroller_set_text(const char *text);
const char *scroller_text(void);

/* On a treble hit, one of the visible letters hops: higher for a harder hit. */
#define HOPS 4 /* at the same time */
typedef struct {
    int letter[HOPS];
    float since[HOPS], height[HOPS]; /* seconds, lines */
    int count;
} Hops;

void hops_reset(Hops *h);
/* first, last: the letters on the screen now */
void hops_update(Hops *h, float dt, const Audio *audio, int first, int last);
int hops_lift(const Hops *h, int letter); /* how many lines the letter is up */

#endif
