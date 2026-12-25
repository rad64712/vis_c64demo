#include "beatclock.h"
#include <math.h>
#include <string.h>

#define TAU 6.283185307179586
#define WINDOW 10.0        /* seconds of music that count */
#define FADE 5.0           /* older sounds count less */
#define STEP 0.02          /* Hz between the tempos it tries */
#define SLOWEST 1.12       /* Hz: 67 BPM */
#define FASTEST 3.0        /* 180 BPM */
#define TRIED 273          /* rhythms from SLOWEST / 2 to 2 * FASTEST */
#define BEAT_BONUS 2.0f    /* how much a detected bass beat adds to its frame */

/* Measured with audio_test on the test signals and seven tracks. */
#define LOOK 0.25          /* seconds between two searches */
#define LOCK_SCORE 0.4     /* a single tempo repeated exactly scores 1.5 */
#define LOCK_SECONDS 2.0   /* the same tempo must win this long */
#define SWITCH_SECONDS 3.0 /* and this long to replace the current one */
#define MEMORY 4.0         /* the clock must fit this many seconds */
#define BETTER 1.15        /* and be this much better */
#define KEEP_SUPPORT 0.3
#define PATIENCE 3.0       /* seconds without support until it unlocks */
#define OFF_SECONDS 4.0    /* the bass moves the beat after so long */
#define GAIN 0.15          /* part of an error corrected at each look */
#define TEMPO_GAIN 0.05    /* the same for the tempo */
#define LEAD 0.02          /* seconds that detecting a sound takes */
#define STEADY 0.75        /* the kick leads from this regularity on, 1 is perfect, */
#define UNSTEADY 0.5       /* until it falls below this one */
#define NOTHING 2.5        /* seconds of music without a beat, then the clock makes some up */
#define SHORTEST 0.25      /* seconds between two beats that are only detected */
#define STALLED 1.6        /* seconds without a beat, then another detector may lead */
#define KICK_GAP 0.2       /* seconds, or it is still the same kick */
#define FEWEST_KICKS 8     /* in the window, at least */
#define MOST_LEFT_OUT 0.4  /* part of the beats without a kick */
#define FOUND 0.4          /* part of the kicks that the beat detector finds by itself, at */
#define FOUND_LATER 0.7    /* most, and at most once the kick leads */
#define SLOWER 0.2         /* penalty if every second beat is enough */

typedef struct {
    double period, phase, score; /* a beat falls on phase + n * period */
    int off;                     /* the bass falls between those beats */
    int clearly;                 /* better than the clock's current tempo */
} Fit;

typedef struct { double x, y; } Vec;

/* How well the sounds of the last seconds fit rhythms from one frequency upwards: the
** weighted mean of their directions on a circle that turns once per beat. Length 1
** means that everything falls on the same spot. Returns the total weight. */
static double directions(const BeatClock *c, const float *strength, double from,
                         double step, Vec *out, int n)
{
    int i = c->frames > BEATCLOCK_FRAMES ? c->frames - BEATCLOCK_FRAMES : 0, k;
    double total = 0;

    memset(out, 0, n * sizeof *out);
    for (; i < c->frames; i++) {
        double t = c->time[i % BEATCLOCK_FRAMES] - c->now, w, x, y, dx, dy;
        w = strength[i % BEATCLOCK_FRAMES];
        if (t < -WINDOW || w <= 0)
            continue;
        w *= exp(t / FADE);
        total += w;
        x = w * cos(TAU * from * t);
        y = w * sin(TAU * from * t);
        dx = cos(TAU * step * t);
        dy = sin(TAU * step * t);
        for (k = 0; k < n; k++) {
            double next = x * dx - y * dy;
            out[k].x += x;
            out[k].y += y;
            y = y * dx + x * dy;
            x = next;
        }
    }
    if (total > 0)
        for (k = 0; k < n; k++) {
            out[k].x /= total;
            out[k].y /= total;
        }
    return total;
}

static double length(Vec v)
{
    return sqrt(v.x * v.x + v.y * v.y);
}

/* Tempos around 115 BPM win over half and double of them. */
static double preference(double hz)
{
    double octaves = log(hz / 1.92) / log(2.0);
    return exp(-0.25 * octaves * octaves);
}

/* Distance from t to the nearest beat, negative if the beat comes later. */
static double off_beat(double t, double period, double phase)
{
    double d = (t - phase) / period;
    return (d - floor(d + 0.5)) * period;
}

#define HALF 28 /* SLOWEST / 2 / STEP: the first rhythm is half of SLOWEST */

/* How good the tempo SLOWEST + k * STEP is. */
static double rate(const Vec *v, int k)
{
    /* If half as many beats explain the music too, there are only half as many. */
    double s = length(v[HALF + k]) + 0.5 * length(v[3 * HALF + 2 * k])
             - SLOWER * length(v[k / 2]);
    return s * preference(SLOWEST + k * STEP);
}

