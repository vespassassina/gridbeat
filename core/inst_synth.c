/* SYNTH: the big analogue one. Two oscillators leaning apart, one under them, and a four-pole filter that
 * each note opens and lets fall. EDGE is how sharp the filter's corner is, and how hard it is driven. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Kind {
    f32 saw, pulse;                              /* how much of each, both oscillators */
    f32 duty, sweep, rate;                       /* the pulse's width, how far and how fast it moves */
    f32 second;                                  /* the second oscillator from the first, in semitones */
    f32 sub;                                     /* a square an octave under */
    f32 base, open;                              /* the filter in octaves: where it rests, how far a note opens it */
    f32 attack, decay, stay;                     /* and how: seconds, seconds, the level it holds */
    f32 wob;                                     /* the filter moving on its own, in octaves */
    f32 body;                                    /* level it holds after the strike: 1, as it began */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {1.0f, 0.0f, 0.50f, 0.00f, 0.0f, 0.0f,   0.25f, 0.0f, 2.2f, 0.004f, 0.45f, 0.30f, 0.0f, 0.85f, 0.59f},   /* NEON */
    {0.0f, 0.8f, 0.42f, 0.34f, 0.5f, 0.0f,   0.0f,  0.6f, 1.4f, 0.010f, 0.80f, 0.45f, 0.0f, 0.90f, 0.52f},   /* PULSE */
    {1.0f, 0.0f, 0.50f, 0.00f, 0.0f, 0.0f,   0.0f, -0.9f, 3.4f, 0.090f, 0.50f, 0.55f, 0.0f, 1.00f, 0.57f},   /* BRASS */
    {0.6f, 0.6f, 0.25f, 0.00f, 0.0f, 12.0f,  0.4f, -0.5f, 4.0f, 0.001f, 0.11f, 0.02f, 0.0f, 0.18f, 1.12f},   /* STAB */
    {0.9f, 0.0f, 0.50f, 0.00f, 0.0f, 7.0f,   0.4f,  0.2f, 1.8f, 0.004f, 0.60f, 0.35f, 0.0f, 0.90f, 0.60f},   /* FIFTH */
    {0.0f, 0.7f, 0.50f, 0.00f, 0.0f, 12.0f,  0.0f, -0.6f, 1.6f, 0.002f, 0.30f, 0.20f, 0.0f, 0.70f, 0.55f},   /* HOLLOW */
    {0.0f, 0.8f, 0.10f, 0.05f, 0.3f, 12.02f, 0.0f,  2.0f, 1.4f, 0.001f, 0.35f, 0.10f, 0.0f, 0.35f, 0.88f},   /* GLASS */
    {1.0f, 0.3f, 0.30f, 0.20f, 0.2f, -12.0f, 0.0f,  0.4f, 0.6f, 0.004f, 0.40f, 0.50f, 1.7f, 0.95f, 0.81f},   /* WARP */
};

static void fade(Voice *v, f32 k)                /* FADE moves the release about where the ENV page has it */
{
    if (v->stage == 4 && v->env > 0.0f && v->env_prev > 0.0f) {
        f32 q = 1.0f - v->env / v->env_prev;
        if (q < 0.25f)                           /* (more is the engine taking the voice back) */
            v->env = v->env_prev * (1.0f - minf(0.4f, q * exp2fx((0.5f - k) * 6.0f)));
    }
}

static void synth_block(const Blk *b) { (void)b; }

static void synth_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (v->env < 0.001f) {
        for (i = 0; i < 8; i++) v->s[i] = 0.0f;
        v->ph[0] = v->r1;                        /* they run free: no two notes begin the same */
        v->ph[1] = v->r2;
        v->ph[2] = 0.0f;
    }
    v->pan *= 0.9f;
}

