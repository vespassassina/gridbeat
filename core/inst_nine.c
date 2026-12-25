/* NINE: a club drum machine after the TR-909. The bodies are bent triangles with a hard knock; the metal is
 * two bent sines and a coarse hiss put through six bits, as its memory chips were. The keys are EIGHT's: a
 * drum keeps its key when the machine changes. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

enum { KICK, SNARE, TOML, TOMM, TOMH, RIM, CLAP, SHAKE, COW, CYM, OHAT, HAT };      /* the order of the keys, from C */
enum { LOW, BAND, HIGH };

typedef struct Drum {
    f32 hz, rise, drop, body, gb;                /* the tone: where it lands, octaves above it at first, s to fall, s to ring, how loud */
    f32 ratio, g2;                               /* a second tone over it */
    f32 gn, hiss, fc, q;                         /* the noise: how loud, s to ring, its filter */
    f32 metal;                                   /* how much of that is metal */
    f32 click;
    uint8_t mode;
} Drum;

static const Drum DRUMS[12] = {
    [KICK] = {49, 2.3f, 0.026f, 0.16f, 1.15f, 0, 0,        0.30f, 0.010f, 2800, 0.7f, 0, 0.7f, LOW},
    [SNARE] = {178, 1.1f, 0.014f, 0.048f, 0.75f, 1.79f, 0.5f, 1.20f, 0.065f, 2300, 0.6f, 0, 0.5f, HIGH},
    [TOML] = {88, 1.0f, 0.045f, 0.13f, 0.95f, 1.52f, 0.25f, 0.20f, 0.03f, 1500, 0.7f, 0, 0.4f, LOW},
    [TOMM] = {130, 1.0f, 0.040f, 0.11f, 0.95f, 1.52f, 0.25f, 0.20f, 0.03f, 1900, 0.7f, 0, 0.4f, LOW},
    [TOMH] = {192, 1.0f, 0.035f, 0.09f, 0.95f, 1.52f, 0.25f, 0.20f, 0.03f, 2400, 0.7f, 0, 0.4f, LOW},
    [RIM] = {520, 0.3f, 0.006f, 0.016f, 0.9f, 2.13f, 0.7f, 0.45f, 0.009f, 3400, 1.5f, 0, 0.5f, BAND},
    [CLAP] = {0, 0, 0.02f, 0, 0, 0, 0,                     2.2f, 0.070f, 1250, 1.5f, 0, 0, BAND},
    [SHAKE] = {0, 0, 0.01f, 0, 0, 0, 0,                     1.5f, 0.025f, 5600, 1.3f, 0, 0, BAND},
    [COW] = {562, 0.04f, 0.01f, 0.12f, 0.62f, 1.504f, 1.1f, 0.45f, 0.020f, 2600, 1.6f, 0, 0.4f, BAND},
    [CYM] = {0, 0, 0.03f, 0, 0, 0, 0,                     1.0f, 0.55f, 3900, 0.7f, 0.45f, 0, HIGH},
    [OHAT] = {0, 0, 0.01f, 0, 0, 0, 0,                     0.95f, 0.17f, 6600, 0.9f, 0.6f, 0, HIGH},
    [HAT] = {0, 0, 0.01f, 0, 0, 0, 0,                     1.0f, 0.022f, 7200, 0.9f, 0.6f, 0, HIGH},
};

typedef struct Kit {
    f32 pitch, len, rise, drop;                  /* the tones: pitch, length, how far and how slowly they fall */
    f32 hiss, metal;                             /* the noise's level, the metal's pitch */
    f32 heat, bend, dark;                        /* drive; how far a tone is bent into steel; how much top is taken off */
    int hold;                                    /* samples held */
    f32 gain;
} Kit;

