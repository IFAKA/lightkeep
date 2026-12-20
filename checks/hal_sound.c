/*
 * hal_sound.c - the soundtrack's bands (milestone 7): renders every sound and composed pieces through the
 * game's own mixer and measures them. Loudness is BS.1770's K-weighted, relative to full scale: a sound's is its loudest
 * 200 ms (the ear's integration time), the music's is integrated (gated, 400 ms blocks).
 *
 *   by category: rewards -16, small rewards (pickups, crafts) and acts -20, creatures -22, alarms -18,
 *                a dig's blows -30 (five a second: under a break), steps -34, ambience -35, menus -26 (the sounds heard most: the diary says moving 32%, still 28%, menus 15%, digging 11%, underground 35%), cues -24
 *   in the key:  every pitched voice of a pitched sound, in all five keys, on a note of the scale (5 cents)
 *   clean:       no DC (mean under 1% of the peak), little under 300 Hz (a 28-40 mm speaker's floor),
 *                a 3.5 kHz pulse's aliases 30 dB under its harmonics
 *   music:       in the key, mostly steps, leaps turned back, ends on the tonic, pieces of 15-60 s,
 *                about -24 while playing; ducked 6-12 dB under a jingle
 *   the world:   quieter with distance and silent from 16 blocks; the cave's echo rings, then true silence;
 *                ten big sounds at once meet the limiter, never the rails; steps never the same twice running
 *
 * usage: build/sound [dir]   (with a dir: also writes every sound and a few pieces as WAV files)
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
#include "lightkeep.h"
#include "pwm_q11.h"

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *const sfx_name[NSFX] = {
    "dig", "break", "place", "step", "hurt", "mob_hurt", "growl", "eat",
    "pickup", "craft", "goal", "click", "ok", "splash", "tool_break", "death",
    "oink", "swing", "chest", "album", "love", "boop", "squeak", "shutter", "wade", "gush", "door",
    "wonder", "light", "wind", "bell", "bell_gem", "hoot",
    "dig_stone", "dig_wood", "dig_soft", "dig_leaf", "break_stone", "break_wood", "break_soft", "break_glass",
    "ore", "ore_gem", "star", "travel",
    "bird", "cricket", "lap", "wind_far", "mood",
    "back", "no", "step_stone", "step_wood", "step_gravel", "step_leaf", "vanish", "dusk", "dawn", "door_shut", "pour", "scoop", "thunder", "roof", "rain",
    "step_dirt", "step_sand", "step_snow", "step_ice", "dig_grass", "dig_sand", "dig_gravel", "dig_snow", "dig_ice",
    "break_grass", "break_sand", "break_gravel", "break_snow", "break_leaf", "break_ice", "swim", "stream",
    "yip", "wings", "scold", "plip", "plunk", "reel", "cast", "snap", "frog",
    "heron", "bat", "drip", "cave_cricket", "hollow",
};

/* the spec: each sound's category, so its loudness band */
enum { REW, ACT, UI, CRE, ALM, STP, AMB, CUE, HIT, SML, NC };   /* hit: a dig's repeated blows; sml: frequent small rewards */
static const char *const cat_name[NC] = {"reward", "act", "ui", "creature", "alarm", "step", "ambience", "cue", "hit", "small"};
static const float cat_target[NC] = {-16, -20, -26, -22, -18, -34, -35, -24, -30, -20}, cat_tol[NC] = {2.5f, 3, 3, 3.5f, 3, 3, 4, 3, 3, 2.5f};
static const uint8_t sfx_cat[NSFX] = {
    [SFX_DIG] = HIT, [SFX_BREAK] = ACT, [SFX_PLACE] = ACT, [SFX_STEP] = STP, [SFX_HURT] = ALM, [SFX_MOB_HURT] = CRE,
    [SFX_GROWL] = CRE, [SFX_EAT] = ACT, [SFX_PICKUP] = SML, [SFX_CRAFT] = SML, [SFX_GOAL] = REW, [SFX_CLICK] = UI,
    [SFX_OK] = UI, [SFX_SPLASH] = ACT, [SFX_TOOL_BREAK] = ALM, [SFX_DEATH] = ALM, [SFX_OINK] = CRE, [SFX_SWING] = ACT,
    [SFX_CHEST] = REW, [SFX_ALBUM] = REW, [SFX_LOVE] = REW, [SFX_BOOP] = CRE, [SFX_SQUEAK] = CRE, [SFX_SHUTTER] = UI,
    [SFX_WADE] = ACT, [SFX_GUSH] = ACT, [SFX_DOOR] = ACT, [SFX_WONDER] = REW, [SFX_LIGHT] = REW, [SFX_WIND] = AMB,
    [SFX_BELL] = UI, [SFX_BELL_GEM] = UI, [SFX_HOOT] = CRE,
    [SFX_DIG_STONE] = HIT, [SFX_DIG_WOOD] = HIT, [SFX_DIG_SOFT] = HIT, [SFX_DIG_LEAF] = HIT, [SFX_BREAK_STONE] = ACT,
    [SFX_BREAK_WOOD] = ACT, [SFX_BREAK_SOFT] = ACT, [SFX_BREAK_GLASS] = ACT, [SFX_ORE] = REW, [SFX_ORE_GEM] = REW,
    [SFX_STAR] = REW, [SFX_TRAVEL] = REW, [SFX_BIRD] = AMB, [SFX_CRICKET] = AMB, [SFX_LAP] = AMB, [SFX_WIND_FAR] = AMB,
    [SFX_MOOD] = AMB, [SFX_BACK] = UI, [SFX_NO] = UI, [SFX_STEP_STONE] = STP, [SFX_STEP_WOOD] = STP,
    [SFX_STEP_GRAVEL] = STP, [SFX_STEP_LEAF] = STP, [SFX_VANISH] = CRE, [SFX_DUSK] = CUE, [SFX_DAWN] = CUE,
    [SFX_DOOR_SHUT] = ACT, [SFX_POUR] = ACT, [SFX_SCOOP] = ACT, [SFX_RAIN] = AMB, [SFX_THUNDER] = ACT, [SFX_ROOF] = AMB,
    [SFX_STEP_DIRT] = STP, [SFX_STEP_SAND] = STP, [SFX_STEP_SNOW] = STP, [SFX_STEP_ICE] = STP, [SFX_DIG_GRASS] = HIT,
    [SFX_DIG_SAND] = HIT, [SFX_DIG_GRAVEL] = HIT, [SFX_DIG_SNOW] = HIT, [SFX_DIG_ICE] = HIT, [SFX_BREAK_GRASS] = ACT,
    [SFX_BREAK_SAND] = ACT, [SFX_BREAK_GRAVEL] = ACT, [SFX_BREAK_SNOW] = ACT, [SFX_BREAK_LEAF] = ACT, [SFX_BREAK_ICE] = ACT,
    [SFX_SWIM] = STP, [SFX_STREAM] = AMB,
    [SFX_YIP] = CRE, [SFX_WINGS] = CRE, [SFX_SCOLD] = CRE,
    [SFX_PLIP] = CRE, [SFX_PLUNK] = ACT, [SFX_REEL] = STP, [SFX_CAST] = ACT, [SFX_SNAP] = ACT, [SFX_FROG] = AMB,
    [SFX_HERON] = CRE, [SFX_BAT] = AMB, [SFX_DRIP] = AMB, [SFX_CAVECRIK] = AMB, [SFX_HOLLOW] = AMB, [SFX_RUMBLE] = AMB,
};

