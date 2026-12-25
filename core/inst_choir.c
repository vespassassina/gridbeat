/* CHOIR: a voice is a buzz in a throat. Two of them a shade apart, breath over them, and four resonances
 * that a mouth would make; VOWEL walks them from OO through AH to EE. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

#define LINE 384

/* the three tones of a mouth in Hz, and how loud: OO OH AH EH EE */
static const f32 MOUTH[5][6] = {
    {330.0f, 760.0f, 2300.0f,  1.00f, 0.42f, 0.10f},
    {450.0f, 880.0f, 2500.0f,  1.00f, 0.60f, 0.14f},
    {760.0f, 1180.0f, 2700.0f, 1.00f, 0.75f, 0.26f},
    {530.0f, 1800.0f, 2600.0f, 1.00f, 0.60f, 0.42f},
    {300.0f, 2250.0f, 3050.0f, 1.00f, 0.55f, 0.50f},
};

typedef struct Kind {
    f32 size;                                    /* the throat: over 1, a smaller one */
    f32 q;                                       /* how narrow its tones are */
    f32 under;                                   /* how much of an octave below */
    f32 air;
    f32 vib, rate;                               /* semitones, turns a second */
    f32 rise;                                    /* seconds */
    f32 walk, pace;                              /* the vowel moving by itself: how far, turns a second */
    uint8_t robot;                               /* 1: a square throat, and vowels that jump on the beat */
    uint8_t over;                                /* 1: one tone of the note sung out over it */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {1.00f, 9.0f,  0.00f, 0.10f, 0.16f, 5.1f, 0.10f, 0.04f, 0.15f, 0, 0, 1.07f},     /* CHOIR */
    {1.34f, 7.0f,  0.00f, 0.22f, 0.03f, 4.6f, 0.06f, 0.00f, 0.00f, 0, 0, 1.38f},     /* BOYS */
    {0.80f, 11.0f, 1.10f, 0.05f, 0.06f, 4.2f, 0.16f, 0.05f, 0.10f, 0, 0, 0.93f},     /* MONKS */
    {1.05f, 14.0f, 0.00f, 0.00f, 0.00f, 0.0f, 0.004f, 0.50f, 2.0f, 1, 0, 0.79f},     /* ROBOT */
    {1.10f, 8.0f,  0.00f, 1.30f, 0.08f, 4.8f, 0.08f, 0.08f, 0.20f, 0, 0, 1.23f},     /* WHISPER */
    {1.18f, 12.0f, 0.00f, 0.06f, 0.42f, 5.9f, 0.07f, 0.02f, 0.20f, 0, 0, 1.08f},     /* DIVA */
    {0.90f, 10.0f, 0.60f, 0.04f, 0.04f, 4.0f, 0.05f, 0.00f, 0.00f, 0, 1, 0.87f},     /* THROAT */
    {1.00f, 18.0f, 0.00f, 0.45f, 0.22f, 3.4f, 0.45f, 0.34f, 0.23f, 0, 0, 1.39f},     /* GHOST */
};

static f32 line[LINE], turn_a, turn_b;
static int head;

static void fade(Voice *v, f32 k)                /* FADE moves the release about where the ENV page has it */
{
    if (v->stage == 4 && v->env > 0.0f && v->env_prev > 0.0f) {
        f32 q = 1.0f - v->env / v->env_prev;
        if (q < 0.25f)                           /* (more is the engine taking the voice back) */
            v->env = v->env_prev * (1.0f - minf(0.4f, q * exp2fx((0.5f - k) * 6.0f)));
    }
}

static f32 vowel_at(const Kind *k, f32 knob, f32 beats, f32 age, f32 r)
{
    if (k->robot)                                /* a word of four, two to the beat */
        return clampf(knob + k->walk * (f32)(((int)(beats * k->pace) * 3) & 3) * 0.33f - 0.5f * k->walk, 0.0f, 1.0f);
    return clampf(knob + k->walk * tsin(fractf(age * k->pace + r)), 0.0f, 1.0f);
}

static void choir_block(const Blk *b) { (void)b; }

static void choir_note(Voice *v, const Blk *b)
{
    int i;
    if (!v->u[0]) v->u[0] = 0xC4012001u + v->idx * 6101u;
    if (v->env < 0.001f) {
        for (i = 0; i < 14; i++) v->s[i] = 0.0f;
        v->ph[0] = v->r1;
        v->ph[1] = v->r2;
        v->s[13] = b->k[0];
    }
    v->s[10] *= 0.4f;
}

