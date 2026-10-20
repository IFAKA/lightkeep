/*
 * hal_album.c - the soundtrack as an album to listen to (ALBUM.md). The game's own composer writes every melody
 * (music_test_piece: the same pieces the game plays); an arranger here makes two of them into a track of about
 * three minutes, and a studio render plays it as the game's speaker cannot: 44.1 kHz stereo, a sub-octave under
 * the bass, a pad, a bell, a stereo reverb, no 11-bit PWM.
 *
 *   a track:   intro (the pad, then the bass) -> A -> interlude (the bell says A's motif) -> A with the bell's
 *              canon a bar behind -> B -> B on the bell -> A again -> A's last phrase slowing to the held tonic
 *   the keys:  the game's (day C pentatonic in the season's mode, night A minor, the same five notes); a turn
 *              (dusk, dawn) moves from one to the other at B, so the return is the same tune in the other light
 *   the seeds: chosen, not drawn: the best of 4,000 pieces by merit() (folk-song steps, a leap or two turned
 *              back, a climax in the contrast phrase, rhythm with variety, no tune twice on the album)
 *   bands:     every note in its key; each phrase 16 eighths; integrated loudness within 0.5 LU of the track's
 *              target; true peak under -1 dBTP (4x oversampled); no DC; the end under -60 dBFS; the melody
 *              the loudest part; tracks of 2-5 minutes, an album of 35-45; the same bytes when rendered twice
 *
 * usage: build/album [dir]   (default soundtrack/: NN Title.wav and tracklist.md)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define SR 44100
#define MAXT (SR * 330)                            /* a track's longest: 5.5 minutes */
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rs = 1;                            /* the arranger's own dice (a track sets them, so it renders the same) */
static double rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (double)(rs >> 8) / 16777216.0; }

/* ---------- the keys: the game's ---------- */
typedef struct { bool night, tense; int season, tonic; const uint8_t *sc; double bpm; } mkey_t;

static mkey_t mkey(bool night, bool tense, int season, double bpm)
{
    static const double bpm_season[4] = {76, 84, 72, 66};     /* the game's tempos (audio.c compose) */
    mkey_t k = {night, tense, season, night ? 69 : 72, music_scale(season, night), 0};
    k.bpm = bpm > 0 ? bpm : tense ? 56 : night ? 63 : bpm_season[season & 3];
    return k;
}
static int semi(const mkey_t *k, int idx) { int o = idx >= 0 ? idx / 5 : -((4 - idx) / 5); return k->sc[idx - o * 5] + 12 * o; }
static int mod5(int i) { return ((i % 5) + 5) % 5; }
static const char *mode_name(const mkey_t *k)
{
    static const char *n[4] = {"C major pentatonic", "C mixolydian pentatonic", "C dorian pentatonic", "C minor pentatonic"};
    return k->night ? "A minor pentatonic" : n[k->season == SPRING ? 0 : k->season == SUMMER ? 1 : k->season == AUTUMN ? 2 : 3];
}

/* A chord on scale step r: its root, a third (else a fourth, else a second) and a fifth (else a sixth...), from the scale. */
static void chord(const mkey_t *k, int r, int out[3])
{
    int root = semi(k, mod5(r)), has[12] = {0};
    for (int d = 0; d < 5; d++) has[((k->sc[d] - root) % 12 + 12) % 12] = 1;
    static const int third[3] = {4, 3, 5}, fifth[5] = {7, 9, 8, 10, 6};
    int t = 2, f = 7;
    for (int i = 0; i < 3; i++) if (has[third[i]]) { t = third[i]; break; }
    for (int i = 0; i < 5; i++) if (has[fifth[i]] && fifth[i] != t) { f = fifth[i]; break; }
    out[0] = root; out[1] = root + t; out[2] = root + f;
}

/* ---------- the game's melodies ---------- */
typedef struct { int n, nph, len, tonic; int8_t idx[64]; uint8_t dur[64], first[64]; uint32_t seed; bool theme; } mel_t;

static mel_t get_mel(bool night, bool tense, uint32_t seed)
{
    mel_t m;
    memset(&m, 0, sizeof m);
    music_test_piece(night, tense, seed);
    m.n = music_notes(m.idx, m.dur, m.first, 64, &m.tonic);
    m.seed = seed;
    m.dur[m.n - 1] -= 4;                                 /* the game holds its last note; the arranger holds its own */
    for (int i = 0; i < m.n; i++) { m.len += m.dur[i]; m.nph += m.first[i]; }
    static const int8_t T[7] = {2, 3, 4, 3, 2, 1, 0};
    m.theme = m.n >= 7;
    for (int i = 0; i < 7 && m.theme; i++) if (m.idx[i] != T[i]) m.theme = false;
    return m;
}

static mel_t last_phrase(const mel_t *m)
{
    mel_t p = *m;
    int at = 0;
    for (int i = 0; i < m->n; i++) if (m->first[i]) at = i;
    p.n = m->n - at; p.len = 0; p.nph = 1;
    for (int i = 0; i < p.n; i++) { p.idx[i] = m->idx[at + i]; p.dur[i] = m->dur[at + i]; p.first[i] = i == 0; p.len += p.dur[i]; }
    return p;
}

