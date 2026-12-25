/* EIGHT: a drum machine after the TR-808, every drum made by its own small circuit in code.
 * Every key is a drum, the same twelve in each octave (an octave up is an octave higher). A kind is a
 * kit. A closed hat cuts the open one. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

/* one per key from the lowest, in the order of a TR-808 */
enum { KICK, SNARE, TOML, TOMM, TOMH, RIM, CLAP, SHAKE, COW, CYM, OHAT, HAT };

typedef struct Kit {
    f32 kick, boom, snap;        /* the kick's pitch in Hz, its length in s, how far its pitch falls, in octaves */
    f32 wire, shell;             /* the snare: its noise and its drum */
    f32 metal, len;              /* the metal's pitch, and how long everything rings */
    f32 heat, crush;             /* drive, and samples held */
} Kit;

static const Kit KITS[8] = {
    {50, 0.42f, 1.5f, 0.75f, 0.60f, 1.00f, 1.00f, 0.6f, 1},     /* CLASSIC */
    {41, 0.95f, 1.8f, 0.65f, 0.65f, 0.92f, 1.15f, 1.2f, 1},     /* DEEP */
    {60, 0.17f, 1.6f, 0.80f, 0.45f, 1.18f, 0.50f, 0.5f, 1},     /* TIGHT */
    {47, 0.36f, 2.2f, 0.95f, 0.50f, 1.05f, 0.90f, 3.2f, 1},     /* HARD */
    {55, 0.30f, 1.2f, 0.60f, 0.75f, 0.80f, 0.85f, 1.0f, 5},     /* PIXEL */
    {44, 0.70f, 2.6f, 0.90f, 0.35f, 1.30f, 0.60f, 1.8f, 1},     /* TRAP */
    {52, 0.32f, 0.8f, 0.40f, 0.70f, 0.72f, 0.80f, 0.3f, 1},     /* SOFT */
    {64, 0.26f, 3.4f, 0.50f, 0.90f, 1.45f, 1.10f, 1.0f, 2},     /* ROBOT */
};

/* the six square waves of the hats, the cymbal and (the last two) the cowbell, in Hz */
static const f32 METAL[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};

static struct { int algo; f32 tune, dec, punch, dirt; } E;
static uint32_t hat_gen;

static void eight_block(const Blk *b)
{
    E.algo = b->algo & 7;
    E.tune = (b->k[0] - 0.5f) * 24.0f;
    E.dec = exp2fx((b->k[1] - 0.5f) * 4.0f);
    E.punch = b->k[2];
    E.dirt = b->k[3];
}

static void eight_note(Voice *v, const Blk *b)
{
    int type = v->note % 12, i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x808C0DEu + v->idx * 1201u;
    v->s[8] = (f32)type;
    for (i = 0; i < 4; i++)
        v->s[i] = 0.0f;
    v->s[4] = v->s[5] = v->s[6] = 1.0f;          /* the body, the noise, the fall of the pitch */
    v->s[7] = 0.0f;                              /* what the crush holds */
    v->s[9] = 0.0f;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    v->u[1] = 0;
    if (type == HAT || type == OHAT) hat_gen++;
    v->u[2] = hat_gen;
    v->pan = type == KICK || type == SNARE ? 0.0f : clampf(((f32)type - 5.5f) * 0.09f, -0.5f, 0.5f);
}