static void synth_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    f32 edge = b->k[1], slow = exp2fx((b->k[3] - 0.5f) * 2.4f), per = 1.0f / (f32)n, e, fc, cents, p, f0, f1, f2, duty, drive, tame, amp, l0, dl;
    f32 wander = 0.03f * tsin(fractf(v->age * 0.31f + v->r1));
    Svf a, c;
    int i;

    e = v->age < k->attack ? (v->age + 0.0007f) / (k->attack + 0.0007f)
                           : k->stay + (1.0f - k->stay) * exp2fx(-(v->age - k->attack) * 1.4427f / (k->decay * slow));
    /* the corner follows the key by half, the velocity a little */
    fc = 150.0f * exp2fx(b->k[0] * 6.0f + k->base + k->open * e * VEL_FM(v) + 0.5f * (v->pitch - 60.0f) * (1.0f / 12.0f));
    if (k->wob > 0.0f)
        fc *= exp2fx(k->wob * tsin(fractf(v->age * maxf(b->bpm, 30.0f) * (1.0f / 60.0f) + 0.75f)));
    fc = clampf(fc, 60.0f, 17000.0f);
    svf_set(&a, fc, 0.62f + 1.1f * edge, b->isr);
    svf_set(&c, fc, 0.80f + 7.0f * edge * edge, b->isr);
    drive = 0.55f + 1.5f * edge;
    tame = 1.5f * k->lvl / (0.72f + 0.95f * edge);  /* a hard edge is not to be a loud one */
    cents = (0.02f + 0.30f * b->k[2] * b->k[2] + 0.06f * b->k[2]) * 0.5f;       /* in semitones, each side */
    p = v->pitch + b->bend + wander * b->k[2];
    f0 = minf(mtof(p - cents) * b->isr, 0.3f);
    f1 = minf(mtof(p + cents + k->second) * b->isr, 0.4f);
    f2 = minf(mtof(p - 12.0f) * b->isr, 0.3f);
    duty = k->duty + k->sweep * 0.5f * tsin(fractf(v->age * k->rate + v->r2));
    amp = k->body + (1.0f - k->body) * exp2fx(-v->age * 1.4427f / (k->decay * 1.6f * slow));
    l0 = v->s[6] > 0.0f ? v->s[6] : amp;
    dl = (amp - l0) * per;
    v->s[6] = amp;
    for (i = 0; i < n; i++) {
        f32 x = 0.0f, bp;
        v->ph[0] += f0; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        v->ph[1] += f1; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        if (k->saw > 0.0f)
            x += k->saw * (saw_bl(v->ph[0], f0) + saw_bl(v->ph[1], f1));
        if (k->pulse > 0.0f)
            x += k->pulse * (pulse_bl(v->ph[0], f0, duty) + pulse_bl(v->ph[1], f1, 1.0f - duty));
        if (k->sub > 0.0f) {
            v->ph[2] += f2; if (v->ph[2] >= 1.0f) v->ph[2] -= 1.0f;
            x += k->sub * pulse_bl(v->ph[2], f2, 0.5f);
        }
        SVF_TICK(a, &v->s[0], x * 0.6f, x, bp);
        x = softclip(x * drive);
        SVF_TICK(c, &v->s[2], x, x, bp);
        (void)bp;
        out[i] = softclip(x * 0.95f) * tame * l0;
        l0 += dl;
    }
    fade(v, b->k[3]);
}

/* ---- the picture: a city of blocks at night. A note raises its towers; CUTOFF is the line the light reaches.
 * Each algorithm is another quarter of it, built its own way ---- */
#define TOWERS 11

/* what stands on a roof at x, y: EDGE is its length */
static SMALL void mast(const Vis *vis, f32 x, f32 y)
{
    f32 l = 3.0f + 20.0f * vis->k[1];
    g_line(x, y, x, y - l, 2.4f, 0.75f);
    g_rect(x - 2.0f, y - l - 3.0f, 4.5f, 4.5f, 0.5f + 0.5f * minf(1.0f, vis->level * 3.0f));
}

/* what the towers sound like, along y */
static SMALL void hum(const Vis *vis, f32 x0, f32 x1, f32 y, f32 most)
{
    f32 xy[2 * 40];
    int i;
    for (i = 0; i < 40; i++) {
        xy[2 * i] = x0 + (x1 - x0) * (f32)i * (1.0f / 39.0f);
        xy[2 * i + 1] = y + clampf(26.0f * vis->scope[(vis->scope_pos + SCOPE_N - 480 + 12 * i) & (SCOPE_N - 1)], -most, most);
    }
    g_poly(xy, 40, 0, 2.6f, 0.95f);
}

