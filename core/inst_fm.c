/* FM: sines that bend sines, as Canon's do. Two pairs: the first is the body of the sound, the second a tine,
 * a breath or an octave beside it. RATIO moves what bends the body up through the whole numbers, so it stays in
 * tune; FEEDBACK lets it bend itself, from a sine to a saw to grit. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Kind {
    f32 car, mod, index, soft, keep;             /* the body: its two pitches, how far it bends (turns), s until that has gone, how much stays */
    f32 car2, mod2, index2, lvl2, life2;         /* the other pair, and s it lasts (0: as long as the first) */
    f32 fall, hold, in, back;                    /* the loudness: s, how much is held, s to come in; its own feedback */
    f32 cents, gain;
} Kind;

static const Kind KINDS[8] = {
    {1.0f, 1.0f, 0.20f, 0.70f, 0.25f, 1.0f, 14.0f, 0.13f, 0.42f, 0.35f, 1.5f, 0.00f, 0.002f, 0.00f, 1.5f, 1.05f},      /* TINES */
    {1.0f, 3.5f, 0.42f, 1.10f, 0.10f, 2.0f, 5.19f, 0.30f, 0.40f, 0.90f, 2.2f, 0.00f, 0.001f, 0.00f, 2.0f, 0.90f},      /* BELL */
    {1.0f, 1.0f, 0.52f, 0.80f, 0.60f, 1.0f, 1.0f, 0.34f, 0.60f, 0.00f, 2.5f, 0.75f, 0.045f, 0.09f, 5.0f, 0.80f},       /* BRASS */
    {0.5f, 1.0f, 0.13f, 0.03f, 0.80f, 3.0f, 6.0f, 0.10f, 0.50f, 0.00f, 9.0f, 0.95f, 0.004f, 0.04f, 1.0f, 0.95f},       /* ORGAN */
    {2.0f, 7.0f, 0.16f, 0.50f, 0.20f, 1.0f, 11.0f, 0.10f, 0.70f, 1.60f, 2.4f, 0.00f, 0.006f, 0.00f, 3.0f, 0.95f},      /* GLASS */
    {1.0f, 3.0f, 0.55f, 0.07f, 0.06f, 0.5f, 1.0f, 0.36f, 0.70f, 0.25f, 0.7f, 0.00f, 0.001f, 0.05f, 0.0f, 1.00f},       /* PLUCK */
    {1.0f, 2.0f, 0.22f, 3.00f, 0.70f, 1.0f, 3.0f, 0.12f, 0.80f, 0.00f, 6.0f, 0.90f, 0.280f, 0.00f, 9.0f, 0.90f},       /* PAD */
    {1.0f, 2.0f, 0.75f, 0.45f, 0.45f, 1.0f, 4.0f, 0.48f, 0.55f, 0.20f, 1.6f, 0.35f, 0.001f, 0.18f, 4.0f, 0.72f},       /* WIRE */
};

static const f32 STEPS[9] = {0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 9.0f};

static struct { int algo; f32 bright, times, back, fade, keep; } F;

static f32 times_of(f32 k) { return STEPS[iclamp((int)(k * 8.0f + 0.5f), 0, 8)]; }

static void fm_block(const Blk *b)
{
    F.algo = b->algo & 7;
    F.bright = 0.06f + 1.9f * b->k[0] * (0.45f + 0.55f * b->k[0]);
    F.times = times_of(b->k[1]);
    F.back = b->k[2];
    F.fade = exp2fx((b->k[3] - 0.5f) * 5.0f);    /* the falls, a sixth to six times */
    F.keep = smooth01(b->k[3] * 2.0f);           /* and what is held goes too, turned down */
}

static void fm_note(Voice *v, const Blk *b)
{
    int i;
    (void)b;
    for (i = 0; i < 6; i++)
        v->ph[i] = 0.0f;
    for (i = 0; i < 6; i++)
        v->s[i] = 0.0f;
    v->pan *= 0.8f;
}