/* How good a tune it is, as a listener would hear it (the day's scale; the night's has the same steps). */
static double merit(const mel_t *m, const mkey_t *k)
{
    int s[64], leaps = 0, turned = 0, run = 1, worst_run = 1, hi = -99, lo = 99, hi_at = 0, kinds = 0, seen[16] = {0};
    double steps = 0;
    for (int i = 0; i < m->n; i++) {
        s[i] = semi(k, m->idx[i]);
        if (s[i] > hi) { hi = s[i]; hi_at = i; }
        if (s[i] < lo) lo = s[i];
        if (!seen[m->dur[i] & 15]++) kinds++;
        if (!i) continue;
        int d = abs(s[i] - s[i - 1]);
        steps += d;
        run = d ? 1 : run + 1;
        if (run > worst_run) worst_run = run;
        if (d >= 5) { leaps++; if (i + 1 < m->n && (s[i + 1] - s[i]) * (s[i] - s[i - 1]) < 0) turned++; }
    }
    int ph = 0, climax_ph = 0;
    for (int i = 0; i <= hi_at; i++) if (m->first[i]) climax_ph = ph++;
    double mean = steps / (m->n - 1), x = 0;
    x -= fabs(mean - 2.4) * 2;                          /* folk song: about 2 semitones a move (Huron) */
    x += leaps >= 1 && leaps <= 3 ? 1.0 : -1.0;         /* a leap or two for interest */
    x += turned == leaps ? 0.5 : -0.5;                  /* and each turned back */
    x += hi - lo >= 8 && hi - lo <= 14 ? 1.0 : -1.0;    /* range: an arch, not a drone or a scatter */
    x += m->nph >= 4 && (climax_ph == 2 || climax_ph == 3) ? 1.5 : 0;   /* the high point in the contrast */
    x += kinds >= 3 ? 0.5 : -0.5;
    x -= worst_run >= 3 ? 2 : 0;                        /* one note three times is a stall */
    return x;
}

static mel_t used[64];
static int nused;
static bool same_tune(const mel_t *m)
{
    for (int u = 0; u < nused; u++) {
        const mel_t o = used[u];
        int same = 0;
        for (int i = 0; i < 8 && i < m->n && i < o.n; i++) same += m->idx[i] == o.idx[i] && m->dur[i] == o.dur[i];
        if (same >= 6 && !(m->theme && o.theme)) return true;   /* the theme may open more than one piece */
        if (o.seed == m->seed) return true;
    }
    return false;
}

/* The best of 4,000 seeds: theme (opens with the theme), or a contrast to a (higher, another opening). */
static mel_t pick_tune(bool night, bool tense, uint32_t base, bool theme, const mel_t *a)
{
    mkey_t k = mkey(false, tense, SPRING, 0);
    mel_t best = {0};
    double bx = -1e9;
    for (uint32_t i = 0; i < 4000; i++) {
        mel_t m = get_mel(night, tense, base + i * 7919u);
        if (m.theme != theme || m.len != 16 * m.nph) continue;
        double x = merit(&m, &k);
        if (a) {
            double ma = 0, mb = 0;
            for (int j = 0; j < a->n; j++) ma += semi(&k, a->idx[j]);
            for (int j = 0; j < m.n; j++) mb += semi(&k, m.idx[j]);
            x += mb / m.n >= ma / a->n + 1 ? 1.0 : -1.0;
            if (m.idx[0] == a->idx[0] && !theme) x -= 1;
        }
        if (x > bx && !same_tune(&m)) { bx = x; best = m; }
    }
    used[nused++] = best;
    return best;
}

/* ---------- the score ---------- */
enum { I_LEAD, I_BASS, I_PAD, I_BELL, NI };
typedef struct { double t, len; float midi, vel, pan, tone; uint8_t ins; } ev_t;
static ev_t E[30000];
static int ne, off_key;
static const mkey_t *ck;
static float tone;                                 /* the pad's filter: the light of the track */

static void ev(int ins, double t, double len, int midi, double vel, double pan)
{
    int pc = ((midi - ck->tonic) % 12 + 12) % 12, ok = 0;
    for (int d = 0; d < 5; d++) ok |= ck->sc[d] == pc;
    if (!ok) off_key++;
    if (ne < (int)(sizeof E / sizeof *E)) E[ne++] = (ev_t){t, len, (float)midi, (float)vel, (float)pan, tone, (uint8_t)ins};
}

typedef struct { double t0, e; int len, rit; } sclock_t;
static double at(const sclock_t *c, double p)      /* the time of eighth p; a ritardando stretches the last rit to 1.6x */
{
    double p0 = c->len - c->rit;
    if (!c->rit || p <= p0) return c->t0 + p * c->e;
    if (p > c->len) return at(c, c->len) + (p - c->len) * c->e * 1.6;
    double x = (p - p0) / c->rit;
    return c->t0 + p0 * c->e + c->rit * c->e * (x + 0.2 * x * x * x);
}

