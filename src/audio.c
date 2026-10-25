/*
 * audio.c - the soundtrack, designed as one thing (milestone 7 in HISTORY.md):
 *   one key:        the music's key of the moment; every pitched sound is written in its scale steps and chord
 *                   tones, so a pickup, a goal or a bell is part of the music, never against it (Mario Galaxy's rule);
 *   one instrument: ten voices of zero-mean pulses (PolyBLEP edges: no aliasing whine), triangles, band noise
 *                   and grit, each with a soft attack and an exponential decay (the way struck things fade);
 *   one mix:        loudness by category, the music ducked under jingles, one echo of the space (open, room,
 *                   cave) shared by music and world, a DC blocker and a peak limiter;
 *   one composer:   short pieces with a form (A A' B A''), a theme heard on the title and in the welcome,
 *                   phrases of rhythm cells, mostly steps, rising then falling, a bass, a tempo by season.
 * No libm (the Pico's freestanding build has none): exp2 and log2 below are polynomials.
 * Nothing runs while all is quiet; ~30 instructions per sample per playing voice.
 */
#include "lightkeep.h"

/* ---------- maths without libm ---------- */
typedef union { float f; int32_t i; } fbits;

static float exp2_fast(float x)                    /* 2^x, within 0.2 cents */
{
    if (x < -100.0f) return 0.0f;
    int i = (int)x;
    if ((float)i > x) i--;
    float f = x - (float)i;
    fbits u = { 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * 0.0013334f)))) };
    u.i += i * (1 << 23);
    return u.f;
}

static float log2_fast(float x)                    /* x > 0 */
{
    fbits u = { x };
    int e = ((u.i >> 23) & 255) - 127;
    u.i = (u.i & 0x007FFFFF) | 0x3F800000;
    float t = (u.f - 1.0f) / (u.f + 1.0f), t2 = t * t;
    return (float)e + 2.8853901f * t * (1.0f + t2 * (0.3333333f + t2 * (0.2f + t2 * 0.1428571f)));
}

static float midi_hz(float m) { return 440.0f * exp2_fast((m - 69.0f) * (1.0f / 12.0f)); }
static float db_gain(float d) { return exp2_fast(d * 0.1660964f); }

static uint32_t arng = 0x9E3779B9u;                /* the sound's own dice (never the game's) */
static uint32_t rnd32(void) { arng ^= arng << 13; arng ^= arng >> 17; arng ^= arng << 5; return arng; }
void audio_dice(uint32_t seed) { arng = seed ? seed : 1u; }
static float rndf(void) { return (float)(rnd32() >> 8) * (1.0f / 16777216.0f); }

/* ---------- the key of the moment ----------
 * By day C, pentatonic in the season's mode (spring major, summer mixolydian, autumn dorian, winter minor);
 * at night A minor (C major's relative: the same five notes, so dusk changes the mood, not the notes).
 * It changes only between pieces; sounds take it as it is when they play. */
enum { K_MAJ, K_MIXO, K_DOR, K_MIN };
static const uint8_t SCALE[4][5] = {{0, 2, 4, 7, 9}, {0, 2, 4, 7, 10}, {0, 2, 3, 7, 9}, {0, 3, 5, 7, 10}};
static uint8_t key_mode = K_MAJ, key_tonic = 60;   /* MIDI: C4 by day, A3 at night */
static uint8_t m_season;                           /* the season shown (a photo of another season: its mode) */

const uint8_t *music_scale(int season, bool night)
{
    if (night) return SCALE[K_MIN];
    return SCALE[season == SPRING ? K_MAJ : season == SUMMER ? K_MIXO : season == AUTUMN ? K_DOR : K_MIN];
}

static void key_for(bool night)
{
    key_mode = night ? K_MIN : (uint8_t)(music_scale(m_season, false) - SCALE[0]) / 5;
    key_tonic = night ? 57 : 60;
}

static int deg_semi(int idx)                       /* semitones above the tonic of scale step idx (any integer) */
{
    int o = idx >= 0 ? idx / 5 : -((4 - idx) / 5);
    return SCALE[key_mode][idx - o * 5] + 12 * o;
}

void audio_key(int *tonic, int *mode) { *tonic = key_tonic; *mode = key_mode; }

#define THIRD (key_mode == K_MIN ? 1 : 2)          /* chord tones as scale steps: the third, the fifth, the octave */
#define FIFTH 3
#define OCT   5

/* ---------- voices ---------- */
enum { W_PULSE, W_TRI, W_SINE, W_BAND, W_GRIT, W_CRIK, W_GRAINS, W_GUST };   /* the first three have a note (tests: wave < 3) */
/* band: smooth noise ring-modulated to a band around f; grit: raw noise at rate f; crik: a sine at f in pulses (nph, ninc)
 * grouped in chirps (r0, r1), dc latching a chirp's gate; grains: random hits, each a damped sine at its own pitch
 * (lo..hi), one every gap samples (+- spread), the gap times grow at each, a hit's level times dec a sample, its pitch
 * times mul (Cook's PhISEM: gravel, debris, bubbles, a throat's pulses); gust: band noise whose pitch and strength
 * wander between random targets (lo to hi) every gap samples (spread: 1 / gap) (Farnell, Designing Sound: wind) */
#define NV   10
#define NMUS 3                                     /* voices 0-2 are the music's: the melody on 0 and 1 by turns, the bass on 2 */
#define END_LOG2 (-8.3f)                           /* a voice decays -50 dB over its length, or over 200 ms if shorter */
static float end_log2 = END_LOG2;                  /* a recipe sets it for its held voices (a hoot, a growl), back after */
#define REL 88                                     /* and its last 4 ms ramp to silence (a short one ends with body, no click) */

typedef struct {
    float ph, inc, mul;                            /* phase 0..1, its step per sample, the slide's ratio per sample */
    float nph, ninc, r0, r1;                       /* band noise: its own phase and the two values it moves between */
    float amp, k, att_inv;                         /* level, its decay per sample, 1 / attack */
    float duty, dc, send;                          /* a pulse's duty and mean (taken off); the echo send */
    float lo, hi, gap, spread, grow, dec, ge, wait; /* grains and gust (above); ge: a grain's level, a gust's centre step */
    int32_t n, delay, att, att_n;                  /* samples left, to wait, of attack left, of attack */
    uint32_t rng;
    uint8_t wave, mus, pri, duck;
} voice_t;

static voice_t V[NV];
void (*audio_spy)(int wave, float f0, float f1, int pitched);   /* tests: every voice as it starts (pitched: 1 a note, 2 the music) */

static inline float blep(float t, float dt)        /* PolyBLEP (Valimaki & Huovilainen 2007): an edge without aliasing */
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float noise_val(uint32_t *r) { *r ^= *r << 13; *r ^= *r >> 17; *r ^= *r << 5; return (float)(int32_t)*r * (1.0f / 2147483648.0f); }

static void render(voice_t *v, float *out, float *send, int n)
{
    int i = 0;
    if (v->delay) { i = v->delay < n ? v->delay : n; v->delay -= i; }
    float ph = v->ph, inc = v->inc, amp = v->amp;
    for (; i < n && v->n; i++) {
        float s;
        if (v->wave == W_PULSE) {
            float u = ph - v->duty;
            if (u < 0.0f) u += 1.0f;
            s = (ph < v->duty ? 1.0f : -1.0f) + blep(ph, inc) - blep(u, inc) - v->dc;
        } else if (v->wave == W_TRI) s = 4.0f * (ph < 0.5f ? 0.5f - ph : ph - 0.5f) - 1.0f;
        else if (v->wave == W_BAND) {
            float c = 4.0f * (ph < 0.5f ? 0.5f - ph : ph - 0.5f) - 1.0f;
            s = (v->r0 + (v->r1 - v->r0) * v->nph) * c * 1.7f;
            v->nph += v->ninc;
            if (v->nph >= 1.0f) { v->nph -= 1.0f; v->r0 = v->r1; v->r1 = noise_val(&v->rng); }
            v->ninc *= v->mul;
        } else if (v->wave == W_CRIK) {                 /* a field cricket: ~4.7 kHz sine, 4-5 pulses a chirp, 3 chirps a second */
            float t = ph < 0.5f ? ph : ph - 1.0f, x = v->nph * (1.0f / 0.62f), e = x < 1.0f ? 4.0f * x * (1.0f - x) : 0.0f;
            s = 8.0f * t * (1.0f - 2.0f * (t < 0.0f ? -t : t)) * e * v->dc;
            v->nph += v->ninc;
            if (v->nph >= 1.0f) { v->nph -= 1.0f; v->dc = v->r0 < 0.42f ? 1.0f : 0.0f; }
            v->r0 += v->r1; if (v->r0 >= 1.0f) v->r0 -= 1.0f;
        } else if (v->wave == W_SINE) {
            float t = ph < 0.5f ? ph : ph - 1.0f;
            s = 8.0f * t * (1.0f - 2.0f * (t < 0.0f ? -t : t));
        } else if (v->wave == W_GRAINS) {
            if ((v->wait -= 1.0f) <= 0.0f) {
                inc = v->lo + (v->hi - v->lo) * (0.5f + 0.5f * noise_val(&v->rng)); ph = 0.0f;
                v->ge = 0.7f + 0.3f * noise_val(&v->rng);
                v->wait += v->gap * (1.0f + v->spread * noise_val(&v->rng));
                v->gap *= v->grow;
            }
            float t = ph < 0.5f ? ph : ph - 1.0f;
            s = 8.0f * t * (1.0f - 2.0f * (t < 0.0f ? -t : t)) * v->ge;
            v->ge *= v->dec;
        } else if (v->wave == W_GUST) {
            if ((v->wait -= 1.0f) <= 0.0f) { v->lo = v->hi; v->hi = noise_val(&v->rng); v->wait = v->gap; }
            float x = 1.0f - v->wait * v->spread, g = v->lo + (v->hi - v->lo) * x * x * (3.0f - 2.0f * x);
            float c = 4.0f * (ph < 0.5f ? 0.5f - ph : ph - 0.5f) - 1.0f;
            s = (v->r0 + (v->r1 - v->r0) * v->nph) * c * 1.7f * (0.75f + 0.25f * g);
            v->nph += v->ninc;
            if (v->nph >= 1.0f) { v->nph -= 1.0f; v->r0 = v->r1; v->r1 = noise_val(&v->rng); }
            v->ge *= v->mul;
            inc = v->ge * (1.0f + 0.3f * g);
        } else s = v->r1;
        ph += inc;
        if (ph >= 1.0f) { ph -= 1.0f; if (v->wave == W_GRIT) v->r1 = noise_val(&v->rng); }
        inc *= v->mul;
        float a = amp;
        if (v->att) { float x = (float)(v->att_n - v->att) * v->att_inv; a *= x * (2.0f - x); v->att--; }
        else amp *= v->k;
        if (v->n < REL) a *= (float)v->n * (1.0f / REL);
        s *= a;
        out[i] += s;
        send[i] += s * v->send;
        v->n--;
    }
    v->ph = ph; v->inc = inc; v->amp = amp;
}

/* What the next voices belong to (set per sound by play()). */
static struct { float pitch, gain, send, open, vgain; int deg; uint8_t mus, pri, duck, pitched; } cur = {1.0f, 1.0f, 0.0f, 0.5f, 1.0f, 0, 0, 1, 0, 0};   /* open, vgain: a call's land and level (sfx_voice) */

static voice_t *grab(void)                         /* a free sound voice, else the quietest of no higher priority */
{
    int k = -1;
    for (int i = NMUS; i < NV; i++) {
        voice_t *v = &V[i];
        if (!v->n) return v;
        if (v->pri > cur.pri) continue;
        if (k < 0 || v->pri < V[k].pri || (v->pri == V[k].pri && v->amp < V[k].amp)) k = i;
    }
    return k < 0 ? NULL : &V[k];
}

static void start(voice_t *v, int wave, float duty, float f0, float f1, int n, float vol, int delay, int att)
{
    if (!v || n < 1) return;
    if (audio_spy) audio_spy(wave, f0 * cur.pitch, f1 * cur.pitch, cur.pitched | cur.mus << 1);
    float i0 = f0 * cur.pitch * (1.0f / AUDIO_HZ), i1 = f1 * cur.pitch * (1.0f / AUDIO_HZ);
    if (i0 > 0.45f) i0 = 0.45f;
    if (i1 > 0.45f) i1 = 0.45f;
    if (i0 < 1e-4f) i0 = 1e-4f;
    if (i1 < 1e-4f) i1 = 1e-4f;
    if (att < 1) att = 1;
    if (att > n - 1) att = n > 1 ? n - 1 : 1;
    v->wave = (uint8_t)wave; v->duty = duty; v->dc = 2.0f * duty - 1.0f;
    v->ph = wave == W_TRI || wave == W_BAND || wave == W_GUST ? 0.25f : 0.0f;
    v->inc = i0;
    v->mul = i0 == i1 ? 1.0f : exp2_fast(log2_fast(i1 / i0) / (float)n);
    v->ninc = i0 * (wave == W_BAND || wave == W_GUST ? 0.6f : 1.0f); v->nph = 0;
    v->rng = rnd32() | 1u; v->r0 = 0; v->r1 = noise_val(&v->rng);
    v->amp = vol * cur.gain;
    v->att = v->att_n = att; v->att_inv = 1.0f / (float)att;
    int body = n - att > AUDIO_HZ / 5 ? n - att : AUDIO_HZ / 5;
    v->k = exp2_fast(end_log2 / (float)body);
    v->send = cur.send; v->mus = cur.mus; v->pri = cur.pri; v->duck = cur.duck;
    v->n = n; v->delay = delay;
}

#define MS(ms) ((int)((ms) * (AUDIO_HZ / 1000.0f)))
static void vx(int wave, float duty, float f0, float f1, int ms, int vol, int delay_ms, float att_ms)
{
    start(grab(), wave, duty, f0, f1, MS(ms), (float)vol, MS(delay_ms), MS(att_ms) > 0 ? MS(att_ms) : 1);
}
static void cricket(float f, float pulse_hz, float chirp_hz, float chirp_ph, int vol, int ms, int delay_ms, int att_ms)
{
    voice_t *v = grab();
    start(v, W_CRIK, 0.5f, f, f, MS(ms), (float)vol, MS(delay_ms), MS(att_ms));
    if (v) { v->nph = 0.0f; v->ninc = pulse_hz / AUDIO_HZ; v->r0 = chirp_ph; v->r1 = chirp_hz / AUDIO_HZ; v->dc = chirp_ph < 0.42f ? 1.0f : 0.0f; }
}
/* Random hits from lo to hi Hz, one every gap_ms (+- spread of it), the gap times grow at each (under 1: quickening);
 * a hit dies 40 dB in dec_ms and slides by chirp over that time (a bubble rises: chirp > 1). */
static void grains(float lo, float hi, float gap_ms, float spread, float grow, float dec_ms, float chirp, int ms, int vol, int delay_ms, int att_ms)
{
    voice_t *v = grab();
    start(v, W_GRAINS, 0.5f, lo, hi, MS(ms), (float)vol, MS(delay_ms), MS(att_ms));
    if (!v) return;
    float d = MS(dec_ms) > 1 ? (float)MS(dec_ms) : 1.0f;
    v->lo = lo * cur.pitch * (1.0f / AUDIO_HZ); v->hi = hi * cur.pitch * (1.0f / AUDIO_HZ);
    v->gap = (float)MS(gap_ms) / cur.pitch; v->spread = spread; v->grow = grow;
    v->dec = exp2_fast(-13.3f / d); v->mul = exp2_fast(log2_fast(chirp) / d);
    v->ge = 0.0f; v->wait = 1.0f;
}
/* Wind from f0 to f1 Hz whose pitch (+-30%) and strength wander to a new random state every lfo_ms. */
static void gust(float f0, float f1, int lfo_ms, int ms, int vol, int delay_ms, int att_ms)
{
    voice_t *v = grab();
    start(v, W_GUST, 0.5f, f0, f1, MS(ms), (float)vol, MS(delay_ms), MS(att_ms));
    if (!v) return;
    v->ge = v->inc; v->gap = (float)MS(lfo_ms); v->spread = 1.0f / v->gap; v->wait = 1.0f; v->hi = noise_val(&v->rng); v->lo = v->hi;
}
#define SIN(f0, f1, ms, vol, dl) vx(W_SINE, 0.5f, f0, f1, ms, vol, dl, 3)
#define P50(f0, f1, ms, vol, dl) vx(W_PULSE, 0.5f, f0, f1, ms, vol, dl, 2)
#define P25(f0, f1, ms, vol, dl) vx(W_PULSE, 0.25f, f0, f1, ms, vol, dl, 2)
#define P12(f0, f1, ms, vol, dl) vx(W_PULSE, 0.125f, f0, f1, ms, vol, dl, 2)
#define TRI(f0, f1, ms, vol, dl) vx(W_TRI, 0.5f, f0, f1, ms, vol, dl, 3)
#define BND(f0, f1, ms, vol, dl) vx(W_BAND, 0.5f, f0, f1, ms, vol, dl, 3)
#define GRT(f0, f1, ms, vol, dl) vx(W_GRIT, 0.5f, f0, f1, ms, vol, dl, 1)
#define SGR(f0, f1, ms, vol, dl) vx(W_GRIT, 0.5f, f0, f1, ms, vol, dl, 6)   /* grit with a soft onset: crumble, not crack */

