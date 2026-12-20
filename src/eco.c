/*
 * eco.c - the living land (ECOLOGY.md): plants, litter, fungus and two kinds each of grazers and hunters in cells of
 * 32x32 blocks; the 3x3 round the player live by build/eco's rules, the rest is the climate's settled year.
 *
 * A cell is 16 bytes (ECOLOGY.md gap 2; LIFE.md step 9): 12 of the land (eco_year.h's order) and four of the player's
 * mark on it: the food it holds of yours, the store eaters that come to it, the hunters' boldness gene and what they
 * learned. An amount is a code on a log scale, 2^((code - 224) / 16), 0 none; a trait is t * 255. Each day's change is rounded up or down at random in proportion (stochastic rounding), so a drift
 * smaller than a step still happens on average (plain rounding loses it: build/eco Q=1). A far cell is the settled
 * year of its climate (eco_year.h, made by build/eco), set back by a fire there (climate.c fire_since) and growing
 * back from it; a cell the player left is kept as it was and fades back to that over the days (a place forgets its
 * start, ECOLOGY.md gap 3). Saved: only the home cell's boldness (2 B, the end of the slot; eco_save); the rest of a world
 * loaded is every cell its climate's, as a left one is in a few weeks anyway, and the food and the mice come back from
 * the blocks you placed. The rules and their numbers are build/eco's, so its checks hold here (build/life).
 */
#include "lightkeep.h"
#include <math.h>
#include "eco_year.h"
#include "eco_plans.h"
#include "eco_fit.h"

typedef struct { uint8_t P, L, N, F, hn[2], ht[2], kn[2], kt[2], food, mice, bold, tame; } ecell_t;   /* eco_year.h's order, then yours:
                                              food, mice: codes of amount / FOOD_DIV; bold: the gene; tame: learned steps | the age of the newest light's fright << 4 (15: worn off) */
_Static_assert(sizeof(ecell_t) == 16, "a cell is 16 bytes");
#define LAND_B 12                          /* the bytes eco_year.h gives */
#define FOOD_DIV 256.0f                    /* a food or mouse amount of this is code 224 (the range goes to 4x) */
typedef struct { int16_t cx, cz; uint16_t day; ecell_t c; uint16_t b; } emem_t;   /* a left cell, the game day it was left; its bodies */
#define NONE INT16_MIN

static ecell_t live[3][3];                 /* [x][z], centred on (lcx, lcz) */
static uint16_t lbody[3][3];               /* each live cell's bodies: per role (eco_fit.h R_*), 5 bits, how far its share of
                                              its land's second kind (eco_plans.h eco_kinds) is off the land's, in quarter
                                              logits (-16..15); 0 the land's */
static int16_t lcx = NONE, lcz;
static int32_t md = -1;                    /* the last model day stepped */
static emem_t mem[ECO_MEM];
static struct { uint8_t bold, tame; bool pend; } home;   /* a loaded home cell's boldness, given to it when it comes alive */

/* build/eco's knobs (checks/hal_eco.c), the same numbers */
#define rP 0.08f
#define KP 1.0f
#define aH 0.25f
#define hP 0.3f
#define eH 0.35f
#define mH 0.02f
#define qH 0.05f
#define sH 0.15f
#define aK 0.8f
#define hK 0.2f
#define eK 0.25f
#define mK 0.025f
#define sK 0.15f
#define MU 0.01f
#define GV 0.002f
#define SEL 3.0f
#define BRD 0.3f
#define qK 0.02f
#define IMM 1e-5f
#define DEC 0.05f
#define FUNG 0.08f
#define MS 0.25f
#define PR 1.0f
#define C0 0.1f
#define CB 0.5f
#define OB 0.2f

typedef struct { float n, t; } eslot_t;
typedef struct { float P, L, N, F, c, w; eslot_t h[2], k[2]; } ecf_t;

/* 2^((code - 224) / 16): the 16 steps of an octave once (const: flash), the octave by ldexpf. Bit for bit what exp2f gave (every code checked on the Mac
   and the Arm model: it was 120k cycles a frame in the signs' eco_count, 169 squares x 2 kinds). */
