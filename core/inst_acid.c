/* ACID: a squelching bass after the TB-303. One note at a time, two octaves under the key.
 * A note played while the last is still held slides to its pitch and does not start again; a hard key
 * is an accent: the filter opens further. A kind is a character. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

typedef struct Tone {
    f32 saw, pulse, duty, sub;   /* the waves: how much of each */
    f32 open, fall;              /* how far a note opens the filter, in octaves, and for how long, in s */
    f32 q, heat;                 /* its squelch, and the drive after it */
} Tone;

static const Tone TONES[8] = {
    {0.80f, 0.00f, 0.50f, 0.00f, 3.2f, 0.20f, 1.00f, 0.6f},     /* SILVER: the saw */
    {0.00f, 0.75f, 0.50f, 0.00f, 3.0f, 0.22f, 1.00f, 0.6f},     /* SQUARE */
    {0.50f, 0.00f, 0.50f, 0.65f, 2.2f, 0.30f, 0.60f, 0.4f},     /* DEEP */
    {0.00f, 0.80f, 0.18f, 0.20f, 2.8f, 0.16f, 0.80f, 0.5f},     /* NASAL */
    {0.70f, 0.30f, 0.50f, 0.00f, 3.8f, 0.13f, 1.35f, 2.6f},     /* SCREAM */
    {0.60f, 0.00f, 0.50f, 0.35f, 3.4f, 0.07f, 0.70f, 0.8f},     /* PLUCK */
    {0.45f, 0.45f, 0.35f, 0.25f, 1.2f, 0.90f, 0.75f, 1.0f},     /* DRIFT: opens and stays */
    {0.35f, 0.55f, 0.50f, 0.50f, 2.6f, 0.25f, 1.10f, 5.0f},     /* RUST */
};

static struct { int algo; f32 cut, squelch, slide, dirt; } A;
static Voice *last_v[NLAYER + 3];                /* the newest note of the hand, of each closed layer, and of a base listened to */
static uint32_t gen[NLAYER + 3];

static void acid_block(const Blk *b)
{
    A.algo = b->algo & 7;
    A.cut = b->k[0];
    A.squelch = b->k[1];
    A.slide = b->k[2];
    A.dirt = b->k[3];
}

static void acid_note(Voice *v, const Blk *b)
{
    int l = imin(v->lay, NLAYER + 2), i;
    const Voice *o = last_v[l];
    int tied = o && o != v && o->stage && o->gate && o->lay == v->lay && o->part == v->part && o->u[2] == gen[l];
    (void)b;
    if (tied) {                                  /* it goes on where the last one is */
        for (i = 0; i < 3; i++)
            v->ph[i] = o->ph[i];
        for (i = 0; i < 6; i++)
            v->s[i] = o->s[i];
        v->s[6] = b->k[2] > 0.0f ? o->pitch + o->s[6] - (f32)v->note : 0.0f;
    } else {
        for (i = 0; i < 3; i++)
            v->ph[i] = 0.0f;
        for (i = 0; i < 7; i++)
            v->s[i] = 0.0f;
        v->s[4] = 1.0f;                          /* the filter's envelope */
    }
    v->s[7] = 1.0f;                              /* (its loudness while another note takes over) */
    v->pan = 0.0f;
    last_v[l] = v;
    v->u[2] = ++gen[l];
}

