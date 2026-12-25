#include "source.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define WINDOW 1152 /* gives 576 bins up to half the sample rate */
#define MP3_AHEAD 209 /* first spectrum sample, counted from the waveform block */
#define MP3_GAIN 4.7

const char *const SIGNAL_NAMES[SIG_COUNT + 1] = {
    "sine", "quiet", "noise", "silence", "kick", "mix", "bassline", "wav"
};
const char *const SCALE_NAMES[SCALE_COUNT] = { "mp3", "linear", "sqrt", "log" };

void source_init(Source *s, int signal)
{
    memset(s, 0, sizeof *s);
    s->signal = signal;
    s->channels = 2;
    s->rate = 44100;
    s->bpm = 120;
    s->gain = 1;
}

void source_close(Source *s)
{
    free(s->file);
    free(s->rendered[0]);
    free(s->rendered[1]);
    s->rendered[0] = s->rendered[1] = NULL;
    s->rendered_length = 0;
    s->file = NULL;
    s->pcm = NULL;
}

/* ---- WAV input ---- */

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

const char *source_open_wav(Source *s, const char *path)
{
    FILE *f = fopen(path, "rb");
    long size = 0;
    unsigned n, pos = 12, data = 0, data_len = 0;
    unsigned char *p;

    if (!f)
        return "cannot open the file";
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 12 || size > 1 << 30
        || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return "the file is empty, too short or over 1 GB";
    }
    n = (unsigned)size;
    p = s->file = malloc(n);
    if (!p || fread(p, 1, n, f) != n) {
        fclose(f);
        return "cannot read the file";
    }
    fclose(f);
    if (memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4))
        return "not a WAV file";

    while (!data && n - pos >= 8) {
        const unsigned char *chunk = p + pos;
        unsigned len = le32(chunk + 4);
        pos += 8;
        if (!memcmp(chunk, "data", 4)) {
            /* Streaming tools leave a wrong length here, so trust the file size. */
            data = pos;
            data_len = min(len, n - pos);
            break;
        }
        if (len > n - pos)
            return "damaged: a chunk is longer than the file";
        if (!memcmp(chunk, "fmt ", 4)) {
            unsigned tag = len >= 16 ? le16(p + pos) : 0;
            if (tag == 0xFFFE && len >= 40)
                tag = le16(p + pos + 24); /* extensible: the real format */
            if (tag != 1 || le16(p + pos + 14) != 16)
                return "only 16-bit PCM is supported";
            s->channels = le16(p + pos + 2);
            s->rate = (int)le32(p + pos + 4);
            if (s->channels < 1 || s->channels > 2)
                return "only mono and stereo are supported";
            if (s->rate < 8000 || s->rate > 192000)
                return "unsupported sample rate";
        }
        pos += min(len + (len & 1), n - pos); /* chunks are padded to even size */
    }
    if (!s->channels || !data)
        return "damaged: no format or no audio data";
    s->pcm = (const short *)(p + data); /* x86 allows unaligned reads */
    s->length = data_len / (s->channels * 2);
    s->signal = SIG_WAV;
    return s->length ? NULL : "the file holds no audio";
}

/* ---- samples ---- */

/* White noise, -1..1. A function of the position, because blocks overlap. */
static double noise(__int64 n, int ch)
{
    unsigned x = (unsigned)n * 2654435761u + (unsigned)ch * 40503u + 12345u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    x *= 3266489917u;
    x ^= x >> 16;
    return x / 2147483647.5 - 1;
}

static double thump(double since)
{
    return since < 0 ? 0 : 0.94 * exp(-since * 12) * sin(2 * PI * 60 * since);
}

/* Which kicks are missing and where phantoms are follows from the beat's number. */
static double kick(const Source *s, double t)
{
    double bpm = s->bpm, beat, k, v = 0;

    if (s->change_at > 0 && t >= s->change_at) {
        if (s->bpm_after <= 0)
            return 0;
        t -= s->change_at;
        bpm = s->bpm_after;
    }
    beat = 60 / bpm;
    k = floor(t / beat);
    if ((noise((__int64)k, 7) + 1) / 2 >= s->skipped)
        v = thump(t - k * beat);
    if (s->extra > 0 && (noise((__int64)k, 8) + 1) / 2 < s->extra)
        v += thump(t - (k + 0.55 + 0.35 * noise((__int64)k, 9)) * beat);
    return v;
}

/* One sample, -1..1. */
static double sample_at(const Source *s, int ch, __int64 n)
{
    double t = (double)n / s->rate;

    if (n < 0)
        return 0;
    if (n < s->rendered_length)
        return s->rendered[ch][n];
    switch (s->signal) {
    case SIG_SINE:
        return 0.78 * sin(2 * PI * (ch ? 220 : 440) * t);
    case SIG_QUIET:
        return 0.125 * sin(2 * PI * 440 * t);
    case SIG_NOISE:
        return 0.99 * noise(n, ch);
    case SIG_KICK:
        return s->gain * kick(s, t);
    case SIG_MIX: { /* kick, hi-hats on every eighth note, steady noise */
        double since = fmod(t, 30 / s->bpm);
        double hat = exp(-since * 40) * (noise(n, 2) - noise(n - 1, 2)) * 0.5;
        return s->gain * (0.6 * kick(s, t) + 0.25 * hat + 0.1 * noise(n, ch));
    }
    case SIG_BASSLINE: { /* a soft kick without a click, under a louder bass line */
        double beat = 60 / s->bpm, since = fmod(t, beat), note = floor(t / (beat * 0.75));
        double into = t - note * beat * 0.75, hz = 140 + 40 * noise((__int64)note, 10);
        double soft = (1 - exp(-since * 100)) * exp(-since * 12) * sin(2 * PI * 50 * since);
        double loud = (1 - exp(-into * 100)) * (1 - exp((into - beat * 0.75) * 100))
                    * (0.6 + 0.4 * noise((__int64)note, 11));
        return s->gain * (0.15 * soft + 0.25 * loud * sin(2 * PI * hz * into));
    }
    case SIG_WAV:
        return n < s->length ? s->pcm[n * s->channels + ch] / 32768.0 : 0;
    }
    return 0;
}