/* Scale step idx (+ the sound's climb) in octave oct above the key's tonic. */
static float nt(int idx, int oct) { return midi_hz((float)(key_tonic + 12 * oct + deg_semi(idx + cur.deg))); }

/* ---------- the sounds, by category ----------
 * Loudness targets by category (momentary, K-weighted; build/sound checks them): rewards -16, acts -20,
 * creatures -22, menus -26, dig blows -30, steps -34, the ambience -35; the music's pieces -24. A per-sound trim (dB x 2) lands each
 * recipe on its category; priorities decide who keeps a voice when all ten are busy. */
enum { C_ALARM, C_REWARD, C_UI, C_ACT, C_CREATURE, C_STEP, C_AMB, C_CUE, NCAT };   /* cue: the music's (dusk, dawn) */
static const uint8_t cat_pri[NCAT] = {4, 3, 3, 2, 1, 1, 0, 2};
static const float cat_send[NCAT] = {0.10f, 0.22f, 0.0f, 0.12f, 0.15f, 0.10f, 0.30f, 0.40f};
enum { F_PITCHED = 1, F_DUCK = 2 };                /* in the key (never varied); ducks the music while it plays */
typedef struct { uint8_t cat, flags; int8_t trim; } snd_t;
static const snd_t SND[NSFX] = {
    [SFX_DIG] = {C_ACT, 0, -24},              [SFX_BREAK] = {C_ACT, 0, -9},            [SFX_PLACE] = {C_ACT, 0, 5},
    [SFX_STEP] = {C_STEP, 0, -20},            [SFX_HURT] = {C_ALARM, F_PITCHED, -8},   [SFX_MOB_HURT] = {C_CREATURE, 0, 4},
    [SFX_GROWL] = {C_CREATURE, 0, -9},       [SFX_EAT] = {C_ACT, 0, 17},              [SFX_PICKUP] = {C_REWARD, F_PITCHED, 3},
    [SFX_CRAFT] = {C_REWARD, F_PITCHED, -7}, [SFX_GOAL] = {C_REWARD, F_PITCHED | F_DUCK, -18},
    [SFX_CLICK] = {C_UI, F_PITCHED, 6},     [SFX_OK] = {C_UI, F_PITCHED, -8},        [SFX_SPLASH] = {C_ACT, 0, -11},
    [SFX_TOOL_BREAK] = {C_ALARM, F_PITCHED, -4}, [SFX_DEATH] = {C_ALARM, F_PITCHED | F_DUCK, -19},
    [SFX_OINK] = {C_CREATURE, 0, 17},        [SFX_SWING] = {C_ACT, 0, -1},            [SFX_CHEST] = {C_REWARD, F_PITCHED, -4},
    [SFX_ALBUM] = {C_REWARD, F_PITCHED | F_DUCK, -14}, [SFX_LOVE] = {C_REWARD, F_PITCHED, -6},
    [SFX_BOOP] = {C_CREATURE, F_PITCHED, -5}, [SFX_SQUEAK] = {C_CREATURE, 0, -6},     [SFX_SHUTTER] = {C_UI, 0, -20},
    [SFX_WADE] = {C_ACT, 0, -2},             [SFX_GUSH] = {C_ACT, 0, -10},             [SFX_DOOR] = {C_ACT, 0, 0},
    [SFX_WONDER] = {C_REWARD, F_PITCHED | F_DUCK, -14}, [SFX_LIGHT] = {C_REWARD, F_PITCHED | F_DUCK, -21},
    [SFX_WIND] = {C_STEP, 0, -24},            [SFX_BELL] = {C_UI, F_PITCHED, -28},      [SFX_BELL_GEM] = {C_UI, F_PITCHED, -32},
    [SFX_HOOT] = {C_CREATURE, 0, -30},
    [SFX_DIG_STONE] = {C_ACT, 0, -21},        [SFX_DIG_WOOD] = {C_ACT, 0, -24},         [SFX_DIG_SOFT] = {C_ACT, 0, -24},
    [SFX_DIG_LEAF] = {C_ACT, 0, -9},         [SFX_BREAK_STONE] = {C_ACT, 0, -4},      [SFX_BREAK_WOOD] = {C_ACT, 0, -6},
    [SFX_BREAK_SOFT] = {C_ACT, 0, -1},       [SFX_BREAK_GLASS] = {C_ACT, 0, -2},
    [SFX_ORE] = {C_REWARD, F_PITCHED, 5},   [SFX_ORE_GEM] = {C_REWARD, F_PITCHED, -9},
    [SFX_STAR] = {C_REWARD, F_PITCHED | F_DUCK, -5}, [SFX_TRAVEL] = {C_REWARD, F_PITCHED | F_DUCK, -14},
    [SFX_BIRD] = {C_AMB, 0, -33},             [SFX_CRICKET] = {C_AMB, 0, -27},  [SFX_LAP] = {C_AMB, 0, -33},
    [SFX_WIND_FAR] = {C_AMB, 0, -34},         [SFX_RAIN] = {C_AMB, 0, -34}, [SFX_THUNDER] = {C_ACT, 0, -22}, [SFX_ROOF] = {C_AMB, 0, -33},         [SFX_MOOD] = {C_AMB, F_PITCHED, -44},
    [SFX_BACK] = {C_UI, F_PITCHED, -5},      [SFX_NO] = {C_UI, F_PITCHED, -14},
    [SFX_STEP_STONE] = {C_STEP, 0, 3},      [SFX_STEP_WOOD] = {C_STEP, 0, -21},       [SFX_STEP_GRAVEL] = {C_STEP, 0, -2},
    [SFX_STEP_LEAF] = {C_STEP, 0, 7},       [SFX_VANISH] = {C_CREATURE, 0, -10},
    [SFX_DUSK] = {C_CUE, F_PITCHED, -21},     [SFX_DAWN] = {C_CUE, F_PITCHED, -23},
    [SFX_DOOR_SHUT] = {C_ACT, 0, 2}, [SFX_POUR] = {C_ACT, 0, -4}, [SFX_SCOOP] = {C_ACT, 0, 0},
    [SFX_STEP_DIRT] = {C_STEP, 0, -19},       [SFX_STEP_SAND] = {C_STEP, 0, -9},         [SFX_STEP_SNOW] = {C_STEP, 0, -15},
    [SFX_STEP_ICE] = {C_STEP, 0, -10},
    [SFX_DIG_GRASS] = {C_ACT, 0, -24},        [SFX_DIG_SAND] = {C_ACT, 0, -17},         [SFX_DIG_GRAVEL] = {C_ACT, 0, -24},
    [SFX_DIG_SNOW] = {C_ACT, 0, -18},         [SFX_DIG_ICE] = {C_ACT, 0, -21},
    [SFX_BREAK_GRASS] = {C_ACT, 0, -1},      [SFX_BREAK_SAND] = {C_ACT, 0, 11},       [SFX_BREAK_GRAVEL] = {C_ACT, 0, 21},
    [SFX_BREAK_SNOW] = {C_ACT, 0, 14},       [SFX_BREAK_LEAF] = {C_ACT, 0, 23},       [SFX_BREAK_ICE] = {C_ACT, 0, -2},
    [SFX_SWIM] = {C_STEP, 0, -24},            [SFX_STREAM] = {C_AMB, 0, -33},
    [SFX_YIP] = {C_CREATURE, 0, 0},
    [SFX_WINGS] = {C_CREATURE, 0, 0},
    [SFX_SCOLD] = {C_CREATURE, 0, 0},
    [SFX_PLIP] = {C_CREATURE, 0, -4},         [SFX_PLUNK] = {C_ACT, 0, -7},              [SFX_REEL] = {C_STEP, 0, -11},
    [SFX_CAST] = {C_ACT, 0, 13},              [SFX_SNAP] = {C_ACT, 0, 2},
    [SFX_FROG] = {C_AMB, 0, -25},
    [SFX_HERON] = {C_CREATURE, 0, -25},         [SFX_BAT] = {C_AMB, 0, -34},                 [SFX_DRIP] = {C_AMB, 0, -41},
    [SFX_CAVECRIK] = {C_AMB, 0, -18},           [SFX_HOLLOW] = {C_AMB, F_PITCHED, -34},
#ifdef LK_HOTEL
    [SFX_H_CARPET] = {C_STEP, 0, -22},          [SFX_H_HUM] = {C_AMB, 0, -44},           [SFX_H_DOOR] = {C_ACT, 0, -7},
    [SFX_H_WEDGE] = {C_ACT, 0, -10},              [SFX_H_BELL] = {C_ACT, 0, -20},          [SFX_H_GLINT] = {C_ACT, 0, -9},
    [SFX_H_FLASK] = {C_ACT, 0, -6},              [SFX_H_WARM] = {C_ACT, 0, 3},            [SFX_H_LAMP] = {C_AMB, 0, -37},
    [SFX_H_CLOCK] = {C_AMB, 0, -10},
    [SFX_H_PLATE] = {C_ACT, 0, -5},               [SFX_H_GATE] = {C_ACT, 0, -9},           [SFX_H_DOWN] = {C_ACT, 0, -8},
    [SFX_H_UP] = {C_ACT, 0, -5},                 [SFX_H_PAIR] = {C_ACT, 0, -8},          [SFX_H_LURE] = {C_AMB, 0, -7},
    [SFX_H_LOCKER] = {C_AMB, 0, -40},
#endif
};

/* The settings' levels: 0 OFF, 1 HIGH (what ON was, so old saves keep it), 2 LOW, 3 MID. */
#define SFX_DB 20.0f                               /* the recipes' volumes are relative; this lands them, the trims tune each */
static float level_gain(uint8_t s) { return s == 1 ? 1.0f : s == 2 ? 0.25f : s == 3 ? 0.5f : 0.0f; }
uint8_t audio_level_next(uint8_t s) { return s == 0 ? 2 : s == 2 ? 3 : s == 3 ? 1 : 0; }
const char *audio_level_name(uint8_t s) { return s == 0 ? "OFF" : s == 1 ? "HIGH" : s == 2 ? "LOW" : "MID"; }

/* What the ground is like (sfx_ground) and the water (sfx_water) for the next sound; play() sets them back. */
static uint8_t gnd;
static struct { float depth, speed; uint8_t under; } wq = {0.25f, 0.4f, 0};
static uint16_t amb_n[NAMB];

/* A wet surface: the dry sound plus the dry sound times water (Turchet 2016): small bubbles, radius 0.6-1.8 mm
 * (Minnaert: f = 3.26 / r, 1.8-5.4 kHz), each rising as it shrinks (van den Doel: f0 (1 + 0.1 d t), about 1.35x). */
static void film(int vol, int delay_ms, int ms) { grains(1800, 5400, 4, 0.9f, 1.08f, 8, 1.35f, ms, vol, delay_ms, 2); }
/* Soaked ground, mud: bigger, damper bubbles (r 2-4 mm: 0.8-1.6 kHz), then the suck of the foot or blade drawn out. */
static void mud(int vol, int delay_ms)
{
    grains(800, 1600, 9, 0.8f, 1.1f, 7, 1.3f, 180, vol, delay_ms, 4);
    vx(W_BAND, 0.5f, 520, 1100, 110, vol * 3 / 4, delay_ms + 70, 40);
}
/* Wood rings in its own modes (1 : 2.6). Water softens it and damps it (lower, shorter: its stiffness falls, its loss
 * rises), dry wood rings on, rotten wood hardly rings at all; the material is heard most in the decay (Giordano). */
static void wood(float f, int ms, int vol, int delay_ms)
{
    float k = gnd & G_DEAD ? 0.85f : gnd & G_WET ? 0.9f : gnd & G_DRY ? 1.05f : 1.0f,
          t = gnd & G_DEAD ? 0.35f : gnd & G_WET ? 0.6f : gnd & G_DRY ? 1.3f : 1.0f;
    SIN(f * k, f * k * 0.97f, (int)((float)ms * t), vol, delay_ms);
    SIN(f * 2.6f * k, f * 2.52f * k, (int)((float)ms * 0.55f * t), vol * 2 / 5, delay_ms);
}
/* Snow below about -10 C squeaks: the crystals no longer melt under the foot and stick-slip like a comb's teeth,
 * nearly even, slower as the foot goes into the packed snow below (Carter, MIT; Wisconsin). */
static void squeak(int ms, int vol, int delay_ms) { grains(1900, 2000, 0.55f, 0.04f, 1.0015f, 2.5f, 1, ms, vol, delay_ms, 30); }   /* each slip rings the same resonance, longer than the gap between slips: the rings merge into a tone */

