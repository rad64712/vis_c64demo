#include "audio.h"
#include <math.h>
#include <string.h>

#define BASS_HZ 160.0f
#define MID_HZ 2500.0f
#define TREBLE_HZ 12000.0f
#define SILENCE 1.0f       /* average sample value, out of 128 */
#define MIN_BEAT_GAP 0.25f /* seconds, so at most 240 BPM */
#define MIN_HIT_GAP 0.08f  /* the same for treble hits */
#define WARM_UP 0.4f       /* seconds before the averages mean anything */
#define LEAST_KICK 0.15f   /* part of the usual loudness */
#define SMALLEST_JUMP 3    /* blocks */
#define LONGEST_WITHOUT 15.0f /* seconds without a jump, then there are none any more */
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

/* How strong each frequency band is, from the waveform for the same reason as the bass. Left is
** the real part and right the imaginary part, so one transform does both. */
static void measure_bands(Audio *a, const unsigned char waveform[2][AUDIO_SAMPLES], int stereo,
                          int rate, float dt)
{
    enum { N = 512, HALF = N / 2 };
    /* The first frequencies of the bands, in steps of 86 Hz at 44.1 kHz: up to 14 kHz. */
    static const short edges[AUDIO_BANDS + 1] = {
        1, 2, 3, 4, 5, 6, 8, 10, 13, 16, 20, 25, 31, 39, 48, 60, 75, 93, 115, 140, 170
    };
    static float cosine[N], sine[N], re[N], im[N];
    int step = rate / 50000 + 1, n = AUDIO_SAMPLES / step, i, k, size, bit, j;

    if (cosine[0] == 0)
        for (i = 0; i < N; i++) {
            cosine[i] = cosf(6.2831853f * i / N);
            sine[i] = sinf(6.2831853f * i / N);
        }
    if (n > N)
        n = N;
    for (i = 0, j = 0; i < N; i++) { /* in the order that the transform needs */
        float window = i < n ? 0.5f - 0.5f * cosf(6.2831853f * (i + 0.5f) / n) : 0;
        int at = i < n ? i * step : 0;
        re[j] = window * (signed char)waveform[0][at];
        im[j] = stereo ? window * (signed char)waveform[1][at] : 0;
        for (bit = HALF; bit && (j & bit); bit >>= 1)
            j ^= bit;
        j |= bit;
    }
    for (size = 1; size < N; size *= 2)
        for (k = 0; k < size; k++) {
            float c = cosine[k * (HALF / size)], d = -sine[k * (HALF / size)];
            for (i = k; i < N; i += 2 * size) {
                float x = re[i + size] * c - im[i + size] * d;
                float y = re[i + size] * d + im[i + size] * c;
                re[i + size] = re[i] - x;
                im[i + size] = im[i] - y;
                re[i] += x;
                im[i] += y;
            }
        }
    for (k = 0; k < AUDIO_BANDS; k++) {
        float power = 0;
        for (i = edges[k]; i < edges[k + 1]; i++) /* left and right together */
            power += re[i] * re[i] + im[i] * im[i] + re[N - i] * re[N - i] + im[N - i] * im[N - i];
        /* A tone gives its amplitude in steps of the 8-bit data. Their noise is about 0.03. */
        power = sqrtf(power / (2 * (1 + stereo) * (edges[k + 1] - edges[k]))) / (0.25f * n);
        a->bands[k] = level(&a->band_peak[k], a->bands[k], power, 0.12f, dt);
    }
}

/* A treble hit: the edges in the waveform suddenly get steeper. How much counts depends on
** how loud the music usually is. edge: average step from one sample to the next. */
static void detect_hit(Audio *a, float edge, float energy, float dt)
{
    float rise, threshold;

    a->edge += (edge - a->edge) * blend(dt, edge > a->edge ? 0.008f : 0.06f);
    a->edge_mean += (edge - a->edge_mean) * blend(dt, edge > a->edge_mean ? 0.18f : 0.25f);
    a->usual += (energy - a->usual) * blend(dt, energy > a->usual ? 0.8f : 1.8f);
    rise = a->edge - a->edge_mean;
    threshold = 0.5f + 0.15f * a->usual; /* 0.5: the noise of 8-bit samples */

    a->hit = 0;
    a->since_hit += dt;
    if (rise > threshold) {
        if (a->hit_armed && a->since_hit >= MIN_HIT_GAP && a->age > WARM_UP) {
            a->hit = rise < 3 * threshold ? rise / (3 * threshold) : 1;
            a->since_hit = 0;
        }
        a->hit_armed = 0;
    } else if (rise < 0.6f * threshold) {
        a->hit_armed = 1;
    }
}