static float amt(int code)
{
    static const float oct[16] = {1.0f, 0x1.0b5586p+0f, 0x1.172b84p+0f, 0x1.2387a6p+0f, 0x1.306fe0p+0f, 0x1.3dea64p+0f, 0x1.4bfdaep+0f, 0x1.5ab07ep+0f,
                                  0x1.6a09e6p+0f, 0x1.7a1148p+0f, 0x1.8ace54p+0f, 0x1.9c4918p+0f, 0x1.ae89fap+0f, 0x1.c199bep+0f, 0x1.d5818ep+0f, 0x1.ea4afap+0f};
    int m = code - 224;
    return code ? ldexpf(oct[m & 15], m >> 4) : 0;
}
static float unit(uint32_t r) { return (float)(r >> 8) * (1.0f / 16777216.0f); }
static uint8_t code_of(float n, uint32_t r)      /* stochastic rounding to a code */
{
    if (n <= 0) return 0;
    float x = log2f(n) * 16 + 224, f = floorf(x);
    int c = (int)f + (unit(r) < x - f);
    if (c < 1) return unit(r * 2654435761u) < n / amt(1);
    return (uint8_t)(c > 255 ? 255 : c);
}
static uint8_t trait_of(float t, uint32_t r)
{
    float x = t * 255, f = floorf(x);
    int c = (int)f + (unit(r) < x - f);
    return (uint8_t)(c < 0 ? 0 : c > 255 ? 255 : c);
}
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* The model's day of its 120-day year: summer's height (climate.c WARMEST) is its day 30. */
static int year_day(void)
{
    float p = (world_year() - WARMEST) * (120.0f / YEAR_D) + 30 + 240;
    return (int)p % 120;
}
/* 15 model days each 4 game days: the model's year is the world's */
static int32_t model_day(void) { return (int32_t)(((int64_t)nature_day() * LK_DAY_LEN + (int64_t)M.tod) * 15 / (4 * (int64_t)LK_DAY_LEN)); }

/* A cell's cold and wet, 0..1, from its climate (the model's axes) */
static void cell_clim(int cx, int cz, float *c, float *w)
{
    clim_t k = climate_at(cx * ECO_C + ECO_C / 2, cz * ECO_C + ECO_C / 2);
    *c = clamp01((float)(170 - k.t) / 140.0f);
    *w = clamp01((float)(k.m - 60) / 140.0f);
}

/* The hunters' inherited boldness in a land with no food of yours: shy, each place a little different (R6: a temper is
   inherited and repeatable, Reale et al. 2007) */
static uint8_t bold_base(int cx, int cz) { return (uint8_t)(56 + (hash4(cx, cz, 0, 65) & 63)); }

/* The settled cell of its climate today, set back by a fire and growing back (a burn takes 95% of the plants, 70% of
   the grazers, half the hunters: build/eco's fire; back two-thirds of the way in about 25 model days) */
static void settled(int cx, int cz, ecell_t *e)
{
    float c, w;
    cell_clim(cx, cz, &c, &w);
    memcpy(e, eco_year[(int)(c * 7 + 0.5f)][(int)(w * 7 + 0.5f)][year_day() / 4], LAND_B);
    e->food = e->mice = 0; e->tame = LIFE_AGE_MAX << 4; e->bold = bold_base(cx, cz);
    int fs = fire_since(cx * ECO_C + ECO_C / 2, cz * ECO_C + ECO_C / 2);
    if (fs < 0) return;
    float k = expf(-(float)fs * 3.75f / 25.0f);
    int dp = (int)(16 * log2f(1 - 0.95f * k)), dh = (int)(16 * log2f(1 - 0.7f * k)), dk = (int)(16 * log2f(1 - 0.5f * k));
    #define DOWN(v, d) if (v) v = (uint8_t)(v + d < 1 ? 1 : v + d)
    DOWN(e->P, dp);
    for (int j = 0; j < 2; j++) { DOWN(e->hn[j], dh); DOWN(e->kn[j], dk); }
    #undef DOWN
}

static int find_in(const emem_t *m, int cx, int cz) { for (int i = 0; i < ECO_MEM; i++) if (m[i].cx == cx && m[i].cz == cz) return i; return -1; }
static int find_mem(int cx, int cz) { return find_in(mem, cx, cz); }

/* A left cell as it is now: faded back to the settled one by the days since (slots matched by trait) */
static void faded(const emem_t *m, ecell_t *e)
{
    ecell_t s, c = m->c;
    settled(m->cx, m->cz, &s);
    if (c.ht[0] > c.ht[1]) { uint8_t t = c.hn[0]; c.hn[0] = c.hn[1]; c.hn[1] = t; t = c.ht[0]; c.ht[0] = c.ht[1]; c.ht[1] = t; }
    if (c.kt[0] > c.kt[1]) { uint8_t t = c.kn[0]; c.kn[0] = c.kn[1]; c.kn[1] = t; t = c.kt[0]; c.kt[0] = c.kt[1]; c.kt[1] = t; }
    int days = (uint16_t)((uint16_t)nature_day() - m->day);
    float k = expf(-(float)days / ECO_FADE);
    const uint8_t *a = &c.P, *b = &s.P;
    uint8_t *o = &e->P;
    for (int i = 0; i < LAND_B + 3; i++) o[i] = (uint8_t)((float)b[i] + (float)(a[i] - b[i]) * k + 0.5f);   /* (food, mice, bold: after the land's) */
    e->tame = (uint8_t)((LIFE_AGE_MAX - (int)((float)(LIFE_AGE_MAX - (c.tame >> 4)) * k + 0.5f)) << 4 | (int)((c.tame & 15) * k + 0.5f));
}

