/* Tests src/audio.c without Winamp, using a simulated clock at an uneven 47 fps.
**
** audio_test [--scale mp3|linear|sqrt|log]
**                                  the test suite; exit code 0 means passed
** audio_test --wav F [--clicks G] [--scale mp3|linear|sqrt|log] [--list]
**                                  beats in a track; G gets a click on each one
** audio_test --replay F [--list]   beats in a recording made with F8 in Winamp */
#include "audio.h"
#include "recording.h"
#include "source.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BEATS 20000

typedef struct {
    double t[MAX_BEATS], frame_before[MAX_BEATS];
    int count;
    float max_level;
} Beats;

static Beats beats;
static int failures;

/* Mostly 47 fps, with jitter and now and then a dropped frame. */
static double next_dt(unsigned *rng)
{
    *rng = *rng * 1103515245u + 12345u;
    if ((*rng >> 16) % 100 == 0)
        return 0.045;
    return 0.0163 + (*rng >> 16) % 1000 * 0.00001;
}

static void run(const Source *src, double seconds, Beats *b)
{
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    unsigned rng = 1;
    double t = 0;
    Audio a;

    audio_reset(&a);
    b->count = 0;
    b->max_level = 0;
    while (t < seconds) {
        double dt = next_dt(&rng);
        t += dt;
        source_fill(src, t, wave, 2, spectrum, 2);
        audio_update(&a, spectrum, wave, src->channels, src->rate, (float)dt);
        if (a.beat && b->count < MAX_BEATS) {
            b->frame_before[b->count] = t - dt;
            b->t[b->count++] = t;
        }
        b->max_level = max(b->max_level, max(max(a.bass, a.mid), max(a.treble, a.energy)));
        if (!(a.bass >= 0 && a.bass <= 1 && a.mid >= 0 && a.mid <= 1
              && a.treble >= 0 && a.treble <= 1 && a.energy >= 0 && a.energy <= 1)) {
            printf("FAIL: a level left 0..1 at %.2f s\n", t);
            failures++;
            return;
        }
    }
}

/* Kicks fall on multiples of the beat length. The first 2 seconds don't count.
** A beat is on time within 50 ms, or in the first frame that comes at least 15 ms
** after the kick: when a frame is dropped there, no detector can be faster. It may
** be up to 15 ms early, because Winamp delivers MP3 data in blocks of 12-13 ms that
** start before and end after the moment being played. */
static void test_kick(int signal, double bpm, double gain, int scale, double tolerance)
{
    Source src;
    double beat = 60 / bpm, late = 0, worst = 0, seconds = 60;
    int i, k, first = (int)ceil(2 / beat), last = (int)((seconds - 0.1) / beat);
    int hits = 0, false_beats = 0, missed, expected = last - first + 1, ok;
    static char seen[1000];

    source_init(&src, signal);
    src.bpm = bpm;
    src.gain = gain;
    src.scale = scale;
    source_render(&src, seconds + 0.1);
    run(&src, seconds, &beats);
    source_close(&src);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < beats.count; i++) {
        double delay;
        k = (int)(beats.t[i] / beat + 0.5);
        delay = beats.t[i] - k * beat;
        if (k < first || k > last)
            continue;
        if (delay >= -0.015 && !seen[k]
            && (delay <= 0.050 || beats.frame_before[i] < k * beat + 0.015)) {
            seen[k] = 1;
            hits++;
            late += delay;
            worst = max(worst, delay);
        } else {
            printf("     kick at %.3f s: beat at %.3f s, %.0f ms later\n",
                   k * beat, beats.t[i], delay * 1000);
            false_beats++;
        }
    }
    missed = expected - hits;
    ok = missed <= expected * tolerance && false_beats <= expected * tolerance;
    printf("%s %-5s %3.0f BPM, volume %.2f, %-6s: %3d beats, %d missed, %d false, "
           "delay %.0f ms (max %.0f)\n", ok ? "ok  " : "FAIL",
           SIGNAL_NAMES[signal], bpm, gain, SCALE_NAMES[scale], expected, missed,
           false_beats, hits ? late / hits * 1000 : 0, worst * 1000);
    failures += !ok;
}

