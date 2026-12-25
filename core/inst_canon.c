/* CANON: one key, and the note answers itself. A follower is the same note coming in later, a little
 * softer, moved by the kind's own interval; up to four of them, each with a second voice beside it if
 * asked (DUET). A follower keeps the length the key was held for: let go early and they still come in,
 * so the voice stays up until the last of them is done. */
#include "internal.h"
#include "gfx.h"
#include "dsp.h"

#define PARTS 5                                  /* the note and its four followers */

enum { SINE, PULSE, REED };

typedef struct Kind {
    uint8_t wave;
    f32 ratio, bend, hold;                       /* the wave that bends it: its pitch, how far, how much of that stays */
    f32 attack, decay, stay;                     /* one entry: seconds, seconds, and the level it settles at */
    f32 fade;                                    /* each follower against the one before it */
    int8_t step[PARTS - 1];                      /* how far each follower stands from the note, in semitones */
    int8_t duet;                                 /* and the second voice from its own */
    uint8_t back;                                /* 1: a follower swells up to its place, as a tape run backwards */
    f32 lvl;
} Kind;

static const Kind KINDS[8] = {
    {SINE,  2.0f, 0.34f, 0.25f, 0.004f, 0.30f, 0.34f, 0.80f, {0, 0, 0, 0},      7,  0, 0.42f},    /* ROUND */
    {SINE,  1.0f, 0.26f, 0.40f, 0.006f, 0.42f, 0.30f, 0.82f, {12, 0, 12, 24},   7,  0, 0.52f},    /* OCTAVE */
    {REED,  1.0f, 0.10f, 0.50f, 0.010f, 0.36f, 0.32f, 0.84f, {7, 12, 19, 24},   4,  0, 0.32f},    /* FIFTHS */
    {SINE,  3.0f, 0.22f, 0.15f, 0.003f, 0.26f, 0.26f, 0.84f, {5, -5, 12, -12},  4,  0, 0.44f},    /* MIRROR */
    {SINE,  4.0f, 0.20f, 0.10f, 0.002f, 0.20f, 0.16f, 0.90f, {4, 7, 12, 16},    12, 0, 0.47f},    /* STAIRS */
    {REED,  2.0f, 0.16f, 0.60f, 0.008f, 0.34f, 0.22f, 0.92f, {0, 12, 7, 12},    7,  1, 0.27f},    /* REWIND */
    {SINE,  3.5f, 0.42f, 0.05f, 0.001f, 0.55f, 0.08f, 0.78f, {0, 12, 7, 19},    12, 0, 0.39f},    /* BELLS */
    {PULSE, 1.0f, 0.00f, 0.00f, 0.001f, 0.12f, 0.24f, 0.80f, {12, 0, 12, 0},    7,  0, 0.45f},    /* PIXEL */
};
static const f32 BEATS[8] = {0.125f, 0.1875f, 0.25f, 0.375f, 0.5f, 0.75f, 1.0f, 1.5f};     /* APART */

typedef struct Round {
    f32 ph[PARTS][3];                            /* the note, what bends it, the second voice */
    f32 lvl[PARTS], rel[PARTS];                  /* where each one's level stands; how far it has let go */
    f32 at[PARTS], semi[PARTS], lean[PARTS];     /* when it comes in, its interval, which way it drifts */
    f32 duet, clock, held, apart;                /* held < 0: the key is still down */
    int n;
} Round;
static Round R[NVOICE];

static int apart_of(f32 k) { return iclamp((int)(k * 7.0f + 0.5f), 0, 7); }
static int echoes_of(f32 k) { return iclamp((int)(k * 4.0f + 0.5f), 0, PARTS - 1); }

static void canon_block(const Blk *b) { (void)b; }

