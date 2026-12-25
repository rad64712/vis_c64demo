#include "audio.h"
#include <math.h>
#include <string.h>

#define BASS_HZ 160.0f
#define MID_HZ 2500.0f
#define TREBLE_HZ 12000.0f
#define SILENCE 1.0f       /* average sample value, out of 128 */
#define MIN_BEAT_GAP 0.25f /* seconds, so at most 240 BPM */
#define WARM_UP 0.4f       /* seconds before the averages mean anything */
#define MOST_CHANNELS 8    /* a larger number must be a sample rate */

/* How far an exponential average moves in dt seconds. */
static float blend(float dt, float seconds)
{
    return 1.0f - expf(-dt / seconds);
}

static float larger(float a, float b)
{
    return a > b ? a : b;
}

static float band_mean(const float *s, int from, int to)
{
    float sum = 0;
    int i;
    if (to <= from)
        to = from + 1;
    for (i = from; i < to; i++)
        sum += s[i];
    return sum / (float)(to - from);
}

/* Follows the recent maximum, so that the result does not depend on the volume.
** Input below the floor counts as silence. */
static float level(float *peak, float old, float value, float floor_value, float dt)
{
    float target;

    if (value > *peak)
        *peak = value;
    else
        *peak += (value - *peak) * blend(dt, 10.0f);
    target = value < floor_value ? 0 : value / (*peak > floor_value ? *peak : floor_value);
    if (target > 1)
        target = 1;
    return old + (target - old) * blend(dt, target > old ? 0.015f : 0.20f);
}

/* Strength of the bass, from the waveform. Averaging over 1 ms removes everything
** above roughly 500 Hz.
**
** The spectrum would be the obvious source, but for MP3 files Winamp 2.95 delivers
** the decoder's MDCT coefficients: they jump with the phase of the bass, and loud
** bass is cut off at 255. The waveform is exact and the same for all file types. */
static float bass_strength(const unsigned char waveform[2][AUDIO_SAMPLES], int channels,
                           int rate)
{
    int len = rate / 1000, blocks = AUDIO_SAMPLES / len, b, i, ch;
    float sum = 0;

    for (b = 0; b < blocks; b++) {
        int v = 0;
        for (ch = 0; ch < channels; ch++)
            for (i = b * len; i < (b + 1) * len; i++)
                v += (signed char)waveform[ch][i];
        sum += (float)v * v;
    }
    return sqrtf(sum / blocks) / (float)(len * channels);
}

/* The rhythm of everything that plays, for the beat clock: how much louder the bass,
** the whole sound and the treble became, on a logarithmic scale. */
static float measure_rise(Audio *a, const unsigned char waveform[2][AUDIO_SAMPLES],
                          int channels, float bass, float energy, float dt)
{
    float power[3], rise = 0, sum = 0;
    int ch, i;

    for (ch = 0; ch < channels; ch++)
        for (i = 1; i < AUDIO_SAMPLES; i++) {
            float d = (float)((signed char)waveform[ch][i] - (signed char)waveform[ch][i - 1]);
            sum += d * d;
        }
    power[0] = bass * bass;
    power[1] = energy * energy;
    power[2] = sum / (AUDIO_SAMPLES * channels);
    for (i = 0; i < 3; i++) {
        float loudness = logf(1.0f + power[i]); /* 1: the noise of 8-bit samples */
        if (loudness > a->loudness[i])
            rise += loudness - a->loudness[i];
        a->loudness[i] += (loudness - a->loudness[i]) * blend(dt, 0.05f);
    }
    return rise;
}

