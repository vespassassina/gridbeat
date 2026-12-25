/* BLOOM: a pad after Canon's own. Two waves a shade apart, bent by a third that opens slowly after a soft
 * strike, and one high partial that comes and goes. No two notes stand still in the same way. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Kind {
    f32 ratio, bend;                             /* the wave that bends: its pitch, how far */
    f32 body;                                    /* the second wave's pitch */
    f32 top, tlvl;                               /* the high partial, and how loud */
    f32 cents;                                   /* how far the two stand apart */
    f32 rise;                                    /* seconds to come up */
    f32 strike;                                  /* the knock at the start */
    f32 open;                                    /* seconds to open, at BLOOM's middle */
    f32 pulse;                                   /* turns a second it beats at: 0, it only breathes */
    f32 air;
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {1.0f,  0.42f, 1.0f, 3.0f,  0.16f, 5.0f, 0.05f, 0.5f, 0.9f, 0.0f, 0.00f, 0.79f},     /* LOTUS */
    {2.0f,  0.20f, 2.0f, 5.0f,  0.22f, 6.0f, 0.18f, 0.0f, 1.4f, 0.0f, 0.00f, 0.79f},     /* HALO */
    {0.5f,  0.55f, 1.0f, 2.0f,  0.10f, 7.0f, 0.03f, 0.8f, 0.6f, 0.0f, 0.00f, 0.70f},     /* EMBER */
    {3.53f, 0.24f, 1.0f, 7.0f,  0.13f, 4.0f, 0.004f, 1.6f, 1.1f, 0.0f, 0.00f, 0.53f},    /* FROST */
    {1.0f,  0.50f, 1.0f, 4.0f,  0.14f, 5.0f, 0.02f, 0.4f, 0.5f, 5.4f, 0.00f, 0.88f},     /* PULSAR */
    {1.0f,  0.30f, 1.5f, 3.0f,  0.20f, 4.0f, 0.08f, 0.4f, 1.0f, 0.0f, 0.05f, 0.64f},     /* CORAL */
    {1.0f,  0.85f, 1.0f, 2.0f,  0.18f, 9.0f, 0.01f, 1.0f, 0.4f, 0.0f, 0.00f, 0.52f},     /* SOLAR */
    {1.41f, 0.34f, 0.5f, 2.83f, 0.14f, 8.0f, 0.30f, 0.0f, 2.2f, 0.0f, 0.12f, 1.05f},     /* VOID */
};

/* FADE moves the release: the ENV page's, from an eighth of it to eight times. A release the engine forces stays. */
static void fade(Voice *v, f32 k)
{
    if (v->stage == 4 && v->env > 0.0f && v->env_prev > 0.0f) {
        f32 q = 1.0f - v->env / v->env_prev;
        if (q < 0.25f)
            v->env = v->env_prev * (1.0f - minf(0.4f, q * exp2fx((0.5f - k) * 6.0f)));
    }
}

static void bloom_block(const Blk *b) { (void)b; }

static void bloom_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0xB1000001u + v->idx * 7727u;
    if (v->env < 0.001f) {
        v->ph[0] = v->ph[1] = v->ph[3] = 0.0f;
        v->ph[2] = 0.12f * v->r1;
        for (i = 0; i < 4; i++) v->s[i] = 0.0f;
        v->s[5] = v->s[6] = 0.0f;
    }
    v->s[4] = 0.0f;                              /* its own rise */
    v->s[7] = 1.0f;                              /* the strike */
}