static void canon_note(Voice *v, const Blk *b)
{
    const Kind *k = &KINDS[b->algo & 7];
    Round *r = &R[v->idx % NVOICE];
    uint32_t rnd = 0x5EED0001u + (uint32_t)(v->r1 * 65535.0f) * 7919u;
    int i;
    r->apart = BEATS[apart_of(b->k[1])] * 60.0f / maxf(b->bpm, 30.0f);
    r->n = 1 + echoes_of(b->k[0]);
    r->clock = 0.0f;
    r->held = -1.0f;
    r->duet = (f32)(scale_snap(v->note + k->duet) - v->note);
    for (i = 0; i < PARTS; i++) {
        f32 loose = i ? 0.22f * b->k[3] * rng_s(&rnd) : 0.0f;
        r->ph[i][0] = r->ph[i][1] = r->ph[i][2] = 0.0f;
        r->lvl[i] = 0.0f;
        r->rel[i] = 1.0f;
        r->at[i] = r->apart * ((f32)i + loose);
        r->semi[i] = i ? (f32)(scale_snap(v->note + k->step[i - 1]) - v->note) : 0.0f;
        r->lean[i] = i ? (i & 1 ? 1.0f : -1.0f) * (0.6f + 0.4f * rng_f(&rnd)) : 0.0f;
    }
    v->pan *= 0.6f;
}

static void canon_render(Voice *v, const Blk *b, f32 *out, int n)
{
    const Kind *k = &KINDS[b->algo & 7];
    Round *r = &R[v->idx % NVOICE];
    f32 dt = (f32)n * b->isr, drift = b->k[3], loud = k->lvl, let = 1.0f, per = 1.0f / (f32)n, duet = 0.75f * b->k[2];
    int i, j, left = 0, forced = 0;

    for (j = 0; j < n; j++)
        out[j] = 0.0f;
    if (v->stage == 4) {
        if (r->held < 0.0f)
            r->held = r->clock;
        let = v->env_prev > 0.00001f ? v->env / v->env_prev : 0.0f;
        forced = let < 0.75f;                    /* the engine wants it gone: no waiting for the followers */
    }
    for (i = 0; i < r->n; i++) {
        f32 age = r->clock - r->at[i], e, l0 = r->lvl[i], l1, dl, f, f1, f2, bend, base, swell = 0.0f;
        f32 p = r->ph[i][0], m = r->ph[i][1], d = r->ph[i][2];
        if (age < 0.0f) {
            left = 1;
            continue;
        }
        if (k->back && i)
            swell = r->apart * 0.8f;
        if (swell > 0.0f && age < swell)
            e = (age / swell) * (age / swell);
        else if (age < swell + k->attack)
            e = swell > 0.0f ? 1.0f : (age + dt) / (k->attack + dt);
        else
            e = k->stay + (1.0f - k->stay) * exp2fx(-(age - swell - k->attack) * 1.4427f / k->decay);
        if (r->held >= 0.0f && age >= r->held + swell)
            r->rel[i] *= let;
        l1 = minf(e, 1.0f) * r->rel[i];
        for (j = 0; j < i; j++)
            l1 *= k->fade;
        r->lvl[i] = l1;
        if (r->rel[i] > 0.002f)
            left = 1;
        if (l0 + l1 < 0.0001f)
            continue;
        dl = (l1 - l0) * per;
        base = v->pitch + b->bend + r->semi[i];
        base += drift * r->lean[i] * (0.17f + 0.12f * tsin(fractf(r->clock * (0.31f + 0.07f * (f32)i))));
        f = minf(mtof(base) * b->isr, 0.3f);
        f1 = minf(f * k->ratio, 0.45f);
        f2 = minf(f * exp2fx((r->duet + 0.06f * drift) * (1.0f / 12.0f)), 0.4f);
        /* less of it on the high notes, or it folds back */
        bend = k->bend * (k->hold + (1.0f - k->hold) * e) * VEL_FM(v) * clampf(1.4f - 9.0f * f1, 0.0f, 1.0f);
        for (j = 0; j < n; j++) {
            f32 x;
            p += f; if (p >= 1.0f) p -= 1.0f;
            m += f1; if (m >= 1.0f) m -= 1.0f;
            if (k->wave == PULSE)
                x = pulse_bl(p, f, 0.25f);
            else {
                x = tsin(p + bend * tsin(m));
                if (k->wave == REED) x += 0.45f * x * x * x;
            }
            if (duet > 0.0f) {
                d += f2; if (d >= 1.0f) d -= 1.0f;
                x += duet * (k->wave == PULSE ? pulse_bl(d, f2, 0.5f) : tsin(d + 0.6f * bend * x));
            }
            out[j] += x * l0;
            l0 += dl;
        }
        r->ph[i][0] = p;
        r->ph[i][1] = m;
        r->ph[i][2] = d;
    }
    for (j = 0; j < n; j++)
        out[j] = softclip(out[j] * loud);
    r->clock += dt;
    if (v->stage == 4 && !forced && v->env > 0.0f)
        v->env = left ? v->env_prev : 0.0f;
}

