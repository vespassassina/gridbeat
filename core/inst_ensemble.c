/* ENSEMBLE: a string machine. Every key is a few plain saws from one clock; what makes a section of it is
 * the cabinet after them, three short delays going round a third of a turn apart. SWELL is the bow. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

#define LINE 384                                 /* 8.7 ms: a power of two is not needed, it is kept by hand */

typedef struct Kind {
    f32 low, mid, up;                            /* an octave under, the note, an octave over */
    f32 hum;                                     /* where the wood speaks, Hz */
    f32 wood;                                    /* and how much */
    f32 cut, thin;                               /* the filter in octaves, and the low end taken off, Hz */
    f32 swell;                                   /* the bow against SWELL's own time */
    f32 pluck;                                   /* seconds it lasts: 0, as long as it is held */
    f32 trem;                                    /* strokes a second: 0, none */
    f32 vib;                                     /* semitones */
    f32 pulse;                                   /* the saw turned into a reed */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {0.00f, 1.00f, 0.55f, 520.0f, 0.5f,  0.0f, 110.0f, 1.0f, 0.0f,  0.0f, 0.00f, 0.0f, 0.81f},   /* STRINGS */
    {1.00f, 0.55f, 0.00f, 230.0f, 1.0f, -1.2f,  50.0f, 1.0f, 0.0f,  0.0f, 0.07f, 0.0f, 0.73f},   /* CELLOS */
    {0.00f, 0.35f, 1.00f, 1150.0f, 0.9f, 0.8f, 300.0f, 0.7f, 0.0f,  0.0f, 0.12f, 0.0f, 0.82f},   /* VIOLINS */
    {0.50f, 1.00f, 0.00f, 640.0f, 1.3f, -0.6f,  70.0f, 0.3f, 0.0f,  0.0f, 0.00f, 0.0f, 0.67f},   /* HORNS */
    {0.00f, 1.00f, 0.25f, 880.0f, 1.2f, -0.2f, 160.0f, 0.4f, 0.0f,  0.0f, 0.05f, 1.0f, 0.61f},   /* REEDS */
    {0.35f, 1.00f, 0.30f, 330.0f, 1.6f, -0.4f,  80.0f, 0.02f, 0.13f, 0.0f, 0.00f, 0.0f, 1.07f},  /* PIZZ */
    {0.00f, 1.00f, 0.80f, 700.0f, 0.6f,  0.4f, 140.0f, 0.5f, 0.0f, 11.0f, 0.00f, 0.0f, 0.98f},   /* TREMOLO */
    {0.90f, 0.40f, 0.90f, 400.0f, 0.4f, -0.9f,  60.0f, 1.8f, 0.0f,  0.2f, 0.03f, 0.0f, 1.10f},   /* ORBIT */
};

static f32 line[LINE];
static f32 turn_slow, turn_fast;
static int head;

static void fade(Voice *v, f32 k)                /* FADE moves the release about where the ENV page has it */
{
    if (v->stage == 4 && v->env > 0.0f && v->env_prev > 0.0f) {
        f32 q = 1.0f - v->env / v->env_prev;
        if (q < 0.25f)                           /* (more is the engine taking the voice back) */
            v->env = v->env_prev * (1.0f - minf(0.4f, q * exp2fx((0.5f - k) * 6.0f)));
    }
}

static void ensemble_block(const Blk *b) { (void)b; }

static void ensemble_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (v->env < 0.001f) {
        for (i = 0; i < 10; i++) v->s[i] = 0.0f;
        v->ph[0] = v->r1;
        v->ph[1] = v->r2;
    }
    v->s[8] *= 0.5f;                             /* the bow turns: from half of where it was */
}