/* ---------- bodies: the land's two kinds of each role, and how far a live cell's share has moved ----------
 * A land's kinds are what build/bodies evolved (eco_kinds). In a live cell the share of the second moves each model day
 * by the same rules (eco_fit.h) under the cell as it is against the land as it settles: its hunters (fewer: a digger is
 * less often caught away from its burrow), its plants as cover (grazed or burnt: a stalker has less to creep in), its
 * fungus and litter as a rooter's food; and back toward the land's as kinds come in from round about. Morph shares
 * move in a few generations under a new predator or cover (Reznick et al. 1997, guppies; Losos et al. 1997, anoles):
 * here a year (15 model days) moves a share most of the way. */
#define BODY_SEL  0.5f                     /* logits a model day for a fitness edge of 1 */
#define BODY_BACK 0.1f                     /* the share's way back to the land's a model day */
static int bget(uint16_t v, int r) { int x = (v >> (5 * r)) & 31; return x >= 16 ? x - 32 : x; }
static uint16_t bset(uint16_t v, int r, int x)
{
    x = x < -16 ? -16 : x > 15 ? 15 : x;
    return (uint16_t)((v & ~(31u << (5 * r))) | (uint32_t)(x & 31) << (5 * r));
}
static float fit(int r, const env_t *e, float pred, float roots, int a)
{
    float K, mort;
    role_fit(r, e, pred, roots, (float)a / 255.0f, &K, &mort);
    return logf(K) - mort;
}
static float ratio(int live_code, int settled_code, float hi) { return settled_code ? clampf(amt(live_code) / amt(settled_code), 0, hi) : 1; }

static uint16_t body_day(int cx, int cz, uint16_t b, const ecell_t *e, uint32_t rnd)
{
    ecell_t s;
    settled(cx, cz, &s);
    int home = kind_home(cx * ECO_C + ECO_C / 2, cz * ECO_C + ECO_C / 2);
    env_t land = env_of(home >> 4, home & 15, 0), now = land;
    float ks = amt(s.kn[0]) + amt(s.kn[1]), pred = ks > 0 ? clampf((amt(e->kn[0]) + amt(e->kn[1])) / ks, 0, 2) : 1;
    now.T = clampf(land.T * ratio(e->P, s.P, 1.5f), 0, 1);
    float roots = ratio(e->F, s.F, 2);
    for (int r = 0; r < NR; r++) {
        const uint8_t *k = eco_kinds[home][r];
        float edge = 0, x = (float)bget(b, r);
        if (k[2]) edge = clampf(fit(r, &now, pred, roots, k[1]) - fit(r, &now, pred, roots, k[0]) - fit(r, &land, 1, 1, k[1]) + fit(r, &land, 1, 1, k[0]), -1, 1);
        x += 4 * BODY_SEL * edge - BODY_BACK * x;              /* in quarter logits, rounded at random in proportion */
        float f = floorf(x);
        b = bset(b, r, (int)f + (unit(hash4((int)rnd, r, 0, 64)) < x - f));
    }
    return b;
}
static uint16_t body_faded(const emem_t *m)
{
    float k = expf(-(float)(uint16_t)((uint16_t)nature_day() - m->day) / ECO_FADE);
    uint16_t b = 0;
    for (int r = 0; r < NR; r++) b = bset(b, r, (int)lroundf((float)bget(m->b, r) * k));
    return b;
}

static void park_in(emem_t *mem, int cx, int cz, const ecell_t *e, uint16_t body)   /* keep a left cell: its own place, else an empty one, else the oldest */
{
    int i = find_in(mem, cx, cz);
    if (i < 0) {
        int old = -1;
        for (int j = 0; j < ECO_MEM; j++) {
            if (mem[j].cx == NONE) { i = j; break; }
            int a = (uint16_t)((uint16_t)nature_day() - mem[j].day);
            if (a > old) { old = a; i = j; }
        }
    }
    mem[i].cx = (int16_t)cx; mem[i].cz = (int16_t)cz; mem[i].day = (uint16_t)nature_day(); mem[i].c = *e; mem[i].b = body;
}
static void park(int cx, int cz, const ecell_t *e, uint16_t body) { park_in(mem, cx, cz, e, body); }

static bool is_live(int cx, int cz) { return lcx != NONE && cx >= lcx - 1 && cx <= lcx + 1 && cz >= lcz - 1 && cz <= lcz + 1; }

static void cell_at(int cx, int cz, ecell_t *e)
{
    if (is_live(cx, cz)) { *e = live[cx - lcx + 1][cz - lcz + 1]; return; }
    int i = find_mem(cx, cz);
    if (i >= 0) faded(&mem[i], e);
    else settled(cx, cz, e);
}

static void decode(const ecell_t *e, ecf_t *c)
{
    c->P = amt(e->P); c->L = amt(e->L); c->N = amt(e->N); c->F = amt(e->F);
    for (int j = 0; j < 2; j++) {
        c->h[j].n = amt(e->hn[j]); c->h[j].t = e->ht[j] / 255.0f;
        c->k[j].n = amt(e->kn[j]); c->k[j].t = e->kt[j] / 255.0f;
    }
}