static void choir_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    f32 dt = (f32)n * b->isr, per = 1.0f / (f32)n, wide = b->k[2], breath = b->k[1], g[3], l0, dl, p, f0, f1, u, tilt, air, loud, sung = 0.0f, d;
    uint32_t rnd = v->u[0];
    Svf t[4];
    int i, j;

    u = vowel_at(k, b->k[0], v->age * b->bpm * (1.0f / 60.0f), v->age, v->r1);
    v->s[13] += (u - v->s[13]) * onepole_k(k->robot ? 0.008f : 0.05f, 1.0f / dt);
    u = clampf(v->s[13], 0.0f, 1.0f) * 4.0f;
    j = iclamp((int)u, 0, 3);
    u -= (f32)j;
    d = 1.0f + 0.05f * (v->r2 - 0.5f) * (0.4f + wide);                          /* no two singers have the same head */
    for (i = 0; i < 3; i++) {
        f32 fc = lerpf(MOUTH[j][i], MOUTH[j + 1][i], u) * k->size * d, q = k->q * (i ? 1.0f : 0.6f);
        svf_set(&t[i], fc, q, b->isr);
        g[i] = lerpf(MOUTH[j][3 + i], MOUTH[j + 1][3 + i], u) / (i ? 2.2f : 1.6f);
    }
    p = v->pitch + b->bend;
    p += k->vib * (0.35f + 1.1f * wide) * smooth01(clampf(v->age * 1.8f - 0.25f, 0.0f, 1.0f)) * tsin(fractf(v->age * (k->rate + 0.6f * (v->r1 - 0.5f)) + v->r2));
    if (!k->robot)
        p -= 0.5f * exp2fx(-v->age * 26.0f);     /* it finds the note from a little under */
    f0 = minf(mtof(p - 0.11f * wide - 0.01f) * b->isr, 0.25f);
    f1 = minf(mtof(p + 0.11f * wide + 0.01f - (k->under > 0.0f ? 12.0f : 0.0f)) * b->isr, 0.25f);
    if (k->over) {                               /* the throat closes round one of the note's own tones, and VOWEL picks it */
        int h = 5 + (int)(v->s[13] * 7.0f + 0.5f + 1.4f * tsin(fractf(v->age * 0.21f)));
        sung = minf(mtof(p) * (f32)h, 5200.0f);
        svf_set(&t[3], sung, 30.0f, b->isr);
    } else
        svf_set(&t[3], 3600.0f * k->size, 5.0f, b->isr);
    tilt = minf(0.7f, 2200.0f * b->isr * H1_TAU * (0.7f + 0.6f * VEL_FM(v)));
    air = (k->air * 0.5f + 1.5f * breath * breath) * 0.55f;
    loud = 1.0f - 0.55f * breath * minf(1.0f, 0.5f + k->air);
    v->s[10] += (1.02f - v->s[10]) * onepole_k(k->rise * 0.6f, 1.0f / dt);
    if (v->s[10] > 1.0f) v->s[10] = 1.0f;
    l0 = v->s[11];
    dl = (v->s[10] - l0) * per;
    v->s[11] = v->s[10];
    for (i = 0; i < n; i++) {
        f32 x, w, lp, bp, y, a0;
        v->ph[0] += f0; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        v->ph[1] += f1; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        if (k->robot)
            x = 0.7f * (pulse_bl(v->ph[0], f0, 0.18f) + 0.7f * pulse_bl(v->ph[1], f1, 0.18f));
        else
            x = saw_bl(v->ph[0], f0) + (k->under > 0.0f ? k->under : 1.0f) * saw_bl(v->ph[1], f1);
        w = noise_s(&rnd);
        a0 = v->ph[0] < 0.5f ? 1.0f : 0.55f;     /* the breath comes in puffs, with the throat */
        v->s[8] += (x * 0.6f * loud - v->s[8]) * tilt;
        x = v->s[8] + air * w * a0;
        y = 0.10f * v->s[8];
        SVF_TICK(t[0], &v->s[0], x, lp, bp); y += g[0] * bp;
        SVF_TICK(t[1], &v->s[2], x, lp, bp); y += g[1] * bp;
        SVF_TICK(t[2], &v->s[4], x, lp, bp); y += g[2] * bp;
        SVF_TICK(t[3], &v->s[6], x, lp, bp); y += (k->over ? 0.30f : 0.05f) * bp;
        (void)lp;
        y += 0.10f * air * (w - v->s[12]);       /* and some of it goes past the mouth */
        v->s[12] = w;
        out[i] = softclip(y * 0.42f) * l0 * k->lvl * 1.5f;
        l0 += dl;
    }
    v->u[0] = rnd;
    fade(v, b->k[3]);
}