static void ensemble_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    f32 dt = (f32)n * b->isr, per = 1.0f / (f32)n, wide = b->k[1], bow, want = 1.0f, l0, dl, p, f, f2, fc, x, bp, lp, hp, duty;
    Svf low, wood;
    int i;

    /* the bow: from a bite to a second and a half */
    bow = 0.004f + 1.2f * b->k[2] * b->k[2] * maxf(k->swell, 0.02f);
    v->s[8] += (1.02f - v->s[8]) * onepole_k(bow * 0.5f, 1.0f / dt);
    if (v->s[8] > 1.0f) v->s[8] = 1.0f;
    if (k->pluck > 0.0f)
        want = exp2fx(-v->age * 1.4427f / (k->pluck * (0.6f + 3.4f * b->k[2]) * exp2fx((60.0f - v->pitch) * (1.0f / 30.0f))));
    if (k->trem > 1.0f) {
        f32 s = 0.5f + 0.5f * tsin(fractf(v->age * k->trem * (0.95f + 0.1f * v->r1)));
        want = 0.22f + 0.78f * s;
    } else if (k->trem > 0.0f)
        want = 0.72f + 0.28f * tsin(fractf(v->age * k->trem + v->r1));
    want *= v->s[8];
    l0 = v->s[9];
    dl = (want - l0) * per;
    v->s[9] = want;

    p = v->pitch + b->bend + k->vib * smooth01(minf(1.0f, v->age * 1.6f)) * tsin(fractf(v->age * (5.2f + 0.7f * v->r1)));
    p += 0.05f * wide * tsin(fractf(v->age * 0.23f + v->r2));
    f = minf(mtof(p) * b->isr, 0.22f);
    f2 = f * (1.0f + 0.0035f * wide + 0.0004f);
    f *= 1.0f - 0.0035f * wide;
    fc = 330.0f * exp2fx(b->k[0] * 5.4f + k->cut + 0.45f * (v->pitch - 60.0f) * (1.0f / 12.0f) + (0.9f + 0.6f * (f32)(k->pluck > 0.0f)) * (want - 0.6f) * VEL_FM(v));
    svf_set(&low, clampf(fc, 90.0f, 16000.0f), 0.75f, b->isr);
    svf_set(&wood, k->hum, 1.6f, b->isr);
    hp = minf(0.5f, k->thin * b->isr * H1_TAU);
    duty = 0.24f + 0.08f * tsin(fractf(v->age * 0.4f + v->r2));
    for (i = 0; i < n; i++) {
        f32 q, d;
        /* ph[0] turns once for two of the note's: the octave under it, the note, and the one over it */
        v->ph[0] += 0.5f * f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        v->ph[1] += f2; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        q = v->ph[0] + v->ph[0]; if (q >= 1.0f) q -= 1.0f;
        if (k->pulse > 0.0f)
            x = 0.8f * k->mid * (pulse_bl(q, f, duty) + 0.7f * pulse_bl(v->ph[1], f2, duty));
        else
            x = k->mid * 0.62f * (saw_bl(q, f) + saw_bl(v->ph[1], f2));
        if (k->low > 0.0f)
            x += k->low * saw_bl(v->ph[0], 0.5f * f);
        if (k->up > 0.0f) {
            d = v->ph[1] + v->ph[1]; if (d >= 1.0f) d -= 1.0f;
            x += k->up * saw_bl(d, f2 + f2);
        }
        SVF_TICK(low, &v->s[0], x, lp, bp);
        SVF_TICK(wood, &v->s[2], lp, x, bp);
        x = lp * 0.75f + k->wood * 0.45f * bp;
        v->s[4] += (x - v->s[4]) * hp;
        out[i] = softclip((x - v->s[4]) * 0.62f) * l0 * k->lvl * 1.35f;
        l0 += dl;
    }
    fade(v, b->k[3]);
}

static f32 tap(f32 back)                         /* a sound that many samples old, between two of them */
{
    int i = (int)back, a = head - i, c;
    f32 u = back - (f32)i;
    if (a < 0) a += LINE;
    c = a ? a - 1 : LINE - 1;
    return line[a] + (line[c] - line[a]) * u;
}

