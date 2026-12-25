/* STRING: a plucked string, made of its overtones: twenty of them, each a small wheel that turns and runs
 * down on its own. Where it is plucked decides which overtones there are; how stiff it is pulls the high
 * ones sharp; a hand on it takes the high ones first. Then a wooden box, or none. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

#define TONES 20

typedef struct Kind {
    f32 pick, slope;                             /* where it is plucked, how dull */
    f32 ring, lossy;                             /* seconds at the A under middle C; how much sooner the high ones go */
    f32 stiff;
    f32 low, high, box;                          /* the box's two tones in Hz, and how much of it */
    f32 tick;                                    /* the nail on the string */
    f32 twin;                                    /* cents between two strings of a pair, 0: one string */
    f32 buzz;                                    /* the string against a flat bridge */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {0.17f, 0.10f, 2.6f, 0.030f, 0.00008f, 240.0f, 520.0f, 1.0f, 0.5f, 0.0f, 0.0f, 0.55f},     /* GUITAR */
    {0.30f, 0.26f, 1.5f, 0.070f, 0.00002f, 210.0f, 430.0f, 1.4f, 0.2f, 0.0f, 0.0f, 0.51f},     /* NYLON */
    {0.08f, 0.05f, 1.9f, 0.022f, 0.00015f, 330.0f, 900.0f, 1.2f, 1.0f, 0.0f, 0.0f, 0.55f},     /* KOTO */
    {0.48f, 0.20f, 3.6f, 0.030f, 0.00001f, 280.0f, 620.0f, 0.5f, 0.1f, 0.0f, 0.0f, 0.53f},     /* HARP */
    {0.11f, 0.06f, 3.4f, 0.012f, 0.00006f, 300.0f, 1300.0f, 0.8f, 0.6f, 0.0f, 1.0f, 0.34f},    /* SITAR */
    {0.05f, 0.00f, 0.8f, 0.020f, 0.00010f, 700.0f, 1900.0f, 0.4f, 0.9f, 0.0f, 0.35f, 0.50f},   /* CLAV */
    {0.12f, 0.08f, 0.55f, 0.012f, 0.00020f, 480.0f, 1050.0f, 2.2f, 1.2f, 0.0f, 0.0f, 0.54f},   /* BANJO */
    {0.14f, 0.05f, 3.0f, 0.020f, 0.00012f, 260.0f, 780.0f, 0.7f, 0.7f, 6.0f, 0.0f, 0.56f},     /* TWELVE */
};

static f32 wheel[NVOICE][TONES][2];              /* each overtone: a point going round */
static f32 turn[NVOICE][TONES];                  /* how far it goes a sample */

static void string_block(const Blk *b) { (void)b; }

static void string_note(Voice *v, const Blk *b)
{
    const Kind *k = &KINDS[b->algo & 7];
    int id = v->idx % NVOICE, i;
    f32 f = mtof((f32)v->note) * b->isr * H1_TAU, vel = (f32)v->vel * (1.0f / 127.0f), sum = 0.0f, g;
    f32 dull = (k->slope + 0.55f * (1.0f - b->k[0]) * (1.0f - b->k[0])) * (1.5f - 0.5f * vel) * (1.25f - 0.5f * b->k[1]);
    f32 stiff = k->stiff + 0.0009f * b->k[1] * b->k[1], one = rsqrtf(1.0f + stiff), at = k->pick * (0.92f + 0.16f * v->r1);

    if (!v->u[0]) v->u[0] = 0x57A10001u + v->idx * 5119u;
    for (i = 0; i < TONES; i++) {
        int h = k->twin > 0.0f ? i / 2 + 1 : i + 1;
        f32 n = (f32)h, w = f * n * sqrtfx(1.0f + stiff * n * n) * one, a;
        if (k->twin > 0.0f)
            w *= 1.0f + (i & 1 ? 0.5f : -0.5f) * k->twin * 0.00058f;
        a = tsin(fractf(0.5f * n * at)) * exp2fx(-dull * (n - 1.0f)) * exp2fx(-0.5f * (f32)(h > 1) - 0.06f * n);
        if (w > 2.5f) { w = 0.0f; a = 0.0f; }    /* past what can be heard */
        turn[id][i] = w * (1.0f - w * w * (1.0f / 24.0f) + w * w * w * w * (1.0f / 1920.0f));     /* 2 sin(w/2) */
        wheel[id][i][0] = a;
        wheel[id][i][1] = 0.0f;                  /* it starts from rest: no click but the string's own */
        sum += a * a;
    }
    g = 0.95f * rsqrtf(sum + 0.0001f);
    for (i = 0; i < TONES; i++)
        wheel[id][i][0] *= g;
    for (i = 0; i < 6; i++)
        v->s[i] = 0.0f;
    v->s[6] = 1.0f;                              /* the nail */
    v->pan *= 0.8f;
}

