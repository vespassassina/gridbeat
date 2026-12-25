/* LIGHTCYCLE: a drone that drives. An octave under the key, for as long as it is held: an engine that turns over
 * at SPEED, cut by a pattern in time with the tempo (GRID). TRAIL is what each pulse leaves behind it, and an
 * answer an octave up, three steps late. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

enum { SAW, PULSE, BENT };

typedef struct Kind {
    uint8_t wave;
    uint16_t steps;                              /* the pattern: sixteen steps, the first the lowest bit */
    f32 cents, over, lvl;                        /* how far apart the two; the wave over them: its pitch, how loud */
    f32 rate, throb;                             /* the engine: its pace against SPEED, how deep it goes */
    f32 cut, q, rev;                             /* the filter in Hz, its ring, octaves the engine moves it */
    f32 heat, air;
    f32 gain;
} Kind;

static const Kind KINDS[8] = {
    {SAW,   0x5B6D, 5.0f, 2.0f, 0.25f, 1.0f, 0.40f, 900,  1.4f, 1.3f, 1.0f, 0.00f, 1.00f},      /* IDLE */
    {PULSE, 0xFFFF, 5.0f, 3.0f, 0.35f, 2.4f, 0.30f, 1500, 2.6f, 1.0f, 2.2f, 0.10f, 0.85f},      /* TURBO */
    {SAW,   0x1111, 3.0f, 1.0f, 0.30f, 0.5f, 0.15f, 1100, 3.2f, 2.0f, 1.0f, 0.00f, 1.10f},      /* PULSE */
    {BENT,  0x7777, 3.0f, 1.5f, 0.30f, 0.6f, 0.25f, 1900, 0.8f, 0.8f, 0.6f, 0.00f, 1.00f},      /* CRUISE */
    {PULSE, 0x4949, 6.0f, 0.5f, 0.45f, 0.4f, 0.50f, 520,  4.5f, 2.2f, 1.2f, 0.35f, 1.15f},      /* TUNNEL */
    {SAW,   0xDDDD, 19.0f, 4.0f, 0.20f, 3.2f, 0.55f, 2300, 1.0f, 0.6f, 0.8f, 0.00f, 0.90f},     /* SWARM */
    {BENT,  0x2525, 5.0f, 5.0f, 0.40f, 1.1f, 0.70f, 2600, 1.8f, 2.0f, 0.5f, 0.00f, 0.95f},      /* ION */
    {PULSE, 0xB6DB, 4.0f, 1.5f, 0.50f, 1.6f, 0.45f, 1300, 3.6f, 1.8f, 4.0f, 0.00f, 1.00f},      /* CHASE */
};

static struct { int algo; f32 rate, sweep, grid, trail, glow, step; } L;

static void cycle_block(const Blk *b)
{
    L.algo = b->algo & 7;
    L.rate = 0.35f * exp2fx(b->k[0] * 5.6f);     /* a third of a turn a second, to seventeen */
    L.sweep = b->k[0];
    L.grid = b->k[1];
    L.trail = b->k[2];
    L.glow = b->k[3];
    L.step = b->bpm * (4.0f / 60.0f);            /* sixteenths a second */
}

static void cycle_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x11C7C1E1u + v->idx * 4099u;
    if (v->env < 0.001f) {
        for (i = 0; i < 4; i++)
            v->ph[i] = fractf(v->r1 * (f32)(i + 1) * 0.37f);
        for (i = 0; i < 8; i++)
            v->s[i] = 0.0f;
        v->s[2] = v->s[3] = 1.0f;                /* the gate, and where it is on its way */
    }
    v->ph[4] = 0.0f;                             /* the engine */
    v->ph[5] = 0.0f;                             /* the pattern, in steps */
    for (i = 0; i < NVOICE; i++) {               /* a note that joins others drives in step with them */
        const Voice *o = &voices[i];
        if (o != v && o->stage && o->gate && o->part == v->part && o->lay == v->lay) {
            v->ph[4] = o->ph[4];
            v->ph[5] = o->ph[5];
            break;
        }
    }
    v->pan *= 0.6f;
}

