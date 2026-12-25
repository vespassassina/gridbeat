/* RUBBER: Canon's round bass, two octaves under the key. A wave through a low-pass that rings and closes after
 * the key goes down. RUBBER is how far it gives: the pitch and the filter are on a spring, and bounce. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Kind {
    f32 saw, pulse, duty, bent, tri;             /* the waves; bent: a sine leaning over */
    f32 open, fall;                              /* octaves a note opens the filter, s until it is shut */
    f32 rate, damp, give;                        /* the spring: Hz, s until it is still, how far it goes */
    f32 q, slap, heat;                           /* the ring; the knock at the start; the drive */
    f32 gain;
} Kind;

static const Kind KINDS[8] = {
    {0.80f, 0.00f, 0.50f, 0.0f, 0.0f, 2.6f, 0.16f, 6.5f, 0.085f, 1.0f, 1.0f, 0.15f, 0.6f, 1.00f},     /* BALL */
    {0.00f, 0.75f, 0.35f, 0.0f, 0.0f, 2.2f, 0.24f, 9.0f, 0.100f, 0.8f, 1.2f, 0.10f, 0.7f, 1.00f},     /* BAND */
    {0.60f, 0.25f, 0.20f, 0.0f, 0.0f, 3.9f, 0.05f, 8.0f, 0.050f, 0.6f, 0.8f, 1.00f, 1.2f, 1.00f},     /* SLAP */
    {0.00f, 0.00f, 0.50f, 1.0f, 0.0f, 1.6f, 0.30f, 5.0f, 0.110f, 0.9f, 0.7f, 0.05f, 2.4f, 0.80f},     /* TUBE */
    {0.00f, 0.00f, 0.50f, 0.2f, 1.1f, 1.8f, 0.45f, 4.0f, 0.080f, 0.5f, 0.6f, 0.25f, 1.6f, 1.05f},     /* DUB */
    {0.50f, 0.40f, 0.50f, 0.0f, 0.0f, 2.0f, 0.35f, 11.0f, 0.240f, 1.1f, 1.7f, 0.10f, 0.6f, 1.25f},    /* SPRING */
    {0.45f, 0.45f, 0.45f, 0.0f, 0.0f, -2.2f, 0.20f, 3.2f, 0.160f, 0.8f, 1.5f, 0.00f, 0.9f, 1.05f},    /* GUM: it opens instead */
    {0.70f, 0.30f, 0.50f, 0.4f, 0.0f, 3.2f, 0.10f, 6.0f, 0.070f, 1.9f, 1.0f, 0.60f, 5.0f, 1.05f},     /* STOMP */
};

static struct { int algo; f32 bright, rub, sub, dec; } R;

static void rubber_block(const Blk *b)
{
    R.algo = b->algo & 7;
    R.bright = b->k[0];
    R.rub = b->k[1];
    R.sub = b->k[2];
    R.dec = 0.11f * exp2fx(b->k[3] * 5.0f);      /* 0.11 to 3.5 s */
}

static void rubber_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x4B0B51u + v->idx * 3571u;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    for (i = 0; i < 6; i++)
        v->s[i] = 0.0f;                          /* the filters, the way in */
    v->s[6] = 1.0f;                              /* how much is left */
    v->s[7] = 1.0f;                              /* the knock */
    v->pan *= 0.3f;
}

static f32 bounce(const Kind *k, f32 age) { return exp2fx(-1.4427f * age / k->damp) * tsin(fractf(age * k->rate + 0.25f)); }

