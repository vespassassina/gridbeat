/* GROWL: a bass with a throat, two octaves under the key. A sine bent by another (or two saws a little apart)
 * is folded over itself, and goes through two resonances that open and shut like a mouth. WOBBLE is the mouth's
 * clock: the further round, the more to a beat, in time with the tempo. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Kind {
    f32 fm, ratio, index;                        /* the bent sine: how much, what bends it, how far in turns */
    f32 saw, cents;                              /* the two saws: how much, how far apart */
    f32 a0, a1, b0, b1, q;                       /* the mouth: its two resonances shut and open, in Hz */
    f32 dry, heat, air;                          /* past the mouth; drive; breath */
    f32 gain;
} Kind;

static const Kind KINDS[8] = {
    {1.0f, 1.0f, 0.62f, 0.0f, 0.0f, 260, 720, 700, 1900, 3.0f, 0.45f, 1.6f, 0.00f, 1.00f},      /* BEAST */
    {0.6f, 2.0f, 0.50f, 0.5f, 3.0f, 320, 980, 1700, 2700, 5.0f, 0.15f, 2.4f, 0.00f, 1.00f},     /* JAW */
    {0.0f, 1.0f, 0.00f, 0.8f, 11.0f, 220, 1100, 420, 2600, 1.2f, 0.30f, 1.2f, 0.00f, 1.05f},    /* REESE */
    {0.3f, 1.0f, 0.35f, 0.7f, 2.0f, 310, 760, 2300, 1150, 9.0f, 0.06f, 1.5f, 0.00f, 1.15f},     /* TALK: ee to ah */
    {1.0f, 3.5f, 0.45f, 0.0f, 0.0f, 500, 1500, 1200, 3600, 4.0f, 0.50f, 1.0f, 0.00f, 0.95f},    /* DROID */
    {0.9f, 0.5f, 0.95f, 0.3f, 6.0f, 380, 1300, 900, 3800, 2.0f, 0.60f, 5.0f, 0.00f, 0.80f},     /* TEAR */
    {0.9f, 0.5f, 0.28f, 0.0f, 0.0f, 210, 480, 380, 900, 2.6f, 0.50f, 1.8f, 0.30f, 1.20f},       /* SWAMP */
    {0.7f, 7.0f, 0.26f, 0.4f, 8.0f, 900, 2400, 2000, 5200, 3.0f, 0.40f, 1.4f, 0.00f, 1.00f},    /* HORNET */
};

static const f32 RATE[8] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};      /* wobbles to a beat */

static struct { int algo; f32 growl, bite, depth, rate, sub; } G;

static f32 wobble_rate(f32 k) { return RATE[iclamp((int)(k * 7.99f), 0, 7)]; }

static void growl_block(const Blk *b)
{
    G.algo = b->algo & 7;
    G.growl = b->k[0];
    G.bite = b->k[1];
    G.depth = minf(1.0f, b->k[2] * 6.0f);
    G.rate = wobble_rate(b->k[2]) * b->bpm * (1.0f / 60.0f);
    G.sub = b->k[3];
}

static void growl_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    if (!v->u[0]) v->u[0] = 0x6120B1u + v->idx * 2903u;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    v->ph[3] = 0.5f;                             /* (the second saw starts across from the first) */
    for (i = 0; i < 9; i++)
        v->s[i] = 0.0f;
    v->s[6] = 0.2f;                              /* the mouth, nearly shut: it opens as the note starts */
    v->pan *= 0.3f;
}