static void recipe(int id)
{
    const int g = gnd;
    const bool wet = g & (G_WET | G_SOAK), soak = g & G_SOAK, dry = (g & (G_DRY | G_DEAD)) && !wet, frz = g & G_FROZEN, bit = g & G_BITTER;
    const float dw = wet ? 0.6f : frz ? 0.7f : 1.0f;   /* a grain's ring: water and ice cut it short */
    const float wd = wq.depth, ws = wq.speed;
    switch (id) {
    /* the hand at work: earth, stone, wood, leaves; all above the little speaker's 300 Hz */
    case SFX_DIG:         BND(1400, 900, 60, 2600, 0); break;
    case SFX_BREAK:       BND(1200, 480, 280, 3000, 0); TRI(440, 230, 130, 1300, 0); break;
    case SFX_PLACE:       BND(1100, 700, 160, 1100, 0); SIN(340, 290, 180, 900, 10); break;   /* set down: a thud, its body a sine, no buzz */
    case SFX_DIG_STONE:   BND(950, 520, 45, 2600, 0); grains(1300, 2400, 7, 0.7f, 1.6f, 1.5f, 1, 50, 900, 3, 1); break;   /* a dull knock, a few chips flying */
    case SFX_DIG_WOOD:    BND(720, 430, 40, 2000, 0); wood(430, 70, 1500, 0); break;   /* the hollow tok */
    case SFX_DIG_GRASS:                                  /* the soil, and its roots snapping */
        if (!frz && !soak) grains(1400, 3000, 14, 0.6f, 1.1f, 0.8f, 1, 60, 400, 10, 1);
        /* fall through */
    case SFX_DIG_SOFT:                                   /* a thud and soil trickling; mud sucks, dry soil dusts, frozen soil knocks like stone */
        if (frz) { BND(950, 520, 45, 2600, 0); grains(1300, 2400, 7, 0.7f, 1.6f, 1.5f, 1, 50, 900, 3, 1); break; }
        BND(soak ? 600 : 760, soak ? 430 : 520, 60, 2800, 0);
        if (soak) mud(900, 5); else if (wet) film(500, 5, 90);
        else grains(600, dry ? 2400 : 1500, dry ? 3 : 5, 0.9f, 1.25f, 3, 1, dry ? 120 : 90, 1000, 8, 1);
        break;
    case SFX_DIG_SAND:                                   /* the blade into sand: fine grains run off it; wet sand is packed, frozen sand crunches */
        BND(700, 480, 50, 2400, 0);
        if (frz) grains(1600, 3600, 3, 0.9f, 1.1f, 0.8f, 1, 50, 800, 3, 2);
        else if (wet) { grains(800, 1800, 6, 0.8f, 1.1f, 1.5f, 1, 40, 500, 3, 2); film(400, 5, 70); }
        else grains(1500, 4000, dry ? 0.6f : 0.9f, 0.9f, 1.01f, 0.8f, 1, 90, 700, 5, 15);
        break;
    case SFX_DIG_GRAVEL:                                 /* pebbles knocking pebbles */
        BND(800, 560, 45, 2400, 0); grains(900, 2400, frz ? 5 : 3, 0.9f, 1.08f, 2 * dw, 1, 80, 1100, 3, 2);
        if (wet) film(400, 10, 90);
        break;
    case SFX_DIG_SNOW:                                   /* a soft crump; slush when it thaws, a squeak in a hard frost */
        BND(620, 450, 50, 2600, 0);
        if (!frz || wet) { grains(700, 1700, 3, 0.9f, 1.05f, 3, 1, 60, 600, 3, 6); film(300, 10, 70); }
        else { grains(900, 2400, 2, 0.9f, 1.05f, 1.6f, 1, 70, 700, 3, 8); if (bit) squeak(60, 500, 5); }
        break;
    case SFX_DIG_ICE:     BND(1100, 700, 30, 2400, 0); SIN(2900, 2860, 50, 500, 0); grains(2500, 6000, 6, 0.8f, 1.3f, 2.5f, 1, 50, 500, 3, 1); break;   /* a knock, the ice rings high, chips fly */
    case SFX_DIG_LEAF:                                   /* a rustle: many touches; dry leaves crackle, wet ones only hush */
        BND(1200, 900, 40, 1400, 0);
        if (wet) { grains(700, 1600, 4, 0.9f, 1.05f, 2.5f, 1, 80, 1100, 0, 6); film(300, 0, 80); }
        else grains(dry || frz ? 1300 : 900, dry || frz ? 3200 : 2200, dry ? 1.6f : 2.2f, 0.9f, 1.05f, frz ? 1.0f : 1.5f, 1, 90, 1300, 0, 6);
        break;
    case SFX_BREAK_STONE:                                /* a crack, the thud, then rubble falling ever slower */
        GRT(4000, 2000, 12, 1100, 0); BND(900, 420, 200, 1500, 0); SIN(380, 240, 110, 1000, 0);
        grains(700, 2400, 7, 0.9f, 1.09f, 4, 0.97f, 420, 1700, 10, 5);
        break;
    case SFX_BREAK_WOOD:                                 /* splinters crackle, the wood's modes ring, a thump; wet wood tears, rotten wood crumbles */
        if (g & G_DEAD) grains(600, 1800, 4, 0.9f, 1.1f, 2, 1, 160, 1400, 0, 4);
        else grains(1500, wet ? 3000 : 4200, wet ? 3 : 1.6f, 0.9f, 1.12f, 1, 1, 130, 1200, 0, 1);
        wood(360, 150, 1500, 0); BND(1150, 520, 160, 1800, 0);
        break;
    case SFX_BREAK_GRASS:                                /* the clod, its roots tearing */
        if (!frz && !soak) grains(1200, 3500, 6, 0.9f, 1.08f, 1, 1, 220, 900, 10, 5);
        /* fall through */
    case SFX_BREAK_SOFT:                                 /* the clod gives, soil runs off; mud slumps and sucks, dry soil pours as dust, frozen soil cracks */
        if (frz) { GRT(3500, 2000, 10, 900, 0); BND(850, 420, 190, 2000, 0); grains(800, 2400, 6, 0.9f, 1.1f, 3, 1, 260, 2000, 10, 3); break; }
        BND(soak ? 620 : 850, soak ? 380 : 420, soak ? 220 : 190, 2000, 0);
        if (soak) mud(1600, 20); else if (wet) film(900, 20, 220);
        else grains(dry ? 800 : 500, dry ? 3000 : 1400, dry ? 2 : 3, 0.9f, 1.08f, 5, 1, dry ? 450 : 320, 2500, 20, 10);
        break;
    case SFX_BREAK_SAND:                                 /* sand pours: a dense hiss of fine grains thinning out; wet sand slumps in a lump */
        if (frz) { GRT(3200, 2000, 10, 800, 0); BND(850, 450, 170, 1800, 0); grains(1500, 4000, 3, 0.9f, 1.08f, 1.2f, 1, 260, 1800, 10, 3); break; }
        if (wet) { BND(700, 450, 160, 2000, 0); grains(900, 2000, 8, 0.8f, 1.08f, 2, 1, 150, 800, 10, 4); film(700, 20, 200); break; }
        BND(900, 500, 250, 1000, 0); grains(2500, 7000, dry ? 0.4f : 0.6f, 0.9f, 1.004f, 0.7f, 1, 450, 1500, 0, 30);
        break;
    case SFX_BREAK_GRAVEL:                               /* gravel rattles down: big pebbles bouncing slower and slower, small ones grinding */
        BND(800, 450, 150, 600, 0); grains(800, 2600, 5, 0.9f, 1.07f, 3 * dw, 1, 450, 1800, 0, 5);
        grains(2000, 4500, 2, 0.9f, 1.05f, 1.2f * dw, 1, 300, 900, 10, 5);
        if (wet) film(800, 30, 300);
        break;
    case SFX_BREAK_SNOW:                                 /* a soft crump, powder sifting down; slush slaps, a hard frost squeaks */
        if (!frz || wet) { BND(600, 380, 200, 1100, 0); grains(700, 1700, 2.5f, 0.9f, 1.04f, 3, 1, 320, 900, 10, 8); film(800, 20, 300); break; }
        BND(700, 400, 180, 1000, 0); grains(1500, 5000, 0.6f, 0.9f, 1.006f, 0.8f, 1, 450, 800, 20, 40);
        if (bit) squeak(140, 700, 0);
        break;
    case SFX_BREAK_LEAF:                                 /* leaves rustle, twigs snap; dry ones crackle, wet ones hush */
        BND(1100, 700, 60, 500, 0);
        if (wet) { grains(700, 1600, 2, 0.9f, 1.03f, 2.5f, 1, 320, 1300, 0, 6); film(900, 10, 300); break; }
        grains(dry ? 1500 : 900, dry ? 4500 : 2200, dry ? 0.8f : 1.2f, 0.9f, 1.03f, 1.5f, 1, 320, 1300, 0, 6);
        grains(2500, 5000, 25, 0.9f, 1.0f, 1.5f, 1, 200, dry ? 1300 : 1000, 20, 1);
        break;
    case SFX_BREAK_ICE:                                  /* ice: a crack, its modes (lower and duller than glass), shards; thin ice also sings down */
        GRT(7000, 4000, 30, 1500, 0); SIN(1900, 1900, 240, 700, 0); SIN(3300, 3300, 150, 450, 0);
        grains(2500, 6500, 22, 0.9f, 1.15f, 50, 1, 650, 1000, 30, 1);
        break;
    case SFX_BREAK_GLASS:                                /* glass: a bright crack, its own (not the key's) modes, shards tinkling down */
        GRT(8000, 5000, 40, 1600, 0); SIN(2640, 2640, 260, 700, 0); SIN(4210, 4210, 160, 450, 0);
        grains(3000, 7500, 28, 0.9f, 1.15f, 60, 1, 750, 1100, 30, 1);
        break;
    case SFX_EAT:                                        /* three bites, each its own crunch */

        for (int i = 0; i < 3; i++) grains(1400, 4000, 1, 0.9f, 1.05f, 2.5f, 1, 80, 1500, i * 120 + (int)(rndf() * 30.0f), 4);
        break;
    case SFX_SPLASH: {                                   /* a body into water (Richardson): the impact, a low-passed rush as strong as the speed and duller
                                                            the deeper; small bubbles, more the faster and deeper, bigger (lower) the deeper; a body
                                                            under seals a cavity, one big bubble (r ~8 mm, ~410 Hz) rising as it closes; drops fall back */
        float lp = (1.0f - 0.3f * wd) * (1800 + 1500 * ws);
        vx(W_BAND, 0.5f, lp, lp * 0.55f, 300 + (int)(200 * ws), 800 + (int)(1000 * ws), 0, 30); vx(W_BAND, 0.5f, lp * 1.9f, lp, 420, 900, 40, 60);
        grains(1500 * (1 - 0.4f * wd), 4500 * (1 - 0.4f * wd), 24 / (0.4f + ws + wd), 0.9f, 1.07f, 6, 1.3f, 300 + (int)(400 * wd * ws), 700, 60, 20);
        if (wd >= 0.25f && ws > 0.4f) vx(W_SINE, 0.5f, 380, 560, 160, 800, 50, 12);
        grains(2500, 5000, 40, 0.9f, 1.05f, 5, 1.2f, 400, 450, 220, 20);
        break;
    }
    case SFX_WADE:                                       /* water parting: a soft wash, a few drops (no cavity: the water never closes over a foot) */
        vx(W_BAND, 0.5f, 1600 * (1 - 0.3f * wd), 1000 * (1 - 0.3f * wd), 260, 1300, 0, 35); vx(W_BAND, 0.5f, 3000, 1800, 240, 700, 20, 50);
        grains(1500 * (1 - 0.4f * wd), 4000 * (1 - 0.4f * wd), 30, 0.9f, 1.08f, 6, 1.3f, 280, 500, 50, 15);
        break;
    case SFX_SWIM:                                       /* a stroke: water pushed aside, a gurgle of bubbles, drops falling back; under, only the dull push and the breath's bubbles */
        if (wq.under) { vx(W_BAND, 0.5f, 500, 800, 260, 1200, 0, 80); grains(600, 1500, 14, 0.8f, 1.0f, 12, 1.3f, 300, 700, 30, 30); amb_n[AMB_SWIM]++; break; }
        vx(W_BAND, 0.5f, 900, 1500, 240, 1100, 0, 60); grains(1000, 2800, 10, 0.9f, 1.02f, 8, 1.35f, 260, 600, 40, 20);
        grains(2500, 5000, 35, 0.9f, 1.05f, 6, 1.2f, 300, 400, 180, 10);
        amb_n[AMB_SWIM]++;
        break;
    case SFX_GUSH:        vx(W_BAND, 0.5f, 2500, 1500, 900, 1300, 0, 100); gust(700, 1300, 60, 900, 2000, 0, 120); grains(2000, 5000, 1.5f, 0.9f, 1, 4, 1.3f, 900, 600, 50, 150); break;   /* water breaking through: a broad turbulent rush, full of small bubbles (not slow low chirps: that is a squelch) */
    case SFX_SWING:       vx(W_BAND, 0.5f, 1300, 2500, 45, 1300, 0, 40); vx(W_BAND, 0.5f, 2500, 1200, 60, 1500, 40, 4); break;   /* a whoosh: the air's pitch rises as the arm nears, falls as it goes */
    case SFX_DOOR:                                       /* opening: the latch clicks, the wood creaks (irregular slips slowing, Farnell) through the body's modes */
        GRT(3500, 2500, 12, 1800, 0);
        grains(260, 700, 14, 0.9f, 1.12f, 9, 1, 280, 2200, 15, 10);
        BND(395, 330, 220, 1500, 15); BND(790, 600, 160, 900, 15); BND(250, 200, 200, 800, 15);
        break;
    case SFX_DOOR_SHUT:                                  /* closing: a short creak, the leaf knocks home, the latch drops */
        grains(260, 700, 12, 0.9f, 1.15f, 9, 1, 110, 900, 0, 8); BND(395, 300, 110, 600, 0);
        BND(600, 280, 90, 1100, 100); SIN(420, 330, 90, 700, 100);
        GRT(3000, 2000, 10, 1000, 170);
        break;
    case SFX_POUR:                                       /* emptying: water leaves the bucket, its air column grows, the ring falls (a bottle emptying) */
        BND(3200, 1300, 650, 1300, 0); BND(1900, 800, 650, 800, 0); gust(1800, 3000, 60, 600, 400, 0, 60);
        grains(1500, 4500, 28, 0.9f, 1.05f, 6, 1.12f, 600, 450, 40, 40);
        break;
    case SFX_SCOOP:                                      /* filling: the air column shortens, the ring rises (a bottle filling) */
        BND(1000, 3300, 380, 1300, 0); BND(700, 1900, 380, 800, 0); gust(1500, 3000, 50, 320, 300, 0, 40);
        grains(1500, 4500, 30, 0.9f, 1.05f, 6, 1.12f, 250, 400, 30, 8);
        break;
    case SFX_SHUTTER:     GRT(6000, 4000, 25, 2200, 0); GRT(4500, 2600, 45, 2000, 90); break;
    case SFX_WIND:        gust(650, 1000, 90, 300, 1200, 0, 110); break;   /* gliding: air going by, never steady */
    /* steps: soft, by what is underfoot */
    case SFX_STEP:                                       /* grass: heel, the blades brushing, toe; straw crackles, frost crunches, wet grass hushes, mud squelches */
        BND(soak ? 560 : 700, soak ? 420 : 500, 40, 1400, 0);
        if (frz) grains(2500, 6500, 1.2f, 0.9f, 1.05f, 0.8f, 1, 70, 600, 0, 4);
        else if (soak) mud(700, 10);
        else if (wet) { grains(1200, 2800, 6, 0.8f, 1.1f, 2.5f, 1, 60, 250, 8, 10); film(350, 10, 90); }
        else if (dry) grains(2200, 5500, 1.8f, 0.9f, 1.06f, 1.2f, 1, 80, 800, 6, 8);   /* straw: stiff stalks snap, louder than living blades bend */
        else grains(1500, 3500, 3, 0.8f, 1.1f, 2, 1, 60, 450, 8, 10);
        BND(800, 600, 35, 900, 80);
        break;
    case SFX_STEP_DIRT:                                  /* bare soil: a dull heel, crumbs; dust when dry, a film when wet, mud when soaked, a knock when frozen */
        BND(frz ? 1000 : 650, frz ? 850 : 460, frz ? 20 : 45, 1500, 0);
        if (frz) grains(1800, 3600, 5, 0.6f, 1.3f, 1.2f, 1, 30, 500, 0, 1);
        else if (soak) mud(800, 10);
        else if (wet) film(400, 10, 80);
        else if (dry) grains(1400, 4000, 1.6f, 0.9f, 1.05f, 1.0f, 1, 80, 420, 5, 15);
        else grains(600, 1600, 6, 0.8f, 1.15f, 2.5f, 1, 50, 450, 8, 4);
        BND(frz ? 1000 : 700, frz ? 850 : 520, 35, 900, 85);
        break;
    case SFX_STEP_SAND:                                  /* the foot sinks and fine grains slide (a hiss); wet sand is packed: a firm pat; frozen: a crunch */
        if (frz) { BND(900, 750, 25, 900, 0); grains(2000, 5000, 1.5f, 0.9f, 1.05f, 0.8f, 1, 60, 600, 0, 3); BND(900, 750, 25, 700, 90); }
        else if (wet) { BND(800, 600, 30, 1400, 0); grains(1500, 3500, 9, 0.8f, 1.1f, 1.5f, 1, 40, 300, 5, 3); film(300, 5, 70); BND(800, 600, 30, 800, 90); }
        else {
            BND(700, 500, 50, 900, 0); grains(3000, 8000, dry ? 0.4f : 0.6f, 0.9f, 1.008f, 0.6f, 1, dry ? 180 : 140, 520, 5, 30);
            grains(3000, 8000, 0.8f, 0.9f, 1.01f, 0.6f, 1, 90, 350, 95, 20);
        }
        break;
    case SFX_STEP_STONE:                                 /* a hard heel, grit under it, a lighter toe; wet stone slaps a film, hoarfrost is crisper grit */
        BND(900, 800, 22, 500, 0); grains(1800, frz ? 4200 : 3200, wet ? 10 : 5, 0.6f, 1.4f, frz ? 1.0f : 1.5f, 1, 25, wet ? 400 : 650, 0, 1);
        if (wet) film(450, 80, 70); else grains(1900, frz ? 4300 : 3300, 6, 0.6f, 1.4f, frz ? 1.0f : 1.5f, 1, 20, 420, 80, 1);
        break;
    case SFX_STEP_WOOD:                                  /* planks ring in their modes, heel then toe; now and then a board creaks (slips on its nail) */
        wood(520, 45, 1000, 0); wood(560, 35, 650, 80);
        if (rndf() < 0.25f) grains(260, 700, 14, 0.9f, 1.12f, 9, 1, 160, 600, 30, 10);
        break;
    case SFX_STEP_GRAVEL:                                /* gravel: pebbles knocking pebbles and small stones grinding (two grain sizes), heel then toe; water and ice shorten each knock */
        BND(frz ? 1200 : 900, 700, 30, 450, 0);
        grains(900, 2200, frz ? 7 : 4, 0.8f, 1.05f, 2.5f * dw, 1, 90, wet ? 500 : 650, 0, 6);
        grains(2000, 4500, frz ? 2.5f : 1.4f, 0.9f, 1.03f, 1.2f * dw, 1, 80, 500, 5, 8);
        if (wet) film(400, 10, 120); else grains(900, 2200, 5, 0.8f, 1.06f, 2 * dw, 1, 70, 450, 95, 6);
        break;
    case SFX_STEP_SNOW:                                  /* the foot sinks (crystals compress), the crust breaks faster and faster (crumpling); thawing snow is slush; a hard frost squeaks */
        if (!frz || wet) { BND(650, 450, 70, 1300, 0); grains(700, 1800, 3, 0.9f, 1.05f, 3, 1, 120, 500, 0, 20); film(300, 20, 120); break; }
        BND(800, 600, 60, 700, 0);
        grains(1000, 3000, 1.1f, 0.9f, 1.015f, 1.4f, 1, 150, bit ? 300 : 700, 0, 25);
        grains(1800, 4500, 6, 0.9f, 0.97f, 0.8f, 1, 100, 600, 30, 1);
        if (bit) squeak(160, 650, 10);
        break;
    case SFX_STEP_ICE:                                   /* ice: a hard click, its high modes ringing, and flexural waves (highs run ahead): a falling "pew" */
        GRT(5000, 3500, 6, 700, 0); SIN(2900, 2870, 70, 400, 0); SIN(5200, 5150, 40, 200, 0); SIN(4500, 1200, 90, 250, 10);
        break;
    case SFX_STEP_LEAF:                                  /* leaves: fresh ones rustle, dry ones crackle (sparse, bright), frozen ones snap, wet ones squish */
        BND(800, 600, 30, 300, 0);
        if (wet) { grains(900, 2200, 6, 0.9f, 1.05f, 3, 1, 90, 350, 0, 10); film(250, 0, 90); }
        else if (frz) grains(3000, 7000, 1.6f, 0.9f, 1.04f, 0.7f, 1, 120, 600, 0, 5);
        else if (dry) grains(2500, 6000, 2.5f, 0.9f, 1.04f, 1.2f, 1, 140, 600, 0, 8);
        else grains(1500, 4000, 3, 0.9f, 1.04f, 2, 1, 120, 480, 0, 10);
        break;
    /* creatures */
    case SFX_MOB_HURT:    grains(700, 1300, 5.5f, 0.2f, 1.02f, 10, 0.9f, 180, 1800, 0, 5); BND(700, 500, 80, 1200, 0); break;   /* a yelp: the growl's throat, high and short (no caller since the Gloom went) */
    case SFX_GROWL:                                      /* a throat: uneven pulses at 75 Hz, each rings the mouth at its own pitch (rough), the breath under it */
        end_log2 = -2.5f;
        grains(500, 1100, 13.3f, 0.15f, 1.004f, 20, 0.9f, 600, 2200, 0, 150); vx(W_BAND, 0.5f, 640, 500, 600, 1100, 0, 150);
        break;
    /* a wild one's calls: cur.open is its land (sfx_voice), 0 a wet forest's, purer, 1 open ground's, buzzier (Morton 1975) */
    case SFX_OINK: {                                     /* two nasal grunts: pulses at 125 Hz through the snout, more ragged in the open */
        float sp = 0.08f + 0.3f * cur.open, k = exp2_fast(-0.5f * log2_fast(cur.pitch));   /* k: a higher grunt pulses faster, so more of it */
        grains(450, 900, 8, sp, 1.03f, 16, 0.95f, 120, (int)(1700 * k), 0, 10); grains(420, 850, 8.5f, sp, 1.03f, 16, 0.95f, 110, (int)(1400 * k), 140, 10);
        if (cur.open < 0.5f) { SIN(520, 450, 110, (int)(200 * k), 0); SIN(500, 430, 100, (int)(160 * k), 140); }   /* in a forest the snout's ring carries */
        break;
    }
    case SFX_SQUEAK:                                     /* a small throat: near-pure; in the open a rasp on it */
        SIN(1500, 2200, 70, 1100, 0); SIN(1800, 2400, 60, 900, 90);
        if (cur.open > 0.5f) { GRT(3200, 4200, 60, (int)(900 * cur.open), 0); GRT(3600, 4600, 50, (int)(700 * cur.open), 90); }
        break;
    case SFX_YIP:                                        /* a fox's bark: two hoarse yaps, each falling (red foxes bark in a series, most in winter's nights) */
        for (int i = 0; i < 2; i++) {
            int d = i * 260;
            vx(cur.open > 0.5f ? W_PULSE : W_TRI, 0.25f, 760, 520, 120, cur.open > 0.5f ? 800 : 1300, d, 6);   /* a pulse is the buzzier, and louder */
            BND(1500, 1000, 100, 500 + (int)(300 * cur.open), d);
            if (cur.open > 0.5f) GRT(2400, 1600, 70, (int)(400 * cur.open), d);
        }
        break;
    case SFX_WINGS:                                      /* a bird up off the ground: a whirr of wing beats, about 18 a second, slowing as it climbs, and the air they push */
        grains(350, 2400, 55, 0.2f, 1.06f, 18, 0.8f, 520, 5000, 0, 2);
        vx(W_GRIT, 0.5f, 1400, 700, 380, 700, 0, 20);
        break;
    case SFX_SCOLD:                                      /* a bird scolding a hunter: six harsh notes, 11 a second, broadband (mobbing calls are, so any ear can place them) */
        for (int i = 0; i < 6; i++) { vx(W_GRIT, 0.5f, 4200, 3000, 40, 900, i * 90, 3); vx(W_PULSE, 0.3f, 3400, 2900, 35, 500, i * 90, 3); }
        break;
    /* fishing: a drop's sound is the bubble it traps, ringing as it rises (a rising sine: Minnaert; Phillips 2018) */
    case SFX_PLIP:        SIN(1100, 2000, 40, 1500, 0); break;   /* a rise, a nibble: a small mouth at the top, a small bubble */
    case SFX_PLUNK:       SIN(380, 720, 110, 2400, 0); BND(800, 450, 90, 1000, 0); break;   /* the take: the bob pulled under, a big one */
    case SFX_REEL:        for (int i = 0; i < 3; i++) GRT(3800, 3400, 6, 900, i * 40); break;   /* a reel's ratchet: clicks, 25 a second */
    case SFX_CAST:        BND(700, 2200, 280, 1100, 0); break;   /* the rod's swish */
    case SFX_SNAP:        GRT(6500, 3500, 20, 1500, 0); SIN(900, 380, 70, 900, 0); break;   /* the line breaks: a crack, its whip */
    case SFX_VANISH:      P12(620, 300, 300, 1400, 0); vx(W_GRIT, 0.5f, 3000, 800, 320, 900, 0, 30); break;
    case SFX_BOOP:        P50(nt(FIFTH, 1), nt(OCT, 1), 70, 1200, 0); break;   /* a pet: a rising fourth in the key */
    case SFX_HOOT:                                       /* an owl: a soft near-sine about 480 Hz, held, falling a little, "hoo ... hu-hooo", breath in it */
        end_log2 = -3.3f;                                /* held: -20 dB over the note, not a pluck's -50 */
        vx(W_SINE, 0.5f, 490, 470, 260, 3000, 0, 50); vx(W_SINE, 0.5f, 500, 490, 110, 2400, 650, 30);
        vx(W_SINE, 0.5f, 505, 470, 650, 3000, 800, 60); BND(900, 700, 600, 300, 800);
        break;
    /* alarms: in the key, still not happy */
    case SFX_HURT:        P25(nt(FIFTH, 1), nt(0, 1), 200, 2000, 0); BND(1000, 600, 60, 1300, 0); break;
    case SFX_TOOL_BREAK:  GRT(3200, 1600, 240, 1100, 0); P25(nt(THIRD, 1), nt(-2, 1), 220, 1900, 20); break;
    case SFX_DEATH:                                      /* a soft falling phrase that comes to rest on the tonic */
        TRI(nt(FIFTH, 1), nt(FIFTH, 1), 360, 3600, 0); TRI(nt(THIRD, 1), nt(THIRD, 1), 360, 3600, 300);
        TRI(nt(1, 1), nt(1, 1), 360, 3400, 600); TRI(nt(0, 1), nt(0, 1), 1200, 3400, 900);
        TRI(nt(0, 0), nt(0, 0), 1400, 1800, 900);
        break;
    /* the interface: ticks and small intervals in the key */
    case SFX_CLICK:       TRI(nt(0, 2), nt(0, 2), 18, 900, 0); break;   /* a tick, not a buzz: menus hear it most */
    case SFX_OK:          TRI(nt(FIFTH, 1), nt(FIFTH, 1), 40, 1100, 0); TRI(nt(OCT, 1), nt(OCT, 1), 70, 1100, 40); break;
    case SFX_BACK:        TRI(nt(FIFTH, 1), nt(FIFTH, 1), 35, 1000, 0); TRI(nt(0, 1), nt(0, 1), 60, 1000, 35); break;
    case SFX_NO:          P12(nt(0, 1), nt(0, 1), 50, 1300, 0); P12(nt(0, 1), nt(0, 1), 70, 1300, 110); break;
    case SFX_BELL:                                       /* a small bell: sine partials, the high ones die first (hum, prime, third, fifth, nominal) */
        SIN(nt(0, 1), nt(0, 1), 600, 900, 0); SIN(nt(0, 2), nt(0, 2), 450, 2200, 0); SIN(nt(THIRD, 2), nt(THIRD, 2), 300, 900, 0);
        SIN(nt(FIFTH, 2), nt(FIFTH, 2), 220, 600, 0); SIN(nt(0, 3), nt(0, 3), 160, 900, 0);
        break;   /* iron near: climbs as it nears */
    case SFX_BELL_GEM:                                   /* two small bells, the second an octave up */
        SIN(nt(0, 1), nt(0, 1), 500, 800, 0); SIN(nt(0, 2), nt(0, 2), 380, 2200, 0); SIN(nt(0, 3), nt(0, 3), 160, 900, 0);
        SIN(nt(OCT, 2), nt(OCT, 2), 420, 2000, 90); SIN(nt(OCT + THIRD, 2), nt(OCT + THIRD, 2), 260, 800, 90);
        break;
    /* rewards: chord tones, arpeggios; the music steps aside for the long ones */
    case SFX_PICKUP:      P25(nt(0, 1), nt(2, 1), 60, 1100, 0); break;   /* a run climbs the scale */
    case SFX_CRAFT:       P25(nt(0, 1), nt(0, 1), 60, 1300, 0); P25(nt(FIFTH, 1), nt(FIFTH, 1), 120, 1300, 60); BND(1200, 900, 40, 1000, 0); break;
    case SFX_CHEST:       BND(380, 560, 120, 1800, 0); TRI(nt(THIRD, 1), nt(THIRD, 1), 220, 2600, 120); TRI(nt(OCT, 1), nt(OCT, 1), 300, 2400, 200); break;
    case SFX_ORE:         TRI(nt(FIFTH, 2), nt(OCT, 2), 160, 2000, 60); break;   /* an ore: a glint */
    case SFX_ORE_GEM:     TRI(nt(FIFTH, 2), nt(FIFTH, 2), 90, 2400, 60); TRI(nt(OCT, 2), nt(OCT, 2), 90, 2400, 140); TRI(nt(OCT + THIRD, 2), nt(OCT + THIRD, 2), 260, 2200, 220); break;
    case SFX_LOVE:        TRI(nt(THIRD, 1), nt(FIFTH, 1), 160, 3200, 0); TRI(nt(FIFTH, 1), nt(OCT, 1), 240, 3200, 150); break;
    case SFX_GOAL:
        TRI(nt(0, 1), nt(0, 1), 260, 4400, 0); TRI(nt(THIRD, 1), nt(THIRD, 1), 260, 4400, 120);
        TRI(nt(FIFTH, 1), nt(FIFTH, 1), 260, 4400, 240); TRI(nt(OCT, 1), nt(OCT, 1), 700, 4400, 360);
        TRI(nt(0, 0), nt(0, 0), 900, 2200, 360);
        break;
    case SFX_ALBUM:
        TRI(nt(0, 2), nt(0, 2), 160, 3400, 0); TRI(nt(THIRD, 2), nt(THIRD, 2), 160, 3400, 80);
        TRI(nt(FIFTH, 2), nt(FIFTH, 2), 160, 3400, 160); TRI(nt(OCT, 2), nt(OCT, 2), 450, 3000, 240);
        break;
    case SFX_WONDER:                                     /* a wonder in sight: an open call in fifths */
        TRI(nt(0, 1), nt(0, 1), 300, 3800, 0); TRI(nt(FIFTH, 1), nt(FIFTH, 1), 300, 3800, 160);
        TRI(nt(OCT, 1), nt(OCT, 1), 340, 3800, 320); TRI(nt(OCT + FIFTH, 1), nt(OCT + FIFTH, 1), 900, 3200, 480);
        break;
    case SFX_LIGHT:                                      /* an old light lit: the tonic chord rings, a shimmer climbs over it */
        TRI(nt(0, 1), nt(0, 1), 1100, 3800, 0); TRI(nt(THIRD, 1), nt(THIRD, 1), 1100, 3400, 60);
        TRI(nt(FIFTH, 1), nt(FIFTH, 1), 1100, 3400, 120); TRI(nt(OCT, 1), nt(OCT + FIFTH, 1), 800, 2600, 300);
        P25(nt(0, 0), nt(0, 0), 700, 1000, 0); vx(W_GRIT, 0.5f, 6000, 9000, 500, 600, 200, 150);
        break;
    case SFX_TRAVEL:                                     /* travel by light: a rising shimmer, then the chord as you arrive */
        vx(W_GRIT, 0.5f, 3000, 9000, 900, 700, 0, 500); TRI(nt(0, 1), nt(OCT, 1), 900, 1800, 0);
        TRI(nt(0, 1), nt(0, 1), 700, 2800, 1000); TRI(nt(FIFTH, 1), nt(FIFTH, 1), 700, 2400, 1060); TRI(nt(OCT, 1), nt(OCT, 1), 800, 2200, 1120);
        break;
    case SFX_STAR:                                       /* a star falls: a gliss down two octaves to the tonic, a far shimmer */
        TRI(nt(0, 3), nt(0, 1), 900, 1800, 0); vx(W_GRIT, 0.5f, 7000, 3000, 500, 400, 100, 100);
        break;
    /* the ambience: soft, now and then */
    case SFX_BIRD: {                                     /* a bird of the place (sfx_song: cur.open its song), else one of the first three songs */
        int k = cur.open == 0.5f ? (int)(rndf() * 3.0f) : (int)(cur.open * 15.0f + 0.5f);
        if (k == SONG_COO) { SIN(640, 600, 380, 1300, 0); SIN(600, 560, 520, 1300, 520); break; }   /* a dove: two low, soft coos */
        if (k == SONG_DRUM) { grains(700, 1000, 50, 0.05f, 1.0f, 25, 1.0f, 900, 6000, 0, 1); break; }   /* a woodpecker's drum on dead wood, 20 strokes a second */
        if (k == SONG_LARK) { grains(2600, 5200, 45, 0.5f, 1.0f, 35, 1.15f, 2600, 2800, 0, 200); break; }   /* a lark over open land: a long, high warble */
        if (k == SONG_CROAK) { P25(420, 380, 230, 1450, 0); P25(400, 360, 260, 1450, 330); break; }   /* a crow: two harsh caws */
        if (k == SONG_FEEBEE) { SIN(4100, 4100, 280, 850, 0); SIN(3400, 3350, 380, 850, 360); break; }   /* a tit of the cold woods: fee-bee, a step down */
        /* the songbirds: pure (the syrinx), fast sweeps, then a trill */
        if (k == 0) { SIN(2900, 3600, 120, 900, 0); SIN(4200, 2600, 60, 800, 160); grains(3000, 3400, 52, 0.05f, 0.97f, 35, 0.75f, 650, 800, 260, 1); }
        else if (k == 1) { SIN(2900, 1900, 60, 900, 0); SIN(2900, 1900, 60, 900, 130); SIN(2100, 2600, 200, 800, 260); }   /* a low flute (a blackbird's band, under the sweeper's) */
        else grains(3600, 4200, 40, 0.1f, 0.985f, 28, 0.7f, 900, 3600, 0, 1);   /* as loud as the other two (it was 15 dB under) */
        break;
    }
    case SFX_CRICKET:                                    /* one field cricket, not tuned to the key: soft chirps swelling in and fading out */
        cricket(3900, 30, cur.open == 0.5f ? 2.8f : cur.open * 4.0f, 0.0f, 360, 4000, 0, 2000);   /* cur.open: its chirps a second / 4 (ambience_tick) */
        break;
    case SFX_FROG: {                                     /* a frog's call by its land (cur.open, ambience_tick): pulses of a tone, as frogs call */
        int v = cur.open < 0.35f ? 0 : cur.open < 0.65f ? 1 : 2;
        if (v == 0) { cricket(560, 28, 1.6f, 0.0f, 900, 1100, 0, 40); }   /* a common frog of the plain or the cold: a low purring croak, two or so */
        else if (v == 1) cricket(1600, 45, 0.33f, 0.0f, 520, 2400, 0, 120);   /* a toad of the dry land: one long trill */
        else cricket(2200, 70, 4.5f, 0.0f, 700, 1500, 0, 30);   /* a tree frog of the wet land: a fast crek-crek-crek */
        break;
    }
    case SFX_HERON:                                      /* a grey heron's "fraank": a grit onset ("fr"), then one rough, falling note ~0.4 s, a thin pulse (rich in harmonics) through a nasal band, noise in it */
        end_log2 = -2.5f;                                /* held, like a throat's call: -15 dB over the note, not a pluck's -50 */
        vx(W_GRIT, 0.5f, 2600, 1800, 60, 900, 0, 8);
        vx(W_PULSE, 0.125f, 640, 400, 400, 2200, 30, 25); BND(1900, 1200, 380, 1500, 30); GRT(3000, 2000, 300, 450, 40);
        break;
    case SFX_BAT: {                                      /* what an ear gets near bats: faint high social ticks (a down-sweep from ~9 kHz) and a soft flutter of wings; cur.open: 1 at a roost, more of both */
        int m = cur.open > 0.5f ? 5 : 3;
        for (int i = 0; i < m; i++) { SIN(9200, 6600, 14, 1100, i * 85 + (i & 1) * 30); if (i < 3) BND(520, 380, 55, 500, i * 85 + 20); }
        if (m > 3) BND(480, 360, 60, 500, 340);
        break;
    }
    case SFX_DRIP:                                       /* a drop into a pool: the bubble it traps rings, rising (Minnaert), and a tick of the hit; the cave's echo is its tail */
        SIN(1500, 2500, 55, 2400, 0); GRT(5000, 3000, 6, 700, 0); SIN(2300, 3300, 30, 500, 70);
        break;
    case SFX_CAVECRIK:                                   /* a cricket's chirps from the dark (true crickets stridulate at 2-8 kHz, ~5: a pure tone pulsed ~30 a second), three or so */
        cricket(4300, 30, 2.2f, 0.0f, 360, 1500, 0, 150);
        break;
#ifdef LK_HOTEL
    case SFX_H_CARPET:                                   /* a foot on carpet: a dull pad, the pile's fibres brushing, nothing rings */
        BND(480, 300, 70, 1800, 0); grains(900, 2200, 5, 0.9f, 1.05f, 3, 1, 70, 400, 4, 2);
        break;
    case SFX_H_HUM:                                      /* the building's mains hum, held like rain: a tone and a second just off it (they beat), a buzz over it; it never begins or ends */
        end_log2 = -2.0f;
        { float f = (float)hotel_hum_hz(hotel_floor());
          vx(W_SINE, 0.5f, f, f, 3000, 800, 0, 1500); vx(W_SINE, 0.5f, f * 1.012f, f * 1.012f, 3000, 650, 0, 1500);
          vx(W_TRI, 0.5f, f * 2.0f, f * 2.0f, 3000, 300, 0, 1500); }
        break;
    case SFX_H_DOOR:                                     /* a hotel door: the panel's knock, the latch */
        BND(700, 420, 70, 2400, 0); wood(280, 160, 1500, 0); SIN(1800, 1700, 18, 800, 90); GRT(4500, 3000, 6, 500, 90);
        break;
    case SFX_H_WEDGE:                                    /* the wedge driven in under a door: a hard knock, wood on wood, it bites */
        BND(900, 560, 120, 2800, 0); wood(380, 200, 1800, 0); GRT(3000, 1500, 8, 900, 0); BND(900, 600, 50, 1400, 110);
        break;
    case SFX_H_BELL:                                     /* the bell: a clear tone that carries (its law is sound): a sharp strike, a long ring of five partials */
        GRT(5200, 3000, 8, 900, 0);
        SIN(262, 262, 1300, 700, 0); SIN(523, 523, 1200, 2200, 0); SIN(628, 628, 800, 1000, 0); SIN(784, 784, 600, 800, 0); SIN(1046, 1046, 450, 900, 0);
        break;
    case SFX_H_GLINT:                                    /* the mirror: a flick of glass, two high rings */
        GRT(6000, 4000, 5, 700, 0); SIN(2600, 2600, 120, 1400, 0); SIN(3300, 3300, 170, 1000, 140);
        break;
    case SFX_H_FLASK:                                    /* the flask: a cork's pop, then a soft bubbling */
        BND(900, 500, 40, 2000, 0); SIN(420, 640, 70, 1600, 20); SIN(380, 560, 60, 1000, 130); SIN(450, 700, 55, 700, 230);
        break;
    case SFX_H_WARM:                                     /* the warmer: a breath of heat, a pipe ticking as it expands */
        GRT(2500, 1500, 6, 700, 0); SIN(900, 850, 60, 1200, 0); SIN(760, 720, 60, 1000, 220); BND(500, 400, 300, 600, 0);
        break;
    case SFX_H_LAMP:                                     /* a lamp of the wrong colour: a thin hum that is not the building's, two tones beating, a buzz at the top */
        end_log2 = -2.0f;
        vx(W_SINE, 0.5f, 1180, 1180, 1800, 500, 0, 400); vx(W_SINE, 0.5f, 1241, 1241, 1800, 450, 0, 400); vx(W_TRI, 0.5f, 2420, 2420, 1800, 150, 0, 400);
        break;
    case SFX_H_CLOCK:                                    /* a clock that runs too fast: six dry ticks in under a second */
        for (int i = 0; i < 6; i++) { GRT(3500, 2500, 4, 1000, i * 130); SIN(1700, 1500, 12, 500, i * 130); }
        break;
    case SFX_H_LOCKER:                                   /* the locker: a warm hum that swells and fades, a tone and a fifth-ish partner just off it (they beat), a bright thread over it */
        end_log2 = -2.0f;
        vx(W_SINE, 0.5f, 392, 392, 1300, 700, 0, 500); vx(W_SINE, 0.5f, 397, 397, 1300, 650, 0, 500); vx(W_SINE, 0.5f, 588, 588, 1300, 250, 120, 500);
        break;
    case SFX_H_PLATE:                                    /* a brass plate pressed in the floor: a dull click down, a short ring of metal under it */
        BND(420, 260, 60, 2000, 0); SIN(1180, 1150, 160, 1100, 10); SIN(1770, 1740, 90, 600, 10); GRT(3600, 2400, 5, 800, 0);
        break;
    case SFX_H_GATE:                                     /* a heavy iron gate on its track: a long low rumble, a rattle of bars, the bolt's clank at the end */
        BND(420, 300, 520, 2000, 0); grains(900, 2400, 14, 0.9f, 1.05f, 4, 1, 400, 380, 0, 30); BND(700, 400, 110, 2600, 480); SIN(330, 310, 220, 1500, 480); GRT(2800, 1800, 8, 1400, 480);
        break;
    case SFX_H_DOWN:                                     /* a friend caught: a body on the floor, a soft thud and a breath going out */
        BND(700, 420, 140, 2400, 0); SIN(340, 260, 140, 1500, 0); BND(1100, 700, 260, 900, 40);
        break;
    case SFX_H_UP:                                       /* a friend up again: two rising notes, a breath in */
        SIN(392, 392, 220, 1000, 0); SIN(587, 587, 360, 1100, 150); BND(1400, 2400, 220, 400, 0);
        break;
    case SFX_H_PAIR:                                     /* a creature that fled two lights: two glassy rings together, a fifth apart, and a scrape of retreat */
        SIN(1760, 1750, 260, 900, 0); SIN(2637, 2620, 260, 800, 0); GRT(5200, 3200, 6, 500, 0); BND(600, 300, 200, 500, 120);
        break;
    case SFX_H_LURE:                                     /* a decoy kept alive by a friend standing by it: a low soft tone that breathes, two beating partials */
        vx(W_SINE, 0.5f, 523, 523, 700, 500, 0, 300); vx(W_SINE, 0.5f, 529, 529, 700, 450, 0, 300); BND(800, 600, 200, 250, 100);
        break;
#endif
    case SFX_HOLLOW:                                     /* air across a mouth: a breath swelling and fading with a faint pipe tone in the key's tonic */
        end_log2 = -2.0f;
        gust(320, 480, 300, 2600, 900, 0, 900); vx(W_SINE, 0.5f, nt(0, 1), nt(0, 1), 2400, 500, 100, 900);
        break;
    case SFX_LAP:                                        /* a wave on the shore: a slow swell of wash (up 1 s, down 1.5 s), foam hissing at its crest, the foam's fine bubbles */
        vx(W_BAND, 0.5f, 700, 1100, 2600, 1200, 0, 1000); vx(W_BAND, 0.5f, 3500, 2500, 1600, 500, 900, 300);
        grains(2500, 5500, 8, 0.9f, 1.0f, 5, 1.3f, 1500, 400, 1000, 200);
        break;
    case SFX_STREAM:                                     /* running water, held like rain: a babble of bubbles (smaller and higher where shallow, denser where fast) over a turbulent rush */
        end_log2 = -2.0f;
        grains(1400 - 700 * wd, 4200 - 1800 * wd, 3.5f - 2 * ws, 0.9f, 1.0f, 6, 1.35f, 3000, 700 + (int)(500 * ws), 0, 1500);
        gust(700 - 250 * wd, 1300 - 450 * wd, 120, 3000, 400 + (int)(900 * ws), 0, 1500);
        break;
    case SFX_WIND_FAR:    gust(450, 700, 400, 1800, 1200, 0, 600); vx(W_SINE, 0.5f, 900, 1050, 1200, 150, 300, 500); break;   /* far wind: slow gusts, a faint whistle through a gap */
    case SFX_THUNDER:     GRT(6000, 6000, 70, 3200, 0); GRT(4500, 4500, 110, 2200, 230); grains(300, 2400, 5, 0.9f, 1.15f, 25, 1.0f, 1200, 2000, 0, 10); gust(1100, 350, 450, 5000, 3600, 40, 30); gust(650, 260, 700, 5200, 2800, 450, 300); gust(520, 250, 900, 4600, 1400, 1500, 800); break;   /* after the synthesis literature: a multi-strike crack (short bright noise, twice), crackle, then low-passed noise whose cutoff closes as it dies, its gain undulating in swells, an afterimage late */
    case SFX_ROOF:        end_log2 = -2.0f; vx(W_GRIT, 0.5f, 4500, 4500, 3000, 560, 0, 1500); grains(900, 3200, 6, 0.9f, 1.0f, 7, 1.0f, 3000, 900, 0, 1500); break;   /* rain heard through a roof: rain's own recipe (white hiss, fine patter, held, cast over cast) but dulled, lower and sparser */
    case SFX_RAIN:        end_log2 = -2.0f; vx(W_GRIT, 0.5f, 14000, 14000, 3000, 560, 0, 1500); grains(2500, 7500, 2.5f, 0.9f, 1.0f, 4, 1.0f, 3000, 900, 0, 1500); break;   /* rain, held: a steady hiss of many drops and a dense fine patter; each cast fades in as the last fades out, so it never lets up */
    case SFX_MOOD:                                       /* the cave's breath: a low thin tonic sinking a step, air under it */
        vx(W_PULSE, 0.125f, nt(0, 1), nt(-1, 1), 1800, 1100, 0, 500); vx(W_BAND, 0.5f, 760, 480, 1300, 900, 200, 450);
        break;
    /* the light turns: three soft notes in the new key, falling at dusk, rising at dawn */
    case SFX_DUSK:        TRI(nt(OCT, 1), nt(OCT, 1), 900, 2200, 0); TRI(nt(FIFTH, 1), nt(FIFTH, 1), 900, 2200, 500); TRI(nt(THIRD, 1), nt(THIRD, 1), 1600, 2000, 1000); break;
    case SFX_DAWN:        TRI(nt(0, 1), nt(0, 1), 900, 2200, 0); TRI(nt(THIRD, 1), nt(THIRD, 1), 900, 2200, 400); TRI(nt(FIFTH, 1), nt(FIFTH, 1), 1600, 2200, 800); break;
    }
    end_log2 = END_LOG2;
}

