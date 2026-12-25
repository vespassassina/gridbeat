/* CHIP: the drums of an old game console. A four-bit triangle or a pulse, and the hiss of a shift register,
 * moved sixty-odd times a second in sixteen steps of loudness: nothing glides, everything ticks.
 * The keys are EIGHT's. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

enum { KICK, SNARE, TOML, TOMM, TOMH, RIM, CLAP, SHAKE, COW, CYM, OHAT, HAT };      /* the order of the keys, from C */
enum { TRI, PULSE };

typedef struct Drum {
    uint8_t wave;
    f32 hz, fall, drop, len, gt;                 /* the tone: pitch, octaves it falls, s to fall, s to ring, how loud */
    f32 rate, slide, hiss, gn;                   /* the noise: its clock in Hz, octaves that falls, s to ring, how loud */
    uint8_t buzz;                                /* the short register: noise with a pitch */
} Drum;

static const Drum DRUMS[12] = {
    [KICK] = {TRI, 62, 2.9f, 0.032f, 0.150f, 1.00f, 7000, 1.5f, 0.012f, 0.45f, 0},
    [SNARE] = {TRI, 196, 1.2f, 0.030f, 0.065f, 0.75f, 13000, 0.6f, 0.100f, 0.62f, 0},
    [TOML] = {TRI, 104, 1.3f, 0.070f, 0.170f, 1.00f, 5000, 1.0f, 0.016f, 0.3f, 0},
    [TOMM] = {TRI, 156, 1.3f, 0.060f, 0.150f, 1.00f, 6000, 1.0f, 0.014f, 0.3f, 0},
    [TOMH] = {TRI, 233, 1.3f, 0.050f, 0.130f, 1.00f, 7000, 1.0f, 0.012f, 0.3f, 0},
    [RIM] = {PULSE, 1180, 0.5f, 0.01f, 0.016f, 0.55f, 15000, 0, 0.010f, 0.5f, 1},
    [CLAP] = {TRI, 0, 0, 0.01f, 0.01f, 0, 9500, 0.3f, 0.095f, 0.75f, 0},
    [SHAKE] = {TRI, 0, 0, 0.01f, 0.01f, 0, 23000, -0.7f, 0.040f, 0.48f, 0},
    [COW] = {PULSE, 554, 0, 0.01f, 0.110f, 0.50f, 0, 0, 0.01f, 0, 0},
    [CYM] = {TRI, 0, 0, 0.01f, 0.01f, 0, 27000, 1.4f, 0.420f, 0.58f, 0},
    [OHAT] = {TRI, 0, 0, 0.01f, 0.01f, 0, 34000, 0, 0.190f, 0.48f, 0},
    [HAT] = {TRI, 0, 0, 0.01f, 0.01f, 0, 39000, 0, 0.026f, 0.50f, 0},
};

typedef struct Kit {
    f32 pitch, len, fall, rate;
    int8_t wave;                                 /* -1: the drum's own */
    f32 duty;
    uint8_t buzz, ticks, hold;                   /* the short register for all; frames in 1/60 s; samples held */
    int8_t arp[4];                               /* semitones, a tick each */
    f32 gain;
} Kit;

static const Kit KITS[8] = {
    {1.00f, 1.00f, 1.00f, 1.00f, -1, 0.50f, 0, 2, 1, {0, 0, 0, 0}, 1.00f},            /* CART */
    {1.30f, 0.85f, 0.80f, 0.55f, PULSE, 0.50f, 1, 1, 1, {0, 0, 0, 0}, 0.72f},         /* POCKET */
    {1.50f, 1.10f, 1.60f, 0.80f, PULSE, 0.25f, 0, 2, 1, {0, 0, 12, 0}, 0.80f},        /* ARCADE */
    {2.00f, 1.20f, 2.30f, 1.40f, PULSE, 0.12f, 0, 4, 1, {0, 0, 0, 0}, 0.95f},         /* LASER */
    {0.62f, 2.20f, 1.30f, 0.30f, PULSE, 0.40f, 0, 1, 2, {0, 0, -1, 0}, 0.78f},        /* BOSS */
    {2.00f, 1.60f, 0.00f, 1.20f, PULSE, 0.50f, 1, 1, 1, {0, 5, 12, 12}, 0.70f},       /* COIN */
    {1.00f, 1.30f, 1.00f, 0.70f, -1, 0.25f, 0, 3, 5, {0, 19, -5, 7}, 0.95f},          /* GLITCH */
    {2.60f, 0.50f, 0.70f, 1.10f, TRI, 0.50f, 1, 2, 1, {0, 0, 0, 0}, 1.05f},           /* TOY */
};