static void rubber_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[R.algo];
    f32 loud = (f32)v->vel * (1.0f / 127.0f), sp = bounce(k, v->age), env = exp2fx(-1.4427f * v->age / (k->fall * (0.5f + 0.35f * R.dec + 0.5f * R.bright)));
    f32 pitch = v->pitch + b->bend - 24.0f, f, cut, drive, comp, q, lo, bp, w1 = 0.0f;
    f32 amp = v->s[6], am = 1.0f - onepole_k(R.dec, b->sr), in = v->s[5], pop = v->s[7], pm = 1.0f - onepole_k(0.005f, b->sr), dull = v->s[4];
    f32 p = v->ph[0], ps = v->ph[1], sub, dk;
    uint32_t rnd = v->u[0];
    Svf f1;
    int i;

    cut = 210.0f * exp2fx(5.0f * R.bright + 0.4f * (pitch - 36.0f) * (1.0f / 12.0f) + k->open * env * (0.35f + 0.65f * loud) - (k->open < 0.0f ? 0.4f * k->open : 0.0f)
                          + 1.3f * R.rub * sp * k->give);
    pitch -= 1.9f * R.rub * R.rub * k->give * sp;      /* it starts under the note, goes over, and settles */
    f = minf(mtof(pitch) * b->isr, 0.2f);
    q = 0.75f + 5.5f * R.rub * k->q;
    svf_set(&f1, clampf(cut, 240.0f, 10000.0f), q, b->isr);
    dk = minf(1.0f, 6.0f * clampf(cut, 240.0f, 10000.0f) * b->isr * 2.0f);
    drive = 1.0f + k->heat;
    comp = 1.25f * k->gain / (0.5f + 0.5f * drive) / (0.85f + 0.10f * q);
    sub = 0.95f * R.sub;
    for (i = 0; i < n; i++) {
        f32 x = 0.0f, s;
        p += f;
        if (p >= 1.0f) p -= 1.0f;
        ps = fractf(ps + 0.5f * f);
        s = tsin(p);
        if (k->saw > 0.0f) x += k->saw * saw_bl(p, f);
        if (k->pulse > 0.0f) x += k->pulse * pulse_bl(p, f, k->duty);
        if (k->bent > 0.0f) x += k->bent * tsin(p + 1.0f + (0.12f + 0.16f * env) * s);
        if (k->tri > 0.0f) x += k->tri * s * (1.4f - 0.55f * s * s);
        if (pop > 0.001f) x += k->slap * pop * (0.7f * noise_s(&rnd) + 0.6f);
        pop *= pm;
        SVF_TICK(f1, &v->s[0], x, lo, bp);
        dull += (lo - dull) * dk;
        /* under it, a sine an octave down with its own edge, so that a small speaker has some of it */
        w1 = tsin(ps);
        w1 = softclip(1.9f * w1 + 0.35f * s) * sub;
        in += (1.0f - in) * 0.012f;              /* (2 ms: no click) */
        x = (softclip((dull + 0.10f * bp) * drive) * comp + w1 * 0.75f) * amp * in;
        amp *= am;
        out[i] = softclip(x * 0.9f);
    }
    v->ph[0] = p;
    v->ph[1] = ps;
    v->s[4] = dull;
    v->s[5] = in;
    v->s[6] = amp;
    v->s[7] = pop;
    v->u[0] = rnd;
    if (amp < 5.0e-4f) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: a ball of wire and something of rubber. A note throws the ball, the rubber gives and throws it back.
 * Each algorithm is another toy: a sheet, a band, two walls, a tube, a pool, a spring, a gum, a hammer ---- */

/* the ball: rx by ry, lit by the sound; it hides what is behind it if solid */
static SMALL void wire_ball(const Vis *vis, f32 x, f32 cy, f32 rx, f32 ry, f32 spin, f32 loud, int solid)
{
    static const uint8_t WIRE[8][2] = {{5, 3}, {0, 7}, {8, 0}, {2, 1}, {3, 0}, {0, 4}, {7, 6}, {2, 3}};   /* meridians, parallels */
    const uint8_t *wire = WIRE[vis->algo & 7];
    int i;
    if (solid) {
        g_mode(G_PAINT);
        g_ellipse(x, cy, rx, ry, 0.0f, 0.0f);
        g_mode(G_MAX);
    }
    g_glow(x, cy, minf(rx, ry) * 1.5f, 0.10f + 0.55f * loud * vis->k[0] + 0.3f * vis->level);
    for (i = 0; i < wire[0]; i++) {              /* its meridians turn */
        f32 w = tsin(fractf(spin + (f32)i * 0.5f / (f32)wire[0]));
        g_ellipse(x, cy, maxf(1.0f, rx * absf(w)), ry, 1.3f, 0.25f + 0.45f * absf(w));
    }
    for (i = 1; i <= wire[1]; i++) {
        f32 u = 2.0f * (f32)i / (f32)(wire[1] + 1) - 1.0f, w = sqrtfx(1.0f - u * u);
        g_line(x - rx * w, cy + ry * u, x + rx * w, cy + ry * u, 1.3f, 0.5f);
    }
    g_ellipse(x, cy, rx, ry, 3.0f, 1.0f);
}

