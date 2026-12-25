/* KALIMBA: a tine and a thumb. Six tones of a bar held at one end, each running down in its own time: the
 * high ones are the knock, the low one is the note. GLASS keeps the high ones alive and moves them apart;
 * BUZZ is the ring of wire round the tine, that rattles while the tine moves enough to lift it. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

#define MODES 6

typedef struct Kind {
    f32 ratio[MODES], amp[MODES];
    f32 ring, fall;                              /* seconds the note takes; how much sooner each tone above it goes */
    f32 thumb, dark;                             /* the knock of the thumb, and how low it sounds */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {{1.0f, 2.76f, 5.40f, 8.93f, 2.0f, 13.3f},   {1.0f, 0.30f, 0.20f, 0.10f, 0.12f, 0.05f}, 1.0f, 3.2f, 0.7f, 0.10f, 0.53f},   /* THUMB */
    {{1.0f, 2.0f, 3.0f, 6.27f, 4.0f, 9.4f},      {1.0f, 0.50f, 0.42f, 0.30f, 0.30f, 0.16f}, 1.5f, 0.9f, 0.3f, 0.50f, 0.50f},   /* BOX */
    {{1.0f, 3.98f, 9.20f, 2.0f, 16.0f, 6.0f},    {1.0f, 0.34f, 0.12f, 0.04f, 0.04f, 0.03f}, 0.40f, 3.0f, 1.0f, 0.06f, 0.65f},  /* WOOD */
    {{1.0f, 2.32f, 4.25f, 6.63f, 1.004f, 9.38f}, {1.0f, 0.36f, 0.26f, 0.20f, 0.55f, 0.12f}, 2.4f, 0.5f, 0.1f, 0.60f, 0.46f},   /* CRYSTAL */
    {{1.0f, 2.0f, 2.4f, 3.0f, 4.0f, 5.33f},      {1.0f, 0.70f, 0.55f, 0.40f, 0.45f, 0.30f}, 2.0f, 0.6f, 0.3f, 0.40f, 0.49f},   /* BELL */
    {{1.0f, 2.0f, 3.01f, 4.07f, 2.02f, 5.9f},    {1.0f, 0.85f, 0.36f, 0.22f, 0.40f, 0.10f}, 0.8f, 0.5f, 0.5f, 0.12f, 0.55f},   /* STEEL */
    {{1.0f, 1.007f, 2.71f, 2.73f, 5.15f, 8.1f},  {1.0f, 0.80f, 0.55f, 0.45f, 0.30f, 0.12f}, 3.6f, 0.4f, 0.2f, 0.05f, 0.47f},   /* BOWL */
    {{1.0f, 3.0f, 5.0f, 7.0f, 9.0f, 11.0f},      {1.0f, 0.42f, 0.30f, 0.22f, 0.17f, 0.12f}, 0.6f, 0.25f, 0.2f, 0.60f, 0.58f},  /* COIN */
};
/* how each tone moves as GLASS rises, in semitones: none of it a chord */
static const f32 SHIFT[MODES] = {0.0f, 1.1f, -1.7f, 1.4f, 0.0f, -1.2f};

static f32 wheel[NVOICE][MODES][2];

static void kalimba_block(const Blk *b) { (void)b; }

static void kalimba_note(Voice *v, const Blk *b)
{
    const Kind *k = &KINDS[b->algo & 7];
    int id = v->idx % NVOICE, i;
    f32 vel = (f32)v->vel * (1.0f / 127.0f), hard = b->k[0] * (0.6f + 0.4f * vel), sum = 0.0f, g;
    if (!v->u[0]) v->u[0] = 0x4A11B001u + v->idx * 4099u;
    for (i = 0; i < MODES; i++) {
        f32 a = k->amp[i];
        if (k->ratio[i] > 1.5f)                  /* a soft thumb leaves the high tones asleep */
            a *= exp2fx((hard - 0.5f) * 1.1f * minf(k->ratio[i], 8.0f) * 0.5f) * (0.5f + 1.4f * b->k[1]);
        wheel[id][i][0] = a;
        wheel[id][i][1] = 0.0f;
        sum += a * a;
    }
    g = rsqrtf(sum + 0.0001f);
    for (i = 0; i < MODES; i++)
        wheel[id][i][0] *= g;
    for (i = 0; i < 6; i++)
        v->s[i] = 0.0f;
    v->s[4] = 1.0f;                              /* the thumb */
    v->pan *= 1.1f;
}