static f32 tap(f32 back)
{
    int i = (int)back, a = head - i, c;
    f32 u = back - (f32)i;
    if (a < 0) a += LINE;
    c = a ? a - 1 : LINE - 1;
    return line[a] + (line[c] - line[a]) * u;
}

static void choir_post(const Blk *b, f32 *l, f32 *r, int n)        /* WIDTH: the ones standing behind, left and right */
{
    f32 wide = b->k[2], deep = 90.0f * wide, dt = (f32)n * b->isr, per = 1.0f / (f32)n, wet = 0.70f * wide, dry = 1.0f - 0.25f * wide;
    f32 a = 190.0f + deep * tsin(turn_a), c = 230.0f + deep * tsin(turn_b), sa, sc;
    int i;
    turn_a = fractf(turn_a + dt * 0.47f);
    turn_b = fractf(turn_b + dt * 0.61f);
    sa = (190.0f + deep * tsin(turn_a) - a) * per;
    sc = (230.0f + deep * tsin(turn_b) - c) * per;
    for (i = 0; i < n; i++) {
        if (++head >= LINE) head = 0;
        line[head] = 0.5f * (l[i] + r[i]);
        l[i] = dry * l[i] + wet * tap(a);
        r[i] = dry * r[i] + wet * tap(c);
        a += sa;
        c += sc;
    }
}

/* ---- the picture: machines that sing. A head of light cells; its mouth is the vowel, as open as it is loud.
 * Who stands there, and how they move, is the algorithm's ---- */
typedef struct Sing {                            /* what every scene is drawn from */
    f32 t, loud, round, jaw, blink, sway, breath, wide, beat, vowel;
    f32 open[5];
} Sing;

static f32 wav(f32 t) { return tsin(fractf(t)); }

static SMALL void erase(const f32 *xy, int n)    /* what stands in front hides what is behind it */
{
    g_mode(G_PAINT);
    g_fill(xy, n, 0.0f);
    g_mode(G_MAX);
}

static SMALL void eyes(f32 cx, f32 cy, f32 apart, f32 w, f32 h, f32 a)
{
    g_rect(cx - apart - 0.5f * w, cy - 0.5f * h, w, h, a);
    g_rect(cx + apart - 0.5f * w, cy - 0.5f * h, w, h, a);
}

static SMALL void mouth(const Sing *g, f32 cx, f32 cy, f32 s, f32 a, f32 open)
{
    f32 mw = lerpf(29.0f, 11.0f, g->round) * s, mh = (3.0f + open * lerpf(12.0f, 19.0f, g->round)) * s;
    int i;
    g_ellipse(cx, cy, mw, mh, 3.2f * s + 0.4f, a);
    for (i = -2; i <= 2; i++) {                  /* the throat's own meter, in the mouth */
        f32 x = (f32)i * mw * 0.32f, y = mh * 0.62f * (1.0f - 0.18f * (f32)(i * i));
        if (y > 2.0f)
            g_line(cx + x, cy - y, cx + x, cy + y, 2.2f * s, a * 0.6f * open);
    }
}

/* c: how much of the corners is cut; lean: the antenna's, in pixels */
static SMALL void head_at(const Sing *g, f32 cx, f32 cy, f32 s, f32 a, f32 open, f32 c, f32 ew, f32 eh, f32 lean)
{
    f32 w = 46.0f * s, h = 54.0f * s, d = 2.0f * c, box[16];
    c *= s; d = minf(d, 34.0f) * s;
    box[0] = cx - w + c; box[1] = cy - h;     box[2] = cx + w - c;  box[3] = cy - h;
    box[4] = cx + w;     box[5] = cy - h + c; box[6] = cx + w;      box[7] = cy + h - d;
    box[8] = cx + w - d; box[9] = cy + h;     box[10] = cx - w + d; box[11] = cy + h;
    box[12] = cx - w;    box[13] = cy + h - d; box[14] = cx - w;    box[15] = cy - h + c;
    erase(box, 8);
    g_glow(cx, cy, 78.0f * s, a * (0.12f + 0.45f * open));
    g_poly(box, 8, 1, 3.4f * s + 0.6f, a);
    eyes(cx, cy - 14.0f * s, 21.0f * s, ew * s, maxf(1.5f, eh * s * g->blink), a);
    mouth(g, cx, cy + 24.0f * s, s, a, open);
    g_line(cx - w - 5.0f * s, cy - 14.0f * s, cx - w - 5.0f * s, cy + 6.0f * s, 4.0f * s, a * 0.7f);
    g_line(cx + w + 5.0f * s, cy - 14.0f * s, cx + w + 5.0f * s, cy + 6.0f * s, 4.0f * s, a * 0.7f);
    g_line(cx, cy - h, cx + lean, cy - h - 11.0f * s, 2.6f * s, a * 0.8f);
    g_rect(cx + lean - 4.0f * s, cy - h - 18.0f * s, 8.0f * s, 8.0f * s, a * (0.45f + 0.55f * open));
}

