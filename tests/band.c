/* Our own instruments, listened to: every kind of each sounds, has something a small speaker can play
 * (above 200 Hz), a bass is in tune, an overlap slides, a closed hat cuts an open one, and a drone
 * holds and moves. Every take is a process of its own, as in volume.c. */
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

enum { EIGHT = 0, ACID = 3, DRONE = 6 };
#define SR 44100
#define MAXN (SR * 8)
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct Take { int n; float x[MAXN]; } Take;
static Take *T;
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
static void start(int inst, int kind)
{
    h1_init(SR);
    h1_control_set(H1_ENC_PRESET, inst);
    h1_control_set(H1_ENC_ALGO, kind);
    go(300);
    T->n = 0;
}
#define TAKE(body) do { pid_t p; int stt = 0; fflush(stdout); T->n = 0; if ((p = fork()) == 0) { body; _exit(0); } \
    waitpid(p, &stt, 0); CHECK(WIFEXITED(stt) && WEXITSTATUS(stt) == 0, "a take crashed"); } while (0)

static double rms(int from_ms, int len_ms)
{
    int a = from_ms * SR / 1000, n = len_ms * SR / 1000, i;
    double e = 0;
    for (i = a; i < a + n && i < T->n; i++) e += (double)T->x[i] * T->x[i];
    return sqrt(e / n);
}
static double rms_above(double hz, int from_ms, int len_ms)     /* two one-pole pairs: 12 dB an octave */
{
    int a = from_ms * SR / 1000, n = len_ms * SR / 1000, i;
    double c = 1.0 - exp(-2.0 * M_PI * hz / SR), l1 = 0, l2 = 0, e = 0;
    for (i = a; i < a + n && i < T->n; i++) {
        double x = T->x[i], h;
        l1 += c * (x - l1); h = x - l1;
        l2 += c * (h - l2); h -= l2;
        e += h * h;
    }
    return sqrt(e / n);
}
/* cents from f0 to the frequency with the most energy over all of its first six harmonics */
static double search(double f0, int lo, int hi, int step, int from_ms, int len_ms)
{
    int a = from_ms * SR / 1000, n = len_ms * SR / 1000, c, h, i;
    double best = -1, at = 0;
    for (c = lo; c <= hi; c += step) {
        double f = f0 * pow(2, c / 1200.0), p = 0;
        for (h = 1; h <= 6; h++) {
            double w = 2 * M_PI * f * h / SR, re = 0, im = 0;
            for (i = 0; i < n; i++) {
                double win = 0.5 - 0.5 * cos(2 * M_PI * i / n), x = T->x[a + i] * win;
                re += x * cos(w * i); im += x * sin(w * i);
            }
            p += re * re + im * im;
        }
        if (p > best) { best = p; at = c; }
    }
    return at;
}
static double tune(double f0, int from_ms, int len_ms) { return search(f0, -60, 60, 1, from_ms, len_ms); }

/* the drum machines' keys are steps and sound keys now: play a piece by its note */
#define HIT(p) eng_post_note(1, 60 + (p), 127, 0)
#define OFF(p) eng_post_note(0, 60 + (p), 0, 0)