static void kalimba_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    int id = v->idx % NVOICE, i, j;
    f32 y[CTRL], glass = b->k[1], buzz = b->k[3], most = 0.0f, thumb = v->s[4], kt = k->dark * (0.5f + b->k[0]);
    f32 rate = exp2fx(((f32)v->note - 60.0f) * (1.0f / 30.0f) + (0.5f - b->k[2]) * 4.6f) / k->ring;
    f32 fall = k->fall * (1.5f - 1.35f * glass), w0 = mtof(v->pitch + b->bend) * b->isr * H1_TAU;
    uint32_t rnd = v->u[0];

    if (n > CTRL) n = CTRL;
    for (j = 0; j < n; j++)
        y[j] = 0.0f;
    for (i = 0; i < MODES; i++) {
        f32 p = wheel[id][i][0], q = wheel[id][i][1], w = w0 * k->ratio[i], e, r, up = maxf(0.0f, k->ratio[i] - 1.01f);
        if (absf(p) + absf(q) < 0.00003f)
            continue;
        w *= exp2fx(SHIFT[i] * glass * (1.0f / 12.0f));
        if (w > 2.5f) { wheel[id][i][0] = wheel[id][i][1] = 0.0f; continue; }
        e = w * (1.0f - w * w * (1.0f / 24.0f) + w * w * w * w * (1.0f / 1920.0f));
        r = 1.0f - minf(0.05f, 2.0f * rate * (1.0f + fall * up) * b->isr);
        for (j = 0; j < n; j++) {
            p = p * r - e * q;
            q += e * p;
            y[j] += q;
        }
        wheel[id][i][0] = p;
        wheel[id][i][1] = q;
        most = maxf(most, absf(p) + absf(q));
    }
    for (j = 0; j < n; j++) {
        f32 x = y[j], w = noise_s(&rnd), lift;
        v->s[0] += (w - v->s[0]) * kt;
        v->s[1] += (v->s[0] - v->s[1]) * 0.03f;
        x += 1.1f * k->thumb * thumb * (v->s[0] - v->s[1]) * (0.4f + b->k[0]);
        thumb *= 0.9945f;
        if (buzz > 0.0f) {                       /* the wire is off the tine over a third of the swing, then lands */
            lift = maxf(0.0f, absf(y[j]) - 0.10f);
            lift = lift / (0.18f + lift);
            v->s[2] += ((x > 0.0f ? lift : -0.4f * lift) * (0.75f + 0.5f * w) - v->s[2]) * 0.55f;
            v->s[3] += (v->s[2] - v->s[3]) * 0.10f;
            x += 1.5f * buzz * (v->s[2] - v->s[3]);
        }
        out[j] = softclip(x * 0.95f) * k->lvl;
    }
    v->s[4] = thumb < 0.0001f ? 0.0f : thumb;
    v->u[0] = rnd;
    if (most < 0.0004f && v->age > 0.05f) {
        v->stage = 4;
        v->env = 0.0f;
    }
}

/* ---- the picture: nine things to pluck. A pluck shakes one and throws a block up, that falls back. The thumb piano,
 * and seven others made as the algorithm is: a box, bars of wood, shards, bells, a steel pan, a bowl, coins ---- */
#define TINES 9
#define BITS 10

static const uint8_t LEN[TINES] = {66, 82, 98, 114, 130, 122, 106, 90, 74};

static f32 wave(f32 t) { return tsin(fractf(t + 8.0f)); }

/* where the end of tine i is, at rest */
static SMALL void home(int algo, int i, f32 *x, f32 *y)
{
    f32 n = (f32)i, len = (f32)LEN[i], t;
    *x = 24.0f + 24.0f * n;
    *y = 34.0f + len;
    switch (algo) {
    case 1: *y = 106.0f - 0.56f * len; break;
    case 2: *x = 120.0f + 40.0f * wave(0.19f * n); *y = 35.0f + 21.0f * n; break;
    case 3:
        t = 0.047f * (n - 4.0f);
        *x = 120.0f + 1.32f * len * wave(t);
        *y = 222.0f - 1.32f * len * wave(t + 0.25f);
        break;
    case 4: *y = 76.0f + 14.0f * (f32)(i * 5 % 9); break;
    case 5:
        t = i < 6 ? n * (1.0f / 6.0f) : n * (1.0f / 3.0f) + 0.0833f;
        *x = 120.0f + (i < 6 ? 72.0f : 25.0f) * wave(t);
        *y = 120.0f - (i < 6 ? 72.0f : 25.0f) * wave(t + 0.25f);
        break;
    case 6: *x = 120.0f + 17.0f * (n - 4.0f); *y = 104.0f + (i & 1 ? -7.0f : 6.0f); break;
    case 7: *y = 176.0f - 13.0f * n; break;
    default: break;
    }
}