/* ---------- the rules (build/eco's step, one cell) ----------
 * A trait is a body mass on a log scale (0 is 0.1 kg, 1 is 500 kg; eco_mass_kg); a slot's amount is its biomass, so
 * big kinds are fewer heads (Damuth). A kilo of a small one eats, breeds and dies faster (M^-1/4, Brown 2004). */
static float best_t(const ecf_t *c) { return C0 + CB * c->c + OB * (1 - c->w); }   /* bigger in the cold and the open */
static float pace(float t) { return powf(eco_mass_kg(t) / 10, -MS); }
static float prey_t(float t) { float big = 1 / (1 + expf(-(t - 0.63f) * 25)); return t - PR * 0.163f * (1 - big); }   /* Carbone 1999 */
float eco_mass_kg(float t) { return 0.1f * powf(10, 3.7f * t); }

static float grazer_rate(const ecf_t *c, float t, float season)   /* per capita growth of a grazer of trait t here */
{
    float food = aH * c->P / (c->P + hP), comp = 0, pred = 0;
    for (int j = 0; j < 2; j++) { float d = (t - c->h[j].t) / sH; comp += expf(-d * d) * c->h[j].n * pace(c->h[j].t); }   /* like ones compete more, by what they eat */
    for (int j = 0; j < 2; j++) { float d = (prey_t(c->k[j].t) - t) / sK; pred += aK * expf(-d * d) * c->k[j].n; }   /* a small hunter takes ones under half its mass */
    float cold = (t - best_t(c)) * SEL;                          /* off its land's best: dies faster (Bergmann, Jarman) */
    return pace(t) * (eH * food * (1 - BRD + 2 * BRD * season * season) - mH * (1 + cold * cold) - qH * comp - pred / (1 + hK * 4) * (1.2f - 0.4f * t));
}

static float hunter_rate(const ecf_t *c, float t)
{
    float eat = 0, comp = 0;
    for (int j = 0; j < 2; j++) { float d = (prey_t(t) - c->h[j].t) / sK; eat += aK * expf(-d * d) * c->h[j].n * (1.2f - 0.4f * c->h[j].t); }
    eat = eat / (1 + hK * 4 + eat);
    float cold = (t - best_t(c)) * SEL;
    for (int j = 0; j < 2; j++) comp += c->k[j].n;
    return pace(t) * (eK * eat * 4 - mK * (1 + cold * cold) - qK * comp);
}

static void cell_day(ecf_t *c, float season, bool burn)
{
    ecf_t o = *c;
    float gr = rP * (0.3f + 0.7f * season) * (0.4f + 0.6f * c->w) * (1 - 0.6f * c->c) * (0.5f + c->N), eaten = 0, dead = 0;
    for (int j = 0; j < 2; j++) eaten += pace(c->h[j].t) * aH * c->P / (c->P + hP) * c->h[j].n * (0.6f + 0.8f * c->h[j].t) * 0.2f;
    o.P += gr * c->P * (1 - c->P / KP) - eaten + IMM;
    for (int j = 0; j < 2; j++) {
        float r = grazer_rate(c, c->h[j].t, season), n = c->h[j].n;
        o.h[j].n += r * n; if (r < 0) dead -= r * n;
        o.h[j].t += GV * (grazer_rate(c, c->h[j].t + 0.01f, season) - grazer_rate(c, c->h[j].t - 0.01f, season)) / 0.02f;   /* up its fitness slope (Lande) */
        r = hunter_rate(c, c->k[j].t); n = c->k[j].n;
        o.k[j].n += r * n; if (r < 0) dead -= r * n;
        o.k[j].t += GV * (hunter_rate(c, c->k[j].t + 0.01f) - hunter_rate(c, c->k[j].t - 0.01f)) / 0.02f;
    }
    float d = DEC * c->L * c->F / (c->F + 0.05f);                /* fungi turn litter into nutrient */
    o.L += dead + 0.01f * c->P - d;
    o.F += FUNG * d - 0.02f * c->F + IMM;
    o.N += d - 0.01f * c->N - 0.002f * gr * c->P;
    if (burn) { o.N += 0.3f * 0.55f * o.P; o.P *= 0.45f; for (int j = 0; j < 2; j++) { o.h[j].n *= 0.72f; o.k[j].n *= 0.83f; } }   /* the game's fire, a day's share of build/eco's */
    *c = o;
}

static void mix_in(eslot_t *s, float t, float m)               /* newcomers join the nearest kind */
{
    int b = fabsf(s[0].t - t) < fabsf(s[1].t - t) ? 0 : 1;
    float tot = s[b].n + m;
    s[b].t = (s[b].t * s[b].n + t * m) / tot; s[b].n = tot;
}