/* a thread of rubber across the screen at y (upright, at x, if up), pushed by dent at c; wide is how far that reaches */
static SMALL void thread(f32 y, f32 dent, f32 c, f32 wide, int up, f32 w, f32 a)
{
    f32 px = 0.0f, py = 0.0f;
    int i;
    for (i = 0; i <= 16; i++) {
        f32 u = (f32)i * 15.0f, d = (u - c) / wide, v = y + dent / (1.0f + d * d);
        if (i && up) g_line(py, px, v, u, w, a);
        else if (i) g_line(px, py, u, v, w, a);
        px = u;
        py = v;
    }
}

static SMALL void rubber_draw(const Vis *vis)
{
    static const uint8_t SIZE[8] = {32, 27, 25, 31, 33, 25, 30, 52};       /* the ball, in 1/32 */
    static uint32_t seen[NVOICE];
    static f32 h, vh, dent, vd, x, tx, spin, sq, vs, off, vo, ring[3], ring_x;
    static uint8_t was;
    int algo = vis->algo & 7, i, j, hit = 0, struck = 0, held = 0;
    f32 dt = vis->dt, r = (31.0f + 7.0f * vis->k[2]) * (f32)SIZE[algo] * 0.03125f, cy, rx, ry, bx, floor_y = 184.0f, loud = 0.0f, give = vis->k[1], a, b;

    if (vis->fresh || was != algo) {
        h = vis->fresh ? 50.0f : h; vh = dent = vd = sq = vs = off = 0.0f;
        vo = 60.0f;
        if (vis->fresh) { x = tx = 120.0f; spin = 0.0f; }
        ring[0] = ring[1] = ring[2] = 9.0f;
        for (i = 0; i < NVOICE; i++) seen[i] = vis->v[i].serial;
        was = (uint8_t)algo;
    }
    for (i = 0; i < NVOICE; i++) {
        if (vis->v[i].serial != seen[i]) {
            seen[i] = vis->v[i].serial;
            tx = clampf(120.0f + (vis->v[i].pitch - 64.0f) * 4.5f, 60.0f, 180.0f);
            h = 0.0f;                            /* it lands with the note */
            vh = 150.0f + 170.0f * vis->k[3];
            vd = 260.0f + 420.0f * give;
            vs = 5.0f + 9.0f * give;
            hit = struck = 1;
        }
        held |= vis->v[i].on && vis->v[i].gate;
        if (vis->v[i].on) loud = maxf(loud, vis->v[i].env);
    }
    vh -= 560.0f * dt;
    h += vh * dt;
    if (h < 0.0f) {
        h = 0.0f;
        if (vh < -40.0f) { vd += -vh * 0.8f; vs += -vh * 0.022f; hit = 1; }
        vh = vh < -40.0f ? -vh * (0.45f + 0.35f * give) : 0.0f;
    }
    x += (tx - x) * minf(1.0f, dt * 7.0f);
    spin = fractf(spin + dt * (0.08f + (tx - x) * 0.012f + 0.25f * vis->level) + 1.0f);
    spring_z(&dent, &vd, h < 2.0f ? 9.0f : 0.0f, 24.0f, 0.22f, dt);
    spring_z(&sq, &vs, 0.0f, 26.0f, 0.18f, dt);
    sq = clampf(sq, -0.35f, 0.35f);
    rx = r * (1.0f + sq);
    ry = r * (1.0f - sq);
    bx = x;

    switch (algo) {
    case 0:                                      /* BALL: on a sheet, five threads deep */
        cy = floor_y - ry - h * 0.72f + (h < 2.0f ? dent : 0.0f);
        for (j = 0; j < 5; j++)
            thread(floor_y + (f32)j * (7.0f + 1.6f * (f32)j), dent * (1.0f - 0.17f * (f32)j), x, 46.0f, 0, 1.4f + 0.6f * (f32)(j == 0), 0.85f - 0.15f * (f32)j);
        break;
    case 1:                                      /* BAND: in the loop of a band between two pegs, plucked up and down */
        if (struck) vo += (vo < 0.0f ? -1.0f : 1.0f) * (420.0f + 500.0f * vis->k[3]);
        spring_z(&off, &vo, 0.0f, 19.0f - 8.0f * give, 0.10f + 0.12f * (1.0f - vis->k[3]), dt);
        off = clampf(off, -74.0f, 74.0f);
        a = 1.0f + 0.0035f * absf(off);          /* (pulled long as it goes) */
        cy = 118.0f + off;
        rx = r / a; ry = r * a;
        for (i = -1; i <= 1; i += 2) {
            f32 px = 120.0f + 98.0f * (f32)i;
            for (j = -1; j <= 1; j += 2) {
                f32 e = 118.0f + 9.0f * (f32)j, buzz = 40.0f * vis->scope[(vis->scope_pos + (i + 1) * 60) % SCOPE_N];
                a = 0.5f * (px + x + 0.4f * rx * (f32)i);
                b = 0.5f * (e + cy + ry * (f32)j) + buzz;
                g_line(px, e, a, b, 3.4f, 0.8f);
                g_line(a, b, x + 0.4f * rx * (f32)i, cy + ry * (f32)j, 3.4f, 0.8f);
            }
            g_ring(px, 118.0f, 9.0f, 3.0f, 0.9f);
            g_line(px, 131.0f, px, 214.0f, 3.0f, 0.35f);
        }
        g_line(10.0f, 215.0f, 230.0f, 215.0f, 2.0f, 0.35f);
        break;
    case 2:                                      /* SLAP: from wall to wall, and the wall rings */
        if (struck) vo = (vo < 0.0f ? -1.0f : 1.0f) * (460.0f + 420.0f * vis->k[3]);
        a = absf(vo);
        vo *= 1.0f - minf(0.5f, dt * (a > 60.0f ? 0.5f + 1.6f * (1.0f - vis->k[3]) : 0.0f));
        off += vo * dt;
        b = 80.0f - r;
        if (absf(off) > b) {
            ring_x = off > 0.0f ? 1.0f : -1.0f;
            off = ring_x * b;
            ring[0] = 0.0f;                      /* (since the last hit) */
            ring[2] = 120.0f - (tx - 120.0f) * 0.9f;
            dent = 0.0f; vd = minf(a, 500.0f) * (0.6f + give);
            vs = -minf(a, 500.0f) * 0.02f;
            vo = -vo;
        }
        ring[0] += dt;
        bx = 120.0f + off;
        cy = 120.0f - (tx - 120.0f) * 0.9f;
        for (i = -1; i <= 1; i += 2)
            for (j = 0; j < 3; j++)
                thread(120.0f + (f32)i * (81.0f + 14.0f * (f32)j), ring_x == (f32)i ? (f32)i * maxf(-14.0f, dent - 9.0f) * (j ? 0.0f : 0.8f) : 0.0f, ring[2], 34.0f, 1, j ? 1.4f : 2.4f, 0.9f - 0.28f * (f32)j);
        if (ring[0] < 0.3f)                      /* the slap */
            for (i = -3; i <= 3; i++) {
                a = 0.25f + 0.055f * (f32)i;
                b = 24.0f + 190.0f * ring[0];
                g_line(120.0f + ring_x * (80.0f - b * tsin(a)), ring[2] + b * tsin(fractf(a + 0.25f)), 120.0f + ring_x * (80.0f - (b + 16.0f) * tsin(a)), ring[2] + (b + 16.0f) * tsin(fractf(a + 0.25f)), 2.4f, 1.0f - 3.3f * ring[0]);
            }
        break;
    case 3: {                                    /* TUBE: squeezed along the inside of one */
        f32 pu = 0.0f, pw = 0.0f, bore = r * (0.80f - 0.26f * give);
        bx = x + 16.0f * tsin(fractf(vis->t * 0.11f));
        a = clampf(absf(tx - x) * 0.012f, 0.0f, 0.3f) + 0.14f * give;
        rx = r * (1.0f + a + 0.5f * sq); ry = r * (1.0f - 0.6f * a - 0.5f * sq);
        cy = 120.0f;
        for (i = 0; i <= 30; i++) {
            f32 u = 8.0f * (f32)i, d = absf(u - bx), w = d < rx ? ry * sqrtfx(1.0f - d * d / (rx * rx)) + 5.0f : 0.0f;
            w = maxf(w, bore + (ry + 5.0f - bore) / (1.0f + d * d * 0.0011f) * 0.6f);
            w += clampf((20.0f + 50.0f * vis->k[3]) * vis->scope[(vis->scope_pos + (int)d) % SCOPE_N], -6.0f, 6.0f) * minf(1.0f, d * 0.012f);
            if (i)
                for (j = -1; j <= 1; j += 2) {
                    g_line(pu, cy + (f32)j * pw, u, cy + (f32)j * w, 3.0f, 0.95f);
                    g_line(pu, cy + (f32)j * (pw + 9.0f), u, cy + (f32)j * (w + 9.0f), 1.3f, 0.35f);
                }
            if (i % 3 == 1)                      /* its hoops: the near half of each */
                for (j = 0; j < 4; j++) {
                    f32 s = -1.0f + 0.5f * (f32)j, e = s + 0.5f;
                    g_line(u + 7.0f * (1.0f - s * s), cy + s * w, u + 7.0f * (1.0f - e * e), cy + e * w, 1.3f, 0.4f);
                }
            pu = u;
            pw = w;
        }
        break;
    }
    case 4:                                      /* DUB: on a pool, and every landing comes back, and back */
        if (hit) { ring[1] = ring[0]; ring[0] = 0.0f; ring_x = x; }
        cy = 164.0f - ry - h * 0.85f + (h < 2.0f ? 0.5f * dent : 0.0f);
        g_ellipse(120.0f, 176.0f, 116.0f, 44.0f, 2.0f, 0.55f);
        for (i = 0; i < 2; i++) {
            ring[i] += dt;
            for (j = 0; j < 2; j++) {
                a = (ring[i] - 0.22f * (f32)j) * (0.95f - 0.35f * vis->k[3]);
                if (a > 0.0f && a < 1.0f) {
                    b = 14.0f + 92.0f * a;
                    g_ellipse(120.0f + (ring_x - 120.0f) * (1.0f - a), 176.0f - 6.0f * (1.0f - a), b, b * 0.37f, 3.0f - 1.8f * a, (1.0f - a) * (j ? 0.5f : 1.0f));
                }
            }
        }
        b = 1.0f / (1.0f + h * 0.02f);           /* what the water shows of it */
        g_ellipse(x, 172.0f, rx * 0.8f * b, 9.0f * b, 0.0f, 0.35f * b);
        break;
    case 5: {                                    /* SPRING: on top of a coil */
        f32 px = 0.0f, py = 0.0f, foot = 212.0f, top;
        if (struck) vo += 260.0f + 420.0f * vis->k[3];
        spring_z(&off, &vo, 0.0f, 17.0f - 6.0f * give, 0.07f + 0.13f * (1.0f - vis->k[3]), dt);
        off = clampf(off, -62.0f, 62.0f);
        cy = 104.0f + off - 4.0f * tsin(fractf(vis->t * 0.4f));
        b = clampf(off * 0.0035f, -0.2f, 0.2f);
        rx = r * (1.0f + b); ry = r * (1.0f - b);
        top = cy + ry + 3.0f;
        for (i = 0; i <= 66; i++) {
            f32 u = (f32)i * (1.0f / 66.0f), c = fractf((f32)i * (1.0f / 12.0f)), wide = 21.0f + 7.0f * u + 0.10f * off;
            int back = c > 0.28f && c < 0.78f;
            a = x + (120.0f - x) * u * u * (3.0f - 2.0f * u) + wide * tsin(c);
            b = top + (foot - top) * u + 5.0f * tsin(fractf(c + 0.25f)) - 5.0f * u;
            if (i) g_line(px, py, a, b, back ? 1.6f : 3.2f, back ? 0.4f : 0.95f);
            px = a;
            py = b;
        }
        g_line(74.0f, foot + 3.0f, 166.0f, foot + 3.0f, 4.0f, 0.8f);
        g_line(x - 0.6f * rx, top, x + 0.6f * rx, top, 3.0f, 0.8f);
        break;
    }
    case 6: {                                    /* GUM: hung from the ceiling, pulled long, slow to come back */
        f32 pl = 0.0f, pr = 0.0f, py = 0.0f, neck;
        off += ((held ? 96.0f : 8.0f) * (0.45f + 0.55f * give) - off) * minf(1.0f, dt * (held ? 5.0f : 2.2f - 1.7f * vis->k[3]));
        cy = 74.0f + off + 0.25f * (dent - 9.0f) + 2.0f * tsin(fractf(vis->t * 0.3f));
        bx = x + 14.0f * tsin(fractf(vis->t * 0.17f));
        ry = r * (1.0f + 0.0022f * off - 0.4f * sq); rx = r * (1.0f - 0.0016f * off + 0.4f * sq);
        neck = 15.0f - 0.10f * off;
        for (i = 0; i <= 14; i++) {              /* the neck: wide at the ceiling, thin, and wide on the ball */
            f32 u = (f32)i * (1.0f / 14.0f), y = 14.0f + (cy - 0.45f * ry - 14.0f) * u, p = 1.0f - u, w, c;
            p = p * p * p;
            w = neck + 44.0f * p * p + (0.86f * rx - neck) * u * u * u * u * u;
            c = 120.0f + (bx - 120.0f) * smooth01(u);
            if (i) {
                g_line(pl, py, c - w, y, 2.8f, 0.95f);
                g_line(pr, py, c + w, y, 2.8f, 0.95f);
            }
            pl = c - w; pr = c + w; py = y;
        }
        g_line(6.0f, 13.0f, 234.0f, 13.0f, 3.0f, 0.8f);
        for (i = 0; i < 3; i++) {                /* what is left of others */
            a = (i == 0 ? 26.0f : i == 1 ? 54.0f : 208.0f);
            b = 26.0f + 7.0f * (f32)i + 0.12f * off + 20.0f * vis->level;
            g_line(a, 14.0f, a, b, 4.0f, 0.55f);
            g_disc(a, b, 5.0f, 0.55f);
        }
        break;
    }
    default:                                     /* STOMP: too big for the screen, it comes down on the floor */
        if (struck) { ring[0] = 0.0f; ring_x = x; }
        ring[0] += dt;
        if (held || loud > 0.25f) off = maxf(0.0f, off - dt * 900.0f);          /* down at once, up in its own time */
        else off += (118.0f - off) * minf(1.0f, dt * (3.2f - 2.0f * vis->k[3]));
        dent = clampf(dent, -12.0f, 30.0f);
        cy = 196.0f - ry - off + (off < 2.0f ? 0.5f * dent : 0.0f);
        for (j = 0; j < 3; j++)
            thread(196.0f + 14.0f * (f32)j, (off < 20.0f ? 0.7f * dent : 0.0f) * (1.0f - 0.3f * (f32)j), x, 60.0f, 0, j ? 1.4f : 3.0f, 0.9f - 0.28f * (f32)j);
        if (ring[0] < 0.5f)                      /* the blow: a wave along the floor, and what flies up from it */
            for (i = -1; i <= 1; i += 2) {
                a = ring_x + (f32)i * (40.0f + 260.0f * ring[0]);
                g_line(a, 194.0f, a - (f32)i * 9.0f, 176.0f + 30.0f * ring[0], 3.4f, 1.0f - 2.0f * ring[0]);
                for (j = 0; j < 4; j++) {
                    b = 192.0f - ring[0] * (150.0f + 60.0f * (f32)j) + 420.0f * ring[0] * ring[0];
                    g_rect(ring_x + (f32)i * (34.0f + (f32)(j * 9) + ring[0] * (90.0f + 50.0f * (f32)(j & 1))), b, 5.0f, 5.0f, 1.0f - 2.0f * ring[0]);
                }
            }
        break;
    }
    wire_ball(vis, bx, cy, rx, ry, spin, loud, algo == 0 || algo == 2 || algo == 3 || algo == 4 || algo == 7);
}

const InstDef inst_rubber = {
    "RUBBER",
    {255, 90, 190},
    {"BRIGHT", "RUBBER", "SUB", "DECAY"},
    {"BALL", "BAND", "SLAP", "TUBE", "DUB", "SPRING", "GUM", "STOMP"},
    {{40, 45, 40, 58}, 0, {0, 50, 100, 22}, {0, 55, 0, 0}, {0, 3, 10, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.42f,
    rubber_block, rubber_note, rubber_render, 0, rubber_draw,
};
