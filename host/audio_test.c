/* Tests src/audio.c and src/beatclock.c without Winamp, using a simulated clock at an
** uneven 47 fps.
**
** audio_test [--scale mp3|linear|sqrt|log] [--part 1|2]
**                                  the test suite; exit code 0 means passed. Part 1
**                                  is beat detection, part 2 the beat clock
** audio_test --wav F [--clicks G] [--scale mp3|linear|sqrt|log] [--list]
**                                  beats in a track, compared with its beat grid; G
**                                  gets a click on each beat: high while the beat
**                                  clock is locked, low for a beat just detected
** audio_test --replay F [--list]   beats in a recording made with F8 in Winamp */
#include "audio.h"
#include "beatclock.h"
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

    double hit[MAX_BEATS];       /* treble hits */
    int hits;

    double clock[MAX_BEATS];     /* what the beat clock made of them */
    char locked[MAX_BEATS];
    int clock_count;
    double lock_time, first_lock; /* seconds locked; when it locked first, or -1 */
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

static void clear(Beats *b, BeatClock *c)
{
    beatclock_reset(c);
    b->count = b->clock_count = b->hits = 0;
    b->lock_time = 0;
    b->first_lock = -1;
}

/* One frame: feeds the beat clock and notes what it did. */
static void add(Beats *b, BeatClock *c, const Audio *a, double t, double dt)
{
    beatclock_update(c, a, (float)dt);
    if (a->hit > 0 && b->hits < MAX_BEATS)
        b->hit[b->hits++] = t;
    if (c->heard && b->count < MAX_BEATS) {
        b->frame_before[b->count] = t - dt;
        b->t[b->count++] = t;
    }
    if (c->beat && b->clock_count < MAX_BEATS) {
        b->locked[b->clock_count] = (char)c->locked;
        b->clock[b->clock_count++] = t;
    }
    if (c->locked) {
        b->lock_time += dt;
        if (b->first_lock < 0)
            b->first_lock = t;
    }
}

/* The time of the block that Winamp shows at time t with in_mp4 2.1, as in a recording: always
** the next 1024 samples, until that is 0.1 s ahead of the music. Then it goes back by nine
** blocks. This needs about 50 fps: at 47 the blocks would take as long as the frames. */
static double jumpy_time(const Source *src, double t, int *block)
{
    double length = 1024.0 / src->rate;

    ++*block;
    if (*block * length > t + 0.1)
        *block -= 9;
    return *block * length;
}