static void ensemble_post(const Blk *b, f32 *l, f32 *r, int n)
{
    f32 wide = b->k[1], deep = 4.0f + 92.0f * wide, wet = 0.25f + 0.62f * wide, dry = 1.0f - 0.45f * wide, dt = (f32)n * b->isr;
    f32 d[3], s[3], per = 1.0f / (f32)n;
    int i, j;
    for (j = 0; j < 3; j++) {
        f32 t = (f32)j * (1.0f / 3.0f);
        d[j] = 200.0f + deep * (0.82f * tsin(fractf(turn_slow + t)) + 0.10f * tsin(fractf(turn_fast + t)));
    }
    turn_slow = fractf(turn_slow + dt * 0.62f);
    turn_fast = fractf(turn_fast + dt * 5.9f);
    for (j = 0; j < 3; j++) {
        f32 t = (f32)j * (1.0f / 3.0f);
        s[j] = (200.0f + deep * (0.82f * tsin(fractf(turn_slow + t)) + 0.10f * tsin(fractf(turn_fast + t))) - d[j]) * per;
    }
    for (i = 0; i < n; i++) {
        f32 m = 0.5f * (l[i] + r[i]), a, c, e;
        if (++head >= LINE) head = 0;
        line[head] = m;
        a = tap(d[0]); c = tap(d[1]); e = tap(d[2]);
        l[i] = dry * l[i] + wet * (0.95f * a + 0.55f * c - 0.25f * e);
        r[i] = dry * r[i] + wet * (0.95f * e + 0.55f * c - 0.25f * a);
        d[0] += s[0]; d[1] += s[1]; d[2] += s[2];
    }
}

/* ---- the picture: ribbons of data in one stream. The players are its strands; packets ride on them. The way the
 * stream runs is the algorithm's ---- */
#define STRANDS 7
#define PTS 33

typedef struct { f32 t, flow, power, gap, lift[STRANDS], pop[STRANDS]; } Flow;

static f32 wav(f32 t) { return tsin(fractf(t + 64.0f)); }

/* the point u of the way along strand i */
static SMALL void path(const Flow *f, int al, int i, f32 u, f32 *x, f32 *y)
{
    static const uint8_t BODY[9] = {6, 7, 30, 52, 31, 40, 66, 70, 34}, TALL[STRANDS] = {104, 158, 126, 184, 138, 168, 96};
    f32 c = (f32)(i - STRANDS / 2), l = f->lift[i], p = f->power, a, r;
    int j;
    *x = 240.0f * u; *y = 120.0f;
    switch (al) {
    case 0:                                      /* STRINGS: a broad wave, crossing itself */
        *y += c * f->gap * (0.30f + 0.70f * absf(wav(u * 0.5f + f->flow))) + (9.0f + 26.0f * p) * wav(u * 0.8f - f->flow * 3.0f + 0.045f * c) + 5.0f * l * wav(u * 5.0f - f->t * 2.2f);
        break;
    case 1:                                      /* CELLOS: upright, with the waist of one */
        j = iclamp((int)(u * 8.0f), 0, 7);
        r = lerpf((f32)BODY[j], (f32)BODY[j + 1], smooth01(u * 8.0f - (f32)j));
        *x = 120.0f + c * r * (0.12f + 0.014f * f->gap) + 9.0f * p * wav(u * 0.7f - f->flow * 3.0f) + 3.0f * l * wav(u * 3.0f - f->t * 1.6f);
        *y = 6.0f + 228.0f * u;
        break;
    case 2:                                      /* VIOLINS: a fan thrown up from one corner, trembling */
        *x = 10.0f + 230.0f * u;
        *y = 222.0f - u * (2.0f - u) * (112.0f - c * f->gap * (0.75f + 0.55f * p)) + u * (1.2f + 5.0f * l) * wav(u * 5.5f - f->t * 5.0f + 0.3f * c);
        break;
    case 3:                                      /* HORNS: a tube, once round and out at the bell */
        r = c * (1.6f + 0.17f * f->gap) * (1.0f + 0.30f * p * wav(u * 3.0f - f->flow * 6.0f));
        if (u < 0.16f) { *x = 96.0f * u / 0.16f; *y = 160.0f + r; }
        else if (u < 0.72f) {
            a = (u - 0.16f) / 0.56f;
            *x = 96.0f + (54.0f + r) * wav(a); *y = 106.0f + (54.0f + r) * wav(a + 0.25f);
        } else {
            a = (u - 0.72f) / 0.28f;
            *x = 96.0f + 134.0f * a; *y = 160.0f + r * (1.0f + (2.0f + 0.6f * p) * a * a * a);
        }
        break;
    case 4:                                      /* REEDS: rooted, bending in the wind */
        *x = 120.0f + c * f->gap * 1.3f + u * u * ((7.0f + 24.0f * p) * wav(f->flow * 3.0f - 0.06f * c) + 9.0f * l * wav(f->t * 1.3f + 0.2f * c));
        *y = 240.0f - ((f32)TALL[i] + 10.0f * l) * u;
        break;
    case 5:                                      /* PIZZ: drawn tight, and plucked to a point */
        *y += c * f->gap * 1.4f + 32.0f * f->pop[i] * wav(f->pop[i] * 3.0f + 0.25f) * maxf(0.0f, 1.0f - 5.0f * absf(u - 0.5f - 0.09f * c));
        break;
    case 6:                                      /* TREMOLO: its dashes stand along these */
        *y += c * f->gap * 1.35f;
        break;
    default:                                     /* ORBIT: rings about a core, turning */
        a = ((f32)i * (1.0f / 14.0f)) + f->flow;
        r = 72.0f + 14.0f * l;
        *x = r * wav(u); *y = (4.0f + 1.2f * f->gap) * wav(u + 0.25f);
        r = *x;
        *x = 120.0f + r * wav(a + 0.25f) - *y * wav(a); *y = 120.0f + r * wav(a) + *y * wav(a + 0.25f);
        break;
    }
}

