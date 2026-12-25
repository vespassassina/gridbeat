/* DRONE: Canon's drone, on h1's keys. One key is a whole chord of four notes, an octave under it, that
 * swells and drifts for as long as it is held (HOLD keeps it). The four swell at four slow speeds
 * that share no beat, so it does not come round again for hours. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

enum { SINE, SAW, REED, HISS };

typedef struct Kind {                            /* two waves to a note */
    uint8_t wave;                                /* the first one's */
    f32 lvl, ratio2, lvl2, cents;                /* how loud; the second, a sine: its pitch, how loud, how far apart */
    f32 bend;                                    /* how far the second bends the first (FM) */
    f32 cut, q, air;                             /* the filter in Hz, its edge, and wind */
    f32 shimmer;                                 /* how far MOTION moves the second one's loudness */
} Kind;

static const Kind KINDS[8] = {
    {SINE, 0.80f, 0.5f,  0.42f, 4.0f,  0.10f, 900.0f, 0.7f, 0.00f},     /* EARTH */
    {SAW,  0.48f, 3.0f,  0.24f, 4.0f,  0.00f, 1100.0f, 1.6f, 0.00f},    /* TANPURA */
    {SINE, 0.80f, 1.41f, 0.14f, 0.0f,  0.42f, 1500.0f, 0.8f, 0.00f},    /* REACTOR */
    {REED, 0.50f, 3.0f,  0.28f, 6.0f,  0.00f, 620.0f, 3.2f, 0.00f},     /* MONKS */
    {SINE, 0.50f, 5.0f,  0.22f, 6.0f,  0.06f, 3200.0f, 0.7f, 0.00f, 0.9f},    /* AURORA */
    {HISS, 0.75f, 0.5f,  0.50f, 6.0f,  0.00f, 520.0f, 2.2f, 1.00f},     /* STORM */
    {SAW,  0.52f, 1.0f,  0.26f, 9.0f,  0.00f, 1900.0f, 0.8f, 0.00f},    /* HIVE */
    {REED, 0.42f, 2.0f,  0.30f, 3.0f,  0.00f, 1700.0f, 0.7f, 0.05f},    /* ORGAN */
};

static const int8_t CHORDS[6][4] = {
    {0, 0, 12, 12}, {0, 7, 12, 19}, {0, 12, 24, 36}, {0, 7, 12, 15}, {0, 7, 12, 16}, {0, 7, 12, 17},
};
static const f32 WEIGHT[4] = {0.42f, 0.34f, 0.29f, 0.25f};
static const f32 SWELL[4] = {1.0f / 23.0f, 1.0f / 16.0f, 1.0f / 13.0f, 1.0f / 10.0f};      /* turns a second */
static const f32 DRIFT[4] = {1.0f / 34.0f, 1.0f / 26.0f, 1.0f / 19.0f, 1.0f / 15.0f};
static const f32 START[4] = {0.25f, 0.62f, 0.95f, 0.40f};      /* (the bottom note at its loudest) */

static struct { int algo, chord; f32 bright, motion, level; } D;

static f32 swell(int i, f32 age, f32 motion)
{
    return 1.0f - 0.85f * motion * (0.5f - 0.5f * tsin(fractf(age * SWELL[i] + START[i])));
}

static int chord_of(f32 k) { return iclamp((int)(k * 5.0f + 0.5f), 0, 5); }

static void drone_block(const Blk *b)
{
    D.algo = b->algo & 7;
    D.bright = b->k[0];
    D.motion = b->k[1];
    D.chord = chord_of(b->k[2]);
    D.level = 0.15f + 0.85f * b->k[3];
}

static void drone_note(Voice *v, const Blk *b)
{
    int i, c = chord_of(b->k[2]);
    if (!v->u[0]) v->u[0] = 0xD20E0001u + v->idx * 6101u;
    for (i = 0; i < 4; i++) {
        v->s[8 + i] = (f32)CHORDS[c][i];
        if (v->env < 0.001f) {
            v->ph[i] = fractf(v->r1 * (f32)(i + 1) * 0.37f);
            v->s[4 + i] = fractf(v->r2 * (f32)(i + 1) * 0.53f);
        }
    }
    if (v->env < 0.001f)
        v->s[0] = v->s[1] = v->s[2] = v->s[3] = 0.0f;
    v->pan *= 0.5f;
}