static void test_no_beats(int signal, int scale)
{
    Source src;
    int ok, i, count = 0;

    source_init(&src, signal);
    src.scale = scale;
    source_render(&src, 60.1);
    run(&src, 60, &beats);
    source_close(&src);
    for (i = 0; i < beats.count; i++)
        count += beats.t[i] >= 2;
    ok = count == 0 && (signal != SIG_SILENCE || beats.max_level == 0);
    printf("%s %-7s %-6s: %d false beats, highest level %.2f\n", ok ? "ok  " : "FAIL",
           SIGNAL_NAMES[signal], SCALE_NAMES[scale], count, beats.max_level);
    failures += !ok;
}

static int suite(int only_scale)
{
    static const double tempos[] = { 80, 100, 120, 140, 170 };
    int scale, i;

    for (scale = 0; scale < SCALE_COUNT; scale++) {
        if (only_scale >= 0 && scale != only_scale)
            continue;
        for (i = 0; i < 5; i++)
            test_kick(SIG_KICK, tempos[i], 1, scale, 0);
        test_kick(SIG_KICK, 120, 0.05, scale, 0.02);
        test_kick(SIG_MIX, 120, 1, scale, 0.02);
        test_kick(SIG_MIX, 120, 0.2, scale, 0.02);
        test_no_beats(SIG_SILENCE, scale);
        test_no_beats(SIG_SINE, scale);
        test_no_beats(SIG_NOISE, scale);
    }
    printf(failures ? "%d check(s) FAILED\n" : "audio_test OK\n", failures);
    return failures != 0;
}

/* ---- tracks and recordings ---- */