/* short strokes leaning one way and the other, shaking where they are played */
static SMALL void dashes(const Flow *f, f32 in)
{
    int i, j;
    for (i = 0; i < STRANDS; i++)
        for (j = 0; j < 9; j++) {
            f32 l = f->lift[i], x, y, wave = 0.5f + 0.5f * wav(f->flow * 5.0f - (f32)j * 0.111f + (f32)i * 0.09f);
            f32 lean = (i & 1 ? 0.09f : -0.09f) + 0.085f * l * wav(f->t * 5.5f + (f32)(i + j) * 0.13f), h = 7.0f + 4.0f * l;
            path(f, 6, i, ((f32)j + 0.5f) * (1.0f / 9.0f), &x, &y);
            g_beam(x - h * wav(lean + 0.25f), y - h * wav(lean), x + h * wav(lean + 0.25f), y + h * wav(lean), 10.0f + 6.0f * l, 10.0f + 6.0f * l, in * (0.08f + 0.3f * l * wave), in * (0.08f + 0.3f * l * wave), 0.0f);
            g_line(x - h * wav(lean + 0.25f), y - h * wav(lean), x + h * wav(lean + 0.25f), y + h * wav(lean), 2.6f + 2.6f * l * wave, in * (0.32f + 0.22f * wave + 0.46f * l * wave));
        }
}