static void growl_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[G.algo];
    f32 dt = (f32)n * b->isr, pitch = v->pitch + b->bend - 24.0f, f = minf(mtof(pitch) * b->isr, 0.12f), fr = minf(f * k->ratio, 0.4f);
    f32 loud = (f32)v->vel * (1.0f / 127.0f), hit = exp2fx(-v->age * 12.0f), want, w, w0 = v->s[6], index, i0 = v->s[7], di, fold, drive, comp, up;
    f32 d = k->cents * 0.000289f, fa = f * (1.0f - d), fb = f * (1.0f + d), in = v->s[5], last = v->s[4], fk = 0.05f + 0.10f * G.growl;
    f32 p = v->ph[0], pm = v->ph[1], p1 = v->ph[2], p2 = v->ph[3], sub = 0.85f * G.sub, wet = 0.55f + 0.75f * G.growl;
    uint32_t rnd = v->u[0];
    Svf m1, m2;
    int i;

    v->ph[4] = fractf(v->ph[4] + G.rate * dt);
    want = 0.62f + 0.25f * hit;                  /* the mouth: held half open, or on the clock */
    want += (0.5f - 0.5f * tsin(fractf(v->ph[4] + 0.05f)) * 1.0f - want) * G.depth;
    w = w0 + (want - w0) * minf(1.0f, dt * 90.0f);
    v->s[6] = w;
    up = exp2fx(0.25f * (pitch - 36.0f) * (1.0f / 12.0f) + 0.7f * (G.growl - 0.5f));
    svf_set(&m1, minf(k->a0 * exp2fx(w * 1.0f) * (1.0f + w * (0.5f * k->a1 / k->a0 - 1.0f)) * up, 6000.0f), k->q * (0.5f + G.growl), b->isr);
    svf_set(&m2, minf((k->b0 + (k->b1 - k->b0) * w) * up, 9000.0f), k->q * (0.5f + G.growl), b->isr);
    index = k->index * (0.12f + 1.25f * G.growl) * (0.25f + 0.75f * w) * (0.45f + 0.55f * loud);
    index = minf(index, maxf(0.0f, (0.40f / fr - 1.0f) * 0.159f));
    di = (index - i0) / (f32)n;
    fold = 0.16f + 0.50f * G.bite * (0.6f + 0.4f * w) + 0.25f * G.bite * hit;
    drive = 0.8f + k->heat * (0.35f + 1.3f * G.bite);
    comp = 1.2f * k->gain / (0.55f + 0.45f * drive);
    for (i = 0; i < n; i++) {
        f32 x = 0.0f, l1, b1, l2, b2;
        p += f;
        if (p >= 1.0f) p -= 1.0f;
        i0 += di;
        if (k->fm > 0.0f) {
            pm = fractf(pm + fr);
            last = tsin(pm + 1.0f + fk * last);
            x = k->fm * tsin(p + 4.0f + i0 * last);
        }
        if (k->saw > 0.0f) {
            p1 += fa;
            if (p1 >= 1.0f) p1 -= 1.0f;
            p2 += fb;
            if (p2 >= 1.0f) p2 -= 1.0f;
            x += k->saw * 0.6f * (saw_bl(p1, fa) + saw_bl(p2, fb));
        }
        if (k->air > 0.0f) x += k->air * noise_s(&rnd) * (0.3f + absf(x));
        x = tsin(x * fold + 4.0f) * (1.25f - 0.35f * fold);      /* folded: past the top it comes down again */
        SVF_TICK(m1, &v->s[0], x, l1, b1);
        SVF_TICK(m2, &v->s[2], x, l2, b2);
        x = wet * (b1 * m1.k * 1.3f + b2 * m2.k * 1.1f) + k->dry * (0.35f * l2 + 0.25f * x + 0.35f * l1);
        in += (1.0f - in) * 0.012f;
        x = softclip(x * drive * 1.5f) * comp + sub * softclip(1.5f * tsin(p));
        out[i] = softclip(0.8f * x) * in;
    }
    v->ph[0] = p;
    v->ph[1] = pm;
    v->ph[2] = p1;
    v->ph[3] = p2;
    v->s[4] = last;
    v->s[5] = in;
    v->s[7] = i0;
    v->u[0] = rnd;
}

/* ---- the picture: a beast made of light, all jaw: it opens as the sound does, and the sound is between its teeth.
 * Each algorithm is another beast, and opens another way ---- */

/* an eye: a slit, wider with the sound. side -1 is the left one; w across, h open */
static SMALL void slit(f32 cx, f32 cy, f32 side, f32 w, f32 h, f32 eye, f32 look)
{
    f32 q[8] = {cx - side * w, cy + 0.35f * w, cx + side * 0.15f * w, cy - h, cx + side * w, cy - 0.35f * w, cx + side * 0.23f * w, cy + h * 0.6f + 2.0f};
    g_glow(cx, cy, w + 4.0f, 0.15f + 0.5f * eye);
    g_fill(q, 4, 0.55f + 0.45f * eye);
    g_mode(G_PAINT);
    g_rect(cx + side * 2.0f - 2.0f + look, cy - h, 0.15f * w, 2.0f * h + 2.0f, 0.0f);
    g_mode(G_MAX);
}