static void cycle_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[L.algo];
    f32 dt = (f32)n * b->isr, step = 1.0f / (f32)n, pitch = v->pitch + b->bend - 12.0f, f = mtof(pitch) * b->isr, d = k->cents * 0.000289f;
    f32 fa = minf(f * (1.0f - d), 0.2f), fb = minf(f * (1.0f + d), 0.2f), fo, fg = minf(f * 2.0015f, 0.3f), eng, slow, cut, q, drive, comp;
    f32 gate = v->s[2], ghost = v->s[4], amp0 = v->s[5], gh0 = v->s[6], amp1, gh1, tail = 0.030f * exp2fx(5.2f * L.trail), beam;
    f32 p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3], lo, bp;
    int i, at, on, late;
    uint32_t rnd = v->u[0];
    Svf fl;

    v->ph[4] = fractf(v->ph[4] + L.rate * k->rate * dt);
    v->ph[5] += L.step * dt;
    if (!(v->ph[5] < 16.0f)) v->ph[5] = v->ph[5] < 32.0f ? v->ph[5] - 16.0f : 0.0f;
    at = (int)v->ph[5] & 15;
    on = (k->steps >> at & 1) && fractf(v->ph[5]) < 0.62f;       /* (each step is let go before the next) */
    late = (k->steps >> ((at + 13) & 15) & 1) && fractf(v->ph[5]) < 0.4f;
    if (on) gate += (1.0f - gate) * minf(1.0f, dt * 260.0f);
    else gate *= exp2fx(-1.4427f * dt / tail);
    if (late) ghost += (1.0f - ghost) * minf(1.0f, dt * 200.0f);
    else ghost *= exp2fx(-1.4427f * dt / (0.05f + 1.6f * tail));

    eng = 0.5f - 0.5f * tsin(v->ph[4] + 0.25f);
    eng *= eng * (3.0f - 2.0f * eng);            /* it fires, rather than sways */
    slow = tsin(fractf(v->age * (0.043f + 0.11f * L.sweep) + 0.6f + 0.2f * v->r2));
    /* the wave above goes by: its pitch rises and falls, the note itself stays in tune */
    fo = minf(f * k->over * exp2fx((0.002f + 0.016f * L.sweep) * slow), 0.3f);
    beam = 1.0f - 0.92f * L.grid * (1.0f - gate);
    cut = k->cut * exp2fx((L.glow - 0.5f) * 5.0f + k->rev * (eng - 0.5f) + 1.3f * slow + 1.6f * L.grid * (gate - 0.5f) + 0.25f * (pitch - 48.0f) * (1.0f / 12.0f));
    q = 0.7f + (k->q - 0.6f) * (0.5f + 1.7f * L.grid);
    svf_set(&fl, clampf(cut, 260.0f, 12000.0f), q, b->isr);
    amp1 = beam * (1.0f - k->throb * (0.45f + 0.55f * L.sweep) * (1.0f - eng)) * (0.88f + 0.12f * slow);
    gh1 = 0.75f * L.trail * ghost;
    amp1 = (amp1 - amp0) * step;
    gh1 = (gh1 - gh0) * step;
    drive = 1.0f + k->heat * (0.6f + 0.6f * L.glow);
    comp = k->gain * 1.15f / (0.5f + 0.5f * drive) / (0.86f + 0.09f * q);
    for (i = 0; i < n; i++) {
        f32 x, g;
        p0 += fa; if (p0 >= 1.0f) p0 -= 1.0f;
        p1 += fb; if (p1 >= 1.0f) p1 -= 1.0f;
        p2 += fo; if (p2 >= 1.0f) p2 -= 1.0f;
        p3 += fg; if (p3 >= 1.0f) p3 -= 1.0f;
        switch (k->wave) {
        default:
        case SAW: x = 0.42f * (saw_bl(p0, fa) + saw_bl(p1, fb)); break;
        case PULSE: x = 0.34f * (pulse_bl(p0, fa, 0.32f) + pulse_bl(p1, fb, 0.5f)); break;
        case BENT: x = 0.5f * (tsin(p0 + 1.0f + 0.22f * tsin(p0)) + tsin(p1 + 1.0f + 0.16f * tsin(p2))); break;
        }
        x += k->lvl * tsin(p2);
        if (k->air > 0.0f) x += 0.5f * k->air * noise_s(&rnd);
        amp0 += amp1;
        gh0 += gh1;
        g = tsin(p3);
        g = gh0 * (g + 0.4f * g * (1.0f - absf(g)));
        SVF_TICK(fl, &v->s[0], x * amp0 + 0.5f * g, lo, bp);
        x = (lo + 0.22f * bp + 0.35f * g) * drive;
        out[i] = softclip(x) * comp;
    }
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3;
    v->s[2] = gate;
    v->s[4] = ghost;
    v->s[5] = amp0;
    v->s[6] = gh0;
    v->u[0] = rnd;
}

/* ---- the picture: riders of light. They turn only at right angles, and what they leave behind stands as a wall.
 * Where they ride is the kind's: at rest, from close behind, along a square wave, on an endless floor, round the
 * inside of a tunnel, on a map, round a nucleus, one after the other ---- */
#define RIDERS 8
#define BENDS 6
enum { IDLE, TURBO, SQUARES, CRUISE, TUNNEL, SWARM, ION, CHASE };
typedef struct Rider { f32 x, z, to, wait; f32 bx[BENDS], bz[BENDS]; } Rider;     /* bx, bz: its last corners, the newest first */

