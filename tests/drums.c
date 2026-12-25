/* DRUMS: laid out as a drum machine. The black keys are the sounds, the sixteen white ones the steps of
 * the sound picked; K1 is its level, K2 its tune, K3 its decay. EDIT turns the knobs into the machine's four
 * and back. Run by tests/run_tests.sh. */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "../core/internal.h"
#include "../core/h1.h"

enum { KICK, SNARE, TOML };
#define BD 1                                    /* the sound keys, black */
#define SD 3
static const int SOUND_KEY[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static const int STEP_KEY[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};   /* white */

static uint32_t ms;
static int fails, checks;

#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)

static void go(int msec)
{
    static int32_t out[512];
    int blocks = msec * 441 / 2560 + 1, i;
    for (i = 0; i < blocks; i++) {
        h1_render(out, 256);
        if (i % 3 == 0)
            h1_frame(ms += 17);
    }
}

static void tap(int b) { h1_button(b, 1); go(60); h1_button(b, 0); go(60); }
static void turn(int enc, int d) { h1_encoder(enc, d); go(30); }
static void hold(int b, int msec) { h1_button(b, 1); go(msec); h1_button(b, 0); go(60); }

static int find(const char *name)
{
    int i;
    for (i = 0; i < NINST; i++)
        if (!strcmp(insts[i]->name, name))
            return i;
    printf("FAIL no instrument %s\n", name);
    fails++;
    return 0;
}

static void fresh(int inst)
{
    h1_init(44100);
    go(600);
    h1_control_set(H1_ENC_PRESET, inst);
    go(100);
}

/* one hit of a sound key: how loud, and how often it crosses zero */
static double hit(int key, int *cross)
{
    static int32_t out[512];
    double sum = 0;
    int i, k, n = 0;
    int32_t last = 0;
    h1_key(key, 1);
    for (i = 0; i < 40; i++) {
        h1_render(out, 256);
        for (k = 0; k < 256; k++) {
            int32_t x = out[2 * k];
            sum += x < 0 ? -(double)x : (double)x;
            if (x && last && (x < 0) != (last < 0))
                n++;
            if (x)
                last = x;
        }
    }
    h1_key(key, 0);
    go(1500);
    if (cross)
        *cross = n;
    return sum;
}

static void sound(const char *name, int m)
{
    double full, half, none, snare;
    int inst = find(name), low, high;

    fresh(inst);
    full = hit(BD, &low);
    CHECK(full > 0, name);
    fresh(inst);
    st.drum[m][KICK][0] = 50;
    half = hit(BD, 0);
    CHECK(half < full * 0.6, "a piece turned down is quieter");
    fresh(inst);
    st.drum[m][KICK][0] = 100;
    none = hit(BD, 0);
    CHECK(none < full * 0.02, "and at level 0 it is silent");
    snare = hit(SD, 0);
    CHECK(snare > full * 0.05, "while the other pieces still sound");
    fresh(inst);
    st.drum[m][KICK][1] = 12;
    hit(BD, &high);
    CHECK(high > low + low / 4, "a piece tuned up sounds higher");
    fresh(inst);
    st.drum_dec[m][KICK] = -50;
    half = hit(BD, 0);
    CHECK(half < full * 0.8, "a shorter decay is less sound");
    fresh(inst);
    st.drum_dec[m][KICK] = 50;
    CHECK(hit(BD, 0) > full * 1.08, "a longer one more");     /* 1.1x in the quarter second heard */
    fresh(inst);
    st.drum[(m + 1) % 3][KICK][0] = 100;
    CHECK(hit(BD, 0) > full * 0.9, "one machine's levels are not another's");
}

static void press(int key) { h1_key(key, 1); go(60); h1_key(key, 0); go(60); }

static void controls(void)
{
    static const int PIECE[11] = {0, 1, 6, 2, 3, 4, 11, 10, 9, 5, 8};   /* BD SD CP LT MT HT CH OH CY RS CB */
    int eight = find("EIGHT"), k0, i;

    fresh(eight);
    CHECK(ui_drum_piece() == KICK, "a drum machine opens on its sounds, the kick picked");
    for (i = 0; i < 11; i++) {
        press(SOUND_KEY[i]);
        CHECK(ui_drum_piece() == PIECE[i], "the black keys pick the sounds, in a drum machine's order");
    }
    h1_button(H1_BTN_OCTUP, 1);
    go(60);
    h1_button(H1_BTN_OCTUP, 0);
    go(60);
    press(SD);
    CHECK(ui_drum_piece() == SNARE, "whatever the octave");

    k0 = KNOBS_NOW(eight)[0];
    turn(H1_ENC_K1, -5);
    CHECK(st.drum[0][SNARE][0] > 0 && st.drum[0][KICK][0] == 0, "K1 turns the sound down");
    CHECK(KNOBS_NOW(eight)[0] == k0, "and leaves the machine's knob alone");
    turn(H1_ENC_K1, 100);
    CHECK(st.drum[0][SNARE][0] == 0, "and up again, no further than full");
    turn(H1_ENC_K2, 3);
    CHECK(st.drum[0][SNARE][1] > 0, "K2 tunes it");
    turn(H1_ENC_K2, -100);
    CHECK(st.drum[0][SNARE][1] == -12, "down to an octave and no further");
    turn(H1_ENC_K3, 100);
    CHECK(st.drum_dec[0][SNARE] == 50, "K3 is its decay");
    turn(H1_ENC_K3, -200);
    CHECK(st.drum_dec[0][SNARE] == -50, "both ways");

    press(BD);
    turn(H1_ENC_K3, 5);
    hold(H1_BTN_SAVE, 1200);
    CHECK(st.drum_dec[0][KICK] == 0, "SAVE held resets the sound picked");
    CHECK(st.drum_dec[0][SNARE] == -50, "and no other");
    hold(H1_BTN_SAVE, 2500);
    for (i = 0; i < 12; i++)
        CHECK(!st.drum[0][i][0] && !st.drum[0][i][1], "held longer, the whole machine");
    for (i = 0; i < NDEC; i++)
        CHECK(!st.drum_dec[0][i], "decay too");

    tap(H1_BTN_EDIT);
    CHECK(ui_drum_piece() < 0, "EDIT: the machine's four knobs");
    k0 = KNOBS_NOW(eight)[1];
    turn(H1_ENC_K2, 2);
    CHECK(KNOBS_NOW(eight)[1] != k0, "which turn as before");
    tap(H1_BTN_EDIT);
    CHECK(ui_drum_piece() == KICK, "EDIT again: the sounds");
    fresh(find("LIGHTCYCLE"));
    CHECK(ui_drum_piece() < 0, "no sounds to pick on an instrument that is not a drum machine");
}

static void steps(void)
{
    static int32_t out[512];
    int at, n, i, loud = 0;

    fresh(find("EIGHT"));
    press(STEP_KEY[0]);
    CHECK(eng_loop_piece(0, KICK, &at, &n) == 1u, "a step key puts the sound on its step");
    CHECK(n == 16, "in a bar of sixteen");
    press(STEP_KEY[4]);
    press(SD);
    press(STEP_KEY[4]);
    CHECK(eng_loop_piece(0, KICK, &at, &n) == 0x11u, "each sound its own row");
    CHECK(eng_loop_piece(0, SNARE, &at, &n) == 0x10u, "two may share a step");
    press(BD);
    press(STEP_KEY[4]);
    CHECK(eng_loop_piece(0, KICK, &at, &n) == 1u, "pressed again, it is taken off");
    CHECK(eng_loop_piece(0, SNARE, &at, &n) == 0x10u, "leaving the others");
    CHECK(at == -1, "nothing runs until PLAY");
    tap(H1_BTN_PLAY);
    for (i = 0; i < 400; i++) {
        int k;
        h1_render(out, 256);
        for (k = 0; k < 512; k++)
            loud |= out[k] != 0;
    }
    CHECK(loud, "PLAY plays the steps");
    press(STEP_KEY[8]);
    eng_loop_piece(0, KICK, &at, &n);
    CHECK(eng_loop_piece(0, KICK, &at, &n) == 0x101u, "and steps can be put in while it runs");

    fresh(find("EIGHT"));
    st.seq[0] = SEQ_STEP;
    press(STEP_KEY[3]);
    CHECK(st.steps[3][0] == 60 + KICK + 1, "in the step sequencer the keys are its steps");
    press(STEP_KEY[3]);
    CHECK(st.steps[3][0] == 0, "on and off");
}

static void saved(void)
{
    static uint8_t blob[4096];
    uint32_t size, old = offsetof(H1State, drum);
    const void *p;

    CHECK(old == 3752, "the state before the pieces is 3752 bytes, as saved on the unit");
    fresh(find("EIGHT"));
    st.glo[0] = 97;
    st.drum[1][SNARE][0] = 30;
    st.drum[1][SNARE][1] = -5;
    st.drum_dec[1][SNARE] = 20;
    p = h1_state(&size);
    memcpy(blob, p, size);
    fresh(0);
    CHECK(h1_state_load(blob, size) == 0, "a state with pieces loads");
    CHECK(st.drum[1][SNARE][0] == 30 && st.drum[1][SNARE][1] == -5 && st.glo[0] == 97, "with them");
    CHECK(st.drum_dec[1][SNARE] == 20, "and their decay");
    CHECK(h1_state_load(blob, offsetof(H1State, drum_dec)) == 0, "one saved before the decay loads");
    CHECK(st.drum[1][SNARE][0] == 30 && st.drum_dec[1][SNARE] == 0, "with level and tune, decay as new");
    st.drum[1][SNARE][0] = 30;
    CHECK(h1_state_load(blob, old) == 0, "one saved before the pieces loads too");
    CHECK(st.glo[0] == 97, "with its settings");
    CHECK(!st.drum[1][SNARE][0] && !st.drum[1][SNARE][1], "and every piece as new");
    CHECK(h1_state_load(blob, old - 1) == -1, "any other size is refused");
    blob[offsetof(H1State, drum)] = 0x80;        /* -128 */
    blob[offsetof(H1State, drum) + 1] = 127;
    CHECK(h1_state_load(blob, size) == 0, "a wild value loads");
    CHECK(st.drum[0][0][0] == 0 && st.drum[0][0][1] == 12, "held to its range");
    blob[offsetof(H1State, drum_dec)] = 127;
    CHECK(h1_state_load(blob, size) == 0 && st.drum_dec[0][0] == 50, "decay too");
}

/* what the sixteen squares show in loop mode: where the loop holds hits of one piece */
static void squares(void)
{
    int at, n;
    uint32_t kick;

    fresh(find("EIGHT"));
    CHECK(eng_loop_piece(0, KICK, &at, &n) == 0, "an empty loop lights no square");
    tap(H1_BTN_REC);
    h1_key(BD, 1); go(60); h1_key(BD, 0); go(400);     /* a kick on the one */
    h1_key(BD, 1); go(60); h1_key(BD, 0); go(400);     /* and another half a second on */
    tap(H1_BTN_REC);
    go(100);
    kick = eng_loop_piece(0, KICK, &at, &n);
    CHECK(kick & 1u, "a recorded kick lights its square");
    CHECK(kick & ~1u, "each where it falls");
    CHECK(n > 0, "the loop has a length in sixteenths");
    CHECK(eng_loop_piece(0, SNARE, &at, &n) == 0, "another piece's row is empty");
    CHECK(eng_loop_piece(1, KICK, &at, &n) == 0, "and another machine's");
}

int main(void)
{
    sound("EIGHT", 0);
    sound("NINE", 1);
    sound("CHIP", 2);
    controls();
    steps();
    saved();
    squares();
    printf("drums: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