static void drone_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[D.algo];
    f32 dt = (f32)n * b->isr, slew = minf(1.0f, dt * 5.0f), base = v->pitch + b->bend - 12.0f, lo, bp, cut;
    f32 f[4], g2[4], l2[4], a[4], a1[4], step = 1.0f / (f32)n;
    uint32_t rnd = v->u[0];
    Svf fl;
    int i, j;

    for (j = 0; j < 4; j++) {
        f32 lean = 0.14f * D.motion * tsin(fractf(v->age * DRIFT[j] + START[3 - j]));      /* semitones */
        v->s[8 + j] += ((f32)CHORDS[D.chord][j] - v->s[8 + j]) * slew;
        f[j] = minf(mtof(base + v->s[8 + j] + (j ? lean : 0.3f * lean)) * b->isr, 0.2f);
        g2[j] = minf(f[j] * k->ratio2 * (1.0f + k->cents * 0.00058f), 0.42f);
        l2[j] = k->lvl2 * (1.0f + k->shimmer * D.motion * tsin(fractf(v->age * (0.17f + 0.05f * (f32)j) + START[j])));
        a[j] = WEIGHT[j] * swell(j, v->age, D.motion);
        a1[j] = (WEIGHT[j] * swell(j, v->age + dt, D.motion) - a[j]) * step;
    }
    cut = k->cut * exp2fx((D.bright - 0.5f) * 5.0f + 0.7f * D.motion * tsin(fractf(v->age * 0.071f)));
    svf_set(&fl, clampf(cut, 260.0f, 12000.0f), k->q, b->isr);
    for (i = 0; i < n; i++) {
        f32 x = 0.0f;
        for (j = 0; j < 4; j++) {
            f32 p = v->ph[j] + f[j], s2, w;
            f32 p2 = fractf(v->s[4 + j] + g2[j]);
            if (p >= 1.0f) p -= 1.0f;
            v->ph[j] = p;
            v->s[4 + j] = p2;
            s2 = tsin(p2);
            switch (k->wave) {
            default:
            case SINE: w = tsin(fractf(p + 1.0f + k->bend * s2)) + 0.22f * D.bright * tsin(fractf(3.0f * p)); break;
            case SAW: w = saw_bl(p, f[j]); break;
            case REED: w = 0.8f * pulse_bl(p, f[j], 0.28f); break;
            case HISS: w = 0.35f * saw_bl(p, f[j]); break;
            }
            x += (k->lvl * w + l2[j] * s2) * a[j];
            a[j] += a1[j];
        }
        if (k->air > 0.0f) x += 0.45f * k->air * noise_s(&rnd) * (a[1] + a[2]);
        SVF_TICK(fl, &v->s[0], x, lo, bp);
        out[i] = softclip((lo + 0.25f * bp) * 1.4f) * D.level;
    }
    v->u[0] = rnd;
}

/* ---- the picture: Canon's four squares, one to a note of the chord: they breathe as the notes do. Each
 * algorithm has its own place for them: nested, on strings, in orbit, as singers, as curtains, blown about,
 * as bees, as pipes ---- */
static f32 wave(f32 t) { return tsin(fractf(t)); }

static SMALL void shape(f32 x, f32 y, f32 r, int sides, f32 turn, f32 w, f32 a)      /* w <= 0: filled */
{
    f32 xy[12];
    int j;
    for (j = 0; j < sides; j++) {
        f32 at = turn + (f32)j / (f32)sides;
        xy[2 * j] = x + r * wave(at);
        xy[2 * j + 1] = y + r * wave(at + 0.25f);
    }
    if (w > 0.0f) g_poly(xy, sides, 1, w, a);
    else g_fill(xy, sides, a);
}