static void bloom_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    f32 dt = (f32)n * b->isr, own = b->k[1], move = b->k[2], per = 1.0f / (f32)n, slow = 0.13f + 0.16f * v->r1;
    f32 a = tsin(fractf(v->age * slow * (1.0f + move) + v->r2)), c = tsin(fractf(v->age * slow * 1.37f + v->r1));
    f32 open = 1.0f - exp2fx(-v->age * 1.4427f / (k->open * (0.25f + 1.5f * own)));
    f32 pitch = v->pitch + b->bend + 0.07f * move * a, f, f1, f2, f3, bend, lvl, top, x0, dx, l0, dl, t0, dtp, beat = 1.0f, cents;
    uint32_t rnd = v->u[0];
    int i;

    cents = k->cents * (0.35f + 1.3f * move) * (0.5f / 1200.0f);
    f = minf(mtof(pitch) * b->isr, 0.3f);
    f1 = minf(f * k->ratio, 0.45f);
    f2 = minf(f * k->body * (1.0f + 1.39f * cents), 0.42f);
    f3 = minf(f * k->top, 0.45f);
    f *= 1.0f - 1.39f * cents;
    /* BRIGHT is where the colour stands; BLOOM how much of it is still to come when the note begins */
    bend = k->bend * (0.10f + 1.9f * b->k[0] * b->k[0] + 0.35f * b->k[0]) * VEL_FM(v);
    bend *= 1.0f - own + own * 1.9f * open * exp2fx(0.9f * move * a);
    bend += 0.30f * k->strike * v->s[7] * (0.3f + b->k[0]);
    bend *= clampf(1.5f - 9.0f * f1, 0.0f, 1.0f);
    if (k->pulse > 0.0f)
        beat = 1.0f - (0.30f + 0.55f * move) * (0.5f + 0.5f * tsin(fractf(v->age * k->pulse * (0.7f + 0.6f * move) + 0.25f)));
    v->s[4] += (1.0f - v->s[4]) * minf(1.0f, dt / (k->rise * (0.4f + 1.8f * own) + 0.002f));
    lvl = (v->s[4] + 0.5f * k->strike * v->s[7] * (1.0f - v->s[4])) * (1.0f - 0.45f * move * (0.5f + 0.5f * c)) * beat;
    top = k->tlvl * (0.15f + 1.7f * b->k[0]) * (0.25f + 0.75f * open) * (1.0f + 0.8f * move * c) * (f3 < 0.4f ? 1.0f : 0.0f);
    v->s[7] *= exp2fx(-dt * 9.0f);
    x0 = v->s[0]; dx = (bend - x0) * per; v->s[0] = bend;
    l0 = v->s[1]; dl = (lvl - l0) * per; v->s[1] = lvl;
    t0 = v->s[2]; dtp = (top - t0) * per; v->s[2] = top;
    for (i = 0; i < n; i++) {
        f32 m, x, w;
        v->ph[0] += f; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        v->ph[1] += f1; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        v->ph[2] += f2; if (v->ph[2] >= 1.0f) v->ph[2] -= 1.0f;
        v->ph[3] += f3; if (v->ph[3] >= 1.0f) v->ph[3] -= 1.0f;
        m = x0 * tsin(v->ph[1]);
        x = 0.54f * tsin(v->ph[0] + m) + 0.51f * tsin(v->ph[2] + 0.7f * m) + t0 * tsin(v->ph[3]);
        if (k->air > 0.0f) {
            w = noise_s(&rnd);
            v->s[5] += (w - v->s[5]) * 0.18f;
            v->s[6] += (v->s[5] - v->s[6]) * 0.05f;
            x += 6.0f * k->air * (0.3f + b->k[0]) * (v->s[5] - v->s[6]);
        }
        out[i] = softclip(x * l0 * 1.2f) * k->lvl;
        x0 += dx;
        l0 += dl;
        t0 += dtp;
    }
    v->u[0] = rnd;
    fade(v, b->k[3]);
}

/* ---- the picture: a flower that is a net. Its nodes fold out as the note opens, and pass the light on. Each
 * algorithm is another thing that opens so: a lantern, a fire, a crystal, a lighthouse, a reef, a sun, a hole ---- */
static f32 wave(f32 t) { return tsin(fractf(t)); }

static SMALL void node(f32 x, f32 y, f32 s, f32 a) { g_rect(x - 0.5f * s, y - 0.5f * s, s, s, minf(1.0f, a)); }

static f32 spark[4];                             /* seconds since each of the last four notes */

/* the light a note sends out, as it passes the place r (0 the heart, 3 the rim) */
static SMALL f32 passing(f32 r)
{
    f32 hit = 0.0f;
    int j;
    for (j = 0; j < 4; j++)
        hit = maxf(hit, 1.0f - 3.0f * absf(spark[j] * 3.2f - r));
    return hit;
}