static int by_value(const void *a, const void *b)
{
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

static void report(const Beats *b, double seconds, int list)
{
    static double gaps[MAX_BEATS];
    int i, near_median = 0, n = b->count - 1;

    printf("%d beats in %.1f s", b->count, seconds);
    if (n > 0) {
        for (i = 0; i < n; i++)
            gaps[i] = b->t[i + 1] - b->t[i];
        qsort(gaps, n, sizeof *gaps, by_value);
        for (i = 0; i < n; i++)
            near_median += fabs(gaps[i] - gaps[n / 2]) < 0.04;
        printf(", middle gap %.3f s (%.0f BPM), %d%% of gaps within 40 ms of it",
               gaps[n / 2], 60 / gaps[n / 2], near_median * 100 / n);
    }
    printf("\nper 10 s:");
    for (i = 0; i * 10 < seconds; i++) {
        int k, c = 0;
        for (k = 0; k < b->count; k++)
            c += b->t[k] >= i * 10 && b->t[k] < i * 10 + 10;
        printf(" %d", c);
    }
    printf("\n");
    if (list)
        for (i = 0; i < b->count; i++)
            printf("beat %.3f\n", b->t[i]);
}

static void put(unsigned char *p, unsigned v, int bytes)
{
    while (bytes--) {
        *p++ = (unsigned char)v;
        v >>= 8;
    }
}

/* The track at 70% volume, with a short 1.5 kHz click at every detected beat. */
static int write_clicks(const Source *src, const Beats *b, const char *path)
{
    unsigned bytes = (unsigned)src->length * src->channels * 2;
    unsigned char h[44];
    short *out;
    FILE *f;
    int i, k, ch, ok;

    if ((f = fopen(path, "rb")) != NULL) {
        fclose(f);
        fprintf(stderr, "FAIL: %s exists already\n", path);
        return 0;
    }
    out = malloc(bytes);
    if (!out)
        return 0;
    for (i = 0; i < src->length * src->channels; i++)
        out[i] = (short)(src->pcm[i] * 0.7);
    for (k = 0; k < b->count; k++) {
        int start = (int)(b->t[k] * src->rate), len = src->rate / 40;
        for (i = 0; i < len && start + i < src->length; i++) {
            double c = 14000 * exp(-6.0 * i / len) * sin(2 * 3.14159265 * 1500 * i / src->rate);
            for (ch = 0; ch < src->channels; ch++) {
                double v = out[(start + i) * src->channels + ch] + c;
                out[(start + i) * src->channels + ch] =
                    (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
        }
    }
    memcpy(h, "RIFF....WAVEfmt ", 16);
    put(h + 4, 36 + bytes, 4);
    put(h + 16, 16, 4);
    put(h + 20, 1, 2);
    put(h + 22, src->channels, 2);
    put(h + 24, src->rate, 4);
    put(h + 28, src->rate * src->channels * 2, 4);
    put(h + 32, src->channels * 2, 2);
    put(h + 34, 16, 2);
    memcpy(h + 36, "data", 4);
    put(h + 40, bytes, 4);
    f = fopen(path, "wb");
    ok = f && fwrite(h, 1, 44, f) == 44 && fwrite(out, 1, bytes, f) == bytes;
    if (f && fclose(f))
        ok = 0;
    free(out);
    if (!ok)
        fprintf(stderr, "FAIL: could not write %s\n", path);
    return ok;
}

static int replay(const char *path, int list)
{
    RecordingHeader head;
    static RecordingFrame frame;
    FILE *f = fopen(path, "rb");
    double t = 0, sum[3] = {0};
    int frames = 0, same = 0, peak = 0, i;
    Audio a;

    if (!f || fread(&head, sizeof head, 1, f) != 1 || memcmp(head.magic, RECORDING_MAGIC, 8)
        || head.frame_size != sizeof frame) {
        fprintf(stderr, "FAIL: %s is not a recording\n", path);
        if (f)
            fclose(f);
        return 1;
    }
    audio_reset(&a);
    while (fread(&frame, sizeof frame, 1, f) == 1) {
        t += frame.dt;
        frames++;
        audio_update(&a, frame.spectrum, frame.waveform, frame.channels, frame.rate, frame.dt);
        if (a.beat && beats.count < MAX_BEATS)
            beats.t[beats.count++] = t;
        same += a.beat == frame.beat;
        for (i = 0; i < SRC_BLOCK; i++) {
            peak = max(peak, frame.spectrum[0][i]);
            sum[i < 4 ? 0 : i < 65 ? 1 : 2] += frame.spectrum[0][i];
        }
    }
    fclose(f);
    if (!frames) {
        fprintf(stderr, "FAIL: the recording is empty\n");
        return 1;
    }
    printf("%d Hz, %d channel(s), %d frames, %.1f fps\n", frame.rate, frame.channels,
           frames, frames / t);
    printf("spectrum, left: highest %d, mean of bins 0-3 %.1f, 4-64 %.1f, 65-575 %.1f\n",
           peak, sum[0] / frames / 4, sum[1] / frames / 61, sum[2] / frames / 511);
    printf("same beat flag as in the plugin: %d of %d frames\n", same, frames);
    report(&beats, t, list);
    return 0;
}

int main(int argc, char **argv)
{
    const char *wav = NULL, *clicks = NULL, *recording = NULL, *error;
    int scale = -1, list = 0, i, ok = 1;
    Source src;

    for (i = 1; i < argc; i++) {
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--list")) {
            list = 1;
            continue;
        }
        if (!value)
            break;
        if (!strcmp(argv[i], "--wav"))
            wav = value;
        else if (!strcmp(argv[i], "--clicks"))
            clicks = value;
        else if (!strcmp(argv[i], "--replay"))
            recording = value;
        else if (!strcmp(argv[i], "--scale")) {
            for (scale = 0; scale < SCALE_COUNT && strcmp(value, SCALE_NAMES[scale]); scale++)
                ;
            if (scale == SCALE_COUNT)
                break;
        } else
            break;
        i++;
    }
    if (i < argc || (wav && recording) || (clicks && !wav)) {
        fprintf(stderr, "audio_test [--scale mp3|linear|sqrt|log] [--list]\n"
                        "           [--wav FILE [--clicks OUT] | --replay FILE]\n");
        return 2;
    }
    if (recording)
        return replay(recording, list);
    if (!wav)
        return suite(scale);
    if (scale < 0)
        scale = SCALE_MP3;

    source_init(&src, SIG_WAV);
    src.scale = scale;
    error = source_open_wav(&src, wav);
    if (error) {
        fprintf(stderr, "FAIL: %s: %s\n", wav, error);
        source_close(&src);
        return 1;
    }
    run(&src, (double)src.length / src.rate, &beats);
    printf("%s (%s): ", wav, SCALE_NAMES[scale]);
    report(&beats, (double)src.length / src.rate, list);
    if (clicks)
        ok = write_clicks(&src, &beats, clicks);
    source_close(&src);
    return !ok || failures;
}
