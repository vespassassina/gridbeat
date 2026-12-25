/* The line-up: seventeen instruments of our own, eight kinds and four knobs each. Every kind sounds and has
 * something a small speaker can play, every kind differs from the first, and every knob is heard. Every take
 * is a process of its own, so two takes with the same input give the same samples. */
#define _DARWIN_C_SOURCE 1
#define _DEFAULT_SOURCE 1
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "../core/internal.h"
#include "../core/h1.h"

#define SR 44100
#define MAXN (SR * 3)
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct Take { int n; float x[MAXN]; } Take;
static Take *T;
static Take base;
static uint32_t ms;
static void go(int msec)
{
    static int32_t out[512];
    int b = msec * 441 / 2560 + 1, i, j;
    for (i = 0; i < b; i++) {
        h1_render(out, 256);
        for (j = 0; j < 256 && T->n < MAXN; j++)
            T->x[T->n++] = ((float)out[2 * j] + (float)out[2 * j + 1]) * (0.5f / 8388608.0f);
        if (i % 3 == 0)
            h1_frame(ms += 17);
    }
}
#define TAKE(body) do { pid_t p; int stt = 0; fflush(stdout); T->n = 0; if ((p = fork()) == 0) { body; _exit(0); } \
    waitpid(p, &stt, 0); CHECK(WIFEXITED(stt) && WEXITSTATUS(stt) == 0, "a take crashed"); } while (0)

/* a phrase every instrument can answer: a chord of three, held, then let go. knob < 0: as it comes */
static void phrase(int inst, int kind, int knob, int at)
{
    h1_init(SR);
    h1_control_set(H1_ENC_PRESET, inst);
    h1_control_set(H1_ENC_ALGO, kind);
    go(100);
    if (ui_drum_piece() >= 0) {                  /* a drum machine: EDIT turns the knobs over to the kit */
        h1_button(H1_BTN_EDIT, 1);
        h1_button(H1_BTN_EDIT, 0);
    }
    if (knob >= 0)
        h1_control_set(H1_ENC_K1 + knob, at);
    go(200);
    T->n = 0;
    h1_key(7, 1); go(150);
    h1_key(9, 1); go(150);
    h1_key(13, 1); go(600);
    h1_key(7, 0); h1_key(9, 0); h1_key(13, 0); go(600);
}
static double rms(const Take *t, double hz)     /* above hz: two one-pole pairs, 12 dB an octave */
{
    double c = 1.0 - exp(-2.0 * M_PI * hz / SR), l1 = 0, l2 = 0, e = 0;
    int i;
    for (i = 0; i < t->n; i++) {
        double x = t->x[i], h;
        l1 += c * (x - l1); h = x - l1;
        l2 += c * (h - l2); h -= l2;
        e += hz > 0 ? h * h : x * x;
    }
    return sqrt(e / (t->n ? t->n : 1));
}
static double differ(const Take *a, const Take *b)     /* how far apart, against the louder of the two */
{
    double e = 0, s = 1e-12, ea = 0;
    int i, n = a->n < b->n ? a->n : b->n;
    for (i = 0; i < n; i++) {
        double d = (double)a->x[i] - b->x[i];
        e += d * d;
        ea += (double)a->x[i] * a->x[i];
        s += (double)b->x[i] * b->x[i];
    }
    return sqrt(e / (ea > s ? ea : s));
}

int main(void)
{
    static const struct { const char *name, *knob[4]; } UP[17] = {
        { "EIGHT",      { "TUNE",   "DECAY",    "PUNCH",    "DIRT"  } },
        { "NINE",       { "TUNE",   "DECAY",    "SNAP",     "DIRT"  } },
        { "CHIP",       { "TUNE",   "DECAY",    "CRUSH",    "ZAP"   } },
        { "ACID",       { "CUTOFF", "SQUELCH",  "SLIDE",    "DIRT"  } },
        { "RUBBER",     { "BRIGHT", "RUBBER",   "SUB",      "DECAY" } },
        { "GROWL",      { "GROWL",  "BITE",     "WOBBLE",   "SUB"   } },
        { "DRONE",      { "BRIGHT", "MOTION",   "CHORD",    "LEVEL" } },
        { "CANON",      { "ECHOES", "APART",    "DUET",     "DRIFT" } },
        { "BLOOM",      { "BRIGHT", "BLOOM",    "MOTION",   "FADE"  } },
        { "STRING",     { "BRIGHT", "STEEL",    "DAMP",     "BODY"  } },
        { "KALIMBA",    { "BRIGHT", "GLASS",    "DECAY",    "BUZZ"  } },
        { "SYNTH",      { "CUTOFF", "EDGE",     "DETUNE",   "FADE"  } },
        { "FM",         { "BRIGHT", "RATIO",    "FEEDBACK", "FADE"  } },
        { "ENSEMBLE",   { "BRIGHT", "WIDTH",    "SWELL",    "FADE"  } },
        { "CHOIR",      { "VOWEL",  "BREATH",   "WIDTH",    "FADE"  } },
        { "LIGHTCYCLE", { "SPEED",  "GRID",     "TRAIL",    "GLOW"  } },
        { "DISC WARS",  { "TUNE",   "DECAY",    "RICOCHET", "DEREZ" } },
    };
    int i, k, n;
    T = mmap(0, sizeof *T, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);

    CHECK(NINST == 17 && NALGO == 8, "17 instruments of 8 kinds (%d of %d)", NINST, NALGO);
    for (i = 0; i < 17 && i < NINST; i++) {
        CHECK(!strcmp(insts[i]->name, UP[i].name), "place %d is %s, not %s", i + 1, insts[i]->name, UP[i].name);
        for (n = 0; n < 4; n++)
            CHECK(!strcmp(insts[i]->knob[n], UP[i].knob[n]), "%s knob %d is %s, not %s", UP[i].name, n + 1, insts[i]->knob[n], UP[i].knob[n]);
        for (k = 0; k < 8; k++) {
            double all, hi;
            TAKE(phrase(i, k, -1, 0));
            all = rms(T, 0); hi = rms(T, 200);
            CHECK(insts[i]->algo[k] && insts[i]->algo[k][0], "%s kind %d has no name", UP[i].name, k + 1);
            CHECK(all > 0.004, "%s %s: not heard (%.4f)", UP[i].name, insts[i]->algo[k], all);
            CHECK(hi > 0.002, "%s %s: nothing above 200 Hz (%.4f of %.4f)", UP[i].name, insts[i]->algo[k], hi, all);
            if (k == 0)
                base = *T;
            else
                CHECK(differ(T, &base) > 0.1, "%s %s: the same as %s", UP[i].name, insts[i]->algo[k], insts[i]->algo[0]);
        }
        for (n = 0; n < 4; n++) {
            TAKE(phrase(i, 0, n, 0));
            base = *T;
            TAKE(phrase(i, 0, n, 100));
            CHECK(differ(T, &base) > 0.05, "%s %s: not heard", UP[i].name, UP[i].knob[n]);
        }
    }
    printf("%d line-up checks, %d failed\n", checks, fails);
    return fails != 0;
}