/* ---------- the mix ---------- */
static uint8_t duck_on;
static float fade_t = 1.0f, fade_g = 1.0f;         /* the whole mix follows the screen's fade (audio_fade): out and in with the picture */
static float duck_g = 1.0f;                        /* the music's gain: -9 dB under a jingle, back in about 0.6 s */
static float dc_x1, dc_y1, lim_env;
static uint32_t aclock;                            /* samples made since boot: the sequencer's clock */

/* the echo of the space: one line at a quarter of the rate, dark in the feedback, shared by music and world */
#define EL 1024
enum { SP_OPEN, SP_ROOM, SP_CAVE };
static int16_t eb[EL];
static uint16_t ew, e_len = 300, e_len_to = 300;
static uint8_t e_ph, e_slow;
static float e_acc, e_prev, e_cur, e_lp, e_fb = 0.10f, e_fb_to = 0.10f, e_wet = 0.25f, e_wet_to = 0.25f;
static int32_t e_tail;
static const uint16_t space_len[3] = {300, 330, 800};   /* 55, 60 and 145 ms: the open air has no wall to answer */
static const float space_fb[3] = {0.10f, 0.30f, 0.60f}, space_wet[3] = {0.25f, 1.0f, 1.7f};   /* a cave rings, and long */
static uint8_t space;