/* BREATH: what comes out with the voice, from x, y out to dx, dy away, spreading */
static SMALL void puffs(const Sing *g, f32 x, f32 y, f32 dx, f32 dy, f32 fan, f32 a)
{
    int i;
    for (i = 0; i < 9; i++) {
        f32 u = fractf(g->t * 0.55f + (f32)(i * 5 % 9) * (1.0f / 9.0f)), s = 7.0f * (1.0f - u) + 1.5f, f = (f32)(i - 4) * fan * (0.3f + 0.7f * u);
        g_rect(x + dx * u + (absf(dy) > absf(dx) ? f : 0.0f) - 0.5f * s, y + dy * u + (absf(dy) > absf(dx) ? 0.0f : f) - 0.5f * s, s, s, a * (1.0f - u));
    }
}

static SMALL void s_choir(const Sing *g)         /* one in front, two behind */
{
    f32 side = 58.0f + 20.0f * g->wide;
    puffs(g, 120.0f, 176.0f, 0.0f, 52.0f, 34.0f, g->breath * g->loud);
    head_at(g, 120.0f - side, 92.0f + 3.0f * g->sway, 0.62f, 0.50f + 0.25f * (f32)(g->open[1] > 0.05f), g->open[1], 12.0f, 10.0f, 13.0f, 0.0f);
    head_at(g, 120.0f + side, 92.0f - 3.0f * g->sway, 0.62f, 0.50f + 0.25f * (f32)(g->open[2] > 0.05f), g->open[2], 12.0f, 10.0f, 13.0f, 0.0f);
    head_at(g, 120.0f, 132.0f + 2.0f * g->sway, 1.0f, 1.0f, g->open[0], 12.0f, 10.0f, 13.0f, 0.0f);
}

static SMALL void s_boys(const Sing *g)          /* five small ones on two steps; who sings, hops */
{
    static const int8_t AT[5] = {0, -1, 1, -2, 2};
    int i;
    for (i = 4; i >= 0; i--) {
        int back = i > 2;
        f32 x = 120.0f + (f32)AT[i] * (back ? 20.0f + 5.0f * g->wide : 62.0f + 14.0f * g->wide), y = back ? 82.0f : 168.0f;
        f32 hop = absf(wav(g->t * 1.3f + 0.21f * (f32)i)) * minf(1.0f, g->open[i] * 2.5f), lean = 5.0f * wav(g->t * (0.4f + 1.6f * hop) + 0.3f * (f32)i);
        g_line(x - 22.0f, y + 29.0f, x + 22.0f, y + 29.0f, 3.0f, 0.35f + 0.5f * (1.0f - hop) * minf(1.0f, g->open[i] * 3.0f));
        head_at(g, x, y - 24.0f * hop, 0.47f, back ? 0.7f : 1.0f, g->open[i], 20.0f, 12.0f, 16.0f, lean);
        puffs(g, x, y - 34.0f, 0.0f, -34.0f, 5.0f, g->breath * g->open[i]);
    }
}