static SMALL void bloom_draw(const Vis *vis)
{
    static f32 wide, spin, flow;
    static uint32_t count;
    f32 want = 0.0f, px[12], py[12], qx[12], qy[12], motion = vis->k[2], bright = vis->k[0], w, lit, gy = 120.0f;
    int i, j, r, n, algo = vis->algo & 7;

    if (vis->fresh) {
        wide = spin = flow = 0.0f;
        for (i = 0; i < 4; i++) spark[i] = 9.0f;
        count = vis->notes;
    }
    if (vis->notes != count) {
        count = vis->notes;
        spark[count & 3u] = 0.0f;
    }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on)
            want = maxf(want, vis->v[i].env * (1.0f - 0.7f * exp2fx(-vis->v[i].age * (2.6f - 2.0f * vis->k[1]))));
    wide += (want - wide) * minf(1.0f, vis->dt * 4.0f);
    w = wide * smooth01(vis->algo_t);            /* (a new algorithm opens from the bud) */
    spin = fractf(spin + vis->dt * (0.010f + 0.05f * motion * wide));
    flow += vis->dt * (0.06f + (0.14f + 0.36f * motion) * wide);
    if (flow > 1000.0f) flow -= 1000.0f;
    lit = 0.30f + 0.70f * w;
    if (algo == 2) gy = 196.0f;
    if (algo == 5) gy = 150.0f;
    g_glow(120.0f, gy, 34.0f + (algo == 2 ? 44.0f : 74.0f) * w, 0.10f + (0.15f + 0.45f * bright) * w);

    switch (algo) {
    default:                                     /* LOTUS: four rings of nodes, each held to the one inside it */
        n = 6;
        for (r = 0; r < 4; r++) {
            f32 rad = 16.0f + (f32)r * (7.0f + 19.0f * w), a = lit * (1.0f - 0.13f * (f32)r), hit = passing((f32)r);
            f32 turn = spin * (r & 1 ? -1.0f : 1.0f) + 0.5f * (f32)r / (f32)n;
            for (i = 0; i < n; i++) {
                f32 t = turn + (f32)i / (f32)n, rr = rad * (1.0f + 0.13f * motion * w * wave(vis->t * 0.23f + 0.29f * (f32)i + 0.17f * (f32)r));
                qx[i] = 120.0f + rr * wave(t);
                qy[i] = 120.0f - rr * wave(t + 0.25f);
                if (r) {
                    int in = (r & 1) ? i : (i + n - 1) % n;
                    g_line(px[i], py[i], qx[i], qy[i], 1.4f + 1.4f * hit, a * (0.35f + 0.65f * hit));
                    g_line(px[(in + 1) % n], py[(in + 1) % n], qx[i], qy[i], 1.4f, a * 0.45f);
                }
                node(qx[i], qy[i], 4.0f + 2.2f * (f32)r * (0.4f + 0.6f * w) + 4.0f * hit, a * 0.85f + hit);
            }
            for (i = 0; i < n; i++) { px[i] = qx[i]; py[i] = qy[i]; }
        }
        break;
    case 1:                                      /* HALO: five hoops one over the other, drawn apart like a paper lantern */
        n = 10;
        for (r = 0; r < 5; r++) {
            f32 far = (f32)(r - 2), hit = passing(1.5f * absf(far)), rad = (34.0f + 48.0f * w) * (1.0f - 0.11f * far * far);
            f32 y = 120.0f + far * (3.0f + 29.0f * w) + 4.0f * motion * w * wave(vis->t * 0.21f + 0.2f * (f32)r);
            for (i = 0; i < n; i++) {
                f32 t = spin * (r & 1 ? -2.0f : 2.0f) + (f32)i * 0.1f, near = 0.5f + 0.5f * wave(t + 0.25f);
                qx[i] = 120.0f + rad * wave(t);
                qy[i] = y + rad * 0.20f * wave(t + 0.25f);
                node(qx[i], qy[i], 3.0f + (2.0f + 3.0f * w) * near + 3.0f * hit, lit * (0.25f + 0.65f * near) + hit * near);
            }
            for (i = 0; i < n; i++)
                g_line(qx[i], qy[i], qx[(i + 1) % n], qy[(i + 1) % n], 1.4f + hit, lit * (0.30f + 0.5f * hit));
        }
        break;
    case 2:                                      /* EMBER: coals, and the sparks that rise from them */
        for (i = 0; i < 9; i++) {
            f32 x = 120.0f + (13.0f + 4.0f * w) * (f32)(i - 4), y = i & 1 ? 200.0f - 3.0f * w : 214.0f;
            f32 heat = 0.5f + 0.5f * wave(flow * 1.3f + 0.37f * (f32)(i * i));
            if (i) g_line(px[0], py[0], x, y, 1.6f, lit * 0.45f);
            node(x, y, 9.0f + 5.0f * heat * w + 3.0f * passing(0.3f), lit * (0.45f + 0.55f * heat));
            px[0] = x; py[0] = y;
        }
        for (i = 0; i < 18; i++) {
            f32 u = fractf(flow * (0.9f + 0.13f * (f32)(i % 5)) + 0.381966f * (f32)i), side = wave(0.2887f * (f32)i), hit = passing(3.0f * u);
            f32 x = 120.0f + side * (34.0f + (10.0f + 30.0f * w) * u) + (4.0f + 14.0f * motion * w) * u * wave(vis->t * 0.31f + 0.17f * (f32)i + u);
            f32 y = 192.0f - u * (46.0f + 124.0f * w), s = (3.0f + 6.0f * w) * (1.0f - 0.6f * u) + 3.0f * hit;
            node(x, y, s, lit * (1.0f - u) + hit);
            g_line(x, y + s, x - 3.0f * side, y + s + (4.0f + 16.0f * w) * (1.0f - u), 1.4f, lit * 0.5f * (1.0f - u));
        }
        break;
    case 3:                                      /* FROST: six arms that grow, and grow arms of their own */
        for (i = 0; i < 6; i++) {
            f32 t = (f32)i * (1.0f / 6.0f) + 0.15f * spin, sx = wave(t), sy = -wave(t + 0.25f), len = 26.0f + 78.0f * w;
            g_line(120.0f + 10.0f * sx, 120.0f + 10.0f * sy, 120.0f + len * sx, 120.0f + len * sy, 2.0f + w, lit * 0.8f);
            for (r = 1; r < 4; r++) {
                f32 at = len * (0.16f + 0.27f * (f32)r), x = 120.0f + at * sx, y = 120.0f + at * sy, hit = passing((f32)r);
                f32 out = len * (r == 2 ? 0.30f : r == 1 ? 0.19f : 0.13f) * (1.0f + 0.35f * motion * w * wave(vis->t * 0.2f + 0.33f * (f32)r));
                for (j = -1; j <= 1; j += 2) {
                    f32 bt = t + (f32)j * (1.0f / 6.0f), ex = x + out * wave(bt), ey = y - out * wave(bt + 0.25f);
                    g_line(x, y, ex, ey, 1.6f + hit, lit * (0.50f + 0.5f * hit));
                    if (r == 2) node(ex, ey, 3.0f + 3.0f * w, lit * 0.7f + hit);
                }
                node(x, y, 3.0f + 3.0f * w + 4.0f * hit, lit * 0.85f + hit);
            }
        }
        break;
    case 4: {                                    /* PULSAR: two beams that sweep, and rings sent off at its beat */
        f32 t = flow * 0.8f, sx = wave(t), sy = -wave(t + 0.25f), far = 38.0f + 66.0f * w, beat = 0.5f + 0.5f * wave(flow * 4.0f);
        for (j = -1; j <= 1; j += 2) {
            f32 s = (f32)j;
            g_beam(120.0f + 10.0f * s * sx, 120.0f + 10.0f * s * sy, 120.0f + far * s * sx, 120.0f + far * s * sy, 5.0f, 12.0f + 22.0f * w, lit, 0.15f * lit, 0.6f);
            node(120.0f + far * s * sx, 120.0f + far * s * sy, 5.0f + 6.0f * w, lit);
        }
        for (r = 0; r < 3; r++) {
            f32 u = fractf(flow + (f32)r * (1.0f / 3.0f)), rad = 16.0f + (20.0f + 66.0f * w) * u, hit = passing(3.0f * u);
            for (i = 0; i < 8; i++)
                node(120.0f + rad * wave(0.125f * (f32)i + 0.0625f * (f32)r), 120.0f + rad * wave(0.125f * (f32)i + 0.0625f * (f32)r + 0.25f), 2.5f + 3.5f * w + 3.0f * hit, (lit + hit) * (1.0f - u));
        }
        g_disc(120.0f, 120.0f, 6.0f + (3.0f + 5.0f * beat) * w, 0.5f + 0.5f * w);
        break;
    }
    case 5: {                                    /* CORAL: it branches up from the bed, and sways */
        f32 tip[12];
        px[0] = 120.0f; py[0] = 216.0f; tip[0] = 0.0f;
        for (r = 0, n = 1; r < 4; r++) {
            f32 len = (r == 0 ? 22.0f : 17.0f) + (r == 0 ? 16.0f : 29.0f - 3.0f * (f32)r) * w, open = (0.055f + 0.055f * w) * (r == 1 ? 1.5f : 1.0f), hit = passing((f32)r);
            int kids = r == 0 ? 1 : r == 1 ? 3 : 2;
            f32 nt[12];
            for (i = 0; i < n * kids; i++) {
                int from = i / kids;
                f32 t = tip[from] + open * ((f32)(i % kids) - 0.5f * (f32)(kids - 1)) + (0.006f + 0.022f * motion * w) * wave(vis->t * 0.17f - 0.12f * (f32)r + 0.05f * (f32)i);
                qx[i] = px[from] + len * wave(t);
                qy[i] = py[from] - len * wave(t + 0.25f);
                nt[i] = t;
                g_line(px[from], py[from], qx[i], qy[i], 5.5f - 1.3f * (f32)r + 1.5f * hit, minf(1.0f, lit * (0.75f - 0.10f * (f32)r) + 0.5f * hit));
                node(qx[i], qy[i], 4.0f + (r == 3 ? 5.0f * w : 1.0f) + 3.0f * hit, lit * 0.95f + hit);
            }
            n *= kids;
            for (i = 0; i < n; i++) { px[i] = qx[i]; py[i] = qy[i]; tip[i] = nt[i]; }
        }
        g_line(66.0f, 218.0f, 174.0f, 218.0f, 3.0f, 0.25f + 0.35f * w);
        break;
    }
    case 6:                                      /* SOLAR: a disc, its rays never the same length, a node thrown off each */
        g_disc(120.0f, 120.0f, 18.0f + 16.0f * w, 0.30f + 0.45f * w);
        for (i = 0; i < 14; i++) {
            f32 t = spin + (f32)i * (1.0f / 14.0f), base = 22.0f + 18.0f * w, lick = 0.5f + 0.5f * wave(flow * 1.1f + 0.381966f * (f32)i), tri[6], hit = passing(3.0f);
            f32 tall = base + (i & 1 ? 5.0f : 11.0f) + w * ((i & 1 ? 8.0f : 22.0f) + (8.0f + 20.0f * motion) * lick);
            tri[0] = 120.0f + base * wave(t - 0.026f); tri[1] = 120.0f - base * wave(t + 0.224f);
            tri[2] = 120.0f + base * wave(t + 0.026f); tri[3] = 120.0f - base * wave(t + 0.276f);
            tri[4] = 120.0f + tall * wave(t); tri[5] = 120.0f - tall * wave(t + 0.25f);
            g_fill(tri, 3, minf(1.0f, lit * 0.85f + 0.3f * hit));
            if (!(i & 1)) {
                tall += 6.0f + 12.0f * w * lick;
                node(120.0f + tall * wave(t), 120.0f - tall * wave(t + 0.25f), 3.0f + 4.0f * w + 4.0f * hit, lit * (1.0f - 0.4f * lick) + hit);
            }
        }
        break;
    case 7:                                      /* VOID: a black disc, and what is falling into it, behind it and before it */
        for (j = 0; j < 2; j++) {
            f32 hole = 17.0f + 17.0f * w;
            for (i = 0; i < 30; i++) {
                f32 at = fractf(flow * 0.7f + (f32)(i / 3) * 0.1f), hit = passing(3.0f * (1.0f - at)), a = 0.0f, z = 0.0f;
                for (r = 0; r < 2; r++) {        /* where it is, and where it was: its tail */
                    f32 u = at - 0.07f * (f32)r, rad = hole * 1.15f + (1.0f - u) * (1.0f - u) * (24.0f + 50.0f * w);
                    f32 t = (f32)(i % 3) * (1.0f / 3.0f) + flow * 0.4f + 0.75f * u + 1.0f;
                    if (!r) z = wave(t + 0.25f);
                    px[r] = 120.0f + rad * wave(t);
                    py[r] = 120.0f + rad * (0.30f + 0.06f * motion * w * wave(vis->t * 0.1f)) * wave(t + 0.25f) - 0.16f * rad * wave(t);
                }
                if ((z > 0.0f) != j) continue;
                a = lit * (0.30f + 0.70f * at) * minf(1.0f, 8.0f * at) + hit;
                g_line(px[0], py[0], px[1], py[1], 1.5f + w, minf(1.0f, 0.55f * a));
                node(px[0], py[0], 3.0f + (2.5f + 3.0f * at) * w + 3.0f * hit, a);
            }
            if (!j) {
                g_mode(G_PAINT);
                g_disc(120.0f, 120.0f, hole, 0.0f);
                g_mode(G_MAX);
                g_ring(120.0f, 120.0f, hole, 2.0f + 2.0f * w, 0.45f + 0.55f * w);
            }
        }
        break;
    }
    if (algo != 7 && algo != 5 && algo != 4 && algo != 2 && algo != 6)
        g_ring(120.0f, 120.0f, 7.0f + 5.0f * w, 3.0f, 0.5f + 0.5f * w);     /* the heart */
    for (i = 0; i < 4; i++) spark[i] += vis->dt;
}

const InstDef inst_bloom = {
    "BLOOM",
    {255, 110, 190},
    {"BRIGHT", "BLOOM", "MOTION", "FADE"},
    {"LOTUS", "HALO", "EMBER", "FROST", "PULSAR", "CORAL", "SOLAR", "VOID"},
    {{45, 45, 40, 50}, 0, {12, 50, 100, 62}, {0, 20, 0, 0}, {10, 5, 45, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.42f,
    bloom_block, bloom_note, bloom_render, 0, bloom_draw,
};