static void wav(const char *path, const int16_t *s, int n)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    uint32_t data = (uint32_t)n * 2, riff = 36 + data, sr = AUDIO_HZ, br = AUDIO_HZ * 2, fmt = 16;
    uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f);
    fwrite(&br, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(s, 2, (size_t)n, f);
    fclose(f);
}

/* ---------- measures ---------- */
typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2; } biquad;
static double bq(biquad *f, double x)
{
    double y = f->b0 * x + f->b1 * f->x1 + f->b2 * f->x2 - f->a1 * f->y1 - f->a2 * f->y2;
    f->x2 = f->x1; f->x1 = x; f->y2 = f->y1; f->y1 = y;
    return y;
}
static biquad mk(double b0, double b1, double b2, double a0, double a1, double a2) { return (biquad){b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0, 0, 0, 0, 0}; }
static void kweight(biquad *s1, biquad *s2)        /* BS.1770's two stages, designed at this rate */
{
    double fs = AUDIO_HZ, A = pow(10, 3.99984 / 40), w = 2 * M_PI * 1681.974 / fs, c = cos(w), al = sin(w) / (2 * 0.7071752), sq = 2 * sqrt(A) * al;
    *s1 = mk(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
             (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    w = 2 * M_PI * 38.13547 / fs; c = cos(w); al = sin(w) / (2 * 0.5003270);
    *s2 = mk((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}

/* K-weighted loudness in windows of win_ms every 50 ms (400: BS.1770's momentary): the loudest (max); and BS.1770's integrated (gated -70, then -10 relative) */
static double kE[AUDIO_HZ * 80];
static void loudness(const int16_t *s, int n, int win_ms, double *max, double *mean)
{
    biquad s1, s2;
    kweight(&s1, &s2);
    int w = AUDIO_HZ * win_ms / 1000, hop = AUDIO_HZ / 20, cnt = 0, len = n < w ? w : n;
    for (int i = 0; i < len; i++) { double y = bq(&s2, bq(&s1, i < n ? s[i] / 32768.0 : 0)); kE[i] = y * y; }
    static double ms[AUDIO_HZ * 80 / (AUDIO_HZ / 20)];
    int nw = 0;
    double best = -200;
    for (int at = 0; at + w <= len; at += hop) {
        double acc = 0;
        for (int i = at; i < at + w; i++) acc += kE[i];
        ms[nw++] = acc / w;
        double l = -0.691 + 10 * log10(acc / w + 1e-20);
        if (l > best) best = l;
    }
    double gate = pow(10, (-70 + 0.691) / 10), sum = 0;
    for (int pass = 0; pass < 2; pass++) {
        sum = 0; cnt = 0;
        for (int k = 0; k < nw; k++) if (ms[k] > gate) { sum += ms[k]; cnt++; }
        if (!cnt) break;
        gate = sum / cnt * 0.1;                     /* the relative gate: 10 LU under */
    }
    *max = best; *mean = cnt ? -0.691 + 10 * log10(sum / cnt) : -200;
}

static double low_share(const int16_t *s, int n)   /* the energy under 300 Hz (2nd-order Butterworth) */
{
    double w = tan(M_PI * 300.0 / AUDIO_HZ), k = 1 + sqrt(2) * w + w * w;
    biquad lp = mk(w * w, 2 * w * w, w * w, k, 2 * (w * w - 1), 1 - sqrt(2) * w + w * w);
    double lo = 0, all = 0;
    for (int i = 0; i < n; i++) { double y = bq(&lp, s[i]); lo += y * y; all += (double)s[i] * s[i]; }
    return all > 0 ? lo / all : 0;
}

/* ---------- the spy: every voice as it starts ---------- */
static int spy_n, spy_bad, spy_pitched, key_tonic, key_mode;
static float spy_f0[64];
static const uint8_t *key_scale;
static double cents_off(float f)                   /* how far f is from the nearest note of the key, in cents */
{
    double m = 69 + 12 * log2(f / 440.0) - key_tonic, best = 1e9;
    for (int o = -8; o <= 8; o++)
        for (int k = 0; k < 5; k++) { double d = fabs(m - (key_scale[k] + 12 * o)) * 100; if (d < best) best = d; }
    return best;
}
static void spy(int wave, float f0, float f1, int pitched)
{
    if (spy_n < 64) spy_f0[spy_n] = f0;
    spy_n++;
    if (!pitched || wave >= 3) return;             /* noise has no note (pulse, triangle and sine have) */
    spy_pitched++;
    if (cents_off(f0) > 5) spy_bad++;
    if (fabsf(f1 / f0 - 1.0f) > 0.06f && cents_off(f1) > 5) spy_bad++;   /* a slide lands on a note; a droop is an inflection */
}

static int16_t buf[AUDIO_HZ * 80], buf2[AUDIO_HZ * 8], buf3[AUDIO_HZ * 8];

static void set_key(bool night, int season)
{
    audio_init(); music_tick(night, season);          /* twice: a change of light queues a cue on the first */
    audio_init(); music_tick(night, season);
    audio_key(&key_tonic, &key_mode);
    key_scale = music_scale(season, night);
}

static int render_sfx(int id, int max)
{
    audio_init(); audio_space(0);
    spy_n = 0;
    sfx(id);
    game_audio(buf, max);
    int n = max;
    while (n > 0 && buf[n - 1] == 0) n--;
    return n;
}

/* A sound in a state: the ground's G_* bits or the water's depth, speed and whether the ear is under, then the sound. */
static int render_in(int id, int g, int depth, float speed, bool under, int max)
{
    audio_init(); audio_space(0);
    spy_n = 0;
    if (depth >= 0) sfx_water(depth, speed, under);
    sfx_ground(g); sfx(id);
    game_audio(buf, max);
    int n = max;
    while (n > 0 && buf[n - 1] == 0) n--;
    return n;
}

/* How long it rings: from its loudest 5 ms to the first 5 ms 30 dB under it. */
static double ring_ms(const int16_t *s, int n)
{
    int w = AUDIO_HZ / 200, m = n / w, pk = 0; double top = 0, e[2048];
    if (m > 2048) m = 2048;
    for (int k = 0; k < m; k++) { e[k] = 0; for (int i = 0; i < w; i++) e[k] += (double)s[k * w + i] * s[k * w + i]; if (e[k] > top) { top = e[k]; pk = k; } }
    int k = pk;
    while (k < m && e[k] > top * 1e-3) k++;
    return (k - pk) * 5.0;
}

/* Where its energy is: the time (ms) by which half of it has sounded. */
static double half_ms(const int16_t *s, int n)
{
    double t = 0, h = 0;
    for (int i = 0; i < n; i++) t += (double)s[i] * s[i];
    for (int i = 0; i < n; i++) { h += (double)s[i] * s[i]; if (h >= t / 2) return i * 1000.0 / AUDIO_HZ; }
    return 0;
}

/* Spectral flatness over 300-8000 Hz (the geometric over the arithmetic mean of the power spectrum, frames of 1024):
   near 0 a tone, higher a noise. A stick-slip squeak is nearly a tone; a crunch, a rush, a hiss is noise. */
static void fft(double *re, double *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int b = n >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double a = -2 * M_PI / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; k++) {
                double c = cos(a * k), sn = sin(a * k), xr = re[i + k + len / 2], xi = im[i + k + len / 2];
                double tr = xr * c - xi * sn, ti = xr * sn + xi * c;
                re[i + k + len / 2] = re[i + k] - tr; im[i + k + len / 2] = im[i + k] - ti;
                re[i + k] += tr; im[i + k] += ti;
            }
    }
}
static double tone_db_lo = 1000, tone_db_hi = 3000;
static double spectrum(const int16_t *s, int n, double *P);
/* How tonal it is in 1-3 kHz: its strongest bin over the band's mean, in dB (a noise about 10, a tone 20 and more). */
static double tonality(const int16_t *s, int n)
{
    static double P[512];
    spectrum(s, n, P);
    int k0 = (int)(tone_db_lo * 1024 / AUDIO_HZ), k1 = (int)(tone_db_hi * 1024 / AUDIO_HZ);
    double mx = 0, ar = 0;
    for (int k = k0; k < k1; k++) { ar += P[k]; if (P[k] > mx) mx = P[k]; }
    return 10 * log10(mx / (ar / (k1 - k0)) + 1e-9);
}
static double spectrum(const int16_t *s, int n, double *P)
{
    enum { N = 1024 };
    static double re[N], im[N];
    memset(P, 0, sizeof(double) * N / 2);
    for (int at = 0; at + N <= n; at += N / 2) {
        for (int i = 0; i < N; i++) { re[i] = s[at + i] * (0.5 - 0.5 * cos(2 * M_PI * i / N)); im[i] = 0; }
        fft(re, im, N);
        for (int k = 0; k < N / 2; k++) P[k] += re[k] * re[k] + im[k] * im[k];
    }
    return 0;
}
static double flatness(const int16_t *s, int n)
{
    enum { N = 1024 };
    static double P[N / 2], re[N], im[N];
    memset(P, 0, sizeof P);
    for (int at = 0; at + N <= n; at += N / 2) {
        for (int i = 0; i < N; i++) { re[i] = s[at + i] * (0.5 - 0.5 * cos(2 * M_PI * i / N)); im[i] = 0; }
        fft(re, im, N);
        for (int k = 0; k < N / 2; k++) P[k] += re[k] * re[k] + im[k] * im[k];
    }
    int k0 = 300 * N / AUDIO_HZ, k1 = 8000 * N / AUDIO_HZ;
    double lg = 0, ar = 0;
    for (int k = k0; k < k1; k++) { lg += log(P[k] + 1e-3); ar += P[k]; }
    return exp(lg / (k1 - k0)) / (ar / (k1 - k0) + 1e-9);
}

static double energy(const int16_t *s, int n) { double e = 0; for (int i = 0; i < n; i++) e += (double)s[i] * s[i]; return e / 1e9; }

/* A measure of a sound in a state, the mean of eight casts with fixed dice. */
enum { Q_BR, Q_RING, Q_HALF, Q_FLAT, Q_EN, Q_TONE };
static double bright_hz(const int16_t *s, int n);
static double measure(int q, int id, int g, int depth, float speed, bool under)
{
    double t = 0;
    for (int r = 0; r < 8; r++) {
        audio_dice(0x9E3779B9u + 7919u * (uint32_t)r);   /* common random numbers: each state gets the same throws, so the difference is the cause's */
        int n = render_in(id, g, depth, speed, under, AUDIO_HZ * 4);
        t += q == Q_BR ? bright_hz(buf, n) : q == Q_RING ? ring_ms(buf, n) : q == Q_HALF ? half_ms(buf, n) : q == Q_FLAT ? flatness(buf, n) : q == Q_TONE ? tonality(buf, n) : energy(buf, n);
    }
    return t / 8;
}
#define M(q, id, g)            measure(q, id, g, -1, 0, false)
#define W(q, id, d, s, u)      measure(q, id, 0, d, s, u)

/* Brightness: the RMS frequency (Hz) from the slope's energy over the signal's, sqrt(E[x'^2] / E[x^2]) * rate / 2pi. */
static double bright_hz(const int16_t *s, int n)
{
    double e = 0, d = 0;
    for (int i = 1; i < n; i++) { double v = s[i], w = s[i] - s[i - 1]; e += v * v; d += w * w; }
    return e > 0 ? sqrt(d / e) * AUDIO_HZ / (2 * 3.14159265) : 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    if (dir) mkdir(dir, 0755);
    runner_init();
    char path[512];
    S.sound = 1; S.music = 1;
    audio_spy = spy;
    in_world = true; scr = SC_PLAY;                 /* in play: the key follows the light, no title theme */

    /* ---------- every sound: its category's loudness, no DC, little under 300 Hz ---------- */
    printf("%-12s %-9s %7s %7s %6s %6s %6s\n", "sound", "category", "LUFS-M", "target", "trim", "low%", "dc%");
    set_key(false, SPRING);
    for (int id = 0; id < NSFX; id++) {
        int n = 0, c = sfx_cat[id];
        double mx = 0, dc = 0, lo = 0, pk_sum = 0, worst = 0; int peak = 1;
        for (int r = 7; r >= 0; r--) {               /* eight casts (the dice pick a variant, a pitch, a gain): their mean is what is heard */
            int n1 = render_sfx(id, AUDIO_HZ * 4);
            double m1, mean;
            loudness(buf, n1, 200, &m1, &mean);   /* the ear sums about 200 ms (Zwicker): a short sound in 400 ms reads too quiet */
            double sum = 0; int pk = 1;
            for (int i = 0; i < n1; i++) { sum += buf[i]; if (abs(buf[i]) > pk) pk = abs(buf[i]); }
            mx += m1 / 8; dc += fabs(sum / (n1 ? n1 : 1)) / pk * 100 / 8; lo += low_share(buf, n1) * 100 / 8; pk_sum += pk / 8.0;
            if (fabs(m1 - cat_target[c]) > fabs(worst - cat_target[c]) || r == 7) worst = m1;
            n = n1;                                  /* the last cast is the one written and judged for brightness */
        }
        peak = (int)pk_sum;
        printf("%-12s %-9s %7.1f %7.1f %+6.1f %6.1f %6.2f\n", sfx_name[id], cat_name[c], mx, cat_target[c], cat_target[c] - mx, lo, dc);
        CHECK(fabs(mx - cat_target[c]) <= cat_tol[c], "%s: %.1f LUFS, its category (%s) %.0f +- %.1f", sfx_name[id], mx, cat_name[c], cat_target[c], cat_tol[c]);
        CHECK(fabs(worst - cat_target[c]) <= cat_tol[c] + 3, "%s: one cast at %.1f LUFS, its category %.0f +- %.1f and 3 dB for the dice", sfx_name[id], worst, cat_target[c], cat_tol[c]);
        CHECK(dc < 1.0, "%s: DC %.2f%% of the peak", sfx_name[id], dc);
        CHECK(peak < 27700, "%s: peak %d alone (mean of the casts); the limiter (29200) is for many sounds at once", sfx_name[id], peak);
        CHECK(lo < 30.0, "%s: %.0f%% of its energy under 300 Hz, where a little speaker has none", sfx_name[id], lo);
        if (c == HIT) {                             /* a dig's blows come five a second for minutes: dull, never a hiss or a tone */
            double br = bright_hz(buf, n);
            printf("%-12s brightness %.0f Hz\n", sfx_name[id], br);
            CHECK(br < 1500, "%s: brightness %.0f Hz; a blow heard for a whole mine is a knock (under 1500)", sfx_name[id], br);
        }
        if (dir) { snprintf(path, sizeof path, "%s/sfx_%02d_%s.wav", dir, id, sfx_name[id]); wav(path, buf, n + AUDIO_HZ / 10); }
    }

    /* ---------- the ground and the water: each sound in each state stays in its band, and each cause moves it its way ---------- */
    {
        static const int conds[] = {G_WET, G_WET | G_SOAK, G_DRY, G_FROZEN, G_FROZEN | G_BITTER, G_DEAD, G_SNOWED};
        static const char *const cname[] = {"wet", "soaked", "dry", "frozen", "bitter", "dead", "snowed"};
        static const int ground[] = {SFX_STEP, SFX_STEP_DIRT, SFX_STEP_SAND, SFX_STEP_STONE, SFX_STEP_WOOD, SFX_STEP_GRAVEL, SFX_STEP_SNOW,
            SFX_STEP_ICE, SFX_STEP_LEAF, SFX_DIG_WOOD, SFX_DIG_GRASS, SFX_DIG_SOFT, SFX_DIG_SAND, SFX_DIG_GRAVEL, SFX_DIG_SNOW, SFX_DIG_ICE,
            SFX_DIG_LEAF, SFX_BREAK_WOOD, SFX_BREAK_GRASS, SFX_BREAK_SOFT, SFX_BREAK_SAND, SFX_BREAK_GRAVEL, SFX_BREAK_SNOW, SFX_BREAK_LEAF,
            SFX_BREAK_ICE};
        int off = 0, n_var = 0;
        for (int i = 0; i < (int)(sizeof ground / sizeof *ground); i++)
            for (int c = 0; c < (int)(sizeof conds / sizeof *conds); c++) {
                int id = ground[i], k = sfx_cat[id], n = 0;
                double mx = 0, lo = 0, mean;
                for (int r = 0; r < 4; r++) {        /* the mean of four casts, on fixed dice: a new sound elsewhere moves nothing here */
                    audio_dice(0x9E3779B9u + 7919u * (uint32_t)r);
                    n = render_in(id, conds[c], -1, 0, false, AUDIO_HZ * 4);
                    double m1; loudness(buf, n, 200, &m1, &mean);
                    mx += m1 / 4; lo += low_share(buf, n) * 25;
                }
                n_var++;
                bool ok = fabs(mx - cat_target[k]) <= cat_tol[k] + 3 &&   /* a state may move it (snow muffles), as the dice may */
                           lo < 30.0 && (k != HIT || bright_hz(buf, n) < 1500);
                if (!ok) { off++; printf("  %s %s: %.1f LUFS (%s %.0f), %.0f%% low, %.0f Hz\n", sfx_name[id], cname[c], mx, cat_name[k], cat_target[k], lo, bright_hz(buf, n)); }
            }
        static const struct { int depth; float speed; bool under; } wst[] = {{1, 0.2f, false}, {1, 1.0f, false}, {6, 0.2f, false}, {6, 1.0f, false}, {3, 0.5f, true}};
        static const int water[] = {SFX_SPLASH, SFX_WADE, SFX_SWIM, SFX_STREAM};
        for (int i = 0; i < 4; i++)
            for (int w = 0; w < 5; w++) {
                int id = water[i], k = sfx_cat[id], n = 0;
                double mx = 0, lo = 0, mean;
                for (int r = 0; r < 4; r++) {
                    n = render_in(id, 0, wst[w].depth, wst[w].speed, wst[w].under, AUDIO_HZ * 4);
                    double m1; loudness(buf, n, 200, &m1, &mean);
                    mx += m1 / 4; lo += low_share(buf, n) * 25;
                }
                n_var++;
                if (fabs(mx - cat_target[k]) > cat_tol[k] + 3 || lo >= 30.0) { off++; printf("  %s depth %d speed %.1f%s: %.1f LUFS (%s %.0f), %.0f%% low\n", sfx_name[id], wst[w].depth, wst[w].speed, wst[w].under ? " under" : "", mx, cat_name[k], cat_target[k], lo); }
            }
        printf("the ground and the water: %d sounds in a state, %d out of their band\n", n_var, off);
        CHECK(off == 0, "%d of %d sounds in a state out of their loudness band or under 300 Hz", off, n_var);

        /* each cause, its direction (Turchet 2016; snow below -10 C squeaks; a deeper bubble rings lower). Each is a pair of
           states: if the sound ignored the state, the pair would be equal and the check would fail. */
        struct { const char *what; double a, b; } dir[] = {
            {"dry sand hisses brighter than packed wet sand", M(Q_BR, SFX_STEP_SAND, G_DRY), M(Q_BR, SFX_STEP_SAND, G_WET)},
            {"dry grass crackles brighter than fresh", M(Q_BR, SFX_STEP, G_DRY), M(Q_BR, SFX_STEP, 0)},
            {"dry leaves brighter than wet", M(Q_BR, SFX_STEP_LEAF, G_DRY), M(Q_BR, SFX_STEP_LEAF, G_WET)},
            {"frozen soil brighter than soft", M(Q_BR, SFX_STEP_DIRT, G_FROZEN), M(Q_BR, SFX_STEP_DIRT, 0)},
            {"mud: soaked soil lasts longer than wet", M(Q_HALF, SFX_STEP_DIRT, G_WET | G_SOAK), M(Q_HALF, SFX_STEP_DIRT, G_WET)},
            {"dry wood rings longer than plain", M(Q_RING, SFX_DIG_WOOD, G_DRY), M(Q_RING, SFX_DIG_WOOD, 0)},
            {"plain wood rings longer than wet", M(Q_RING, SFX_DIG_WOOD, 0), M(Q_RING, SFX_DIG_WOOD, G_WET)},
            {"wet wood rings longer than dead", M(Q_RING, SFX_DIG_WOOD, G_WET), M(Q_RING, SFX_DIG_WOOD, G_DEAD)},
            {"bitter snow squeaks (a tone in 1-3 kHz, dB) over cold snow", M(Q_TONE, SFX_STEP_SNOW, G_FROZEN | G_BITTER), M(Q_TONE, SFX_STEP_SNOW, G_FROZEN)},
            {"cold snow crunches brighter than thawing slush", M(Q_BR, SFX_STEP_SNOW, G_FROZEN), M(Q_BR, SFX_STEP_SNOW, 0)},
            {"shallow splash brighter than deep (bigger bubbles)", W(Q_BR, SFX_SPLASH, 1, 0.6f, false), W(Q_BR, SFX_SPLASH, 6, 0.6f, false)},
            {"fast splash louder than slow (energy)", W(Q_EN, SFX_SPLASH, 3, 1.0f, false), W(Q_EN, SFX_SPLASH, 3, 0.2f, false)},
            {"a thin stream brighter than a deep river", W(Q_BR, SFX_STREAM, 1, 0.6f, false), W(Q_BR, SFX_STREAM, 6, 0.6f, false)},
            {"a stroke above water brighter than under", W(Q_BR, SFX_SWIM, 2, 0.6f, false), W(Q_BR, SFX_SWIM, 2, 0.6f, true)},
        };
        for (int i = 0; i < (int)(sizeof dir / sizeof *dir); i++) {
            printf("  %-52s %9.3f > %9.3f\n", dir[i].what, dir[i].a, dir[i].b);
            CHECK(dir[i].a > dir[i].b * 1.05, "%s: %.1f, not over %.1f", dir[i].what, dir[i].a, dir[i].b);
        }
        int n = render_sfx(SFX_LAP, AUDIO_HZ * 4);
        double lh = half_ms(buf, n);
        printf("  a wave's swell: half its energy by %.0f ms\n", lh);
        CHECK(lh > 600 && lh < 1600, "a lap swells and falls (half by %.0f ms, 600-1600)", lh);
        double gt = M(Q_TONE, SFX_GUSH, 0);
        audio_init(); audio_test_tone(0, 0.5f, 2000.0f, 600, 8000); game_audio(buf, AUDIO_HZ);
        double st = tonality(buf, AUDIO_HZ);
        printf("  a gush's strongest 1-3 kHz bin %.1f dB over the band (a 2 kHz tone's: %.1f)\n", gt, st);
        CHECK(gt < 8 && st > gt + 10, "a gush is a rush, not a tone (%.1f dB; a tone %.1f)", gt, st);
    }

    /* ---------- the pitched sounds are in the key, in every key ---------- */
    {
        static const struct { bool night; int season; } keys[5] = {{false, SPRING}, {false, SUMMER}, {false, AUTUMN}, {false, WINTER}, {true, SUMMER}};
        int bad = 0, voices = 0;
        for (int k = 0; k < 5; k++) {
            set_key(keys[k].night, keys[k].season);
            for (int id = 0; id < NSFX; id++) {
                spy_bad = spy_pitched = 0;
                audio_init(); spy_n = 0;
                if (id == SFX_PICKUP || id == SFX_BELL) for (int d = -5; d <= 10; d += 3) sfx_degree(id, d);
                else sfx(id);
                game_audio(buf, AUDIO_HZ * 3);       /* sounds made of notes start them as they go */
                CHECK(spy_bad == 0, "%s: %d voices off the key (tonic %d, mode %d)", sfx_name[id], spy_bad, key_tonic, key_mode);
                bad += spy_bad; voices += spy_pitched;
            }
        }
        printf("in the key: %d pitched voices over five keys, %d off\n", voices, bad);
    }

    /* ---------- clean edges: a pulse's aliases, the pulses' DC ---------- */
    {
        audio_init();
        audio_test_tone(0, 0.25f, 3520.0f, 600, 8000);
        game_audio(buf, AUDIO_HZ / 2);
        int off = AUDIO_HZ / 10, N = AUDIO_HZ / 4;
        double tot = 0, harm = 0;
        for (int k = 1; k < N / 2; k++) {          /* a plain Hann-windowed DFT: slow, exact */
            double r = 0, q = 0;
            for (int i = 0; i < N; i++) {
                double x = buf[off + i] * (0.5 - 0.5 * cos(2 * M_PI * i / N)), a = 2 * M_PI * (double)k * i / N;
                r += x * cos(a); q -= x * sin(a);
            }
            double p = r * r + q * q, h = (double)k * AUDIO_HZ / N / 3520.0;
            tot += p;
            if (fabs(h - floor(h + 0.5)) * 3520.0 < 3.0 * AUDIO_HZ / N) harm += p;
        }
        double alias = 10 * log10((tot - harm) / harm);
        printf("a 3.5 kHz pulse: aliases %.1f dB under its harmonics\n", alias);
        CHECK(alias < -30, "a 3.5 kHz pulse's aliases at %.1f dB (under -30)", alias);
        audio_init();
        audio_test_tone(0, 0.125f, 200.0f, 1000, 8000);
        game_audio(buf, AUDIO_HZ);
        double sum = 0;
        for (int i = AUDIO_HZ / 10; i < AUDIO_HZ / 2; i++) sum += buf[i];
        double mean = sum / (AUDIO_HZ * 0.4);
        CHECK(fabs(mean) < 40, "a 12.5%% pulse is zero-mean (mean %.1f)", mean);
    }

    /* ---------- the board's 11 bits: a quiet tone through truncation and through the shaped quantizer ---------- */
    {
        int N = AUDIO_HZ / 2;
        static double e_t[AUDIO_HZ / 2], e_q[AUDIO_HZ / 2];
        pwm_q11_t q = {0, 12345u};
        for (int i = 0; i < N; i++) {                /* 1 kHz at -50 dBFS, a fading tail's level */
            double x = 104.0 * sin(2 * M_PI * 1000.0 * i / AUDIO_HZ);
            int16_t s = (int16_t)lrint(x);
            e_t[i] = (double)(((s >> 5)) * 32) - x;
            e_q[i] = (double)(((int)pwm_q11(&q, s) - 1024) * 32) - x;
        }
        double ht = 0, hq = 0, nt_ = 0, nq = 0;     /* the error at the 2nd-6th harmonics, and in 300-4000 Hz overall */
        for (int k = 150; k <= 2000; k++) {          /* bins of 2 Hz: 300-4000 Hz */
            double rt = 0, it = 0, rq = 0, iq = 0;
            for (int i = 0; i < N; i++) {
                double a = 2 * M_PI * k * i / N, c = cos(a), sn = sin(a);
                rt += e_t[i] * c; it += e_t[i] * sn; rq += e_q[i] * c; iq += e_q[i] * sn;
            }
            double pt = rt * rt + it * it, pq = rq * rq + iq * iq;
            nt_ += pt; nq += pq;
            if (k % 500 == 0 && k >= 1000) { ht += pt; hq += pq; }
        }
        pwm_q11_t z = {0, 1u};
        int hiss = 0;
        for (int i = 0; i < 1000; i++) hiss += pwm_q11(&z, 0) != 1024;
        double harm = 10 * log10(ht / (hq + 1e-9)), hiss_db = 10 * log10(nq / nt_);
        printf("11 bits: a -50 dBFS tone's harmonics %.1f dB under truncation's, its error in 300-4000 Hz %+.1f dB (hiss for distortion); silence %s\n",
               harm, hiss_db, hiss ? "hisses" : "exact");
        CHECK(harm >= 15, "the shaped quantizer: harmonics %.1f dB under truncation's (at least 15; what is left is the hiss in those bins)", harm);
        CHECK(hiss_db <= 3, "the shaped quantizer: in-band error %+.1f dB over truncation's (at most +3)", hiss_db);
        CHECK(hiss == 0, "exact silence through the quantizer stays exact (%d of 1000 off)", hiss);
    }

    /* ---------- the composer: 300 pieces ---------- */
    {
        int8_t idx[64]; uint8_t dur[64], first[64];
        int notes = 0, steps = 0, leaps = 0, leaps_back = 0, intervals = 0, sum_semi = 0, bad_len = 0, tonic_end = 0, pieces = 0;
        double min_s = 1e9, max_s = 0;
        for (int p = 0; p < 300; p++) {
            bool night = p % 3 == 1, tense = night && p % 2 == 1;
            set_key(night, p % 4);
            int len = music_test_piece(night, tense, 7919u * (uint32_t)p + 1u), tonic;
            int n = music_notes(idx, dur, first, 64, &tonic);
            CHECK(n >= 2 && n < 48, "piece %d: %d notes (the composer holds 48)", p, n);
            if (n < 2) continue;
            int semi[64];
            for (int i = 0; i < n; i++) { int o = idx[i] >= 0 ? idx[i] / 5 : -((4 - idx[i]) / 5); semi[i] = key_scale[idx[i] - o * 5] + 12 * o; }
            for (int i = 1; i < n; i++) {
                if (first[i]) continue;                /* within phrases */
                int d = idx[i] - idx[i - 1];
                intervals++; sum_semi += abs(semi[i] - semi[i - 1]);
                if (abs(d) <= 1) steps++;
                if (abs(d) >= 3) {
                    leaps++;
                    if (i + 1 >= n || first[i + 1] || (idx[i + 1] - idx[i]) * d < 0) leaps_back++;   /* turned, or the phrase ends */
                }
            }
            notes += n; pieces++;
            tonic_end += ((idx[n - 1] % 5) + 5) % 5 == 0;
            double sec = (double)len / AUDIO_HZ;
            if (sec < min_s) min_s = sec;
            if (sec > max_s) max_s = sec;
            bad_len += sec < 15 || sec > 60;
        }
        double mean = (double)sum_semi / intervals, sh = 100.0 * steps / intervals;
        printf("the composer: %d pieces, %d notes; mean interval %.2f semitones, %.0f%% repeats or steps, %d leaps of %d (%d turned back), %.0f-%.0f s\n",
               pieces, notes, mean, sh, leaps, intervals, leaps_back, min_s, max_s);
        CHECK(mean <= 3.5, "melody: mean interval %.2f semitones (at most 3.5)", mean);
        CHECK(sh >= 55, "melody: %.0f%% repeats or steps (at least 55%%)", sh);
        CHECK(leaps_back == leaps, "melody: every leap turns back (%d of %d)", leaps_back, leaps);
        CHECK(tonic_end == pieces, "every piece ends on the tonic (%d of %d)", tonic_end, pieces);
        CHECK(bad_len == 0, "pieces of 15-60 s (%.0f-%.0f s; %d outside)", min_s, max_s, bad_len);
    }

    /* ---------- the music: in the key as it plays, its loudness, ducked under a jingle ---------- */
    {
        double lsum = 0; int lcnt = 0;
        for (int p = 0; p < 12; p++) {
            bool night = p % 3 == 2;
            set_key(night, p % 4);
            spy_bad = spy_pitched = 0;
            int len = music_test_piece(night, night && p % 2, 31u * (uint32_t)p + 5u);
            if (len > AUDIO_HZ * 75) len = AUDIO_HZ * 75;
            game_audio(buf, len);
            CHECK(spy_bad == 0 && spy_pitched > 10, "piece %d: %d of %d notes off the key", p, spy_bad, spy_pitched);
            double mx, mean;
            loudness(buf, len, 400, &mx, &mean);
            lsum += mean; lcnt++;
            if (dir && p < 6) { snprintf(path, sizeof path, "%s/piece_%d_%s.wav", dir, p, night ? "night" : "day"); wav(path, buf, len); }
        }
        double ml = lsum / lcnt;
        printf("the music: %.1f LUFS integrated (mean of 12 pieces)\n", ml);
        CHECK(fabs(ml + 24) <= 3, "the music at %.1f LUFS integrated (-24 +- 3)", ml);
        /* the duck: the same piece with and without a goal over it; the music under it = both - the goal alone */
        int N = AUDIO_HZ * 6, at = AUDIO_HZ * 3;
        set_key(false, SPRING); music_test_piece(false, false, 99u); game_audio(buf2, N);
        set_key(false, SPRING); music_test_piece(false, false, 99u); game_audio(buf3, at); sfx(SFX_GOAL); game_audio(buf3 + at, N - at);
        set_key(false, SPRING); game_audio(buf, at); sfx(SFX_GOAL); game_audio(buf + at, N - at);
        double e0 = 0, e1 = 0;
        for (int i = at + AUDIO_HZ / 5; i < at + AUDIO_HZ * 7 / 10; i++) { double m = buf3[i] - buf[i]; e0 += (double)buf2[i] * buf2[i]; e1 += m * m; }
        double duck = 10 * log10(e1 / (e0 + 1e-9));
        printf("the duck: the music %.1f dB under a goal\n", duck);
        CHECK(duck <= -6 && duck >= -12, "the music ducks under a jingle (%.1f dB; -6 to -12)", duck);
    }

    /* ---------- the world: distance, the cave's echo, the limiter, steps ---------- */
    {
        set_key(false, SPRING);
        static const float d[4] = {1, 8, 15, 17};
        double r[4];
        for (int k = 0; k < 4; k++) {
            audio_init(); audio_space(0);
            sfx_at(SFX_HOOT, P.x + d[k], P.y + 1.0f, P.z);
            game_audio(buf, AUDIO_HZ);
            double e = 0;
            for (int i = 0; i < AUDIO_HZ; i++) e += (double)buf[i] * buf[i];
            r[k] = e;
        }
        printf("distance: a hoot at 8 blocks %.1f dB, at 15 %.1f dB; at 17 %s\n",
               10 * log10(r[1] / r[0]), 10 * log10(r[2] / r[0]), r[3] == 0 ? "silent" : "heard");
        CHECK(r[0] > r[1] && r[1] > r[2] && r[2] > 0 && r[3] == 0, "quieter with distance, silent from 16 blocks");

        double tails[2]; int last = 0;
        for (int sp = 0; sp < 3; sp += 2) {
            audio_init(); audio_space(sp);
            sfx(SFX_DIG_STONE);
            game_audio(buf, AUDIO_HZ * 5);
            double t = 0;
            for (int i = AUDIO_HZ / 4; i < AUDIO_HZ; i++) t += fabs((double)buf[i]);
            tails[sp / 2] = t;
            if (sp == 2) for (int i = 0; i < AUDIO_HZ * 5; i++) if (buf[i]) last = i;
        }
        printf("the cave: after a dig %.1fx the open air's tail; true silence from %.2f s\n", tails[1] / (tails[0] + 1), (double)last / AUDIO_HZ);
        CHECK(tails[1] > 2 * tails[0] && last < AUDIO_HZ * 4, "a cave rings longer than the open (%.1fx), then true silence by 4 s (%.2f s)",
              tails[1] / (tails[0] + 1), (double)last / AUDIO_HZ);
        audio_space(0);

        audio_init();
        static const int big[10] = {SFX_GOAL, SFX_LIGHT, SFX_WONDER, SFX_ALBUM, SFX_TRAVEL, SFX_DEATH, SFX_HURT, SFX_BREAK_STONE, SFX_SPLASH, SFX_GROWL};
        for (int k = 0; k < 10; k++) sfx(big[k]);
        game_audio(buf, AUDIO_HZ * 2);
        int peak = 0, rails = 0;
        for (int i = 0; i < AUDIO_HZ * 2; i++) { if (abs(buf[i]) > peak) peak = abs(buf[i]); rails += abs(buf[i]) >= 32700; }
        printf("ten big sounds at once: peak %d, %d at the rails\n", peak, rails);
        CHECK(peak <= 29300 && rails == 0, "ten big sounds at once: peak %d (the limiter at 29200), %d at the rails", peak, rails);

        float prev = 0; int same = 0;
        for (int k = 0; k < 40; k++) {
            audio_init(); spy_n = 0;
            sfx_step(k < 20 ? STONE : GRASS);
            if (spy_n && spy_f0[0] == prev) same++;
            prev = spy_n ? spy_f0[0] : 0;
        }
        CHECK(same == 0, "steps never the same twice running (%d repeats)", same);
    }

    /* ---------- the animals' and the cave's sounds (SOUNDS.md: heron, bat, cave) ----------
       Each is measured against the real animal: a heron's croak 0.3-0.5 s, rough, its energy 0.8-3.5 kHz (centroid); a bat's
       ticks high (centroid over 3 kHz, a third of the energy over 5 kHz) and fainter than the creatures; a drip short with a
       tail the cave's echo lengthens; the cave sounds in the ambience's band. And the rules that decide when they play. */
    {
        struct { int id; const char *nm; } an[5] = {{SFX_HERON, "heron"}, {SFX_BAT, "bat"}, {SFX_DRIP, "drip"}, {SFX_CAVECRIK, "cave cricket"}, {SFX_HOLLOW, "hollow"}};
        double cen[5], hi5[5], len[5];
        for (int a = 0; a < 5; a++) {
            double cs = 0, hs = 0, ls = 0, pk = 0;
            for (int r = 0; r < 4; r++) {
                audio_init(); audio_space(0); audio_dice(0xA11CE5u + 7919u * (uint32_t)r);
                sfx(an[a].id);
                game_audio(buf, AUDIO_HZ * 4);
                int n = AUDIO_HZ * 4, f0 = 0, f1;
                double peak = 0;
                for (int i = 0; i < n; i++) if (abs(buf[i]) > peak) peak = abs(buf[i]);
                while (f0 < n && abs(buf[f0]) < peak * 0.05) f0++;
                for (f1 = n - 1; f1 > f0 && abs(buf[f1]) < peak * 0.05; f1--) ;
                static double P[512];
                spectrum(buf, n, P);
                double tot = 0, wsum = 0, hi = 0;
                for (int k = 1; k < 512; k++) { double fr = (double)k * AUDIO_HZ / 1024; tot += P[k]; wsum += P[k] * fr; if (fr > 5000) hi += P[k]; }
                cs += wsum / tot / 4; hs += hi / tot / 4; ls += (double)(f1 - f0) / AUDIO_HZ / 4; pk += peak / 4;
                if (dir && r == 0) { snprintf(path, sizeof path, "%s/life_%s.wav", dir, an[a].id == SFX_CAVECRIK ? "cave_cricket" : an[a].nm); wav(path, buf, f1 + AUDIO_HZ / 5); }
            }
            cen[a] = cs; hi5[a] = hs * 100; len[a] = ls;
            printf("%-13s length %.2f s, centroid %5.0f Hz, %2.0f%% over 5 kHz\n", an[a].nm, len[a], cen[a], hi5[a]);
        }
        CHECK(len[0] >= 0.3 && len[0] <= 0.55, "a heron's croak lasts 0.3-0.5 s (%.2f)", len[0]);
        CHECK(cen[0] >= 800 && cen[0] <= 3500, "a heron's croak: harsh, its energy between 0.8 and 3.5 kHz (centroid %.0f Hz)", cen[0]);
        CHECK(cen[1] >= 3000 && hi5[1] >= 25, "a bat's ticks are high: centroid over 3 kHz, a quarter of the energy over 5 kHz (%.0f Hz, %.0f%%)", cen[1], hi5[1]);
        CHECK(len[2] <= 0.15, "a drip is short (%.2f s)", len[2]);
        CHECK(cen[3] >= 2500 && cen[3] <= 6500, "a cricket's chirps at 2-6 kHz (%.0f Hz)", cen[3]);
        /* a drip in the cave rings on: the echo's tail twice the open air's */
        double tail[2] = {0, 0};
        for (int sp = 0; sp < 2; sp++) {
            audio_init(); audio_space(sp * 2); audio_dice(0xD21Bu);
            S.sound = 1; sfx_soft(SFX_DRIP, 1.0f);
            game_audio(buf, AUDIO_HZ * 3);
            for (int i = AUDIO_HZ / 4; i < AUDIO_HZ * 3; i++) tail[sp] += fabs((double)buf[i]);
        }
        audio_space(0);
        printf("a drip's tail: cave %.1fx the open air's\n", tail[1] / (tail[0] + 1));
        CHECK(tail[1] > 2 * tail[0], "a drip in a cave has a tail (%.1fx the open air's)", tail[1] / (tail[0] + 1));
        /* near a roost: louder than elsewhere (more ticks, more wings) */
        double lr[2];
        for (int roost = 0; roost < 2; roost++) {
            double mx = 0, mean;
            for (int r = 0; r < 4; r++) {
                audio_init(); audio_space(0); audio_dice(0xBA70u + 7919u * (uint32_t)r);
                mood.night = true; sfx_bat(P.x, P.y + 1.0f, P.z, roost);
                game_audio(buf, AUDIO_HZ * 2);
                double m1; loudness(buf, AUDIO_HZ * 2, 200, &m1, &mean); mx += m1 / 4;
            }
            lr[roost] = mx;
        }
        printf("a bat's sound: %.1f LUFS away from a roost, %.1f near it\n", lr[0], lr[1]);
        CHECK(lr[1] >= lr[0] + 1.5 && lr[1] <= cat_target[CRE] + cat_tol[CRE], "a bat's sound is louder near a roost (%.1f, %.1f LUFS), yet under the creatures' band", lr[0], lr[1]);

        /* when they play */
        ambience_reset(); audio_init();
        mood.night = false;
        int b0 = ambience_played(AMB_BAT);
        for (int i = 0; i < 200; i++) sfx_bat(P.x, P.y + 1.0f, P.z, i & 1);
        CHECK(ambience_played(AMB_BAT) == b0, "no bat sound by day (%d)", ambience_played(AMB_BAT) - b0);
        mood.night = true;
        for (int i = 0; i < 200; i++) sfx_bat(P.x, P.y + 1.0f, P.z, i & 1);
        CHECK(ambience_played(AMB_BAT) - b0 == 200, "a bat near at night is heard (%d of 200)", ambience_played(AMB_BAT) - b0);
        int h0 = ambience_played(AMB_HERON);
        sfx_heron(P.x + 30, P.y, P.z, true);
        CHECK(ambience_played(AMB_HERON) == h0, "a heron 30 blocks off is not heard");
        sfx_heron(P.x + 5, P.y, P.z, true);
        CHECK(ambience_played(AMB_HERON) == h0 + 1, "a heron flushed near gives one call (%d)", ambience_played(AMB_HERON) - h0);

        /* the cave: by zone, 60 s each (CZ_OPEN surface, MOUTH, ROOST, DEEP; life 0 / 200) */
        static const char *const zn[4] = {"surface", "mouth", "roost", "deep"};
        int cnt[4][3];
        for (int z = 0; z < 4; z++) {
            ambience_reset(); audio_init(); audio_dice(0xCAFEu + (uint32_t)z);
            for (int f = 0; f < 60 * TARGET_FPS; f++) cave_ambience(z, 200, (uint32_t)f);
            cnt[z][0] = ambience_played(AMB_DRIP); cnt[z][1] = ambience_played(AMB_CAVECRIK); cnt[z][2] = ambience_played(AMB_HOLLOW);
            printf("cave %-7s in 60 s: %2d drips, %2d cricket chirps, %2d hollow tones\n", zn[z], cnt[z][0], cnt[z][1], cnt[z][2]);
        }
        CHECK(cnt[0][0] + cnt[0][1] + cnt[0][2] == 0, "no cave sound at the surface (%d)", cnt[0][0] + cnt[0][1] + cnt[0][2]);
        CHECK(cnt[3][0] >= 6 && cnt[1][0] == 0 && cnt[2][0] == 0, "drips only in the deep (%d deep, %d mouth, %d roost)", cnt[3][0], cnt[1][0], cnt[2][0]);
        CHECK(cnt[1][2] >= 4 && cnt[0][2] + cnt[2][2] + cnt[3][2] == 0, "the hollow air tone only at a mouth (%d there, %d elsewhere)", cnt[1][2], cnt[0][2] + cnt[2][2] + cnt[3][2]);
        CHECK(cnt[2][1] >= 3 && cnt[1][1] >= 3, "crickets chirp at a mouth and in a roost where life is (%d, %d)", cnt[1][1], cnt[2][1]);
        CHECK(cnt[3][1] == 0 && cnt[0][1] == 0, "no chirp in the deep or at the surface (%d, %d)", cnt[3][1], cnt[0][1]);
        ambience_reset(); audio_init();
        int cl = 0;
        for (int f = 0; f < 60 * TARGET_FPS; f++) { cave_ambience(3, 0, (uint32_t)f); }
        cl = ambience_played(AMB_CAVECRIK);
        CHECK(cl == 0, "no cave cricket where the cave has no life (%d)", cl);
        /* fades in as you go under, out as you come up */
        ambience_reset();
        for (int f = 0; f < 10; f++) cave_ambience(3, 200, (uint32_t)f);
        float g1 = cave_level();
        for (int f = 0; f < 4 * TARGET_FPS; f++) cave_ambience(3, 200, (uint32_t)f);
        float g2 = cave_level();
        for (int f = 0; f < 10; f++) cave_ambience(0, 0, (uint32_t)f);
        float g3 = cave_level();
        for (int f = 0; f < 5 * TARGET_FPS; f++) cave_ambience(0, 0, (uint32_t)f);
        float g4 = cave_level();
        printf("cave level: 10 frames under %.2f, 4 s under %.2f, 10 frames up %.2f, 5 s up %.2f\n", g1, g2, g3, g4);
        CHECK(g1 > 0 && g1 < 0.5f && g2 > 0.9f && g3 > 0.5f && g3 < g2 && g4 == 0.0f, "the cave sound fades in under and out above (%.2f %.2f %.2f %.2f)", g1, g2, g3, g4);
        ambience_reset();
    }

    printf("RAM: %zu B of %d (the mix's %zu)\n", runner_ram(), RAM_BUDGET_BYTES, audio_ram());
    CHECK(runner_ram() <= RAM_BUDGET_BYTES, "RAM %zu B over the budget %d", runner_ram(), RAM_BUDGET_BYTES);

    /* a wild one's call in a wet forest and on dry open ground, its smallest young and its biggest: still in band, still
       over 300 Hz (the mean of four casts, its own dice: last, so the others' throws are as they were) */
    {
        static const int calls[3] = {SFX_SQUEAK, SFX_OINK, SFX_YIP};
        for (int c = 0; c < 3; c++) for (int o = 0; o <= 15; o += 15) for (int s = -3; s <= 12; s += 15) {
            double mx = 0, lo = 0, mean;
            for (int r = 0; r < 4; r++) {
                audio_init(); audio_space(0); spy_n = 0;
                audio_dice(0x9E3779B9u + 7919u * (uint32_t)r);
                sfx_voice(calls[c], s, o, P.x, P.y + 1.0f, P.z);
                game_audio(buf, AUDIO_HZ * 4);
                int n = AUDIO_HZ * 4; while (n > 0 && buf[n - 1] == 0) n--;
                double m1; loudness(buf, n, 200, &m1, &mean);
                mx += m1 / 4; lo += low_share(buf, n) * 25;
            }
            printf("%-12s open %2d %+3d   %7.1f %6.1f\n", sfx_name[calls[c]], o, s, mx, lo);
            CHECK(fabs(mx - cat_target[CRE]) <= cat_tol[CRE], "%s open %d %+d: %.1f LUFS, creatures -22 +- 3.5", sfx_name[calls[c]], o, s, mx);
            CHECK(lo < 30.0, "%s open %d %+d: %.0f%% under 300 Hz", sfx_name[calls[c]], o, s, lo);
        }
    }

    /* the frogs' three calls (LIFE.md step 6: a common frog's croak, a toad's trill, a tree frog's crek): each in the
       ambience's band (the mean of four casts) */
    {
        static const int opens[3] = {3, 8, 12};
        static const char *fname[3] = {"croak", "trill", "crek"};
        for (int v = 0; v < 3; v++) {
            double mx = 0, mean;
            for (int r = 0; r < 4; r++) {
                audio_init(); audio_space(0); spy_n = 0;
                audio_dice(0x7F06u + 7919u * (uint32_t)r);
                sfx_voice(SFX_FROG, 0, opens[v], P.x, P.y + 1.0f, P.z);
                game_audio(buf, AUDIO_HZ * 4);
                int n = AUDIO_HZ * 4; while (n > 0 && buf[n - 1] == 0) n--;
                double m1; loudness(buf, n, 200, &m1, &mean);
                mx += m1 / 4;
            }
            printf("frog %-8s %7.1f LUFS\n", fname[v], mx);
            CHECK(fabs(mx - cat_target[AMB]) <= cat_tol[AMB], "frog %s: %.1f LUFS, the ambience %.0f +- %.1f", fname[v], mx, cat_target[AMB], cat_tol[AMB]);
        }
    }

    /* the birds of the place (ALIVE.md step 2): each song in the ambience's band, each in a pitch band of its own
       (Krause: species share the air by band), measured by its strongest band (the mean of four casts, its own dice) */
    {
        static const char *song_name[NSONG] = {"sweep", "whistle", "trill", "coo", "drum", "lark", "croak", "feebee"};
        double zc[NSONG];
        for (int sg = 0; sg < NSONG; sg++) {
            double mx = 0, mean; zc[sg] = 0;
            for (int r = 0; r < 4; r++) {
                audio_init(); audio_space(0); spy_n = 0;
                audio_dice(0x51ED27u + 7919u * (uint32_t)r);
                sfx_song(sg, 0, P.x, P.y + 1.0f, P.z);
                game_audio(buf, AUDIO_HZ * 4);
                int n = AUDIO_HZ * 4; while (n > 0 && buf[n - 1] == 0) n--;
                double m1; loudness(buf, n, 200, &m1, &mean);
                static double P[512];
                spectrum(buf, n, P);
                int pk = 1; for (int k = 1; k < 512; k++) if (P[k] > P[pk]) pk = k;
                mx += m1 / 4; zc[sg] += (double)pk * AUDIO_HZ / 1024 / 4;
            }
            printf("song %-8s %7.1f LUFS, about %5.0f Hz\n", song_name[sg], mx, zc[sg]);
            CHECK(fabs(mx - cat_target[AMB]) <= cat_tol[AMB], "song %s: %.1f LUFS, the ambience %.0f +- %.1f", song_name[sg], mx, cat_target[AMB], cat_tol[AMB]);
        }
        static bool met[NSONG][NSONG];                  /* two birds of one place, over 160 x 160 patches of every land */
        int zones = 0;
        for (int x = -80; x < 80; x++) for (int z = -80; z < 80; z++) {
            int g[3]; for (int i = 0; i < 3; i++) g[i] = chorus_song(x * 64, z * 64, i);
            for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) met[g[i] < g[j] ? g[i] : g[j]][g[i] < g[j] ? g[j] : g[i]] |= g[i] != g[j];
            zones |= 1 << climate_zone(x * 64, z * 64);
        }
        CHECK(zones == 15, "the patches cover every zone (%x)", zones);
        for (int a = 0; a < NSONG; a++) for (int b = a + 1; b < NSONG; b++) {
            double r = zc[a] > zc[b] ? zc[a] / zc[b] : zc[b] / zc[a];
            if (met[a][b]) CHECK(r >= 1.12, "songs %s and %s sing in one place in one band (%.0f, %.0f Hz)", song_name[a], song_name[b], zc[a], zc[b]);
        }
    }

    printf("sound: %d checks, %d failed  (%s)\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}