/* A root per half bar: the chord that holds the melody's notes, home at a phrase's start and end, moving by the bar. */
static int harmonize(const mel_t *m, const mkey_t *k, int8_t *root)
{
    int nh = m->len / 4, p = 0, endd[16] = {0}, ph = -1;
    double w[64][12] = {{0}};
    for (int i = 0; i < m->n; i++) {
        if (m->first[i]) ph++;
        int pc = ((semi(k, m->idx[i]) % 12) + 12) % 12;
        for (int q = p; q < p + m->dur[i] && q / 4 < 64; q++) w[q / 4][pc] += q == p ? 1.5 : 1.0;
        if (i + 1 == m->n || m->first[i + 1]) endd[ph & 15] = mod5(m->idx[i]);
        p += m->dur[i];
    }
    static const int cand[4] = {0, 3, 4, 1};
    int prev = -1, prev2 = -1;
    for (int h = 0; h < nh; h++) {
        int bc = 0;
        double bs = -1e9;
        for (int c = 0; c < 4; c++) {
            int r = cand[c], ct[3];
            chord(k, r, ct);
            double s = 0;
            for (int pc = 0; pc < 12; pc++) {
                if (!w[h][pc]) continue;
                int iv = ((pc - ct[0]) % 12 + 12) % 12;
                bool in = iv == 0 || iv == ((ct[1] - ct[0]) % 12) || iv == ((ct[2] - ct[0]) % 12);
                s += w[h][pc] * (in ? 1.0 : iv == 2 || iv == 9 ? 0.3 : -0.6);
            }
            if (h % 4 == 0 && r == 0) s += 0.6;
            if (h % 2 == 1 && r == prev) s += 0.5;
            if (r == prev && r == prev2) s -= 0.8;
            if (h % 4 == 3) { int d = endd[(h / 4) & 15]; s += d == 0 ? (r == 0) * 3.0 : (d == 3 || d == 1) ? (r == 3) * 2.0 : 0; }
            if (h == nh - 1) s += (r == 0) * 5.0;
            if (s > bs) { bs = s; bc = r; }
        }
        root[h] = (int8_t)bc; prev2 = prev; prev = bc;
    }
    return nh;
}

static void pad_chord(const mkey_t *k, int r, double t, double len, double g)
{
    int ct[3];
    chord(k, r, ct);
    int base = ct[0] >= 7 ? -12 : 0;
    for (int i = 0; i < 3; i++) ev(I_PAD, t, len, k->tonic - 12 + base + ct[i], g, i == 1 ? -0.5 : i == 2 ? 0.5 : 0);
}
static void bass_note(const mkey_t *k, int r, double t, double len, double g)
{
    int ct[3];
    chord(k, r, ct);
    ev(I_BASS, t, len, k->tonic - 24 + (ct[0] >= 7 ? ct[0] - 12 : ct[0]), g, 0);
}

enum { L_LEAD = 1, L_BASS = 2, L_PAD = 4, L_CANON = 8, L_BELL = 16, L_PEDAL = 32, L_LOW = 64, L_HOLD = 128 };

/* A piece into the score from t0; returns where it ends (a hold: the last chord rings on for 6 s). */
static double place(const mel_t *m, const mkey_t *k, double t0, int fl, double g, int rit)
{
    ck = k;
    sclock_t c = {t0, 30.0 / k->bpm, m->len, rit};
    int p = 0;
    for (int i = 0; i < m->n; i++) {
        double t = at(&c, p), d = at(&c, p + m->dur[i]) - t, ring = d * 1.6;
        if (ring < 0.6) ring = 0.6;
        if (i + 2 < m->n) { double gap = at(&c, p + m->dur[i] + m->dur[i + 1]) - t - 0.01; if (ring > gap) ring = gap; }
        bool last = i + 1 == m->n;
        if (last) ring = d + (fl & L_HOLD ? 5.0 : 1.6);
        int midi = k->tonic + semi(k, m->idx[i]) - (fl & L_LOW ? 12 : 0);
        double vel = g * (0.94 + 0.12 * rnd()) * (p % 8 == 0 ? 1.12 : 1.0) * (last ? 0.92 : 1.0), pan = i & 1 ? 0.18 : -0.18;
        if (fl & L_LEAD) ev(I_LEAD, t, ring, midi, vel, pan);
        if (fl & L_BELL) ev(I_BELL, t, ring, midi + 12, vel * 0.85, pan * 2);
        if ((fl & L_CANON) && p + 8 < m->len) ev(I_BELL, at(&c, p + 8), ring, midi + 12, vel * 0.4, -pan * 2.5);
        p += m->dur[i];
    }
    int8_t root[64];
    int nh = harmonize(m, k, root);
    for (int h0 = 0, h1; h0 < nh; h0 = h1) {
        for (h1 = h0 + 1; h1 < nh && root[h1] == root[h0]; h1++) {}
        double t = at(&c, 4 * h0), end = at(&c, 4 * h1) + (h1 == nh ? (fl & L_HOLD ? 6.0 : 0.4) : 0);
        if (fl & L_PAD) pad_chord(k, root[h0], t, end - t, g);
        if ((fl & L_BASS) && !(fl & L_PEDAL)) bass_note(k, root[h0], t, end - t - 0.02, g);
    }
    if (fl & L_PEDAL) bass_note(k, 0, t0, at(&c, m->len) - t0 + (fl & L_HOLD ? 6.0 : 0), g);
    if (fl & L_HOLD) ev(I_BELL, at(&c, m->len), 4.0, k->tonic + 12, g * 0.35, 0.3);
    return at(&c, m->len) + (fl & L_HOLD ? 6.0 : 0);
}