static SMALL void s_monks(const Sing *g)         /* hoods and robes to the floor, bowing slowly over candles */
{
    int i, j;
    for (i = 2; i >= 0; i--) {
        static const f32 HALF[8] = {0.0f, -76.0f, 30.0f, -50.0f, 45.0f, -4.0f, 68.0f, 178.0f};
        f32 xy[14], s = i ? 0.80f : 1.0f, a = i ? 0.55f : 1.0f, o = g->open[i], bow = 5.0f + 5.0f * wav(g->t * 0.13f - 0.12f * (f32)i);
        f32 cx = 120.0f + (i == 0 ? 0.0f : i == 1 ? -1.0f : 1.0f) * (60.0f + 18.0f * g->wide), cy = (i ? 104.0f : 112.0f) + bow, fy = cy + 0.6f * bow;
        for (j = 0; j < 4; j++) {
            xy[2 * j] = cx + HALF[2 * j] * s;
            xy[2 * j + 1] = cy + HALF[2 * j + 1] * s;
            if (j) { xy[14 - 2 * j] = cx - HALF[2 * j] * s; xy[15 - 2 * j] = xy[2 * j + 1]; }
        }
        erase(xy, 7);
        g_poly(xy, 7, 1, 3.6f * s, a);
        g_glow(cx, fy, 40.0f * s, a * (0.10f + 0.6f * o));
        g_ellipse(cx, fy - 6.0f * s, 29.0f * s, 37.0f * s, 2.2f, a * 0.6f);
        eyes(cx, fy - 12.0f * s, 12.0f * s, 13.0f * s, 3.0f, a * (0.6f + 0.4f * o));
        mouth(g, cx, fy + 10.0f * s, 0.55f * s, a, o);
        g_line(cx, cy + 48.0f * s, cx, 240.0f, 1.6f, a * 0.45f);
    }
    for (i = -1; i <= 1; i += 2) {               /* BREATH bends the flames */
        f32 x = 120.0f + (f32)i * 86.0f, h = 12.0f + 16.0f * g->loud + 2.0f * wav(g->t * 2.3f + 0.3f * (f32)i), dx = (3.0f + 14.0f * g->breath * g->loud) * wav(g->t * 1.1f) + 8.0f * (f32)i * g->breath * g->loud;
        g_rect(x - 5.0f, 206.0f, 10.0f, 34.0f, 0.8f);
        g_glow(x, 192.0f, 26.0f, 0.35f + 0.35f * g->loud);
        g_disc(x, 199.0f, 4.5f, 1.0f);
        g_beam(x, 198.0f, x + dx, 198.0f - h, 9.0f, 1.0f, 1.0f, 1.0f, 0.0f);
    }
}

static SMALL void s_robot(const Sing *g)         /* one face the size of the screen: a visor, and a mouth of cells */
{
    static const f32 MID[5] = {0.0f, 0.15f, 0.45f, 0.75f, 1.0f};
    f32 o = g->open[0], jerk = (f32)(((int)(g->beat * 4.0f) * 3 & 3) - 1) * 4.0f * minf(1.0f, o * 3.0f), x = 120.0f + jerk, scan = 58.0f * wav(g->t * 0.22f);
    f32 ear = 7.0f + 13.0f * g->wide;
    int i, j;
    scan = (f32)ifloor(scan * (1.0f / 14.5f) + 0.5f) * 14.5f;
    { f32 box[8] = {x - 88.0f, 36.0f, x + 88.0f, 36.0f, x + 88.0f, 212.0f, x - 88.0f, 212.0f}; g_poly(box, 4, 1, 5.0f, 1.0f); }
    { f32 vis_[8] = {x - 72.0f, 62.0f, x + 72.0f, 62.0f, x + 72.0f, 100.0f, x - 72.0f, 100.0f}; g_poly(vis_, 4, 1, 2.5f, 0.7f); }
    for (i = 0; i < 9; i++)
        g_rect(x - 65.0f + 14.5f * (f32)i, 71.0f, 13.0f, 20.0f * g->blink, maxf(0.12f, 1.0f - 0.028f * absf(-58.5f + 14.5f * (f32)i - scan)));
    for (i = -1; i <= 1; i += 2) {
        g_rect(x + (f32)i * (90.0f + 0.5f * ear) - 0.5f * ear, 100.0f, ear, 44.0f, 0.55f);
        g_line(x + (f32)i * 40.0f, 36.0f, x + (f32)i * 40.0f, 24.0f - 12.0f * o, 3.0f, 0.8f);
        g_rect(x + (f32)i * 40.0f - 5.0f, 14.0f - 12.0f * o, 10.0f, 10.0f, 0.5f + 0.5f * o);
    }
    for (i = -4; i <= 4; i++) {                  /* the vowel is where the bars stand up; BREATH speckles them */
        f32 at = (f32)(i + 4) * 0.125f, k = 0.0f, h;
        for (j = 0; j < 5; j++) k = maxf(k, (1.0f - 3.0f * absf(at - fractf(MID[j] * 0.8f + g->vowel * 0.7f))) * (1.0f - 0.12f * (f32)j));
        h = o * (1.2f + 3.0f * maxf(0.0f, k)) + g->breath * g->loud * absf(wav(g->t * 3.1f + 0.37f * (f32)(i * i + i)));
        for (j = -2; j <= 2; j++)
            g_rect(x + 14.5f * (f32)i - 6.0f, 154.0f + 13.0f * (f32)j - 5.0f, 12.0f, 10.0f, (f32)(j < 0 ? -j : j) * 1.2f < h ? 1.0f : j ? 0.10f : 0.45f);
    }
}