static SMALL void ensemble_draw(const Vis *vis)
{
    static Flow f;
    f32 xy[2 * PTS], sum = 0.0f, come, lines;
    int i, j, al = vis->algo & 7, was = vis->algo_prev & 7;

    if (vis->fresh) {
        f.power = 0.0f;
        for (i = 0; i < STRANDS; i++) f.lift[i] = 0.0f;
    }
    f.t = vis->t;
    f.gap = 9.0f + 13.0f * vis->k[1];
    f.flow = fractf(f.flow + vis->dt * (0.05f + 0.10f * f.power));
    for (i = 0; i < STRANDS; i++) {
        f32 w = 0.0f;
        f.pop[i] = 0.0f;
        for (j = 0; j < NVOICE; j++)
            if (vis->v[j].on && ((int)vis->v[j].note % STRANDS == i || (int)(vis->v[j].note + 3) % STRANDS == i)) {
                w = maxf(w, vis->v[j].env * minf(1.0f, vis->v[j].age / (0.03f + 1.2f * vis->k[2] * vis->k[2])));
                f.pop[i] = maxf(f.pop[i], 1.0f - 1.6f * vis->v[j].age);
            }
        f.lift[i] += (w - f.lift[i]) * minf(1.0f, vis->dt * (w > f.lift[i] ? 9.0f : 3.5f - 2.5f * vis->k[3]));
        sum += f.lift[i];
    }
    f.power += (minf(1.0f, sum * 0.4f) - f.power) * minf(1.0f, vis->dt * 5.0f);

    come = was == al ? 1.0f : smooth01(vis->algo_t);
    lines = al == 6 ? 1.0f - come : was == 6 ? come : 1.0f;
    if (lines < 1.0f) dashes(&f, 1.0f - lines);
    if (al == 7) {
        g_glow(120.0f, 120.0f, 34.0f + 26.0f * f.power, come * (0.35f + 0.55f * f.power));
        g_disc(120.0f, 120.0f, 6.0f + 5.0f * f.power, come);
    }
    for (i = 0; i < STRANDS && lines > 0.0f; i++) {
        f32 l = f.lift[i], thick = al == 1 ? 1.35f : al == 2 ? 0.75f : 1.0f;
        for (j = 0; j < PTS; j++) {
            f32 u = (f32)j * (1.0f / (f32)(PTS - 1)), x, y;
            path(&f, al, i, u, &x, &y);
            if (come < 1.0f) {                   /* the strands go over from the old run to the new */
                f32 ox, oy;
                path(&f, was, i, u, &ox, &oy);
                x = lerpf(ox, x, come); y = lerpf(oy, y, come);
            }
            xy[2 * j] = x; xy[2 * j + 1] = y;
        }
        if (l > 0.01f || !(al & 1))              /* the long runs go without a halo at rest: it costs */
            g_poly(xy, PTS, 0, thick * (9.0f + 5.0f * l), lines * (0.10f + 0.24f * l) * (al & 1 ? minf(1.0f, 5.0f * l) : 1.0f));
        g_poly(xy, PTS, 0, thick * (1.8f + 2.4f * l), lines * (0.34f + 0.66f * l));
        if (al == 4)                             /* the head of the reed */
            g_line(xy[2 * PTS - 14], xy[2 * PTS - 13], xy[2 * PTS - 4], xy[2 * PTS - 3], 8.0f + 3.0f * l, come * (0.5f + 0.5f * l));
        for (j = 0; j < 3; j++) {                /* the packets */
            f32 at = fractf(f.flow * (f32)((al == 2 ? 4 : 2) + (i & 1)) + (f32)j * 0.333f + (f32)i * 0.19f), s = 4.0f + 6.0f * l * (0.5f + 0.5f * vis->k[0]), a = lines * (0.55f + 0.45f * l), x, y, u;
            int q;
            if (al == 4) { at *= 1.35f; a *= minf(1.0f, (1.35f - at) * 4.0f); }      /* these fly on from the tip */
            u = at * (f32)(PTS - 1);
            q = iclamp((int)u, 0, PTS - 2);
            u -= (f32)q;
            x = lerpf(xy[2 * q], xy[2 * q + 2], u); y = lerpf(xy[2 * q + 1], xy[2 * q + 3], u);
            if (al == 5) { u = fractf(at * 6.0f); y -= come * (6.0f + 18.0f * l) * 4.0f * u * (1.0f - u); }       /* these hop */
            if (l > 0.05f)
                g_glow(x, y, 16.0f, a * 0.7f * l * (0.4f + 0.6f * vis->k[0]));
            g_rect(x - 0.5f * s, y - 0.5f * s, s, s, a);
        }
    }
    if (al == 1) {                               /* the bow */
        f32 x = 120.0f + (10.0f + 34.0f * f.power) * wav(f.flow * 5.0f), a = come * (0.5f + 0.5f * f.power);
        g_line(x - 72.0f, 136.0f, x + 72.0f, 118.0f, 4.0f, a);
        g_line(x - 72.0f, 143.0f, x + 72.0f, 118.0f, 1.6f, a);
        g_rect(x - 78.0f, 133.0f, 10.0f, 13.0f, a);
    }
}


const InstDef inst_ensemble = {
    "ENSEMBLE",
    {120, 150, 255},
    {"BRIGHT", "WIDTH", "SWELL", "FADE"},
    {"STRINGS", "CELLOS", "VIOLINS", "HORNS", "REEDS", "PIZZ", "TREMOLO", "ORBIT"},
    {{50, 60, 35, 50}, 0, {4, 50, 100, 58}, {0, 20, 0, 0}, {6, 5, 40, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.42f,
    ensemble_block, ensemble_note, ensemble_render, ensemble_post, ensemble_draw,
};