void audio_space(int sp)
{
    if (sp < 0 || sp > 2) return;
    space = (uint8_t)sp;
    e_len_to = space_len[sp]; e_fb_to = space_fb[sp]; e_wet_to = space_wet[sp];
    if (!e_tail) { e_len = e_len_to; e_fb = e_fb_to; e_wet = e_wet_to; }    /* quiet: change at once */
}

static float echo(float in)
{
    e_acc += in * e_wet;
    if (++e_ph == 4) {
        e_ph = 0;
        float d = (float)eb[(uint16_t)(ew - e_len) & (EL - 1)];
        e_lp += (d - e_lp) * 0.55f;
        float w = e_acc * 0.25f + e_lp * e_fb;
        eb[ew] = (int16_t)(w > 32767.0f ? 32767.0f : w < -32767.0f ? -32767.0f : w);
        ew = (uint16_t)((ew + 1) & (EL - 1));
        e_acc = 0;
        e_prev = e_cur; e_cur = d;
        if (++e_slow >= 128) {                           /* the space changes slowly while it rings (no warble) */
            e_slow = 0;
            if (e_len < e_len_to) e_len++; else if (e_len > e_len_to) e_len--;
        }
        e_fb += (e_fb_to - e_fb) * 0.002f;
        e_wet += (e_wet_to - e_wet) * 0.002f;
    }
    return e_prev + (e_cur - e_prev) * (float)e_ph * 0.25f;
}