#define HORIZON 88.0f

static void put(int kind, f32 x, f32 z, f32 h, f32 *sx, f32 *sy)     /* the world on the screen, h above the ground */
{
    if (kind == TUNNEL) {                        /* x goes round, z away */
        f32 r = 118.0f * (1.0f - 0.55f * h) / z;
        *sx = 120.0f + r * tsin(0.5f + 0.21f * x);
        *sy = 120.0f + r * tsin(0.25f + 0.21f * x);
    } else if (kind == CHASE) {                  /* from above a corner */
        *sx = 120.0f + 46.0f * (x - z);
        *sy = 112.0f - 25.0f * (x + z) - 46.0f * h;
    } else {
        *sx = 120.0f + 62.0f * x / z;
        *sy = HORIZON + (118.0f - 62.0f * h) / z;
    }
}

/* a piece of wall: its foot, how far up it goes at each end */
static SMALL void sheet(f32 x0, f32 y0, f32 x1, f32 y1, f32 tx0, f32 ty0, f32 tx1, f32 ty1, f32 w, f32 a)
{
    f32 q[8];
    q[0] = x0; q[1] = y0; q[2] = x1; q[3] = y1; q[4] = tx1; q[5] = ty1; q[6] = tx0; q[7] = ty0;
    g_fill(q, 4, a * 0.42f);
    g_line(tx0, ty0, tx1, ty1, w, a);
    g_line(x0, y0, x1, y1, 1.2f, a * 0.6f);
}

static SMALL void wall(int kind, f32 x0, f32 z0, f32 x1, f32 z1, f32 h, f32 a)
{
    f32 p[8], w = 2.0f, dx, dz;
    int n = kind == TUNNEL && absf(x1 - x0) > 0.05f ? 4 : 1;       /* (round the pipe it is bent) */
    if (kind != CHASE) {
        if (z0 < 0.72f && z1 < 0.72f) return;
        if (z0 < 0.72f) { x0 += (x1 - x0) * (0.72f - z0) / (z1 - z0); z0 = 0.72f; }
        if (z1 < 0.72f) { x1 += (x0 - x1) * (0.72f - z1) / (z0 - z1); z1 = 0.72f; }
        w = 1.4f + 1.4f / minf(z0, z1);
    }
    dx = (x1 - x0) / (f32)n;
    dz = (z1 - z0) / (f32)n;
    for (; n > 0; n--, x0 += dx, z0 += dz) {
        put(kind, x0, z0, 0.0f, &p[0], &p[1]); put(kind, x0 + dx, z0 + dz, 0.0f, &p[2], &p[3]);
        put(kind, x0, z0, h, &p[4], &p[5]); put(kind, x0 + dx, z0 + dz, h, &p[6], &p[7]);
        sheet(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], w, a);
    }
}

/* the machine from behind: two wheels, one behind the other, and a low back */
static SMALL void rear(f32 px, f32 pz, f32 s, f32 on)
{
    g_glow(px, pz - 0.35f * s, 1.5f * s, 0.25f + 0.6f * on);
    g_mode(G_PAINT);
    g_ellipse(px, pz - 0.42f * s, 0.30f * s, 0.44f * s, 0.0f, 0.0f);
    g_mode(G_MAX);
    g_ellipse(px, pz - 0.42f * s, 0.30f * s, 0.44f * s, 0.09f * s + 0.8f, 1.0f);
    g_rect(px - 0.10f * s, pz - 0.42f * s, 0.20f * s, 0.40f * s, 0.9f);
    g_line(px - 0.42f * s, pz - 0.62f * s, px + 0.42f * s, pz - 0.62f * s, 0.10f * s + 0.8f, 0.9f);
}

/* and from the side, going right; s: how big a wheel is, y: the ground */
static SMALL void side(f32 x, f32 y, f32 s, f32 spin)
{
    static const int8_t BACK[12] = {-25, -20, -5, -26, 9, -25, 23, -17, 10, -6, -10, -5};     /* tenths of a wheel */
    f32 q[12];
    int i, j;
    for (i = 0; i < 6; i++) { q[2 * i] = x + 0.1f * s * BACK[2 * i]; q[2 * i + 1] = y + 0.1f * s * BACK[2 * i + 1]; }
    g_fill(q, 6, 0.30f);
    g_poly(q, 6, 1, 0.07f * s + 0.8f, 1.0f);
    g_line(x - 0.7f * s, y - 1.45f * s, x + 0.7f * s, y - 1.45f * s, 0.10f * s + 0.6f, 0.8f);
    for (i = -1; i <= 1; i += 2) {
        f32 cx = x + 1.55f * s * (f32)i, cy = y - s;
        g_mode(G_PAINT);
        g_disc(cx, cy, 1.12f * s, 0.0f);
        g_mode(G_MAX);
        g_ring(cx, cy, s * 0.92f, 0.16f * s + 0.8f, 1.0f);
        if (s > 12.0f) {
            g_ring(cx, cy, s * 0.62f, 1.4f, 0.4f);
            for (j = 0; j < 3; j++)
                g_arc(cx, cy, s * 0.72f, fractf(spin + 0.3333f * (f32)j), fractf(spin + 0.3333f * (f32)j) + 0.12f, 0.12f * s, 0.75f);
        }
        g_disc(cx, cy, 0.2f * s, 0.9f);
    }
}

