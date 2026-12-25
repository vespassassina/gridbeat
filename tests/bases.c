/* The bases: what is in them, listening, keeping, and what they must never touch. */
#define _DARWIN_C_SOURCE 1
#define _DEFAULT_SOURCE 1
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "../core/internal.h"
#include "../core/h1.h"

enum { SYNTH = 11, EIGHT = 0, KALIMBA = 10, ACID = 3 };
#define SR 44100
#define MAXN (SR * 8)
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float x[MAXN], first[MAXN];
static int n;
static uint32_t ms;

static void go(int msec)
{
    static int32_t out[512];
    int b = msec * 441 / 2560 + 1, i, j;
    for (i = 0; i < b; i++) {
        h1_render(out, 256);
        for (j = 0; j < 256 && n < MAXN; j++)
            x[n++] = ((float)out[2 * j] + (float)out[2 * j + 1]) * (0.5f / 8388608.0f);
        if (i % 3 == 0)
            h1_frame(ms += 17);
    }
}
static float rms(void)
{
    double s = 0;
    int i;
    for (i = 0; i < n; i++) s += x[i] * x[i];
    return n ? (float)sqrt(s / n) : 0;
}
static float heard(int msec) { n = 0; go(msec); return rms(); }

static int loop_state(void) { SeqInfo si; eng_seq_info(&si); return si.loop_state; }