/* what can bend that far without going round the end */
static f32 room(f32 car, f32 mod) { return maxf(0.0f, ((0.44f - car) / mod - 1.0f) * 0.159f); }

static void fm_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[F.algo];
    f32 pitch = v->pitch + b->bend, base = mtof(pitch) * b->isr, d = k->cents * 0.000289f, step = 1.0f / (f32)n, t = v->age;
    f32 f0 = minf(base * k->car * (1.0f - d), 0.42f), f1 = minf(base * k->mod * F.times * (1.0f - d), 0.44f), f2 = minf(base * k->car2 * (1.0f + d), 0.42f), f3 = minf(base * k->mod2 * (1.0f + d), 0.44f);
    f32 key = clampf(1.0f + (60.0f - pitch) * (1.0f / 48.0f), 0.35f, 1.6f), hard = VEL_FM(v) * F.bright * key;
    f32 low = v->s[0], ind = v->s[1], in2 = v->s[2], lv2 = v->s[3], a1, i1, i2, l2, hold = k->hold * F.keep;
    f32 y0 = v->s[4], y1 = v->s[5], back = 0.5f * (k->back + 0.26f * F.back * F.back + 0.04f * F.back), p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3];
    int i;

    /* where each is at the end of this block: they are walked to in a straight line */
    a1 = hold + (1.0f - hold) * exp2fx(-1.4427f * t / (k->fall * F.fade));
    a1 *= t < 8.0f * k->in ? 1.0f - exp2fx(-1.4427f * (t + (f32)n * b->isr) / k->in) : 1.0f;
    i1 = k->index * hard * (k->keep + (1.0f - k->keep) * exp2fx(-1.4427f * t / (k->soft * sqrtfx(F.fade))));
    if (k->in > 0.02f) i1 *= 0.35f + 0.65f * a1;     /* (a slow one brightens as it swells) */
    i1 = minf(i1, room(f0, f1));
    i2 = minf(k->index2 * hard, room(f2, f3));
    l2 = k->lvl2 * (k->life2 > 0.0f ? exp2fx(-1.4427f * t / (k->life2 * F.fade)) : 1.0f);
    a1 = (a1 - low) * step;
    i1 = (i1 - ind) * step;
    i2 = (i2 - in2) * step;
    l2 = (l2 - lv2) * step;
    for (i = 0; i < n; i++) {
        f32 m, x;
        p0 = fractf(p0 + f0);
        p1 = fractf(p1 + f1);
        p2 = fractf(p2 + f2);
        p3 = fractf(p3 + f3);
        low += a1; ind += i1; in2 += i2; lv2 += l2;
        m = tsin(p1 + 1.0f + back * (y0 + y1));      /* (the mean of its last two: it does not howl) */
        y1 = y0;
        y0 = m;
        x = tsin(p0 + 4.0f + ind * m) + lv2 * tsin(p2 + 4.0f + in2 * tsin(p3));
        out[i] = 0.62f * k->gain * low * x;
    }
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3;
    v->s[0] = low; v->s[1] = ind; v->s[2] = in2; v->s[3] = lv2; v->s[4] = y0; v->s[5] = y1;
    if (t > 0.1f && low < 5.0e-4f) {
        v->stage = 4;                            /* (died away: the voice is free for another) */
        v->env = 0.0f;
    }
}

/* ---- the picture: a line bent by a wave: RATIO is its ripples, BRIGHT how far they reach, FEEDBACK how sharp; and
 * the four sines as squares, a wire from what bends to what is bent. Each algorithm bends another thing ---- */
#define PTS 72
static f32 wave(f32 t) { return tsin(fractf(t + 8.0f)); }

/* a wave bent by itself */
static f32 bent(f32 a, f32 back) { return wave(a + back * wave(a)); }