static struct { int algo; f32 tune, dec, crush, zap; } C;
static uint32_t hat_gen;

static void chip_block(const Blk *b)
{
    C.algo = b->algo & 7;
    C.tune = (b->k[0] - 0.5f) * 24.0f;
    C.dec = exp2fx((b->k[1] - 0.5f) * 4.0f);
    C.crush = b->k[2];
    C.zap = b->k[3];
}

static void chip_note(Voice *v, const Blk *b)
{
    int type = v->note % 12, i;
    (void)b;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    v->s[0] = 0.0f;                              /* what the register says */
    v->s[1] = 0.0f;                              /* what the crush holds */
    v->s[2] = 1.0f;                              /* the choke */
    v->s[3] = v->s[4] = 0.0f;                    /* the round-off at the end */
    v->s[8] = (f32)type;
    v->u[0] = 0x2A5Bu;                           /* (the same start each time: a console's drum is always the same) */
    v->u[1] = 0;
    if (type == HAT || type == OHAT) hat_gen++;
    v->u[2] = hat_gen;
    v->pan = type == KICK || type == SNARE ? 0.0f : type == HAT || (type & 1) == 0 ? 0.3f : -0.3f;
}

static f32 steps16(f32 x) { return (f32)ifloor(x * 15.0f + 0.5f) * (1.0f / 15.0f); }

static void chip_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kit *k = &KITS[C.algo];
    int type = iclamp((int)v->s[8], 0, 11), oct = ((int)v->note - 60 - type) / 12, i, at = (int)v->u[1];
    const Drum *d = &DRUMS[type];
    int tick = (int)(b->sr * (1.0f / 60.0f)) / k->ticks, frame = at / tick, wave = k->wave < 0 ? d->wave : k->wave;
    f32 t = (f32)(frame * tick) * b->isr, len = C.dec * piece_dec(2, type) * k->len, ratio = exp2fx((C.tune + piece_tune(2, type) + b->bend) * (1.0f / 12.0f) + (f32)oct);
    f32 gain = piece_gain(2, type);
    f32 vt = d->gt > 0.0f ? exp2fx(-1.4427f * t / (d->len * len)) : 0.0f, vn, vz, f, fn, fz, lo;
    f32 fall = d->fall * k->fall + 2.2f * C.zap * (d->fall > 0.0f ? 1.0f : 0.0f), semis = (f32)k->arp[frame & 3];
    f32 held = v->s[1], bit = v->s[0], choke = v->s[2], a = v->s[3], levels = 32.0f * exp2fx(-4.2f * C.crush), ilev = 1.0f / levels;
    int hold = k->hold + (int)(C.crush * C.crush * 15.0f), buzz = d->buzz | k->buzz, tap = buzz ? 6 : 1;
    uint32_t reg = v->u[0];

    if (type == COW && !k->arp[1])               /* one wave does for the bell's two: a tick of each */
        semis = frame & 1 ? 7.0f : 0.0f;
    vn = d->gn > 0.0f ? exp2fx(-1.4427f * t / (d->hiss * len)) : 0.0f;
    if (type == CLAP && t < 0.036f)              /* three hands */
        vn = (frame / (k->ticks > 1 ? k->ticks / 2 : 1)) & 1 ? 0.35f : 1.0f;
    if (type == SHAKE)
        vn *= minf(1.0f, 0.4f + t * 40.0f);
    vz = C.zap * exp2fx(-1.4427f * t / (0.045f + 0.05f * C.zap)) * 0.5f;      /* the zap: a beam that falls across the drum */
    vt = steps16(vt) * d->gt;
    vn = steps16(vn) * d->gn;
    vz = steps16(vz);
    f = d->hz * k->pitch * ratio * exp2fx(fall * exp2fx(-1.4427f * t / d->drop) * (0.4f + 0.6f * C.zap + 0.3f) + semis * (1.0f / 12.0f));
    f = minf(f * b->isr, 0.24f);
    fn = minf(d->rate * k->rate * ratio * exp2fx((d->slide + 2.0f * C.zap * (d->slide >= 0.0f ? 1.0f : 0.0f)) * (exp2fx(-t * 22.0f) - (d->slide > 1.2f ? 0.5f : 0.0f))) * b->isr, 1.0f);
    if (buzz) fn = minf(fn, 0.7f);
    fz = minf(420.0f * ratio * exp2fx(3.4f * exp2fx(-t * 30.0f)) * b->isr, 0.24f);
    lo = 0.72f;
    if (type == OHAT && v->u[2] != hat_gen)
        choke *= 0.80f;                          /* (another hat took its place) */
    for (i = 0; i < n; i++, at++) {
        f32 x = 0.0f;
        if (vt > 0.0f) {
            f32 p = v->ph[0] = fractf(v->ph[0] + f), w;
            if (wave == PULSE)
                w = 0.62f * pulse_bl(p, f, k->duty);
            else {
                w = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
                w = ((f32)ifloor((w + 1.0f) * 7.99f) - 7.5f) * (1.0f / 7.5f);
            }
            x += w * vt;
        }
        if (vn > 0.0f) {
            v->ph[1] += fn;
            if (v->ph[1] >= 1.0f) {
                uint32_t up = (reg ^ reg >> tap) & 1u;
                v->ph[1] -= 1.0f;
                reg = reg >> 1 | up << 14;
                bit = reg & 1u ? 1.0f : -1.0f;
            }
            x += bit * vn;
        }
        if (vz > 0.0f) {
            v->ph[2] = fractf(v->ph[2] + fz);
            x += vz * pulse_bl(v->ph[2], fz, 0.25f);
        }
        if (hold <= 1 || at % hold == 0)
            held = (f32)ifloor(x * levels + 0.5f) * ilev;
        a += (held * choke - a) * lo;            /* (the console's own wire takes the edge off) */
        out[i] = 0.9f * k->gain * a * gain;
    }
    v->s[0] = bit;
    v->s[1] = held;
    v->s[2] = choke;
    v->s[3] = a;
    v->u[0] = reg;
    v->u[1] = (uint32_t)at;
    if (at > 2400 && ((vt <= 0.0f && vn <= 0.0f && vz <= 0.0f) || choke < 1.0e-3f) && absf(a) < 7.0e-4f) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: a chip with a face. Twelve wires, one to a drum: a hit runs out along its wire ---- */