static void eight_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kit *k = &KITS[E.algo];
    int type = (int)v->s[8], oct = ((int)v->note - 60 - type) / 12, i, j;
    f32 ratio = exp2fx((E.tune + piece_tune(0, type) + b->bend) * (1.0f / 12.0f) + (f32)oct), isr = b->isr;
    f32 gain = piece_gain(0, type);
    f32 dec = E.dec * piece_dec(0, type), len = dec * k->len, amp = v->s[4], nse = v->s[5], fall = v->s[6], held = v->s[7];
    f32 f0 = 200.0f, f1 = 0.0f, oct_fall = 0.0f, body = 0.3f, hiss = 0.05f, drop = 0.02f, fc = 1000.0f, q = 0.8f, am, nm, fm, lo, bp, x;
    f32 drive = 1.0f + k->heat * 0.7f + 7.0f * E.dirt * E.dirt, comp = 1.0f / (0.5f + 0.5f * drive), gb = 1.0f, gn = 0.0f, click = 0.0f;
    int metal = 0, hold = (int)k->crush + (int)(E.dirt * E.dirt * 5.0f), at = (int)v->u[1];
    uint32_t rnd = v->u[0];
    Svf flt;

    switch (type) {
    default:
    case KICK:
        f0 = k->kick; oct_fall = k->snap * (0.3f + 1.1f * E.punch); body = k->boom * 0.48f * dec; drop = 0.008f;
        gn = 0.10f + 0.35f * E.punch; hiss = 0.006f; fc = 2400.0f; click = 0.25f + 0.6f * E.punch; gb = 1.15f;
        break;
    case RIM:
        f0 = 455.0f; f1 = 1667.0f; body = 0.010f * len; oct_fall = 0.2f; gn = 0.25f; hiss = 0.01f; fc = 3000.0f; gb = 0.9f; click = 0.3f;
        break;
    case SNARE:
        f0 = 182.0f; f1 = 334.0f; body = 0.055f * len; oct_fall = 0.35f + 0.9f * E.punch; drop = 0.015f;
        gb = k->shell; gn = k->wire * 1.5f; hiss = 0.058f * len; fc = 2600.0f; q = 0.7f;
        break;
    case CLAP:
        gb = 0.0f; gn = 2.3f; hiss = 0.070f * len; fc = 1150.0f; q = 1.9f;
        break;
    case TOML: case TOMM: case TOMH:
        f0 = type == TOML ? 92.0f : type == TOMM ? 134.0f : 188.0f;
        body = 0.13f * len; oct_fall = 0.35f + 0.8f * E.punch; drop = 0.03f; gn = 0.14f; hiss = 0.05f; fc = 900.0f; click = 0.15f;
        break;
    case HAT: case OHAT:
        metal = 6; gb = 0.0f; gn = 1.5f; hiss = (type == HAT ? 0.022f : 0.16f) * len; fc = 8800.0f; q = 1.1f;
        break;
    case SHAKE:
        gb = 0.0f; gn = 1.5f; hiss = 0.016f * len; fc = 6200.0f; q = 0.9f;
        break;
    case COW:
        metal = 2; gb = 0.0f; gn = 1.7f; hiss = 0.075f * len; fc = 900.0f; q = 1.6f;
        break;
    case CYM:
        metal = 6; gb = 0.0f; gn = 1.2f; hiss = 0.50f * len; fc = 5200.0f; q = 0.7f;
        break;
    }
    am = 1.0f - onepole_k(body, b->sr);
    nm = 1.0f - onepole_k(hiss, b->sr);
    fm = 1.0f - onepole_k(drop, b->sr);
    if (type == OHAT && v->u[2] != hat_gen)
        nm = 0.995f;                             /* (another hat took its place) */
    svf_set(&flt, minf(fc * (metal == 6 ? k->metal : 1.0f) * (type == SNARE || type == CLAP ? sqrtfx(ratio) : ratio), 14000.0f), q, isr);
    f0 *= ratio * isr;
    f1 *= ratio * isr;
    if (metal) {
        f32 r = ratio * k->metal * isr;
        f0 = r;
    }
    for (i = 0; i < n; i++, at++) {
        x = 0.0f;
        if (gb > 0.0f) {
            v->ph[0] = fractf(v->ph[0] + minf(f0 * exp2fx(oct_fall * fall), 0.4f));
            x = tsin(v->ph[0]);
            if (f1 > 0.0f) {
                v->ph[1] = fractf(v->ph[1] + minf(f1, 0.4f));
                x = 0.65f * x + 0.5f * tsin(v->ph[1]);
            }
            x = x * amp * gb + (at < 40 ? click * (1.0f - (f32)at * 0.025f) : 0.0f);
        }
        if (gn > 0.0f) {
            f32 s = 0.0f, e = nse;
            if (metal) {
                int from = metal == 2 ? 4 : 0;
                for (j = from; j < 6; j++) {
                    v->ph[j] = fractf(v->ph[j] + minf(f0 * METAL[j], 0.45f));
                    s += v->ph[j] < 0.5f ? 0.3f : -0.3f;
                }
                if (metal == 6 && type == CYM) s += 0.25f * noise_s(&rnd);   /* (the hats are all metal) */
            } else
                s = noise_s(&rnd);
            if (type == CLAP) {                  /* three hands early, then the room */
                if (at == 440 || at == 880 || at == 1320) nse = e = 1.0f;
                if (at < 1320) e *= e * e * e;
            }
            SVF_TICK(flt, &v->s[0], s, lo, bp);
            if (type == CLAP || type == COW)
                s = bp;
            else if (type == KICK || type == TOML || type == TOMM || type == TOMH)
                s = lo;
            else
                s = s - lo - bp * flt.k;
            x += s * e * gn;
        }
        amp *= am;
        nse *= nm;
        fall *= fm;
        x = softclip(x * drive) * comp;
        if (hold > 1) {
            if (at % hold == 0) held = x;
            x = held;
        }
        out[i] = x * gain;
    }
    v->s[4] = amp;
    v->s[5] = nse;
    v->s[6] = fall;
    v->s[7] = held;
    v->u[0] = rnd;
    v->u[1] = (uint32_t)at;
    if (at > 1400 && (gb <= 0.0f || amp < 7.0e-4f) && (gn <= 0.0f || nse < 7.0e-4f)) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: twelve creatures, one to a drum; each jumps when its drum is hit ---- */