/* ---------- your food in the cells (LIFE.md step 9) ----------
 * The game has no item containers yet, so your food in the world is your fields: a crop (a ripe one 4 food units, a young
 * one 1-2). A chest is a loot chest that holds nothing of yours, so it is no food; a place to store food (a granary, a
 * barn: the sealed answer, life.h LIFE_SEALED) is not built yet. The sweep reads the
 * edits (the blocks you placed) SWEEP_N a frame; a whole pass gives each live cell its food code and its lights (a placed
 * light counts 4 steps, up to 15: the fright of a new light, life.h) and the nearest open store to you. When the 3x3
 * moves the pass starts again. The cell's days then run life.h's rules (store_day). */
#define SWEEP_N  128
#define SWEEP_R2 (24 * 24)                 /* the nearest open store is looked for within 24 blocks of you */
static uint16_t swi;                       /* the sweep's place in the edits */
static uint16_t swf[3][3];                 /* this pass's food, in 1/16 units (open ones 16 a unit, a sealed one 1) */
static bool lvalid;                        /* a whole pass since the cells moved (before it, a light is not new) */
static uint8_t swl[3][3], llight[3][3];    /* this pass's lights and the last whole pass's */
static struct { int16_t x, z; uint8_t y; uint16_t d; } swb, nst;   /* the nearest open store this pass and the last (d 0xFFFF: none) */

static void sweep_reset(void)
{
    swi = 0; memset(swf, 0, sizeof swf); memset(swl, 0, sizeof swl); swb.d = 0xFFFF;
}

static void sweep(void)
{
    if (lcx == NONE) return;
    int px = ffloor(P.x), pz = ffloor(P.z);
    for (int k = 0; k < SWEEP_N; k++) {
        if (swi >= nedits) {                                    /* scan: kept (lights, crops) */ /* a whole pass: the cells get it */
            for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
                live[i][j].food = code_of((float)swf[i][j] * (1.0f / 16) / FOOD_DIV, 0x8000);
                if (lvalid && swl[i][j] > llight[i][j]) live[i][j].tame &= 0x0F;   /* a light newer than the last pass's: the fright is new */
                llight[i][j] = swl[i][j];
            }
            nst = swb; lvalid = true;
            sweep_reset();
            return;
        }
        const edit_t *e = &edits[swi++];
        int x = edit_x(e), z = edit_z(e), i = (x >> 5) - lcx + 1, j = (z >> 5) - lcz + 1, b = edit_block(e->b), open;
        if ((unsigned)i > 2 || (unsigned)j > 2 || b >= NBLOCK) continue;
        if (bflag[b] & F_LIGHT) { int l = swl[i][j] + 4; swl[i][j] = (uint8_t)(l > 15 ? 15 : l); continue; }
        if (b == CROP0) open = 16; else if (b == CROP1) open = 32; else if (b == CROP2) open = 64;
        else continue;                                          /* (a chest here holds nothing: an emptied loot chest is no food) */
        swf[i][j] = (uint16_t)(swf[i][j] < 65535 - open ? swf[i][j] + open : 65535);
        int d = (x - px) * (x - px) + (z - pz) * (z - pz);
        if (d <= SWEEP_R2 && d < swb.d) { swb.x = (int16_t)x; swb.z = (int16_t)z; swb.y = e->y; swb.d = (uint16_t)d; }
    }
}

int eco_mousers(int cx, int cz)            /* pets in the cell (x >> 5, z >> 5) that take mice (an owl, a fox: R9) */
{
    int n = 0;
    for (int i = 0; i < MAX_PETS; i++) {
        const pet_t *pt = &M.pets[i];
        n += (pt->type == MOB_FOX || pt->type == MOB_OWL) && (ffloor(pt->x) >> 5) == cx && (ffloor(pt->z) >> 5) == cz;
    }
    return n;
}
static int nib(float x, uint32_t r) { int c = (int)floorf(x < 0 ? 0 : x > 15 ? 15 : x), f = c + (x > 15 ? 0 : unit(r) < x - (float)c); return f > 15 ? 15 : f; }

static void store_day(ecell_t *e, int cx, int cz, uint32_t r)   /* a model day of the mice, the learning and the gene */
{
    float food = amt(e->food) * FOOD_DIV, fed = (float)(e->tame & 15), gene = (float)e->bold;
    int age = e->tame >> 4;
    e->mice = code_of(life_mice_day(amt(e->mice) * FOOD_DIV, food, (float)eco_mousers(cx, cz)) / FOOD_DIV, hash4((int)r, 30, 0, 62));
    life_bold_day(&fed, &gene, food, (float)bold_base(cx, cz));
    e->tame = (uint8_t)(life_age_day(age, md, false) << 4 | nib(fed, hash4((int)r, 32, 0, 62)));
    e->bold = trait_of(gene / 255.0f, hash4((int)r, 33, 0, 62));
    if (!e->bold) e->bold = 1;
}

/* One model day of the live cells: each by its rules, then a share moves to each neighbour (the far ones give
   theirs too), then floors, the merge of two close kinds and a new one from an empty slot.
   Sliced (root fix, TRIED.md): the day is 9 steps, one a frame, a row of three cells each: (1) each cell by its rules, (2) the
   shares, (3) floors, merge, new kind, and written back. Whole it cost 3.8 ms on the board in one frame; a step is a third of a
   phase, about 0.45 ms. The order of the work is the whole day's, so the result is the same. */