/* Bars of the pad (0 3 / 0 4 1 3: home, then a turn back towards it), the bass from the second bar, the motif on the bell. */
static double interlude(const mel_t *motif, const mkey_t *k, double t0, int bars, bool bell, double g)
{
    ck = k;
    static const int R2[2] = {0, 3}, R4[4] = {0, 4, 1, 3};
    double bar = 8 * 30.0 / k->bpm;
    for (int b = 0; b < bars; b++) {
        int r = bars == 4 ? R4[b] : R2[b & 1];
        pad_chord(k, r, t0 + b * bar, bar, g);
        if (b || bars < 2) bass_note(k, r, t0 + b * bar, bar - 0.02, g * (b ? 1.0 : 0.7));
    }
    if (bell && motif) {
        int p = 0;
        for (int i = 0; i < motif->n && p < 8; p += motif->dur[i++])
            ev(I_BELL, t0 + (bars >= 4 ? bar : 0) + p * 30.0 / k->bpm, 1.0, k->tonic + 12 + semi(k, motif->idx[i]), g * 0.55, -0.35);
    }
    return t0 + bars * bar;
}

/* ---------- the tracks ---------- */
enum { K_SONG, K_THEME, K_CAVE, K_TURN, K_TENSE };
typedef struct {
    const char *title; int kind; bool night; int season; bool night2; int season2; double bpm, lufs, wet;
    uint32_t base; const char *note; mel_t a, b;
} track_t;

static track_t TR[] = {
    {"Welcome Back", K_THEME, false, SPRING, false, SPRING, 0, -18, -9, 101, "the theme, as the title plays it, and its answer", {0}, {0}},
    {"Blossom", K_SONG, false, SPRING, false, SPRING, 0, -18, -9, 202, "C major pentatonic, the year's first light", {0}, {0}},
    {"Long Days", K_SONG, false, SUMMER, false, SUMMER, 0, -18, -10, 303, "mixolydian: the flat seventh, warm and open", {0}, {0}},
    {"Come Back Here at Night", K_TURN, false, SUMMER, true, SUMMER, 70, -18, -8, 404, "day turns to night at B; the same tune comes back in A minor", {0}, {0}},
    {"Tonight's Moon", K_SONG, true, SPRING, true, SPRING, 0, -19, -7, 505, "A minor pentatonic, C major's own notes in the dark", {0}, {0}},
    {"The Glooms Are Out", K_TENSE, true, SPRING, true, SPRING, 0, -20, -6, 606, "the tense night: slower, lower, held over a pedal", {0}, {0}},
    {"The Gem Bell", K_CAVE, true, SPRING, true, SPRING, 56, -21, -4, 707, "no voice, only the bell, far away, over a drone", {0}, {0}},
    {"The Lights Wake", K_TURN, true, SPRING, false, SPRING, 66, -18, -8, 808, "night turns to day at B: the tune of the dark, now in C", {0}, {0}},
    {"This View in Another Season", K_SONG, false, AUTUMN, false, AUTUMN, 0, -18, -9, 909, "dorian: a minor third, a bright sixth", {0}, {0}},
    {"Frost Shrine", K_SONG, false, WINTER, false, WINTER, 0, -19, -7, 1010, "C minor pentatonic, the slowest season", {0}, {0}},
    {"Sixty Blocks North-East", K_SONG, true, SPRING, true, SPRING, 0, -19, -7, 1111, "a night piece for the star that falls", {0}, {0}},
    {"Next Time", K_THEME, false, SPRING, false, SPRING, 66, -19, -8, 1212, "the theme again, slower, to close", {0}, {0}},
};
#define NTR ((int)(sizeof TR / sizeof *TR))

static double arrange(track_t *tr)
{
    ne = 0; off_key = 0; rs = tr->base * 2654435761u | 1u;
    bool tense = tr->kind == K_TENSE, cave = tr->kind == K_CAVE;
    mkey_t ka = mkey(tr->night, tense, tr->season, tr->bpm), kb = mkey(tr->night2, tense, tr->season2, tr->bpm);
    tone = tr->night ? 650.0f : 950.0f;
    if (cave) tone = 420.0f;
    int lead = cave ? L_BELL | L_LOW : L_LEAD, pedal = tense || cave ? L_PEDAL : 0;
    double t = 0.02;
    t = interlude(NULL, &ka, t, ka.bpm <= 66 ? 4 : 2, false, 1.0);
    t = place(&tr->a, &ka, t, lead | L_BASS | L_PAD | pedal, 1.0, 0);
    t = interlude(&tr->a, &ka, t, cave ? 4 : 2, true, 1.0);
    t = place(&tr->a, &ka, t, lead | L_BASS | L_PAD | pedal | (tense || cave ? 0 : L_CANON), 1.0, 0);
    if (tr->kind == K_TURN) tone = tr->night2 ? 650.0f : 950.0f;
    t = place(&tr->b, &kb, t, lead | L_BASS | L_PAD | pedal, 1.0, 0);
    t = interlude(&tr->b, &kb, t, cave ? 4 : 2, true, 0.9);
    t = place(&tr->b, &kb, t, (cave ? L_BELL : L_BELL | L_LOW) | L_BASS | L_PAD | pedal, 0.9, 0);
    t = place(&tr->a, &kb, t, lead | L_PAD | L_BASS | pedal, 0.9, 0);
    mel_t end = last_phrase(&tr->a);
    t = place(&end, &kb, t, lead | L_PAD | L_BASS | pedal | L_HOLD, 0.85, 16);
    return t + 2.0;
}