int main(void)
{
    static const char *DR[12] = { "kick", "snare", "tom low", "tom mid", "tom high", "rim", "clap", "shaker", "cowbell", "cymbal", "open hat", "closed hat" };
    int k, d;
    T = mmap(0, sizeof *T, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);

    CHECK(!strcmp(insts[EIGHT]->name, "EIGHT") && !strcmp(insts[ACID]->name, "ACID") && !strcmp(insts[DRONE]->name, "DRONE"),
          "ours stand where this file looks for them");

    /* ---- the drums: twelve on every kit, by note (60 + the piece, as MIDI plays them) ---- */
    for (k = 0; k < 8; k++)
        for (d = 0; d < 12; d++) {
            double all, hi;
            TAKE(start(EIGHT, k); HIT(d); go(120); OFF(d); go(400));
            all = rms(0, 300); hi = rms_above(200, 0, 300);
            CHECK(all > 0.003, "%s %s: not heard (%.4f)", insts[EIGHT]->algo[k], DR[d], all);
            CHECK(hi > 0.0015, "%s %s: nothing above 200 Hz (%.4f of %.4f)", insts[EIGHT]->algo[k], DR[d], hi, all);
        }
    {
        double open, cut;
        TAKE(start(EIGHT, 0); HIT(10); go(60); OFF(10); go(500));
        open = rms(160, 100);
        TAKE(start(EIGHT, 0); HIT(10); go(60); OFF(10); HIT(11); go(20); OFF(11); go(480));
        cut = rms(160, 100);
        CHECK(open > 0.001 && cut < open * 0.35, "a closed hat cuts the open one (%.5f, cut %.5f)", open, cut);
    }

    /* a drum gives its voice back when it has died away, not when the envelope says so (3.9 s): a beat has
     * eight voices to share with everything else */
    TAKE(start(EIGHT, 0); HIT(1); HIT(5); HIT(11); go(1500); if (h1_voices_active()) _exit(1));

    /* ---- the bass: C is 65.4 Hz, two octaves under the key ---- */
    for (k = 0; k < 8; k++) {
        double hi, cents;
        TAKE(start(ACID, k); h1_key(7, 1); go(1500); h1_key(7, 0); go(300));
        hi = rms_above(200, 0, 300);
        CHECK(hi > 0.004, "%s: nothing above 200 Hz (%.4f of %.4f)", insts[ACID]->algo[k], hi, rms(0, 300));
        cents = tune(65.406, 100, 1000);
        CHECK(fabs(cents) <= 5.0, "%s: %.0f cents off", insts[ACID]->algo[k], cents);
    }
    {   /* a key held over into the next slides there; a key let go first does not */
        double tied, apart, there;
        TAKE(start(ACID, 0); h1_control_set(H1_ENC_K3, 100); h1_key(7, 1); go(300); T->n = 0; h1_key(14, 1); h1_key(7, 0); go(1500));
        tied = search(98.0, -800, 200, 20, 0, 60); there = tune(98.0, 900, 400);
        TAKE(start(ACID, 0); h1_control_set(H1_ENC_K3, 100); h1_key(7, 1); go(300); h1_key(7, 0); go(200); T->n = 0; h1_key(14, 1); go(1500));
        apart = search(98.0, -800, 200, 20, 0, 60);
        printf("  slide: tied %.0f cents at first, %.0f after, apart %.0f\n", tied, there, apart);
        CHECK(fabs(there) <= 5.0, "a slide arrives (%.0f cents)", there);
        CHECK(tied < apart - 60.0, "tied notes slide, notes apart do not");
    }

    /* ---- the drone: held seven seconds, still there, never the same ---- */
    for (k = 0; k < 8; k++) {
        double lo = 9, hi = 0;
        int i;
        TAKE(start(DRONE, k); h1_key(7, 1); go(7500));
        for (i = 0; i < 12; i++) {
            double r = rms_above(400, 1500 + i * 500, 400);
            if (r < lo) lo = r;
            if (r > hi) hi = r;
        }
        CHECK(rms(6500, 900) > 0.01, "%s: a drone holds (%.4f)", insts[DRONE]->algo[k], rms(6500, 900));
        CHECK(rms_above(200, 6500, 900) > 0.004, "%s: nothing above 200 Hz", insts[DRONE]->algo[k]);
        CHECK(hi > lo * 1.12, "%s: a drone moves (%.4f to %.4f)", insts[DRONE]->algo[k], lo, hi);
    }

    printf(fails ? "band: %d of %d checks FAILED\n" : "band: %d of %d checks passed\n", fails ? fails : checks, checks);
    return fails != 0;
}