#define LD_STEPS ECO_DAY_STEPS
static ecf_t LA[3][3];                     /* the day being stepped: the cells decoded, then moved, then written back */
static float lout[3][3][2][2];             /* what each cell sends to its neighbours (hunters, grazers) */
static uint8_t lstep;                      /* the next step of the day (0: none begun) */

static void live_step(int day, int k)
{
    const int i = k % 3, ph = k / 3;
    if (ph == 0) {
        float season = 0.5f + 0.5f * sinf((float)year_day() * (6.2832f / 120));
        for (int j = 0; j < 3; j++) {
            int cx = lcx + i - 1, cz = lcz + j - 1;
            decode(&live[i][j], &LA[i][j]);
            cell_clim(cx, cz, &LA[i][j].c, &LA[i][j].w);
            cell_day(&LA[i][j], season, fire_since(cx * ECO_C + ECO_C / 2, cz * ECO_C + ECO_C / 2) == 0);
            for (int s = 0; s < 2; s++) { lout[i][j][0][s] = LA[i][j].h[s].n * MU; lout[i][j][1][s] = LA[i][j].k[s].n * MU; }
        }
    } else if (ph == 1) {
        static const int8_t dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
        for (int j = 0; j < 3; j++)
            for (int q = 0; q < 4; q++) {
                int X = i + dx[q], Z = j + dz[q];
                for (int kind = 0; kind < 2; kind++) for (int s = 0; s < 2; s++) {
                    eslot_t *src = kind ? LA[i][j].k : LA[i][j].h;
                    float m = lout[i][j][kind][s];
                    if (m <= 0) continue;
                    if (X >= 0 && Z >= 0 && X < 3 && Z < 3) mix_in(kind ? LA[X][Z].k : LA[X][Z].h, src[s].t, m);
                    src[s].n -= m;
                }
                if (X >= 0 && Z >= 0 && X < 3 && Z < 3) continue;
                ecell_t e;                                       /* a far neighbour sends its share in */
                cell_at(lcx + X - 1, lcz + Z - 1, &e);
                for (int s = 0; s < 2; s++) {
                    if (e.hn[s]) mix_in(LA[i][j].h, e.ht[s] / 255.0f, amt(e.hn[s]) * MU);
                    if (e.kn[s]) mix_in(LA[i][j].k, e.kt[s] / 255.0f, amt(e.kn[s]) * MU);
                }
            }
    } else {
        for (int j = 0; j < 3; j++) {
            ecf_t *c = &LA[i][j];
            ecell_t *e = &live[i][j];
            uint32_t r = hash4(day, lcx + i, lcz + j, 61);
            #define R(k) hash4((int)r, k, 0, 62)
            for (int kind = 0; kind < 2; kind++) {
                eslot_t *s = kind ? c->k : c->h;
                for (int j2 = 0; j2 < 2; j2++) { if (s[j2].n < 0) s[j2].n = 0; s[j2].n += IMM; s[j2].t = clamp01(s[j2].t); }
                if (s[0].n > 0 && s[1].n > 0 && fabsf(s[0].t - s[1].t) < 0.05f) {   /* close: one kind (Madingley's merge) */
                    float tot = s[0].n + s[1].n; s[0].t = (s[0].t * s[0].n + s[1].t * s[1].n) / tot; s[0].n = tot; s[1].n = 0;
                }
                for (int j2 = 0; j2 < 2; j2++)                       /* an empty slot: a new kind, a little unlike the other */
                    if (s[j2].n < 1e-4f && s[1 - j2].n > 1e-2f) { s[j2].t = clamp01(s[1 - j2].t + (R(kind * 2 + j2) & 1 ? -0.08f : 0.08f)); s[j2].n = 1e-4f; }
                uint8_t *n = kind ? e->kn : e->hn, *t = kind ? e->kt : e->ht;
                for (int j2 = 0; j2 < 2; j2++) { n[j2] = code_of(s[j2].n, R(4 + kind * 4 + j2)); t[j2] = trait_of(s[j2].t, R(6 + kind * 4 + j2)); }
            }
            e->P = code_of(c->P < 0 ? 0 : c->P, R(20)); e->L = code_of(c->L < 0 ? 0 : c->L, R(21));
            e->N = code_of(c->N < 0 ? 0 : c->N, R(22)); e->F = code_of(c->F < 0 ? 0 : c->F, R(23));
            lbody[i][j] = body_day(lcx + i - 1, lcz + j - 1, lbody[i][j], e, R(24));
            store_day(e, lcx + i - 1, lcz + j - 1, R(25));
            #undef R
        }
    }
}

