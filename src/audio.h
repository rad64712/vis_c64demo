/* Turns Winamp's raw data into levels and beats. No Windows calls in here, so
** audio_test can run it with a simulated clock. */
#ifndef AUDIO_H
#define AUDIO_H

#define AUDIO_BINS 576
#define AUDIO_SAMPLES 576

typedef struct {
    float bass, mid, treble, energy; /* 0..1, relative to the recent maximum */
    int beat;                        /* 1 only in the frame that detects a beat */
    float onset, threshold;          /* what the beat detector compares */
    float silence;                   /* seconds since there was any sound */
    float rise;                      /* how much began to sound, at any frequency */
    const unsigned char (*waveform)[AUDIO_SAMPLES]; /* the block of the last update */
    int channels;

    /* internal */
    float peak[4];                   /* recent maximum of each level */
    float ref;                       /* what the bass was shortly before */
    float onset_mean, onset_var, onset_peak, bass_mean;
    float since_beat, age;
    float loudness[3];               /* slow logarithms of bass, all and treble */
    int armed;
} Audio;

void audio_reset(Audio *a);

/* spectrum and waveform hold one block of 576 values per channel, as in vis.h.
** dt is the time since the last call in seconds. */
void audio_update(Audio *a, const unsigned char spectrum[2][AUDIO_BINS],
                  const unsigned char waveform[2][AUDIO_SAMPLES],
                  int channels, int rate, float dt);

#endif