static void run(const Source *src, double seconds, int with_spectrum, Beats *b)
{
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    unsigned rng = 1;
    double t = 0;
    int block = 0;
    BeatClock clock;
    Audio a;

    audio_reset(&a);
    clear(b, &clock);
    b->max_level = 0;
    while (t < seconds) {
        double dt = next_dt(&rng) * (src->jumpy ? 0.94 : 1);
        t += dt;
        source_fill(src, src->jumpy ? jumpy_time(src, t, &block) : t, wave, 2, spectrum,
                    with_spectrum ? 2 : 0);
        audio_update(&a, spectrum, wave, src->channels, src->rate, (float)dt);
        add(b, &clock, &a, t, dt);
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
    run(&src, seconds, 1, &beats);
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

/* Every kick needs exactly one beat of the clock within 40 ms, also those that the
** signal leaves out, and there must be no other beats. Phantoms as loud as the kicks
** may pull the clock off by up to 70 ms for a moment. */
static void test_clock(const char *name, int signal, double bpm, double skipped,
                       double extra, double change_at, double bpm_after)
{
    Source src;
    double from, to = 60, start = 0, beat, worst = 0;
    int i, k, wrong = 0, missed = 0, expected = 0, ok;
    static char seen[1000];

    source_init(&src, signal);
    src.bpm = bpm;
    src.skipped = skipped;
    src.extra = extra;
    src.change_at = change_at;
    src.bpm_after = bpm_after;
    source_render(&src, to + 0.1);
    run(&src, to, 0, &beats); /* beats come from the waveform alone */
    source_close(&src);

    if (change_at > 0 && bpm_after <= 0) {
        double last = 0;
        for (i = 0; i < beats.clock_count; i++)
            if (beats.locked[i])
                last = beats.clock[i];
        ok = last > change_at - 1 && last < change_at + 8;
        printf("%s clock, %-27s: stops %.1f s after the last kick\n", ok ? "ok  " : "FAIL",
               name, last - change_at);
        failures += !ok;
        return;
    }
    from = beats.first_lock;
    if (change_at > 0) {
        start = change_at;
        from = change_at + 8;
        bpm = bpm_after;
    }
    beat = 60 / bpm;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < beats.clock_count; i++) {
        double t = beats.clock[i] - start, d;
        if (beats.clock[i] < from - 0.001)
            continue;
        k = (int)(t / beat + 0.5);
        d = fabs(t - k * beat);
        worst = max(worst, d);
        if (d > (extra > 0 ? 0.070 : 0.040) || seen[k] || !beats.locked[i])
            wrong++;
        seen[k] = 1;
    }
    for (k = (int)ceil((from - start + 0.05) / beat); start + k * beat < to - 0.1; k++) {
        expected++;
        missed += !seen[k];
    }
    ok = beats.first_lock >= 0 && beats.first_lock <= 8 && !wrong && !missed && expected;
    printf("%s clock, %-27s: locks at %.1f s; %3d beats, %d missed, %d wrong, "
           "at most %.0f ms off (%d detected)\n", ok ? "ok  " : "FAIL", name,
           beats.first_lock, expected, missed, wrong, worst * 1000, beats.count);
    failures += !ok;
}

static void test_no_beats(int signal, int scale)
{
    Source src;
    int ok, i, count = 0, hits = 0;

    source_init(&src, signal);
    src.scale = scale;
    source_render(&src, 60.1);
    run(&src, 60, 1, &beats);
    source_close(&src);
    for (i = 0; i < beats.count; i++)
        count += beats.t[i] >= 2;
    for (i = 0; i < beats.hits; i++)
        hits += beats.hit[i] >= 2;
    ok = count == 0 && hits == 0 && (signal != SIG_SILENCE || beats.max_level == 0)
      && beats.lock_time == 0;
    printf("%s %-7s %-6s: %d false beats, %d treble hits, clock locked for %.1f s, highest level %.2f\n",
           ok ? "ok  " : "FAIL", SIGNAL_NAMES[signal], SCALE_NAMES[scale], count,
           hits, beats.lock_time, beats.max_level);
    failures += !ok;
}

/* Data as it comes from M4A files: the clock must still learn the tempo and stay near the beat,
** and the screen must never go without beats for long. */
static void test_jumpy(const char *name, int signal, double bpm)
{
    Source src;
    int i, n = 0, off = 0, ok;
    double beat = 60 / bpm, tempo = 0, pause = 0, last = 0;

    source_init(&src, signal);
    src.bpm = bpm;
    src.rate = 48000;
    src.jumpy = 1;
    source_render(&src, 60.2);
    run(&src, 60, 0, &beats);
    source_close(&src);
    for (i = 0; i < beats.clock_count; i++) {
        double t = beats.clock[i];
        pause = max(pause, t - last);
        if (t > 20 && beats.locked[i]) {
            n++;
            off += fabs(t - floor(t / beat + 0.5) * beat) > 0.08;
        }
        last = t;
    }
    if (n > 1)
        tempo = 60 * (n - 1) / (last - 20);
    ok = beats.first_lock >= 0 && beats.first_lock < 20 && n > 0.95 * 40 / beat && off < 0.05 * n
      && pause < 3;
    printf("%s M4A, %-24s: locks at %.1f s; %d beats after 20 s (%.0f BPM), %d off, longest "
           "pause %.1f s\n", ok ? "ok  " : "FAIL", name, beats.first_lock, n, tempo, off, pause);
    failures += !ok;
}

/* While music plays, there is always a beat before long, even if no detector finds one. */
static void test_pauses(void)
{
    Source src;
    int i;
    double pause = 0, last = 0;

    source_init(&src, SIG_SINE);
    source_render(&src, 30.1);
    run(&src, 30, 0, &beats);
    source_close(&src);
    for (i = 0; i < beats.clock_count; i++) {
        pause = max(pause, beats.clock[i] - last);
        last = beats.clock[i];
    }
    pause = max(pause, 30 - last);
    printf("%s a tone without any beat: longest pause %.1f s\n", pause < 3 ? "ok  " : "FAIL",
           pause);
    failures += pause >= 3;
}

/* The hi-hats of SIG_MIX come on every eighth note, half of them hidden under a kick and all
** of them in noise. Some may be missed, but there must be no hits in between. */
static void test_hits(double gain, double most_missed)
{
    Source src;
    int i, found = 0, wrong = 0, expected = 2 * 2 * 58, ok;
    double late = 0;

    source_init(&src, SIG_MIX);
    src.bpm = 120;
    src.gain = gain;
    source_render(&src, 60.1);
    run(&src, 60, 1, &beats);
    source_close(&src);
    for (i = 0; i < beats.hits; i++) {
        double off = beats.hit[i] - floor(beats.hit[i] / 0.25 + 0.2) * 0.25;
        if (beats.hit[i] < 1.95)
            continue;
        if (off > -0.015 && off < 0.05) {
            found++;
            late += off;
        } else {
            wrong++;
        }
    }
    ok = !wrong && found >= expected * (1 - most_missed);
    printf("%s treble hits, volume %.2f: %d of %d hi-hats found, %d wrong, %.0f ms late\n",
           ok ? "ok  " : "FAIL", gain, found, expected, wrong, found ? late / found * 1000 : 0);
    failures += !ok;
}

/* Winamp passes on what the input plugin says about the sound, and some say it wrong. Odd
** values must give the same levels as the right ones. */
/* The frequency bands: a tone belongs in one of them, wherever its phase is and however loud
** it is. Noise is in all of them, silence in none. */
static void test_bands(void)
{
    static const int rates[] = { 44100, 48000, 22050, 96000 };
    static unsigned char wave[2][AUDIO_SAMPLES], spectrum[2][AUDIO_BINS];
    static Audio a;
    int r, k, i, n, volume, wrong = 0, last = -1;
    float wobble = 0, least = 1, most = 0;
    unsigned rng = 1;

    for (r = 0; r < 4; r++) {
        last = -1;
        for (k = 0; k < 43; k++)
            for (volume = 100; volume >= 25; volume -= 75) {
                double hz = 100 * pow(1.12, k), phase = 0;
                float low = 1, high = 0;
                int strongest = 0;
                if (hz > rates[r] * 0.3 || hz > 12000)
                    continue;
                audio_reset(&a);
                for (n = 0; n < 100; n++) {
                    for (i = 0; i < AUDIO_SAMPLES; i++)
                        wave[0][i] = wave[1][i] = (unsigned char)(signed char)
                            floor(volume * sin(phase + 6.283185307 * hz * i / rates[r]) + 0.5);
                    phase = n * 0.7; /* any place in the tone */
                    audio_update(&a, (const unsigned char (*)[AUDIO_BINS])spectrum,
                                 (const unsigned char (*)[AUDIO_SAMPLES])wave, 2, rates[r], 0.02f);
                }
                for (i = 0; i < AUDIO_BANDS; i++)
                    if (a.band_peak[i] > a.band_peak[strongest])
                        strongest = i;
                low = high = a.bands[strongest];
                for (n = 0; n < 50; n++) {
                    phase = n * 0.7;
                    for (i = 0; i < AUDIO_SAMPLES; i++)
                        wave[0][i] = wave[1][i] = (unsigned char)(signed char)
                            floor(volume * sin(phase + 6.283185307 * hz * i / rates[r]) + 0.5);
                    audio_update(&a, (const unsigned char (*)[AUDIO_BINS])spectrum,
                                 (const unsigned char (*)[AUDIO_SAMPLES])wave, 2, rates[r], 0.02f);
                    low = min(low, a.bands[strongest]);
                    high = max(high, a.bands[strongest]);
                }
                if (hz > 200) /* the deepest tones are longer than a block */
                    wobble = max(wobble, high - low);
                /* A higher tone is never in a lower band, and the volume does not matter. */
                if (strongest < last || (volume < 100 && strongest != last) || high < 0.8f)
                    printf("   tone of %.0f Hz at %d Hz, volume %d: band %d (%.2f), before %d (%.2f)\n",
                           hz, rates[r], volume, strongest, a.band_peak[strongest], last,
                           last < 0 ? 0 : a.band_peak[last]);
                wrong += strongest < last || (volume < 100 && strongest != last) || high < 0.8f;
                last = strongest;
            }
        wrong += last < (r == 2 ? 14 : 17);
    }
    audio_reset(&a);
    for (n = 0; n < 200; n++) {
        for (k = 0; k < 2; k++)
            for (i = 0; i < AUDIO_SAMPLES; i++) {
                rng = rng * 1664525u + 1013904223u;
                wave[k][i] = (unsigned char)(signed char)((int)(rng >> 24) - 128);
            }
        audio_update(&a, (const unsigned char (*)[AUDIO_BINS])spectrum,
                     (const unsigned char (*)[AUDIO_SAMPLES])wave, 2, 44100, 0.02f);
        for (i = 0; i < AUDIO_BANDS && n > 100; i++)
            least = min(least, a.bands[i]);
    }
    memset(wave, 0, sizeof wave);
    for (n = 0; n < 200; n++)
        audio_update(&a, (const unsigned char (*)[AUDIO_BINS])spectrum,
                     (const unsigned char (*)[AUDIO_SAMPLES])wave, 2, 44100, 0.02f);
    for (i = 0; i < AUDIO_BANDS; i++)
        most = max(most, a.bands[i]);
    printf("bands: %d tones in a wrong band, a steady tone wobbles by %.2f, noise at least %.2f, "
           "silence at most %.2f\n", wrong, wobble, least, most);
    if (wrong || wobble > 0.1f || least < 0.15f || most > 0.01f) {
        printf("FAIL bands\n");
        failures++;
    }
}

static void test_info(void)
{
    static const struct { int rate, channels, true_rate, true_channels; } said[] = {
        { 2, 48000, 48000, 2 }, { 2, 44100, 44100, 2 }, { 1, 44100, 44100, 1 }, /* in_mp4 */
        { 1, 22050, 22050, 1 }, { 48, 2, 48000, 2 }, { 44, 1, 44000, 1 },
        { 2, 48, 48000, 2 }, { 0, 2, 44100, 2 }, { -1, 2, 44100, 2 }, { 1, 1, 44100, 1 },
        { 1000000, 2, 192000, 2 }, { 2, 1000000, 192000, 2 }
    };
    static unsigned char wave[2][SRC_BLOCK], spectrum[2][SRC_BLOCK];
    Source src;
    int i, frame, bad = 0;

    source_init(&src, SIG_MIX);
    source_render(&src, 5.1);
    for (i = 0; i < (int)(sizeof said / sizeof *said); i++) {
        Audio odd, right;
        audio_reset(&odd);
        audio_reset(&right);
        for (frame = 1; frame <= 250; frame++) {
            source_fill(&src, frame * 0.02, wave, 2, spectrum, 2);
            audio_update(&odd, spectrum, wave, said[i].channels, said[i].rate, 0.02f);
            audio_update(&right, spectrum, wave, said[i].true_channels, said[i].true_rate,
                         0.02f);
            if (memcmp(&odd, &right, sizeof odd))
                break;
        }
        if (frame <= 250) {
            printf("     %d Hz, %d channels: other levels than with %d Hz, %d channels\n",
                   said[i].rate, said[i].channels, said[i].true_rate, said[i].true_channels);
            bad++;
        }
    }
    source_close(&src);
    printf("%s wrong sample rates and channels: %d of %d not understood\n",
           bad ? "FAIL" : "ok  ", bad, i);
    failures += bad;
}

static const double tempos[] = { 80, 100, 120, 140, 170 };

static void clock_suite(void)
{
    int i;

    for (i = 0; i < 5; i++) {
        char name[40];
        snprintf(name, sizeof name, "%.0f BPM", tempos[i]);
        test_clock(name, SIG_KICK, tempos[i], 0, 0, 0, 0);
        snprintf(name, sizeof name, "%.0f BPM, kicks missing", tempos[i]);
        test_clock(name, SIG_KICK, tempos[i], 0.2, 0, 0, 0);
        snprintf(name, sizeof name, "%.0f BPM, missing + phantoms", tempos[i]);
        test_clock(name, SIG_KICK, tempos[i], 0.2, 0.2, 0, 0);
    }
    test_clock("120 BPM, hi-hats and noise", SIG_MIX, 120, 0.2, 0.2, 0, 0);
    /* Below 100 BPM it takes longer until the kick leads, and the start is wrong. */
    test_clock("110 BPM under a bass line", SIG_BASSLINE, 110, 0, 0, 0, 0);
    test_clock("120 BPM under a bass line", SIG_BASSLINE, 120, 0, 0, 0, 0);
    test_clock("177 BPM under a bass line", SIG_BASSLINE, 177, 0, 0, 0, 0);
    test_clock("120 to 132 BPM", SIG_KICK, 120, 0, 0, 30.1, 132);
    test_clock("100 to 140 BPM", SIG_KICK, 100, 0, 0, 30.1, 140);
    test_clock("120 BPM, then silence", SIG_KICK, 120, 0, 0, 30.1, 0);
}

/* part 1: beat detection, part 2: beat clock, 0: both */
static int suite(int only_scale, int part)
{
    int scale, i;

    for (scale = 0; scale < SCALE_COUNT; scale++) {
        if (part == 2 || (only_scale >= 0 && scale != only_scale))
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
    if (part != 2) {
        test_hits(1, 0.15);
        test_hits(0.2, 0.5);
        test_bands();
        test_info();
    }
    if (part != 1) {
        clock_suite();
        test_jumpy("120 BPM", SIG_KICK, 120);
        test_jumpy("100 BPM, hats and noise", SIG_MIX, 100);
        test_jumpy("177 BPM under a bass line", SIG_BASSLINE, 177);
        test_pauses();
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

/* The beat grid of a whole song, for comparison: one tempo for all of it, but a phase
** that may drift slowly, as it does in some music. Unlike the beat clock, this uses
** every sample and knows what comes later. */
#define GRID_STEP 2.0    /* seconds between two entries */
#define GRID_WINDOW 12.0 /* seconds around each entry that decide it */
#define GRID_MAX 1000
typedef struct {
    double period;
    double local_period[GRID_MAX], phase[GRID_MAX];
    int n;
} Grid;

/* Strength of the sound's rhythm at a period, and where its beats fall. */
static double rhythm(const float *onset, int n, double step, double period, double *phase)
{
    double a = 2 * 3.14159265358979 * step / period, x = 0, y = 0;
    double c = 1, s = 0, dc = cos(a), ds = sin(a);
    int i;

    for (i = 0; i < n; i++) {
        double next = c * dc - s * ds;
        x += onset[i] * c;
        y += onset[i] * s;
        s = s * dc + c * ds;
        c = next;
    }
    if (phase)
        *phase = atan2(y, x) / (2 * 3.14159265358979) * period;
    return sqrt(x * x + y * y);
}

static int find_grid(const Source *src, Grid *g)
{
    int hop = src->rate / 200, n = src->length / hop, i, k, band;
    double step = (double)hop / src->rate; /* about 5 ms */
    double low = 0, last = 0, before[3] = {0}, period, best = 0;
    float *onset = calloc(n, sizeof *onset);

    if (!onset)
        return 0;
    for (i = 0; i < n; i++) {
        double e[3] = {0};
        for (k = 0; k < hop; k++) {
            const short *p = src->pcm + ((size_t)i * hop + k) * src->channels;
            double v = (p[0] + p[src->channels - 1]) / 65536.0;
            low += (v - low) * 0.02; /* about 140 Hz */
            e[0] += low * low;
            e[1] += v * v;
            e[2] += (v - last) * (v - last);
            last = v;
        }
        for (band = 0; band < 3; band++) {
            double level = log(1e-5 + e[band] / hop);
            if (i && level > before[band])
                onset[i] += (float)(level - before[band]);
            before[band] += (level - before[band]) * 0.3;
        }
    }
    for (period = 0.333; period < 0.9; period += period * period / (n * step * 5)) {
        double octaves = log(period / 0.52) / log(2.0);
        double v = rhythm(onset, n, step, period, NULL) + 0.5 * rhythm(onset, n, step, period / 2, NULL);
        v *= exp(-0.25 * octaves * octaves);
        if (v > best) {
            best = v;
            g->period = period;
        }
    }
    g->n = min(GRID_MAX, (int)(n * step / GRID_STEP) + 1);
    for (i = 0; i < g->n; i++) {
        double middle = i * GRID_STEP, most = 0, phase;
        int from = max(0, (int)((middle - GRID_WINDOW / 2) / step));
        int to = min(n, (int)((middle + GRID_WINDOW / 2) / step));
        for (k = -10; k <= 10; k++) {
            double p = g->period * (1 + k * 0.001);
            double v = rhythm(onset + from, to - from, step, p, &phase);
            if (v > most) {
                most = v;
                g->local_period[i] = p;
                g->phase[i] = phase + from * step;
            }
        }
    }
    free(onset);
    return 1;
}

/* Seconds from the nearest beat of the grid, negative if t is early. */
static double off_grid(const Grid *g, double t)
{
    int i = min(g->n - 1, (int)(t / GRID_STEP + 0.5));
    double d = (t - g->phase[i]) / g->local_period[i];
    return (d - floor(d + 0.5)) * g->local_period[i];
}

/* Part of the locked beats that fall on the grid, or halfway between. */
static void compare(const Beats *b, const Grid *g)
{
    int i, on = 0, half = 0, n = 0;

    for (i = 0; i < b->clock_count; i++) {
        double d = fabs(off_grid(g, b->clock[i]));
        if (!b->locked[i])
            continue;
        n++;
        on += d < 0.05;
        half += fabs(d - g->period / 2) < 0.05;
    }
    printf("grid: %.2f BPM; of %d locked beats %d%% on it, %d%% halfway\n",
           60 / g->period, n, n ? on * 100 / n : 0, n ? half * 100 / n : 0);
}

static void report_clock(const Beats *b, double seconds)
{
    int i, n = 0;
    static double gaps[MAX_BEATS];

    for (i = 1; i < b->clock_count; i++)
        if (b->locked[i] && b->locked[i - 1])
            gaps[n++] = b->clock[i] - b->clock[i - 1];
    qsort(gaps, n, sizeof *gaps, by_value);
    printf("clock: locked %.0f%% of the time, first at %.1f s", b->lock_time * 100 / seconds,
           b->first_lock);
    if (n)
        printf(", middle gap %.3f s (%.0f BPM), shortest %.3f, longest %.3f", gaps[n / 2],
               60 / gaps[n / 2], gaps[0], gaps[n - 1]);
    printf("\n");
}

static void report(const Beats *b, const Grid *g, double seconds, int list)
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
    report_clock(b, seconds);
    if (list) {
        for (i = 0; i < b->count; i++)
            printf("beat %.3f\n", b->t[i]);
        for (i = 0; i < b->clock_count; i++)
            printf("clock %.3f %.0f %s\n", b->clock[i], g ? off_grid(g, b->clock[i]) * 1000 : 0,
                   b->locked[i] ? "locked" : "");
    }
}

static void put(unsigned char *p, unsigned v, int bytes)
{
    while (bytes--) {
        *p++ = (unsigned char)v;
        v >>= 8;
    }
}

/* The track at 70% volume, with a short click at every beat: 1.5 kHz while the
** clock is locked, 700 Hz for a detected beat without it. */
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
    for (k = 0; k < b->clock_count; k++) {
        int start = (int)(b->clock[k] * src->rate), len = src->rate / 40;
        double hz = b->locked[k] ? 1500 : 700;
        for (i = 0; i < len && start + i < src->length; i++) {
            double c = 14000 * exp(-6.0 * i / len) * sin(2 * 3.14159265 * hz * i / src->rate);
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
    BeatClock clock;
    Audio a;

    if (!f || fread(&head, sizeof head, 1, f) != 1 || memcmp(head.magic, RECORDING_MAGIC, 8)
        || head.frame_size != sizeof frame) {
        fprintf(stderr, "FAIL: %s is not a recording\n", path);
        if (f)
            fclose(f);
        return 1;
    }
    audio_reset(&a);
    clear(&beats, &clock);
    while (fread(&frame, sizeof frame, 1, f) == 1) {
        t += frame.dt;
        frames++;
        audio_update(&a, frame.spectrum, frame.waveform, frame.channels, frame.rate, frame.dt);
        add(&beats, &clock, &a, t, frame.dt);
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
    report(&beats, NULL, t, list);
    return 0;
}

int main(int argc, char **argv)
{
    const char *wav = NULL, *clicks = NULL, *recording = NULL, *error;
    int scale = -1, part = 0, list = 0, i, ok = 1;
    static Grid grid;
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
        else if (!strcmp(argv[i], "--part"))
            part = atoi(value);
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
        fprintf(stderr, "audio_test [--scale mp3|linear|sqrt|log] [--part 1|2] [--list]\n"
                        "           [--wav FILE [--clicks OUT] | --replay FILE]\n");
        return 2;
    }
    if (recording)
        return replay(recording, list);
    if (!wav)
        return suite(scale, part);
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
    run(&src, (double)src.length / src.rate, 0, &beats);
    printf("%s (%s): ", wav, SCALE_NAMES[scale]);
    ok = find_grid(&src, &grid);
    report(&beats, ok ? &grid : NULL, (double)src.length / src.rate, list);
    if (ok)
        compare(&beats, &grid);
    if (ok && clicks)
        ok = write_clicks(&src, &beats, clicks);
    source_close(&src);
    return !ok || failures;
}