/* ---------- the instruments ---------- */
static float *L, *R, *SND, *WL, *WR;
static double stem[NI];

static inline double tri(double ph) { return 4.0 * (ph < 0.5 ? 0.5 - ph : ph - 0.5) - 1.0; }
static inline double blep(double t, double dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}
static inline double pulse(double ph, double inc, double duty)
{
    double u = ph - duty;
    if (u < 0) u += 1.0;
    return (ph < duty ? 1.0 : -1.0) + blep(ph, inc) - blep(u, inc) - (2.0 * duty - 1.0);
}

static void put(int i, double s, double pan, double send, int ins)
{
    if (i < 0 || i >= MAXT) return;
    double a = (pan + 1.0) * M_PI / 4;
    L[i] += (float)(s * cos(a)); R[i] += (float)(s * sin(a)); SND[i] += (float)(s * send);
    stem[ins] += s * s;
}

static void synth(const ev_t *e)
{
    double f = 440.0 * pow(2.0, (e->midi - 69.0) / 12.0);
    int t0 = (int)(e->t * SR), n = (int)(e->len * SR);
    if (e->ins == I_LEAD) {                              /* the game's triangle, a sine under it, a late vibrato */
        int na = (int)(0.006 * SR), nr = (int)(0.03 * SR);
        double k = pow(10, -46.0 / 20 / (n > 1 ? n : 1)), amp = e->vel * 0.30, ph = 0, ph2 = 0;
        for (int i = 0; i < n + nr; i++) {
            double tt = (double)i / SR, vib = tt > 0.3 ? 0.0035 * fmin(1, (tt - 0.3) * 2) * sin(2 * M_PI * 4.8 * tt) : 0;
            double inc = f * (1 + vib) / SR, env = amp * (i < na ? sin(M_PI / 2 * i / na) * sin(M_PI / 2 * i / na) : 1);
            if (i >= n) env *= 1.0 - (double)(i - n) / nr;
            put(t0 + i, (0.62 * tri(ph) + 0.38 * sin(2 * M_PI * ph2)) * env, e->pan, 0.35, I_LEAD);
            ph += inc; if (ph >= 1) ph -= 1;
            ph2 += inc; if (ph2 >= 1) ph2 -= 1;
            if (i >= na) amp *= k;
        }
    } else if (e->ins == I_BASS) {                      /* the triangle bass, and the octave under it the speaker never had */
        int na = (int)(0.02 * SR), nr = (int)(0.15 * SR);
        double k = pow(10, -12.0 / 20 / (n > 1 ? n : 1)), amp = e->vel * 0.12, ph = 0, ph2 = 0;
        for (int i = 0; i < n + nr; i++) {
            double env = amp * (i < na ? (double)i / na : 1);
            if (i >= n) env *= 0.5 + 0.5 * cos(M_PI * (i - n) / nr);
            put(t0 + i, (0.65 * tri(ph) + 0.45 * sin(2 * M_PI * ph2)) * env, 0, 0.12, I_BASS);
            ph += f / SR; if (ph >= 1) ph -= 1;
            ph2 += f / 2 / SR; if (ph2 >= 1) ph2 -= 1;
            amp *= k;
        }
    } else if (e->ins == I_PAD) {                       /* two soft pulses a few cents apart, one each side, under a low-pass */
        int na = (int)(1.2 * SR), nr = (int)(1.6 * SR);
        double a = 1 - exp(-2 * M_PI * e->tone / SR), l1 = 0, l2 = 0, r1 = 0, r2 = 0, p1 = 0, p2 = 0;
        double i1 = f * pow(2, -5 / 1200.0) / SR, i2 = f * pow(2, 5 / 1200.0) / SR, g = e->vel * 0.018, ang = (e->pan + 1.0) * M_PI / 4;
        for (int i = 0; i < n + nr; i++) {
            double env = g * (i < na ? sin(M_PI / 2 * i / na) * sin(M_PI / 2 * i / na) : 1);
            if (i >= n) env *= 0.5 + 0.5 * cos(M_PI * (i - n) / nr);
            double x1 = pulse(p1, i1, 0.3), x2 = pulse(p2, i2, 0.3);
            l1 += a * (x1 - l1); l2 += a * (l1 - l2); r1 += a * (x2 - r1); r2 += a * (r1 - r2);
            int j = t0 + i;
            if (j >= 0 && j < MAXT) {
                double sl = l2 * env * cos(ang) * 1.41, sr = r2 * env * sin(ang) * 1.41;
                L[j] += (float)sl; R[j] += (float)sr; SND[j] += (float)((sl + sr) * 0.25);
                stem[I_PAD] += 0.5 * (sl * sl + sr * sr);
            }
            p1 += i1; if (p1 >= 1) p1 -= 1;
            p2 += i2; if (p2 >= 1) p2 -= 1;
        }
    } else {                                            /* a bell: a sine, struck by a 3.5x partial that fades fast */
        int na = (int)(0.002 * SR), N = n + 3 * SR;
        double idx0 = 1.4 * fmin(1.0, 1500.0 / f) * fmin(1.0, e->tone / 950.0), amp = e->vel * 0.15;
        for (int i = 0; i < N; i++) {
            double tt = (double)i / SR, env = amp * exp(-tt / 1.0) * (i < na ? (double)i / na : 1);
            if (i > na && env < 1e-5) break;
            double s = sin(2 * M_PI * f * tt + idx0 * exp(-tt / 0.12) * sin(2 * M_PI * 3.5 * f * tt));
            put(t0 + i, s * env, e->pan, 0.55, I_BELL);
        }
    }
}