static void string_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    int id = v->idx % NVOICE, i, j;
    f32 m = v->pitch + b->bend - (f32)v->note, y[CTRL], damp = b->k[2], box = k->box * b->k[3] * 1.5f, tick = v->s[6], most = 0.0f;
    f32 rate = exp2fx(((f32)v->note - 57.0f) * (1.0f / 26.0f) + 4.6f * damp * damp) / (k->ring * (0.7f + 0.9f * b->k[1]));
    f32 lossy = k->lossy * (1.7f - 1.3f * b->k[1]) * (1.0f + 5.0f * damp), buzz = k->buzz * (0.4f + 0.8f * b->k[0]);
    uint32_t rnd = v->u[0];
    Svf lo, hi;

    if (n > CTRL) n = CTRL;
    for (j = 0; j < n; j++)
        y[j] = 0.0f;
    m = absf(m) < 0.0001f ? 1.0f : exp2fx(m * (1.0f / 12.0f));
    for (i = 0; i < TONES; i++) {
        f32 p = wheel[id][i][0], q = wheel[id][i][1], e = minf(turn[id][i] * m, 1.95f), h, r;
        if (absf(p) + absf(q) < 0.00003f) {
            wheel[id][i][0] = wheel[id][i][1] = 0.0f;
            continue;
        }
        h = (f32)(k->twin > 0.0f ? i >> 1 : i);
        r = 1.0f - minf(0.05f, 2.0f * rate * (1.0f + lossy * h * h) * b->isr);
        for (j = 0; j < n; j++) {
            p = p * r - e * q;
            q += e * p;
            y[j] += q;
        }
        wheel[id][i][0] = p;
        wheel[id][i][1] = q;
        most = maxf(most, absf(p) + absf(q));
    }
    svf_set(&lo, k->low, 3.0f, b->isr);
    svf_set(&hi, k->high, 2.6f, b->isr);
    for (j = 0; j < n; j++) {
        f32 x = y[j], l, bp, bh, w = noise_s(&rnd);
        v->s[4] += (w - v->s[4]) * 0.35f;
        x += 0.5f * k->tick * tick * v->s[4] * (0.3f + 0.9f * b->k[0]);
        tick *= 0.9925f;
        if (buzz > 0.0f) {                       /* what is above the bridge is cut off, and rattles */
            f32 z = x * (1.0f + 5.0f * buzz), c = z > 0.35f ? 0.35f + (z - 0.35f) * 0.12f : z;
            v->s[5] += (c - v->s[5]) * 0.03f;
            x = x * 0.45f + (c - v->s[5]) * 0.75f;
        }
        SVF_TICK(lo, &v->s[0], x, l, bp);
        SVF_TICK(hi, &v->s[2], x, l, bh);
        out[j] = softclip((x + box * (0.34f * bp + 0.30f * bh)) * 0.85f) * k->lvl;
    }
    v->s[6] = tick < 0.0001f ? 0.0f : tick;
    v->u[0] = rnd;
    if (most < 0.0004f && v->age > 0.05f) {      /* it has run down under the finger: the voice is free */
        v->stage = 4;
        v->env = 0.0f;
    }
}

/* ---- the picture: strings of light between two ends; a note sets one swinging, and light runs along it. What they
 * are strung on, how they give and where the light goes is the algorithm's ---- */
#define BEAMS 12                                 /* at most */
#define SEG 20