static SMALL void fm_draw(const Vis *vis)
{
    static const uint8_t BELL[8][2] = {{0, 0}, {14, 2}, {24, 10}, {30, 25}, {35, 50}, {41, 78}, {51, 98}, {68, 112}};
    static f32 on, turn, bend, petals = 1.0f, kick;
    static uint32_t notes;
    const Kind *k = &KINDS[vis->algo & 7];
    f32 dt = vis->dt, xy[2 * PTS], ox[4], oy[4], env = 0.0f, back = 0.13f * vis->k[2], want = times_of(vis->k[1]) * k->mod, amp, pace[4];
    int i, j, whole;

    if (vis->fresh) { on = turn = bend = kick = 0.0f; petals = want; notes = vis->notes; }
    if (vis->notes != notes) { notes = vis->notes; kick = 1.0f; }
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on) env = maxf(env, vis->v[i].env);
    kick = maxf(0.0f, kick - dt * 3.0f);
    on += (sat(env * (0.35f + 2.0f * vis->level)) - on) * minf(1.0f, dt * 9.0f);
    bend += ((0.08f + 0.32f * vis->k[0]) * (0.35f + 0.65f * on) + 0.10f * kick - bend) * minf(1.0f, dt * 12.0f);
    turn = fractf(turn + dt * (0.02f + 0.10f * on));
    petals += (want - petals) * minf(1.0f, dt * 10.0f);
    whole = iclamp((int)(petals + 0.5f), 1, 16);
    amp = bend * smooth01(vis->algo_t);          /* (a new algorithm starts from a straight line) */
    pace[0] = k->car;
    pace[1] = minf(petals, 9.0f);
    pace[2] = k->car2;
    pace[3] = minf(k->mod2, 9.0f);

    switch (vis->algo & 7) {
    case 0:                                      /* TINES: a tuning fork, and what comes off it */
        g_glow(120.0f, 84.0f, 40.0f + 44.0f * on, 0.08f + 0.42f * on);
        for (j = -1; j <= 1; j += 2) {
            f32 s = (f32)j, sway = (1.0f + 34.0f * amp) * (0.25f + 0.75f * on) * wave(vis->t * 3.0f);
            for (i = 0; i < 16; i++) {           /* from the stem, round the bow, up the prong */
                f32 u = (f32)(i - 5) * 0.1f, a = 0.05f * (f32)i;
                xy[2 * i] = 120.0f + s * (i < 5 ? 28.0f * wave(a) : 28.0f + sway * u * u + 26.0f * amp * u * bent(u * 0.5f * (f32)iclamp(whole, 1, 6) - 2.0f * turn, back));
                xy[2 * i + 1] = i < 5 ? 134.0f + 28.0f * wave(a + 0.25f) : 134.0f - 84.0f * u;
            }
            g_poly(xy, 16, 0, 7.0f, 0.65f + 0.35f * on);
            ox[j + 1] = xy[30];
            oy[j + 1] = xy[31];
            ox[j + 2] = 120.0f + s * 92.0f;
            oy[j + 2] = 140.0f + 46.0f * wave(vis->t * 0.05f * pace[j + 2] + 0.25f * s);
            for (i = 0; i < 3; i++) {
                f32 u = fractf(8.0f * turn + (f32)i * (1.0f / 3.0f));
                g_arc(120.0f + s * 28.0f, 62.0f, 14.0f + (24.0f + 24.0f * on) * u, 0.25f - 0.25f * s - 0.11f, 0.25f - 0.25f * s + 0.11f, 1.6f, (0.25f + 0.75f * on) * (1.0f - u));
            }
        }
        g_line(120.0f, 162.0f, 120.0f, 214.0f, 9.0f, 0.65f + 0.35f * on);
        break;
    case 1: {                                    /* BELL: it swings, its lip ripples, the hum falls out of it */
        f32 a = (0.012f + 0.036f * on) * wave(vis->t * 0.45f), c = wave(a + 0.25f), s = wave(a);
        g_glow(120.0f, 110.0f, 50.0f + 50.0f * on, 0.08f + 0.42f * on);
        for (j = 2; j >= 0; j--) {
            int n = 0;
            for (i = 0; i < (j ? 49 : 62); i++, n++) {
                f32 u = (f32)i * (1.0f / 48.0f), x, y;
                if (i < 49) {                    /* the lip, left to right */
                    x = (2.0f * u - 1.0f) * (68.0f + 8.0f * (f32)j);
                    y = 112.0f + (f32)j * (13.0f + 6.0f * on) + 30.0f * amp * bent(u * (f32)iclamp(whole, 1, 12) + 4.0f * turn - 0.1f * (f32)j, back) + 36.0f * u * (1.0f - u);
                } else {                         /* and over the top, back again */
                    int p = i < 56 ? 55 - i : i - 55;
                    x = (i < 56 ? 1.0f : -1.0f) * (f32)BELL[p][0];
                    y = (f32)BELL[p][1];
                }
                xy[2 * i] = 120.0f + x * c - y * s;
                xy[2 * i + 1] = 44.0f + x * s + y * c;
            }
            g_poly(xy, n, !j, j ? 1.4f : 3.0f, j ? (0.16f + 0.5f * on) / (f32)j : 0.7f + 0.3f * on);
        }
        ox[0] = 120.0f + 2.2f * 128.0f * -s; oy[0] = 44.0f + 142.0f * c;    /* the clapper lags the bell */
        ox[1] = 120.0f; oy[1] = 34.0f;
        for (i = 2; i < 4; i++) {
            ox[i] = 120.0f + (i == 2 ? -1.0f : 1.0f) * (62.0f + 26.0f * wave(vis->t * 0.04f * pace[i] + 0.25f * (f32)i));
            oy[i] = 34.0f;                       /* (their wire is the yoke it hangs from) */
        }
        break;
    }
    case 2:                                      /* BRASS: a horn, and the wave that grows down it */
        g_glow(196.0f, 120.0f, 30.0f + 50.0f * on, 0.08f + 0.45f * on);
        for (j = 0; j < 5; j++) {                /* its two walls; then the wave, now and a moment ago */
            for (i = 0; i < 40; i++) {
                f32 u = (f32)i * (1.0f / 39.0f), h = 7.0f + 14.0f * u * u + 56.0f * u * u * u * u * u * u;
                f32 m = j < 2 ? (j ? 1.0f : -1.0f) : 2.4f * amp * bent(u * (f32)(whole + 1) - 6.0f * turn + 0.12f * (f32)(j - 2), back);
                xy[2 * i] = 22.0f + 178.0f * u;
                xy[2 * i + 1] = 120.0f + h * minf(1.0f, maxf(-1.0f, m));
            }
            g_poly(xy, 40, 0, j < 3 ? 2.8f : 1.3f, j < 2 ? 0.55f : j == 2 ? 0.7f + 0.3f * on : 0.55f - 0.15f * (f32)(j - 2));
        }
        g_ellipse(200.0f, 120.0f, 12.0f + 3.0f * kick, 77.0f, 2.8f, 0.6f + 0.4f * on);
        for (i = 0; i < 4; i++) {                /* the valves, each worked by its sine */
            ox[i] = 62.0f + 24.0f * (f32)i;
            oy[i] = 84.0f + (4.0f + 9.0f * on) * wave(vis->t * 0.12f * pace[i] + 0.25f * (f32)i);
            g_line(ox[i], oy[i], ox[i], 112.0f, 3.0f, 0.45f);
        }
        break;
    case 3:                                      /* ORGAN: the four sines apart, one over the other */
        g_glow(120.0f, 120.0f, 50.0f + 40.0f * on, 0.06f + 0.30f * on);
        for (j = 0; j < 4; j++) {
            f32 y = 48.0f + 48.0f * (f32)j, many = 0.5f + 0.5f * (f32)iclamp((int)(pace[j] + 0.5f), 1, 9), at = 0.5f + 0.42f * wave(vis->t * 0.03f + 0.17f * (f32)j);
            f32 h = (j & 1 ? 34.0f : 46.0f) * amp, run = (j & 1 ? -4.0f : 4.0f) * turn;
            for (i = 0; i < 48; i++) {
                f32 u = (f32)i * (1.0f / 47.0f);
                xy[2 * i] = 14.0f + 212.0f * u;
                xy[2 * i + 1] = y - h * bent(u * many + run, back);
            }
            g_poly(xy, 48, 0, j & 1 ? 1.5f : 3.0f, j & 1 ? 0.45f + 0.3f * on : 0.7f + 0.3f * on);
            ox[j] = 14.0f + 212.0f * at;
            oy[j] = y - h * bent(at * many + run, back);
        }
        break;
    default:                                     /* GLASS: a ring with petals, and the sines going round it */
        g_glow(120.0f, 120.0f, 50.0f + 60.0f * on, 0.10f + 0.5f * on);
        g_ring(120.0f, 120.0f, 104.0f, 1.2f, 0.22f);
        for (j = 2; j >= 0; j--) {               /* three rings: the note, and where it was a moment ago */
            f32 size = 66.0f + 9.0f * kick - 17.0f * (f32)j, lag = turn - 0.022f * (f32)j;
            for (i = 0; i < PTS; i++) {
                f32 a = (f32)i * (1.0f / (f32)PTS), r = size * (1.0f + amp * bent(a * (f32)whole + 2.0f * turn, back));
                xy[2 * i] = 120.0f + r * wave(a + lag);
                xy[2 * i + 1] = 120.0f - r * wave(a + lag + 0.25f);
            }
            g_poly(xy, PTS, 1, j ? 1.3f : 2.8f, j ? 0.42f - 0.12f * (f32)j : 0.7f + 0.3f * on);
        }
        for (i = 0; i < 4; i++) {
            f32 a = vis->t * 0.03f * pace[i] + 0.25f * (f32)i;
            ox[i] = 120.0f + 104.0f * wave(a);
            oy[i] = 120.0f - 104.0f * wave(a + 0.25f);
        }
        g_rect(120.0f - 4.0f - 5.0f * on, 120.0f - 4.0f - 5.0f * on, 8.0f + 10.0f * on, 8.0f + 10.0f * on, 0.5f + 0.5f * on);
        break;
    case 5: {                                    /* PLUCK: one string over a sound hole, pulled aside and let go */
        g_glow(120.0f, 120.0f, 44.0f + 20.0f * on, 0.10f + 0.5f * on);
        g_ring(120.0f, 120.0f, 50.0f, 3.0f, 0.40f + 0.4f * on);
        g_ring(120.0f, 120.0f, 60.0f + 6.0f * kick, 1.3f, 0.25f + 0.5f * kick);
        for (j = 2; j >= 0; j--) {
            f32 swing = wave(vis->t * 2.6f - 0.13f * (f32)j);
            for (i = 0; i < 48; i++) {
                f32 u = (f32)i * (1.0f / 47.0f), d = 60.0f * kick * swing * (u < 0.3f ? u * (1.0f / 0.3f) : (1.0f - u) * (1.0f / 0.7f));
                d += 300.0f * amp * (0.8f + 0.2f * on) * u * (1.0f - u) * (0.35f * swing + 0.65f * bent(0.5f * u * (f32)(whole + 1) - 3.0f * turn - 0.10f * (f32)j, back)) * 0.6f;
                xy[2 * i] = 26.0f + 188.0f * u + 0.64f * d;
                xy[2 * i + 1] = 198.0f - 156.0f * u + 0.77f * d;
            }
            g_poly(xy, 48, 0, j ? 1.3f : 3.0f, j ? 0.5f - 0.13f * (f32)j : 0.7f + 0.3f * on);
        }
        for (i = 0; i < 4; i++) {                /* the pegs, and two sines that swing about them */
            f32 a = vis->t * 0.04f * pace[i] + 0.5f * (f32)i;
            ox[i] = (i < 2 ? 26.0f : 214.0f) + (i & 1 ? 26.0f * wave(a) * (i < 2 ? 0.5f : -0.5f) : 0.0f);
            oy[i] = i < 2 ? 198.0f - (i & 1 ? 70.0f + 22.0f * wave(a + 0.25f) : 0.0f) : 42.0f + (i & 1 ? 70.0f + 22.0f * wave(a + 0.25f) : 0.0f);
        }
        break;
    }
    case 6:                                      /* PAD: a slow sea in three swells, the sines afloat on it */
        g_glow(120.0f, 84.0f, 40.0f + 40.0f * on, 0.08f + 0.45f * on);
        for (j = 0; j < 3; j++) {
            f32 y = 122.0f + 36.0f * (f32)j - 14.0f * on, h = (26.0f + 14.0f * (f32)j) * (0.12f + 1.3f * amp);
            f32 many = 0.6f + 0.25f * (f32)whole + 0.2f * (f32)j, run = (j & 1 ? -2.0f : 2.0f) * turn + 0.3f * (f32)j;
            for (i = 0; i < 31; i++) {
                xy[2 * i] = 8.0f * (f32)i;
                xy[2 * i + 1] = y - h * bent((f32)i * (1.0f / 30.0f) * many + run, back);
            }
            for (i = 0; i < 240; i++)
                g_vspan(i, lerpf(xy[2 * (i >> 3) + 1], xy[2 * (i >> 3) + 3], (f32)(i & 7) * 0.125f), 240.0f, 0.10f + 0.11f * (f32)j + 0.10f * on);
            g_poly(xy, 31, 0, 1.6f + 0.6f * (f32)j, 0.45f + 0.15f * (f32)j + 0.25f * on);
            if (j < 2) {
                f32 at = 0.5f + 0.36f * wave(vis->t * 0.02f + 0.45f * (f32)j);
                ox[2 * j] = 240.0f * at;
                oy[2 * j] = y - 7.0f - h * bent(at * many + run, back);
                ox[2 * j + 1] = ox[2 * j] + 16.0f * wave(vis->t * 0.03f * pace[2 * j + 1]);
                oy[2 * j + 1] = 58.0f + 10.0f * wave(vis->t * 0.05f + 0.3f * (f32)j);
            }
        }
        break;
    case 7:                                      /* WIRE: a tangle, the sines running along it */
        g_glow(120.0f, 120.0f, 50.0f + 50.0f * on, 0.06f + 0.40f * on);
        for (i = 0; i < PTS + 4; i++) {
            f32 a = i < PTS ? (f32)i * (1.0f / (f32)PTS) : vis->t * 0.02f * minf(pace[i - PTS], 4.0f) + 0.25f * (f32)(i - PTS), p = (f32)iclamp(whole, 1, 4);
            f32 size = 78.0f + 8.0f * kick, x = 120.0f + size * wave(a * p + turn), y = 120.0f + size * wave(a * (p + 1.0f) + 0.1f);
            f32 out = 1.0f + 0.45f * amp * bent(a * 9.0f + 6.0f * turn, back);
            x = 120.0f + (x - 120.0f) * out;
            y = 120.0f + (y - 120.0f) * out;
            if (i < PTS) { xy[2 * i] = x; xy[2 * i + 1] = y; }
            else { ox[i - PTS] = x; oy[i - PTS] = y; }
        }
        g_poly(xy, PTS, 1, 2.8f, 0.7f + 0.3f * on);
        break;
    }
    for (i = 0; i < 4; i++) {                    /* the operators: a wire from what bends to what is bent */
        f32 s = i & 1 ? 9.0f : 13.0f;
        if (i & 1) g_line(ox[i - 1], oy[i - 1], ox[i], oy[i], 1.2f, 0.18f + 0.5f * on);
        g_rect(ox[i] - 0.5f * s, oy[i] - 0.5f * s, s, s, i & 1 ? 0.6f + 0.4f * kick : 1.0f);
    }
}

const InstDef inst_fm = {
    "FM",
    {60, 215, 255},
    {"BRIGHT", "RATIO", "FEEDBACK", "FADE"},
    {"TINES", "BELL", "BRASS", "ORGAN", "GLASS", "PLUCK", "PAD", "WIRE"},
    {{50, 13, 10, 50}, 0, {0, 50, 100, 42}, {0, 55, 0, 0}, {8, 50, 28, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.34f,
    fm_block, fm_note, fm_render, 0, fm_draw,
};