/* n teeth on the line from x0, y0 to x1, y1, l0 long at its start and l1 at its end (l < 0: they stand up) */
static SMALL void fangs(f32 x0, f32 y0, f32 x1, f32 y1, int n, f32 l0, f32 l1, f32 a)
{
    f32 dx = (x1 - x0) / (f32)n, dy = (y1 - y0) / (f32)n, q[6];
    int i;
    for (i = 0; i < n; i++) {
        f32 l = l0 + (l1 - l0) * ((f32)i + 0.5f) / (f32)n;
        q[0] = x0 + dx * ((f32)i + 0.06f); q[1] = y0 + dy * (f32)i;
        q[2] = q[0] + dx * 0.88f; q[3] = q[1] + dy;
        q[4] = q[0] + dx * 0.44f; q[5] = q[1] + 0.5f * dy + l;
        g_fill(q, 3, a);
    }
}

/* the sound, along a line */
static SMALL void voice_line(const Vis *vis, f32 x0, f32 x1, f32 y, f32 most, f32 a)
{
    f32 px = 0.0f, py = 0.0f;
    int i;
    for (i = 0; i <= 32; i++) {
        f32 x = x0 + (x1 - x0) * (f32)i * (1.0f / 32.0f), q = y + clampf(vis->scope[(vis->scope_pos + i * 14) % SCOPE_N] * 90.0f, -most, most);
        if (i) g_line(px, py, x, q, 1.8f, a);
        px = x;
        py = q;
    }
}

/* a long head from the side, its hinge at x, y; s < 0 looks left */
static SMALL void profile(f32 x, f32 y, f32 s, f32 open, f32 bite, f32 eye, f32 lid)
{
    static const int16_t UP[14] = {-14, 14, -10, -36, 20, -58, 54, -46, 100, -32, 172, -24, 178, -4}, LO[10] = {-14, 14, 8, 36, 120, 32, 164, 20, 168, 4};
    f32 q[14], m = absf(s), up = -0.62f * open * (1.0f / 176.0f), lo = 0.42f * open * (1.0f / 176.0f);
    int i;
    for (i = 0; i < 14; i += 2) { q[i] = x + s * (f32)UP[i]; q[i + 1] = y + m * ((f32)UP[i + 1] + up * (f32)UP[i]); }
    g_poly(q, 7, 0, 2.6f, 0.85f);
    for (i = 0; i < 10; i += 2) { q[i] = x + s * (f32)LO[i]; q[i + 1] = y + m * ((f32)LO[i + 1] + lo * (f32)LO[i]); }
    g_poly(q, 5, 0, 2.6f, 0.85f);
    fangs(x + s * 26.0f, y + m * (up * 26.0f - 4.0f), x + s * 178.0f, y + m * (up * 178.0f - 4.0f), 8, m * bite * 0.5f, m * bite * 1.3f, 0.95f);
    fangs(x + s * 34.0f, y + m * (lo * 34.0f + 4.0f), x + s * 168.0f, y + m * (lo * 168.0f + 4.0f), 7, -m * bite * 0.4f, -m * bite, 0.75f);
    slit(x + s * 34.0f, y + m * (up * 34.0f - 34.0f), s > 0.0f ? -1.0f : 1.0f, 20.0f * maxf(m, 0.7f), lid * maxf(m, 0.7f), eye, 0.0f);
}

