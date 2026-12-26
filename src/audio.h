/* Turns Winamp's raw data into levels and beats. No Windows calls in here, so
** audio_test can run it with a simulated clock. */
#ifndef AUDIO_H
#define AUDIO_H

#define AUDIO_BINS 576
#define AUDIO_SAMPLES 576
#define AUDIO_LOOK_BACK 40
#define AUDIO_BANDS 20

/* Finds the moments when a level suddenly rises. */
typedef struct {
    float now, threshold;            /* how far it just rose, and how far it must */
    float peak;                      /* the strongest rise lately */
    int found;                       /* 1 only in the frame that finds one */

    /* internal */
    float ref;                       /* the level shortly before */
    float mean, var, level_mean, since;
    int armed;
} Onsets;

typedef struct {
    float bass, mid, treble, energy; /* 0..1, relative to the recent maximum */
    int beat;                        /* 1 only in the frame that detects a beat in the bass */
    float hit;                       /* how hard a treble sound such as a hi-hat or snare
                                     ** sets in, 0..1; 0 in all other frames */
    Onsets low;                      /* all of the bass: these are the beats */
    Onsets kick;                     /* only the deepest, below about 70 Hz. A soft kick under
                                     ** a loud bass line shows only here, but in other music
                                     ** these are bass notes. The beat clock decides. */
    float bands[AUDIO_BANDS];        /* from deep to high, 0..1, each relative to its own
                                     ** recent maximum */
    float silence;                   /* seconds since there was any sound */
    float ahead;                     /* seconds this block is early, or late if negative */
    float rise;                      /* how much began to sound, at any frequency */
    const unsigned char (*waveform)[AUDIO_SAMPLES]; /* the block of the last update */
    int channels;

    /* internal */
    float peak[4];                   /* recent maximum of each level */
    float band_peak[AUDIO_BANDS];
    float age;
    float loudness[3];               /* slow logarithms of bass, all and treble */
    unsigned blocks[AUDIO_LOOK_BACK]; /* checksums of the last blocks, a ring */
    int places[AUDIO_LOOK_BACK];     /* and their places in the music, in blocks */
    int block_count, place;
    float since_jump, jump_time;     /* seconds: since the last jump, and between all */
    int jumps, jump_from, jump_blocks; /* the blocks played in that time */
    float edge, edge_mean, usual;    /* treble now and lately; the usual loudness */
    float since_hit;
    int hit_armed;
} Audio;

void audio_reset(Audio *a);

/* spectrum and waveform hold one block of 576 values per channel, as in vis.h.
** dt is the time since the last call in seconds. */
void audio_update(Audio *a, const unsigned char spectrum[2][AUDIO_BINS],
                  const unsigned char waveform[2][AUDIO_SAMPLES],
                  int channels, int rate, float dt);

#endif