static void detect_beat(Audio *a, float bass, float dt)
{
    /* The onset is how far the bass rose above its recent value. */
    float onset = bass > a->ref ? bass - a->ref : 0, k;

    a->ref += (bass - a->ref) * blend(dt, 0.05f);

    a->threshold = a->onset_mean + 2.0f * sqrtf(a->onset_var);
    a->threshold = larger(a->threshold, 0.35f * a->onset_peak);
    /* Beats are rare spikes. Steady noise wobbles all the time, so its onsets rise
    ** far above neither their own average nor the average bass. */
    a->threshold = larger(a->threshold, 5.0f * a->onset_mean);
    a->threshold = larger(a->threshold, 1.0f * a->bass_mean);
    a->threshold = larger(a->threshold, 1.0f); /* one step of the 8-bit data */
    a->onset = onset;

    a->since_beat += dt;
    a->age += dt;
    a->beat = 0;
    if (onset > a->threshold) {
        if (a->armed && a->since_beat >= MIN_BEAT_GAP && a->age > WARM_UP) {
            a->beat = 1;
            a->since_beat = 0;
        }
        a->armed = 0;
    } else if (onset < 0.5f * a->threshold) {
        a->armed = 1;
    }

    k = blend(dt, 2.0f);
    a->onset_var += ((onset - a->onset_mean) * (onset - a->onset_mean) - a->onset_var) * k;
    a->onset_mean += (onset - a->onset_mean) * k;
    a->bass_mean += (bass - a->bass_mean) * k;
    if (onset > a->onset_peak)
        a->onset_peak = onset;
    else
        a->onset_peak -= a->onset_peak * blend(dt, 4.0f);
}

/* The sample rate in Hz, from two values that Winamp takes from the input plugin without
** checking them. in_mp4 2.1 for M4A files mixes the two up: 2 Hz and 48000 channels. */
static int true_rate(int rate, int channels)
{
    if (channels > MOST_CHANNELS && rate <= MOST_CHANNELS)
        rate = channels;
    if (rate < 8)
        return 44100; /* not set, or nonsense */
    if (rate < 1000)
        rate *= 1000; /* kHz */
    return rate < 192000 ? rate : 192000;
}

void audio_reset(Audio *a)
{
    memset(a, 0, sizeof *a);
}

void audio_update(Audio *a, const unsigned char spectrum[2][AUDIO_BINS],
                  const unsigned char waveform[2][AUDIO_SAMPLES],
                  int channels, int rate, float dt)
{
    float s[AUDIO_BINS], hz, sum = 0;
    /* With the two mixed up, the rate holds the number of channels. */
    int stereo = (channels > MOST_CHANNELS && rate > 0 ? rate : channels) > 1;
    int i, ch, low, mid, treble;
    float bass, energy;

    rate = true_rate(rate, channels);
    if (dt < 0.001f)
        dt = 0.001f;
    if (dt > 0.25f)
        dt = 0.25f;

    for (i = 0; i < AUDIO_BINS; i++)
        s[i] = stereo ? (spectrum[0][i] + spectrum[1][i]) * 0.5f : spectrum[0][i];
    for (ch = 0; ch <= stereo; ch++)
        for (i = 0; i < AUDIO_SAMPLES; i++) {
            float v = (signed char)waveform[ch][i]; /* declared unsigned, but signed */
            sum += v * v;
        }

    hz = rate * 0.5f / AUDIO_BINS;
    low = (int)(BASS_HZ / hz + 0.5f);
    mid = (int)(MID_HZ / hz);
    if (mid >= AUDIO_BINS) /* below 5 kHz the spectrum ends earlier */
        mid = AUDIO_BINS - 1;
    if (mid <= low)
        mid = low + 1;
    treble = (int)(TREBLE_HZ / hz);
    if (treble > AUDIO_BINS)
        treble = AUDIO_BINS;

    a->waveform = waveform;
    a->channels = 1 + stereo;
    bass = bass_strength(waveform, 1 + stereo, rate);
    a->bass = level(&a->peak[0], a->bass, bass, 0.5f, dt);
    a->mid = level(&a->peak[1], a->mid, band_mean(s, low, mid), 0.25f, dt);
    a->treble = level(&a->peak[2], a->treble, band_mean(s, mid, treble), 0.1f, dt);
    energy = sqrtf(sum / (AUDIO_SAMPLES * (1 + stereo)));
    a->energy = level(&a->peak[3], a->energy, energy, SILENCE, dt);
    a->silence = energy < SILENCE ? a->silence + dt : 0;
    a->rise = measure_rise(a, waveform, 1 + stereo, bass, energy, dt);
    detect_beat(a, bass, dt);
}