static const uint8_t COUNT[8] = {6, 6, 8, 10, 7, 8, 5, 12};
static const f32 GIVE[8] = {9.0f, 17.0f, 7.0f, 8.0f, 24.0f, 11.0f, 5.0f, 12.0f};     /* pixels, at its widest */
static const f32 HUM[8] = {7.0f, 2.6f, 8.0f, 5.5f, 4.0f, 9.0f, 11.0f, 6.0f};         /* swings a second, for the eye */

static f32 spin;                                 /* TWELVE's hoops, BANJO's roll */

static f32 wav(f32 t) { return tsin(fractf(t)); }

/* a string at rest: the point u of the way along string i */
static SMALL void rest_at(int al, int i, f32 u, f32 *x, f32 *y)
{
    f32 f = (f32)i, a, c;
    switch (al) {
    case 0:                                      /* GUITAR: across, over the hole */
        *x = 14.0f + 204.0f * u; *y = 70.0f + 20.0f * f;
        break;
    case 1:                                      /* NYLON: slack, hung one under another */
        *x = 16.0f + 208.0f * u;
        *y = 34.0f + 11.0f * f + (18.0f + 18.0f * f) * 4.0f * u * (1.0f - u);
        break;
    case 2:                                      /* KOTO: each goes up over its own bridge */
        a = 0.20f + 0.075f * f;
        *x = 12.0f + 216.0f * u; *y = 62.0f + 19.0f * f - 17.0f * (u < a ? u / a : (1.0f - u) / (1.0f - a));
        break;
    case 3:                                      /* HARP: from the neck down to the slanting box */
        a = f * (1.0f / 9.0f);
        *x = 56.0f + 15.6f * f; *y = lerpf(36.0f + 26.0f * a + 12.0f * wav(a * 0.9f), 204.0f - 98.0f * a, u);
        break;
    case 4:                                      /* SITAR: down a long neck */
        *x = 120.0f + (f - 3.0f) * (7.0f + 2.0f * u); *y = 8.0f + 184.0f * u;
        break;
    case 5:                                      /* CLAV: standing on the keys */
        *x = 29.0f + 26.0f * f; *y = 176.0f - 156.0f * u;
        break;
    case 6:                                      /* BANJO: slantwise over the skin and up the neck */
        a = (f - 2.0f) * (12.0f - 5.0f * u);
        *x = 44.0f + 173.0f * u + 0.65f * a; *y = 186.0f - 149.0f * u + 0.76f * a;
        break;
    default:                                     /* TWELVE: six pairs, twisted between two hoops */
        a = spin + (f32)(i >> 1) * (1.0f / 6.0f) + (f32)(i & 1) * 0.028f; c = a + 0.36f;
        *x = 120.0f + 74.0f * lerpf(wav(a), wav(c), u);
        *y = lerpf(38.0f + 15.0f * wav(a + 0.25f), 202.0f + 15.0f * wav(c + 0.25f), u);
        break;
    }
}

/* a light on a string, or off it */
static SMALL void spark(f32 x, f32 y, f32 s, f32 a)
{
    g_glow(x, y, 13.0f, 0.8f * a);
    g_rect(x - 0.5f * s, y - 0.5f * s, s, s, minf(1.0f, 1.6f * a));
}