/* ---------- the composer ----------
 * A piece is a form of two-bar phrases in 4/4: A (a question: ends on the second or the fifth), A' (its answer:
 * the same first bar, ending on the tonic), B (a contrast: higher, ending on the fifth), and A'' to close;
 * a quarter of them open with the theme instead (T B T'). Rhythms come from handwritten one-bar cells (eighths;
 * the last of a phrase long). Pitches move mostly by step (Huron: 2 semitones on average in folk melody),
 * rise in a phrase's first half and fall in its second, and turn back after a leap. A bass under each bar.
 * Tempo by season (spring 76, summer 84, autumn 72, winter 66), night 63, a tense night 56. */
typedef struct { int8_t idx; uint8_t dur; } note_t;
typedef struct { uint8_t at, n1, n; } phr_t;
#define MAXN 48
#define MAXB 24
static note_t mel[MAXN], bass[MAXB];
static phr_t PH[6];
static uint8_t nmel, nbass, nphr, imel, ibass, p_voice;
static uint16_t pos_mel, pos_bass;
static uint32_t p_t0, p_end, next_piece = 20u * AUDIO_HZ, mrng = 12345u;
static float p_eighth, p_vol;
static int8_t p_tonic, lo, hi, last_move;
static bool p_on, p_night, p_cut, was_title;

static int mr(int n) { mrng = mrng * 1103515245u + 12345u; return (int)((mrng >> 16) % (uint32_t)n); }
static float mf(void) { return (float)mr(10000) * 0.0001f; }

static const int8_t THEME_IDX[7] = {2, 3, 4, 3, 2, 1, 0};   /* the theme: E G A G | E D C by day */
static const uint8_t THEME_DUR[7] = {2, 2, 3, 1, 2, 2, 4};
static const uint8_t CELL_GO[8][6] = {{2, 2, 2, 2}, {3, 1, 2, 2}, {2, 1, 1, 2, 2}, {4, 2, 2}, {2, 2, 3, 1}, {1, 1, 2, 2, 2}, {3, 1, 3, 1}, {2, 4, 2}};
static const uint8_t CELL_END[6][5] = {{2, 2, 4}, {3, 1, 4}, {2, 6}, {1, 1, 2, 4}, {4, 4}, {2, 1, 1, 4}};
static const uint8_t CELL_SLOW[4][6] = {{4, 4}, {6, 2}, {4, 2, 2}, {8}};
static const uint8_t CELL_SLOW_END[3][5] = {{8}, {2, 6}, {4, 4}};
enum { F_ASK, F_ANS, F_B, F_B2 };
static const int8_t BASS_ROOT[4][4] = {{0, 0, 3, 3}, {0, 0, 3, 0}, {4, 4, 3, 3}, {4, 4, 1, 3}};   /* per half bar */

static int next_pitch(int prev, int j, int m, int target)
{
    int left = m - 1 - j;
    if (left == 0) return target;
    if (left == 1) {                                     /* the cadence: approach the goal by step */
        int p = target + (prev > target ? 1 : prev < target ? -1 : (mr(2) ? 1 : -1));
        if (last_move >= 3 && p >= prev) p = target - 1;     /* after a leap the approach turns back */
        if (last_move <= -3 && p <= prev) p = target + 1;
        return p > hi ? target - 1 : p < lo ? target + 1 : p;
    }
    int reach = 2 * left - 1;                            /* from here the goal by steps of at most 2, the last by step */
    if (last_move >= 3 || last_move <= -3) {             /* after a leap, a step back */
        int p = prev + (last_move > 0 ? -1 : 1);
        if (p - target <= reach && target - p <= reach) return p;
    }
    float up = j * 2 < m ? 0.65f : 0.35f;                /* the arch */
    if (prev >= hi - 1) up -= 0.3f;
    if (prev <= lo + 1) up += 0.3f;                      /* regression to the middle */
    float r = mf();
    int size = r < 0.12f ? 0 : r < 0.72f ? 1 : r < 0.94f ? 2 : 3 + mr(2);
    int p = prev + (mf() < up ? size : -size);
    if (p > hi || p < lo) p = 2 * prev - p;
    if (size >= 3) {                                     /* a leap only with room to step back and still arrive */
        int back = p + (p > prev ? -1 : 1);
        if (left < 3 || back - target > reach - 2 || target - back > reach - 2) p = prev + (p > prev ? 2 : -2);
        if (p > hi || p < lo) p = 2 * prev - p;
    }
    if (p > target + reach) p = target + reach;
    if (p < target - reach) p = target - reach;
    return p;
}

/* A phrase into mel[]: bar 1 from cell g or copied from phrase src, bar 2 from cell e (NULL: copy all of src). */
static void build(int src, const uint8_t *g, const uint8_t *e, int start, int target)
{
    phr_t *ph = &PH[nphr++];
    uint8_t d[12];
    int m = 0, n1;
    ph->at = nmel;
    if (src >= 0 && !e) {
        for (int i = 0; i < PH[src].n; i++) mel[nmel++] = mel[PH[src].at + i];
        ph->n1 = PH[src].n1; ph->n = PH[src].n;
        return;
    }
    if (src >= 0) { n1 = PH[src].n1; for (int i = 0; i < n1; i++) d[m++] = mel[PH[src].at + i].dur; }
    else { for (int i = 0; i < 6 && g[i]; i++) d[m++] = g[i]; n1 = m; }
    for (int i = 0; i < 5 && e[i]; i++) d[m++] = e[i];
    ph->n1 = (uint8_t)n1; ph->n = (uint8_t)m;
    int fixed = src >= 0 ? mel[PH[src].at + n1 - 1].idx : start, t0 = target;
    for (int k = -5; k <= 5; k += 10)                    /* the goal in the nearer octave (a tonic is a tonic) */
        if (t0 + k >= lo && t0 + k <= hi && (t0 + k - fixed) * (t0 + k - fixed) < (target - fixed) * (target - fixed)) target = t0 + k;
    for (int need = ((fixed > target ? fixed - target : target - fixed) + 2) / 2; src >= 0 && m - n1 < need && m < 12;) {
        int j = n1;                                      /* too few notes to arrive by step: split the longest new one */
        for (int i = n1; i < m - 1; i++) if (d[i] > d[j]) j = i;
        if (d[j] < 2) break;
        for (int i = m; i > j; i--) d[i] = d[i - 1];
        d[j + 1] = d[j] / 2; d[j] -= d[j + 1]; m++;
    }
    ph->n = (uint8_t)m;
    if (src < 0) {                                       /* a new phrase starts within reach of its goal by steps */
        int reach = 2 * (m - 1) - 1;
        if (start > target + reach) start = target + reach;
        if (start < target - reach) start = target - reach;
    }
    int prev = start;
    last_move = 0;
    for (int j = 0; j < m; j++) {
        int p = src >= 0 && j < n1 ? mel[PH[src].at + j].idx : j == 0 ? start : next_pitch(prev, j, m, target);
        if (j) last_move = (int8_t)(p - prev);
        mel[nmel++] = (note_t){(int8_t)p, d[j]};
        prev = p;
    }
}

static void build_theme(void)
{
    phr_t *ph = &PH[nphr++];
    ph->at = nmel; ph->n1 = 4; ph->n = 7;
    for (int i = 0; i < 7; i++) mel[nmel++] = (note_t){THEME_IDX[i], THEME_DUR[i]};
}

static void bass_for(int kind)
{
    for (int h = 0; h < 4; h++) {
        int8_t r = BASS_ROOT[kind][h];
        if (h && nbass && bass[nbass - 1].idx == r) bass[nbass - 1].dur += 4;
        else if (nbass < MAXB) bass[nbass++] = (note_t){r, 4};
    }
}

static uint32_t piece_len(void)                    /* in samples, to the end of the last ring */
{
    int e = 0;
    for (int i = 0; i < nmel; i++) e += mel[i].dur;
    return (uint32_t)((float)e * p_eighth) + (uint32_t)(1.6f * AUDIO_HZ);
}

static void compose(bool night, bool tense, bool theme_only)
{
    nmel = nbass = nphr = imel = ibass = 0;
    pos_mel = pos_bass = 0;
    key_for(night);
    p_night = night; p_cut = false;
    p_tonic = (int8_t)(key_tonic + 12);                  /* the melody: from C5 by day, A4 at night */
    static const uint8_t bpm_season[4] = {76, 84, 72, 66};
    int bpm = tense ? 56 : night ? 63 : bpm_season[m_season & 3];
    p_eighth = (float)AUDIO_HZ * 60.0f / (float)(bpm * 2);
    p_vol = tense ? 7900.0f : 9300.0f;
    lo = (int8_t)(tense ? -3 : -2); hi = (int8_t)(tense ? 3 : 7);
    int form = theme_only ? 0 : tense ? 2 + mr(2) : mr(100) < 25 ? 1 : 2 + mr(2);
    const uint8_t (*go)[6] = tense ? CELL_SLOW : CELL_GO, (*end)[5] = tense ? CELL_SLOW_END : CELL_END;
    int ngo = tense ? 4 : 8, nend = tense ? 3 : 6;
    if (form <= 1) {
        build_theme(); bass_for(F_ANS);
        if (form == 1) {
            build(-1, go[mr(ngo)], end[mr(nend)], 3 + mr(3), 3); bass_for(F_B);
            build(0, NULL, NULL, 0, 0); bass_for(F_ANS);
        }
    } else {
        static const int8_t starts[3] = {0, 2, 4};
        int ga = mr(ngo), gb = (ga + 1 + mr(ngo - 1)) % ngo, ea = mr(nend);
        build(-1, go[ga], end[ea], tense ? mr(2) * 2 - 1 : starts[mr(3)], mr(2) ? 1 : 3); bass_for(F_ASK);
        build(0, NULL, end[mr(nend)], 0, 0); bass_for(F_ANS);
        build(-1, go[gb], end[mr(nend)], tense ? 1 + mr(2) : 3 + mr(3), form == 3 ? 4 : 3); bass_for(F_B);
        if (form == 3) { build(2, NULL, end[mr(nend)], 0, 3); bass_for(F_B2); }
        if (mr(2)) build(1, NULL, NULL, 0, 0);           /* A'': the answer again, or a new second bar to the tonic */
        else build(0, NULL, end[mr(nend)], 0, 0);
        bass_for(F_ANS);
    }
    mel[nmel - 1].dur += 4;                              /* the last note held */
    bass[nbass - 1].dur += 4;
    p_voice = 0;
    p_on = true;
}

static void music_fade(void)                       /* the music's voices out in 20 ms, the piece over */
{
    for (int i = 0; i < NMUS; i++) {
        voice_t *v = &V[i];
        if (!v->n) continue;
        if (v->delay) { v->n = 0; continue; }
        if (v->att) { float x = (float)(v->att_n - v->att) * v->att_inv; v->amp *= x * (2.0f - x); v->att = 0; }
        if (v->n > 441) v->n = 441;
        v->k = 0.98135f;
    }
    p_on = false; nmel = nbass = 0;
}

static void start_piece(uint32_t at, bool night, bool tense, bool theme_only)
{
    music_fade();
    compose(night, tense, theme_only);
    p_t0 = at;
    p_end = at + piece_len();
}

static int32_t until_event(void)
{
    if (!p_on) return INT32_MAX;
    int32_t a = imel < nmel ? (int32_t)(p_t0 + (uint32_t)((float)pos_mel * p_eighth) - aclock) : INT32_MAX;
    int32_t b = ibass < nbass ? (int32_t)(p_t0 + (uint32_t)((float)pos_bass * p_eighth) - aclock) : INT32_MAX;
    return a < b ? a : b;
}

static void music_voice(voice_t *v, int wave, float duty, float hz, int n, float vol, int att)
{
    cur.pitch = 1.0f; cur.gain = level_gain(S.music); cur.send = 0.4f; cur.mus = 1; cur.pri = 5; cur.duck = 0; cur.pitched = 1;
    start(v, wave, duty, hz, hz, n, vol, 0, att);
    cur.mus = 0;
}

static void fire_events(void)
{
    while (p_on && imel < nmel && (int32_t)(p_t0 + (uint32_t)((float)pos_mel * p_eighth) - aclock) <= 0) {
        note_t *nn = &mel[imel];
        float ring = (float)nn->dur * p_eighth * 1.6f;
        if (ring < 0.6f * AUDIO_HZ) ring = 0.6f * AUDIO_HZ;
        if (imel + 2 < nmel) {                           /* gone before its voice plays again */
            float gap = (float)(nn->dur + mel[imel + 1].dur) * p_eighth - 0.01f * AUDIO_HZ;
            if (ring > gap) ring = gap;
        } else if (imel + 1 == nmel) ring = (float)nn->dur * p_eighth + 1.2f * AUDIO_HZ;
        float vol = p_vol * (0.94f + 0.12f * mf());
        if (pos_mel % 8 == 0) vol *= 1.12f;              /* the downbeat leans */
        if (imel + 1 == nmel) vol *= 0.92f;              /* the last note settles */
        music_voice(&V[p_voice], W_TRI, 0.5f, midi_hz((float)(p_tonic + deg_semi(nn->idx))), (int)ring, vol, MS(5));
        p_voice ^= 1;
        pos_mel += nn->dur; imel++;
    }
    while (p_on && ibass < nbass && (int32_t)(p_t0 + (uint32_t)((float)pos_bass * p_eighth) - aclock) <= 0) {
        note_t *nb = &bass[ibass];
        float ring = (float)nb->dur * p_eighth - 0.01f * AUDIO_HZ;
        if (ibass + 1 == nbass) ring += 1.0f * AUDIO_HZ;
        music_voice(&V[2], W_TRI, 0.5f, midi_hz((float)(p_tonic - 12 + deg_semi(nb->idx))), (int)ring, p_vol * 0.45f, MS(20));
        pos_bass += nb->dur; ibass++;
    }
}

/* Ends the piece at the end of the phrase playing (the light changed). */
static void cut_at_phrase(void)
{
    int k = 0;
    while (k < nphr - 1 && PH[k].at + PH[k].n <= (imel ? imel - 1 : 0)) k++;
    if (k == nphr - 1) { p_cut = true; return; }
    nmel = (uint8_t)(PH[k].at + PH[k].n);
    mel[nmel - 1].dur += 4;
    int end = 16 * (k + 1), at = 0;
    for (int i = 0; i < nbass; i++) {
        if (at + bass[i].dur >= end) { bass[i].dur = (uint8_t)(end - at + 4); nbass = (uint8_t)(i + 1); break; }
        at += bass[i].dur;
    }
    if (ibass > nbass) ibass = nbass;
    nphr = (uint8_t)(k + 1);
    p_end = p_t0 + piece_len();
    p_cut = true;
}

static uint8_t cue_wait, light_was = 2;            /* a dusk or dawn cue waiting for the piece to end; the last light seen */

void music_tick(bool night, int season)
{
#ifdef LK_HOTEL
    (void)night; (void)season;                           /* HOTEL has no music: silence is a choice */
    if (p_on) music_fade();
    return;
#endif
    m_season = (uint8_t)season;
    if (!S.music) { if (p_on) music_fade(); light_was = 2; cue_wait = 0; return; }
    if (in_world && light_was != 2 && night != light_was) cue_wait = night ? SFX_DUSK : SFX_DAWN;
    light_was = in_world ? night : 2;
    bool title = !in_world && scr == SC_TITLE;
    if (title && !was_title) start_piece(aclock + AUDIO_HZ * 3 / 2, false, false, true);   /* the title has its theme */
    was_title = title;
    if (p_on) {
        if (night != p_night && !p_cut) cut_at_phrase();
        if (imel >= nmel && ibass >= nbass && (int32_t)(aclock - p_end) >= 0) {
            p_on = false;
            bool tense = night && in_world && director_tension() > 6000;
            next_piece = aclock + (uint32_t)((40 + mr(81)) * (tense ? 2 : 1)) * AUDIO_HZ;
        }
        return;
    }
    key_for(night);                                      /* between pieces the key follows the moment */
    if (cue_wait) {
        sfx(cue_wait); cue_wait = 0;
        if ((int32_t)(next_piece - aclock) < 6 * AUDIO_HZ) next_piece = aclock + 6u * AUDIO_HZ;
    }
    if ((int32_t)(aclock - next_piece) < 0) return;
    start_piece(aclock + AUDIO_PER_FRAME, night, night && in_world && director_tension() > 6000, false);
}