static SMALL void drone_draw(const Vis *vis)
{
    static f32 on, size[4], step[4], spin, flow, bolt;
    static uint32_t count, seed;
    f32 age = 0.0f, motion = vis->k[1], bright = vis->k[0], dt = vis->dt, e, act[4], xy[66];
    int i, j, best = -1, chord = chord_of(vis->k[2]), algo = vis->algo & 7;

    if (vis->fresh) {
        on = spin = flow = 0.0f;
        bolt = 9.0f;
        count = vis->notes;
        for (i = 0; i < 4; i++) { size[i] = 12.0f + 14.0f * (f32)i; step[i] = (f32)CHORDS[chord][i]; }
    }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on && (best < 0 || vis->v[i].env > vis->v[best].env)) best = i;
    if (best >= 0) age = vis->v[best].age;
    on += ((best >= 0 ? vis->v[best].env : 0.0f) - on) * minf(1.0f, dt * 6.0f);
    e = on * smooth01(vis->algo_t);              /* (a new algorithm opens from rest) */
    spin = fractf(spin + dt * (0.004f + 0.05f * motion * on));
    flow += dt * (0.05f + (0.15f + 0.65f * motion) * on);        /* what drifts: rings, bees, curtains */
    if (flow > 1000.0f) flow -= 1000.0f;
    bolt += dt;
    if (vis->notes != count || (on > 0.5f && bolt > 2.6f - 1.8f * motion)) {
        count = vis->notes;
        bolt = 0.0f;
        seed = rng_next(vis->rng) | 1u;
    }
    for (i = 0; i < 4; i++) {
        act[i] = e * swell(i, age, motion);
        size[i] += (13.0f + 15.0f * (f32)i + 6.0f * e + 22.0f * act[i] + 0.35f * e * (f32)CHORDS[chord][i] - size[i]) * minf(1.0f, dt * 7.0f);
        step[i] += ((f32)CHORDS[chord][i] - step[i]) * minf(1.0f, dt * 7.0f);
    }
    if (algo != 4 && algo != 6)
        g_glow(120.0f, algo == 3 ? 150.0f : 122.0f, 40.0f + 80.0f * e * (0.4f + 0.6f * bright), 0.10f + 0.45f * e * (0.3f + 0.7f * bright));

    switch (algo) {
    default:                                     /* EARTH: one inside the other, turning */
        for (i = 3; i >= 0; i--)
            shape(120.0f + 7.0f * motion * e * wave(age * DRIFT[i] + START[3 - i]), 122.0f, 1.3f * size[i], 4,
                  0.125f + spin * (i & 1 ? 1.0f : -1.0f) + 0.03f * (f32)i * motion, 2.0f + 3.5f * act[i], 0.28f + 0.72f * act[i]);
        break;
    case 1:                                      /* TANPURA: four strings plucked in turn, a square for a bead on each */
        g_ring(120.0f, 262.0f, 96.0f, 3.0f, 0.30f + 0.3f * e);
        for (i = 0; i < 4; i++) {
            f32 side = (f32)i - 1.5f, pl = exp2fx(-5.0f * fractf(flow * 0.9f - 0.25f * (f32)i)), amp = (3.0f + 17.0f * pl) * act[i], u;
            int s;
            for (s = -1; s <= 1; s += 2) {       /* the two edges of its swing */
                for (j = 0; j <= 12; j++) {
                    u = (f32)j * (1.0f / 12.0f);
                    xy[2 * j] = 120.0f + side * (26.0f + 28.0f * u) + (f32)s * amp * 4.0f * u * (1.0f - u);
                    xy[2 * j + 1] = 20.0f + 186.0f * u;
                }
                g_poly(xy, 13, 0, 1.6f + 1.4f * act[i], 0.30f + 0.70f * act[i]);
            }
            u = 0.80f - 0.017f * step[i];
            shape(120.0f + side * (26.0f + 28.0f * u), 20.0f + 186.0f * u, 7.0f + 8.0f * act[i], 4, 0.0f, 0.0f, 0.40f + 0.60f * act[i]);
        }
        g_line(74.0f, 20.0f, 166.0f, 20.0f, 6.0f, 0.55f + 0.3f * e);
        g_line(30.0f, 208.0f, 210.0f, 208.0f, 6.0f, 0.55f + 0.3f * e);
        break;
    case 2:                                      /* REACTOR: a hot core, three squares in orbit */
        for (i = 1; i < 4; i++) {
            f32 long_ = 58.0f + 42.0f * e + 0.25f * e * step[i], thin = 20.0f + 14.0f * act[i], c = wave((f32)i / 6.0f + 0.25f), s = wave((f32)i / 6.0f), p, q;
            for (j = 0; j <= 32; j++) {
                f32 t = j < 32 ? (f32)j * (1.0f / 32.0f) : fractf(flow * (0.9f - 0.17f * (f32)i) + 0.37f * (f32)i);
                p = long_ * wave(t);
                q = thin * wave(t + 0.25f);
                xy[2 * j] = 120.0f + p * c - q * s;
                xy[2 * j + 1] = 122.0f + p * s + q * c;
            }
            g_poly(xy, 32, 1, 1.5f + 1.5f * act[i], 0.24f + 0.40f * act[i]);
            shape(xy[64], xy[65], 8.0f + 6.0f * act[i], 4, 0.125f, 0.0f, 0.55f + 0.45f * act[i]);
        }
        shape(120.0f, 122.0f, 13.0f + 9.0f * act[0] + 3.0f * e * wave(flow * 3.0f), 4, spin * 4.0f, 0.0f, 0.45f + 0.55f * act[0]);
        shape(120.0f, 122.0f, 22.0f + 14.0f * act[0], 4, 0.125f - spin * 4.0f, 2.0f, 0.35f + 0.4f * act[0]);
        break;
    case 3:                                      /* MONKS: four hoods in a row, the chant going up from their mouths */
        for (i = 0; i < 4; i++) {
            static const int8_t HOOD[14] = {-25, 110, -22, 40, -14, 10, 0, -6, 14, 10, 22, 40, 25, 110};
            f32 x = 36.0f + 56.0f * (f32)i, up = 6.0f * act[i], y = 128.0f - up + (i & 1 ? 0.0f : 10.0f), sway = 4.0f * motion * e * wave(age * 0.13f + 0.2f * (f32)i), a = 0.34f + 0.66f * act[i];
            for (j = 0; j < 7; j++) {
                xy[2 * j] = x + (f32)HOOD[2 * j] + (j > 0 && j < 6 ? sway : 0.0f);
                xy[2 * j + 1] = y + (f32)HOOD[2 * j + 1];
            }
            g_poly(xy, 7, 0, 2.5f + 1.5f * act[i], a);
            x += sway;
            g_line(x - 9.0f, y + 25.0f, x - 4.0f, y + 25.0f, 2.0f, a);
            g_line(x + 4.0f, y + 25.0f, x + 9.0f, y + 25.0f, 2.0f, a);
            g_rect(x - 3.0f - 3.0f * act[i], y + 34.0f, 6.0f + 6.0f * act[i], 2.0f + 15.0f * act[i], a);
            for (j = 0; j < 3; j++) {
                f32 u = fractf(flow * 0.45f + (f32)j * (1.0f / 3.0f) + 0.21f * (f32)i);
                if (e > 0.02f)
                    shape(x, y - 12.0f - u * (60.0f + 0.9f * step[i]), 4.0f + 13.0f * u, 4, 0.125f, 2.0f, act[i] * 4.0f * u * (1.0f - u));
            }
        }
        break;
    case 4:                                      /* AURORA: four curtains hanging in the sky, in folds */
        for (i = 0; i < 4; i++) {
            f32 a = 0.10f + (0.25f + 0.40f * bright) * act[i], tall = 14.0f + 36.0f * act[i];
            for (j = 0; j <= 10; j++) {
                f32 u = (f32)j * 0.1f;
                xy[2 * j] = 14.0f + 212.0f * u;
                xy[2 * j + 1] = 84.0f + 38.0f * (f32)i - 0.3f * step[i] + (6.0f + 12.0f * e) * wave(u * (1.1f + 0.3f * (f32)i) + flow * (0.21f + 0.05f * (f32)i) + 0.31f * (f32)i) + (j & 1 ? 3.0f : -3.0f);
                if (j) {
                    f32 q[8];
                    q[0] = q[6] = xy[2 * j - 2]; q[1] = xy[2 * j - 1];
                    q[2] = q[4] = xy[2 * j]; q[3] = xy[2 * j + 1];
                    q[5] = q[3] - tall; q[7] = q[1] - tall;
                    g_fillv(q, 4, minf(q[5], q[7]), 0.0f, maxf(q[1], q[3]), j & 1 ? a : 0.6f * a);
                }
            }
            g_poly(xy, 11, 0, 1.8f + 2.2f * act[i], 0.32f + 0.68f * act[i]);
        }
        break;
    case 5:                                      /* STORM: four arms of squares blown round an eye, and lightning */
        for (i = 0; i < 4; i++)
            for (j = 5; j >= 0; j--) {
                f32 r = 18.0f + (f32)j * (8.0f + 9.0f * act[i]), t = 0.25f * (f32)i - flow * 0.55f + (f32)j * (0.045f + 0.02f * e);
                shape(120.0f + r * wave(t), 122.0f + r * wave(t + 0.25f), 4.0f + (f32)j * (1.4f + 1.6f * act[i]), 4,
                      flow * (0.4f + 0.13f * (f32)j), 1.6f + 1.4f * act[i], (0.30f + 0.70f * act[i]) * (1.0f - 0.05f * (f32)j));
            }
        if (bolt < 0.45f && e > 0.02f) {
            uint32_t r = seed;
            f32 x = 60.0f + 120.0f * rng_f(&r);
            for (j = 0; j < 8; j++) {
                xy[2 * j] = x;
                xy[2 * j + 1] = 6.0f + 32.0f * (f32)j;
                x += (120.0f - x) * 0.12f + 26.0f * rng_s(&r);
            }
            g_poly(xy, 8, 0, 5.0f - 6.0f * bolt, 1.0f - 2.2f * bolt);
        }
        break;
    case 6:                                      /* HIVE: cells that fill as the notes swell, and four bees */
        for (i = 0; i < 19; i++) {
            int row = i < 3 ? 0 : i < 7 ? 1 : i < 12 ? 2 : i < 16 ? 3 : 4, col = i - (row == 0 ? 0 : row == 1 ? 3 : row == 2 ? 7 : row == 3 ? 12 : 16), n = (i * 7 + row) & 3;
            f32 x = 120.0f + 43.0f * ((f32)col - (row == 0 || row == 4 ? 1.0f : row == 2 ? 2.0f : 1.5f)), y = 120.0f + 37.5f * (f32)(row - 2);
            f32 full = act[n] * (0.55f + 0.45f * wave(age * (0.11f + 0.05f * motion) + 0.23f * (f32)i));
            shape(x, y, 22.5f, 6, 0.0f, 1.6f, 0.24f + 0.40f * act[n]);
            shape(x, y, 4.0f + 15.0f * full, 6, 0.0f, 0.0f, 0.14f + (0.30f + 0.40f * bright) * full);
        }
        for (i = 0; i < 4; i++)
            for (j = 0; j < 3; j++) {            /* (a bee, and where it was) */
                f32 t = flow * (0.55f + 0.09f * (f32)i) + 0.27f * (f32)i - 0.025f * (f32)j, r = 1.0f + 0.12f * wave(5.0f * t);
                shape(120.0f + r * (50.0f + 12.0f * (f32)i) * wave(t), 120.0f + r * (80.0f - 12.0f * (f32)i) * wave(1.5f * t + 0.2f), 8.0f - 2.0f * (f32)j + 3.0f * act[i], 4, 0.125f, 0.0f, 1.0f - 0.33f * (f32)j);
            }
        break;
    case 7:                                      /* ORGAN: two pipes to a note, the air standing in them as high as it is loud */
        for (i = 0; i < 8; i++) {
            int n = i < 4 ? 3 - i : i - 4;
            f32 x = 22.0f + 28.0f * (f32)i, tall = 146.0f - 13.0f * (f32)n - 1.4f * step[n], top = 204.0f - tall, a = 0.32f + 0.60f * act[n], air = (tall - 34.0f) * act[n], u;
            g_rect(x - 8.0f, 176.0f - air, 16.0f, air, (0.25f + 0.45f * bright) * act[n]);
            g_line(x - 10.0f, top, x - 10.0f, 190.0f, 2.0f, a);
            g_line(x + 10.0f, top, x + 10.0f, 190.0f, 2.0f, a);
            g_line(x - 10.0f, top, x + 10.0f, top, 3.0f, a);
            g_line(x - 10.0f, 190.0f, x, 206.0f, 2.0f, a);
            g_line(x + 10.0f, 190.0f, x, 206.0f, 2.0f, a);
            g_rect(x - 6.0f, 180.0f, 12.0f, 3.0f + 3.0f * act[n], a);
            for (j = 0; j < 2 && e > 0.02f; j++) {
                u = fractf(flow * 0.7f + 0.5f * (f32)j + 0.19f * (f32)n);
                shape(x + 5.0f * motion * wave(u + 0.13f * (f32)i), top - 8.0f - 34.0f * u, 7.0f - 2.0f * u, 4, 0.125f, 0.0f, act[n] * (1.0f - u));
            }
        }
        g_line(10.0f, 210.0f, 230.0f, 210.0f, 6.0f, 0.60f + 0.3f * e);
        break;
    }
}

const InstDef inst_drone = {
    "DRONE",
    {120, 110, 255},
    {"BRIGHT", "MOTION", "CHORD", "LEVEL"},
    {"EARTH", "TANPURA", "REACTOR", "MONKS", "AURORA", "STORM", "HIVE", "ORGAN"},
    {{50, 60, 20, 75}, 0, {55, 50, 100, 72}, {0, 20, 0, 0}, {10, 60, 55, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.40f,
    drone_block, drone_note, drone_render, 0, drone_draw,
};
