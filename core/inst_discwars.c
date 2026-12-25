/* DISC WARS: the drums of a duel in a neon arena. Every hit is a sine bent by another, with a sweep of noise.
 * RICOCHET lets it bounce: it comes back sooner and sooner, higher and from the other wall. DEREZ breaks it
 * into blocks as it dies. The keys are EIGHT's; the shaker's is a zap and the cowbell's a throw. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

enum { KICK, SNARE, DISCL, DISCM, DISCH, TICK, CLAP, ZAP, THROW, CRASH, OHAT, HAT };      /* the order of the keys, from C */

typedef struct Drum {
    f32 hz, rise, drop, len, gt;                 /* the tone: pitch, octaves it falls (below 0: climbs), s to fall, s to ring, how loud */
    f32 ratio, bend, soft;                       /* what bends it: its pitch, how far in turns, s it lasts */
    f32 gn, hiss, fc, sweep, q;                  /* the noise: how loud, s, its band in Hz, octaves that falls */
    uint8_t high, most;                          /* the top of the noise, not its band; bounces, at most */
} Drum;

static const Drum DRUMS[12] = {
    [KICK] = {52, 2.6f, 0.030f, 0.26f, 1.15f, 1.50f, 0.22f, 0.05f, 0.35f, 0.02f, 1800, 2.0f, 0.8f, 0, 3},
    [SNARE] = {205, 1.3f, 0.020f, 0.10f, 0.75f, 1.71f, 0.40f, 0.06f, 1.0f, 0.13f, 1900, 1.2f, 0.7f, 1, 5},
    [DISCL] = {196, 0.5f, 0.018f, 0.26f, 0.8f, 1.414f, 0.42f, 0.12f, 0.5f, 0.02f, 2600, 1.0f, 1.0f, 0, 6},
    [DISCM] = {294, 0.5f, 0.016f, 0.24f, 0.75f, 1.414f, 0.40f, 0.11f, 0.5f, 0.02f, 3000, 1.0f, 1.0f, 0, 6},
    [DISCH] = {440, 0.5f, 0.014f, 0.22f, 0.7f, 1.414f, 0.38f, 0.10f, 0.5f, 0.02f, 3600, 1.0f, 1.0f, 0, 6},
    [TICK] = {1650, 0.6f, 0.008f, 0.022f, 0.6f, 2.41f, 0.30f, 0.02f, 0.4f, 0.010f, 4200, 0, 1.2f, 0, 4},
    [CLAP] = {0, 0, 0.02f, 0.01f, 0, 1, 0, 0.01f, 2.2f, 0.12f, 1500, 0.8f, 1.8f, 0, 5},
    [ZAP] = {330, 3.6f, 0.045f, 0.12f, 0.75f, 0.50f, 0.25f, 0.10f, 0.3f, 0.04f, 5000, 2.0f, 1.5f, 0, 5},
    [THROW] = {620, -1.3f, 0.140f, 0.16f, 0.45f, 1.01f, 0.30f, 0.30f, 1.6f, 0.15f, 3200, -2.2f, 3.0f, 0, 4},
    [CRASH] = {880, 1.5f, 0.300f, 0.40f, 0.25f, 1.93f, 0.60f, 0.50f, 1.0f, 0.65f, 3400, 1.0f, 0.7f, 1, 4},
    [OHAT] = {0, 0, 0.02f, 0.01f, 0, 1, 0, 0.01f, 1.0f, 0.26f, 7000, 0, 1.4f, 1, 4},
    [HAT] = {0, 0, 0.02f, 0.01f, 0, 1, 0, 0.01f, 1.0f, 0.032f, 7800, 0, 1.4f, 1, 4},
};

typedef struct Kit {
    f32 pitch, len, rise, ratio, bend, hiss, colour, heat;
    f32 step, gap;                               /* a bounce: semitones it climbs, beats to the first */
    int hold;
    f32 gain;
} Kit;

static const Kit KITS[8] = {
    {1.00f, 1.00f, 1.0f, 1.00f, 1.0f, 1.0f, 1.00f, 1.0f, 2.0f, 0.500f, 1, 1.00f},       /* ARENA */
    {1.22f, 0.60f, 1.2f, 1.96f, 0.8f, 0.8f, 1.25f, 1.4f, 5.0f, 0.375f, 1, 1.05f},       /* DUEL */
    {1.50f, 1.40f, 0.6f, 2.83f, 0.5f, 0.6f, 1.40f, 0.6f, 7.0f, 0.750f, 1, 1.05f},       /* NEON */
    {0.90f, 1.00f, 2.2f, 0.50f, 1.6f, 0.9f, 0.90f, 2.6f, -3.0f, 0.375f, 1, 0.90f},      /* BLASTER */
    {2.00f, 1.70f, 0.3f, 2.47f, 0.7f, 0.4f, 1.60f, 0.4f, 12.0f, 0.500f, 1, 1.05f},      /* ICE */
    {0.60f, 2.20f, 1.0f, 0.71f, 1.3f, 0.7f, 0.50f, 1.6f, -2.0f, 0.750f, 1, 1.00f},      /* VOID */
    {1.30f, 1.20f, 0.8f, 3.61f, 1.4f, 0.9f, 1.10f, 4.0f, 3.0f, 0.250f, 1, 1.15f},       /* CHROME */
    {0.84f, 1.30f, 1.6f, 1.33f, 2.4f, 1.1f, 0.70f, 2.0f, -5.0f, 0.500f, 6, 0.90f},      /* MELT */
};