/* A world opened again: the theme (the welcome, in sound); a piece a while after. */
void music_welcome(void)
{
#ifdef LK_HOTEL
    return;
#endif
    if (!S.music) return;
    start_piece(aclock, p_night, false, true);
}

int music_notes(int8_t *idx, uint8_t *dur, uint8_t *first, int max, int *tonic)   /* the piece composed (tests) */
{
    int n = nmel < max ? nmel : max;
    for (int i = 0; i < n; i++) { idx[i] = mel[i].idx; dur[i] = mel[i].dur; first[i] = 0; }
    for (int k = 0; k < nphr; k++) if (PH[k].at < n) first[PH[k].at] = 1;
    *tonic = p_tonic;
    return n;
}

int music_test_piece(bool night, bool tense, uint32_t seed)   /* compose one now (tests); its length in samples */
{
    mrng = seed;
    start_piece(aclock, night, tense, false);
    return (int)(p_end - aclock);
}

bool music_playing(void) { return p_on; }

/* ---------- sounds ---------- */
static void play(int id, float gain, float far)
{
    if (id < 0 || id >= NSFX || !(SND[id].cat == C_CUE ? S.music : S.sound)) { cur.pitch = 1.0f; cur.deg = 0; return; }
    const snd_t *d = &SND[id];
    cur.mus = 0; cur.pri = cat_pri[d->cat]; cur.duck = (d->flags & F_DUCK) != 0; cur.pitched = (d->flags & F_PITCHED) != 0;
    cur.gain = gain * cur.vgain * level_gain(d->cat == C_CUE ? S.music : S.sound) * db_gain((float)d->trim * 0.5f + SFX_DB);
    cur.send = cat_send[d->cat] + 0.35f * far;
    if (!cur.pitched) {                                  /* the world never says the same thing twice */
        cur.pitch *= exp2_fast((rndf() - 0.5f) * (3.0f / 12.0f));
        cur.gain *= 0.9f + 0.2f * rndf();
    }
    if (cur.duck) duck_on = 1;
    recipe(id);
    cur.pitch = 1.0f; cur.deg = 0; cur.duck = 0;
    gnd = 0; wq.depth = 0.25f; wq.speed = 0.4f; wq.under = 0;
}

void sfx(int id) { play(id, 1.0f, 0.0f); }

void sfx_pitch(int id, int semi)
{
    cur.pitch = exp2_fast((float)semi * (1.0f / 12.0f));
    play(id, 1.0f, 0.0f);
}

void sfx_degree(int id, int steps) { cur.deg = steps; play(id, 1.0f, 0.0f); }
void sfx_soft(int id, float gain) { play(id, gain, 0.0f); }
void sfx_thunder(float gain, int semi)   /* the storm's (storm.c): lower and softer the further off, always in the room's echo */
{
    cur.pitch = exp2_fast((float)semi * (1.0f / 12.0f));
    play(SFX_THUNDER, gain, 1.0f);
}

/* A sound from a place: full within 2 blocks, silent from 16 (Minecraft's linear fall-off), more echo when far. */
bool sfx_at(int id, float x, float y, float z)
{
    float dx = x - P.x, dy = y - (P.y + 1.0f), dz = z - P.z, d2 = dx * dx + dy * dy + dz * dz;
    fbits u = { d2 };
    u.i = 0x1FBD1DF5 + (u.i >> 1);                      /* sqrt: a first guess from the bits, two Newton steps */
    float d = d2 > 0.0f ? u.f : 0.0f;
    if (d > 0.0f) { d = 0.5f * (d + d2 / d); d = 0.5f * (d + d2 / d); }
    if (d >= 16.0f) return false;
    float g = d <= 2.0f ? 1.0f : (16.0f - d) * (1.0f / 14.0f);
    play(id, g, 1.0f - g);
    return true;
}

/* From a place, semi semitones off (a creature's mood in the same voice). */
void sfx_at_pitch(int id, int semi, float x, float y, float z)
{
    cur.pitch = exp2_fast((float)semi * (1.0f / 12.0f));
    sfx_at(id, x, y, z);
    cur.pitch = 1.0f;
}

/* A bird of the place: its song (SONG_*), the singer's own pitch. */
void sfx_song(int song, int semi, float x, float y, float z)
{
    cur.open = (float)song * (1.0f / 15.0f);
    sfx_at_pitch(SFX_BIRD, semi, x, y, z);
    cur.open = 0.5f;
}

/* A wild one's call: its body's pitch, its land's timbre (open 0..15). */
void sfx_voice(int id, int semi, int open, float x, float y, float z)
{
    cur.open = (float)open * (1.0f / 15.0f);
    cur.vgain = exp2_fast((float)semi * (-0.5f / 12.0f));   /* -3 dB an octave up: the ear (and K-weighting) hears the high louder */
    sfx_at_pitch(id, semi, x, y, z);
    cur.open = 0.5f; cur.vgain = 1.0f;
}

/* A block's own sound (dig, break, place) by what it is made of, and how the ground is there (sfx_ground). */
void sfx_ground(int g) { gnd = (uint8_t)g; }
void sfx_water(int depth, float speed, bool under)
{
    wq.depth = depth < 0 ? 0.0f : depth > 8 ? 1.0f : (float)depth * 0.125f;
    wq.speed = speed < 0 ? 0.0f : speed > 1 ? 1.0f : speed; wq.under = under;
}

enum { A_STONE, A_WOOD, A_DIRT, A_GLASS, A_LEAF, A_GRASS, A_SAND, A_GRAVEL, A_SNOW, A_ICE, NA };
static int acoustic(int b)                                 /* what a block sounds like: its material, else the tool that takes it */
{
    switch (bmat[b]) {
    case MAT_SOIL:   return b == GRASS ? A_GRASS : A_DIRT;
    case MAT_SAND:   return A_SAND;
    case MAT_GRAVEL: return A_GRAVEL;
    case MAT_SNOW:   return A_SNOW;
    case MAT_ICE:    return A_ICE;
    case MAT_GLASS:  return A_GLASS;
    case MAT_WOOD:   return A_WOOD;
    case MAT_LEAF:   return A_LEAF;
    case MAT_STONE: case MAT_METAL: return A_STONE;
    }
    int t = block_tool(b);
    return t == K_PICK ? A_STONE : t == K_AXE ? A_WOOD : t == K_SHOVEL ? A_DIRT : A_LEAF;
}

void sfx_block(int b, int what, uint32_t r)
{
    static const uint8_t dig[NA] = {SFX_DIG_STONE, SFX_DIG_WOOD, SFX_DIG_SOFT, SFX_DIG_STONE, SFX_DIG_LEAF, SFX_DIG_GRASS, SFX_DIG_SAND, SFX_DIG_GRAVEL, SFX_DIG_SNOW, SFX_DIG_ICE},
                         brk[NA] = {SFX_BREAK_STONE, SFX_BREAK_WOOD, SFX_BREAK_SOFT, SFX_BREAK_GLASS, SFX_BREAK_LEAF, SFX_BREAK_GRASS, SFX_BREAK_SAND, SFX_BREAK_GRAVEL, SFX_BREAK_SNOW, SFX_BREAK_ICE},
                         plc[NA] = {SFX_DIG_STONE, SFX_DIG_WOOD, SFX_PLACE, SFX_DIG_STONE, SFX_PLACE, SFX_PLACE, SFX_DIG_SAND, SFX_DIG_GRAVEL, SFX_DIG_SNOW, SFX_DIG_ICE};
    int k = acoustic(b);
    if (what == 0) {                                       /* a blow, five a second: never the same one twice running */
        static uint8_t last;
        static const int8_t var[4] = {-2, -1, 1, 2};
        last = (uint8_t)((last + 1 + hash4((int)r, 0, 0, 97) % 3) & 3);
        sfx_pitch(dig[k], var[last]);
    }
    else if (what == 1) sfx(brk[k]);
    else sfx_pitch(plc[k], -3);
}

/* A step by what is underfoot (in the snow lying on it, if any); never the same one twice running. */
void sfx_step(int b)
{
    static uint8_t last;
    static const float var[4] = {-1.2f, -0.4f, 0.4f, 1.2f};
    static const uint8_t stp[NA] = {SFX_STEP_STONE, SFX_STEP_WOOD, SFX_STEP_DIRT, SFX_STEP_ICE, SFX_STEP_LEAF, SFX_STEP, SFX_STEP_SAND, SFX_STEP_GRAVEL, SFX_STEP_SNOW, SFX_STEP_ICE};
    int id = gnd & G_SNOWED ? SFX_STEP_SNOW : stp[acoustic(b)];
#ifdef LK_HOTEL
    if (b >= PAINT0 && b <= PAINT11) id = SFX_H_CARPET;      /* a carpet; the halls' wood and tile step as wood and stone */
#endif
    last = (uint8_t)((last + 1 + rnd32() % 3) & 3);
    cur.pitch = exp2_fast(var[last] * (1.0f / 12.0f));
    if (!S.sound) { cur.pitch = 1.0f; gnd = 0; return; }
    const snd_t *d = &SND[id];
    cur.mus = 0; cur.pri = cat_pri[d->cat]; cur.duck = 0; cur.pitched = 0;
    cur.gain = level_gain(S.sound) * db_gain((float)d->trim * 0.5f + SFX_DB) * (0.92f + 0.12f * (float)(last & 1));
    cur.send = cat_send[d->cat];
    recipe(id);
    cur.pitch = 1.0f; gnd = 0;
}

void audio_fade(int k32) { fade_t = (float)k32 / 32.0f; }

void audio_init(void)
{
    memset(V, 0, sizeof V);
    memset(eb, 0, sizeof eb);
    e_acc = e_prev = e_cur = e_lp = 0; e_tail = 0; e_ph = 0;
    dc_x1 = dc_y1 = lim_env = 0; duck_g = 1.0f; duck_on = 0; fade_t = fade_g = 1.0f;
    p_on = false; nmel = nbass = 0; was_title = false;
    next_piece = aclock + 20u * AUDIO_HZ;
}

/* ---------- the ambience ----------
 * The world's own sounds, soft and now and then (every 8-25 s one of: birds by day near leaves, crickets at
 * night under the open sky, water lapping near water, wind on high open ground), and the cave's mood,
 * Minecraft's rule: it builds while the player is deep and in the dark, falls in the open, and when it
 * is full a low breath plays and it starts over (about a minute and a half in the dark). Never in a menu
 * or on the title. It also tells the echo what space the player is in. */
static uint32_t amb_wait = 6 * TARGET_FPS, amb_mood, rain_wait, stream_wait;
static float cave_g;                                     /* how far under: 0 the surface .. 1, ~2 s to come under */
static uint16_t drip_wait, crik_wait, hollow_wait;
static uint16_t song_wait, frog_wait;
static uint8_t song_last;
static bool stream_near;
#define MOOD_FULL (90 * TARGET_FPS)

static bool block_near(int b, int px, int py, int pz, int r, int ry)
{
    for (int dy = -ry; dy <= ry; dy++)
        for (int dz = -r; dz <= r; dz++)
            for (int dx = -r; dx <= r; dx++)
                if (get(px + dx, py + dy, pz + dz) == b) return true;
    return false;
}

/* ---------- the chorus (ALIVE.md step 2): the place's birds, by its land, life, hour, season and weather ----------
 * Each 64-block patch has three of its zone's birds, each in its own band (Krause's niches): a wet wood's
 * songbirds, woodpecker and dove; the plain's whistler, lark, dove and crow; the cold's tit, woodpecker and crow;
 * the dry land's lark, crow and dove. How often they sing: a dawn chorus (species joining before sunrise, three
 * times the morning's rate, falling to a quiet noon, a lift at dusk; a weak peak near an equator), most in spring
 * (the breeding season), as many as the land's plants hold (eco_plants), a quarter in rain, none in heavy snow,
 * half in frost, its woodland birds as many as its trees (tree_share). A bird sings from a tree near (its crown's top) or, a bird of the open, from over the land. */
static const uint8_t song_pal[4][5] = {
    [Z_PLAIN] = {SONG_WHISTLE, SONG_LARK, SONG_COO, SONG_SWEEP, SONG_CROAK}, [Z_DESERT] = {SONG_LARK, SONG_CROAK, SONG_COO, SONG_LARK, SONG_CROAK},
    [Z_COLD] = {SONG_FEEBEE, SONG_DRUM, SONG_CROAK, SONG_TRILL, SONG_FEEBEE}, [Z_WET] = {SONG_SWEEP, SONG_TRILL, SONG_DRUM, SONG_WHISTLE, SONG_COO} };
int chorus_song(int x, int z, int i)
{
    uint32_t h = hash4(x >> 6, z >> 6, 41, 7);
    return song_pal[climate_zone(x, z)][(h % 5 + (uint32_t)i * (1 + (h >> 8) % 4)) % 5];
}
float chorus_place(int x, int z)                        /* songs a minute there at a usual hour (1x): the land, season, plants, trees, weather */
{
    static const uint8_t base[4] = {[Z_PLAIN] = 9, [Z_DESERT] = 3, [Z_COLD] = 5, [Z_WET] = 12};
    static const float sf[4] = {[SPRING] = 1.5f, [SUMMER] = 1.0f, [AUTUMN] = 0.5f, [WINTER] = 0.25f};
    float life = (float)eco_plants(x, z) / 128.0f;
    life = life < 0.2f ? 0.2f : life > 2.0f ? 2.0f : life;
    float wood = (float)tree_share(x, z) / 32.0f, mix = 0;   /* a woodland bird needs trees: all of them from a third of the land in wood */
    for (int i = 0; i < 3; i++) mix += SONG_WOOD >> chorus_song(x, z, i) & 1 ? (wood < 1 ? wood : 1) : 1;
    float n = (float)base[climate_zone(x, z)] * sf[season_at(x, z, -1)] * life * mix / 3;
    if (climate_snowing() && climate_wet() > 96) return 0;
    if (climate_wet() > 24) n *= 0.25f;
    if (climate_temp_now(x, z) < T_FREEZE) n *= 0.5f;
    return n;
}
int chorus_rate(int x, int z)                           /* songs a minute there now */
{
    int L = LK_DAY_LEN, t = (int)M.tod, set = night_start(), r = L / 25;
    float h;
    if (t >= L - 2 * r) h = 3.0f * (float)(t - (L - 2 * r)) / (float)(2 * r);   /* before sunrise: they join one by one */
    else if (t < L / 12) h = 3.0f;
    else if (t < L / 4) h = 3.0f - 2.4f * (float)(t - L / 12) / (float)(L / 4 - L / 12);
    else if (t < set - L / 12) h = 0.6f;
    else if (t < set) h = 0.6f + 0.9f * (float)(t - (set - L / 12)) / (float)(L / 12);   /* the evening song, up to sunset */
    else if (t < set + r) h = 1.5f;
    else return 0;
    if (climate_lat(z) < 40) h = 1.0f + (h - 1.0f) * 0.3f;   /* the tropics: the chorus all day, a weak dawn */
    float n = chorus_place(x, z) * h;
    return n > 40.0f ? 40 : (int)(n + 0.5f);
}
int ambience_song(void) { return song_last; }

#ifdef LK_HOTEL
int hotel_hum_hz(int floor) { return 300 + 24 * (floor < 1 ? 1 : floor > 9 ? 9 : floor); }   /* the mains hum's 3rd..9th harmonics: little speakers have nothing below 300 Hz */
static uint16_t hum_wait, far_wait, locker_wait;
void hotel_ambience(uint32_t frame, int floor, bool roof)
{
    (void)frame; (void)floor;
    if (!in_world || scr != SC_PLAY || !S.sound) return;
    audio_space(roof ? 0 : 1);                          /* open on the roof, a room below */
    if (hum_wait) hum_wait--;
    else if (roof) { hum_wait = (uint16_t)((6 + rnd32() % 8) * TARGET_FPS); play(SFX_WIND_FAR, 0.8f, 1.0f); }
    else { hum_wait = (uint16_t)(TARGET_FPS * 3 / 2); play(SFX_H_HUM, 1.0f, 0.0f); }    /* each cast fades in as the last fades out */
    if (locker_wait) locker_wait--;
    else if (!roof) {                                    /* the locker hums, louder as you come near (silent past 9 blocks) */
        float g = hotel_locker_hum(P.x, P.z);
        if (g > 0.0f && hotel_locker_open()) { locker_wait = (uint16_t)(TARGET_FPS * 3 / 4); play(SFX_H_LOCKER, g, 0.0f); }
    }
    if (far_wait) far_wait--;
    else if (!roof) {                                    /* a drop falls in a far room: now and then, from the floor's own hall */
        far_wait = (uint16_t)((9 + rnd32() % 14) * TARGET_FPS);
        float a = rndf() * 6.2832f, d = 9.0f + 5.0f * rndf();
        sfx_at(SFX_DRIP, P.x + cosf(a) * d, P.y + 1.0f, P.z + sinf(a) * d);
    }
}
#endif