static void acid_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Tone *t = &TONES[A.algo];
    Svf f1, f2;
    f32 dt = (f32)n * b->isr, acc = maxf(0.0f, ((f32)v->vel - 90.0f) * (1.0f / 37.0f));
    f32 pitch = v->pitch + v->s[6] + b->bend - 24.0f, f = minf(mtof(pitch) * b->isr, 0.2f), env = v->s[4], cut, q, drive, comp, lo, bp;
    f32 p = v->ph[0], sub = v->ph[1], fade = v->s[7], fk = v->u[2] == gen[imin(v->lay, NLAYER + 2)] ? 1.0f : 0.992f;
    int i;

    /* never so far shut that a small speaker is left with nothing */
    cut = 230.0f * exp2fx(A.cut * 5.2f + env * t->open * (0.45f + 0.55f * A.squelch + 0.4f * acc) + 0.25f * (pitch - 36.0f) * (1.0f / 12.0f));
    q = 0.7f + 11.0f * A.squelch * A.squelch * t->q * (1.0f + 0.3f * acc);
    svf_set(&f1, minf(cut, 11000.0f), q, b->isr);
    svf_set(&f2, minf(cut * 1.6f, 13000.0f), 0.6f, b->isr);
    drive = 1.0f + t->heat + 9.0f * A.dirt * A.dirt;
    comp = 1.1f / (0.55f + 0.45f * drive);
    for (i = 0; i < n; i++) {
        f32 x;
        p += f;
        if (p >= 1.0f) p -= 1.0f;
        sub = fractf(sub + 0.5f * f);
        x = 0.0f;
        if (t->saw > 0.0f) x += t->saw * saw_bl(p, f);
        if (t->pulse > 0.0f) x += t->pulse * pulse_bl(p, f, t->duty);
        if (t->sub > 0.0f) x += t->sub * tsin(p);
        SVF_TICK(f1, &v->s[0], x, lo, bp);
        SVF_TICK(f2, &v->s[2], lo, x, bp);
        out[i] = softclip((x + 0.12f * bp) * drive) * comp * fade;
        fade *= fk;
    }
    v->ph[0] = p;
    v->ph[1] = sub;
    v->s[4] = env * exp2fx(-dt / (t->fall * (acc > 0.5f ? 0.6f : 1.0f)));
    v->s[6] = absf(v->s[6]) < 0.002f ? 0.0f : v->s[6] * exp2fx(-dt / (0.006f + 0.11f * A.slide));
    v->s[7] = fade;
}

/* ---- the picture: a light cycle and the wall it leaves, as high as the note and bent by the squelch.
 * Each algorithm rides somewhere else; all of them read the same two rows of what the last second was like ---- */
#define COLS 60
static f32 wall_y[COLS], wall_l[COLS];           /* the height of the note and how loud, the newest last */

/* the cycle: from the side, from the side going up the screen, or from above */
enum { BIKE_SIDE, BIKE_UP, BIKE_TOP };
static SMALL void bike(f32 x, f32 y, f32 s, int how)
{
    static const int8_t BOX[4][4] = {{-10, -1, 20, 7}, {-3, -6, 8, 5}, {-13, -4, 26, 8}, {-5, -7, 9, 14}};
    int i, o = how == BIKE_TOP ? 2 : 0;
    for (i = o; i < o + 2; i++) {
        f32 a = s * (f32)BOX[i][0], b = s * (f32)BOX[i][1], w = s * (f32)BOX[i][2], h = s * (f32)BOX[i][3];
        if (how == BIKE_UP) g_rect(x + b, y - a - w, h, w, 1.0f);
        else g_rect(x + a, y + b, w, h, 1.0f);
    }
    for (i = -6; i <= 8 && how != BIKE_TOP; i += 14) {
        f32 a = s * (f32)i, b = s * 9.0f;
        g_ring(how == BIKE_UP ? x + b : x + a, how == BIKE_UP ? y - a : y + b, 5.0f * s, 2.4f, 1.0f);
    }
}

/* SILVER, SCREAM: the lines of the floor that go to the middle, and those that come to you */
static SMALL void floor_grid(f32 y, f32 h, f32 roll)
{
    int i;
    for (i = 0; i < 9; i++) {
        f32 d = ((f32)i + roll) * (1.0f / 9.0f);
        g_line(0.0f, y + h * d * d, 240.0f, y + h * d * d, 1.2f, 0.10f + 0.30f * d);
    }
    for (i = -7; i <= 7; i++)
        g_line(120.0f + (f32)i * 9.0f, y, 120.0f + (f32)i * 46.0f, 240.0f, 1.2f, 0.20f);
}

/* the cycle from one end: the fairing, the bars and the wheel under them, leaning */
static SMALL void bike_end(f32 x, f32 y, f32 s, f32 lean)
{
    static const int8_t SHELL[12] = {-6, -17, 6, -17, 14, -4, 7, 10, -7, 10, -14, -4};
    f32 q[12];
    int i;
    for (i = 0; i < 12; i += 2) {
        q[i] = x + s * ((f32)SHELL[i] - lean * 0.1f * (f32)SHELL[i + 1]);
        q[i + 1] = y + s * (f32)SHELL[i + 1];
    }
    for (i = -1; i <= 1; i += 2)
        g_line(x + (f32)i * 12.0f * s, y - 7.0f * s, x + (f32)i * 21.0f * s, y - (11.0f + (f32)i * lean) * s, 3.2f, 1.0f);
    g_line(x - 1.7f * lean * s, y + 17.0f * s, x - 2.3f * lean * s, y + 23.0f * s, 11.0f * s, 0.7f);
    g_fill(q, 6, 1.0f);
}