/* Is there a kick drum that beats steadily, but hidden under a louder bass line? Then nothing
** tells the beat better. Kicks that the beat detector finds need no such help, and in most
** music the deepest bass is a mixture of kicks and notes. */
static int kick_leads(const BeatClock *c)
{
    static Vec v[TRIED];
    int i = c->frames > BEATCLOCK_FRAMES ? c->frames - BEATCLOCK_FRAMES : 0;
    int k, kicks = 0, beats = 0, last_rhythm = (int)((FASTEST - SLOWEST) / STEP + 0.5);
    double last = -1, first = 0, most = 0, hz = 0;

    for (; i < c->frames; i++) {
        double t = c->time[i % BEATCLOCK_FRAMES];
        if (t < c->now - WINDOW)
            continue;
        beats += c->bass[i % BEATCLOCK_FRAMES] > 1;
        if (c->kick[i % BEATCLOCK_FRAMES] <= 0)
            continue;
        if (!kicks)
            first = t;
        kicks += !kicks || t - last > KICK_GAP;
        last = t;
    }
    if (kicks < FEWEST_KICKS || beats > (c->on_kick ? FOUND_LATER : FOUND) * kicks)
        return 0;
    directions(c, c->kick, SLOWEST / 2, STEP, v, TRIED);
    for (k = 0; k <= last_rhythm; k++)
        if (length(v[HALF + k]) > most) {
            most = length(v[HALF + k]);
            hz = SLOWEST + k * STEP;
        }
    return most > (c->on_kick ? UNSTEADY : STEADY)
        && kicks > (1 - MOST_LEFT_OUT) * (c->now - first) * hz;
}

static Fit search(const BeatClock *c)
{
    const float *strength = c->on_kick ? c->kick : c->rise;
    static Vec v[TRIED];
    Vec fine[9], all = {0}, bass;
    Fit best = {0};
    double value, best_value = 0, hz = 0, current = 0;
    int k, last = (int)((FASTEST - SLOWEST) / STEP + 0.5);

    if (directions(c, strength, SLOWEST / 2, STEP, v, TRIED) <= 1)
        return best;
    for (k = 0; k <= last; k++) {
        double f = SLOWEST + k * STEP;
        value = rate(v, k);
        if (value > best_value) {
            best_value = value;
            best.score = value / preference(f);
            hz = f;
        }
        if (c->locked && fabs(f - 1 / c->period) < 1.5 * STEP && value > current)
            current = value;
    }
    best.clearly = best_value > BETTER * current;
    if (hz == 0)
        return best;
    /* Between two steps the phase would be off, so look closer. */
    directions(c, strength, hz - STEP, STEP / 4, fine, 9);
    for (k = 0, best_value = 0; k < 9; k++)
        if (length(fine[k]) > best_value) {
            best_value = length(fine[k]);
            best.period = 1 / (hz - STEP + k * STEP / 4);
            all = fine[k];
        }
    /* Attacks at all frequencies tell the exact moment. The bass may lag behind, but
    ** it knows the beat from the point halfway between two beats. */
    best.phase = c->now + atan2(all.y, all.x) / TAU * best.period;
    if (c->on_kick)
        return best;
    directions(c, c->bass, 1 / best.period, 0, &bass, 1);
    best.off = all.x * bass.x + all.y * bass.y < 0;
    return best;
}

/* How much the last seconds support the clock's beats, up to 1.5. It also falls when
** hardly anything happens any more. */
static double support(const BeatClock *c)
{
    int i = c->frames > BEATCLOCK_FRAMES ? c->frames - BEATCLOCK_FRAMES : 0;
    const float *strength = c->on_kick ? c->kick : c->rise;
    double sum = 0, total = 0, least = 0.4 * (c->on_kick ? c->usual_kick : c->usual) * MEMORY;

    for (; i < c->frames; i++) {
        double t = c->time[i % BEATCLOCK_FRAMES], w = strength[i % BEATCLOCK_FRAMES], a;
        if (t < c->now - MEMORY)
            continue;
        a = TAU * (t - c->next) / c->period;
        sum += w * (cos(a) + 0.5 * cos(2 * a));
        total += w;
    }
    return sum / (total > least ? total : least + 1e-6);
}

static void lock(BeatClock *c, double period, double phase)
{
    if (!c->locked)
        c->count = 0;
    c->locked = 1;
    c->period = (float)period;
    c->next = phase + ceil((c->now - phase) / period) * period;
    /* Not right after a beat that was just shown. */
    if (c->next - c->last < 0.6 * period)
        c->next += period;
    c->candidate_period = 0;
    c->off_votes = 0;
    c->good_until = c->now + PATIENCE;
}

static void unlock(BeatClock *c)
{
    c->locked = 0;
    c->period = 0;
    c->count = 0;
    c->candidate_period = 0;
}

/* Takes a new tempo only if it stays the best one for a while. */
static void consider(BeatClock *c, const Fit *f, double seconds)
{
    double p = f->period, phase = f->off ? f->phase + p / 2 : f->phase;

    if (!c->candidate_period || fabs(p - c->candidate_period) > 0.03 * p
        || fabs(off_beat(phase, p, c->candidate_phase)) > 0.15 * p)
        c->candidate_since = c->now;
    c->candidate_period = p;
    c->candidate_phase = phase;
    if (c->now - c->candidate_since >= seconds)
        lock(c, p, phase);
}