/* every test in its own process: the engine is one big global */
#define TEST(name) do { pid_t p; int r = 0; fflush(stdout); \
    if ((p = fork()) == 0) { fails = checks = 0; h1_init(SR); h1_control_set(H1_ENC_PRESET, KALIMBA); go(300); name(); fflush(stdout); _exit(fails ? 1 : 0); } \
    waitpid(p, &r, 0); CHECK(WIFEXITED(r) && WEXITSTATUS(r) == 0, #name); } while (0)

static void tap(int b) { h1_button(b, 1); go(40); h1_button(b, 0); go(40); }
static void hold(void) { h1_button(H1_BTN_PLAY, 1); go(40); }
static void let_go(void) { h1_button(H1_BTN_PLAY, 0); go(40); }
static void turn(int d) { h1_encoder(H1_ENC_PRESET, d); go(40); }
static int toast_is(const char *s) { const char *t = h1_toast_now(); return t && !strcmp(t, s); }

/* a loop of my own: four notes, then REC closes it and it plays */
static void my_loop(void)
{
    int i;
    tap(H1_BTN_REC);
    for (i = 0; i < 4; i++) {
        h1_midi(0x90, 60 + i * 2, 100); go(150);
        h1_midi(0x80, 60 + i * 2, 0); go(100);
    }
    tap(H1_BTN_REC); go(100);
    CHECK(eng_loop_used() > 0, "no loop was made");
}

typedef struct Snap { int loop, state; uint8_t l[65536], s[65536]; } Snap;
static void snap(Snap *a)
{
    const void *p;
    uint32_t z = 0;
    p = h1_loop(&z); a->loop = (int)z; if (z > 0 && z <= 65536) memcpy(a->l, p, (size_t)z);
    z = 0;
    p = h1_state(&z); a->state = (int)z; if (z > 0 && z <= 65536) memcpy(a->s, p, (size_t)z);
}
static Snap A, B;
/* A note's top bit only says it was heard while it was recorded, so it is not sounded twice; any PLAY clears it. */
static void plain(Snap *a) { int i; for (i = 15; i < a->loop; i += 8) a->l[i] &= 0x7F; }
static int same(void)
{
    plain(&A); plain(&B);
    return A.loop == B.loop && A.state == B.state && !memcmp(A.l, B.l, (size_t)A.loop) && !memcmp(A.s, B.s, (size_t)A.state);
}

static void data(void)
{
    static LEv e[BASE_MAX + 64];
    int b, root, i, j;
    CHECK(!strcmp(insts[EIGHT]->name, "EIGHT") && !strcmp(insts[ACID]->name, "ACID"), "the instruments moved");
    for (b = 0; b < NBASE; b++) {
        const Base *q = &bases[b];
        CHECK((int)strlen(q->bass) == q->steps, "%s bass: %d of %d steps", q->name, (int)strlen(q->bass), q->steps);
        for (i = 0; i < BASE_ROWS; i++)
            if (q->drum[i].hits)
                CHECK((int)strlen(q->drum[i].hits) == q->steps, "%s drum row %d: %d of %d steps", q->name, i, (int)strlen(q->drum[i].hits), q->steps);
        CHECK(q->bpm >= 40 && q->bpm <= 240, "%s tempo", q->name);
        for (root = 0; root < 12; root++) {
            int m = base_build(b, root, e), len = base_ticks(b);
            CHECK(m > 0 && m <= BASE_MAX, "%s: %d events", q->name, m);
            for (i = 0; i < m; i++) {
                int iv = (e[i].note - 60 - root + 120) % 12, depth = 0;
                CHECK(!i || e[i].tick >= e[i - 1].tick, "%s: event %d out of order", q->name, i);
                CHECK(e[i].tick < len, "%s: event %d past the end", q->name, i);
                if (e[i].lay == 1) CHECK(e[i].note >= 60 && e[i].note < 72, "%s: drum %d", q->name, e[i].note);
                else CHECK(iv == 0 || iv == 5 || iv == 7, "%s root %d: bass note %d", q->name, root, e[i].note);
                if (e[i].on) {                   /* its end comes before the same note again */
                    for (j = i + 1; j < m; j++)
                        if (e[j].lay == e[i].lay && e[j].note == e[i].note) { depth = !e[j].on; break; }
                    CHECK(depth, "%s root %d: note %d at %d never ends", q->name, root, e[i].note, e[i].tick);
                }
            }
        }
    }
}

static void listening(void)
{
    int b;
    CHECK(heard(300) < 1e-4f, "not quiet to begin with");
    hold();
    for (b = 0; b < NBASE; b++) {
        float r;
        turn(1);
        r = heard(1500);
        CHECK(r > 0.005f, "%s: silent (%f)", bases[b].name, r);
    }
    let_go();
    go(4000);
    CHECK(heard(300) < 1e-3f, "still sounding after PLAY went up (%f)", rms());
    CHECK(!eng_loop_used(), "listening left a loop");
}

static void drop_by(int home)
{
    int dl, ds;
    my_loop();
    h1_control_set(H1_ENC_PRESET, KALIMBA);
    go(200);
    snap(&A); dl = h1_loop_dirty(); ds = h1_state_dirty();
    hold(); turn(1); go(700); turn(1); go(700); turn(-2); go(400);
    if (home) tap(H1_BTN_HOME);
    let_go(); go(100);
    snap(&B);
    CHECK(A.loop > 0 && A.state > 0, "nothing to compare");
    CHECK(same(), "listening changed the loop or the settings (home %d)", home);
    CHECK(h1_loop_dirty() == dl && h1_state_dirty() == ds, "listening asks for a save");
    CHECK(h1_instrument() == KALIMBA, "the instrument moved");
    CHECK(loop_state() == LOOP_PLAY, "the loop did not go on (state %d)", loop_state());
    CHECK(heard(1500) > 0.001f, "the loop is silent");
}
static void drop_play(void) { drop_by(0); }
static void drop_home(void) { drop_by(1); }

/* the loop was stopped: it still is */
static void drop_stopped(void)
{
    my_loop();
    tap(H1_BTN_PLAY); go(100);
    CHECK(loop_state() == LOOP_IDLE, "PLAY did not stop it (%d)", loop_state());
    snap(&A);
    hold(); turn(1); go(500); let_go(); go(200);
    snap(&B);
    CHECK(same(), "changed");
    CHECK(loop_state() == LOOP_IDLE, "it plays (%d)", loop_state());
}

static void keep(void)
{
    static LEv e[BASE_MAX];
    int b = 2, m = base_build(b, 0, e), i;
    hold();
    for (i = 0; i <= b; i++) turn(1);
    go(500);
    tap(H1_BTN_REC);
    CHECK(eng_loop_used() == m, "%d of %d events kept", eng_loop_used(), m);
    CHECK(toast_is("DUB KEPT"), "toast %s", h1_toast_now());
    let_go();
    CHECK(loop_state() == LOOP_PLAY, "not playing after PLAY went up");
    CHECK(heard(1500) > 0.005f, "kept and silent");
    CHECK(st.glo[0] == bases[b].bpm, "tempo %d", st.glo[0]);
    CHECK(h1_loop_dirty() && h1_state_dirty(), "a kept base is not saved");
    CHECK(st.layer[0].part && st.layer[1].part && !st.layer[2].part, "not two layers");
    eng_post(EV_CLEAR_LAY, 1); go(100);          /* like any layer: the drums go, the bass stays */
    CHECK(eng_loop_used() > 0 && eng_loop_used() < m, "clearing one layer left %d", eng_loop_used());
    CHECK(heard(3000) > 0.003f, "the bass went too");
    eng_post(EV_CLEAR_LAY, 2); go(100);
    CHECK(!eng_loop_used(), "%d events left", eng_loop_used());
}

static void replace(void)
{
    int mine, i;
    my_loop();
    mine = eng_loop_used();
    snap(&A);
    hold(); turn(1);
    tap(H1_BTN_REC);
    CHECK(toast_is("TAP REC: REPLACE"), "toast %s", h1_toast_now());
    CHECK(eng_loop_used() == mine, "it did not wait for the answer");
    turn(1);                                     /* another base: asked afresh */
    tap(H1_BTN_REC);
    CHECK(eng_loop_used() == mine, "the question did not start again");
    tap(H1_BTN_REC);
    CHECK(eng_loop_used() != mine, "not replaced");
    CHECK(toast_is("HIP HOP KEPT"), "toast %s", h1_toast_now());
    let_go();
    for (i = 2; i < NLAYER; i++)
        CHECK(!st.layer[i].part, "layer %d is left over", i + 1);
}

/* no base while a take is going on */
static void recording(void)
{
    tap(H1_BTN_REC);
    h1_midi(0x90, 60, 100); go(200);
    hold(); turn(1); go(200);
    CHECK(toast_is("STOP REC FIRST"), "toast %s", h1_toast_now());
    let_go();
    h1_midi(0x80, 60, 0); go(100);
}

/* what is kept is what was heard */
static void as_heard(void)
{
    float a, b;
    h1_button(H1_BTN_PLAY, 1); turn(1); go(3960);
    a = heard(3934);
    tap(H1_BTN_REC); let_go(); go(3800);
    b = heard(3934);
    CHECK(fabsf(20 * log10f(a / b)) < 1.0f, "heard %f, kept %f", a, b);
}

/* and it is there after a restart */
static void restart(void)
{
    int m;
    hold(); turn(1); turn(1); tap(H1_BTN_REC); let_go(); go(300);
    m = eng_loop_used();
    snap(&A);
    h1_init(SR);
    CHECK(!h1_state_load(A.s, A.state), "state refused");
    CHECK(!h1_loop_load(A.l, A.loop), "loop refused");
    go(200);
    CHECK(eng_loop_used() == m && m > 0, "%d of %d back", eng_loop_used(), m);
    CHECK(st.glo[0] == bases[1].bpm, "tempo %d", st.glo[0]);
    CHECK(st.layer[0].part && st.layer[1].part, "the layers are gone");
    if (loop_state() != LOOP_PLAY) tap(H1_BTN_PLAY);
    CHECK(heard(1500) > 0.005f, "silent after the restart");
}

/* the root is KEY's */
static void key(void)
{
    static LEv e[BASE_MAX];
    int i, j = 0;
    st.keys[0] = 5;
    hold(); turn(1); tap(H1_BTN_REC); let_go();
    (void)base_build(0, 5, e);
    for (i = 0; i < BASE_MAX; i++) if (e[i].on && e[i].lay == 2) { j = e[i].note; break; }
    CHECK((j - 65) % 12 == 0, "the first bass note is %d", j);
}

/* A base plus a four-note chord: how many chord voices live through a whole bar. */
static void chord(void)
{
    static const int K[4] = { 60, 64, 67, 71 };
    int b, i, k, low = 9;
    for (b = 0; b < NBASE; b++) {
        int worst = 9, hits = 0, cut = 0, bass = 0;
        static uint32_t was[NVOICE]; static int age[NVOICE], lay[NVOICE], gate[NVOICE];
        h1_init(SR); h1_control_set(H1_ENC_PRESET, SYNTH); go(200);   /* one that holds: a plucked one dies by itself */
        hold(); for (i = 0; i <= b; i++) turn(1);
        tap(H1_BTN_REC); let_go();
        for (i = 0; i < 4; i++) h1_midi(0x90, K[i], 100);
        memset(lay, 0, sizeof lay);
        for (k = 0; k < 1000; k++) {
            int c = 0;
            go(6);
            for (i = 0; i < NVOICE; i++) {
                if (voices[i].stamp != was[i]) {         /* another note has this voice now */
                    hits += voices[i].lay != 0;
                    cut += lay[i] == 1 && age[i] < 10;   /* a drum cut within 60 ms */
                    bass += lay[i] == 2 && gate[i] > 1;  /* a bass note cut while it was held */
                    age[i] = 0;
                }
                was[i] = voices[i].stamp; age[i]++; lay[i] = voices[i].stage ? voices[i].lay : 0;
                gate[i] = voices[i].stage && voices[i].gate ? 2 : 0;
            }
            for (i = 0; i < NVOICE; i++)
                c += voices[i].stage && voices[i].gate && !voices[i].lay;
            if (c < worst) worst = c;
        }
        printf("  %s: at worst %d of 4 chord notes; of %d base notes %d drums and %d bass notes cut short\n", bases[b].name, worst, hits, cut, bass);
        if (worst < low) low = worst;
    }
    CHECK(low == 4, "a base steals the chord: %d left", low);
}

int main(void)
{
    TEST(data);
    TEST(listening);
    TEST(drop_play);
    TEST(drop_home);
    TEST(drop_stopped);
    TEST(keep);
    TEST(replace);
    TEST(recording);
    TEST(as_heard);
    TEST(restart);
    TEST(key);
    TEST(chord);
    printf("bases: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