/* what they are strung on. in: 0..1 as it comes; body: BODY, with the level */
static SMALL void stand(int al, const f32 *swing, const f32 *age, f32 in, f32 body)
{
    static const f32 GLOW[8][3] = {{104, 120, 74}, {120, 126, 90}, {120, 120, 90}, {128, 118, 84}, {120, 190, 80}, {120, 120, 80}, {92, 145, 80}, {120, 120, 84}};
    f32 a = 0.75f * in, x, y;
    int i;
    g_glow(GLOW[al][0], GLOW[al][1], GLOW[al][2], in * (0.06f + 0.45f * body));
    switch (al) {
    case 0:                                      /* the hole and its rose, the bridge, three frets */
        g_ring(104.0f, 120.0f, 66.0f, 4.5f, a);
        g_ring(104.0f, 120.0f, 74.0f, 1.6f, 0.5f * a);
        g_line(218.0f, 54.0f, 218.0f, 186.0f, 9.0f, a);
        g_line(14.0f, 60.0f, 14.0f, 180.0f, 4.5f, a);
        break;
    case 1:
        g_line(16.0f, 22.0f, 16.0f, 218.0f, 5.0f, a);
        g_line(224.0f, 22.0f, 224.0f, 218.0f, 5.0f, a);
        break;
    case 2:
        g_line(12.0f, 44.0f, 12.0f, 212.0f, 5.0f, a);
        g_line(228.0f, 44.0f, 228.0f, 212.0f, 5.0f, a);
        for (i = 0; i < 8; i++) {                /* a bridge hops when its string is plucked, and drops a petal */
            f32 n = swing[i], hop = 7.0f * n * absf(wav(age[i] * 2.2f)), fall = age[i] * 0.8f;
            x = 12.0f + 216.0f * (0.20f + 0.075f * (f32)i); y = 45.0f + 19.0f * (f32)i - hop;
            g_line(x, y, x - 6.0f, y + 15.0f, 3.0f, in * (0.6f + 0.4f * n));
            g_line(x, y, x + 6.0f, y + 15.0f, 3.0f, in * (0.6f + 0.4f * n));
            if (fall < 1.0f)
                spark(x + 26.0f * fall + 9.0f * wav(fall * 1.4f), y + (236.0f - y) * fall * fall, 7.0f - 2.0f * fall, 0.75f * in * (1.0f - fall));
        }
        break;
    case 3: {
        f32 neck[2 * 11];
        for (i = 0; i < 11; i++) {
            f32 u = (f32)i * 0.1f;
            neck[2 * i] = 40.0f + 166.0f * u; neck[2 * i + 1] = 28.0f + 30.0f * u + 12.0f * wav(u * 0.9f);
        }
        g_poly(neck, 11, 0, 7.0f, a);
        g_line(40.0f, 28.0f, 44.0f, 214.0f, 6.0f, a);
        g_line(44.0f, 214.0f, 206.0f, 104.0f, 9.0f, a);
        g_line(206.0f, 104.0f, 206.0f, 52.0f, 5.0f, a);
        break;
    }
    case 4: {
        f32 near = 9.0f;
        for (i = 0; i < 7; i++) if (swing[i] > 0.04f) near = minf(near, age[i]);
        g_line(88.0f, 0.0f, 84.0f, 142.0f, 3.5f, a);
        g_line(152.0f, 0.0f, 156.0f, 142.0f, 3.5f, a);
        for (i = 0; i < 6; i++)                  /* the frets are bows */
            g_arc(120.0f, 58.0f + 22.0f * (f32)i - (f32)(i * i), 44.0f, 0.62f, 0.88f, 2.0f, 0.45f * a);
        g_ring(120.0f, 194.0f, 60.0f, 5.0f, a);
        for (i = 0; i < 3; i++) {                /* the gourd rings on */
            f32 u = near * 0.9f - 0.22f * (f32)i;
            if (u > 0.0f && u < 1.0f) g_arc(120.0f, 194.0f, 62.0f + 52.0f * u, 0.52f, 0.98f, 3.0f, in * (1.0f - u) * (0.3f + 0.7f * body));
        }
        g_line(94.0f, 192.0f, 146.0f, 192.0f, 5.0f, a);
        break;
    }
    case 5:
        g_line(16.0f, 18.0f, 224.0f, 18.0f, 5.0f, a);
        for (i = 0; i < 8; i++) {                /* a key goes down, and its tangent up against the string */
            f32 d = minf(1.0f, 1.5f * swing[i]);
            x = 29.0f + 26.0f * (f32)i;
            g_rect(x - 11.0f, 194.0f + 9.0f * d, 22.0f, 40.0f - 9.0f * d, in * (0.22f + 0.78f * d));
            g_rect(x - 5.0f, 182.0f - 8.0f * d, 10.0f, 8.0f, in * (0.6f + 0.4f * d));
        }
        break;
    case 6:
        g_ring(92.0f, 145.0f, 78.0f, 6.0f, a);
        g_line(142.0f, 78.0f, 206.0f, 22.0f, 3.5f, a);
        g_line(164.0f, 106.0f, 228.0f, 51.0f, 3.5f, a);
        g_line(206.0f, 22.0f, 228.0f, 51.0f, 5.0f, a);
        for (i = 0; i < 12; i++) {               /* the lugs, lit one after another: the roll */
            f32 u = (f32)i * (1.0f / 12.0f), on = minf(1.0f, 2.0f * body) * maxf(0.0f, 1.0f - 3.0f * fractf(spin * 3.0f - u));
            g_rect(92.0f + 87.0f * wav(u) - 4.0f, 145.0f + 87.0f * wav(u + 0.25f) - 4.0f, 8.0f, 8.0f, in * (0.4f + 0.6f * on));
        }
        for (i = 0; i < 5; i++)                  /* the skin gives */
            if (age[i] < 0.5f) g_ring(76.0f, 159.0f, 6.0f + 110.0f * age[i], 2.5f, in * swing[i] * (1.0f - 2.0f * age[i]) * (age[i] < 0.48f && 110.0f * age[i] < 54.0f));
        break;
    default:
        g_ellipse(120.0f, 38.0f, 78.0f, 17.0f, 4.5f, a);
        g_ellipse(120.0f, 202.0f, 78.0f, 17.0f, 4.5f, a);
        break;
    }
}