/* eight rows of a creature, the left half (four bits, the outer pixel first): it is the same on the right */
static const uint8_t CREW[12][8] = {
    {0x3, 0x7, 0xF, 0xD, 0xF, 0xF, 0x6, 0xC}, {0x1, 0x3, 0x7, 0x5, 0x7, 0x2, 0x5, 0xA},
    {0x4, 0x2, 0x7, 0xD, 0xF, 0xB, 0xA, 0x2}, {0x9, 0xB, 0xF, 0xD, 0x7, 0x3, 0x4, 0x8},
    {0x1, 0x7, 0xF, 0xC, 0xF, 0x3, 0x6, 0xC}, {0x3, 0x7, 0x5, 0xF, 0xF, 0x5, 0x8, 0x4},
    {0x8, 0x4, 0x3, 0x5, 0x7, 0x3, 0x2, 0x4}, {0x0, 0x3, 0x7, 0xD, 0xF, 0x7, 0x5, 0x5},
    {0x1, 0x1, 0x3, 0x5, 0x7, 0x7, 0x3, 0x4}, {0x8, 0xC, 0x7, 0x5, 0x7, 0x7, 0x2, 0x3},
    {0x9, 0x5, 0x3, 0xD, 0xF, 0x3, 0x5, 0x9}, {0x1, 0xB, 0xF, 0x5, 0xF, 0x7, 0xA, 0x9},
};

static SMALL void eight_draw(const Vis *vis)
{
    static uint32_t seen[NVOICE];
    static f32 hit[12], up[12], vy[12], thump, tv;
    f32 dt = vis->dt, gap = 0.6f + 1.6f * vis->k[3];
    int i, r, c, step = vis->beat < 0.5f;

    if (vis->fresh) {
        for (i = 0; i < 12; i++)
            hit[i] = up[i] = vy[i] = 0.0f;
        thump = tv = 0.0f;
        for (i = 0; i < NVOICE; i++)
            seen[i] = vis->v[i].serial;
    }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].serial != seen[i]) {
            int d = vis->v[i].note % 12;
            seen[i] = vis->v[i].serial;
            hit[d] = 1.0f;
            vy[d] = -(90.0f + 130.0f * vis->k[2]) * (0.5f + (f32)vis->v[i].vel * (1.0f / 254.0f));
            if (d == KICK) tv = 60.0f + 90.0f * vis->k[2];
        }
    spring(&thump, &tv, 0.0f, 5.0f, dt);
    for (i = 0; i < 12; i++) {
        f32 cx = 39.0f + (f32)(i % 4) * 54.0f, cy = 62.0f + (f32)(i / 4) * 58.0f, px = 4.6f + 1.2f * hit[i], a = 0.42f + 0.58f * hit[i];
        f32 far = 1.0f + 0.012f * thump;
        cx = 120.0f + (cx - 120.0f) * far;
        cy = 120.0f + (cy - 120.0f) * far;
        vy[i] += 760.0f * dt;
        up[i] += vy[i] * dt;
        if (up[i] > 0.0f) { up[i] = 0.0f; vy[i] = 0.0f; }
        hit[i] = maxf(0.0f, hit[i] - dt / (0.18f + 0.5f * vis->k[1]));
        g_rect(cx - 4.0f * px, cy + 24.0f, 8.0f * px, 2.0f, 0.18f + 0.5f * hit[i]);
        for (r = 0; r < 8; r++) {
            int bits = CREW[(i + vis->algo * 5) % 12][r], row = 0, from = -1;
            for (c = 0; c < 4; c++)
                if (bits >> (3 - c) & 1) row |= 1 << c | 1 << (7 - c);
            if (r == 7 && step) row = (row << 1 | row >> 1) & 0xFF & ~0x18;
            for (c = 0; c <= 8; c++) {           /* a run of pixels is one rectangle */
                int on = c < 8 && row >> c & 1;
                if (on && from < 0) from = c;
                if (!on && from >= 0) {
                    g_rect(cx + ((f32)from - 4.0f) * px, cy + ((f32)r - 4.0f) * px + up[i], (f32)(c - from) * px - gap, px - gap, a);
                    from = -1;
                }
            }
        }
    }
}

const InstDef inst_eight = {
    "EIGHT",
    {255, 120, 40},
    {"TUNE", "DECAY", "PUNCH", "DIRT"},
    {"CLASSIC", "DEEP", "TIGHT", "HARD", "PIXEL", "TRAP", "SOFT", "ROBOT"},
    {{50, 50, 50, 10}, 0, {0, 50, 100, 75}, {0, 55, 0, 0}, {0, 3, 12, 45}, {0, 3, 1, 60}, {0, 0, 0}},
    0.55f,
    eight_block, eight_note, eight_render, 0, eight_draw,
};