static const Kit KITS[8] = {
    {1.00f, 1.00f, 1.0f, 1.0f, 1.0f, 1.00f, 1.0f, 0.00f, 0.0f, 1, 1.00f},      /* CLUB */
    {0.80f, 1.70f, 1.2f, 1.7f, 0.7f, 0.82f, 1.2f, 0.00f, 0.3f, 1, 1.00f},      /* DEEP */
    {1.06f, 1.10f, 1.5f, 1.2f, 1.2f, 1.08f, 6.0f, 0.00f, 0.0f, 1, 1.25f},      /* HARD */
    {1.16f, 0.42f, 0.8f, 0.7f, 0.9f, 1.15f, 0.7f, 0.00f, 0.0f, 1, 1.10f},      /* DRY */
    {1.32f, 1.25f, 1.7f, 2.4f, 1.3f, 1.30f, 2.4f, 0.05f, 0.0f, 1, 0.90f},      /* RAVE */
    {0.72f, 2.10f, 0.6f, 1.5f, 0.6f, 0.70f, 1.6f, 0.00f, 0.8f, 1, 1.10f},      /* DUB */
    {1.45f, 1.15f, 0.7f, 0.8f, 0.6f, 1.55f, 1.4f, 0.30f, 0.0f, 1, 0.95f},      /* STEEL */
    {0.95f, 0.70f, 2.2f, 0.6f, 1.1f, 0.60f, 1.8f, 0.12f, 0.0f, 7, 0.95f},      /* GLITCH */
};

static struct { int algo; f32 tune, dec, snap, dirt; } N;
static uint32_t hat_gen;

static void nine_block(const Blk *b)
{
    N.algo = b->algo & 7;
    N.tune = (b->k[0] - 0.5f) * 24.0f;
    N.dec = exp2fx((b->k[1] - 0.5f) * 4.0f);
    N.snap = b->k[2];
    N.dirt = b->k[3];
}

static void nine_note(Voice *v, const Blk *b)
{
    static const f32 PAN[12] = {[SNARE] = 0.0f, [TOML] = -0.4f, [TOMM] = -0.05f, [TOMH] = 0.35f, [RIM] = 0.2f, [CLAP] = -0.1f,
                                  [SHAKE] = -0.35f, [COW] = 0.4f, [CYM] = -0.3f, [OHAT] = 0.25f, [HAT] = 0.25f};
    int type = v->note % 12, i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x909FACEu + v->idx * 1409u;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    v->s[0] = v->s[1] = v->s[2] = v->s[3] = 0.0f;
    v->s[4] = v->s[5] = v->s[6] = v->s[7] = 1.0f;          /* the body, the noise, the fall, the snap */
    v->s[8] = (f32)type;
    v->s[9] = 0.0f;                                        /* the coarse hiss */
    v->u[1] = 0;
    if (type == HAT || type == OHAT) hat_gen++;
    v->u[2] = hat_gen;
    v->pan = PAN[type];
}