static SMALL void s_whisper(const Sing *g)       /* one in profile, breathing into another's ear */
{
    static const int8_t SIDE[24] = {-36, -64, 30, -64, 42, -48, 42, -18, 58, 8, 42, 14, 42, 24, 42, 40, 30, 62, -18, 62, -38, 36, -52, 0};
    f32 xy[24], o = g->open[0], in = 10.0f - 10.0f * g->wide, lx = 56.0f + in + 5.0f * o, ly = 122.0f + 2.0f * g->sway, rx = 200.0f - in, ry = 146.0f - 2.0f * g->sway;
    int i;
    for (i = 0; i < 12; i++) { xy[2 * i] = lx + (f32)SIDE[2 * i]; xy[2 * i + 1] = ly + (f32)SIDE[2 * i + 1]; }
    xy[12] -= 16.0f * o; xy[13] += 4.0f;         /* the lips part */
    g_glow(lx, ly, 66.0f, 0.10f + 0.4f * o);
    g_poly(xy, 12, 1, 3.8f, 1.0f);
    g_rect(lx + 14.0f, ly - 26.0f, 11.0f, maxf(2.0f, (15.0f - 10.0f * o) * g->blink), 1.0f);
    g_line(lx - 16.0f, ly - 12.0f, lx - 16.0f, ly + 12.0f, 5.0f, 0.6f);
    g_line(lx - 6.0f, ly - 64.0f, lx - 6.0f, ly - 77.0f, 2.8f, 0.8f);
    g_rect(lx - 11.0f, ly - 87.0f, 10.0f, 10.0f, 0.5f + 0.5f * o);
    head_at(g, rx, ry, 0.60f, 0.70f, 0.0f, 12.0f, 11.0f + 5.0f * o, 9.0f + 14.0f * o, 9.0f * o);
    for (i = 0; i < 3; i++)                      /* the ear, turned to it */
        g_arc(rx - 30.0f, ry, 8.0f + 6.0f * (f32)i, 0.36f, 0.64f, 2.2f, 0.25f + 0.75f * o * (0.5f + 0.5f * wav(g->t * 1.6f + 0.25f * (f32)i)));
    for (i = 0; i < 16; i++) {                   /* what is said goes over in a wave: BREATH lets it stray */
        f32 u = fractf(g->t * 0.42f + (f32)(i * 7 & 15) * 0.0625f), s = 3.0f + 4.0f * wav(0.5f * u) * (0.6f + g->breath);
        f32 x = lerpf(lx + 46.0f, rx - 40.0f, u), y = lerpf(ly + 23.0f, ry, u) + (9.0f + 44.0f * g->breath) * wav(0.5f * u) * wav(0.37f * (f32)i + 0.3f * u);
        g_rect(x - 0.5f * s, y - 0.5f * s, s, s, minf(1.0f, 0.14f + o * (0.7f + g->breath)) * wav(0.5f * u + 0.02f));
    }
}