/* ---- the picture: a note comes out of a gate and runs down its lane; each follower has a gate and a lane of
 * its own, and runs it again. What the lanes are is the kind's: rings, hops, a fan, a mirror, a flight of
 * stairs, tape between two reels, a row of bells, falling blocks ---- */
#define SEEN 14
enum { ROUND, OCTAVE, FIFTHS, MIRROR, STAIRS, REWIND, BELLS, PIXEL };

static int glass;                                /* 1: the picture's other half is being drawn (MIRROR) */

static f32 bell_x(int i) { return 33.0f + 43.5f * (f32)i; }
static f32 bell_y(int i) { return 74.0f + 24.0f * (f32)(i * 2 % 5) - 6.0f * (f32)i; }

/* where lane i is, u of the way along it (0..1), h pixels off it */
static SMALL void place(int kind, int i, f32 u, f32 h, f32 *x, f32 *y)
{
    f32 r, t, k = (f32)i;
    switch (kind) {
    case ROUND:                                  /* rings, once round from the top */
        r = 106.0f - 18.0f * k + 0.5f * h;
        t = u - 0.25f + 0.035f * k;
        *x = 120.0f + r * tsin(t + 0.25f);
        *y = 120.0f + r * tsin(t);
        break;
    case OCTAVE:                                 /* one long hop, then two, four, eight, sixteen */
        *x = 220.0f - 206.0f * u;
        *y = 60.0f + 38.0f * k - (36.0f - 3.0f * k) * absf(tsin(0.5f * u * (f32)(1 << i))) - 0.4f * h;
        break;
    case FIFTHS:                                 /* a fan out of one corner */
        r = 34.0f + 176.0f * u;
        t = -0.012f - 0.054f * k;
        *x = 16.0f + r * tsin(t + 0.25f) + h * tsin(t);
        *y = 216.0f + r * tsin(t) - h * tsin(t + 0.25f);
        break;
    case MIRROR:                                 /* out from the middle, bending away from the level */
        t = i & 1 ? -(f32)((i + 1) / 2) : (f32)(i / 2);
        *x = 120.0f + (glass ? -1.0f : 1.0f) * (14.0f + 94.0f * u);
        *y = 120.0f + 26.0f * t + 22.0f * t * u * u - 0.6f * h;
        break;
    case STAIRS:                                 /* up from the step below, and there it sits */
        t = minf(u * 9.0f, 1.0f);
        r = minf((u - 0.11f) * 12.0f, 1.0f);
        *x = 32.0f + 44.0f * (k - 1.0f + t) + 0.9f * h;
        *y = 199.0f - 34.0f * (k - 1.0f + t) - (t < 1.0f ? 120.0f * t * (1.0f - t) : 40.0f * r * (1.0f - r));
        break;
    case REWIND:                                 /* five tracks of a tape, the wrong way */
        *x = 20.0f + 200.0f * u;
        *y = 154.0f + 15.0f * k - 0.25f * h;
        break;
    case BELLS:                                  /* it falls out of the bell */
        *x = bell_x(i) + 0.9f * h;
        *y = bell_y(i) + 6.0f + 60.0f * u + 130.0f * u * u;
        break;
    default:                                     /* down a well, a cell at a time */
        *x = 32.0f + 44.0f * k + 13.0f * (f32)iclamp(ifloor(h * 0.15f + 0.5f), -1, 1);
        *y = 27.0f + 13.0f * (f32)ifloor(u * 14.0f);
    }
}