static SMALL void kalimba_draw(const Vis *vis)
{
    static f32 bend[TINES], age[TINES], bx[BITS], by[BITS], vy[BITS], vx[BITS];
    static uint32_t seen[NVOICE];
    static int next;
    int i, j, algo = vis->algo & 7;
    f32 all = 0.0f, last = 9.0f, fall = algo == 3 ? 70.0f : 300.0f, open = smooth01(vis->algo_t);

    if (vis->fresh) {
        for (i = 0; i < TINES; i++) { bend[i] = 0.0f; age[i] = 9.0f; }
        for (i = 0; i < BITS; i++) by[i] = 999.0f;
    }
    for (i = 0; i < NVOICE; i++) {
        if (vis->v[i].on && vis->v[i].serial != seen[i] && !vis->fresh) {
            int s = (int)vis->v[i].note % TINES;
            f32 vel = (f32)vis->v[i].vel * (1.0f / 127.0f), x, y;
            home(algo, s, &x, &y);
            bend[s] = 0.5f + 0.5f * vel;
            age[s] = 0.0f;
            for (j = 0; j < 2; j++) {
                next = (next + 1) % BITS;
                bx[next] = x;
                by[next] = y;
                vy[next] = -(150.0f + 70.0f * vel) * (j ? 0.72f : 1.0f) * (algo == 3 ? 0.4f : 1.0f);
                vx[next] = (x < 120.0f ? 1.0f : -1.0f) * (14.0f + 26.0f * (f32)j);
            }
        }
        seen[i] = vis->v[i].serial;
    }
    for (i = 0; i < TINES; i++) { all = maxf(all, bend[i]); last = minf(last, age[i]); }
    all = (f32)(int)(all * 6.0f + 0.9f) * (1.0f / 6.0f);     /* (in steps: a large thing that fades is sent whole each frame) */

    switch (algo) {                              /* what holds them */
    default:
        for (j = 0; j < 3; j++)                  /* the field: three rows of dots, deeper is dimmer */
            for (i = 0; i < 12; i++)
                g_rect(8.0f + 20.0f * (f32)i + (j & 1 ? 10.0f : 0.0f), 196.0f + 13.0f * (f32)j, 5.0f, 5.0f, 0.42f - 0.11f * (f32)j);
        break;
    case 1: {                                    /* BOX: the sound comes out of the hole */
        static const f32 SIDE[8] = {14, 112, 226, 112, 214, 226, 26, 226};
        g_poly(SIDE, 4, 1, 4.0f, 0.60f);
        g_disc(120.0f, 170.0f, 24.0f, 0.12f + 0.5f * all);
        g_ring(120.0f, 170.0f, 26.0f, 3.5f, 0.70f + 0.3f * all);
        for (j = 0; j < 2; j++) {
            f32 u = last * 1.6f - 0.35f * (f32)j;
            if (u > 0.0f && u < 1.0f) g_ring(120.0f, 170.0f, 28.0f + 16.0f * u, 2.0f, (1.0f - u) * 0.8f);
            g_rect(44.0f + 145.0f * (f32)j, 165.0f, 7.0f, 7.0f, 0.42f);
        }
        g_line(12.0f, 104.0f, 228.0f, 104.0f, 7.0f, 0.95f);
        break;
    }
    case 2:                                      /* WOOD: two cords */
        g_line(62.0f, 20.0f, 34.0f, 220.0f, 2.0f, 0.40f);
        g_line(178.0f, 20.0f, 206.0f, 220.0f, 2.0f, 0.40f);
        break;
    case 3:
        g_line(76.0f, 224.0f, 164.0f, 224.0f, 5.0f, 0.90f);
        break;
    case 7: break;
    case 5:                                      /* STEEL: the rim of the pan */
        g_ring(120.0f, 120.0f, 108.0f, 4.5f, 0.85f);
        break;
    case 6: {                                    /* BOWL: the wall, and the lip that sings */
        f32 xy[34], sing = 2.5f * maxf(0.0f, all - 0.2f) * wave(vis->t * 7.0f);
        for (i = 0; i < 17; i++) {
            f32 t = 0.25f - (f32)i * (0.5f / 16.0f);
            xy[2 * i] = 120.0f + 98.0f * wave(t);
            xy[2 * i + 1] = 104.0f + 100.0f * wave(t + 0.25f);
        }
        g_poly(xy, 17, 0, 4.0f, 0.60f);
        g_ellipse(120.0f, 104.0f, 98.0f + sing, 24.0f - sing, 4.0f, 0.90f);
        g_rect(88.0f, 205.0f, 64.0f, 8.0f, 0.60f);
        break;
    }
    }
    for (i = 0; i < TINES; i++) {
        f32 x, y, a = bend[i] * open, n = (f32)i, len = (f32)LEN[i], sw = a * 7.0f * wave(age[i] * 11.0f), s, xy[12], wx, wy;
        home(algo, i, &x, &y);
        wx = x; wy = 62.0f;
        s = x + sw;
        switch (algo) {
        default:                                 /* THUMB and BOX: a tine, hanging or standing */
            for (j = 0; j < 6; j++) {
                f32 u = (f32)j * 0.2f;
                xy[2 * j] = x + sw * u * u;
                xy[2 * j + 1] = lerpf(algo ? 106.0f : 34.0f, y, u);
            }
            g_poly(xy, 6, 0, 7.0f, 0.34f + 0.60f * a);
            g_rect(s - 7.0f, y - (algo ? 7.0f : 5.0f), 14.0f, 12.0f, 0.60f + 0.40f * a);
            if (algo) wy = 92.0f;
            break;
        case 2:                                  /* a bar, that gives under the block */
            s = 56.0f + 5.4f * n;
            y += 0.6f * absf(sw);
            g_rect(120.0f - s, y - 6.5f, 2.0f * s, 13.0f, 0.34f + 0.60f * a);
            g_rect(120.0f - s + 9.0f, y - 2.0f, 4.0f, 4.0f, 0.95f);
            g_rect(120.0f + s - 13.0f, y - 2.0f, 4.0f, 4.0f, 0.95f);
            wx = 120.0f + s - 26.0f; wy = y;
            break;
        case 3: {                                /* a shard, and the star that runs up it */
            f32 dx = (x - 120.0f) / len, dy = (y - 222.0f) / len, w = 7.0f + a;
            xy[0] = 120.0f + 14.0f * dx; xy[1] = 222.0f + 14.0f * dy;
            xy[2] = lerpf(120.0f, x, 0.78f) - w * dy; xy[3] = lerpf(222.0f, y, 0.78f) + w * dx;
            xy[4] = x; xy[5] = y;
            xy[6] = lerpf(120.0f, x, 0.78f) + w * dy; xy[7] = lerpf(222.0f, y, 0.78f) - w * dx;
            g_fill(xy, 4, 0.16f + 0.60f * a);
            g_poly(xy, 4, 1, 1.8f, 0.60f + 0.40f * a);
            if (a > 0.04f) {
                f32 r = 18.0f * a * (0.7f + 0.3f * wave(age[i] * 5.0f));
                g_line(x - r, y, x + r, y, 2.0f, 0.95f);
                g_line(x, y - r, x, y + r, 2.0f, 0.95f);
            }
            wx = lerpf(120.0f, x, 0.6f); wy = lerpf(222.0f, y, 0.6f);
            break;
        }
        case 4: {                                /* a bell on a cord, swinging */
            f32 top = 20.0f + 0.9f * (n - 4.0f) * (n - 4.0f), t = 0.03f * a * wave(age[i] * 1.7f), dx = -wave(t), dy = wave(t + 0.25f), w = 12.0f - 0.4f * n;
            f32 l = y - top;
            x += dx * l;
            y = top + dy * l;
            g_line(wx, top, x, y - 13.0f, 1.8f, 0.42f);
            xy[0] = x - 0.45f * w; xy[1] = y - 14.0f - 0.45f * w * dx;
            xy[2] = x + 0.45f * w; xy[3] = y - 14.0f + 0.45f * w * dx;
            xy[4] = x + w; xy[5] = y + 6.0f + w * dx;
            xy[6] = x - w; xy[7] = y + 6.0f - w * dx;
            g_fill(xy, 4, 0.40f + 0.50f * a);
            g_line(xy[6], xy[7], xy[4], xy[5], 3.0f, 0.75f + 0.25f * a);
            g_rect(x - 3.0f - 0.7f * sw, y + 9.0f, 6.0f, 6.0f, 0.60f + 0.40f * a);
            if (i) g_line(wx - 24.0f, 20.0f + 0.9f * (n - 5.0f) * (n - 5.0f), wx, top, 5.0f, 0.95f);
            wx = x; wy = y - 4.0f;
            break;
        }
        case 5:                                  /* a dent in the pan, and the ripple in it */
            s = i < 6 ? 25.0f - n : 13.0f;
            a = (f32)(int)(a * 8.0f + 0.5f) * 0.125f;
            g_disc(x, y, s, 0.14f + 0.62f * a);
            g_ring(x, y, s, 2.5f, 0.55f + 0.45f * a);
            if (a > 0.02f) g_ring(x, y, s * fractf(age[i] * 2.2f), 2.0f, 0.95f * minf(1.0f, 2.0f * a));
            g_rect(x - 3.0f, y - 3.0f, 6.0f, 6.0f, 0.60f + 0.40f * a);
            wx = x; wy = y + 0.6f * s;
            break;
        case 6:                                  /* a float on the water, and the ring it makes */
            for (j = 0; j < 2; j++) {
                f32 u = age[i] * 1.1f - 0.3f * (f32)j;
                if (u > 0.0f && u < 1.0f) g_ellipse(x, y, 6.0f + 24.0f * u, 2.0f + 6.0f * u, 1.6f, (1.0f - u) * minf(1.0f, 1.6f * a + 0.2f));
            }
            g_rect(x - 4.0f, y - 4.0f + 0.7f * sw, 8.0f, 8.0f, 0.50f + 0.50f * a);
            g_line(x, 142.0f + 0.35f * len - 20.0f, x, 142.0f + (0.35f * len - 20.0f) * (1.0f + a) + 12.0f, 3.0f, 0.22f + 0.6f * a);
            wx = x; wy = 142.0f;
            break;
        case 7: {                                /* a coin on its pillar, tossed */
            f32 up = maxf(0.0f, (150.0f * age[i] - 190.0f * age[i] * age[i]) * (0.6f + 0.4f * vis->k[0])), r = 8.0f + 2.5f * vis->k[0];
            f32 face = up > 0.0f ? absf(wave(age[i] * 3.0f + 0.25f)) : 1.0f;
            g_rect(x - 9.0f, y + 12.0f, 18.0f, 222.0f - y, 0.22f + 0.45f * a);
            g_rect(x - 10.0f, y + 10.0f, 20.0f, 4.0f, 0.70f + 0.30f * a);
            y -= up + r - 9.0f;
            g_ellipse(x, y, maxf(1.5f, r * face), r, 0.0f, 0.35f + 0.55f * a);
            g_ellipse(x, y, maxf(1.5f, r * face), r, 2.0f, 0.95f);
            wy = 210.0f;
            break;
        }
        }
        if (vis->k[1] > 0.02f)
            g_glow(x + (algo < 2 ? sw : 0.0f), y, 10.0f + 16.0f * a + 8.0f * vis->k[1], (0.15f + 0.7f * a) * vis->k[1]);
        if (vis->k[3] > 0.03f) {                 /* the wire, and how it shakes */
            f32 dy = a * 3.0f * wave(age[i] * 23.0f);
            g_line(wx - 7.0f, wy + dy, wx + 7.0f, wy - dy, 2.5f, minf(1.0f, vis->k[3] * 1.2f) * (0.5f + 0.5f * a));
        }
        bend[i] *= exp2fx(-vis->dt * (4.2f - 3.2f * vis->k[2]));
        age[i] = minf(99.0f, age[i] + vis->dt);
    }
    if (!algo) {                                 /* the bar they are held under */
        g_line(12.0f, 48.0f, 228.0f, 48.0f, 7.0f, 0.95f);
        g_line(20.0f, 30.0f, 220.0f, 30.0f, 3.5f, 0.55f);
    }
    for (i = 0; i < BITS; i++) {
        f32 s = 5.0f + 5.0f * vis->k[0];
        if (by[i] > 250.0f) continue;
        vy[i] += fall * vis->dt;
        bx[i] += vx[i] * vis->dt;
        by[i] += vy[i] * vis->dt;
        g_rect(bx[i] - 0.5f * s, by[i] - 0.5f * s, s, s, 0.95f);
        g_rect(bx[i] - 0.3f * s, by[i] - 0.5f * s - (vy[i] > 0.0f ? 9.0f : -9.0f), 0.6f * s, 0.6f * s, 0.35f);
    }
}

const InstDef inst_kalimba = {
    "KALIMBA",
    {90, 255, 170},
    {"BRIGHT", "GLASS", "DECAY", "BUZZ"},
    {"THUMB", "BOX", "WOOD", "CRYSTAL", "BELL", "STEEL", "BOWL", "COIN"},
    {{50, 35, 55, 12}, 0, {0, 50, 100, 62}, {0, 45, 0, 0}, {14, 3, 30, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.45f,
    kalimba_block, kalimba_note, kalimba_render, 0, kalimba_draw,
};