static SMALL void s_diva(const Sing *g)          /* alone in the light: a gown, and arms that go up with the note */
{
    f32 o = g->open[0], x = 120.0f + 3.0f * o * wav(g->t * 5.9f), up = minf(1.0f, o * 1.6f), hem = 40.0f + 26.0f * g->wide;
    int i, j;
    static const f32 LIGHT[8] = {106.0f, 0.0f, 134.0f, 0.0f, 196.0f, 222.0f, 44.0f, 222.0f};
    g_fillv(LIGHT, 4, 0.0f, 0.22f + 0.16f * g->loud, 222.0f, 0.05f + 0.09f * g->loud);
    g_ellipse(120.0f, 224.0f, 78.0f, 11.0f, 2.0f, 0.35f + 0.4f * g->loud);
    for (i = 0; i < 5; i++) {                    /* the gown, falling in folds */
        f32 k = (f32)(i - 2) * 0.5f;
        g_beam(x + 10.0f * k, 126.0f, 120.0f + hem * k + 4.0f * wav(g->t * 0.35f + 0.2f * k), 224.0f, 2.0f, 4.0f, 0.9f, i == 0 || i == 4 ? 0.9f : 0.35f, 0.0f);
    }
    for (i = -1; i <= 1; i += 2) {
        f32 d = (f32)i, ex = x + d * (34.0f + 8.0f * up), ey = 150.0f - 28.0f * up, hx = ex + d * (4.0f + (12.0f + 12.0f * g->wide) * up), hy = lerpf(178.0f, 84.0f, up);
        g_line(x + d * 13.0f, 124.0f, ex, ey, 3.4f, 1.0f);
        g_line(ex, ey, hx, hy, 3.4f, 1.0f);
        g_rect(hx - 4.0f, hy - 4.0f, 8.0f, 8.0f, 1.0f);
        for (j = 0; j < 3; j++) {                /* the voice goes out to both sides */
            f32 u = fractf(g->t * 0.8f + (f32)j * 0.3333f);
            g_arc(120.0f, 84.0f, 46.0f + 60.0f * u, i > 0 ? -0.09f : 0.41f, i > 0 ? 0.09f : 0.59f, 3.0f, o * (1.0f - u));
        }
    }
    head_at(g, x, 80.0f - 4.0f * up, 0.66f, 1.0f, o, 18.0f, 14.0f, 4.0f + 6.0f * (1.0f - up), 0.0f);
    puffs(g, x, 66.0f - 30.0f, 0.0f, -34.0f, 14.0f, g->breath * o);
}

static SMALL void s_throat(const Sing *g)        /* so close that there is only a mouth, and rings going down it */
{
    f32 o = g->open[0], w = 58.0f + 34.0f * (1.0f - g->round) + 8.0f * g->wide, h = 24.0f + 52.0f * minf(1.0f, o * 1.3f), flow = fractf(-g->t * (0.10f + 0.9f * o)), cy = 140.0f;
    int i, j, sung = (int)(g->vowel * 4.99f);
    eyes(120.0f, 34.0f - 6.0f * o, 48.0f, 34.0f, maxf(3.0f, 20.0f * g->blink), 0.9f);
    g_glow(120.0f, cy, h * 0.9f, 0.10f + 0.7f * o);
    for (i = 0; i < 6; i++) {
        f32 u = i ? ((f32)i - 1.0f + flow) * 0.2f : 0.0f, k = i ? (1.0f - u) * (1.0f - 0.45f * u) * 0.9f : 1.0f, rw = w * k, rh = h * k, xy[16];
        f32 a = i ? (0.20f + 0.5f * o) * minf(1.0f, 5.0f * (1.0f - u)) * minf(1.0f, 0.3f + 5.0f * u) : 1.0f;
        for (j = 0; j < 8; j++) {
            xy[2 * j] = 120.0f + rw * ((j + 1) & 2 ? 0.62f : 1.0f) * (j < 2 || j > 5 ? 1.0f : -1.0f);
            xy[2 * j + 1] = cy + rh * ((j + 1) & 2 ? 1.0f : 0.5f) * (j < 4 ? 1.0f : -1.0f);
        }
        g_poly(xy, 8, 1, i ? 2.0f + 1.5f * k : 6.0f, i == 1 + sung ? maxf(a, minf(1.0f, 2.0f * o)) : a);
    }
    for (i = -3; i <= 3; i++)                    /* teeth, above */
        g_rect(120.0f + (f32)i * w * 0.17f - 0.07f * w, cy - h + 5.0f, 0.14f * w, minf(12.0f, 0.3f * h), 0.75f);
    puffs(g, 120.0f, cy, 0.0f, 92.0f, 24.0f, g->breath * o);
}