/* what a lane looks like with nothing on it; lit: 1 as a note comes out, dying away */
static SMALL void lane(int kind, int i, f32 now, f32 lit, f32 a)
{
    f32 x, y, x1, y1, dx, dy, s, w;
    static const uint8_t HOPS[PARTS] = {12, 16, 20, 32, 48};
    int j, n = kind == OCTAVE ? HOPS[i] : kind == ROUND ? 36 - 4 * i : kind == MIRROR ? 5 : 1;

    if (kind == STAIRS) {
        x = 11.0f + 44.0f * (f32)i;
        y = 171.0f - 34.0f * (f32)i + 34.0f;
        s = fractf(now * 0.4f) * 5.0f - (f32)i;  /* a light goes up and up */
        if (lit > 0.03f) g_glow(x + 22.0f, y - 6.0f, 18.0f + 14.0f * lit, a * 0.7f * lit);
        g_line(x, y, x + 43.0f, y, 2.4f + 2.0f * lit, a * (0.65f + 0.35f * lit));
        g_line(x, y, x, y + 34.0f, 1.4f, a * 0.5f);
        for (j = 1; j < 4; j++)
            g_line(x + 11.0f * (f32)j, y + 7.0f, x + 11.0f * (f32)j, 222.0f, 1.0f, a * (0.18f + 0.35f * lit));
        if (s >= 0.0f && s < 1.0f) g_line(x + 34.0f * s, y, x + 34.0f * s + 9.0f, y, 4.0f, a * 0.8f);
        return;
    }
    if (kind == BELLS) {
        static const int8_t CUP[20] = {-3, -30, -8, -25, -10, -10, -16, 0, 16, 0, 10, -10, 8, -25, 3, -30, 0, 0, 0, 5};
        f32 q[20], bx = bell_x(i), top = bell_y(i) - 36.0f;
        w = (0.012f + 0.30f * lit * (1.0f - lit)) * tsin(now * (0.55f + 0.05f * (f32)i) + 0.2f * (f32)i);
        dx = tsin(w); dy = tsin(w + 0.25f);
        for (j = 0; j < 10; j++) {               /* the bell, its rim (points 3, 4) and the clapper (the last two) */
            s = j > 7 ? 1.8f : 1.0f;
            x = (f32)CUP[2 * j]; y = (f32)CUP[2 * j + 1] + 36.0f;
            q[2 * j] = bx + x * dy - y * dx * s;
            q[2 * j + 1] = top + y * dy + x * dx;
        }
        g_line(bx, 14.0f, bx, top + 4.0f, 1.3f, a * 0.45f);
        if (lit > 0.05f) g_glow(q[16], q[17] - 12.0f, 28.0f, a * 0.65f * lit);
        g_fill(q, 8, a * (0.16f + 0.4f * lit));
        g_poly(q, 8, 1, 2.0f, a * (0.6f + 0.4f * lit));
        g_disc(q[18], q[19], 3.6f, a);
        return;
    }
    if (kind == PIXEL) {
        x = 32.0f + 44.0f * (f32)i;
        for (j = 0; j < 14; j++) {
            s = j == (int)(now * 7.0f + 5.0f * (f32)i) % 14 ? 6.0f : 2.0f;
            for (n = -1; n < 2; n++)
                g_rect(x + 13.0f * (f32)n - 0.5f * s, 27.0f + 13.0f * (f32)j - 0.5f * s, s, s, a * 0.35f);
        }
        for (j = -1; j < 2; j++)                 /* the lid it drops from, and the floor */
            g_rect(x + 13.0f * (f32)j - 6.0f, 210.0f, 12.0f, 7.0f, a * 0.40f);
        g_rect(x - 19.0f, 10.0f, 38.0f, 5.0f + 6.0f * lit, a * (0.45f + 0.55f * lit));
        return;
    }
    place(kind, i, 0.0f, 0.0f, &x, &y);
    dx = x; dy = y;
    for (j = 1; j <= n; j++) {
        place(kind, i, (f32)j / (f32)n, 0.0f, &x1, &y1);
        g_line(x, y, x1, y1, 1.2f, 0.36f * a);
        x = x1; y = y1;
    }
    for (j = 0; j < 7; j++) {                    /* beads run with the notes */
        place(kind, i, ((f32)j + fractf(now * 2.917f)) / 7.0f, 0.0f, &x, &y);
        g_rect(x - 1.5f, y - 1.5f, 3.0f, 3.0f, 0.55f * a);
    }
    /* the gate a note comes out of, square across the lane */
    x = dx; y = dy;
    place(kind, i, 0.01f, 0.0f, &dx, &dy);
    dx -= x; dy -= y;
    s = rsqrtf(dx * dx + dy * dy + 1.0e-6f);
    dx *= s; dy *= s;
    w = (kind == ROUND || kind == REWIND ? 6.0f : kind == FIFTHS ? 8.0f : 11.0f) + 2.0f * lit;
    x -= 5.0f * dx; y -= 5.0f * dy;
    if (lit > 0.03f) g_glow(x, y, 12.0f + 16.0f * lit, a * 0.80f * lit);
    g_line(x - dy * w, y + dx * w, x + dy * w, y - dx * w, 2.6f + 2.0f * lit, a * (0.5f + 0.5f * lit));
    for (j = -1; j < 2; j += 2)
        g_line(x + dy * w * (f32)j, y - dx * w * (f32)j, x + dy * w * (f32)j + 5.0f * dx, y - dx * w * (f32)j + 5.0f * dy, 2.2f, a * 0.7f);
}