static SMALL void growl_draw(const Vis *vis)
{
    static f32 jaw, vj, eye, blink, shake;
    static uint32_t notes;
    f32 dt = vis->dt, t = vis->t, open, top, bot, env = 0.0f, sx, bite = 13.0f + 17.0f * vis->k[1], lid, look, gape, bar = 0.0f, q[32];
    int i, j, side;

    if (vis->fresh) {
        jaw = 6.0f; vj = eye = shake = 0.0f;
        blink = 2.5f;
        notes = vis->notes;
    }
    if (vis->notes != notes) { notes = vis->notes; shake = 1.0f; vj += 220.0f; }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on) env = maxf(env, vis->v[i].env);
    shake = maxf(0.0f, shake - dt * 4.0f);
    blink -= dt;
    if (blink < 0.0f) blink = 2.0f + 3.0f * rng_f(vis->rng);
    spring_z(&jaw, &vj, 7.0f + 74.0f * sat(vis->level * 2.0f) * (0.5f + 0.5f * vis->k[0]) + 8.0f * env, 17.0f, 0.5f, dt);
    jaw = clampf(jaw, 3.0f, 84.0f);
    eye += (env - eye) * minf(1.0f, dt * 9.0f);
    sx = shake * 3.0f * tsin(t * 13.0f);
    open = jaw;
    gape = open * (1.0f / 84.0f);
    lid = blink < 0.1f ? 1.0f : 5.0f + 9.0f * eye;
    look = 5.0f * tsin(t * 0.21f);
    g_origin(sx, 0.0f);

    switch (vis->algo & 7) {
    case 0:                                      /* BEAST: face to face */
        top = 140.0f - 0.42f * open;
        bot = 146.0f + 0.58f * open;
        g_glow(120.0f, 0.5f * (top + bot), 40.0f + open, 0.12f + 0.55f * eye * sat(open * 0.025f));
        {
            f32 brow[14] = {22.0f, top, 28.0f, 78.0f, 62.0f, 54.0f, 120.0f, 66.0f, 178.0f, 54.0f, 212.0f, 78.0f, 218.0f, top};
            f32 chin[8] = {22.0f, bot, 58.0f, bot + 28.0f, 182.0f, bot + 28.0f, 218.0f, bot};
            g_poly(brow, 7, 0, 2.6f, 0.85f);
            g_poly(chin, 4, 0, 2.6f, 0.85f);
            g_line(22.0f, top, 22.0f, bot, 2.0f, 0.4f);
            g_line(218.0f, top, 218.0f, bot, 2.0f, 0.4f);
        }
        for (side = -1; side <= 1; side += 2) {
            f32 l = minf(bite, 0.55f * (bot - top) + 4.0f);
            slit(120.0f + (f32)side * 48.0f, 90.0f - 0.10f * open, (f32)side, 26.0f, lid, eye, look);
            fangs(120.0f + (f32)side * 98.0f, top, 120.0f, top, 3, l * 1.3f, l * 0.6f, 0.95f);
            fangs(120.0f + (f32)side * 82.0f, bot, 120.0f, bot, 2, -l, -l * 0.7f, 0.75f);
        }
        voice_line(vis, 28.0f, 212.0f, 0.5f * (top + bot), 0.42f * (bot - top), 0.30f + 0.5f * eye);
        bar = bot + 13.0f;
        break;
    case 1:                                      /* JAW: from the side, all snap */
        g_glow(120.0f, 138.0f, 40.0f + 0.7f * open, 0.10f + 0.55f * eye * gape);
        profile(38.0f, 134.0f, 1.0f, 1.5f * open, bite, eye, lid);
        voice_line(vis, 70.0f, 214.0f, 134.0f, 0.4f * open, 0.25f + 0.5f * eye);
        bar = 214.0f;
        break;
    case 2: {                                    /* REESE: two of them, a little apart, at one another */
        f32 sway = (5.0f + 9.0f * eye) * tsin(fractf(t * 0.23f));
        g_glow(120.0f, 118.0f, 26.0f + 0.5f * open, 0.10f + 0.7f * eye);
        profile(12.0f - 0.3f * sway, 112.0f + sway, 0.53f, 2.1f * open, bite * 1.2f, eye, lid);
        profile(228.0f - 0.3f * sway, 124.0f - sway, -0.53f, 2.1f * open, bite * 1.2f, eye, lid);
        voice_line(vis, 44.0f, 196.0f, 118.0f, 0.5f * open, 0.2f + 0.6f * eye);
        bar = 196.0f;
        break;
    }
    case 3: {                                    /* TALK: only a mouth, wide for ee and round for ah */
        f32 w = 92.0f - 40.0f * gape, h = 5.0f + 0.72f * open, y = 146.0f;
        for (side = -1; side <= 1; side += 2)
            slit(120.0f + (f32)side * 40.0f, 46.0f - 0.08f * open, (f32)side, 20.0f, 0.7f * lid, eye, look);
        g_ellipse(120.0f, y, w + 8.0f, h + 11.0f, 0.0f, 0.5f + 0.2f * eye);        /* the lips */
        g_mode(G_PAINT);
        g_ellipse(120.0f, y, w - 5.0f, h, 0.0f, 0.0f);
        g_disc(120.0f, y - h - 17.0f, 11.0f, 0.0f);                                 /* (the dip in the upper one) */
        g_mode(G_MAX);
        g_ellipse(120.0f, y + h * 0.75f, (w - 14.0f) * 0.7f, h * 0.45f * gape, 0.0f, 0.38f);   /* the tongue */
        for (i = -4; i < 4; i++) {               /* flat teeth, cut to the lip */
            f32 tw = (w - 8.0f) * 0.22f, x = 120.0f + (f32)i * tw, u = absf((f32)i + 0.5f) * 0.22f, r = h * sqrtfx(1.0f - u * u);
            g_rect(x + 1.0f, y - r + 1.0f, tw - 2.0f, minf(0.55f * bite + 2.0f, 0.8f * r), 0.95f);
        }
        voice_line(vis, 126.0f - w, 114.0f + w, y + 0.1f * h, 0.5f * h, 0.35f + 0.5f * eye);
        bar = 227.0f;
        break;
    }
    case 4: {                                    /* DROID: plates that part in steps, a lamp that looks about */
        f32 o = 5.0f * (f32)(int)(open * 0.2f), scan = 120.0f + 52.0f * tsin(fractf(t * (0.15f + 0.5f * eye)));
        top = 132.0f - 0.35f * o;
        bot = 142.0f + 0.55f * o;
        {
            f32 cap[16] = {34.0f, top, 34.0f, 62.0f, 46.0f, 50.0f, 194.0f, 50.0f, 206.0f, 62.0f, 206.0f, top, 34.0f, top, 34.0f, top};
            f32 pan[8] = {46.0f, bot, 46.0f, bot + 30.0f, 194.0f, bot + 30.0f, 194.0f, bot};
            g_poly(cap, 7, 0, 2.6f, 0.85f);
            g_poly(pan, 4, 1, 2.6f, 0.85f);
        }
        g_rect(50.0f, 70.0f, 140.0f, 22.0f, 0.22f);                                 /* the visor */
        g_rect(scan - 13.0f, 81.0f - 0.8f * lid, 26.0f, 1.6f * lid, 0.6f + 0.4f * eye);
        g_glow(scan, 81.0f, 34.0f, 0.2f + 0.5f * eye);
        for (side = -1; side <= 1; side += 2) {
            f32 x = 120.0f + (f32)side * 60.0f;
            g_line(x, 50.0f, x + (f32)side * 8.0f, 28.0f, 2.2f, 0.7f);
            g_disc(x + (f32)side * 8.0f, 25.0f, 4.0f, ((int)(t * (2.0f + 8.0f * eye)) + side) & 2 ? 1.0f : 0.35f);
            g_rect(120.0f + (f32)side * 80.0f - 3.0f, top, 6.0f, bot - top + 14.0f, 0.4f);      /* the rams */
        }
        for (i = 0; i < 11; i++) {               /* square teeth, and the sound in lamps between them */
            f32 x = 54.0f + 12.0f * (f32)i, l = minf(0.45f * bite, 0.4f * (bot - top)), v = absf(vis->scope[(vis->scope_pos + i * 41) % SCOPE_N]) * 90.0f;
            g_rect(x, top, 9.0f, l, 0.95f);
            g_rect(x + 3.0f, bot - l, 9.0f, l, 0.75f);
            for (j = 0; j < 9 && (f32)j * 6.0f < minf(v, bot - top - 2.0f * l - 4.0f); j++)
                g_rect(x + 2.0f, bot - l - 6.0f - 6.0f * (f32)j, 7.0f, 3.5f, 0.3f + 0.5f * eye);
        }
        bar = bot + 14.0f;
        break;
    }
    case 5:                                      /* TEAR: three rips in the dark, and it looks through the big one */
        for (j = -1; j <= 1; j++) {
            f32 wide = (j ? 0.22f : 0.62f) * open + 2.0f, ox = 58.0f * (f32)j, len = j ? 0.62f : 1.0f;
            f32 lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
            for (i = 0; i <= 12; i++) {
                f32 u = (f32)i * (1.0f / 12.0f) - 0.5f, cx = 120.0f + ox - 92.0f * u * len, cy = 116.0f + 14.0f * (f32)j + 208.0f * u * len, w = wide * (1.0f - 4.0f * u * u);
                f32 z = ((i & 1) ? 0.45f : -0.25f) * bite * (0.25f + 0.75f * gape) * (1.0f - 4.0f * u * u) + ((i * 5 & 3) - 1.5f) * 1.6f;
                f32 v = vis->scope[(vis->scope_pos + i * 37) % SCOPE_N] * 14.0f, ax = cx - w - z + v, bx = cx + w - z + v, ay = cy - 0.4f * w, by = cy + 0.4f * w;
                if (i) {
                    q[0] = lx; q[1] = ly; q[2] = rx; q[3] = ry; q[4] = bx; q[5] = by; q[6] = ax; q[7] = ay;
                    g_fill(q, 4, 0.12f + 0.28f * eye);
                    g_line(lx, ly, ax, ay, 2.6f, 0.95f);
                    g_line(rx, ry, bx, by, 2.6f, 0.75f);
                }
                lx = ax; ly = ay; rx = bx; ry = by;
            }
        }
        {
            f32 h = blink < 0.1f ? 1.0f : 1.0f + 0.36f * open;
            g_glow(120.0f, 116.0f, 24.0f + 0.5f * open, 0.15f + 0.6f * eye);
            g_ellipse(120.0f, 116.0f, 5.0f + 0.42f * open, h, 0.0f, 1.0f);
            g_mode(G_PAINT);
            g_ellipse(120.0f + look, 116.0f, 2.0f + 0.05f * open, 0.8f * h, 0.0f, 0.0f);
            g_mode(G_MAX);
        }
        bar = 226.0f;
        break;
    case 6: {                                    /* SWAMP: two eyes on the water; what is under them comes up */
        static const int8_t BACK[20] = {-86, 0, -74, -20, -52, -32, -30, -18, -12, -14, 12, -14, 30, -18, 52, -32, 74, -20, 86, 0};
        f32 rise = 0.75f * open - 2.0f, water = 150.0f, y = water - rise + 1.5f * tsin(fractf(t * 0.3f));
        g_glow(120.0f, water - 0.4f * rise, 34.0f + open, 0.10f + 0.6f * eye * gape);
        for (i = 0; i < 20; i += 2) { q[i] = 120.0f + (f32)BACK[i]; q[i + 1] = y + (f32)BACK[i + 1]; }
        g_poly(q, 10, 0, 2.6f, 0.85f);
        for (side = -1; side <= 1; side += 2) {
            slit(120.0f + (f32)side * 52.0f, y - 14.0f, (f32)side, 17.0f, 0.7f * lid, eye, look * 0.6f);
            g_line(120.0f + (f32)side * 86.0f, y, 120.0f + (f32)side * 92.0f, water, 2.2f, 0.6f);
            g_disc(120.0f + (f32)side * 8.0f, y - 7.0f, 2.2f, 0.7f);
        }
        fangs(34.0f, y, 206.0f, y, 9, minf(bite, rise + 2.0f), minf(bite, rise + 2.0f), 0.95f);
        g_mode(G_PAINT);
        g_rect(0.0f, water, 240.0f, 90.0f, 0.0f);
        g_mode(G_MAX);
        for (j = 0; j < 4; j++) {                /* the water, moved by the sound */
            f32 px = 0.0f, py = 0.0f, y0 = water + 17.0f * (f32)j, x0 = j ? 14.0f + 62.0f * fractf((f32)j * 0.62f) : 0.0f, step = j ? 5.6f - 0.5f * (f32)j : 12.0f;
            for (i = 0; i <= 20; i++) {
                f32 x = x0 + step * (f32)i, v = y0 + 1.6f * tsin(fractf((f32)i * 0.13f + (f32)j * 0.3f + t * 0.25f)) + 26.0f * eye * vis->scope[(vis->scope_pos + (i + j * 7) * 19) % SCOPE_N];
                if (i) g_line(px, py, x, v, j ? 1.5f : 2.4f, 0.8f - 0.14f * (f32)j);
                px = x; py = v;
            }
        }
        for (i = 0; i < 4; i++) {                /* bubbles, from the deep to the top of it */
            f32 u = fractf(t * (0.22f + 0.05f * (f32)(i % 3)) + (f32)i * 0.39f);
            g_ring(48.0f + 46.0f * (f32)i + 4.0f * tsin(u * 2.0f), 236.0f - 84.0f * u, (2.0f + 1.0f * (f32)(i % 3)) * (0.6f + u * (0.6f + eye)), 1.5f, (0.35f + 0.6f * eye) * u);
        }
        bar = 226.0f;
        break;
    }
    default:                                     /* HORNET: jaws that open sideways, and wings that never rest */
        g_glow(120.0f, 170.0f, 24.0f + 0.6f * open, 0.10f + 0.6f * eye);
        for (side = -1; side <= 1; side += 2) {
            f32 s = (f32)side, o = 0.42f * open, buzz = (3.0f + 7.0f * eye) * tsin(fractf(t * 11.0f)), ex = 120.0f + s * 43.0f;
            for (i = 0; i < 3; i++) {            /* the wings */
                f32 up = -20.0f + 16.0f * (f32)i + buzz;
                g_line(120.0f + s * 84.0f, 98.0f + 4.0f * (f32)i, 120.0f + s * 118.0f, 90.0f + up, 2.0f, 0.55f - 0.12f * (f32)i);
            }
            q[0] = 120.0f + s * 12.0f; q[1] = 60.0f; q[2] = 120.0f + s * 26.0f; q[3] = 32.0f + 0.3f * buzz; q[4] = 120.0f + s * 62.0f; q[5] = 18.0f + buzz;
            g_poly(q, 3, 0, 2.6f, 0.8f);         /* the feelers */
            g_ellipse(ex, 96.0f, 30.0f, 38.0f, 2.6f, 0.9f);
            for (i = -2; i <= 2; i++)            /* an eye of many */
                for (j = -3; j <= 3; j++) {
                    f32 x = 11.0f * ((f32)i + 0.5f * (f32)(j & 1)), y = 9.5f * (f32)j, lit = fractf((f32)(i * 3 + j * 5) * 0.137f + t * 0.35f);
                    if (x * x * (1.0f / 676.0f) + y * y * (1.0f / 1156.0f) < 1.0f)
                        g_disc(ex + x, 96.0f + y, blink < 0.1f ? 1.2f : 3.0f + 1.3f * eye, 0.25f + 0.35f * eye + 0.4f * lit * lit);
                }
            q[0] = 120.0f + s * 30.0f; q[1] = 142.0f; q[2] = 120.0f + s * (40.0f + o); q[3] = 168.0f; q[4] = 120.0f + s * (28.0f + o); q[5] = 194.0f; q[6] = 120.0f + s * (4.0f + 0.7f * o); q[7] = 208.0f;
            g_poly(q, 4, 0, 5.0f, 0.95f);        /* a jaw, and its hooks */
            for (i = 0; i < 3; i++) {
                f32 y = 160.0f + 14.0f * (f32)i, x = 120.0f + s * (36.0f + (i == 2 ? -4.0f : 0.0f) + 0.95f * o), f[6] = {x, y - 5.0f, x, y + 5.0f, x - s * bite * 0.9f, y + 3.0f};
                g_fill(f, 3, 0.8f);
            }
        }
        g_line(106.0f, 128.0f, 134.0f, 128.0f, 2.4f, 0.7f);
        g_line(100.0f, 138.0f, 140.0f, 138.0f, 2.4f, 0.7f);
        voice_line(vis, 100.0f - 0.3f * open, 140.0f + 0.3f * open, 174.0f, 0.35f * open, 0.3f + 0.5f * eye);
        bar = 226.0f;
        break;
    }
    if (vis->k[3] > 0.02f)                       /* SUB: the ground under it */
        g_line(120.0f - 112.0f * vis->k[3], 237.0f, 120.0f + 112.0f * vis->k[3], 237.0f, 3.0f, 0.3f + 0.6f * eye);
    if (vis->k[2] > 0.02f)                       /* the wobble's clock */
        for (i = 0; i < 8; i++)
            g_rect(78.0f + (f32)i * 11.0f, bar, 7.0f, 4.0f, i <= (int)(vis->k[2] * 7.99f) ? 0.45f + 0.55f * (1.0f - vis->beat) : 0.15f);
    g_origin(0.0f, 0.0f);
}

const InstDef inst_growl = {
    "GROWL",
    {190, 255, 40},
    {"GROWL", "BITE", "WOBBLE", "SUB"},
    {"BEAST", "JAW", "REESE", "TALK", "DROID", "TEAR", "SWAMP", "HORNET"},
    {{55, 35, 40, 45}, 0, {1, 50, 100, 20}, {0, 55, 0, 0}, {0, 3, 10, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.34f,
    growl_block, growl_note, growl_render, 0, growl_draw,
};