/* Follows small changes, a little at each look. */
static void follow(BeatClock *c, const Fit *f)
{
    double half = c->period / 2, error = off_beat(f->phase, half, c->next), between;
    double trust = (f->score - 0.25) / 0.4; /* weak evidence: coast */

    trust = trust < 0 ? 0 : trust > 1 ? 1 : trust;
    c->next += trust * GAIN * error;
    c->period += (float)(trust * TEMPO_GAIN * (f->period - c->period));
    /* Is the bass closer to the clock's beats, or to the middle between them? */
    between = fabs(off_beat(f->off ? f->phase + half : f->phase, c->period, c->next));
    c->off_votes += (float)(between > half / 2 ? LOOK : -LOOK);
    if (c->off_votes < 0)
        c->off_votes = 0;
    if (c->off_votes > OFF_SECONDS) {
        c->next += half;
        c->off_votes = 0;
    }
}

static void think(BeatClock *c)
{
    Fit f;

    c->on_kick = kick_leads(c);
    f = search(c);

    if (!c->locked) {
        if (f.score >= LOCK_SCORE)
            consider(c, &f, LOCK_SECONDS);
        else
            c->candidate_period = 0;
        return;
    }
    if (support(c) >= KEEP_SUPPORT)
        c->good_until = c->now + PATIENCE;
    if (f.period && fabs(f.period - c->period) < 0.03 * c->period) {
        c->candidate_period = 0;
        follow(c, &f);
    } else if (f.score >= LOCK_SCORE && f.clearly) {
        consider(c, &f, SWITCH_SECONDS);
    } else {
        c->candidate_period = 0;
    }
    if (c->now > c->good_until)
        unlock(c);
}

/* If what leads finds nothing for a while, another one that does takes over. The bass gets the
** lead back as soon as it finds beats again. */
static void choose_leader(BeatClock *c, const int found[BY_COUNT])
{
    int i;

    for (i = 0; i < BY_COUNT; i++)
        if (found[i]) {
            c->found[i][1] = c->found[i][0];
            c->found[i][0] = c->now;
        }
    if (c->now - c->found[c->by][0] > STALLED)
        for (i = 0; i < BY_COUNT; i++)
            if (c->now - c->found[i][1] < STALLED) { /* two: not just by chance */
                c->by = i;
                break;
            }
    if (c->found[BY_BASS][1] > 0 && c->now - c->found[BY_BASS][1] < STALLED)
        c->by = BY_BASS;
}

void beatclock_reset(BeatClock *c)
{
    memset(c, 0, sizeof *c);
}

void beatclock_update(BeatClock *c, const Audio *a, float dt)
{
    int i = c->frames % BEATCLOCK_FRAMES, kick, found[BY_COUNT];

    c->now += dt;
    c->time[i] = c->now + a->ahead;
    c->rise[i] = a->rise + (a->beat ? BEAT_BONUS : 0);
    c->bass[i] = a->low.peak > 1 ? a->low.now / a->low.peak + a->beat : 0;
    c->kick[i] = a->kick.now > 0.5f * a->kick.threshold && a->kick.peak > 1
               ? a->kick.now / a->kick.peak : 0;
    kick = c->kick[i] > 0 && c->now - c->last_kick > KICK_GAP;
    if (c->kick[i] > 0)
        c->last_kick = c->now;
    c->usual += (c->rise[i] / dt - c->usual) * (1 - expf(-dt / 10));
    c->usual_kick += (c->kick[i] / dt - c->usual_kick) * (1 - expf(-dt / 10));
    c->frames++;
    if (c->now >= c->next_look) {
        c->next_look = c->now + LOOK;
        think(c);
    }

    found[BY_BASS] = a->beat;
    found[BY_KICK] = c->on_kick ? kick : a->kick.found;
    found[BY_TREBLE] = a->hit > 0;
    choose_leader(c, found);
    c->heard = found[c->on_kick ? BY_KICK : c->by] && c->now - c->last_heard >= SHORTEST;
    if (c->heard)
        c->last_heard = c->now;
    c->beat = c->heard;
    if (c->locked) {
        c->learned = c->period;
    } else if (!c->heard && a->silence == 0 && c->now - c->last_heard > NOTHING
               && c->now - c->last >= (c->learned > 0 ? c->learned : 60 / 100.0)) {
        c->beat = 1; /* made up, so that the picture does not fall asleep */
    }
    if (c->locked) {
        /* The frame that is nearest to the beat shows it. */
        c->beat = c->now + dt / 2 + LEAD >= c->next;
        if (c->beat) {
            c->count++;
            while (c->next <= c->now + dt / 2 + LEAD)
                c->next += c->period;
        }
    }
    if (c->beat)
        c->last = c->now;
}