static SMALL void synth_draw(const Vis *vis)
{
    static f32 high[TOWERS], drift, turn, bend;
    int algo = vis->algo & 7, i, j, w;
    f32 line = 178.0f - 130.0f * vis->k[0], ghost = 7.0f * vis->k[2], lv = (f32)(int)(minf(1.0f, vis->level * 3.0f) * 12.0f) * (1.0f / 12.0f), fall = 2.0f + 5.0f * (1.0f - vis->k[3]), q[16];

    if (vis->fresh) {
        for (i = 0; i < TOWERS; i++) high[i] = 0.0f;
        turn = bend = 0.0f;
    }
    drift = fractf(drift + vis->dt * 0.05f);
    if (algo < 4)
        for (i = 0; i < 16; i++) {               /* the stars go by, slowly */
            f32 x = 240.0f * fractf((f32)(i * 37 % 64) * (1.0f / 64.0f) + drift * (f32)(1 + (i & 1)));
            g_rect(x, 16.0f + (f32)(i * 29 % 88), 2.5f, 2.5f, 0.25f + 0.25f * (f32)(i & 1));
        }
    for (i = 0; i < TOWERS; i++) {
        f32 want = 1.6f + (f32)((i * 5 + algo * 3) % 4) * 0.8f;
        for (w = 0; w < NVOICE; w++)
            if (vis->v[w].on) {
                int at = (int)vis->v[w].note * 5 % TOWERS, d = at > i ? at - i : i - at;
                if (d < 3)
                    want += vis->v[w].env * (d == 0 ? 8.5f : d == 1 ? 4.2f : 1.6f);
            }
        want = minf(want, 13.0f);
        high[i] += (want - high[i]) * minf(1.0f, vis->dt * (want > high[i] ? (algo == 3 ? 40.0f : algo == 2 ? 7.0f : 16.0f) : algo == 3 ? 2.0f * fall : fall));
    }

    switch (algo) {
    case 0:                                      /* NEON: blocks and windows */
        for (i = 0; i < TOWERS; i++) {
            f32 x = 13.0f + 19.6f * (f32)i;
            int top = (int)(high[i] + 0.5f);
            for (j = 0; j < top; j++) {
                f32 y = 184.0f - 11.5f * (f32)j;
                int lit = y > line, window = ((i * 7 + j * 3 + (int)(vis->beat * 2.0f)) % 5) == 0;
                if (ghost > 1.0f && lit)
                    g_rect(x + ghost, y - 2.0f, 15.0f, 9.0f, 0.22f);
                g_rect(x, y, 15.0f, 9.0f, lit ? (window ? 1.0f : 0.62f) : 0.20f);
            }
            if (top > 0) mast(vis, x + 7.5f, 194.0f - 11.5f * (f32)top);
        }
        break;
    case 1:                                      /* PULSE: one line draws them all, a square wave whose width breathes */
        for (w = ghost > 1.0f ? 1 : 0; w >= 0; w--) {
            f32 px = 2.0f + ghost * (f32)w;
            for (i = 0; i < 7; i++) {
                f32 x = 6.0f + 33.0f * (f32)i + ghost * (f32)w, duty = 2.0f * (f32)(int)(8.0f + 4.9f * tsin(fractf(vis->t * 0.12f + (f32)i * 0.17f))), y = 192.0f - 11.0f * maxf(high[i], i < 4 ? high[i + 7] : 0.0f), a = w ? 0.25f : 0.95f;
                g_line(px, 192.0f, x, 192.0f, 3.0f, a);
                g_line(x, 192.0f, x, y, 3.0f, a);
                g_line(x, y, x + duty, y, 3.0f, a);
                g_line(x + duty, y, x + duty, 192.0f, 3.0f, a);
                px = x + duty;
                if (!w) {
                    f32 t = maxf(y, line) + 4.0f;
                    if (t < 188.0f) g_rect(x + 4.0f, t, duty - 8.0f, 188.0f - t, 0.42f);
                    mast(vis, x + 0.5f * duty, y);
                }
            }
            g_line(px, 192.0f, 238.0f, 192.0f, 3.0f, w ? 0.25f : 0.95f);
        }
        break;
    case 2:                                      /* BRASS: five bells, each floor wider than the one below */
        for (i = 0; i < 5; i++) {
            f32 x = 28.0f + 46.0f * (f32)i, hh = maxf(high[2 * i], high[2 * i + 1]), y = 186.0f;
            int top = 3 + (int)(hh * 0.6f);
            for (j = 0; j < top; j++) {
                f32 u = (f32)(j + 1) / (f32)top, wide = 5.0f + 16.0f * u * u * u;
                int lit = y > line;
                if (ghost > 1.0f && lit) g_rect(x - wide + ghost, y - 2.0f, 2.0f * wide, 10.0f, 0.2f);
                g_rect(x - wide, y, 2.0f * wide, 10.0f, lit ? (j == top - 1 ? 1.0f : 0.5f + 0.3f * u) : 0.22f + 0.15f * (f32)(j == top - 1));
                y -= 12.5f;
            }
            y += 12.5f;
            mast(vis, x, y);
            for (j = 0; j < 2; j++) {            /* and what they blow */
                f32 a = minf(1.0f, (hh - 4.0f) * 0.16f) * (0.8f - 0.35f * (f32)j);
                if (a > 0.05f) g_arc(x, y + 4.0f, 27.0f + 9.0f * (f32)j + 3.0f * vis->beat, 0.64f, 0.86f, 2.4f, a);
            }
        }
        break;
    case 3:                                      /* STAB: needles, up at once and gone */
        for (i = 0; i < TOWERS; i++) {
            f32 x = 20.0f + 20.0f * (f32)i, l = 3.0f * (f32)(int)(4.35f * high[i]), y = 194.0f - l, half = 8.5f, cut = clampf(line, y, 194.0f), s = half * (cut - y) / maxf(l, 1.0f);
            if (ghost > 1.0f) {
                g_line(x + ghost, y, x + ghost + half, 194.0f, 1.4f, 0.3f);
                g_line(x + ghost, y, x + ghost - half, 194.0f, 1.4f, 0.3f);
            }
            q[0] = x - s; q[1] = cut; q[2] = x + s + 0.1f; q[3] = cut; q[4] = x + half; q[5] = 194.0f; q[6] = x - half; q[7] = 194.0f;
            if (cut < 193.0f) g_fill(q, 4, i & 1 ? 0.55f : 0.8f);
            g_line(x - half, 194.0f, x, y, 1.6f, 0.75f);
            g_line(x + half, 194.0f, x, y, 1.6f, 0.75f);
            l = 2.0f + 9.0f * vis->k[1];         /* EDGE: the spark on the point */
            g_line(x - l, y, x + l, y, 1.6f, 0.4f + 0.6f * lv);
            g_line(x, y - 1.6f * l, x, y, 2.0f, 0.4f + 0.6f * lv);
        }
        break;
    case 4:                                      /* FIFTH: the same city hangs over it, seven notes along */
        for (w = 0; w < 2; w++)
            for (i = 0; i < TOWERS; i++) {
                f32 x = 13.0f + 19.6f * (f32)i, hh = high[w ? (i + 9) % TOWERS : i], y = w ? 14.0f : 219.0f;
                int top = (int)(hh * 0.85f + 0.5f);
                for (j = 0; j < top; j++) {
                    int lit = (f32)j * 13.0f < 178.0f - line;
                    if (ghost > 1.0f && lit) g_rect(x + ghost, y, 15.0f, 5.0f, 0.22f);
                    g_rect(x, y, 15.0f, 5.5f, lit ? ((i * 7 + j * 3) % 5 ? (w ? 0.5f : 0.7f) : 1.0f) : 0.2f);
                    y += w ? 7.5f : -7.5f;
                }
                g_line(x + 7.5f, w ? y : y + 6.0f, x + 7.5f, w ? y + 12.0f * vis->k[1] : y + 6.0f - 12.0f * vis->k[1], 2.4f, 0.8f);
            }
        g_line(4.0f, 9.0f, 236.0f, 9.0f, 2.2f, 0.6f);
        g_line(4.0f, 229.0f, 236.0f, 229.0f, 2.2f, 0.6f);
        hum(vis, 3.0f, 237.0f, 119.0f, 12.0f);
        return;
    case 5:                                      /* HOLLOW: down the street, and only the frames are there */
        for (i = 9; i >= 0; i--) {
            f32 s = i & 1 ? 1.0f : -1.0f, z0 = 1.0f + 0.62f * (f32)(i >> 1), z1 = z0 + 0.45f, hh = 16.0f + 13.0f * high[i], a = 1.0f - 0.16f * (f32)(i >> 1);
            f32 x0 = 120.0f + s * 112.0f / z0, x1 = 120.0f + s * 112.0f / z1, y0 = 126.0f + 74.0f / z0, y1 = 126.0f + 74.0f / z1, t0 = y0 - hh / z0, t1 = y1 - hh / z1, m = 120.0f + s * (112.0f + 26.0f) / z0;
            q[0] = x0; q[1] = y0; q[2] = x0; q[3] = t0; q[4] = x1; q[5] = t1; q[6] = x1; q[7] = y1;
            g_mode(G_PAINT);
            g_fill(q, 4, 0.0f);
            g_mode(G_MAX);
            g_poly(q, 4, 1, 2.4f, a);
            if (i > 1) g_line(x0, t0, m, t0, 2.0f, 0.6f * a);
            for (j = 1; j < 8; j++) {            /* its floors, as far as the light goes */
                f32 u = 22.0f * (f32)j;
                if (u < hh - 6.0f && 200.0f - u > line)
                    g_line(x0 + (x1 - x0) * 0.2f, y0 + (y1 - y0) * 0.2f - u / (z0 + 0.09f), x0 + (x1 - x0) * 0.8f, y0 + (y1 - y0) * 0.8f - u / (z0 + 0.36f), 2.0f, (0.35f + 0.4f * lv) * a);
            }
            if (ghost > 1.0f) g_line(x0 - s * ghost / z0, t0 - ghost / z0, x1 - s * ghost / z1, t1 - ghost / z1, 1.4f, 0.35f);
            g_line(x1, t1, x1, t1 - 22.0f * vis->k[1] / z1, 2.0f, 0.75f * a);
        }
        g_glow(120.0f, 134.0f, 20.0f, 0.25f + 0.6f * lv);
        for (i = 0; i < 4; i++) {
            f32 z = 1.0f + 0.7f * (f32)i;
            g_line(120.0f, 126.0f + 74.0f / z, 120.0f, 126.0f + 74.0f / (z + 0.3f), 2.6f - 0.4f * (f32)i, 0.5f);
        }
        hum(vis, 10.0f, 230.0f, 216.0f, 12.0f);
        return;
    case 6:                                      /* GLASS: seen from above, prisms one can see through */
        for (i = 0; i < TOWERS; i++) {
            int c = i % 4, r = i / 4;
            f32 x = 104.0f + 25.0f * (f32)c - 29.0f * (f32)r, y = 128.0f + 12.5f * (f32)c + 14.5f * (f32)r, l = 6.0f + 7.6f * high[i], t = y - l, a = y - l > line - 40.0f ? 1.0f : 0.55f, g;
            g_mode(G_ADD);
            q[0] = x + 21.0f; q[1] = t; q[2] = x; q[3] = t + 10.5f; q[4] = x; q[5] = y + 10.5f; q[6] = x + 21.0f; q[7] = y;
            g_fill(q, 4, 0.30f * a);
            g_mode(G_MAX);
            q[0] = x - 21.0f; q[1] = t; q[2] = x; q[3] = t - 10.5f; q[4] = x + 21.0f; q[5] = t; q[6] = x; q[7] = t + 10.5f;
            g_fill(q, 4, 0.45f * a);
            g_poly(q, 4, 1, 1.8f, a);
            g_line(x - 21.0f, t, x - 21.0f, y, 1.6f, 0.6f * a);
            g_line(x, t + 10.5f, x, y + 10.5f, 1.8f, 0.8f * a);
            g_line(x + 21.0f, t, x + 21.0f, y, 1.6f, 0.6f * a);
            g_line(x - 21.0f, y, x, y + 10.5f, 1.6f, 0.6f * a);
            g_line(x + 21.0f, y, x, y + 10.5f, 1.6f, 0.6f * a);
            if (ghost > 1.0f) g_line(x, t + 10.5f + ghost, x + 21.0f, t + ghost, 1.4f, 0.5f);
            g = 2.0f + 9.0f * vis->k[1];         /* EDGE: the glint on a corner */
            if (high[i] > 4.5f) {
                g_line(x - g, t + 10.5f, x + g, t + 10.5f, 1.6f, 1.0f);
                g_line(x, t + 10.5f - g, x, t + 10.5f + g, 1.6f, 1.0f);
            }
        }
        hum(vis, 3.0f, 237.0f, 222.0f, 10.0f);
        return;
    default:                                     /* WARP: it stands round a small world, and a note swings that round */
        turn += ((f32)(vis->notes % 11u) - turn) * minf(1.0f, vis->dt * 12.0f);
        if (absf((f32)(vis->notes % 11u) - turn) < 0.03f) turn = (f32)(vis->notes % 11u);
        for (i = 0, w = 0; w < NVOICE; w++) i += vis->v[w].on && vis->v[w].env > 0.15f;
        lv = minf(1.0f, 0.4f * (f32)i);          /* the more sound, the more its towers bend */
        bend += (lv - bend) * minf(1.0f, vis->dt * 10.0f);
        if (absf(lv - bend) < 0.03f) bend = lv;
        for (i = 0; i < TOWERS; i++) {
            f32 a = fractf(((f32)i + 0.5f + turn) * (1.0f / 11.0f)), hh = minf(high[i], 9.0f), r = 37.0f;
            for (j = 0; (f32)j < hh * 0.72f; j++) {
                f32 b = fractf(a + 0.013f * (f32)j * bend), c = tsin(fractf(b + 0.25f)), s = tsin(b);
                f32 wide = 10.0f + 1.6f * (f32)j;
                int lit = (r - 37.0f) * 2.0f < 178.0f - line;
                if (ghost > 1.0f && lit) {
                    f32 b2 = fractf(b + 0.004f * ghost), c2 = tsin(fractf(b2 + 0.25f)), s2 = tsin(b2);
                    g_line(120.0f + r * c2 - 0.3f * wide * s2, 118.0f + r * s2 + 0.3f * wide * c2, 120.0f + r * c2 + 0.3f * wide * s2, 118.0f + r * s2 - 0.3f * wide * c2, 6.0f, 0.22f);
                }
                g_line(120.0f + r * c - 0.35f * wide * s, 118.0f + r * s + 0.35f * wide * c, 120.0f + r * c + 0.35f * wide * s, 118.0f + r * s - 0.35f * wide * c, 7.0f, lit ? ((i * 7 + j * 3) % 5 ? 0.62f : 1.0f) : 0.2f);
                r += 10.0f;
            }
            r -= 5.0f;
            a = fractf(a + 0.013f * (f32)(j - 1) * bend);
            g_line(120.0f + r * tsin(fractf(a + 0.25f)), 118.0f + r * tsin(a), 120.0f + (r + 14.0f * vis->k[1]) * tsin(fractf(a + 0.25f)), 118.0f + (r + 14.0f * vis->k[1]) * tsin(a), 2.4f, 0.75f);
        }
        g_ring(120.0f, 118.0f, 30.0f, 2.2f, 0.8f);
        hum(vis, 97.0f, 143.0f, 118.0f, 12.0f);
        return;
    }
    g_line(4.0f, line + 4.0f, 236.0f, line + 4.0f, 1.6f, 0.45f + 0.4f * minf(1.0f, vis->level * 2.0f));
    g_line(4.0f, 198.0f, 236.0f, 198.0f, 2.2f, 0.6f);
    hum(vis, 3.0f, 237.0f, 214.0f, 14.0f);
}

const InstDef inst_synth = {
    "SYNTH",
    {255, 90, 235},
    {"CUTOFF", "EDGE", "DETUNE", "FADE"},
    {"NEON", "PULSE", "BRASS", "STAB", "FIFTH", "HOLLOW", "GLASS", "WARP"},
    {{48, 30, 45, 45}, 0, {4, 50, 100, 48}, {0, 45, 0, 0}, {12, 3, 26, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.40f,
    synth_block, synth_note, synth_render, 0, synth_draw,
};