static SMALL void canon_draw(const Vis *vis)
{
    static f32 born[SEEN], high[SEEN], flash[PARTS], now;
    static uint32_t count;
    static int at;
    int i, j, m, n = 1 + echoes_of(vis->k[0]), kind = vis->algo & 7;
    f32 gap = BEATS[apart_of(vis->k[1])] * 0.5f + 0.06f;

    if (vis->fresh) {
        for (i = 0; i < SEEN; i++) born[i] = -100.0f;
        for (i = 0; i < PARTS; i++) flash[i] = 0.0f;
        now = 0.0f;
        count = vis->notes;
    }
    now += vis->dt;
    if (vis->notes != count) {
        count = vis->notes;
        at = (at + 1) % SEEN;
        born[at] = now;
        high[at] = clampf((vis->last_pitch - 66.0f) * 0.7f, -11.0f, 11.0f);
    }
    if (kind == MIRROR)                          /* the glass */
        for (i = 0; i < 9; i++) g_line(120.0f, 14.0f + 25.0f * (f32)i, 120.0f, 26.0f + 25.0f * (f32)i, 1.6f, 0.5f);
    if (kind == BELLS) g_line(12.0f, 14.0f, 228.0f, 14.0f, 3.0f, 0.5f);
    if (kind == REWIND)
        for (i = 0; i < 2; i++) {                /* the reels, turning back; the tape goes from one to the other */
            f32 x = 66.0f + 108.0f * (f32)i, r = 38.0f - 12.0f * (f32)i;
            g_ring(x, 74.0f, 47.0f, 1.6f, 0.55f);
            g_ring(x, 74.0f, r, 2.4f, 0.25f);    /* (as much tape as is on it) */
            g_ring(x, 74.0f, 14.0f, 2.0f, 0.7f);
            for (j = 0; j < 3; j++) {
                f32 t = (f32)j * 0.3333f - now * (i ? 0.42f : 0.30f);
                g_line(x + 5.0f * tsin(t + 0.25f), 74.0f + 5.0f * tsin(t), x + 13.0f * tsin(t + 0.25f), 74.0f + 13.0f * tsin(t), 3.4f, 0.8f);
                g_line(x + 36.0f * tsin(t + 0.25f), 74.0f + 36.0f * tsin(t), x + 45.0f * tsin(t + 0.25f), 74.0f + 45.0f * tsin(t), 2.4f, 0.6f);
            }
            g_line(i ? 220.0f : 20.0f, 144.0f, i ? 221.0f : 19.0f, 80.0f, 1.4f, 0.4f);
        }
    for (i = 0; i < PARTS; i++) {
        f32 a = i < n ? 1.0f - 0.13f * (f32)i : 0.14f;
        flash[i] *= exp2fx(-vis->dt * (kind == BELLS ? 2.2f : 7.0f));
        for (glass = kind == MIRROR; glass >= 0; glass--)
            lane(kind, i, now, flash[i], a);
        glass = 0;
        for (j = 0; j < SEEN && i < n; j++) {
            f32 age = now - born[j] - gap * (f32)i, u = age * (1.0f / 2.4f), h, x, y, x1, y1, s, b;
            if (age < 0.0f || u >= 1.0f) continue;
            if (age < 0.05f) flash[i] = 1.0f;
            h = clampf(high[j] + 0.55f * (f32)(i ? KINDS[kind].step[i - 1] : 0), -14.0f, 14.0f);
            h += vis->k[3] * (f32)i * 1.6f * tsin(now * 0.9f + (f32)j * 0.37f);
            s = 11.0f - (f32)i;
            b = a * minf(1.0f, (1.0f - u) * 5.0f);
            if (kind == FIFTHS || kind == REWIND) s *= 0.55f + 0.75f * u;     /* it comes nearer; it swells */
            if (kind == PIXEL) s = 12.0f;
            if (kind == STAIRS) b *= 1.0f - 0.7f * u;
            if (kind == BELLS && u < 0.4f)       /* the ring of it goes out below the bell */
                g_arc(bell_x(i), bell_y(i), 10.0f + 80.0f * u, 0.08f, 0.42f, 2.0f, a * (0.8f - 2.0f * u));
            for (glass = kind == MIRROR; glass >= 0; glass--) {
                place(kind, i, u, glass ? -h : h, &x, &y);
                for (m = 1; m < (kind == PIXEL ? 4 : 3); m++) {     /* what it leaves behind it (on a tape run back: ahead of it) */
                    if (kind == STAIRS && u > 0.12f) break;
                    place(kind, i, sat(kind == REWIND ? u + 0.07f * (f32)m : u - (kind == PIXEL ? 0.0714f : 0.05f) * (f32)m), glass ? -h : h, &x1, &y1);
                    if (kind == PIXEL) g_rect(x1 - 6.0f, y1 - 6.0f, 12.0f, 12.0f, b * (0.5f - 0.13f * (f32)m));
                    else g_beam(x, y, x1, y1, 3.6f, 1.5f, b * 0.5f / (f32)m, b * 0.4f / (f32)(m + 1), 0.3f);
                    if (kind != PIXEL) { x = x1; y = y1; }
                }
                place(kind, i, u, glass ? -h : h, &x, &y);
                g_rect(x - 0.5f * s, y - 0.5f * s, s, s, b);
                if (glass) {                     /* in the glass, only its outline */
                    g_mode(G_PAINT);
                    g_rect(x - 0.5f * s + 2.0f, y - 0.5f * s + 2.0f, s - 4.0f, s - 4.0f, 0.0f);
                    g_mode(G_MAX);
                }
                if (vis->k[2] > 0.04f)
                    g_rect(x - 0.5f * s + 2.0f, y - 0.5f * s - 6.5f, s - 4.0f, 3.5f, b * vis->k[2]);
            }
            glass = 0;
        }
    }
}

const InstDef inst_canon = {
    "CANON",
    {60, 220, 255},
    {"ECHOES", "APART", "DUET", "DRIFT"},
    {"ROUND", "OCTAVE", "FIFTHS", "MIRROR", "STAIRS", "REWIND", "BELLS", "PIXEL"},
    {{75, 57, 15, 20}, 0, {0, 50, 100, 48}, {0, 45, 0, 0}, {0, 3, 26, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.42f,
    canon_block, canon_note, canon_render, 0, canon_draw,
};
