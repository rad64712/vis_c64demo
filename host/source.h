/* Audio for the test programs: synthetic signals or a WAV file, delivered as the
** 8-bit waveform and spectrum blocks that Winamp hands to a plugin. */
#ifndef SOURCE_H
#define SOURCE_H

#define SRC_BLOCK 576

enum { SIG_SINE, SIG_QUIET, SIG_NOISE, SIG_SILENCE, SIG_KICK, SIG_MIX, SIG_BASSLINE,
       SIG_COUNT,
       SIG_WAV = SIG_COUNT };
extern const char *const SIGNAL_NAMES[SIG_COUNT + 1];

/* What the spectrum looks like.
** MP3: what Winamp 2.95 delivers for MP3 files, measured with an F8 recording. It is
** the size of the decoder's own MDCT coefficients, about 4.7 times amplified and cut
** off at 255. They jump with the phase of the signal, and loud bass is cut off.
** The others are ordinary spectra with three ways to turn amplitudes into 0..255,
** because it is unknown what Winamp does for other file types. */
enum { SCALE_MP3, SCALE_LINEAR, SCALE_SQRT, SCALE_LOG, SCALE_COUNT };
extern const char *const SCALE_NAMES[SCALE_COUNT];

typedef struct {
    int signal, scale, channels, rate;
    double bpm, gain;      /* for SIG_KICK, SIG_MIX and SIG_BASSLINE */
    int jumpy;             /* 1: too early, then blocks repeat, as in_mp4 2.1 does it */
    double skipped, extra; /* part of the kicks left out; phantoms per beat */
    double change_at, bpm_after; /* if set: the kicks get another tempo, or 0: stop */
    unsigned char *file;   /* WAV: the whole file */
    const short *pcm;      /* WAV: interleaved samples inside file */
    int length;            /* WAV: in sample frames */
    float *rendered[2];    /* see source_render */
    int rendered_length;
} Source;

/* Sets the defaults: 44.1 kHz stereo, 120 BPM, full volume. */
void source_init(Source *s, int signal);

/* 16-bit PCM, mono or stereo. Returns NULL on success, otherwise the reason. */
const char *source_open_wav(Source *s, const char *path);
void source_close(Source *s);

/* Optional: computes a synthetic signal in advance, which is much faster when the
** same samples are used for many blocks. Returns 0 if memory runs out. */
int source_render(Source *s, double seconds);

/* The data at time t in seconds. With SCALE_MP3 it is the MP3 block that plays at t,
** and like in Winamp its spectrum reaches a little ahead. The others use only
** samples before t. Pass 0 channels for data that is not wanted. */
void source_fill(const Source *s, double t,
                 unsigned char wave[2][SRC_BLOCK], int wave_channels,
                 unsigned char spectrum[2][SRC_BLOCK], int spectrum_channels);

#endif