/* the 3x3 round (cx, cz): cells kept move over, left ones are parked, new ones come from the kept or the settled */
static void recentre(int cx, int cz)
{
    ecell_t n[3][3];
    uint16_t nb[3][3] = {{0}};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
        int x = cx + i - 1, z = cz + j - 1, k;
        if (is_live(x, z)) { n[i][j] = live[x - lcx + 1][z - lcz + 1]; nb[i][j] = lbody[x - lcx + 1][z - lcz + 1]; }
        else if ((k = find_mem(x, z)) >= 0) { faded(&mem[k], &n[i][j]); nb[i][j] = body_faded(&mem[k]); mem[k].cx = NONE; }
        else {
            int hx, hy, hz;
            settled(x, z, &n[i][j]);
            if (home.pend && guide_home(&hx, &hy, &hz) && hx >> 5 == x && hz >> 5 == z) { n[i][j].bold = home.bold; n[i][j].tame = home.tame; home.pend = false; }
        }
    }
    sweep_reset(); memset(llight, 0, sizeof llight); lvalid = false;
    if (lstep) { lstep = 0; md--; }                             /* the cells moved under a day half done: it is done again */
    if (lcx != NONE)
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
            int x = lcx + i - 1, z = lcz + j - 1;
            if (x < cx - 1 || x > cx + 1 || z < cz - 1 || z > cz + 1) park(x, z, &live[i][j], lbody[i][j]);
        }
    memcpy(live, n, sizeof live); memcpy(lbody, nb, sizeof lbody);
    lcx = (int16_t)cx; lcz = (int16_t)cz;
}

void eco_clear(void)
{
    memset(mem, 0, sizeof mem);
    for (int i = 0; i < ECO_MEM; i++) mem[i].cx = NONE;
    lcx = NONE; md = -1; lstep = 0;
    home.pend = false; nst.d = 0xFFFF; sweep_reset(); memset(llight, 0, sizeof llight); lvalid = false;
}

void eco_tick(void)
{
    if (!in_world) return;
    int cx = ffloor(P.x) >> 5, cz = ffloor(P.z) >> 5;
    int32_t d = model_day();
    if (md < 0 || d < md || d - md > 120) {                     /* a world loaded, or a year away: start from the kept */
        if (lcx != NONE) for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) park(lcx + i - 1, lcz + j - 1, &live[i][j], lbody[i][j]);
        lcx = NONE; md = d; lstep = 0;
    }
    if (lcx != cx || lcz != cz) recentre(cx, cz);
    sweep();
    if (md < d || lstep) {                                      /* one step of a model day a frame (LD_STEPS of them make the day), until caught up */
        if (!lstep) md++;
        live_step(md, lstep);
        lstep = lstep + 1 == LD_STEPS ? 0 : lstep + 1;
    }
}

int eco_count(int x, int z, int kind)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    const uint8_t *n = kind == EK_HUNTER ? e.kn : e.hn;
    float v = (amt(n[0]) + amt(n[1])) / (kind == EK_HUNTER ? ECO_K_MEAN : ECO_H_MEAN) * 128;
    return v > 255 ? 255 : (int)v;
}

int eco_usual(int x, int z, int kind)
{
    ecell_t e;
    settled(x >> 5, z >> 5, &e);
    const uint8_t *n = kind == EK_HUNTER ? e.kn : e.hn;
    float v = (amt(n[0]) + amt(n[1])) / (kind == EK_HUNTER ? ECO_K_MEAN : ECO_H_MEAN) * 128;
    return v > 255 ? 255 : (int)v;
}

int eco_trait(int x, int z, int kind, uint32_t r)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    const uint8_t *n = kind == EK_HUNTER ? e.kn : e.hn, *t = kind == EK_HUNTER ? e.kt : e.ht;
    float a = amt(n[0]) / eco_mass_kg(t[0] / 255.0f), b = amt(n[1]) / eco_mass_kg(t[1] / 255.0f);   /* heads: biomass over mass */
    int k = a + b > 0 && unit(r) * (a + b) >= a, v = t[k] + (int)((r >> 4) & 15) - 8;   /* a kind by its heads; one of it a little unlike the next */
    return (v < 0 ? 0 : v > 255 ? 255 : v) | (t[k] > t[!k]) << 8;
}

int eco_plants(int x, int z)
{
    ecell_t e, s;
    if (!is_live(x >> 5, z >> 5) && find_mem(x >> 5, z >> 5) < 0) return 128;   /* a far cell is its settled one */
    cell_at(x >> 5, z >> 5, &e);
    settled(x >> 5, z >> 5, &s);
    int v = 128 + (e.P - s.P) * 8;                             /* 16 codes a doubling: 128 the same, 256 twice, 0 half */
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

int eco_soil(int x, int z)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    return e.N;
}

int eco_rot(int x, int z)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    return e.F;
}

void eco_poke(int x, int z, int dp, int rot)
{
    int cx = x >> 5, cz = z >> 5;
    if (!is_live(cx, cz)) return;
    ecell_t *e = &live[cx - lcx + 1][cz - lcz + 1], s;
    settled(cx, cz, &s);
    if (dp != INT16_MIN) e->P = (uint8_t)(s.P + dp < 1 ? 1 : s.P + dp > 255 ? 255 : s.P + dp);
    if (rot >= 0) e->F = (uint8_t)rot;
}