static SMALL void acid_draw(const Vis *vis)
{
    static f32 hue, head = 150.0f, run, roll, turn, hop, hit;
    static uint32_t notes, count;
    static int str;
    f32 want = head, env = 0.0f, t = vis->t, cut = vis->k[0], sq = vis->k[1], dirt = vis->k[3], bx = 206.0f, by, bs = 1.0f, px = 0.0f, py = 0.0f;
    int i, j, best = -1, how = BIKE_SIDE, algo = vis->algo & 7, struck;

    if (vis->fresh) {
        for (i = 0; i < COLS; i++) { wall_y[i] = 150.0f; wall_l[i] = 0.0f; }
        head = 150.0f;
        run = roll = hue = turn = hop = hit = 0.0f;
        str = 2;
        notes = vis->notes;
    }
    struck = vis->notes != notes;
    notes = vis->notes;
    for (i = 0; i < NVOICE; i++)
        if (vis->v[i].on && vis->v[i].gate && (best < 0 || vis->v[i].age < vis->v[best].age)) best = i;
    if (best >= 0) {
        want = clampf(150.0f - (vis->v[best].pitch - 64.0f) * 3.0f, 62.0f, 182.0f);
        env = exp2fx(-vis->v[best].age * 4.0f);
    }
    hue += (env - hue) * minf(1.0f, vis->dt * 25.0f);
    roll = fractf(roll + vis->dt * 1.4f);
    turn = fractf(turn + vis->dt * 0.37f);
    hop = maxf(0.0f, hop - vis->dt * 2.8f);
    hit += ((best >= 0 ? 0.35f : 0.0f) - hit) * minf(1.0f, vis->dt * 2.6f);
    if (struck) { hop = hit = 1.0f; str = iclamp((int)((want - 62.0f) * (1.0f / 24.0f)), 0, 4); }
    /* what was goes back, a column at a time */
    for (run += vis->dt * 62.0f; run >= 1.0f; run -= 1.0f) {
        for (i = 0; i < COLS - 1; i++) { wall_y[i] = wall_y[i + 1]; wall_l[i] = wall_l[i + 1]; }
        head += (want - head) * (1.0f - 0.8f * vis->k[2]);
        count++;
        if (algo != 1) wall_y[COLS - 1] = head;
        else if (count % 10 == 0)                /* (SQUARE turns only at the crossings) */
            wall_y[COLS - 1] = clampf(head + (count % 20 ? -1.0f : 1.0f) * (10.0f + (best >= 0 ? 16.0f + 28.0f * cut : 0.0f)), 24.0f, 216.0f);
        wall_l[COLS - 1] = best >= 0 ? 0.35f + 0.65f * hue : 0.0f;
    }
    by = head;

    switch (algo) {
    case 0:                                      /* SILVER: along the plain, the wall a ribbon behind it */
        floor_grid(148.0f, 92.0f, roll);
        for (i = 0; i < COLS; i++) {
            f32 far = (f32)i * (1.0f / (f32)(COLS - 1)), x = 6.0f + 188.0f * far, l = wall_l[i], a = l * (0.25f + 0.75f * far), top;
            if (a < 0.02f) continue;
            top = wall_y[i] + l * sq * 9.0f * tsin(fractf((f32)i * 0.11f + t * 1.7f));
            g_rect(x, top, 3.4f, 12.0f + (34.0f * cut + 14.0f) * l, a * 0.38f);
            g_rect(x, top - 2.0f, 3.4f, 3.5f, a);
            if (i && absf(wall_y[i] - wall_y[i - 1]) > 3.0f && wall_l[i - 1] > 0.0f)
                g_rect(x, minf(wall_y[i], wall_y[i - 1]), 3.0f, absf(wall_y[i] - wall_y[i - 1]), a);
        }
        break;
    case 1:                                      /* SQUARE: from above, round the blocks of a grid */
        for (i = 0; i < 9; i++) {
            f32 x = 30.0f * ((f32)i + 1.0f - ((f32)(count % 10) + run) * 0.1f);
            g_line(x, 14.0f, x, 24.0f, 1.2f, 0.4f);      /* (whole streets going by are more than the panel's wire takes) */
            g_line(x, 216.0f, x, 226.0f, 1.2f, 0.4f);
            g_line(0.0f, 24.0f + 24.0f * (f32)i, 240.0f, 24.0f + 24.0f * (f32)i, 1.2f, 0.17f);
        }
        for (i = 0; i < COLS; i++) {
            f32 far = (f32)i * (1.0f / (f32)(COLS - 1)), x = 6.0f + 188.0f * far, l = wall_l[i], w = 4.0f + 7.0f * l * sq, y0 = wall_y[i], a = (0.30f + 0.70f * l) * (0.3f + 0.7f * far);
            f32 y1 = i ? wall_y[i - 1] : y0;
            g_rect(x, minf(y0, y1) - 0.5f * w, y0 == y1 ? 3.4f : w, absf(y0 - y1) + w, a);
        }
        by = wall_y[COLS - 1];
        how = BIKE_TOP;
        break;
    case 2: {                                    /* DEEP: down a canyon; what you play comes up it, high as walls */
        f32 lx = 0.0f, rx = 0.0f, ly = 0.0f, ry = 0.0f, fy0 = 0.0f, fx0 = 0.0f, fx1 = 0.0f, bend = (122.0f - head) * 0.7f;
        for (i = 0; i < 6; i++) {
            f32 d = ((f32)i + roll) * (1.0f / 6.0f), d2 = d * d, w = 7.0f + 125.0f * d2, c = 120.0f + bend * (1.0f - d) * (1.0f - d), l = wall_l[iclamp((int)(59.0f * (1.0f - d)), 0, 59)];
            f32 fy = 92.0f + 150.0f * d2, h = (12.0f + 70.0f * d2) * (0.45f + (0.7f + 1.2f * cut) * l), s = sq * l * 26.0f * d * tsin(fractf(t * 1.9f + d));
            f32 a = 0.15f + 0.30f * d + 0.55f * l;
            g_line(c, fy, c, fy + 3.0f + 16.0f * d2, 1.2f + 2.5f * d, 0.15f + 0.4f * d);     /* the road's middle */
            g_line(c - w, fy, c - w, fy - h + s, 1.4f + 1.6f * l, a);
            g_line(c + w, fy, c + w, fy - h - s, 1.4f + 1.6f * l, a);
            if (i) {
                g_line(lx, ly, c - w, fy - h + s, 2.0f, a);
                g_line(rx, ry, c + w, fy - h - s, 2.0f, a);
                g_line(fx0, fy0, c - w, fy, 1.2f, 0.25f);
                g_line(fx1, fy0, c + w, fy, 1.2f, 0.25f);
            }
            lx = fx0 = c - w; rx = fx1 = c + w; ly = fy - h + s; ry = fy - h - s; fy0 = fy;
        }
        g_glow(120.0f, 196.0f, 24.0f + 24.0f * hue, 0.25f + 0.6f * hue);     /* the cycle from behind */
        bike_end(120.0f, 192.0f, 1.0f, 0.12f * bend);
        return;
    }
    case 3:                                      /* NASAL: up a pipe that pinches */
        how = BIKE_UP;
        by = 66.0f;
        for (i = COLS - 1; i >= 0; i -= 3) {
            f32 l = wall_l[i], y = by + 14.0f + 3.0f * ((f32)(COLS - 1 - i) + run), c = 120.0f + (122.0f - wall_y[i]) * 0.9f;
            f32 w = 30.0f - (24.0f - 14.0f * cut) * l + l * sq * 11.0f * tsin(fractf((f32)(count - (uint32_t)(COLS - 1 - i)) * 0.055f)), a = 0.28f + 0.72f * l;
            if (i == COLS - 1) bx = c;
            else {
                g_line(px - py, y - 9.0f, c - w, y, 2.6f, a);
                g_line(px + py, y - 9.0f, c + w, y, 2.6f, a);
            }
            if ((count - (uint32_t)(COLS - 1 - i)) / 3 % 3 == 0) g_line(c - w, y, c + w, y, 1.3f, 0.2f + 0.5f * l);
            px = c; py = w;
        }
        for (i = 0; i < 6; i++) {                /* the shaft it climbs in */
            f32 y = 40.0f * ((f32)i + fractf(((f32)(count % 20) + run) * 0.05f));
            g_line(22.0f, y, 36.0f, y, 1.4f, 0.3f);
            g_line(204.0f, y, 218.0f, y, 1.4f, 0.3f);
        }
        g_line(22.0f, 0.0f, 22.0f, 240.0f, 1.4f, 0.3f);
        g_line(218.0f, 0.0f, 218.0f, 240.0f, 1.4f, 0.3f);
        break;
    case 4: {                                    /* SCREAM: it comes straight at you, and the air tears */
        f32 y = 128.0f + 0.35f * (head - 122.0f) + 2.0f * hue * tsin(fractf(t * 17.0f)), lamp = 9.0f + 6.0f * hue + 4.0f * cut * wall_l[COLS - 1];
        for (i = 0; i < 14; i++) {
            f32 u = (f32)i * (1.0f / 14.0f) + 0.02f, out = fractf(roll * 0.5f + (f32)(i * 5 % 14) * (1.0f / 14.0f)), l = wall_l[COLS - 1 - (int)(out * 40.0f)];
            f32 r = 40.0f + 90.0f * out, step = 4.0f + (6.0f + 12.0f * cut) * l, cx = cos_turns(u), cy = sin_turns(u), z = (2.0f + 12.0f * sq) * l;
            for (j = 0; j < 4; j++) {            /* a bolt: along the ray, from side to side */
                f32 k = (j & 1) ? z : -z, qx = 120.0f + cx * r - cy * k, qy = y + cy * r + cx * k;
                if (j) g_line(px, py, qx, qy, 1.4f + 1.6f * l, 0.22f + 0.78f * l);
                px = qx; py = qy;
                r += step;
            }
        }
        g_glow(120.0f, y, 34.0f + 26.0f * hue, 0.2f + 0.7f * hue);
        bike_end(120.0f, y, 1.7f, 2.5f * hue * tsin(fractf(t * 3.0f)));
        g_mode(G_PAINT);
        g_disc(120.0f, y - 4.0f, lamp, 0.0f);
        g_mode(G_MAX);
        g_ring(120.0f, y - 4.0f, lamp, 2.6f, 1.0f);
        g_disc(120.0f, y - 4.0f, lamp * (0.25f + 0.45f * hue), 1.0f);
        return;
    }
    case 5: {                                    /* PLUCK: it hops from string to string */
        f32 at = 0.0f;
        bx = 120.0f + 62.0f * tsin(fractf(t * 0.11f));
        for (j = 0; j < 5; j++) {
            f32 y = 66.0f + (f32)j * (22.0f + 3.0f * (f32)j), x0 = 38.0f - 7.0f * (f32)j, w = 240.0f - 2.0f * x0, a = 0.22f + 0.05f * (f32)j;
            if (j == str) {
                f32 s = hit * (7.0f + 13.0f * cut) * tsin(fractf(t * 9.3f)), s2 = hit * sq * 9.0f * tsin(fractf(t * 14.1f));
                for (i = 0; i <= 24; i++) {
                    f32 u = (f32)i * (1.0f / 24.0f), x = x0 + w * u, q = y + s * tsin(0.5f * u) + s2 * tsin(fractf(1.5f * u));
                    if (i) g_line(px, py, x, q, 2.0f + 1.5f * hit, 0.6f + 0.4f * hit);
                    px = x; py = q;
                }
                at = y + s * 0.8f - 14.0f;
            } else
                g_line(x0, y, x0 + w, y, 1.5f, a);
            g_disc(x0, y, 3.5f, 0.6f);
            g_disc(x0 + w, y, 3.5f, 0.6f);
        }
        by = at - 150.0f * hop * (1.0f - hop);
        break;
    }
    case 6:                                      /* DRIFT: round and round, its wall a bowl */
        for (j = 0; j < 2; j++)
            for (i = 0; i <= 28; i++) {
                f32 u = (f32)i * (1.0f / 28.0f), r = 34.0f + 72.0f * (f32)j, x = 120.0f + r * cos_turns(u), y = 134.0f + 0.42f * r * sin_turns(u);
                if (i) g_line(px, py, x, y, 1.3f, 0.28f);
                px = x; py = y;
            }
        for (i = 0; i < 12; i++) {
            f32 u = ((f32)i - turn * 2.0f) * (1.0f / 12.0f), c = cos_turns(u), s = sin_turns(u);
            g_line(120.0f + 34.0f * c, 134.0f + 14.3f * s, 120.0f + 106.0f * c, 134.0f + 44.5f * s, 1.2f, 0.2f);
        }
        for (i = 1; i < COLS; i += 2) {
            f32 u = turn - ((f32)(COLS - 1 - i) + run) * 0.0085f, l = wall_l[i], far = (f32)i * (1.0f / (f32)COLS), r = 74.0f + (122.0f - wall_y[i]) * 0.3f + 9.0f * sq * l * tsin(fractf((f32)(count + (uint32_t)i) * 0.09f));
            f32 x = 120.0f + r * cos_turns(u), y = 134.0f + 0.42f * r * sin_turns(u), h = 5.0f + (18.0f + 40.0f * cut) * l * far, a = far * (0.3f + 0.7f * l);
            g_line(x, y, x, y - h, 4.0f, 0.40f * a);
            if (i > 1) g_line(px, py, x, y - h, 2.6f, a);
            px = x; py = y - h;
            bx = x; by = y - 14.0f;
            bs = 0.85f + 0.25f * sin_turns(u);
        }
        break;
    default:                                     /* RUST: along the top of a wall that comes down behind it */
        for (i = 0; i < 18; i++) {
            uint32_t c = count / 4 + (uint32_t)i;
            f32 x = 13.6f * ((f32)i - ((f32)(count % 4) + run) * 0.25f), top = wall_y[iclamp(i * 4, 0, COLS - 1)] + 16.0f, l = wall_l[iclamp(i * 4, 0, COLS - 1)];
            for (j = 0; j < 18; j++) {
                uint32_t z = (c * 73u + (uint32_t)j * 151u) * 2654435761u;
                f32 y = top + 10.0f * (f32)j, gone = (f32)(z >> 24) * (1.0f / 256.0f) * (0.75f - 0.35f * dirt) - (f32)i * (1.0f / 15.0f) + 0.12f + 0.3f * dirt;
                if (y > 224.0f) break;
                if (gone > 0.0f) {               /* it is loose: it falls, and turns to dust */
                    y += 420.0f * gone * gone;
                    if (y > 224.0f) continue;
                }
                g_rect(x + 3.0f * sq * l * tsin(fractf(t * 6.0f + (f32)j * 0.21f)), y, gone > 0.0f ? 7.0f : 12.0f, gone > 0.0f ? 6.0f : 8.5f,
                       (y > 224.0f - 190.0f * cut ? 0.34f : 0.16f) + 0.5f * l * (f32)(z >> 20 & 15) * (1.0f / 15.0f));
            }
        }
        g_line(0.0f, 235.0f, 240.0f, 235.0f, 1.6f, 0.5f);
        break;
    }
    if (dirt > 0.05f && algo != 7)               /* DIRT: specks off the wheels */
        for (i = 0; i < 7; i++) {
            f32 u = fractf(t * 1.9f + (f32)i * 0.37f), up = (8.0f + 34.0f * dirt) * u;
            f32 l = wall_l[COLS - 1 - (int)(u * 20.0f)];
            if (l > 0.0f) g_rect(how == BIKE_UP ? bx - 14.0f + (f32)(i * 5 % 7) * 4.0f : bx - 14.0f - 46.0f * u, how == BIKE_UP ? by + 14.0f + 46.0f * u : by - up * (f32)(i % 3) * 0.6f, 3.0f, 3.0f, l * (1.0f - 0.7f * u));
        }
    g_glow(bx, by + 6.0f, 20.0f + 26.0f * hue, 0.25f + 0.6f * hue);
    bike(bx, by, bs, how);
}

const InstDef inst_acid = {
    "ACID",
    {120, 255, 60},
    {"CUTOFF", "SQUELCH", "SLIDE", "DIRT"},
    {"SILVER", "SQUARE", "DEEP", "NASAL", "SCREAM", "PLUCK", "DRIFT", "RUST"},
    {{30, 60, 35, 15}, 0, {1, 45, 85, 12}, {0, 55, 0, 0}, {0, 3, 12, 45}, {0, 3, 1, 60}, {0, 0, 0}},
    0.40f,
    acid_block, acid_note, acid_render, 0, acid_draw,
};