static SMALL void chip_draw(const Vis *vis)
{
    static uint32_t seen[NVOICE];
    static f32 run[12], hit[12], jolt, blink;
    static int look;
    f32 dt = vis->dt, px, a;
    int i, j;

    if (vis->fresh) {
        for (i = 0; i < 12; i++) { run[i] = 2.0f; hit[i] = 0.0f; }
        for (i = 0; i < NVOICE; i++) seen[i] = vis->v[i].serial;
        jolt = 0.0f;
        blink = 2.0f;
        look = 0;
    }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].serial != seen[i]) {
            int d = vis->v[i].note % 12;
            seen[i] = vis->v[i].serial;
            run[d] = 0.0f;
            hit[d] = 1.0f;
            jolt = 1.0f;
            look = (d % 3) - 1;
        }
    jolt = maxf(0.0f, jolt - dt * 5.0f);
    blink -= dt;
    if (blink < 0.0f) blink = 1.6f + 2.4f * rng_f(vis->rng);
    for (i = 0; i < 12; i++) {                   /* three wires a side; each goes out, turns a corner and goes on */
        int side = i & 3, lane = i / 4 - 1;
        f32 c = (f32)lane * 26.0f, bend = (f32)lane * 26.0f, sx = side == 0 ? 1.0f : side == 1 ? -1.0f : 0.0f, sy = side == 2 ? 1.0f : side == 3 ? -1.0f : 0.0f;
        f32 p[4][2], out1 = 74.0f + (lane == 0 ? 0.0f : 8.0f), end = 130.0f;
        run[i] = minf(2.0f, run[i] + dt * (2.6f - 1.4f * vis->k[1]));
        hit[i] = maxf(0.0f, hit[i] - dt * 3.0f);
        a = 0.20f + 0.35f * hit[i];
        p[0][0] = 52.0f; p[0][1] = c;
        p[1][0] = out1; p[1][1] = c;
        p[2][0] = out1; p[2][1] = c + bend;
        p[3][0] = end; p[3][1] = c + bend;
#define PX(u, w) (120.0f + sx * (u) + absf(sy) * (w))
#define PY(u, w) (120.0f + sy * (u) + absf(sx) * (w))
        for (j = 0; j < 3; j++)
            if (j != 1 || lane)
                g_line(PX(p[j][0], p[j][1]), PY(p[j][0], p[j][1]), PX(p[j + 1][0], p[j + 1][1]), PY(p[j + 1][0], p[j + 1][1]), 1.6f, a);
        g_rect(PX(55.0f, c) - 5.0f, PY(55.0f, c) - 5.0f, 10.0f, 10.0f, 0.35f + 0.65f * hit[i]);
        g_rect(PX(out1, c + bend) - 3.0f, PY(out1, c + bend) - 3.0f, 6.0f, 6.0f, a + 0.15f);
        for (j = 0; j < 4; j++) {                /* the hit: a train of squares */
            f32 along = 52.0f + run[i] * 100.0f - (f32)j * 9.0f, legs = absf(bend), u, w, s = 8.0f - 1.6f * (f32)j;
            if (along < 52.0f || run[i] >= 2.0f) continue;
            if (along < out1) { u = along; w = c; }
            else if (along < out1 + legs) { u = out1; w = c + (bend < 0.0f ? out1 - along : along - out1); }
            else { u = along - legs; w = c + bend; }
            if (u < end) g_rect(PX(u, w) - 0.5f * s, PY(u, w) - 0.5f * s, s, s, 1.0f - 0.2f * (f32)j);
        }
    }
    /* the chip itself, in front */
    g_mode(G_PAINT);
    g_rect(69.0f, 69.0f, 102.0f, 102.0f, 0.0f);
    g_mode(G_MAX);
    px = jolt * 2.5f * (vis->beat < 0.5f ? 1.0f : -1.0f);
    g_rect(72.0f, 72.0f, 96.0f, 96.0f, 0.10f + 0.12f * jolt);
    g_rect(72.0f, 72.0f, 96.0f, 3.0f, 0.9f);
    g_rect(72.0f, 165.0f, 96.0f, 3.0f, 0.9f);
    g_rect(72.0f, 72.0f, 3.0f, 96.0f, 0.9f);
    g_rect(165.0f, 72.0f, 3.0f, 96.0f, 0.9f);
    for (i = 0; i < 2; i++) {                    /* its eyes: a kit is an expression */
        f32 ex = (i ? 136.0f : 88.0f) + px, h = blink < 0.12f ? 3.0f : 16.0f + 6.0f * jolt, ey = 100.0f - 0.5f * h;
        int mood = vis->algo & 3;
        g_rect(ex, ey, 16.0f, h, 1.0f);
        if (blink >= 0.12f) {
            g_mode(G_PAINT);
            g_rect(ex + 5.0f + 4.0f * (f32)look, ey + 5.0f, 6.0f, 7.0f, 0.0f);
            if (mood == 1) g_rect(ex, ey, 16.0f, 6.0f, 0.0f);
            if (mood == 2) g_rect(i ? ex : ex + 8.0f, ey, 8.0f, 5.0f, 0.0f);
            if (mood == 3) g_rect(ex, ey + h - 6.0f, 16.0f, 6.0f, 0.0f);
            g_mode(G_MAX);
        }
    }
    for (i = 0; i < 12; i++) {                   /* its mouth: what you hear, in big pixels */
        int step = 4 + (int)(4.0f * vis->k[2]);
        f32 y = clampf(vis->scope[(vis->scope_pos + i * 24) % SCOPE_N] * 60.0f, -18.0f, 18.0f);
        y = (f32)(ifloor(y / (f32)step) * step);
        g_rect(84.0f + (f32)i * 6.0f, 138.0f + minf(y, 0.0f), 5.0f, 4.0f + absf(y), 0.75f + 0.25f * jolt);
    }
    if (vis->k[3] > 0.03f && jolt > 0.0f)        /* and the zap */
        for (i = 0; i < 4; i++)
            g_rect(76.0f, 78.0f + fractf(jolt + (f32)i * 0.25f) * 84.0f, 88.0f, 2.0f, jolt * vis->k[3]);
}

const InstDef inst_chip = {
    "CHIP",
    {70, 235, 150},
    {"TUNE", "DECAY", "CRUSH", "ZAP"},
    {"CART", "POCKET", "ARCADE", "LASER", "BOSS", "COIN", "GLITCH", "TOY"},
    {{50, 50, 15, 20}, 0, {0, 50, 100, 75}, {0, 55, 0, 0}, {0, 3, 8, 55}, {0, 3, 1, 60}, {0, 0, 0}},
    0.70f,
    chip_block, chip_note, chip_render, 0, chip_draw,
};