static SMALL void corner(Rider *r)               /* it turns here */
{
    int j;
    for (j = BENDS - 1; j > 0; j--) { r->bx[j] = r->bx[j - 1]; r->bz[j] = r->bz[j - 1]; }
    r->bx[0] = r->x;
    r->bz[0] = r->z;
}

/* a small one seen from above, heading dx, dy */
static SMALL void small(f32 x, f32 y, f32 dx, f32 dy, f32 s, f32 a)
{
    if (a > 0.5f) g_glow(x, y, 3.2f * s, 0.6f * a);
    g_line(x - dx * s, y - dy * s, x + dx * s, y + dy * s, 0.42f * s, 0.6f + 0.4f * a);
    g_line(x - 0.45f * dx * s, y - 0.45f * dy * s, x + 0.3f * dx * s, y + 0.3f * dy * s, 0.95f * s, 0.6f + 0.4f * a);
}

static void orbit(int i, f32 u, f32 ry, f32 t, f32 *x, f32 *y)
{
    f32 ex = 108.0f * tsin(u + 0.25f), ey = ry * tsin(u), at = (f32)i * 0.16667f + t * 0.012f, c = tsin(at + 0.25f), s = tsin(at);
    *x = 120.0f + ex * c - ey * s;
    *y = 120.0f + ex * s + ey * c;
}

