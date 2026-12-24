/* Turns detected beats, which skip some and invent others, into a steady clock.
** Without a clear beat it unlocks and passes the detected beats through.
** No Windows calls, so audio_test can run it with a simulated clock. */
#ifndef BEATCLOCK_H
#define BEATCLOCK_H

#include "audio.h"

#define BEATCLOCK_FRAMES 600 /* 12 seconds at 50 fps */

typedef struct {
    int beat;     /* 1 in the frame of a beat: the clock's own while locked */
    int locked;
    float period; /* seconds per beat while locked, otherwise 0 */
    int count;    /* beats since it locked, the current one included */

    /* internal */
    double now, next, last;            /* next and last beat of the clock */
    double time[BEATCLOCK_FRAMES];     /* ring buffer: when, and how much began to */
    float rise[BEATCLOCK_FRAMES];      /* sound there, at all frequencies and */
    float bass[BEATCLOCK_FRAMES];      /* in the bass */
    int frames;
    float usual;                       /* average rise per second */
    double next_look, good_until;
    double candidate_period, candidate_phase, candidate_since;
    float off_votes;                   /* seconds the bass spoke for the off-beat */
} BeatClock;

void beatclock_reset(BeatClock *c);
void beatclock_update(BeatClock *c, const Audio *a, float dt);

#endif