static struct { int algo; f32 tune, dec, ric, rez; } W;
static uint32_t hat_gen;

static void disc_block(const Blk *b)
{
    W.algo = b->algo & 7;
    W.tune = (b->k[0] - 0.5f) * 24.0f;
    W.dec = exp2fx((b->k[1] - 0.5f) * 4.0f);
    W.ric = b->k[2];
    W.rez = b->k[3];
}

static void disc_note(Voice *v, const Blk *b)
{
    int type = v->note % 12, i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0xD15C0001u + v->idx * 7307u;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    v->s[0] = v->s[1] = 0.0f;
    v->s[2] = 0.0f;                              /* the seconds since it last struck */
    v->s[3] = 0.0f;                              /* what the blocks hold */
    v->s[4] = 1.0f;                              /* how hard it struck */
    v->s[5] = 0.0f;                              /* bounces so far */
    v->s[6] = 60.0f / maxf(b->bpm, 30.0f) * KITS[b->algo & 7].gap;      /* s to the next */
    v->s[7] = 1.0f;                              /* the gate that DEREZ shuts */
    v->s[8] = (f32)type;
    v->s[9] = v->s[10] = 0.0f;                   /* what is left of the last strike; the last sample */
    v->s[11] = 1.0f;                             /* where the gate is going */
    v->s[12] = v->s[13] = 1.0f;                  /* the tone and the noise, dying */
    v->u[1] = 0;
    if (type == HAT || type == OHAT) hat_gen++;
    v->u[2] = hat_gen;
    v->pan = type == KICK || type == SNARE ? 0.0f : type == HAT || (type & 1) == 0 ? 0.35f : -0.35f;
}

