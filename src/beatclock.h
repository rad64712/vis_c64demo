/* Turns detected beats, which skip some and invent others, into a steady clock.
** Without a clear beat it unlocks and passes the detected beats through.
** No Windows calls, so audio_test can run it with a simulated clock. */
#ifndef BEATCLOCK_H
#define BEATCLOCK_H

#include "audio.h"

#define BEATCLOCK_FRAMES 600 /* 12 seconds at 50 fps */

/* What tells the beat while the clock is not locked. */
enum { BY_BASS, BY_KICK, BY_TREBLE, BY_COUNT };

typedef struct {
    int beat;     /* 1 in the frame of a beat: the clock's own while locked, otherwise a
                  ** detected one, or a made-up one if there are none for long */
    int locked;
    float period; /* seconds per beat while locked, otherwise 0 */
    int count;    /* beats since it locked, the current one included */
    int on_kick;  /* a steady but hidden kick drum leads */
    int by;       /* BY_BASS, or another one while the bass has nothing to say */
    int heard;    /* 1 in the frame that detects a beat in what leads */

    /* internal */
    double now, next, last;            /* next and last beat of the clock */
    double time[BEATCLOCK_FRAMES];     /* ring buffer: when, and how much began to */
    float rise[BEATCLOCK_FRAMES];      /* sound there, at all frequencies and */
    float bass[BEATCLOCK_FRAMES];      /* in the bass, */
    int frames;
    float kick[BEATCLOCK_FRAMES];      /* and in the deepest bass */
    float learned;                     /* the last tempo, seconds per beat, or 0 */
    float usual, usual_kick;           /* average rise and kick per second */
    double next_look, good_until, last_kick, last_heard;
    double found[BY_COUNT][2];         /* when each one last found something, and before */
    double candidate_period, candidate_phase, candidate_since;
    float off_votes;                   /* seconds the bass spoke for the off-beat */
} BeatClock;

void beatclock_reset(BeatClock *c);
void beatclock_update(BeatClock *c, const Audio *a, float dt);

#endif