static SMALL void s_ghost(const Sing *g)         /* it floats about, and where it has been stays a while */
{
    int n, i;
    for (n = 2; n >= 0; n--) {
        f32 t = g->t - (0.35f + 0.75f * g->wide) * (f32)n, o = g->open[0], a = n ? 0.34f / (f32)n : 1.0f, xy[2 * 16];
        f32 cx = 120.0f + (30.0f + 14.0f * g->wide) * wav(t * 0.11f), cy = 104.0f + 16.0f * wav(t * 0.17f + 0.2f), lean = 12.0f * wav(t * 0.11f + 0.25f);
        for (i = 0; i < 7; i++) {                /* the dome */
            f32 u = 0.5f + (f32)i * (1.0f / 12.0f);
            xy[2 * i] = cx + 42.0f * tsin(fractf(u + 0.25f));
            xy[2 * i + 1] = cy + 46.0f * tsin(fractf(u));
        }
        for (i = 0; i < 9; i++) {                /* the hem, in the wind */
            xy[14 + 2 * i] = cx + 50.0f - 12.5f * (f32)i - lean;
            xy[15 + 2 * i] = cy + 72.0f + (i & 1 ? -9.0f : 9.0f) + (3.0f + 10.0f * g->loud) * wav(t * 0.7f + 0.16f * (f32)i);
        }
        if (!n) g_glow(cx, cy + 10.0f, 66.0f, 0.12f + 0.4f * o);
        g_poly(xy, 16, 1, n ? 2.0f : 3.4f, a);
        for (i = -1; i <= 1; i += 2)
            g_ellipse(cx + 15.0f * (f32)i, cy - 8.0f, 7.0f, 11.0f * g->blink + 1.0f, n ? 1.6f : 0.0f, a);
        g_ellipse(cx, cy + 24.0f, 5.0f + 8.0f * (1.0f - g->round), 4.0f + 17.0f * o, n ? 1.6f : 3.0f, a);
        g_line(cx, cy - 46.0f, cx - 0.5f * lean, cy - 57.0f, 2.6f, 0.8f * a);
        g_rect(cx - 0.5f * lean - 4.0f, cy - 65.0f, 8.0f, 8.0f, a * (0.45f + 0.55f * o));
        if (!n) puffs(g, cx, cy + 86.0f, -2.0f * lean, 44.0f, 16.0f, g->breath * g->loud);
    }
}

static SMALL void choir_draw(const Vis *vis)
{
    static void (*const SCENE[8])(const Sing *) = {s_choir, s_boys, s_monks, s_robot, s_whisper, s_diva, s_throat, s_ghost};
    static f32 open[5];
    Sing g;
    int i, on[5] = {0, 0, 0, 0, 0}, al = vis->algo & 7, was = vis->algo_prev & 7, n = al == 1 ? 5 : 3;

    if (was != al && vis->algo_t < 0.35f) al = was;    /* the old ones go down, then the new ones come up */
    g.vowel = vowel_at(&KINDS[al], vis->k[0], vis->beat, vis->t, 0.0f);
    g.t = vis->t;
    g.beat = vis->beat;
    g.breath = vis->k[1];
    g.wide = vis->k[2];
    g.loud = minf(1.0f, vis->level * 3.2f);
    g.round = clampf(1.0f - g.vowel * 1.35f, 0.0f, 1.0f);
    g.jaw = 0.35f + 0.65f * (1.0f - absf(g.vowel - 0.5f) * 1.6f);
    g.blink = fractf(vis->t * 0.23f) > 0.965f ? 0.1f : 1.0f;
    g.sway = wav(vis->t * 0.31f);
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on && (vis->v[i].gate || vis->v[i].env > 0.15f))
            on[i % n] = on[0] = 1;               /* the one in front always sings */
    for (i = 0; i < 5; i++) {
        if (vis->fresh) open[i] = 0.0f;
        open[i] += ((on[i] ? g.loud * g.jaw : 0.0f) - open[i]) * minf(1.0f, vis->dt * 14.0f);
        g.open[i] = open[i];
    }
    if (was != (vis->algo & 7)) {
        f32 u = vis->algo_t < 0.35f ? vis->algo_t * (1.0f / 0.35f) : 1.0f - ease_out((vis->algo_t - 0.35f) * (1.0f / 0.65f));
        g_origin(0.0f, 240.0f * u * (al == was ? u : 1.0f));
    }
    SCENE[al](&g);
    g_origin(0.0f, 0.0f);
}

const InstDef inst_choir = {
    "CHOIR",
    {255, 235, 170},
    {"VOWEL", "BREATH", "WIDTH", "FADE"},
    {"CHOIR", "BOYS", "MONKS", "ROBOT", "WHISPER", "DIVA", "THROAT", "GHOST"},
    {{45, 25, 50, 50}, 0, {5, 50, 100, 58}, {0, 20, 0, 0}, {8, 5, 50, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.42f,
    choir_block, choir_note, choir_render, choir_post, choir_draw,
};