static SMALL void cycle_draw(const Vis *vis)
{
    static Rider rd[RIDERS];
    static f32 roll, on, pace, kick, gx, gz;
    static uint32_t notes;
    static int was;
    const f32 *k = vis->k;
    f32 dt = vis->dt, t = vis->t, env = 0.0f, gap = 1.3f - 0.6f * k[1], far, x0, y0, x1, y1, w, a;
    int i, j, turn = 0, who = (int)(vis->notes % 3), kind = vis->algo & 7;

    if (vis->fresh || was != kind) {
        if (vis->fresh) { on = pace = 0.0f; notes = vis->notes; }
        roll = kick = gx = gz = 0.0f;
        was = kind;
        for (i = 0; i < RIDERS; i++) {
            Rider *r = &rd[i];
            r->x = r->to = (f32)(i % 3 - 1) * (kind == TURBO ? 0.0f : 1.3f);
            r->z = 2.6f + 0.9f * (f32)(i % 3);
            r->wait = 0.8f + 0.5f * (f32)(i % 3);
            if (kind == SWARM) { r->x = 40.0f + 20.0f * (f32)(i * 3 % 9); r->z = 40.0f + 20.0f * (f32)(i * 5 % 9); r->to = (f32)(i & 3); r->wait = 0.0f; }
            if (kind == SQUARES) { r->x = 196.0f - 32.0f * (f32)(i % 3); r->z = 1.0f; }
            if (kind == CHASE) r->x = r->z = r->to = 0.0f;
            for (j = 0; j < BENDS; j++) {
                r->bx[j] = kind == SQUARES ? r->x - 40.0f * (f32)(j + 1) : kind == CHASE ? -0.8f * (f32)((j + 1) >> 1) : r->x;
                r->bz[j] = kind == SWARM ? r->z : kind == CHASE ? -0.8f * (f32)((j + 2) >> 1) : -1.0f - (f32)j;
            }
        }
    }
    if (vis->notes != notes) { notes = vis->notes; turn = 1; kick = 1.0f; }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on) env = maxf(env, vis->v[i].env);
    on += (env - on) * minf(1.0f, dt * 5.0f);
    kick *= exp2fx(-dt * 6.0f);
    pace += ((0.25f + (0.5f + 5.5f * k[0]) * on) - pace) * minf(1.0f, dt * 3.0f);
    roll = fractf(roll + pace * dt / (kind == IDLE ? 1.6f : gap));

    switch (kind) {
    case IDLE:                                   /* one machine, close, going nowhere: its wall burns behind it */
        far = tsin(t * 7.0f) * (0.4f + 0.8f * on);
        g_glow(120.0f, 182.0f, 60.0f + 50.0f * k[3], (0.15f + 0.5f * on) * (0.4f + 0.6f * k[3]));
        for (i = 0; i < 9; i++) {
            a = (0.35f + 0.65f * on) * (1.0f - (f32)i / (3.0f + 10.0f * k[2]));
            if (a < 0.04f) break;
            x0 = 66.0f - 9.0f * (f32)i;
            w = 78.0f + 8.0f * tsin(t * 0.4f - 0.13f * (f32)i) + 90.0f * vis->level * (0.6f + 0.4f * tsin(t * 1.7f - 0.21f * (f32)i));
            sheet(x0, 188.0f, x0 - 7.0f, 188.0f, x0, 188.0f - w, x0 - 7.0f, 188.0f - w, 2.2f, a);
        }
        g_beam(196.0f, 136.0f + far, 240.0f, 142.0f, 6.0f, 52.0f, 0.25f + 0.6f * maxf(on * k[3], kick), 0.0f, 0.0f);
        g_line(0.0f, 189.0f, 240.0f, 189.0f, 1.8f, 0.8f);
        for (i = 0; i < 3 + (int)(k[1] * 5.0f); i++) {      /* the floor comes towards you */
            w = 1.0f + (f32)i;
            g_line(0.0f, 189.0f + 1.2f * w * w + 4.0f * w, 240.0f, 189.0f + 1.2f * w * w + 4.0f * w, 1.2f, 0.32f - 0.03f * w);
        }
        side(126.0f - 5.0f * kick, 188.0f + far, 31.0f, roll);
        break;

    case TURBO: {                                /* flat out, close behind one of them */
        Rider *r = rd;
        g_glow(120.0f, HORIZON, 30.0f + 50.0f * k[3], 0.3f + 0.6f * on);
        for (i = 0; i < 22; i++) {               /* the air */
            f32 at = fractf((f32)i * 0.618f), p = fractf((f32)(i * i) * 0.137f + t * 0.10f + roll);
            w = 16.0f + 150.0f * p * p;
            far = w + (3.0f + 14.0f * pace * (0.4f + 1.2f * k[2])) * (0.15f + p);
            x1 = tsin(at + 0.25f); y1 = tsin(at) * 0.8f;
            g_line(120.0f + w * x1, HORIZON + w * y1, 120.0f + far * x1, HORIZON + far * y1, 0.8f + 1.6f * p, 0.15f + 0.65f * p * (0.4f + 0.6f * on));
        }
        for (i = -1; i <= 1; i += 2) {           /* it runs between two walls */
            wall(CRUISE, (2.2f - 0.7f * k[1]) * (f32)i, 9.0f, (2.2f - 0.7f * k[1]) * (f32)i, 0.73f, 0.6f, 0.45f + 0.55f * on);
            for (j = 0; j < 5; j++) {
                far = 0.75f + 1.1f * ((f32)j + 1.0f - roll);
                put(CRUISE, (2.2f - 0.7f * k[1]) * (f32)i, far, 0.0f, &x0, &y0); put(CRUISE, (2.2f - 0.7f * k[1]) * (f32)i, far, 0.6f, &x1, &y1);
                g_line(x0, y0, x1, y1, 1.0f + 2.0f / far, 0.8f);
            }
        }
        if (turn) r->to = r->to > 0.3f ? -0.8f : r->to < -0.3f ? 0.0f : 0.8f;
        r->x += (r->to + 0.15f * tsin(t * 0.17f) - r->x) * minf(1.0f, dt * 9.0f);
        x0 = 120.0f + 48.0f * r->x;
        y0 = 218.0f + 1.5f * tsin(t * 9.0f) * on;
        for (i = 0; i < 2; i++)                  /* its own light on the ground */
            g_beam(x0, y0 - 6.0f, x0 + (i ? 26.0f : -26.0f), 240.0f, 6.0f, 16.0f, 0.9f * on, 0.1f, 0.0f);
        rear(x0, y0, 78.0f + 6.0f * kick, on * 0.7f);
        for (i = -1; i <= 1; i += 2) g_disc(x0 + 33.0f * (f32)i, y0 - 36.0f, 4.0f + 4.0f * on + 5.0f * kick, 1.0f);
        break;
    }
    case SQUARES:                                /* three square waves, each drawn by its rider */
        for (i = 0; i < 6; i++) {
            x0 = 48.0f * ((f32)i + 1.0f - fractf(gx));
            g_line(x0, 18.0f, x0, 226.0f, 1.2f, 0.08f + 0.18f * k[1]);
        }
        w = (26.0f + 42.0f * pace) * dt;
        gx = fractf(gx + w * (1.0f / 48.0f));
        for (i = 0; i < 3; i++) {
            Rider *r = &rd[i];
            f32 floor_y = 84.0f + 68.0f * (f32)i, amp = 15.0f + 6.0f * on, px = r->x, up;
            for (j = 0; j < BENDS; j++) r->bx[j] -= w;
            if (r->x - r->bx[0] > (30.0f + 9.0f * (f32)i) * (1.5f - 0.8f * k[1]) * (r->z > 0.0f ? 1.3f : 0.7f) || (turn && i == who)) {
                corner(r);
                r->z = -r->z;
            }
            up = r->z;
            g_line(0.0f, floor_y, 240.0f, floor_y, 1.2f, 0.35f);
            for (j = 0; j < BENDS; j++, up = -up) {
                a = (0.45f + 0.55f * on) * (1.0f - (r->x - px) / (70.0f + 200.0f * k[2]));
                if (a < 0.04f || px < 0.0f) break;
                y0 = floor_y - 5.0f - amp - amp * up;
                y1 = floor_y - 5.0f - amp + amp * up;
                x1 = maxf(-4.0f, r->bx[j]);
                sheet(px, floor_y, x1, floor_y, px, y0, x1, y0, 2.6f, a);
                g_line(x1, y0, x1, y1, 2.6f, a);
                px = x1;
            }
            y0 = floor_y - 5.0f - amp - amp * r->z;
            g_glow(r->x, y0 - 8.0f, 20.0f + 14.0f * k[3], 0.2f + 0.5f * on + (i == who ? 0.3f * kick : 0.0f));
            side(r->x, y0 - 1.0f, 8.0f, 0.0f);
        }
        break;

    case SWARM:                                  /* a map of many, from right above */
        for (i = 1; i < 12; i++) {
            a = (i & 1) ? 0.06f + 0.20f * k[1] : 0.20f;
            g_line((f32)i * 20.0f, 20.0f, (f32)i * 20.0f, 220.0f, 1.2f, a);
            g_line(20.0f, (f32)i * 20.0f, 220.0f, (f32)i * 20.0f, 1.2f, a);
        }
        for (i = 0; i < RIDERS; i++) {
            static const int8_t GO[5] = {1, 0, -1, 0, 1};
            Rider *r = &rd[i];
            int d = (int)r->to;
            f32 len = 0.0f, step = (14.0f + 34.0f * pace) * dt;
            if (turn && ((i ^ (int)notes) & 1)) r->wait -= 20.0f * (f32)ifloor(r->wait * 0.05f);     /* at the next crossing, then */
            if (r->wait <= 0.0f) {
                f32 room;
                r->x = 20.0f * (f32)ifloor(r->x * 0.05f + 0.5f);
                r->z = 20.0f * (f32)ifloor(r->z * 0.05f + 0.5f);
                corner(r);
                d = (d + (rng_f(vis->rng) < 0.5f ? 1 : 3)) & 3;
                for (j = 0; j < 2; j++) {
                    room = d == 0 ? 220.0f - r->x : d == 2 ? r->x - 20.0f : d == 1 ? 220.0f - r->z : r->z - 20.0f;
                    if (room > 30.0f) break;
                    d ^= 2;
                }
                r->to = (f32)d;
                r->wait = minf(room, 20.0f * (f32)(1 + (int)(5.0f * rng_f(vis->rng))));
            }
            step = minf(step, r->wait);
            r->wait -= step > 0.0f ? step + 0.0001f : 0.0f;
            r->x += step * GO[d];
            r->z += step * GO[(d + 3) & 3];
            x0 = r->x; y0 = r->z;
            for (j = 0; j < BENDS; j++) {
                a = (0.5f + 0.5f * on) * (1.0f - len / (40.0f + 220.0f * k[2]));
                if (a < 0.04f) break;
                g_line(x0, y0, r->bx[j], r->bz[j], 3.4f, a);
                len += absf(x0 - r->bx[j]) + absf(y0 - r->bz[j]);
                x0 = r->bx[j]; y0 = r->bz[j];
            }
            small(r->x, r->z, GO[d], GO[(d + 3) & 3], 5.5f + 3.0f * kick, maxf(on * (0.4f + 0.6f * k[3]), kick));
        }
        break;

    case ION:                                    /* round and round a nucleus */
        g_glow(120.0f, 120.0f, 26.0f + 40.0f * k[3] + 20.0f * kick, 0.35f + 0.65f * maxf(on, kick));
        for (i = 0; i < 6; i++)
            g_disc(120.0f + (7.0f + 9.0f * kick) * tsin((f32)i * 0.16667f + t * 0.2f), 120.0f + (7.0f + 9.0f * kick) * tsin((f32)i * 0.16667f + t * 0.2f + 0.25f), 4.6f, 0.75f + 0.25f * on);
        for (i = 0; i < 3; i++) {
            Rider *r = &rd[i];
            f32 q[56], ry = 24.0f + 28.0f * k[1], arc = (0.10f + 0.6f * k[2]) * (0.4f + 0.6f * on);
            r->wait = turn && i == who ? 1.0f : r->wait * exp2fx(-dt * 3.0f);
            r->x = fractf(r->x + dt * (0.05f + 0.16f * pace + 1.2f * r->wait) * (1.0f + 0.13f * (f32)i));
            for (j = 0; j < 28; j++) orbit(i, (f32)j * (1.0f / 28.0f), ry, t, &q[2 * j], &q[2 * j + 1]);
            g_poly(q, 28, 1, 1.4f, 0.28f + 0.5f * r->wait);
            orbit(i, r->x, ry, t, &x0, &y0);
            orbit(i, r->x + 0.01f, ry, t, &x1, &y1);
            w = rsqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0) + 0.001f);
            small(x0, y0, (x1 - x0) * w, (y1 - y0) * w, 8.0f, 0.55f + 0.45f * maxf(on, r->wait));
            for (j = 1; j <= 10; j++) {
                orbit(i, r->x - arc * 0.1f * (f32)j, ry, t, &x1, &y1);
                g_line(x0, y0, x1, y1, 6.5f - 0.5f * (f32)j, 0.9f - 0.08f * (f32)j);
                x0 = x1; y0 = y1;
            }
        }
        break;

    case CHASE: {                                /* two after one, down the road it has just made */
        Rider *r = rd;
        f32 step = (0.25f + 0.55f * pace) * dt, sx, sz, len = 0.0f, px, pz, next;
        if (r->to > 0.5f) r->z += step; else r->x += step;
        if (absf(r->x - r->bx[0]) + absf(r->z - r->bz[0]) > (turn ? 0.35f : r->wait)) {
            corner(r);
            r->to = 1.0f - r->to;
            r->wait = 0.8f + 1.1f * rng_f(vis->rng);
        }
        sx = r->x * minf(1.0f, dt * 2.5f);       /* the eye goes after it */
        sz = r->z * minf(1.0f, dt * 2.5f);
        r->x -= sx; r->z -= sz;
        for (j = 0; j < BENDS; j++) { r->bx[j] -= sx; r->bz[j] -= sz; }
        gap *= 1.25f;
        gx = fractf(gx + sx / gap);
        gz = fractf(gz + sz / gap);
        for (i = -2; i <= 3; i++) {
            for (j = 0; j < 2; j++) {        /* (it fades in at the edge) */
                far = ((f32)i - (j ? gz : gx)) * gap;
                a = 1.0f - far * far * (1.0f / 5.8f);
                if (a < 0.04f) continue;
                put(kind, j ? -2.4f : far, j ? far : -2.4f, 0.0f, &x0, &y0); put(kind, j ? 2.4f : far, j ? far : 2.4f, 0.0f, &x1, &y1);
                g_line(x0, y0, x1, y1, 1.2f, a * (0.18f + 0.24f * k[1]));
            }
        }
        next = 0.0f;
        i = 0;
        px = r->x; pz = r->z;
        for (j = 0; j < BENDS; j++) {
            f32 dx = px - r->bx[j], dz = pz - r->bz[j], n = absf(dx) + absf(dz);
            a = (0.5f + 0.5f * on) * (1.0f - len / (2.0f + 6.0f * k[2]));
            if (a > 0.04f) wall(kind, px, pz, r->bx[j], r->bz[j], 0.42f + 0.25f * vis->level, a);
            while (i < 3 && len + n >= next && n > 0.001f) {       /* each of them is somewhere along it */
                w = (next - len) / n;
                put(kind, px - dx * w, pz - dz * w, 0.12f, &x0, &y0);
                small(x0, y0, dx > dz ? 0.88f : -0.88f, -0.48f, i ? 9.0f : 12.0f, (i ? 0.55f : 0.8f) + 0.2f * on * k[3] + (i ? 0.0f : 0.3f * kick));
                i++;
                next += 1.5f - 0.7f * on;
            }
            len += n;
            px = r->bx[j]; pz = r->bz[j];
        }
        break;
    }
    default:                                     /* CRUISE: three on an endless floor. TUNNEL: the same three, inside a pipe */
        g_glow(120.0f, kind == TUNNEL ? 120.0f : HORIZON, 40.0f + 90.0f * k[3] * (kind == TUNNEL ? 0.5f : 1.0f), 0.15f + 0.55f * on * (0.3f + 0.7f * k[3]) + 0.25f * vis->level);
        if (kind == CRUISE) {
            g_mode(G_PAINT);
            g_rect(0.0f, HORIZON, 240.0f, 152.0f, 0.0f);
            g_mode(G_MAX);
            for (i = 0; i < 7; i++) {            /* a far town, as high as the sound */
                f32 h = 5.0f + 16.0f * fractf((f32)(i * 5 + 9) * 0.29f) + 26.0f * vis->level * fractf((f32)i * 0.618f);
                g_rect(24.0f + (f32)i * 29.0f, HORIZON - h, 17.0f, h, 0.16f + 0.18f * on);
            }
            g_line(0.0f, HORIZON, 240.0f, HORIZON, 1.6f, 0.75f);
        }
        for (i = 0; i < 11; i++) {
            far = 0.75f + ((f32)i + 1.0f - roll) * gap;
            a = clampf(0.55f / far, 0.05f, 0.40f) * (0.6f + 0.6f * k[1]);
            put(kind, 0.0f, far, 0.0f, &x0, &y0);
            if (kind == CRUISE) g_line(0.0f, y0, 240.0f, y0, 1.2f, a);
            else {
                f32 q[24];
                for (j = 0; j < 12; j++) put(kind, (f32)j * 0.39683f, far, 0.0f, &q[2 * j], &q[2 * j + 1]);
                g_poly(q, 12, 1, 0.8f + 1.4f / far, a * 1.5f);
            }
        }
        for (i = kind == CRUISE ? -7 : 0; i <= (kind == CRUISE ? 7 : 11); i++) {
            f32 u = kind == CRUISE ? (f32)i * gap : (f32)i * 0.39683f;
            put(kind, u, 9.0f, 0.0f, &x0, &y0); put(kind, u, 0.7f, 0.0f, &x1, &y1);
            g_line(x0, y0, x1, y1, 1.2f, 0.10f + 0.14f * k[1]);
        }
        for (i = 2; i >= 0; i--) {               /* the far one first */
            Rider *r = &rd[i];
            f32 px, pz, h = 0.30f + 0.10f * on, len = 0.0f, s, slide = pace * dt * 1.2f;
            a = 0.45f + 0.55f * on;
            for (j = 0; j < BENDS; j++) r->bz[j] -= pace * dt;
            r->wait -= dt * (0.4f + 1.6f * on);
            if (absf(r->to - r->x) > 0.001f) {   /* across: the floor goes by under it */
                r->z = maxf(1.5f, r->z - pace * dt * 0.8f);
                r->bz[0] = r->z;
                r->x += clampf(r->to - r->x, -slide - 0.01f, slide + 0.01f);
                if (absf(r->to - r->x) <= 0.001f) { r->x = r->to; corner(r); }
            } else {
                r->z += (2.5f + 0.9f * (f32)i + 0.35f * tsin(t * 0.11f + 0.3f * (f32)i) - r->z) * minf(1.0f, dt * 1.6f);
                if (r->wait < 0.0f || (turn && i == who)) {
                    r->wait = 0.7f + 1.6f * rng_f(vis->rng);
                    r->to = clampf(r->x + (rng_f(vis->rng) < 0.5f - 0.2f * r->x ? 1.0f : -1.0f) * (0.6f + 0.8f * rng_f(vis->rng)), -1.9f, 1.9f);
                    corner(r);
                }
            }
            px = r->x;
            pz = r->z;
            for (j = 0; j < BENDS; j++) {        /* its wall, corner by corner, fainter further back */
                w = a * (1.0f - len / (2.2f + 9.0f * k[2]));
                if (w <= 0.03f) break;
                wall(kind, px, pz, r->bx[j], r->bz[j], h, w);
                len += absf(px - r->bx[j]) + absf(pz - r->bz[j]);
                px = r->bx[j];
                pz = r->bz[j];
            }
            if (j == BENDS) wall(kind, px, pz, px, 0.7f, h, a * 0.3f);
            s = 34.0f / r->z;
            put(kind, r->x, r->z, 0.0f, &x0, &y0);
            if (kind == CRUISE) rear(x0, y0, s, on);
            else {                               /* standing on the pipe, its head to the middle */
                f32 nx = -tsin(0.5f + 0.21f * r->x) * s, ny = -tsin(0.25f + 0.21f * r->x) * s;
                g_glow(x0 + 0.4f * nx, y0 + 0.4f * ny, 1.8f * s, 0.3f + 0.6f * on);
                g_line(x0, y0, x0 + 0.95f * nx, y0 + 0.95f * ny, 0.55f * s, 1.0f);
                g_line(x0 + 0.62f * nx - 0.5f * ny, y0 + 0.62f * ny + 0.5f * nx, x0 + 0.62f * nx + 0.5f * ny, y0 + 0.62f * ny - 0.5f * nx, 0.16f * s + 0.8f, 1.0f);
            }
        }
    }
}

const InstDef inst_lightcycle = {
    "LIGHTCYCLE",
    {40, 225, 255},
    {"SPEED", "GRID", "TRAIL", "GLOW"},
    {"IDLE", "TURBO", "PULSE", "CRUISE", "TUNNEL", "SWARM", "ION", "CHASE"},
    {{45, 45, 45, 50}, 0, {30, 50, 100, 60}, {0, 20, 0, 0}, {14, 60, 40, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.38f,
    cycle_block, cycle_note, cycle_render, 0, cycle_draw,
};