int source_render(Source *s, double seconds)
{
    int n = (int)(seconds * s->rate), ch, i;
    float *p[2];

    p[0] = malloc(n * sizeof *p[0]);
    p[1] = malloc(n * sizeof *p[1]);
    if (!p[0] || !p[1]) {
        free(p[0]);
        free(p[1]);
        return 0;
    }
    for (ch = 0; ch < 2; ch++)
        for (i = 0; i < n; i++)
            p[ch][i] = (float)sample_at(s, ch, i);
    s->rendered[0] = p[0];
    s->rendered[1] = p[1];
    s->rendered_length = n;
    return 1;
}

/* ---- spectrum ---- */

typedef struct { double re, im; } Complex;

/* e^(-2 pi i k / WINDOW) */
static Complex twiddle(int k)
{
    static Complex table[WINDOW];
    int i;
    if (table[0].re == 0)
        for (i = 0; i < WINDOW; i++) {
            table[i].re = cos(2 * PI * i / WINDOW);
            table[i].im = -sin(2 * PI * i / WINDOW);
        }
    return table[k % WINDOW];
}

static Complex mul(Complex a, Complex b)
{
    Complex c = { a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re };
    return c;
}

/* Transforms n values, where n divides WINDOW = 2^7 * 3^2. */
static void fft(const Complex *in, int stride, Complex *out, int n)
{
    int r = n % 2 ? 3 : 2, m = n / r, step = WINDOW / n, i, j, k;

    if (n == 1) {
        out[0] = in[0];
        return;
    }
    for (j = 0; j < r; j++)
        fft(in + j * stride, stride * r, out + j * m, m);
    for (k = 0; k < m; k++) {
        Complex part[3], sum;
        for (j = 0; j < r; j++)
            part[j] = mul(out[j * m + k], twiddle(j * k * step));
        for (i = 0; i < r; i++) {
            sum = part[0];
            for (j = 1; j < r; j++) {
                Complex x = mul(part[j], twiddle(i * j * (WINDOW / r)));
                sum.re += x.re;
                sum.im += x.im;
            }
            out[i * m + k] = sum;
        }
    }
}

/* A full-scale tone gives 255 with all of these. */
static unsigned char scale_amplitude(int scale, double a)
{
    double v = a;
    if (scale == SCALE_SQRT)
        v = sqrt(a);
    else if (scale == SCALE_LOG)
        v = a > 0.001 ? 1 + log10(a) / 3 : 0; /* 60 dB range */
    return (unsigned char)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255);
}

void source_fill(const Source *s, double t,
                 unsigned char wave[2][SRC_BLOCK], int wave_channels,
                 unsigned char spectrum[2][SRC_BLOCK], int spectrum_channels)
{
    static Complex in[WINDOW], out[WINDOW];
    int mp3 = s->scale == SCALE_MP3, stereo = s->channels > 1, ch, i;
    __int64 now = (__int64)(t * s->rate);
    __int64 wave_at = mp3 ? now / SRC_BLOCK * SRC_BLOCK : now - SRC_BLOCK;
    __int64 spectrum_at = mp3 ? wave_at + MP3_AHEAD : now - WINDOW;

    for (ch = 0; ch < s->channels && ch < wave_channels; ch++)
        for (i = 0; i < SRC_BLOCK; i++) {
            int v = (int)floor(sample_at(s, ch, wave_at + i) * 128);
            wave[ch][i] = (unsigned char)(v > 127 ? 127 : v);
        }
    if (spectrum_channels < 1)
        return;

    /* Left is the real part and right the imaginary part, so one transform does
    ** both. Turning the input by half a bin puts the bin centers at i + 0.5. */
    for (i = 0; i < WINDOW; i++) {
        double window = mp3 ? sin(PI * (i + 0.5) / WINDOW)
                            : 0.5 - 0.5 * cos(2 * PI * (i + 0.5) / WINDOW);
        double a = PI * i / WINDOW;
        Complex x = { sample_at(s, 0, spectrum_at + i) * window, 0 };
        Complex turn = { cos(a), -sin(a) };
        if (stereo)
            x.im = sample_at(s, 1, spectrum_at + i) * window;
        in[i] = mul(x, turn);
    }
    fft(in, 1, out, WINDOW);
    for (i = 0; i < SRC_BLOCK; i++) {
        Complex p = out[i], q = out[WINDOW - 1 - i];
        Complex y[2] = { { (p.re + q.re) / 2, (p.im - q.im) / 2 },
                         { (p.im + q.im) / 2, (q.re - p.re) / 2 } };
        for (ch = 0; ch <= stereo && ch < spectrum_channels; ch++) {
            if (mp3) { /* the MDCT is one phase of the transform */
                double a = PI / SRC_BLOCK * (SRC_BLOCK / 2 + 0.5) * (i + 0.5);
                double v = fabs(y[ch].re * cos(a) + y[ch].im * sin(a)) * MP3_GAIN;
                spectrum[ch][i] = (unsigned char)(v > 255 ? 255 : v);
            } else {
                double v = sqrt(y[ch].re * y[ch].re + y[ch].im * y[ch].im);
                spectrum[ch][i] = scale_amplitude(s->scale, v * 4 / WINDOW);
            }
        }
    }
}