/* Freeverb (Jezar, 2000): eight damped combs and four all-passes a side, the right side 23 samples wider. */
#define NC 8
#define NA 4
static float cb[2][NC][1700], ab[2][NA][600], cst[2][NC];
static int ci[2][NC], ai[2][NA];
static void reverb(int n, double room, double damp)
{
    static const int CT[NC] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617}, AT[NA] = {556, 441, 341, 225};
    memset(cb, 0, sizeof cb); memset(ab, 0, sizeof ab); memset(cst, 0, sizeof cst); memset(ci, 0, sizeof ci); memset(ai, 0, sizeof ai);
    float fb = (float)(room * 0.28 + 0.7), d1 = (float)(damp * 0.4), d2 = 1 - d1;
    int pre = SR / 50;
    for (int i = 0; i < n; i++) {
        float in = (i >= pre ? SND[i - pre] : 0) * 0.015f;
        for (int s = 0; s < 2; s++) {
            float out = 0;
            for (int c = 0; c < NC; c++) {
                int len = CT[c] + 23 * s;
                float y = cb[s][c][ci[s][c]];
                cst[s][c] = y * d2 + cst[s][c] * d1;
                cb[s][c][ci[s][c]] = in + cst[s][c] * fb;
                if (++ci[s][c] >= len) ci[s][c] = 0;
                out += y;
            }
            for (int a = 0; a < NA; a++) {
                int len = AT[a] + 23 * s;
                float b = ab[s][a][ai[s][a]];
                ab[s][a][ai[s][a]] = out + b * 0.5f;
                out = b - out;
                if (++ai[s][a] >= len) ai[s][a] = 0;
            }
            (s ? WR : WL)[i] = out;
        }
    }
}

/* ---------- the master ---------- */
typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } biquad;
static double bq(biquad *f, double x)
{
    double y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1; f->x1 = x; f->y2 = f->y1; f->y1 = y;
    return y;
}
static biquad mk(double b0, double b1, double b2, double a0, double a1, double a2) { return (biquad){b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0, 0, 0, 0, 0}; }
static void kweight(biquad *s1, biquad *s2)        /* BS.1770's two stages at 44.1 kHz (as hal_sound.c designs them) */
{
    double fs = SR, A = pow(10, 3.99984 / 40), w = 2 * M_PI * 1681.974 / fs, c = cos(w), al = sin(w) / (2 * 0.7071752), sq = 2 * sqrt(A) * al;
    *s1 = mk(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
             (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    w = 2 * M_PI * 38.13547 / fs; c = cos(w); al = sin(w) / (2 * 0.5003270);
    *s2 = mk((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}

static double *kE;
static double lufs(const float *l, const float *r, int n)   /* integrated: 400 ms blocks, 75% overlap, gated -70 then -10 relative */
{
    biquad a1, a2, b1, b2;
    kweight(&a1, &a2); kweight(&b1, &b2);
    for (int i = 0; i < n; i++) { double x = bq(&a2, bq(&a1, l[i])), y = bq(&b2, bq(&b1, r[i])); kE[i] = x * x + y * y; }
    int w = SR * 2 / 5, hop = SR / 10, nb = 0;
    static double blk[MAXT / (SR / 10) + 8];
    double acc = 0;
    for (int i = 0; i < w && i < n; i++) acc += kE[i];
    for (int at0 = 0; at0 + w <= n; at0 += hop) {
        if (at0) { for (int i = at0 - hop; i < at0; i++) acc -= kE[i]; for (int i = at0 + w - hop; i < at0 + w; i++) acc += kE[i]; }
        blk[nb++] = acc / w;
    }
    double gate = pow(10, (-70 + 0.691) / 10), sum = 0;
    int cnt = 0;
    for (int pass = 0; pass < 2; pass++) {
        sum = 0; cnt = 0;
        for (int k = 0; k < nb; k++) if (blk[k] > gate) { sum += blk[k]; cnt++; }
        if (!cnt) return -200;
        gate = sum / cnt * 0.1;
    }
    return -0.691 + 10 * log10(sum / cnt);
}

static double true_peak(const float *x, int n)      /* 4x oversampled (a 48-tap Blackman-windowed sinc per phase) */
{
    static double h[4][25];
    static int init;
    if (!init) {
        for (int k = 0; k < 4; k++)
            for (int j = -12; j <= 12; j++) {
                double t = j - k / 4.0, s = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t), u = (t + 12.5) / 25.0;
                h[k][j + 12] = s * (0.42 - 0.5 * cos(2 * M_PI * u) + 0.08 * cos(4 * M_PI * u));
            }
        init = 1;
    }
    double best = 0;
    for (int i = 12; i < n - 12; i++) {
        double a = fabs(x[i]);
        if (a > best) best = a;
        if (a < best * 0.5) continue;                    /* nowhere near: an inter-sample peak is at most ~3 dB over its samples */
        for (int k = 1; k < 4; k++) {
            double y = 0;
            for (int j = -12; j <= 12; j++) y += x[i + j] * h[k][j + 12];
            if (fabs(y) > best) best = fabs(y);
        }
    }
    return 20 * log10(best + 1e-12);
}

static void wav(const char *path, const int16_t *s, int frames)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); fails++; return; }
    uint32_t data = (uint32_t)frames * 4, riff = 36 + data, sr = SR, br = SR * 4, fmt = 16;
    uint16_t pcm = 1, ch = 2, al = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&al, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(s, 4, (size_t)frames, f);
    fclose(f);
}

