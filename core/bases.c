/* The bases: a drum part and a bass part, two bars long, with a tempo.
 *
 * A base is written as rows of sixteenths and turned into ordinary loop events,
 * so what is listened to and what is kept are the same notes. The bass uses the
 * root, fourth, fifth and octave only: it fits major and minor alike. */
#include "internal.h"

enum { EIGHT = 0, ACID = 3 };           /* their places in insts[] */
enum { STEP = 24 };                     /* ticks in a sixteenth */

/* drums:  X accent   x normal   o soft   . rest
 * bass:   r root  f fourth  v fifth  o octave, capitals are accents,
 *         - holds, ~ holds and slides into the next note, . rests */
const Base bases[NBASE] = {
    { "HOUSE", 122, 0, 32,
      { { 60, "X...x...X...x...X...x...X...x..o" },
        { 66, "....x.......x.......x.......x..." },
        { 70, "..x...x...x...x...x...x...x...x." },
        { 71, "o..oo..oo..oo..oo..oo..oo..oo..o" },
        { 65, ".......o..o............o..o..o.." } },
      "..r-..r...r-..o...r-..r...f~v-..",
      0, 0, { 50, 45, 55, 10 }, { 34, 30, 35, 12 }, 0, 10 },
    { "HIP HOP", 90, 0, 32,
      { { 60, "X......x..x.....X..x...x..x....." },
        { 61, "....X.......X.......X.......X..o" },
        { 71, "x.o.x.o.x.o.x.oox.o.x.o.x.o.x..." },
        { 70, "..............................x." },
        { 67, "..o...o...o...o...o...o...o...o." } },
      "R-----.r~f-.....R-----.r~v-...o.",
      1, 2, { 45, 60, 55, 20 }, { 25, 20, 45, 10 }, 0, 0 },
    { "DUB", 74, 0, 32,
      { { 60, "........X...............X.....o." },
        { 65, "........x..o............x..o..o." },
        { 71, "x.o.x.o.x.o.x.o.x.o.x.o.x.oox.o." },
        { 70, "......o...............o........." },
        { 63, "..............................x." } },
      "R--.r-f-....v-r-R--.r-v-....f--.",
      6, 2, { 45, 60, 40, 5 }, { 18, 15, 45, 5 }, 0, 0 },
    { "WALTZ", 132, 1, 24,
      { { 60, "X...........X..........." },
        { 71, "....x...x.......x...x.o." },
        { 67, "o.o.o.o.o.o.o.o.o.o.o.o." },
        { 65, "....................o..." } },
      "R------.....V------...f.",
      6, 0, { 50, 50, 45, 5 }, { 30, 20, 35, 5 }, 0, 6 },
};

int base_ticks(int i) { return bases[i].steps * STEP; }

static int put(LEv *out, int n, int tick, int note, int on, int part, int lay, int vel) {
    if (n < BASE_MAX) {
        LEv *e = &out[n++];
        e->tick = (uint16_t)tick;
        e->note = (uint8_t)note;
        e->on = (uint8_t)on;
        e->part = (uint8_t)part;
        e->lay = (uint8_t)lay;
        e->vel = (uint8_t)vel;
        e->rsv = 0;
    }
    return n;
}

/* how far over the root a letter sits, -1 when it is not a note */
static int pitch(char c) {
    switch (c | 32) {
    case 'r': return 0;
    case 'f': return 5;
    case 'v': return 7;
    case 'o': return 12;
    default: return -1;
    }
}

/* The events of base i over a root of 0..11, in order: layer 1 the drums,
 * layer 2 the bass. Room for BASE_MAX. */
int base_build(int i, int root, LEv *out) {
    const Base *b = &bases[i];
    int n = 0, r, s, j, k;
    for (r = 0; r < BASE_ROWS && b->drum[r].hits; r++)
        for (s = 0; s < b->steps; s++) {
            char c = b->drum[r].hits[s];
            if (c == '.') continue;
            n = put(out, n, s * STEP, b->drum[r].note, 1, PART(EIGHT, b->kit), 1,
                    c == 'X' ? 115 : c == 'x' ? 85 : 55);
            n = put(out, n, s * STEP + STEP / 2, b->drum[r].note, 0, PART(EIGHT, b->kit), 1, 0);
        }
    for (s = 0; s < b->steps; s++) {
        char c = b->bass[s];
        int p = pitch(c), end, slide;
        if (p < 0) continue;
        for (j = s + 1; j < b->steps && (b->bass[j] == '-' || b->bass[j] == '~'); j++) {}
        slide = j < b->steps && b->bass[j - 1] == '~' && pitch(b->bass[j]) >= 0 && pitch(b->bass[j]) != p;
        end = slide ? j * STEP + 2 : j * STEP - 4;
        n = put(out, n, s * STEP, 60 + root + p, 1, PART(ACID, b->kind), 2, c < 'a' ? 115 : 80);
        n = put(out, n, end, 60 + root + p, 0, PART(ACID, b->kind), 2, 0);
    }
    /* in order of time, and at one tick what ends goes before what starts */
    for (j = 1; j < n; j++) {
        LEv e = out[j];
        for (k = j; k > 0 && (out[k - 1].tick > e.tick || (out[k - 1].tick == e.tick && out[k - 1].on > e.on)); k--)
            out[k] = out[k - 1];
        out[k] = e;
    }
    return n;
}

/* How the drums (0) or the bass (1) of base i are set. */
void base_layer(int i, int which, Layer *out) {
    const Base *b = &bases[i];
    const InstDef *d = insts[which ? ACID : EIGHT];
    int j;
    out->part = (uint8_t)(which ? PART(ACID, b->kind) : PART(EIGHT, b->kit));
    out->open = 0;
    for (j = 0; j < 4; j++) {
        out->knob[j] = which ? b->bknob[j] : b->dknob[j];
        out->env[j] = (uint8_t)d->def.env[j];
        out->lfo[j] = (uint8_t)d->def.lfo[j];
    }
    out->rsv[0] = which ? b->bdown : b->ddown;
    out->rsv[1] = 0;
}