static uint8_t code_for_count(int count, float mean)   /* the code whose amount makes eco_count answer count */
{
    float a = (float)count / 128.0f * mean;
    return a <= 0 ? 0 : (uint8_t)(log2f(a) * 16 + 224.5f);
}

void eco_poke_life(int x, int z, int hunters, int ktrait, int grazers, int bold)
{
    int cx = x >> 5, cz = z >> 5;
    if (!is_live(cx, cz)) return;
    ecell_t *e = &live[cx - lcx + 1][cz - lcz + 1];
    e->kn[0] = code_for_count(hunters, ECO_K_MEAN); e->kn[1] = 0; e->kt[0] = (uint8_t)ktrait;
    e->hn[0] = code_for_count(grazers, ECO_H_MEAN); e->hn[1] = 0;
    e->bold = (uint8_t)bold; e->tame = 15 << 4;
}

void eco_killed(int x, int z, int kind, int trait)
{
    int cx = x >> 5, cz = z >> 5;
    if (!is_live(cx, cz)) return;
    ecell_t *e = &live[cx - lcx + 1][cz - lcz + 1];
    uint8_t *n = kind == EK_HUNTER ? e->kn : e->hn, *t = kind == EK_HUNTER ? e->kt : e->ht;
    int j = (t[0] - trait) * (t[0] - trait) <= (t[1] - trait) * (t[1] - trait) ? 0 : 1;
    float v = amt(n[j]) - (kind == EK_HUNTER ? ECO_K_MEAN : ECO_H_MEAN) / 6;   /* one of the usual six out near you */
    n[j] = v > 0 ? code_of(v, hash4(x, z, trait, 63)) : 0;
}

int eco_body(int x, int z, int role)
{
    int cx = x >> 5, cz = z >> 5, i;
    if (is_live(cx, cz)) return bget(lbody[cx - lcx + 1][cz - lcz + 1], role);
    return (i = find_mem(cx, cz)) >= 0 ? bget(body_faded(&mem[i]), role) : 0;
}

int eco_food(int x, int z)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    return (int)(amt(e.food) * FOOD_DIV + 0.5f);
}

int eco_mice(int x, int z)
{
    ecell_t e;
    cell_at(x >> 5, z >> 5, &e);
    float m = amt(e.mice) * FOOD_DIV;
    return m > 255 ? 255 : (int)(m + 0.5f);
}

int eco_bold(int x, int z)
{
    int cx = x >> 5, cz = z >> 5;
    ecell_t e;
    cell_at(cx, cz, &e);
    float light = is_live(cx, cz) ? (float)llight[cx - lcx + 1][cz - lcz + 1] : 0;   /* (a cell not in sight shows no fright) */
    return (int)(life_bold((float)(e.tame & 15), e.tame >> 4, (float)e.bold, light) + 0.5f);
}

int eco_bold_usual(int x, int z)
{
    ecell_t e;
    settled(x >> 5, z >> 5, &e);
    return (int)(life_bold((float)(e.tame & 15), e.tame >> 4, (float)e.bold, 0) + 0.5f);
}

bool eco_store_near(int *x, int *y, int *z)
{
    if (nst.d == 0xFFFF) return false;
    *x = nst.x; *y = nst.y; *z = nst.z;
    return true;
}

void eco_harm(int x, int z)
{
    int cx = x >> 5, cz = z >> 5;
    if (!is_live(cx, cz)) return;
    ecell_t *e = &live[cx - lcx + 1][cz - lcz + 1];
    e->tame &= 0xF0;                                           /* what it learned of your food, gone (R7: harm) */
    e->bold = (uint8_t)(e->bold > 40 ? e->bold - 40 : 1);       /* and the gene of those that were bold and met it */
}

size_t eco_size(void) { return 2; }
bool eco_save(void)
{
    uint8_t b[2] = {0, 0};
    int hx, hy, hz;
    if (home.pend) { b[0] = home.bold; b[1] = home.tame; }
    else if (guide_home(&hx, &hy, &hz)) { ecell_t e; cell_at(hx >> 5, hz >> 5, &e); b[0] = e.bold; b[1] = e.tame; }
    return svc_save_write(b, sizeof b);
}
void eco_load(bool there)
{
    uint8_t b[2];
    if (!there || !svc_load_read(b, sizeof b) || !b[0]) return;
    home.bold = b[0]; home.tame = b[1]; home.pend = true;
}

size_t eco_ram(void) { return sizeof live + sizeof lbody + sizeof lcx + sizeof lcz + sizeof md + sizeof mem + sizeof home + sizeof swi + sizeof swf + sizeof swl + sizeof llight + sizeof lvalid + sizeof swb + sizeof nst + sizeof LA + sizeof lout + sizeof lstep; }