static SMALL void string_draw(const Vis *vis)
{
    static f32 swing[BEAMS], age[BEAMS];
    static uint32_t seen[NVOICE];
    f32 xy[2 * (SEG + 1)], fall = 1.2f + 9.0f * vis->k[2] * vis->k[2], come = smooth01(vis->algo_t), body = vis->k[3] * minf(1.0f, vis->level * 2.5f), most = 0.0f;
    int i, j, al = vis->algo & 7, was = vis->algo_prev & 7, n = COUNT[al];

    if (vis->fresh)
        for (i = 0; i < BEAMS; i++) { swing[i] = 0.0f; age[i] = 9.0f; }
    for (i = 0; i < NVOICE; i++) {
        if (vis->v[i].on && (vis->v[i].serial != seen[i]) && !vis->fresh) {
            int s = (int)vis->v[i].note % n;
            swing[s] = 0.5f + 0.5f * (f32)vis->v[i].vel * (1.0f / 127.0f);
            age[s] = 0.0f;
        }
        seen[i] = vis->v[i].serial;
    }
    for (i = 0; i < BEAMS; i++) most = maxf(most, swing[i]);
    spin = fractf(spin + vis->dt * (0.012f + 0.16f * most));
    if (was != al && come < 0.5f) stand(was, swing, age, 1.0f - 2.0f * come, body);
    stand(al, swing, age, was == al ? 1.0f : maxf(0.0f, 2.0f * come - 1.0f), body);

    for (i = 0; i < n; i++) {
        f32 w = swing[i], ph = wav(age[i] * (HUM[al] + 0.3f * (f32)i) + 0.2f), amp = GIVE[al] * w, a = 0.32f + 0.68f * minf(1.0f, w * 1.4f), wide = 1.3f + 1.8f * vis->k[1] + 1.2f * w;
        f32 dx, dy, il, u, x, y;
        for (j = 0; j <= SEG; j++) {
            u = (f32)j * (1.0f / (f32)SEG);
            rest_at(al, i, u, &x, &y);
            if (come < 1.0f && was != al) {      /* the strings themselves go over from the old places to the new */
                rest_at(was, imin(i, COUNT[was] - 1), u, &dx, &dy);
                x = lerpf(dx, x, come); y = lerpf(dy, y, come);
            }
            xy[2 * j] = x; xy[2 * j + 1] = y;
        }
        dx = xy[2 * SEG] - xy[0]; dy = xy[2 * SEG + 1] - xy[1];
        il = rsqrtf(dx * dx + dy * dy + 1.0f);
        if (w > 0.01f)
            for (j = 1; j < SEG; j++) {
                f32 sh;
                u = (f32)j * (1.0f / (f32)SEG);
                sh = ph * (wav(0.5f * u) + 0.35f * vis->k[0] * wav(u * (f32)(1 + (al & 1))));
                if (al == 2)                     /* only what is on this side of the bridge */
                    sh = u < 0.20f + 0.075f * (f32)i ? 0.0f : ph * wav((u - 0.20f - 0.075f * (f32)i) / (0.80f - 0.075f * (f32)i));
                else if (al == 4)                /* pulled aside, and it rattles */
                    sh = (i < 3 ? -1.0f : 1.0f) * (0.75f + 0.25f * ph) * wav(0.5f * u * u) + 0.22f * vis->k[0] * wav(u * 4.0f - age[i] * 3.0f) * wav(0.5f * u);
                else if (al == 5)                /* broken in cells, left and right */
                    sh = ph * (j & 2 ? 0.8f : -0.8f) * (0.6f + 0.6f * vis->k[0]);
                xy[2 * j] -= amp * sh * dy * il;
                xy[2 * j + 1] += amp * sh * dx * il;
            }
        if (al == 0) wide *= 0.6f + 0.16f * (f32)i;
        if (al == 1) wide *= 1.4f;
        if (al == 7) a *= 0.8f + 0.2f * wav(spin + (f32)(i >> 1) * (1.0f / 6.0f) + 0.43f);
        if (al == 5)
            for (j = 0; j + 1 < SEG; j += 2)
                g_line(xy[2 * j], xy[2 * j + 1] - 2.0f, xy[2 * j], xy[2 * j + 3] - 2.0f, wide + 1.0f, a);
        else if (al == 7 && w <= 0.01f)          /* straight: one line will do */
            g_line(xy[0], xy[1], xy[2 * SEG], xy[2 * SEG + 1], wide, a);
        else
            g_poly(xy, SEG + 1, 0, wide, a);
        if (w > 0.05f && al != 2) {
            f32 s = age[i] * 1.5f, at = fractf(s);
            int half;
            if (((int)s) & 1) at = 1.0f - at;    /* there and back */
            for (half = -1; half <= 1; half += 2) {
                u = 0.5f + 0.5f * (f32)half * at;
                if (al == 1) u = 0.5f + 0.42f * w * (f32)half * wav(age[i] * 0.55f + 0.25f);       /* they roll to and fro in the hollow */
                if (al >= 3 && half > 0 && al != 6) continue;
                if (al == 3) u = 0.7f - age[i] * 1.1f;                 /* up, and out over the neck */
                if (al == 4) u = 1.0f - at;
                if (al == 5) u = minf(1.0f, age[i] * 3.0f);
                if (al == 7) u = fractf(s * 0.7f);
                j = iclamp((int)(u * (f32)SEG), 0, SEG - 1);
                at = u * (f32)SEG - (f32)j;
                x = lerpf(xy[2 * j], xy[2 * j + 2], at); y = lerpf(xy[2 * j + 1], xy[2 * j + 3], at);
                if (u < 0.0f) x += 5.0f * wav(age[i] * 1.3f + 0.1f * (f32)i);
                spark(x, y, al == 1 ? 8.0f : 6.0f, w);
            }
        }
        if (al < 2) {
            g_rect(xy[0] - 4.0f, xy[1] - 4.0f, 9.0f, 8.0f, 0.45f + 0.55f * w);
            g_rect(xy[2 * SEG] - 4.0f, xy[2 * SEG + 1] - 4.0f, 9.0f, 8.0f, 0.45f + 0.55f * w);
        }
        swing[i] *= exp2fx(-vis->dt * fall);
        age[i] += vis->dt;
    }
    for (; i < BEAMS; i++) { swing[i] = 0.0f; age[i] = 9.0f; }
}

const InstDef inst_string = {
    "STRING",
    {255, 200, 70},
    {"BRIGHT", "STEEL", "DAMP", "BODY"},
    {"GUITAR", "NYLON", "KOTO", "HARP", "SITAR", "CLAV", "BANJO", "TWELVE"},
    {{60, 45, 15, 45}, 0, {0, 50, 100, 50}, {0, 45, 0, 0}, {0, 3, 24, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.45f,
    string_block, string_note, string_render, 0, string_draw,
};