typedef struct { int frames; double lufs, tp, dr, dc, tail, lead_db, pad_db, bass_db, bell_db; uint64_t hash; } result_t;
static int16_t *PCM;

static result_t render_track(track_t *tr)
{
    result_t res = {0};
    double len = arrange(tr);
    int n = (int)(len * SR);
    if (n > MAXT) n = MAXT;
    memset(L, 0, sizeof(float) * MAXT); memset(R, 0, sizeof(float) * MAXT); memset(SND, 0, sizeof(float) * MAXT);
    memset(stem, 0, sizeof stem);
    for (int i = 0; i < ne; i++) synth(&E[i]);
    bool cave = tr->kind == K_CAVE;
    reverb(n, cave ? 0.92 : 0.84, cave ? 0.55 : 0.35);
    double ed = 0, ew = 0;                               /* the reverb set to its level under the dry sound */
    for (int i = 0; i < n; i++) { ed += L[i] * L[i] + R[i] * R[i]; ew += WL[i] * WL[i] + WR[i] * WR[i]; }
    double gw = sqrt(ed / (ew + 1e-20) * pow(10, tr->wet / 10));
    double x1l = 0, y1l = 0, x1r = 0, y1r = 0, cdc = 1 - 2 * M_PI * 10.0 / SR;
    int fade = 3 * SR;
    for (int i = 0; i < n; i++) {
        double l = L[i] + gw * WL[i], r = R[i] + gw * WR[i];
        double yl = l - x1l + cdc * y1l, yr = r - x1r + cdc * y1r;   /* DC out (10 Hz) */
        x1l = l; y1l = yl; x1r = r; y1r = yr;
        double g = i >= n - fade ? 0.5 + 0.5 * cos(M_PI * (i - (n - fade)) / fade) : 1;
        L[i] = (float)(yl * g); R[i] = (float)(yr * g);
    }
    double lu = lufs(L, R, n), gain = pow(10, (tr->lufs - lu) / 20);
    for (int i = 0; i < n; i++) { L[i] *= (float)gain; R[i] *= (float)gain; }
    double tp = fmax(true_peak(L, n), true_peak(R, n));
    if (tp > -1.0) {                                     /* never over -1 dBTP: give up loudness, not shape */
        double g2 = pow(10, (-1.0 - tp) / 20);
        for (int i = 0; i < n; i++) { L[i] *= (float)g2; R[i] *= (float)g2; }
        tp = -1.0;
    }
    res.lufs = lufs(L, R, n); res.tp = tp;
    res.dr = 10 * log10(gw * gw * ew / ed);
    uint32_t d = 0x2545F491u;
    uint64_t hsh = 1469598103934665603ull;
    double sum = 0, tail = 0;
    for (int i = 0; i < n; i++) {
        for (int c = 0; c < 2; c++) {
            d ^= d << 13; d ^= d >> 17; d ^= d << 5;
            double t1 = (double)(d & 0xFFFF) / 65536.0, t2 = (double)(d >> 16) / 65536.0;   /* TPDF dither, 1 LSB */
            double v = (c ? R[i] : L[i]) * 32768.0 + (t1 - t2);
            int s = v > 32767 ? 32767 : v < -32768 ? -32768 : (int)lrint(v);
            PCM[2 * i + c] = (int16_t)s;
            hsh = (hsh ^ (uint16_t)s) * 1099511628211ull;
            sum += s;
            if (i >= n - SR / 10 && abs(s) > tail) tail = abs(s);
        }
    }
    res.frames = n; res.hash = hsh;
    res.dc = 20 * log10(fabs(sum / (2.0 * n)) / 32768.0 + 1e-12);
    res.tail = 20 * log10(tail / 32768.0 + 1e-12);
    double tot = stem[I_LEAD] + stem[I_BASS] + stem[I_PAD] + stem[I_BELL] + 1e-20;
    res.lead_db = 10 * log10(stem[I_LEAD] / tot + 1e-12); res.bass_db = 10 * log10(stem[I_BASS] / tot + 1e-12);
    res.pad_db = 10 * log10(stem[I_PAD] / tot + 1e-12); res.bell_db = 10 * log10(stem[I_BELL] / tot + 1e-12);
    return res;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "soundtrack";
    mkdir(dir, 0755);
    runner_init();
    S.music = 1; S.sound = 1;
    in_world = true; scr = SC_PLAY;
    L = calloc(MAXT, sizeof *L); R = calloc(MAXT, sizeof *R); SND = calloc(MAXT, sizeof *SND);
    WL = calloc(MAXT, sizeof *WL); WR = calloc(MAXT, sizeof *WR); kE = calloc(MAXT, sizeof *kE);
    PCM = calloc((size_t)MAXT * 2, sizeof *PCM);
    if (!L || !R || !SND || !WL || !WR || !kE || !PCM) { puts("out of memory"); return 1; }

    /* the seeds: A first (the theme for the theme's tracks), then B as its contrast */
    for (int t = 0; t < NTR; t++) {
        track_t *tr = &TR[t];
        bool tense = tr->kind == K_TENSE;
        tr->a = pick_tune(tr->night, tense, tr->base * 100003u, tr->kind == K_THEME, NULL);
        tr->b = pick_tune(tr->night2, tense, tr->base * 100003u + 1u, tr->kind == K_THEME, &tr->a);
        CHECK(tr->a.len == 16 * tr->a.nph && tr->b.len == 16 * tr->b.nph, "%s: a phrase is not 16 eighths", tr->title);
        mkey_t k = mkey(tr->night, tense, tr->season, 0);
        CHECK(tr->a.tonic == k.tonic, "%s: the game's tonic %d, the album's %d", tr->title, tr->a.tonic, k.tonic);
    }

    char path[600];
    snprintf(path, sizeof path, "%s/tracklist.md", dir);
    FILE *md = fopen(path, "w");
    if (md) fprintf(md, "# Until Tomorrow (LIGHTKEEP original soundtrack)\n\n| # | Title | Length | Key | Tempo | Seeds (A, B) | LUFS | True peak | |\n|---|---|---|---|---|---|---|---|---|\n");
    printf("%-2s %-28s %6s %5s %6s %6s %6s %6s %6s %6s %6s %5s\n", "#", "track", "len", "bpm", "LUFS", "TP", "rev", "lead", "bass", "pad", "bell", "off");
    double total = 0;
    uint64_t first_hash = 0;
    for (int t = 0; t < NTR; t++) {
        track_t *tr = &TR[t];
        result_t r = render_track(tr);
        if (!t) first_hash = r.hash;
        double secs = (double)r.frames / SR;
        total += secs;
        mkey_t ka = mkey(tr->night, tr->kind == K_TENSE, tr->season, tr->bpm), kb = mkey(tr->night2, tr->kind == K_TENSE, tr->season2, tr->bpm);
        printf("%-2d %-28s %3d:%02d %5.0f %6.1f %6.1f %6.1f %6.1f %6.1f %6.1f %6.1f %5d\n", t + 1, tr->title, (int)secs / 60, (int)secs % 60,
               ka.bpm, r.lufs, r.tp, r.dr, r.lead_db, r.bass_db, r.pad_db, r.bell_db, off_key);
        CHECK(off_key == 0, "%s: %d notes off the key", tr->title, off_key);
        CHECK(fabs(r.lufs - tr->lufs) <= 0.5, "%s: %.1f LUFS, target %.0f", tr->title, r.lufs, tr->lufs);
        CHECK(r.tp <= -1.0 + 1e-6, "%s: true peak %.2f dBTP", tr->title, r.tp);
        CHECK(r.dc < -60, "%s: DC %.0f dBFS", tr->title, r.dc);
        CHECK(r.tail < -60, "%s: the end at %.0f dBFS", tr->title, r.tail);
        CHECK(secs >= 120 && secs <= 300, "%s: %.0f s", tr->title, secs);
        if (tr->kind != K_CAVE) CHECK(r.lead_db >= r.pad_db + 3 && r.lead_db >= r.bass_db + 1 && r.lead_db >= r.bell_db + 1.5, "%s: the melody is not the loudest part", tr->title);
        snprintf(path, sizeof path, "%s/%02d %s.wav", dir, t + 1, tr->title);
        wav(path, PCM, r.frames);
        if (md) {
            char key[96];
            if (tr->kind == K_TURN) snprintf(key, sizeof key, "%s -> %s", mode_name(&ka), mode_name(&kb));
            else snprintf(key, sizeof key, "%s", mode_name(&ka));
            fprintf(md, "| %d | %s | %d:%02d | %s | %.0f | %u, %u | %.1f | %.1f | %s |\n", t + 1, tr->title, (int)secs / 60, (int)secs % 60,
                    key, ka.bpm, tr->a.seed, tr->b.seed, r.lufs, r.tp, tr->note);
        }
    }
    result_t again = render_track(&TR[0]);
    CHECK(again.hash == first_hash, "track 1 rendered twice is not the same bytes");
    printf("album: %d:%02d over %d tracks\n", (int)total / 60, (int)total % 60, NTR);
    CHECK(total >= 35 * 60 && total <= 45 * 60, "the album is %.1f minutes", total / 60);
    if (md) { fprintf(md, "\nTotal %d:%02d. Rendered by `build/album` from the game's composer: every melody is the game's; the harmony, the bell and the form are the arranger's.\n", (int)total / 60, (int)total % 60); fclose(md); }
    printf(fails ? "album: %d FAILED\n" : "album: all bands pass\n", fails);
    return fails ? 1 : 0;
}
