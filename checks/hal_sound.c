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
#include "../games/lightkeep/lightkeep.h"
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
    "back", "no", "step_stone", "step_wood", "step_crunch", "step_leaf", "vanish", "dusk", "dawn", "door_shut", "pour", "scoop", "thunder", "roof", "rain",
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
    [SFX_STEP_CRUNCH] = STP, [SFX_STEP_LEAF] = STP, [SFX_VANISH] = CRE, [SFX_DUSK] = CUE, [SFX_DAWN] = CUE,
    [SFX_DOOR_SHUT] = ACT, [SFX_POUR] = ACT, [SFX_SCOOP] = ACT, [SFX_RAIN] = AMB, [SFX_THUNDER] = ACT, [SFX_ROOF] = AMB,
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
        int n = render_sfx(id, AUDIO_HZ * 4);
        double mx, mean;
        loudness(buf, n, 200, &mx, &mean);   /* the ear sums about 200 ms (Zwicker): a short sound in 400 ms reads too quiet */
        double sum = 0; int peak = 1;
        for (int i = 0; i < n; i++) { sum += buf[i]; if (abs(buf[i]) > peak) peak = abs(buf[i]); }
        double dc = fabs(sum / (n ? n : 1)) / peak * 100, lo = low_share(buf, n) * 100;
        int c = sfx_cat[id];
        printf("%-12s %-9s %7.1f %7.1f %+6.1f %6.1f %6.2f\n", sfx_name[id], cat_name[c], mx, cat_target[c], cat_target[c] - mx, lo, dc);
        CHECK(fabs(mx - cat_target[c]) <= cat_tol[c], "%s: %.1f LUFS, its category (%s) %.0f +- %.1f", sfx_name[id], mx, cat_name[c], cat_target[c], cat_tol[c]);
        CHECK(dc < 1.0, "%s: DC %.2f%% of the peak", sfx_name[id], dc);
        CHECK(peak < 27700, "%s: peak %d alone; the limiter (29200) is for many sounds at once", sfx_name[id], peak);
        CHECK(lo < 30.0, "%s: %.0f%% of its energy under 300 Hz, where a little speaker has none", sfx_name[id], lo);
        if (c == HIT) {                             /* a dig's blows come five a second for minutes: dull, never a hiss or a tone */
            double br = bright_hz(buf, n);
            printf("%-12s brightness %.0f Hz\n", sfx_name[id], br);
            CHECK(br < 1500, "%s: brightness %.0f Hz; a blow heard for a whole mine is a knock (under 1500)", sfx_name[id], br);
        }
        if (dir) { snprintf(path, sizeof path, "%s/sfx_%02d_%s.wav", dir, id, sfx_name[id]); wav(path, buf, n + AUDIO_HZ / 10); }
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

    printf("RAM: %zu B of %d (the mix's %zu)\n", runner_ram(), RAM_BUDGET_BYTES, audio_ram());
    CHECK(runner_ram() <= RAM_BUDGET_BYTES, "RAM %zu B over the budget %d", runner_ram(), RAM_BUDGET_BYTES);

    printf("sound: %d checks, %d failed  (%s)\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}