static void disc_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kit *k = &KITS[W.algo];
    int type = iclamp((int)v->s[8], 0, 11), oct = ((int)v->note - 60 - type) / 12, i, at = (int)v->u[1], bounces = (int)v->s[5];
    const Drum *d = &DRUMS[type];
    int most = W.ric < 0.02f ? 0 : (int)(W.ric * (f32)d->most + 0.99f), hold;
    f32 t = v->s[2], len = W.dec * k->len, hard, ratio, f, f1, fm, isr = b->isr, index, i1, rest = v->s[9], last = v->s[10], drive, comp;
    f32 amp = v->s[12], nse = v->s[13], am, nm, gate = v->s[7], held = v->s[3], lev, ilev, crumb = minf(1.0f, ((f32)at * isr) * 7.0f);
    uint32_t rnd = v->u[0];
    Svf flt;

    if (bounces < most && t >= v->s[6]) {        /* the wall: it strikes again */
        bounces++;
        v->s[4] *= (0.40f + 0.42f * W.ric) * (type == KICK ? 0.75f : 1.0f);
        v->s[6] *= 0.76f;
        t = 0.0f;
        amp = nse = 1.0f;
        rest = last;
        v->ph[0] = v->ph[1] = 0.0f;
        if (type != KICK) v->ph[4] = bounces & 1 ? -0.5f : 0.5f;
    }
    if (bounces) v->pan += (v->ph[4] - v->pan) * 0.12f;
    hard = v->s[4];
    ratio = exp2fx((W.tune + b->bend + (f32)bounces * k->step) * (1.0f / 12.0f) + (f32)oct);
    f = d->hz * k->pitch * ratio * isr;
    fm = d->rise * (d->rise > 0.0f ? k->rise : 1.0f);
    f1 = minf(f * exp2fx(fm * exp2fx(-1.4427f * (t + (f32)n * isr) / d->drop)), 0.4f);
    f = minf(f * exp2fx(fm * exp2fx(-1.4427f * t / d->drop)), 0.4f);
    index = d->bend * k->bend * (0.12f + 0.88f * exp2fx(-1.4427f * t / (d->soft * len)));
    i1 = d->bend * k->bend * (0.12f + 0.88f * exp2fx(-1.4427f * (t + (f32)n * isr) / (d->soft * len)));
    i1 = (i1 - index) / (f32)n;
    f1 = (f1 - f) / (f32)n;
    am = 1.0f - onepole_k(d->len * len, b->sr);
    nm = 1.0f - onepole_k(d->hiss * len, b->sr);
    if (type == OHAT && v->u[2] != hat_gen) {
        nm = 0.994f;                             /* (another hat took its place) */
        most = 0;
    }
    svf_set(&flt, clampf(d->fc * k->colour * sqrtfx(ratio) * exp2fx(d->sweep * (exp2fx(-t * 26.0f) - 0.35f)), 160.0f, 13000.0f), d->q, isr);
    drive = 0.8f + 0.6f * k->heat + 1.5f * W.rez;
    comp = k->gain * 1.2f / (0.5f + 0.5f * drive);
    hold = k->hold + (int)(W.rez * (3.0f + 26.0f * W.rez * crumb));
    lev = 40.0f * exp2fx(-4.0f * W.rez);
    ilev = 1.0f / lev;
    for (i = 0; i < n; i++, at++) {
        f32 x = 0.0f, s, lo, bp;
        if ((at & 255) == 0)                     /* block by block it goes missing, more of it as it dies */
            v->s[11] = rng_f(&rnd) < W.rez * crumb * 0.75f ? 0.0f : 1.0f;
        gate += (v->s[11] - gate) * 0.05f;
        if (d->gt > 0.0f) {
            v->ph[0] = fractf(v->ph[0] + f);
            v->ph[1] = fractf(v->ph[1] + minf(f * d->ratio * k->ratio, 0.45f));
            x = tsin(v->ph[0] + 3.0f + index * tsin(v->ph[1])) * amp * d->gt;
            f += f1;
            index += i1;
        }
        s = noise_s(&rnd);
        SVF_TICK(flt, &v->s[0], s, lo, bp);
        s = d->high ? s - lo - bp * flt.k : bp;
        lo = nse;
        if (type == CLAP && t < 0.03f) {         /* three hands */
            f32 u = t * 100.0f;
            u -= (f32)(int)u;
            lo = (1.0f - u) * (1.0f - u);
            nse = 1.0f;
        }
        x += s * lo * d->gn * k->hiss;
        amp *= am;
        nse *= nm;
        t += isr;
        x = softclip(x * drive * hard) * comp;
        if (hold <= 1 || at % hold == 0)
            held = W.rez > 0.02f ? (f32)ifloor(x * lev + 0.5f) * ilev : x;
        x = held * gate + rest;
        rest *= 0.985f;
        last = x;
        out[i] = x;
    }
    v->s[2] = t;
    v->s[3] = held;
    v->s[5] = (f32)bounces;
    v->s[7] = gate;
    v->s[9] = absf(rest) < 1.0e-6f ? 0.0f : rest;
    v->s[10] = last;
    v->s[12] = amp;
    v->s[13] = nse;
    v->u[0] = rnd;
    v->u[1] = (uint32_t)at;
    if (at > 1800 && bounces >= most && (d->gt <= 0.0f || amp * hard < 7.0e-4f) && nse * hard < 7.0e-4f) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: a hit throws a disc; it bounces from wall to wall, and at the end it goes to pieces. Where
 * it is thrown is the kind's: the arena seen from the stands, two platforms face to face, a neon triangle,
 * a gun under a dome, a crystal of ice, the rim of a hole, a polished bowl, a vat ---- */
#define DISCS 6
#define TAIL 7
#define RIM 24
enum { ARENA, DUEL, NEON, BLASTER, ICE, HOLE, CHROME, MELT };
typedef struct Disc { f32 x, y, vx, vy, life, tx[TAIL], ty[TAIL]; } Disc;

static void spot(int kind, f32 x, f32 y, f32 *sx, f32 *sy, f32 *size)     /* -1..1 each way, on the screen */
{
    f32 d = 1.0f;
    switch (kind) {
    case ARENA:                                  /* the floor, going away */
        d = 1.0f / (1.62f - 0.62f * y);
        *sx = 120.0f + 104.0f * x * d;
        *sy = 28.0f + 170.0f * d;
        break;
    case DUEL:                                   /* from the side: x between the two, y how high it is thrown */
        *sx = 120.0f + 82.0f * x;
        *sy = 136.0f - 74.0f * y * (1.0f - x * x);
        break;
    case HOLE:                                   /* x turns, y how far out: a plate tipped towards you */
        d = 0.35f + 0.65f * y;
        *sx = 120.0f + (14.0f + 94.0f * y) * tsin(x + 0.25f);
        *sy = 124.0f + (6.0f + 48.0f * y) * tsin(x) - 14.0f * y;
        break;
    default:                                     /* straight on */
        *sx = 120.0f + 106.0f * x;
        *sy = 120.0f + 106.0f * y;
    }
    *size = d;
}