static void nine_render(Voice *v, const Blk *b, f32 *out, int n)
{
    static const f32 METAL[4] = {3170.0f, 4730.0f, 5490.0f, 7390.0f};
    const Kit *k = &KITS[N.algo];
    int type = iclamp((int)v->s[8], 0, 11), oct = ((int)v->note - 60 - type) / 12, i, at = (int)v->u[1];
    const Drum *d = &DRUMS[type];
    f32 ratio = exp2fx((N.tune + piece_tune(1, type) + b->bend) * (1.0f / 12.0f) + (f32)oct), isr = b->isr, len = N.dec * piece_dec(1, type) * k->len;
    f32 gain = piece_gain(1, type);
    f32 amp = v->s[4], nse = v->s[5], fall = v->s[6], pop = v->s[7], held = v->s[3], dull = v->s[2], hiss = v->s[9];
    f32 am = 1.0f - onepole_k(d->body * len, b->sr), nm = 1.0f - onepole_k(d->hiss * len, b->sr);
    f32 fm = 1.0f - onepole_k(d->drop * k->drop, b->sr), pm = 1.0f - onepole_k(0.0035f, b->sr);
    f32 f0 = d->hz * k->pitch * ratio * isr, rise = d->rise * k->rise * (0.35f + 1.3f * N.snap), inc[4];
    f32 gn = d->gn * k->hiss, click = d->click * (0.2f + 1.5f * N.snap), burst = 0.12f + 1.1f * N.snap;
    f32 drive = 0.8f + 0.55f * k->heat + 11.0f * N.dirt * N.dirt, comp = k->gain * 1.15f / (0.45f + 0.55f * drive);
    f32 bias = 0.22f * N.dirt, bias0 = softclip(bias), dk = 1.0f - 0.82f * k->dark;
    f32 lev = 32.0f - 24.0f * N.dirt, ilev = 1.0f / lev;
    int hold = k->hold + (int)(N.dirt * N.dirt * 4.0f), hand = (int)(0.0105f * b->sr);
    uint32_t rnd = v->u[0];
    Svf flt;

    for (i = 0; i < 4; i++)
        inc[i] = minf(METAL[i] * k->metal * ratio * isr, 0.45f);
    if (type == OHAT && v->u[2] != hat_gen)
        nm = 0.994f;                             /* (another hat took its place) */
    svf_set(&flt, minf(d->fc * (d->metal > 0.0f ? k->metal * ratio : sqrtfx(ratio * k->pitch)), 13000.0f), d->q, isr);
    for (i = 0; i < n; i++, at++) {
        f32 x = 0.0f, s, lo, bp, e = nse;
        if (d->gb > 0.0f) {
            /* it falls in two goes: a knock, then the drop */
            f32 f = minf(f0 * exp2fx(rise * fall * (0.45f + 0.55f * fall)), 0.4f), t;
            v->ph[0] = fractf(v->ph[0] + f);
            if (k->bend > 0.0f) {
                v->ph[1] = fractf(v->ph[1] + minf(f * 2.76f, 0.45f));
                t = tsin(v->ph[0] + 1.0f + k->bend * amp * tsin(v->ph[1]));
            } else
                t = tsin(v->ph[0]);
            t *= 1.18f - 0.30f * t * t;          /* a sine leaning to a triangle */
            if (d->g2 > 0.0f) {
                v->ph[2] = fractf(v->ph[2] + minf(f0 * d->ratio, 0.45f));
                t += d->g2 * tsin(v->ph[2]) * amp;
            }
            x = t * amp * d->gb;
        }
        s = noise_s(&rnd);
        if (at & 1) hiss = s;
        x += pop * (click * 0.5f + burst * 0.30f * s);
        if (d->metal > 0.0f) {
            f32 m;
            v->ph[2] = fractf(v->ph[2] + inc[0]);
            v->ph[3] = fractf(v->ph[3] + inc[1]);
            v->ph[4] = fractf(v->ph[4] + inc[2]);
            v->ph[5] = fractf(v->ph[5] + inc[3]);
            m = 0.5f * (tsin(v->ph[2] + 2.0f + 0.55f * tsin(v->ph[3])) + tsin(v->ph[4] + 2.0f + 0.7f * tsin(v->ph[5])));
            s = (f32)ifloor((d->metal * m + (1.0f - d->metal) * hiss) * lev + 0.5f) * ilev;
        }
        if (type == CLAP) {                      /* four hands, the last the longest */
            if (at == hand || at == 2 * hand || at == 3 * hand) nse = e = 1.0f;
            if (at < 3 * hand) { e *= e; e *= e; e *= e; }
        } else if (type == SHAKE)
            e *= minf(1.0f, (f32)at * 0.0016f);
        SVF_TICK(flt, &v->s[0], s, lo, bp);
        s = d->mode == LOW ? lo : d->mode == BAND ? bp : s - lo - bp * flt.k;
        x += s * e * gn * (1.0f + 1.2f * N.snap * fall);
        amp *= am;
        nse *= nm;
        fall *= fm;
        pop *= pm;
        x = (softclip(x * drive + bias) - bias0) * comp;
        if (hold > 1) {
            if (at % hold == 0) held = x;
            x = held;
        }
        dull += (x - dull) * dk;
        out[i] = dull * gain;
    }
    v->s[2] = dull;
    v->s[3] = held;
    v->s[4] = amp;
    v->s[5] = nse;
    v->s[6] = fall;
    v->s[7] = pop;
    v->s[9] = hiss;
    v->u[0] = rnd;
    v->u[1] = (uint32_t)at;
    if (at > 1800 && (d->gb <= 0.0f || amp < 7.0e-4f) && nse < 7.0e-4f) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: a city at night, a tower to a drum; a hit fills it with light and its roof jumps ---- */
static SMALL void nine_draw(const Vis *vis)
{
    static const uint8_t HIGHS[12] = {9, 4, 7, 5, 6, 8, 3, 7, 4, 10, 5, 8};
    static uint32_t seen[NVOICE];
    static f32 hit[12], up[12], vy[12], thump, tv, drive;
    f32 dt = vis->dt, floor_y = 178.0f;
    int i, r, c;

    if (vis->fresh) {
        for (i = 0; i < 12; i++) hit[i] = up[i] = vy[i] = 0.0f;
        for (i = 0; i < NVOICE; i++) seen[i] = vis->v[i].serial;
        thump = tv = drive = 0.0f;
    }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].serial != seen[i]) {
            int d = vis->v[i].note % 12;
            seen[i] = vis->v[i].serial;
            hit[d] = 0.45f + 0.55f * (f32)vis->v[i].vel * (1.0f / 127.0f);
            vy[d] = 120.0f + 260.0f * vis->k[2];
            if (d == KICK) tv = 9.0f;
        }
    spring(&thump, &tv, 0.0f, 9.0f, dt);
    drive = fractf(drive + dt * 0.6f);
    g_glow(120.0f, floor_y - 8.0f, 96.0f + 60.0f * thump, 0.22f + 0.5f * sat(thump * 3.0f));
    for (i = 0; i < 12; i++) {
        int rows = 3 + (HIGHS[(i + vis->algo * 5) % 12] * 3) / 4, lit;
        f32 x = 13.0f + (f32)i * 18.0f, h = (f32)rows * 11.0f + 6.0f, top, a;
        spring_z(&up[i], &vy[i], 0.0f, 16.0f, 0.35f, dt);
        hit[i] = maxf(0.0f, hit[i] - dt / (0.16f + 0.7f * vis->k[1]));
        h += up[i] * 0.9f;
        top = floor_y - h;
        a = 0.24f + 0.76f * hit[i];
        g_rect(x, top, 15.0f, h, 0.07f + 0.20f * hit[i]);
        g_rect(x, top, 1.6f, h, a);
        g_rect(x + 13.4f, top, 1.6f, h, a);
        g_rect(x, top - 1.0f, 15.0f, 2.0f + 2.0f * hit[i], a);
        if (i % 3 == 0) g_line(x + 7.5f, top - 13.0f, x + 7.5f, top - 2.0f, 1.3f, a);
        lit = (int)(hit[i] * (f32)rows + 0.99f);
        for (r = 0; r < rows; r++)               /* the windows fill from the street up */
            for (c = 0; c < 2; c++) {
                int home = ((i * 7 + r * 5 + c * 3 + vis->algo) % 6) == 0;
                f32 w = r < lit ? 0.95f : home ? 0.40f : 0.0f, jag = vis->k[3] > 0.05f && r < lit ? vis->k[3] * 3.0f * tsin((f32)(r * 5 + i) * 0.37f + vis->t * 9.0f) : 0.0f;
                if (w > 0.0f) g_rect(x + 3.6f + (f32)c * 4.8f + jag, floor_y - 9.0f - (f32)r * 11.0f, 3.2f, 5.0f, w);
            }
        /* the wet street gives it back */
        g_rect(x + 2.0f, floor_y + 5.0f, 11.0f, (4.0f + 30.0f * hit[i]) * (1.0f - 0.3f * vis->k[2]), 0.08f + 0.28f * hit[i]);
    }
    g_line(0.0f, floor_y + 1.5f, 240.0f, floor_y + 1.5f, 2.0f, 0.8f);
    for (i = 0; i < 6; i++) {                    /* and the traffic goes by on the beat */
        f32 x = ((f32)i + drive) * 48.0f - 24.0f;
        g_rect(x, 221.0f, 14.0f + 20.0f * sat(thump * 3.0f), 2.4f, 0.45f + 0.5f * (1.0f - vis->beat));
    }
}

const InstDef inst_nine = {
    "NINE",
    {255, 60, 70},
    {"TUNE", "DECAY", "SNAP", "DIRT"},
    {"CLUB", "DEEP", "HARD", "DRY", "RAVE", "DUB", "STEEL", "GLITCH"},
    {{50, 50, 50, 15}, 0, {0, 50, 100, 75}, {0, 55, 0, 0}, {0, 3, 10, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.55f,
    nine_block, nine_note, nine_render, 0, nine_draw,
};