/* Strength of the kick drum: only what is deeper than most bass notes. A block is shorter than
** one swing at 50 Hz, so this multiplies it with two halves of such a swing, one even and one
** odd. Together they give the same result wherever the block begins in the swing. They pass
** 25 to 65 Hz and leave little of what is above 100 Hz. */
static float kick_strength(const unsigned char waveform[2][AUDIO_SAMPLES], int channels,
                           int rate)
{
    int len = rate / 1000, n = AUDIO_SAMPLES / len, first, b, i, ch;
    float even = 0, odd = 0;

    if (n > 13) /* 13 ms: longer blocks need no help, but these filters fit only that */
        n = 13;
    first = (AUDIO_SAMPLES - n * len) / 2;
    for (b = 0; b < n; b++) {
        float at = (b + 0.5f) / n - 0.5f; /* -0.5..0.5 */
        int v = 0;
        for (ch = 0; ch < channels; ch++)
            for (i = first + b * len; i < first + (b + 1) * len; i++)
                v += (signed char)waveform[ch][i];
        even += v * (0.114f + 0.051f * cosf(6.283185f * at));
        odd += v * 0.177f * sinf(3.141593f * at);
    }
    return sqrtf((even * even + odd * odd) / 2) * 12 / n / (float)(len * channels);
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
    detect_hit(a, sqrtf(power[2]), energy, dt);
    for (i = 0; i < 3; i++) {
        float loudness = logf(1.0f + power[i]); /* 1: the noise of 8-bit samples */
        if (loudness > a->loudness[i])
            rise += loudness - a->loudness[i];
        a->loudness[i] += (loudness - a->loudness[i]) * blend(dt, 0.05f);
    }
    return rise;
}

/* least: smaller rises never count. ready: the averages mean something by now */
static void find_onset(Onsets *o, float level, float least, int ready, float dt)
{
    /* The onset is how far the level rose above its recent value. */
    float onset = level > o->ref ? level - o->ref : 0, k;

    o->ref += (level - o->ref) * blend(dt, 0.05f);

    o->threshold = o->mean + 2.0f * sqrtf(o->var);
    o->threshold = larger(o->threshold, 0.35f * o->peak);
    /* Beats are rare spikes. Steady noise wobbles all the time, so its onsets rise
    ** far above neither their own average nor the average level. */
    o->threshold = larger(o->threshold, 5.0f * o->mean);
    o->threshold = larger(o->threshold, 1.0f * o->level_mean);
    o->threshold = larger(o->threshold, least);
    o->now = onset;

    o->since += dt;
    o->found = 0;
    if (onset > o->threshold) {
        if (o->armed && o->since >= MIN_BEAT_GAP && ready) {
            o->found = 1;
            o->since = 0;
        }
        o->armed = 0;
    } else if (onset < 0.5f * o->threshold) {
        o->armed = 1;
    }

    k = blend(dt, 2.0f);
    o->var += ((onset - o->mean) * (onset - o->mean) - o->var) * k;
    o->mean += (onset - o->mean) * k;
    o->level_mean += (level - o->level_mean) * k;
    if (onset > o->peak)
        o->peak = onset;
    else
        o->peak -= o->peak * blend(dt, 4.0f);
}

/* Winamp plays M4A files with in_mp4 2.1 to us a little too fast: each block follows directly on
** the one before, although less time has passed. After some seconds it jumps back by about
** nine blocks and repeats them. No beat keeps time that way, so this finds the repeated blocks
** and works out when each one really sounds. */
static void find_place(Audio *a, const unsigned char waveform[2][AUDIO_SAMPLES], int channels,
                       int silent, float dt)
{
    unsigned sum = 2166136261u;
    int ch, i, back, count, next = a->place + 1;

    for (ch = 0; ch < channels; ch++)
        for (i = 0; i < AUDIO_SAMPLES; i++)
            sum = (sum ^ waveform[ch][i]) * 16777619u;
    count = a->block_count < AUDIO_LOOK_BACK ? a->block_count : AUDIO_LOOK_BACK;
    a->since_jump += dt;
    a->place = next;
    for (back = 1; back <= count && !silent; back++) {
        i = (a->block_count - back) % AUDIO_LOOK_BACK;
        if (a->blocks[i] == sum) {
            a->place = a->places[i];
            break;
        }
    }
    i = a->block_count++ % AUDIO_LOOK_BACK;
    a->blocks[i] = silent ? 0 : sum;
    a->places[i] = a->place;

    if (next - a->place >= SMALLEST_JUMP) {
        /* How long a block lasts follows from the time between two jumps. */
        if (a->jumps++) {
            a->jump_time += a->since_jump;
            a->jump_blocks += a->place - a->jump_from;
        }
        a->jump_from = a->place;
        a->since_jump = 0;
        if (a->jump_blocks > 0) /* it was as much too early as it is now too late */
            a->ahead = -0.5f * (next - a->place) * a->jump_time / a->jump_blocks;
    } else if (a->since_jump > LONGEST_WITHOUT) {
        a->jumps = a->jump_blocks = 0;
        a->jump_time = a->ahead = 0;
    } else if (a->jump_blocks > 0) {
        a->ahead += (a->place - next + 1) * a->jump_time / a->jump_blocks - dt;
    }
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
    measure_bands(a, waveform, stereo, rate, dt);
    a->silence = energy < SILENCE ? a->silence + dt : 0;
    a->rise = measure_rise(a, waveform, 1 + stereo, bass, energy, dt);
    find_place(a, waveform, 1 + stereo, energy < SILENCE, dt);
    a->age += dt;
    /* 1 is one step of the 8-bit data. In noise and high tones the deepest bass is only a
    ** wobbling remainder, so a kick must be a fair part of the whole sound. */
    find_onset(&a->low, bass, 1.0f, a->age > WARM_UP, dt);
    find_onset(&a->kick, kick_strength(waveform, 1 + stereo, rate),
               larger(1.0f, LEAST_KICK * a->usual), a->age > WARM_UP, dt);
    a->beat = a->low.found;
}