/* off a wall whose normal is nx, ny, d away from the middle: 1 as it strikes */
static SMALL int strike(Disc *q, f32 nx, f32 ny, f32 d)
{
    f32 over = q->x * nx + q->y * ny - d, v = q->vx * nx + q->vy * ny;
    if (over < 0.0f) return 0;
    q->x -= over * nx;
    q->y -= over * ny;
    if (v <= 0.0f) return 0;
    q->vx -= 2.0f * v * nx;
    q->vy -= 2.0f * v * ny;
    return 1;
}

/* a closed ring round a middle of the arena, as strokes (a big g_ellipse looks at every pixel inside it) */
static SMALL void oval(f32 cx, f32 cy, f32 rx, f32 ry, f32 w, f32 a)
{
    f32 q[2 * RIM];
    int i;
    for (i = 0; i < RIM; i++) {
        q[2 * i] = cx + rx * tsin((f32)i * (1.0f / RIM) + 0.25f);
        q[2 * i + 1] = cy + ry * tsin((f32)i * (1.0f / RIM));
    }
    g_poly(q, RIM, 1, w, a);
}

/* the place itself. lit: what a disc struck last, 1 and dying away; aim: where the newest note points, -1..1 */
static SMALL void scene(int kind, const Vis *vis, const f32 *lit, f32 aim, f32 hit)
{
    f32 t = vis->t, lv = vis->level, x0, y0, x1, y1, s, e, a;
    int i, j;

    switch (kind) {
    case ARENA:
        g_glow(120.0f, 142.0f, 70.0f + 60.0f * lv, 0.12f + 0.4f * lv);
        for (i = 0; i <= 8; i++) {
            f32 u = 0.25f * (f32)i - 1.0f;
            a = i == 4 ? 0.40f : 0.15f;
            spot(kind, u, -1.0f, &x0, &y0, &s); spot(kind, u, 1.0f, &x1, &y1, &s);
            g_line(x0, y0, x1, y1, 1.2f, a);
            spot(kind, -1.0f, u, &x0, &y0, &s); spot(kind, 1.0f, u, &x1, &y1, &s);
            g_line(x0, y0, x1, y1, 1.2f, a);
        }
        spot(kind, 0.0f, 0.0f, &x0, &y0, &s);
        g_ellipse(x0, y0, 34.0f * s * 1.6f, 15.0f * s * 1.6f, 1.6f, 0.45f);
        for (i = 0; i < 4; i++) {                /* four walls */
            static const int8_t AT[4][4] = {{-1, -1, -1, 1}, {1, -1, 1, 1}, {-1, -1, 1, -1}, {-1, 1, 1, 1}};
            f32 q[8], h = 20.0f;
            spot(kind, (f32)AT[i][0], (f32)AT[i][1], &x0, &y0, &s); spot(kind, (f32)AT[i][2], (f32)AT[i][3], &x1, &y1, &e);
            q[0] = x0; q[1] = y0; q[2] = x1; q[3] = y1; q[4] = x1; q[5] = y1 - h * e; q[6] = x0; q[7] = y0 - h * s;
            if (i < 3) g_fill(q, 4, 0.06f + 0.40f * lit[i]);
            g_line(x0, y0, x1, y1, 1.6f + 1.5f * lit[i], 0.55f + 0.45f * lit[i]);
            if (i < 3) g_line(q[6], q[7], q[4], q[5], 1.4f, 0.35f + 0.65f * lit[i]);
        }
        for (i = 0; i < 2; i++) {                /* the two sides, one far and one near */
            spot(kind, 0.0f, i ? 0.86f : -0.86f, &x0, &y0, &s);
            g_ellipse(x0, y0, 26.0f * s, 7.0f * s, 1.6f, 0.6f);
            g_ellipse(x0, y0, 17.0f * s, 4.5f * s, 0.0f, 0.25f);
        }
        break;
    case DUEL:                                   /* two platforms over nothing, a shield behind each */
        for (i = 0; i < 2; i++) {
            f32 m = i ? 1.0f : -1.0f, q[8];
            x0 = 120.0f + 82.0f * m;
            y0 = 158.0f + 2.5f * tsin(t * 0.2f + 0.5f * (f32)i);
            q[0] = x0 - 24.0f; q[1] = y0 + 3.0f; q[2] = x0 + 24.0f; q[3] = y0 + 3.0f;
            q[4] = x0 + 9.0f; q[5] = 226.0f; q[6] = x0 - 9.0f; q[7] = 226.0f;
            g_fillv(q, 4, y0, 0.30f + 0.3f * lv, 226.0f, 0.0f);
            for (j = 0; j < 3; j++) {            /* what keeps it up runs down */
                s = fractf(t * 0.5f + (f32)j * 0.3333f);
                g_line(x0 - 22.0f + 14.0f * s, y0 + 6.0f + 60.0f * s, x0 + 22.0f - 14.0f * s, y0 + 6.0f + 60.0f * s, 1.4f, 0.55f * (1.0f - s));
            }
            g_ellipse(x0, y0, 28.0f, 7.0f, 0.0f, 0.25f + 0.3f * lit[i]);
            g_ellipse(x0, y0, 28.0f, 7.0f, 1.8f, 0.8f);
            if (lit[i] > 0.03f) g_glow(x0 + 10.0f * m, 132.0f, 34.0f, 0.6f * lit[i]);
            for (j = 0; j < 3; j++)
                g_arc(x0 - 34.0f * m, 130.0f, 50.0f + 6.0f * (f32)j, (i ? 0.0f : 0.5f) - 0.10f, (i ? 0.0f : 0.5f) + 0.10f, 1.6f + 2.0f * lit[i], (0.55f - 0.18f * (f32)j) * (1.0f + lit[i]));
        }
        for (i = 0; i < 8; i++) g_line(120.0f, 40.0f + 22.0f * (f32)i, 120.0f, 48.0f + 22.0f * (f32)i, 1.4f, 0.3f);
        break;
    case NEON:                                   /* tubes, one inside the other; the light jumps from one to the next */
        g_glow(120.0f, 146.0f, 34.0f + 30.0f * lv, 0.08f + 0.5f * lv);
        for (i = 0; i < 4; i++) {
            f32 r = 112.0f - 27.0f * (f32)i;
            int on = (int)(t * 5.0f) % 6 == 3 - i;
            for (j = 0; j < 3; j++) {            /* (side 0 is the floor) */
                s = (f32)j * 0.3333f + 0.0833f; e = s + 0.3333f;
                x0 = 120.0f + r * tsin(s + 0.25f); y0 = 146.0f + r * tsin(s);
                x1 = 120.0f + r * tsin(e + 0.25f); y1 = 146.0f + r * tsin(e);
                a = i ? (on ? 0.6f : 0.16f) + 0.4f * hit : 0.6f + 0.4f * lit[j];
                if (!i) g_line(x0, y0, x1, y1, 9.0f + 7.0f * lit[j], 0.16f + 0.4f * lit[j]);
                g_line(x0, y0, x1, y1, i ? 1.6f : 3.0f, a);
            }
        }
        break;
    case BLASTER:                                /* a gun on the ground, plates overhead */
        for (i = 0; i < 12; i++) {
            s = -0.53f + 0.0467f * (f32)i;
            g_arc(120.0f, 141.0f, 106.0f + 5.0f * lit[i], s, s + 0.037f, 5.0f + 5.0f * lit[i], 0.35f + 0.65f * lit[i]);
        }
        g_line(8.0f, 199.0f, 232.0f, 199.0f, 1.8f, 0.6f);
        s = 0.18f * (hit > 0.02f ? aim : aim + (1.0f - sat(hit * 50.0f)) * 0.5f * tsin(t * 0.09f));
        x0 = tsin(s); y0 = -tsin(s + 0.25f);     /* where it points */
        for (i = 0; i < 6; i++) {                /* its sight */
            e = 44.0f + 14.0f * ((f32)i + fractf(t * 1.5f));
            g_rect(119.0f + e * x0, 187.0f + e * y0, 2.5f, 2.5f, 0.45f);
        }
        e = 32.0f - 9.0f * hit;
        g_line(120.0f, 188.0f, 120.0f + e * x0, 188.0f + e * y0, 10.0f, 0.45f);
        g_line(120.0f, 188.0f, 120.0f + e * x0, 188.0f + e * y0, 4.0f, 1.0f);
        if (hit > 0.05f) g_glow(120.0f + 36.0f * x0, 188.0f + 36.0f * y0, 14.0f + 20.0f * hit, 0.9f * hit);
        g_arc(120.0f, 198.0f, 20.0f, 0.5f, 1.0f, 2.2f, 0.9f);
        g_disc(120.0f, 190.0f, 7.0f, 0.7f);
        break;
    case ICE:                                    /* six arms; a branch grows longer when a disc has been there */
        g_glow(120.0f, 120.0f, 30.0f + 40.0f * lv, 0.12f + 0.5f * lv);
        for (i = 0; i < 6; i++) {
            f32 at = (f32)i * 0.16667f + 0.0833f, dx = tsin(at + 0.25f), dy = tsin(at);
            g_line(120.0f, 120.0f, 120.0f + 104.0f * dx, 120.0f + 104.0f * dy, 2.0f + 2.0f * lit[i], 0.45f + 0.55f * lit[i]);
            for (j = 0; j < 6; j++) {
                static const uint8_t LEAF[3][2] = {{36, 20}, {62, 28}, {86, 14}};
                f32 b = at + (j & 1 ? 0.16667f : -0.16667f), r = LEAF[j >> 1][0], n = LEAF[j >> 1][1] * (0.75f + 0.45f * lit[i]);
                x0 = 120.0f + r * dx; y0 = 120.0f + r * dy;
                g_line(x0, y0, x0 + n * tsin(b + 0.25f), y0 + n * tsin(b), 1.6f, 0.38f + 0.6f * lit[i]);
            }
            e = at + 0.16667f;                   /* the hexagon at the heart */
            g_line(120.0f + 20.0f * dx, 120.0f + 20.0f * dy, 120.0f + 20.0f * tsin(e + 0.25f), 120.0f + 20.0f * tsin(e), 1.8f, 0.7f);
            s = fractf(t * 0.35f) * 1.4f;        /* a gleam goes out along all six */
            if (s < 1.0f) g_disc(120.0f + 104.0f * s * dx, 120.0f + 104.0f * s * dy, 2.6f, 1.0f - s);
        }
        break;
    case HOLE:                                   /* everything goes round it, and in */
        for (i = 0; i < 34; i++) {
            s = 1.0f - fractf((f32)i * 0.618f + t * 0.10f);
            e = (f32)i * 0.137f + 0.45f / (0.25f + s) + t * 0.05f;
            spot(kind, fractf(e), s, &x0, &y0, &a);
            spot(kind, fractf(e - 0.012f - 0.012f / (0.2f + s)), s + 0.03f, &x1, &y1, &a);
            g_line(x0, y0, x1, y1, 0.8f + 1.2f * s, minf(0.75f, (1.05f - s) * 2.0f) * (0.6f + 0.4f * lv));
        }
        oval(120.0f, 110.0f, 108.0f, 54.0f, 1.4f, 0.35f);
        oval(120.0f, 117.0f, 61.0f, 30.0f, 1.2f, 0.22f);
        g_glow(120.0f, 120.0f, 40.0f + 30.0f * lv, 0.35f + 0.5f * maxf(lv, hit));
        g_mode(G_PAINT);
        g_disc(120.0f, 120.0f, 19.0f, 0.0f);
        g_mode(G_MAX);
        g_ring(120.0f, 120.0f, 19.0f, 2.0f + 2.5f * hit, 0.9f);
        break;
    case CHROME:                                 /* a bowl; the light slides round its rim */
        g_ring(120.0f, 120.0f, 107.0f, 9.0f, 0.16f + 0.3f * hit);
        g_ring(120.0f, 120.0f, 102.0f, 1.6f, 0.7f);
        for (i = 0; i < 4; i++) {
            s = 0.5f * (f32)(i & 1) + 0.06f * tsin(t * 0.13f) + 0.60f;
            e = i < 2 ? 0.085f : 0.04f;
            g_arc(120.0f, 120.0f, 107.0f, s - e, s + e, i < 2 ? 5.0f : 8.0f, i < 2 ? 0.5f : 1.0f);
        }
        for (i = 0; i < 12; i++) {               /* studs, each lit by what strikes near it */
            s = (f32)i * 0.0833f;
            g_disc(120.0f + 92.0f * tsin(s + 0.25f), 120.0f + 92.0f * tsin(s), 2.0f + 4.0f * lit[i], 0.4f + 0.6f * lit[i]);
        }
        g_disc(120.0f, 120.0f, 13.0f + 8.0f * lv, 0.20f + 0.5f * lv);
        g_arc(120.0f, 120.0f, 13.0f + 8.0f * lv, 0.55f, 0.75f, 2.4f, 0.9f);
        break;
    case MELT:                                   /* the ceiling drips into the vat */
        for (i = 0; i < 9; i++) {
            f32 n = 10.0f + 24.0f * fractf((f32)i * 0.618f), g = fractf(t * 0.16f + (f32)i * 0.381f);
            x0 = 20.0f + 25.0f * (f32)i;
            n += 14.0f * (g < 0.6f ? g : 1.5f * (1.0f - g)) ;
            g_beam(x0, 8.0f, x0, 8.0f + n, 17.0f, 6.0f, 0.22f, 0.65f, 0.0f);
            g_disc(x0, 8.0f + n, 4.0f, 0.75f);
            if (g > 0.6f && (g - 0.6f) * 700.0f * (g - 0.6f) + n < 148.0f)
                g_ellipse(x0, 8.0f + n + (g - 0.6f) * (g - 0.6f) * 700.0f, 2.4f, 4.0f, 0.0f, 0.8f);
        }
        g_rect(0.0f, 0.0f, 240.0f, 9.0f, 0.22f);
        x0 = -4.0f; y0 = 165.0f;
        for (i = 0; i <= 24; i++) {              /* its face, thrown up where a disc went in */
            x1 = (f32)i * 10.0f;
            s = absf(x1 - 120.0f - 106.0f * aim) * 0.02f;
            y1 = 165.0f + 3.0f * tsin(t * 0.23f + (f32)i * 0.09f) - (2.0f + 26.0f * lit[0]) * (0.25f + lv) * tsin(0.25f + s * 0.9f - 1.6f * (1.0f - lit[0])) * exp2fx(-1.3f * s);
            g_line(x0, y0, x1, y1, 3.0f, 0.75f + 0.25f * lit[0]);
            x0 = x1; y0 = y1;
        }
        for (i = 0; i < 4; i++)
            g_line(0.0f, 184.0f + 13.0f * (f32)i, 240.0f, 184.0f + 13.0f * (f32)i, 5.0f, 0.26f - 0.06f * (f32)i + 0.3f * lit[0] * (1.0f - 0.25f * (f32)i));
        break;
    }
}