void ambience_tick(uint32_t frame)
{
#ifdef LK_HOTEL
    hotel_ambience(frame, hotel_floor(), hotel_roof());     /* (no birds, crickets, rain: the building has its own) */
    return;
#endif
    if (!in_world || scr != SC_PLAY) return;
    int px = ffloor(P.x), py = ffloor(P.y + 1.0f), pz = ffloor(P.z);
    bool open = mood.space == SP_OPEN;
    if (frame % 8 == 0) audio_space(mood.space);
    if (!S.sound) return;
    { int cz = cave_zone(px, py, pz); cave_ambience(cz, cz && mood.night && climate_temp_now(px, pz) >= T_FREEZE + 13 * DEG ? cave_life(px, py, pz) : 0, frame); }   /* chirps keep the surface cricket's gate: a warm night */
    if (mood.space == SP_CAVE && light_at(px, py, pz) <= 2) { if (amb_mood < MOOD_FULL) amb_mood += 2; }
    else if (amb_mood) amb_mood--;
    if (amb_mood >= MOOD_FULL) { amb_mood = 0; amb_n[AMB_MOOD]++; sfx(SFX_MOOD); return; }
    if (rain_wait) rain_wait--;
    else if (climate_wet() > 24 && !climate_snowing() && mood.space != SP_CAVE) {   /* rain is a bed, not a bird: it laps over itself, heavier with the front, dull and far under a roof */
        int w = climate_wet();
        rain_wait = 3 * TARGET_FPS / 2; amb_n[AMB_RAIN]++;
        if (!open) { amb_n[AMB_ROOF]++; sfx(SFX_ROOF); }
        play(SFX_RAIN, (0.3f + 0.7f * (float)w / 255.0f) * (open ? 1.0f : 0.4f), open ? 0.0f : 1.0f);
    }
    if (stream_wait) stream_wait--;
    else {                                               /* running water near is a bed too: a river (its depth, its flood), water spreading or falling */
        stream_wait = 3 * TARGET_FPS / 2; stream_near = false;
        int fd = 99, fl = 0, sd = 99, sx = 0, sz = 0;
        for (int dy = -2; dy <= 1; dy++)
            for (int dz = -6; dz <= 6; dz++)
                for (int dx = -6; dx <= 6; dx++) {
                    int x = px + dx, y = py + dy, z = pz + dz, d = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz) + (dy < 0 ? -dy : dy);
                    if ((d >= fd && d >= sd) || get(x, y, z) != WATER || get(x, y + 1, z) == WATER) continue;   /* the water's top */
                    int l = water_level(x, y, z);
                    if (l && d < fd) { fd = d; fl = l; }
                    else if (!l && d < sd) { sd = d; sx = x; sz = z; }
                }
        int d = 99, dep = 1; float sp = 0.0f;
        if (fd < 8) { d = fd; dep = fl == 8 ? 3 : 1; sp = fl == 8 ? 1.0f : 0.7f; }   /* a fall into its pool, a thin sheet */
        else if (sd < 8 && river_bed(sx, sz)) { d = sd; dep = SEA - height_at(sx, sz); sp = 0.45f + 0.25f * (float)climate_river(sx, sz); }
        if (d < 8) {
            stream_near = true; amb_n[AMB_STREAM]++;
            sfx_water(dep < 1 ? 1 : dep, sp, false);
            play(SFX_STREAM, 1.0f - (float)d * 0.11f, open ? 0.0f : 0.5f);
        }
    }
    if (song_wait) song_wait--;
    else {
        int rate = open ? chorus_rate(px, pz) : 0;
        uint32_t h = hash4((int)frame, (int)M.day, 3, 577);
        int gap = rate ? 60 * TARGET_FPS * (64 + (int)(h % 128)) / 128 / rate : 1 << 30;
        song_wait = (uint16_t)(gap < 2 * TARGET_FPS ? gap : 2 * TARGET_FPS);   /* a long gap is a chance at each look, so a walk into a wood hears it at once */
        if (rate && (gap <= 2 * TARGET_FPS || (int)(h >> 12) % gap < 2 * TARGET_FPS)) {
            int sg = chorus_song(px, pz, (int)(h >> 8) % 3), bx = 0, by = -1, bz = 0;
            for (int k = 0; k < 10 && by < 0; k++) {         /* a tree near: its crown's top */
                uint32_t q = hash4((int)frame, k, 5, 13);
                bx = px + (int)(q % 25) - 12; bz = pz + (int)(q >> 8 & 31) % 25 - 12;
                for (int y = py + 20; y >= py - 4 && by < 0; y--) if (get(bx, y, bz) == LEAVES) by = y + 1;
            }
            for (int i = 0; i < 3 && by < 0 && SONG_WOOD >> sg & 1; i++) sg = chorus_song(px, pz, i);   /* no tree: one of its birds of the open */
            if (by < 0 && !(SONG_WOOD >> sg & 1)) { bx = px + (int)(h >> 4) % 9 - 4; by = py + 5; bz = pz + (int)(h >> 12) % 9 - 4; }   /* over the land */
            if (by >= 0) { amb_n[AMB_BIRD]++; song_last = (uint8_t)sg; sfx_song(sg, (int)(h >> 16) % 5 - 2, (float)bx + 0.5f, (float)by, (float)bz + 0.5f); }
        }
    }
    if (frog_wait) frog_wait--;
    else {                                               /* frogs calling from water near on a warm spring or summer night: the chorus tells you where it is */
        int fx = 0, fz = 0, k = open && mood.night ? small_pond(&fx, &fz) : 0;
        uint32_t q = hash4((int)frame, (int)M.day, 11, 433);
        int s = climate_wet() > 24 || worms_wet() ? 1 : 2;   /* after rain they call twice as often (rain sets off the chorus) */
        frog_wait = (uint16_t)(s * TARGET_FPS + (int)(q % (uint32_t)(s * TARGET_FPS)));
        if (k == 1 && (q >> 16 & 1)) k = 0;              /* a river: half the calls */
        float dx = (float)fx + 0.5f - P.x, dz = (float)fz + 0.5f - P.z, d = sqrtf(dx * dx + dz * dz), g = d <= 4 ? 1.0f : (40.0f - d) / 36.0f;
        if (k && g > 0) {                                /* louder as you come to it: its way */
            static const float voice[4] = {[Z_PLAIN] = 0.2f, [Z_DESERT] = 0.5f, [Z_COLD] = 0.2f, [Z_WET] = 0.8f};
            amb_n[AMB_FROG]++;
            cur.open = voice[climate_zone(fx, fz)]; play(SFX_FROG, g, d / 40.0f); cur.open = 0.5f;
            if (!(amb_n[AMB_FROG] & 31)) trail(TK_FROG, 4);
        }
    }
    if (amb_wait) { amb_wait--; return; }
    uint32_t h = hash4((int)frame, (int)M.day, 7, 911);
    amb_wait = (8 + h % 18) * TARGET_FPS;
    if (mood.night && open) amb_wait = (3 + h % 5) * TARGET_FPS;   /* a cricket again soon: the night is never quite silent */
    int semi = (int)((h >> 8) % 7) - 3;
    if (climate_snowing() && climate_wet() > 96) return;   /* falling snow: the land hushed */
    (void)semi;
    int tc = climate_temp_now(px, pz);
    if (mood.night && open && tc >= T_FREEZE + 13 * DEG) {   /* a cricket: none under 13 C; it chirps faster as it warms (Dolbear 1897) */
        float tf = (float)(tc - T_FREEZE) / DEG * 1.8f + 32.0f, chirp = 4.0f * (tf - 40.0f) / 60.0f;
        cur.open = chirp * 0.25f; amb_n[AMB_CRICKET]++; sfx(SFX_CRICKET); cur.open = 0.5f;
    }
    else if (!stream_near && block_near(WATER, px, py - 1, pz, 3, 1)) { amb_n[AMB_LAP]++; sfx(SFX_LAP); }   /* still water: a wave */
    else if (open && P.y >= SEA + 20) { amb_n[AMB_WIND]++; sfx(SFX_WIND_FAR); }
}

int  ambience_played(int kind) { return kind >= 0 && kind < NAMB ? amb_n[kind] : 0; }
void ambience_reset(void) { cave_g = 0; drip_wait = crik_wait = hollow_wait = 0; song_wait = 0; amb_wait = 6 * TARGET_FPS; amb_mood = 0; rain_wait = stream_wait = frog_wait = 0; memset(amb_n, 0, sizeof amb_n); }
int  ambience_mood(void) { return (int)amb_mood; }

/* ---------- the animals' sounds from small.c, and the cave's own (SOUNDS.md) ---------- */
bool sfx_heron(float x, float y, float z, bool flushed)
{
    if (!S.sound || !sfx_at(SFX_HERON, x, y, z)) return false;
    amb_n[flushed ? AMB_HERON : AMB_HERON_CALL]++;
    trail(TK_HERON, 9 | (flushed ? 0 : 1) << 4);
    return true;
}
bool sfx_bat(float x, float y, float z, bool roost)
{
    if (!S.sound || !mood.night) return false;           /* a bat's sound is a night's */
    cur.open = roost ? 1.0f : 0.0f; cur.vgain = roost ? 1.6f : 1.0f;
    bool heard = sfx_at(SFX_BAT, x, y, z);
    cur.open = 0.5f; cur.vgain = 1.0f;
    if (!heard) return false;
    if (!(amb_n[AMB_BAT]++ & 7)) trail(TK_BAT, 4 | (roost ? 1 : 0) << 3);
    return true;
}

float cave_level(void) { return cave_g; }
void cave_ambience(int zone, int life, uint32_t frame)
{
    (void)frame;
    float to = zone != 0 ? 1.0f : 0.0f;                  /* CZ_OPEN is 0: not under a roof */
    cave_g += (to - cave_g) * 0.03f;
    if (cave_g < 0.05f) { if (cave_g < 0.01f) cave_g = 0.0f; return; }
    if (!S.sound) return;
    if (drip_wait) drip_wait--;
    else if (zone == 3) {                                /* the deep: a drop every 3 to 8 s, its echo long */
        drip_wait = (uint16_t)((3 + rnd32() % 6) * TARGET_FPS);
        amb_n[AMB_DRIP]++; play(SFX_DRIP, cave_g, 1.0f);
        if (!(amb_n[AMB_DRIP] & 15)) trail(TK_CAVE, 3 | 0 << 2 | 3 << 4);
    } else drip_wait = TARGET_FPS;
    if (crik_wait) crik_wait--;
    else if ((zone == 1 || zone == 2) && life >= 6) {    /* a mouth or a roost where life is (dens.c): a field cricket sheltering, not a cave cricket (those are silent); the deep has drips only: chirps now and then, more where more */
        crik_wait = (uint16_t)((6 + rnd32() % 10) * TARGET_FPS * 8 / (8 + life / 32));
        amb_n[AMB_CAVECRIK]++; play(SFX_CAVECRIK, cave_g, 0.6f);
        if (!(amb_n[AMB_CAVECRIK] & 7)) trail(TK_CAVE, 3 | 1 << 2 | zone << 4);
    } else crik_wait = TARGET_FPS;
    if (hollow_wait) hollow_wait--;
    else if (zone == 1) {                                /* a mouth: air moves across it */
        hollow_wait = (uint16_t)((5 + rnd32() % 6) * TARGET_FPS);
        amb_n[AMB_HOLLOW]++; play(SFX_HOLLOW, cave_g, 0.5f);
        if (!(amb_n[AMB_HOLLOW] & 7)) trail(TK_CAVE, 3 | 2 << 2 | 1 << 4);
    } else hollow_wait = TARGET_FPS;
}

#define CH 64
static float b_mus[CH], b_sfx[CH], b_send[CH];

size_t audio_ram(void)
{
    return sizeof V + sizeof cur + sizeof eb + sizeof b_mus + sizeof b_sfx + sizeof b_send + sizeof mel + sizeof bass + sizeof PH +
           sizeof amb_wait + sizeof amb_mood + sizeof rain_wait + sizeof stream_wait + sizeof stream_near + sizeof song_wait + sizeof frog_wait + sizeof song_last + sizeof amb_n + sizeof cave_g + sizeof drip_wait * 3 + sizeof gnd + sizeof wq + 136;   /* the mix's, the echo's and the composer's scalars */
}

void audio_test_chord(int vol)                     /* six triangles at once, straight to the mix (tests: the limiter) */
{
    static const float f[6] = {262, 330, 392, 523, 659, 784};
    cur.gain = 1.0f; cur.send = 0.0f; cur.pri = 4; cur.pitched = 0;
    for (int k = 0; k < 6; k++) start(&V[NMUS + k], W_TRI, 0.5f, f[k], f[k], AUDIO_HZ * 2 / 5, (float)vol, 0, MS(2));
}

void audio_test_tone(int wave, float duty, float hz, int ms, int vol)   /* one raw voice (tests: aliasing, DC) */
{
    cur.gain = 1.0f; cur.send = 0.0f; cur.pri = 4; cur.pitched = 0;
    start(&V[NMUS], wave == 0 ? W_PULSE : wave == 1 ? W_TRI : wave == 2 ? W_BAND : W_GRIT, duty, hz, hz, MS(ms), (float)vol, 0, MS(2));
}

static void chunk(int16_t *out, int n)
{
    bool any = false;
    for (int k = 0; k < NV; k++) if (V[k].n) { any = true; break; }
    if (!any && e_tail <= 0) {
        memset(out, 0, (size_t)n * sizeof *out);
        dc_x1 = dc_y1 = lim_env = 0;
        return;
    }
    e_tail = any ? 3 * AUDIO_HZ : e_tail - n;
    memset(b_mus, 0, sizeof b_mus); memset(b_sfx, 0, sizeof b_sfx); memset(b_send, 0, sizeof b_send);
    bool duck = false;
    for (int k = 0; k < NV; k++) {
        voice_t *v = &V[k];
        if (!v->n) continue;
        duck |= v->duck;
        float send = v->send;
        if (v->mus) v->send *= duck_g;                   /* the music's echo ducks with it */
        render(v, v->mus ? b_mus : b_sfx, b_send, n);
        v->send = send;
    }
    duck_on = 0;
    bool fade_busy = fade_t != 1.0f || fade_g != 1.0f;
    if (fade_busy && fade_g > 0.9995f && fade_t == 1.0f) { fade_g = 1.0f; fade_busy = false; }
    float dt = duck ? 0.3548f : 1.0f, dc = duck ? 0.0045f : 0.00023f;
    for (int i = 0; i < n; i++) {
        duck_g += (dt - duck_g) * dc;
        float x = b_mus[i] * duck_g + b_sfx[i] + echo(b_send[i]);
        if (fade_busy) { fade_g += (fade_t - fade_g) * 0.002f; x *= fade_g; }   /* about 20 ms; off (no cost) while the screen is settled */
        float y = x - dc_x1 + 0.99145f * dc_y1;          /* DC out (30 Hz) */
        dc_x1 = x; dc_y1 = y;
        float a = y < 0 ? -y : y;                        /* a peak limiter: instant attack, 80 ms release */
        lim_env = a > lim_env ? a : lim_env * 0.99943f;
        if (lim_env > 29200.0f) y *= 29200.0f / lim_env;
        out[i] = (int16_t)(y > 32767.0f ? 32767 : y < -32768.0f ? -32768 : (int)y);
    }
}

void game_audio(int16_t *out, int n)
{
    while (n > 0) {
        int32_t e = until_event();
        if (e <= 0) { fire_events(); e = until_event(); if (e <= 0) e = 1; }
        int m = n < CH ? n : CH;
        if (e < m) m = (int)e;
        chunk(out, m);
        out += m; n -= m; aclock += (uint32_t)m;
    }
}