static SMALL void disc_draw(const Vis *vis)
{
    static const f32 FLAT[8] = {0.5f, 0.32f, 1.0f, 1.0f, 1.0f, 0.55f, 1.0f, 0.8f};   /* how round a disc is seen */
    static Disc disc[DISCS];
    static f32 lit[12], tick, aim, hit;
    static uint32_t seen[NVOICE];
    static int next, was;
    f32 dt = vis->dt, x0, y0, x1, y1, s, e, over = 0.0f;
    int i, j, shift, kind = vis->algo & 7;

    if (vis->fresh || was != kind) {
        for (i = 0; i < DISCS; i++) disc[i].life = 0.0f;
        for (i = 0; i < 12; i++) lit[i] = 0.0f;
        tick = aim = hit = 0.0f;
        next = 0;
        was = kind;
    }
    if (vis->fresh)
        for (i = 0; i < NVOICE; i++) seen[i] = vis->v[i].serial;
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].serial != seen[i]) {
            Disc *q = &disc[next];
            int d = vis->v[i].note % 12, far = next & 1;
            f32 sp = 1.7f + 1.6f * vis->k[2], at = (f32)d * 0.0833f, side = far ? -1.0f : 1.0f;
            seen[i] = vis->v[i].serial;
            next = (next + 1) % DISCS;
            q->x = q->y = 0.0f;
            q->life = 1.0f;
            hit = 1.0f;
            if (kind != MELT) aim = ((f32)d - 5.5f) * 0.18f;
            switch (kind) {
            case ARENA:
                q->x = ((f32)d - 5.5f) * 0.12f;
                q->y = side * 0.86f;
                q->vx = sp * (d & 1 ? 0.75f : -0.75f) * (0.5f + 0.1f * (f32)(d % 5));
                q->vy = -side * sp;
                break;
            case DUEL: q->x = -0.98f * side; q->y = 0.15f + 0.08f * (f32)d; q->vx = side * sp; q->vy = 0.0f; break;
            case HOLE: q->x = at; q->y = 1.0f; q->vx = 0.16f * sp; q->vy = 0.0f; break;
            case MELT: q->x = ((f32)d - 5.5f) * 0.15f; q->y = -0.95f; q->vx = 0.12f * side; q->vy = 0.3f; break;
            case BLASTER: at = 0.75f + 0.18f * aim; q->x = 0.3f * tsin(at + 0.25f); q->y = 0.64f + 0.3f * tsin(at); goto thrown;
            case ICE: at = (f32)(d % 6) * 0.16667f + 0.0833f; goto thrown;
            case CHROME: q->x = 0.85f * tsin(at + 0.25f); q->y = 0.85f * tsin(at); at += 0.5f + side * (0.05f + 0.011f * (f32)d); goto thrown;
            default: at += 0.02f;
            thrown:
                q->vx = 0.8f * sp * tsin(at + 0.25f);
                q->vy = 0.8f * sp * tsin(at);
            }
            for (j = 0; j < TAIL; j++) { q->tx[j] = q->x; q->ty[j] = q->y; }
        }
    for (i = 0; i < 12; i++) lit[i] = maxf(0.0f, lit[i] - dt * (kind == ICE || kind == MELT ? 1.6f : 3.5f));
    hit *= exp2fx(-dt * 8.0f);
    scene(kind, vis, lit, aim, hit);

    tick += dt * 45.0f;
    shift = tick >= 1.0f;
    if (shift) tick = fractf(tick);
    for (i = 0; i < DISCS; i++) {
        Disc *q = &disc[i];
        f32 r = 12.5f - 4.0f * vis->k[0], lift = kind == ARENA ? 11.0f : 0.0f, flat = FLAT[kind];
        int bent = 0;
        if (q->life <= 0.0f) continue;
        over = dt / (0.45f + 0.9f * vis->k[1] + 0.9f * vis->k[2]);
        q->life -= over;
        if (q->life > 0.22f) {
            f32 far, turn;
            if (kind == HOLE) {
                q->y -= over * 1.28f;
                q->vx += q->vx * dt * 1.4f;
            }
            if (kind == MELT) q->vy += 3.4f * dt;
            q->x += q->vx * dt;
            if (kind != HOLE) q->y += q->vy * dt;
            /* (where on the rim, for the arenas that are round) */
            far = sqrtfx(q->x * q->x + (q->y - (kind == BLASTER ? 0.2f : 0.0f)) * (q->y - (kind == BLASTER ? 0.2f : 0.0f)));
            switch (kind) {
            case ARENA:
                for (j = 0; j < 4; j++)
                    if (strike(q, j == 0 ? -1.0f : j == 1 ? 1.0f : 0.0f, j == 2 ? -1.0f : j == 3 ? 1.0f : 0.0f, 0.93f)) lit[j] = 1.0f;
                break;
            case DUEL:                           /* it comes back the other way about: over, then under */
                for (j = 0; j < 2; j++)
                    if (strike(q, j ? 1.0f : -1.0f, 0.0f, 1.0f)) { lit[j] = 1.0f; q->y *= q->y > 0.0f ? -0.6f : -1.5f; }
                break;
            case NEON:
                for (j = 0; j < 3; j++) {
                    turn = 0.25f + (f32)j * 0.3333f;
                    if (strike(q, tsin(turn + 0.25f), tsin(turn), 0.44f)) lit[j] = 1.0f;
                }
                break;
            case BLASTER:
                strike(q, 0.0f, 1.0f, 0.68f);
                /* fall through */
            case ICE:
            case CHROME:
                if (far > (kind == CHROME ? 0.86f : 0.92f)) {
                    f32 cy = kind == BLASTER ? 0.2f : 0.0f, nx = q->x / far, ny = (q->y - cy) / far;
                    if (strike(q, nx, ny, (kind == CHROME ? 0.86f : 0.92f) + cy * ny)) {
                        f32 best = -2.0f;        /* the plate, the arm or the stud nearest to it */
                        int n = kind == ICE ? 6 : 12, k = 0;
                        for (j = 0; j < n; j++) {
                            turn = kind == BLASTER ? -0.51f + 0.0467f * (f32)j : (f32)j / (f32)n + (kind == ICE ? 0.0833f : 0.0f);
                            turn = nx * tsin(turn + 0.25f) + ny * tsin(turn);
                            if (turn > best) { best = turn; k = j; }
                        }
                        lit[k] = 1.0f;
                        bent = 1;
                    }
                }
                break;
            case MELT:
                if (q->y > 0.36f && q->vy > 0.0f && lit[0] < 0.9f) {
                    aim = q->x;
                    lit[0] = 1.0f;
                    q->vy *= -0.35f - 0.5f * vis->k[2];
                }
                break;
            }
        }
        if (kind == CHROME ? bent : shift) {
            for (j = TAIL - 1; j > 0; j--) { q->tx[j] = q->tx[j - 1]; q->ty[j] = q->ty[j - 1]; }
            q->tx[0] = q->x;
            q->ty[0] = q->y;
        }
        spot(kind, q->x, q->y, &x0, &y0, &s);
        if (q->life > 0.22f) {
            f32 px = x0, py = y0 - lift * s;
            for (j = 0; j < TAIL; j++) {
                spot(kind, q->tx[j], q->ty[j], &x1, &y1, &e);
                y1 -= lift * e;
                g_line(px, py, x1, y1, (kind == CHROME ? 2.4f : 8.0f - (f32)j) * e, (kind == CHROME ? 0.8f : 0.55f) - (kind == CHROME ? 0.1f : 0.07f) * (f32)j);
                px = x1; py = y1;
            }
            if (kind == ARENA) g_ellipse(x0, y0, r * s, 3.0f * s, 0.0f, 0.18f);
            y0 -= lift * s;
            g_glow(x0, y0, 26.0f * s, 0.5f);
            g_ellipse(x0, y0, r * s, r * flat * s, 0.0f, 0.5f);
            g_ellipse(x0, y0, r * s * 1.25f, r * flat * s * 1.25f, 2.6f * s, 1.0f);
        } else {                                 /* to pieces */
            f32 u = 1.0f - q->life * (1.0f / 0.22f), wide = 14.0f + 34.0f * u * (0.5f + vis->k[3]);
            for (j = 0; j < 12; j++) {
                f32 at = (f32)j * 0.0833f + 0.13f * (f32)i, far = 0.4f + 0.6f * fractf((f32)j * 0.618f), size = (5.5f - 4.0f * u) * s;
                g_rect(x0 + wide * s * far * tsin(at), y0 - lift * s + flat * wide * s * far * tsin(at + 0.25f) + 26.0f * u * u, size, size, 1.0f - 0.75f * u);
            }
        }
    }
}

const InstDef inst_discwars = {
    "DISC WARS",
    {255, 165, 30},
    {"TUNE", "DECAY", "RICOCHET", "DEREZ"},
    {"ARENA", "DUEL", "NEON", "BLASTER", "ICE", "VOID", "CHROME", "MELT"},
    {{50, 50, 30, 10}, 0, {0, 50, 100, 75}, {0, 55, 0, 0}, {6, 3, 16, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.55f,
    disc_block, disc_note, disc_render, 0, disc_draw,
};
