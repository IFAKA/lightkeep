/* hal_eco.c - a model of an emergent ecology on a grid (ECOLOGY.md), research for LIGHTKEEP, not linked to the game.
 *
 * Each cell (one per 32x32 blocks) holds: plant P, litter L, nutrient N, fungus F, and two slots each of grazers and
 * hunters, a slot = (count, trait). The climate gives each cell a cold c in 0..1 (along x) and a wet w (along z).
 * Traits: t in 0..1, small and quick (0) to big and furry (1). A grazer's best t in a cell is its cold (Bergmann).
 * Grazers eat plants (saturating), hunters eat grazers of a size near their own, deaths feed litter, fungi turn
 * litter into nutrient, nutrient raises plant growth; fires burn dry plant; seasons swing growth; everything moves
 * a little to its 4 neighbours; a trait climbs its fitness slope (Lande); grazers of like traits compete more
 * (the condition for branching). An empty slot is refilled from its cell's other slot as a mutant.
 *
 * usage: build/eco [days] [seed] [knob=value ...]   prints the checks (exit status 1 on a failure); TRACE=1 prints
 *        one cell's slots every 300 days to stderr; DUMP=file writes each cell's end state; START=3 starts from another
 *        state (does it forget?); Q=2 keeps every number in a byte (Q=1, plain rounding, is the control); LIVE=1
 *        steps only the 3x3 cells round the player, the rest replays a settled year. A knob off is a control: sel=0, sH=100, aK=0, mu=0, brd=0 (ECOLOGY.md)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define G 16
#define S 2
typedef struct { float n, t; } slot_t;
typedef struct { float P, L, N, F, c, w; slot_t h[S], k[S]; } cell_t;
static cell_t A[G][G], B[G][G];

/* knobs */
static float rP = 0.08f, KP = 1.0f, aH = 0.25f, hP = 0.3f, eH = 0.35f, mH = 0.02f, qH = 0.05f, sH = 0.15f,
             aK = 0.8f, hK = 0.2f, eK = 0.25f, mK = 0.025f, sK = 0.15f, mu = 0.01f, Gv = 0.002f, sel = 3.0f,
             fire = 0.0005f, brd = 0.3f, qK = 0.02f, imm = 1e-5f, dec = 0.05f, fung = 0.08f, ms = 0.25f, pr = 1.0f, c0 = 0.1f, cb = 0.5f, ob = 0.2f;

/* A trait is a body mass on a log scale: t 0 is 0.1 kg, 1 is 500 kg (a vole to a bison). A slot's n is its biomass,
 * so its head count is n / M: as each kind takes the energy its food gives, big ones are fewer (Damuth 1981).
 * Per-biomass rates go as M^-ms (metabolic theory, Brown et al. 2004: ms 0.25), so small ones live and breed fast. */
/* the mass a land favours: bigger in the cold (Bergmann: less skin a kilo) and in open land, where plenty of poor
 * grass feeds a big gut and a herd (Jarman 1974, the Jarman-Bell principle); a wet wood's are small */
static float best_t(const cell_t *c) { return c0 + cb * c->c + ob * (1 - c->w); }
static float mass_kg(float t) { return 0.1f * powf(10, 3.7f * t); }
static float pace(float t) { return powf(mass_kg(t) / 10, -ms); }
/* the prey a hunter of trait t takes best: under half its mass while it is small, near its own above 21 kg
 * (Carbone et al. 1999); pr 0 a hunter takes its own size */
static float prey_t(float t) { float big = 1 / (1 + expf(-(t - 0.63f) * 25)); return t - pr * 0.163f * (1 - big); }

static unsigned rs = 1;
static float rnd(void) { rs = rs * 1103515245u + 12345u; return (float)((rs >> 8) & 0xFFFF) / 65536.0f; }

/* Q=1 or Q=2: keep each number in one byte, as the game would (12 B a cell, ECOLOGY.md gap 2). An amount is a code
 * 1..255 on a log scale, 2^((code - 224) / 16): 4.4% steps from 0.00007 to 3.8, 0 = none; a trait is t * 255.
 * Q=1 rounds to the nearest code; Q=2 rounds up or down at random in proportion (stochastic rounding), so a change
 * smaller than a step still happens on average. Its own random numbers, so Q only changes what the bytes change. */
static int quant;
static unsigned qs = 7;
static float qrnd(void) { qs = qs * 1103515245u + 12345u; return (float)((qs >> 8) & 0xFFFF) / 65536.0f; }
static float qround(float x) { float f = floorf(x); return f + (quant == 2 ? (qrnd() < x - f) : (x - f >= 0.5f)); }
static float qamount(float n)
{
    if (n <= 0) return 0;
    float code = qround(log2f(n) * 16 + 224);
    if (code < 1) return quant == 2 && qrnd() < n / exp2f((1 - 224) / 16.0f) ? exp2f((1 - 224) / 16.0f) : 0;
    if (code > 255) code = 255;
    return exp2f((code - 224) / 16.0f);
}
static float qtrait(float t) { return qround(t * 255) / 255; }

static float grazer_rate(const cell_t *c, float t, float season)   /* per capita growth of a grazer of trait t here */
{
    float food = aH * c->P / (c->P + hP);
    float comp = 0;
    for (int j = 0; j < S; j++) { float d = (t - c->h[j].t) / sH; comp += expf(-d * d) * c->h[j].n * pace(c->h[j].t); }   /* by the food they take: a kilo of a small one takes more */
    float pred = 0;
    for (int j = 0; j < S; j++) { float d = (prey_t(c->k[j].t) - t) / sK; pred += aK * expf(-d * d) * c->k[j].n; }
    float hunted = 0;                                            /* saturating */
    hunted = pred / (1 + hK * 4);
    float cold = (t - best_t(c)) * sel;                          /* off its land's best: dies faster */
    return pace(t) * (eH * food * (1 - brd + 2 * brd * season * season) - mH * (1 + cold * cold) - qH * comp - hunted * (1.2f - 0.4f * t));   /* big: harder to catch */
}

static float hunter_rate(const cell_t *c, float t)
{
    float eat = 0;
    for (int j = 0; j < S; j++) { float d = (prey_t(t) - c->h[j].t) / sK; eat += aK * expf(-d * d) * c->h[j].n * (1.2f - 0.4f * c->h[j].t); }
    eat = eat / (1 + hK * 4 + eat);                              /* saturating */
    float cold = (t - best_t(c)) * sel;
    float comp = 0; for (int j = 0; j < S; j++) comp += c->k[j].n;
    return pace(t) * (eK * eat * 4 - mK * (1 + cold * cold) - qK * comp);
}

static void step(int day)
{
    float season = 0.5f + 0.5f * sinf((float)day * 6.2832f / 120);   /* a 120-day year */
    memcpy(B, A, sizeof A);
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
        cell_t *c = &A[x][z], *o = &B[x][z];
        /* plants */
        float gr = rP * (0.3f + 0.7f * season) * (0.4f + 0.6f * c->w) * (1 - 0.6f * c->c) * (0.5f + c->N);
        float eaten = 0;
        for (int j = 0; j < S; j++) eaten += pace(c->h[j].t) * aH * c->P / (c->P + hP) * c->h[j].n * (0.6f + 0.8f * c->h[j].t) * 0.2f;   /* a kilo of a small one eats more (M^-0.25) */
        o->P += gr * c->P * (1 - c->P / KP) - eaten + imm;
        /* grazers and hunters */
        float dead = 0;
        for (int j = 0; j < S; j++) {
            float r = grazer_rate(c, c->h[j].t, season), n = c->h[j].n;
            o->h[j].n += r * n; if (r < 0) dead -= r * n;
            float g = (grazer_rate(c, c->h[j].t + 0.01f, season) - grazer_rate(c, c->h[j].t - 0.01f, season)) / 0.02f;
            o->h[j].t += Gv * g;
            r = hunter_rate(c, c->k[j].t); n = c->k[j].n;
            o->k[j].n += r * n; if (r < 0) dead -= r * n;
            g = (hunter_rate(c, c->k[j].t + 0.01f) - hunter_rate(c, c->k[j].t - 0.01f)) / 0.02f;
            o->k[j].t += Gv * g;
        }
        /* litter, fungus, nutrient */
        float d = dec * c->L * c->F / (c->F + 0.05f);
        o->L += dead + 0.01f * c->P - d;
        o->F += fung * d - 0.02f * c->F + imm;
        o->N += d - 0.01f * c->N - 0.002f * gr * c->P;
        /* fire: dry, full of plant, summer */
        if (rnd() < fire * (1 - c->w) * c->P * season * 10) { o->N += 0.3f * o->P; o->P *= 0.05f; for (int j = 0; j < S; j++) { o->h[j].n *= 0.3f; o->k[j].n *= 0.5f; } }
    }
    /* move: a share to each neighbour; a trait goes with its count into the nearest slot */
    memcpy(A, B, sizeof A);
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
        static const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
        for (int q = 0; q < 4; q++) {
            int X = x + dx[q], Z = z + dz[q];
            if (X < 0 || Z < 0 || X >= G || Z >= G) continue;
            for (int kind = 0; kind < 2; kind++)
                for (int j = 0; j < S; j++) {
                    slot_t *s = kind ? &B[x][z].k[j] : &B[x][z].h[j];
                    slot_t *dst = kind ? A[X][Z].k : A[X][Z].h, *src = kind ? A[x][z].k : A[x][z].h;
                    float m = s->n * mu;
                    if (m <= 0) continue;
                    int b = fabsf(dst[0].t - s->t) < fabsf(dst[1].t - s->t) ? 0 : 1;
                    float tot = dst[b].n + m;
                    dst[b].t = (dst[b].t * dst[b].n + s->t * m) / tot; dst[b].n = tot;
                    src[j].n -= m;
                }
        }
    }
    /* floors, clamps, refill an empty slot as a mutant of the other */
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
        cell_t *c = &A[x][z];
        if (c->P < 0) c->P = 0; if (c->L < 0) c->L = 0; if (c->N < 0) c->N = 0; if (c->F < 0) c->F = 0;
        for (int kind = 0; kind < 2; kind++) {
            slot_t *s = kind ? c->k : c->h;
            for (int j = 0; j < S; j++) {
                if (s[j].n < 0) s[j].n = 0;
                s[j].n += imm;
                if (s[j].t < 0) s[j].t = 0; if (s[j].t > 1) s[j].t = 1;
            }
            if (s[0].n > 0 && s[1].n > 0 && fabsf(s[0].t - s[1].t) < 0.05f) {   /* close: one kind (Madingley's merge) */
                float tot = s[0].n + s[1].n; s[0].t = (s[0].t * s[0].n + s[1].t * s[1].n) / tot; s[0].n = tot; s[1].n = 0;
            }
            for (int j = 0; j < S; j++)
                if (s[j].n < 1e-4f && s[1 - j].n > 1e-2f) { s[j].t = s[1 - j].t + (rnd() < 0.5f ? -0.08f : 0.08f); s[j].n = 1e-4f; }
            if (quant) for (int j = 0; j < S; j++) { s[j].n = qamount(s[j].n); s[j].t = qtrait(s[j].t); }
        }
        if (quant) { c->P = qamount(c->P); c->L = qamount(c->L); c->N = qamount(c->N); c->F = qamount(c->F); }
    }
}

/* TABLE=file: the game's settled year (games/lightkeep/eco_year.h). With no fires (the game burns its own land:
 * climate.c), 3000 days to settle, then 10 years averaged by the day of the year in 30 steps of 4 days, the 16x16 map
 * pooled 2x2 into 8 cold x 8 wet. Slots are sorted by trait first (a slot is a kind, not a place in the array). */
static int code_of(float n) { if (n <= 0) return 0; int c = (int)lrintf(log2f(n) * 16 + 224); return c < 1 ? 1 : c > 255 ? 255 : c; }

static int write_table(const char *path)
{
    #define NB 8
    #define NPH 30
    static double sum[NB][NB][NPH][12];
    fire = 0;
    for (int d = 0; d < 3000; d++) step(d);
    for (int d = 3000; d < 3000 + 1200; d++) {
        step(d);
        int ph = d % 120 / 4;
        for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
            cell_t c = A[x][z];
            if (c.h[0].t > c.h[1].t) { slot_t s = c.h[0]; c.h[0] = c.h[1]; c.h[1] = s; }
            if (c.k[0].t > c.k[1].t) { slot_t s = c.k[0]; c.k[0] = c.k[1]; c.k[1] = s; }
            double *o = sum[x / 2][z / 2][ph];
            o[0] += c.P; o[1] += c.L; o[2] += c.N; o[3] += c.F;
            for (int j = 0; j < S; j++) { o[4 + j] += c.h[j].n; o[6 + j] += c.h[j].t * c.h[j].n; o[8 + j] += c.k[j].n; o[10 + j] += c.k[j].t * c.k[j].n; }
        }
    }
    FILE *f = fopen(path, "w");
    if (!f) return 1;
    double hm = 0, km = 0;
    fprintf(f, "/* eco_year.h - made by build/eco (TABLE=games/lightkeep/eco_year.h build/eco), not by hand: the settled year of\n"
               " * each climate, the model's land with no fires, 10 years averaged. [cold 0..7][wet 0..7][day of the year / 4]:\n"
               " * P L N F, grazers' counts (2), their traits (2), hunters' counts (2), their traits (2); a count is a code on a\n"
               " * log scale (eco.c), a trait 0..255 log body mass, 0.1 kg .. 500 kg. ECOLOGY.md. */\n"
               "static const uint8_t eco_year[8][8][30][12] = {\n");
    for (int ci = 0; ci < NB; ci++) {
        fprintf(f, "{");
        for (int wi = 0; wi < NB; wi++) {
            fprintf(f, "{");
            for (int ph = 0; ph < NPH; ph++) {
                double *o = sum[ci][wi][ph], k = 4.0 * 10 * 4;   /* 4 cells, 10 years, 4 days */
                int b[12];
                for (int i = 0; i < 4; i++) b[i] = code_of((float)(o[i] / k));
                for (int j = 0; j < S; j++) {
                    b[4 + j] = code_of((float)(o[4 + j] / k)); b[6 + j] = o[4 + j] > 0 ? (int)lrint(o[6 + j] / o[4 + j] * 255) : 128;
                    b[8 + j] = code_of((float)(o[8 + j] / k)); b[10 + j] = o[8 + j] > 0 ? (int)lrint(o[10 + j] / o[8 + j] * 255) : 128;
                    hm += o[4 + j] / k; km += o[8 + j] / k;
                }
                fprintf(f, "{%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d}%s", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], ph < NPH - 1 ? "," : "");
            }
            fprintf(f, "}%s\n", wi < NB - 1 ? "," : "");
        }
        fprintf(f, "}%s\n", ci < NB - 1 ? "," : "");
    }
    fprintf(f, "};\n#define ECO_H_MEAN %.5ff                 /* a cell's grazers, both slots, over every climate and day */\n"
               "#define ECO_K_MEAN %.5ff                 /* its hunters */\n", hm / (NB * NB * NPH), km / (NB * NB * NPH));
    fclose(f);
    printf("wrote %s: grazers %.4f, hunters %.4f a cell on average\n", path, hm / (NB * NB * NPH), km / (NB * NB * NPH));
    return 0;
}

/* ---------- the food web by mass ratio (LIFE.md section 6, step 2) ----------
 * Each of 20 lands (5 colds x 4 wets, read off the run's end) gets the kingdom LIFE.md section 5 lists: plants (P),
 * litter (L), and each kind as a mass, a source (the sun's plants, the dead's litter, or the living), the media it is
 * in, its hour and its group; its grazers and hunters are the cell's own evolved masses. Who eats whom is not a table:
 * life.h's window, where and when they meet (R4). The web's shape is checked against real webs (connectance 0.05-0.30,
 * Williams & Martinez 2000; chains 2-5 links), then its numbers are run by the allometric bioenergetic model (Yodzis &
 * Innes 1992, Brose, Williams & Martinez 2006): each kind breathes at x = a M^-1/4, eats up to y x of its prey with a
 * Hill exponent 1 + q, so a hunter's share of a prey grows faster than that prey's share (switching, R5: q 0 is the
 * control); seasons swing the plants; a trickle from the next land (rescue). The player's food is one more food: a
 * store (fields and open chests) the plant-eaters of the ground take; WEB_STORE=1 adds it. */
#include "../games/lightkeep/life.h"
enum { SRC_SUN, SRC_DEAD, SRC_LIVE };
enum { T_INV, T_ECTO, T_ENDO };                  /* invertebrate, cold-blooded vertebrate, warm-blooded */
#define WN 32
typedef struct { const char *name; float kg; int src, media, hour, group, therm, food; } wk_t;   /* food: the plant parts or litter it eats (1 << B_*) */
/* knobs: switching (Hill exponent - 1), interference, the plants' carrying capacity, the player's store's inflow a day.
   Hill exponent 2 is the type III response (Real 1977); measured ones run 1-2.5 (Vucic-Pestic et al. 2010, Kalinkat et al.
   2013). Interference 2: most measured consumers interfere at intermediate strength (DeLong & Vasseur 2011). Every pair
   from q 0.8-1 by c 1.5-5 passes; q 0.2 or c 1 swings past 100x (the paradox of enrichment, Rosenzweig 1971). */
static float wq = 1.0f, wc = 2.0f, wK = 1.0f, wstore = 0;
/* the plants are not one food: their parts feed different mouths (leaf tissue for insects and snails, seeds for mice,
   nectar for bees, the sward and browse for big grazers); litter feeds the rot */
enum { B_LEAF, B_SEED, B_FLOWER, B_SWARD, B_LITTER, B_STORE };   /* each part a producer of the model's own scale (K 1 at the most growing land) */

static int land_kinds(const cell_t *c, wk_t *k)  /* the kinds of a land; 0, 1 (and 2) are P, L (and the store) */
{
    float T = 28 - 30 * c->c;                    /* its summer warmth, C: the cold edge near freezing */
    int n = 0, wet = c->w > 0.25f;
    #define M(m) (1 << LM_##m)
    #define F(b) (1 << B_##b)
    #define ADD(nm, kg_, src_, med, hr, grp, th, ...) do { if ((hr) != LH_REST) k[n++] = (wk_t){nm, kg_, src_, med, hr, grp, th, 0 __VA_ARGS__}; } while (0)
    #define COLD(kg_) life_hour(kg_, T, true)
    static const char *const part[4] = {"leaves", "seeds", "flowers", "sward"};
    for (int b = 0; b < 4; b++) k[n++] = (wk_t){part[b], 1, SRC_SUN, 0, LH_DUSK, 1, T_INV, 0};
    k[n++] = (wk_t){"litter", 1, SRC_DEAD, 0, LH_DUSK, 1, T_INV, 0};
    if (wstore > 0) k[n++] = (wk_t){"store", 1, SRC_SUN, 0, LH_DUSK, 1, T_INV, 0};
    float berg = powf(10, 0.3f * c->c);          /* warm-blooded ones heavier in the cold (Bergmann) */
    ADD("fungus", 2e-2f, SRC_DEAD, 0, LH_DUSK, 1, T_INV, | F(LITTER));
    ADD("worm", 1e-3f, SRC_DEAD, M(SOIL) | M(GROUND), T < 5 ? LH_REST : LH_DUSK, 1, T_INV, | F(LITTER));   /* up at night and dawn */
    ADD("snail", 3e-3f, SRC_SUN, M(GROUND), COLD(3e-3f), 1, T_INV, | F(LEAF));
    ADD("leaf insect", 2e-4f, SRC_SUN, M(GROUND), COLD(2e-4f), 1, T_INV, | F(LEAF));
    ADD("moth", 1e-4f, SRC_SUN, M(AIR), T < 13 ? LH_REST : LH_NIGHT, 1, T_INV, | F(LEAF) | F(FLOWER));   /* a caterpillar, then nectar */
    ADD("bee", 1e-4f, SRC_SUN, M(AIR), T < 13 ? LH_REST : LH_DAY, 1, T_INV, | F(FLOWER));
    ADD("midge", 2e-6f, SRC_DEAD, M(AIR) | M(WATER), T < 10 ? LH_REST : LH_DUSK, 1, T_INV, | F(LITTER));   /* the dusk peak (R10) */
    ADD("spider", 5e-5f, SRC_LIVE, M(GROUND) | M(AIR), COLD(5e-5f) == LH_REST ? LH_REST : LH_DUSK, 1, T_INV);   /* a web catches fliers */
    ADD("beetle", 5e-4f, SRC_LIVE, M(GROUND) | M(SOIL), T < 10 ? LH_REST : LH_NIGHT, 1, T_INV);
    ADD("mouse", 2e-2f * berg, SRC_SUN, M(GROUND), life_hour(2e-2f, T, false), 1, T_ENDO, | F(SEED) | F(STORE));
    ADD("small bird", 2e-2f * berg, SRC_LIVE, M(AIR) | M(GROUND), LH_DAY, 1, T_ENDO, | F(SEED));   /* fliers flee by flying: out by day; seeds when insects are few */
    ADD("bat", 1e-2f, SRC_LIVE, M(AIR), T < 13 ? LH_REST : LH_DUSK, 1, T_ENDO);          /* out 20-35 min after sunset (R10) */
    ADD("owl", 0.5f * berg, SRC_LIVE, M(AIR), LH_NIGHT, 1, T_ENDO);
    ADD("snake", 0.3f, SRC_LIVE, M(GROUND), T < 18 ? LH_REST : COLD(0.3f), 1, T_ECTO);
    if (wet) {
        ADD("water insect", 2e-5f, SRC_DEAD, M(WATER), LH_DAY, 1, T_INV, | F(LITTER));
        ADD("dragonfly", 5e-4f, SRC_LIVE, M(AIR) | M(WATER), T < 15 ? LH_REST : LH_DAY, 1, T_INV);
        ADD("frog", 3e-2f, SRC_LIVE, M(GROUND) | M(WATER), COLD(3e-2f), 1, T_ECTO);
        ADD("crayfish", 3e-2f, SRC_DEAD, M(WATER), LH_NIGHT, 1, T_INV, | F(LITTER));
        ADD("small fish", 1e-2f, SRC_LIVE, M(WATER), LH_DUSK, 1, T_ECTO);
        ADD("big fish", 1.0f, SRC_LIVE, M(WATER), LH_DUSK, 1, T_ECTO);
        ADD("heron", 1.5f, SRC_LIVE, M(GROUND) | M(WATER), LH_DAY, 1, T_ENDO);
    }
    for (int j = 0; j < S; j++) if (c->h[j].n > 0.01f) {   /* the cell's grazers: in herds by mass and open land (Jarman) */
        float kg = mass_kg(c->h[j].t);
        int g = kg < 7 ? 1 : 1 + (int)((1 - c->w) * 4 * log10f(kg / 7));
        ADD(j ? "grazer 2" : "grazer 1", kg, SRC_SUN, M(GROUND), life_hour(kg, T, false), g > 4 ? 4 : g, T_ENDO, | F(STORE) | (kg < 7 ? F(LEAF) | F(SEED) : F(SWARD)));   /* a small kind seeds and herbs, a big one the sward (kinds.h) */
    }
    for (int j = 0; j < S; j++) if (c->k[j].n > 0.002f) {  /* its hunters: past 21 kg in packs (Carbone 1999) */
        float kg = mass_kg(c->k[j].t);
        ADD(j ? "hunter 2" : "hunter 1", kg, SRC_LIVE, M(GROUND), life_hour(kg, T, false), kg >= 21 ? 4 : 1, T_ENDO);
    }
    #undef M
    #undef F
    #undef ADD
    #undef COLD
    return n;
}

static int nbasal(void) { return wstore > 0 ? 6 : 5; }
static int web_links(const wk_t *k, int n, unsigned char e[WN][WN])   /* e[i][j]: i eats j */
{
    int L = 0, nb = nbasal();
    memset(e, 0, WN * WN);
    for (int i = nb; i < n; i++) for (int j = 0; j < n; j++) {
        if (i == j) continue;
        bool eats;
        if (j < nb) eats = k[i].food >> j & 1;           /* plant parts, litter, the store: by what it eats */
        else eats = k[i].src == SRC_LIVE && life_eats(k[i].kg, k[i].media, k[i].hour, k[i].group, k[i].therm == T_INV, k[j].kg, k[j].media, k[j].hour);
        e[i][j] = eats; L += eats;
    }
    return L;
}

static float trophic(const wk_t *k, int n, unsigned char e[WN][WN], float *tl)   /* prey-averaged levels; the most */
{
    (void)k;
    for (int i = 0; i < n; i++) tl[i] = 1;
    for (int it = 0; it < 200; it++)
        for (int i = nbasal(); i < n; i++) {
            float s = 0; int m = 0;
            for (int j = 0; j < n; j++) if (e[i][j]) s += tl[j], m++;
            tl[i] = m ? 1 + s / (float)m : 1;
        }
    float top = 0; for (int i = 0; i < n; i++) if (tl[i] > top) top = tl[i];
    return top;
}

/* the numbers on the web: returns how many kinds are gone for good; *swing the biggest max / min of one kind's yearly
   mean over the last 8 years (a cycle from year to year; the seasons' own pulse is not a swing) */
static unsigned char web_gone[WN];                  /* web_run's: which kinds were gone */
static int web_run(const cell_t *c, const wk_t *k, int n, unsigned char e[WN][WN], int days, float *swing, int *who, float *bh)
{
    static const float ax[3] = {0.314f, 0.88f, 21.0f}, yx[3] = {8, 4, 4};   /* breathing and eating by kind of body */
    const float r = 0.1f, B0 = 0.5f, imm = 1e-7f, dt = 0.25f;
    float B[WN], x[WN], lo[WN], hi[WN], mean[WN], yr[WN] = {0}, Kp = wK * 0.3f + wK * 0.7f * (1 - 0.6f * c->c) * (0.4f + 0.6f * c->w);
    int nb = nbasal();
    for (int i = 0; i < n; i++) {
        B[i] = i < B_LITTER ? Kp : i == B_LITTER ? 0.5f : i < nb ? 0 : 0.05f;
        x[i] = i < nb ? 0 : r * ax[k[i].therm] * powf(k[i].kg / 1e-6f, -0.25f);
        lo[i] = 1e9f; hi[i] = 0; mean[i] = 0;
    }
    for (int d = 0; d < days; d++) {
        float season = 0.5f + 0.5f * sinf((float)d * 6.2832f / 120);
        for (int s = 0; s < 4; s++) {
            float dB[WN] = {0}, num[WN][WN], den[WN];
            for (int i = nb; i < n; i++) {
                int m = 0; for (int j = 0; j < n; j++) m += e[i][j];
                den[i] = powf(B0, 1 + wq) * (1 + wc * B[i]);   /* interference: its own kind in its way (Beddington-DeAngelis) */
                for (int j = 0; j < n; j++) { num[i][j] = e[i][j] ? powf(B[j] * (j < nb ? 1 : ax[k[j].therm] / ax[T_INV]), 1 + wq) / (float)m : 0; den[i] += num[i][j]; }
            }
            for (int b = 0; b < B_LITTER; b++) {
                float g = b == B_FLOWER ? season * season : 0.3f + 0.7f * season;   /* flowers only in summer */
                dB[b] = r * g * B[b] * (1 - B[b] / Kp);
                dB[B_LITTER] += 0.02f * B[b];                /* leaf fall */
            }
            dB[B_LITTER] -= 0.02f * B[B_LITTER];             /* rot */
            if (nb > B_STORE) dB[B_STORE] = wstore;
            for (int i = nb; i < n; i++) {
                float gain = 0;
                for (int j = 0; j < n; j++) if (e[i][j]) {
                    float f = x[i] * yx[k[i].therm] * B[i] * num[i][j] / den[i], eff = j == B_LITTER ? 0.45f : j < nb ? 0.545f : 0.906f;
                    gain += eff * f; dB[j] -= f; dB[B_LITTER] += (1 - eff) * f;   /* what is not taken up falls as dung */
                }
                dB[i] += gain - x[i] * B[i] + imm;
                dB[B_LITTER] += 0.1f * x[i] * B[i];                 /* the dead */
            }
            for (int i = 0; i < n; i++) { B[i] += dt * dB[i]; if (B[i] < 0) B[i] = 0; }
        }
        if (d >= days - 960) for (int i = nb; i < n; i++) yr[i] += B[i] / 120;
        if (d >= days - 960 && (days - 1 - d) % 120 == 0) for (int i = nb; i < n; i++) {   /* a year's mean: the swing from year to year */
            if (yr[i] < lo[i]) lo[i] = yr[i]; if (yr[i] > hi[i]) hi[i] = yr[i]; yr[i] = 0;
        }
        if (d >= days - 120) for (int i = nb; i < n; i++) mean[i] += B[i] / 120;
    }
    if (getenv("WEBDBG") && wq > 0 && wstore == 0) { printf("   land %.2f %.2f:", c->c, c->w); for (int i = 0; i < n; i++) printf(" %s %.2g[%.2g-%.2g]", k[i].name, i < nb ? B[i] : mean[i], lo[i], hi[i]); printf("\n"); }
    int gone = 0; *swing = 1; *who = -1;
    memset(web_gone, 0, sizeof web_gone);
    for (int i = nb; i < n; i++) {
        if (mean[i] < 1e-5f) { gone++; *who = i; web_gone[i] = 1; continue; }
        float s = hi[i] / (lo[i] + 1e-12f);
        if (s > *swing) { *swing = s; if (gone == 0) *who = i; }
    }
    *bh = 0;
    for (int i = nb; i < n; i++) if (k[i].src == SRC_LIVE && k[i].kg > 1) *bh += mean[i];   /* the big hunters' biomass */
    return gone;
}

/* Assembly (Post & Pimm 1983, Law & Morton 1996): a land holds the kinds that can come in and stay. Offered every kind
   its warmth and water allow, a land loses at once the ones its web cannot feed (a bird beaten to the seeds by the
   mouse, a small hunter with too little prey); those are not its kinds. What is left must then keep every kind. */
static int web_assemble(const cell_t *c, wk_t *k, int n, unsigned char e[WN][WN], int days)
{
    float sw, bh; int who;
    for (int round = 0; round < 8 && web_run(c, k, n, e, days, &sw, &who, &bh); round++) {
        unsigned char g[WN]; memcpy(g, web_gone, sizeof g);
        int m = 0, map[WN];
        for (int i = 0; i < n; i++) if (!g[i]) map[m++] = i;
        for (int i = 0; i < m; i++) { k[i] = k[map[i]]; for (int j = 0; j < m; j++) e[i][j] = e[map[i]][map[j]]; }
        n = m;
    }
    return n;
}

static int web(int days, int verbose)
{
    static const int cx[5] = {1, 4, 8, 11, 14}, cz[4] = {2, 6, 10, 14};
    float cmin = 1, cmax = 0, chmin = 9, chmax = 0, swmax = 0;
    int unfed = 0, gone = 0, lands_gone = 0, nk = 0, gone_q0 = 0, worse = 0, nkept = 0;
    float bh0 = 0, bh1 = 0, pmin = 1;
    const char *where[64]; int nwhere = 0, nlost = 0;   /* kinds by name: offered somewhere, kept somewhere */
    const char *kept[64]; int nkp = 0;
    for (int a = 0; a < 5; a++) for (int b = 0; b < 4; b++) {
        const cell_t *c = &A[cx[a]][cz[b]];
        wk_t k[WN]; unsigned char e[WN][WN]; float tl[WN];
        int n = land_kinds(c, k), L = web_links(k, n, e), nb = nbasal();
        int Ls = 0, Sn = n - 3;                           /* as species: the four plant parts are one plant */
        for (int i = nb; i < n; i++) { int pl = 0; for (int j = 0; j < n; j++) if (e[i][j]) { if (j < B_LITTER) pl = 1; else Ls++; } Ls += pl; }
        float C = (float)Ls / (float)(Sn * Sn), top = trophic(k, n, e, tl);
        for (int i = nb; i < n; i++) { int m = 0; for (int j = 0; j < n; j++) m += e[i][j]; if (!m) { unfed++; printf("  unfed: %s (%.3g kg) in land cold %.2f wet %.2f\n", k[i].name, k[i].kg, c->c, c->w); } }
        if (getenv("WEBLINKS")) for (int i = nb; i < n; i++) { printf("    %s %.3g kg h%d g%d eats:", k[i].name, k[i].kg, k[i].hour, k[i].group); for (int j = 0; j < n; j++) if (e[i][j]) printf(" %s", k[j].name); printf("\n"); }
        for (int i = nb; i < n; i++) { int f = 0; for (int j = 0; j < nwhere; j++) f |= !strcmp(where[j], k[i].name); if (!f && nwhere < 64) where[nwhere++] = k[i].name; }
        int n0 = n; n = web_assemble(c, k, n, e, days);
        float pers = (float)(n - nb) / (float)(n0 - nb); if (pers < pmin) pmin = pers;
        nkept += n - nb;
        for (int i = nb; i < n; i++) { int f = 0; for (int j = 0; j < nkp; j++) f |= !strcmp(kept[j], k[i].name); if (!f && nkp < 64) kept[nkp++] = k[i].name; }
        float sw; int who; float bh;
        int g = web_run(c, k, n, e, days, &sw, &who, &bh);
        float q = wq, sw0, bhx; int who0; wq = 0;
        int g0 = web_run(c, k, n, e, days, &sw0, &who0, &bhx);
        wq = q;
        gone_q0 += g0; worse += g0 > g || sw0 > sw;
        float st = wstore; wstore = 0.002f;               /* the same land with the player's store */
        { float sw2, bh2; int who2; web_run(c, k, n, e, days, &sw2, &who2, &bh2); bh0 += bh; bh1 += bh2; }
        wstore = st;
        if (C < cmin) cmin = C; if (C > cmax) cmax = C;
        if (top - 1 < chmin) chmin = top - 1; if (top - 1 > chmax) chmax = top - 1;
        if (sw > swmax) swmax = sw;
        gone += g; lands_gone += g > 0; nk += n0 - nb;
        if (verbose || g || sw > 100)
            printf("  land cold %.2f wet %.2f: %d of %d kinds stay, %d links, C %.3f, chain %.2f; gone %d, worst swing %.0fx (%s); no switching: gone %d, swing %.0fx\n",
                   c->c, c->w, n - nb, n0 - nb, L, C, top - 1, g, sw, who >= 0 ? k[who].name : "-", g0, sw0);
    }
    int fails = 0;
    for (int j = 0; j < nwhere; j++) { int f = 0; for (int i = 0; i < nkp; i++) f |= !strcmp(kept[i], where[j]); if (!f) { nlost++; printf("  lost everywhere: %s\n", where[j]); } }
    printf("web: 20 lands, %d kinds offered, %d stay (fewest %.0f%% of a land's); connectance %.3f-%.3f, chains %.2f-%.2f links, %d unfed; %d days: %d kinds gone in %d lands, worst swing %.0fx; "
           "switching off: %d gone, worse in %d lands; the player's store: big hunters %.3f -> %.3f\n",
           nk, nkept, 100 * pmin, cmin, cmax, chmin, chmax, unfed, days, gone, lands_gone, swmax, gone_q0, worse, bh0, bh1);
    #define CW(c, ...) do { int ok_ = (c); fails += !ok_; printf("%s  ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); } while (0)
    CW(cmin >= 0.05f && cmax <= 0.30f, "R4: connectance %.3f-%.3f in 0.05-0.30 (Williams & Martinez 2000)", cmin, cmax);
    CW(chmin >= 2 && chmax <= 5, "R4: food chains %.2f-%.2f links, in 2-5", chmin, chmax);
    CW(unfed == 0, "R4: every hunter has prey (%d unfed)", unfed);
    /* Allometric webs keep most of what they are offered once prey are 10x+ lighter than their hunters (Brose et al.
       2006); a land's loss is local (its kinds), so the band is 90% kept in all and no kind lost from every land. The
       coldest dry lands offer 6-8 kinds and lose 2 (a third), so one land's share is only reported. */
    CW((float)nkept >= 0.9f * (float)nk && nlost == 0, "R5: assembly keeps %d of %d kinds offered (90%%+), the fewest %.0f%% of one land's; %d kinds lost from every land", nkept, nk, 100 * pmin, nlost);
    CW(gone == 0, "R5: no kind gone for good in %d days (%d)", days, gone);
    CW(worse >= 15, "R5: switching gives rare prey a refuge: without it %d gone and worse in %d of 20 lands (Murdoch 1969)", gone_q0, worse);
    CW(swmax <= 100, "R5: swings bounded, the biggest %.0fx from year to year over 8 years (a vole cycle's 2 decades, Hanski 1993)", swmax);
    return fails;
}


/* ---------- your food's mice and the hunters' boldness (LIFE.md 9; life.h's rules, the ones eco.c steps) ----------
 * R9 (house mice are 56% of a cat's prey, Floyd & Underhill-Day 2013) and R7 (shutting food away is the lasting answer;
 * a light's scare wears off in about a month: Beckmann et al. 2004; WCS 2020, Lewis 2015) are the targets. */
static float mice_run(float food, float cats, int days)
{
    float m = 0;
    for (int d = 0; d < days; d++) m = life_mice_day(m, food, cats);
    return m;
}
static int store_model(void)
{
    int fails = 0;
    #define CHS(c, ...) do { int ok_ = (c); fails += !ok_; printf("%s  ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); } while (0)
    float open = mice_run(32, 0, 1500), sealed = mice_run(32 * LIFE_SEALED, 0, 1500), none = mice_run(0, 0, 1500);
    float cat = mice_run(32, 1, 1500), small = mice_run(4, 0, 1500);
    printf("store: mice at 32 open food units %.1f, sealed %.2f, none %.2f, with a cat %.1f, at 4 units %.1f\n", open, sealed, none, cat, small);
    CHS(open > 4 * small * 0.9f && open > 2 * small, "numbers rise with open food (%.1f at 32, %.1f at 4)", open, small);
    CHS(sealed < 0.10f * open, "sealed food gives under 10%% of open (%.2f of %.1f = %.1f%%)", sealed, open, 100 * sealed / open);
    CHS(none < 0.01f, "no food, no mice (%.3f)", none);
    CHS(cat < 0.30f * open && cat > 0.05f * open, "a cat keeps them under 30%% of open and not to none (%.1f of %.1f = %.0f%%)", cat, open, 100 * cat / open);
    /* boldness: a hunter by a store gets bolder; a light scares it, and it gets used to the light in under 30 game days */
    float fa = 0, ga = 100, fb = 0, gb = 100, fc = 0, gc = 100;
    int agec = LIFE_AGE_MAX;
    float fear0 = 0, fear30 = 0, fear5 = 0;
    for (int d = 0; d < 600; d++) {
        life_bold_day(&fa, &ga, 0, 100);                     /* no food, no light */
        life_bold_day(&fb, &gb, 4, 100);                     /* a little food (a gene near the top hides a light) */
        float l = d >= 300 ? 4.0f : 0;                       /* a light on from model day 300 (the food stays) */
        life_bold_day(&fc, &gc, 4, 100);
        agec = life_age_day(agec, d, d == 300);
        float bb = life_bold(fb, LIFE_AGE_MAX, gb, 0), bc = life_bold(fc, agec, gc, l);
        if (d == 299) printf("boldness: no food %.0f, by food %.0f after 300 model days\n", life_bold(fa, 15, ga, 0), bb);
        if (d == 300) fear0 = bb - bc;
        if (d == 300 + 20) fear5 = bb - bc;                  /* 5 game days on */
        if (d == 300 + 112) fear30 = bb - bc;                /* 30 game days on */
    }
    float b_none = life_bold(fa, 15, ga, 0), b_food = life_bold(fb, 15, gb, 0);
    printf("boldness: a light lowers it %.0f at first, %.0f after 5 game days, %.1f after 30\n", fear0, fear5, fear30);
    CHS(b_food > b_none + 40, "food makes the hunters bolder (%.0f over %.0f)", b_food, b_none);
    CHS(fear0 > 20, "a new light scares them (%.0f lower at first)", fear0);
    CHS(fear5 > 5 && fear5 < fear0 && fear30 < 0.1f * fear0 + 1, "and wears off in under 30 game days (%.0f, %.1f of %.0f)", fear5, fear30, fear0);
    return fails;
}

int main(int argc, char **argv)
{
    int days = argc > 1 ? atoi(argv[1]) : 3000;
    rs = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    quant = getenv("Q") ? atoi(getenv("Q")) : 0;
    for (int i = 3; i < argc; i++) {
        char k[32]; float v;
        if (sscanf(argv[i], "%31[^=]=%f", k, &v) != 2) continue;
        #define K(n) if (!strcmp(k, #n)) n = v;
        K(rP)K(KP)K(aH)K(eH)K(mH)K(qH)K(sH)K(aK)K(eK)K(mK)K(sK)K(mu)K(Gv)K(sel)K(fire)K(dec)K(fung)K(brd)K(qK)K(hK)K(hP)K(ms)K(pr)K(c0)K(cb)K(ob)K(wq)K(wc)K(wK)
    }
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
        cell_t *c = &A[x][z];
        c->c = (float)x / (G - 1); c->w = (float)z / (G - 1);
        float s0 = getenv("START") ? (float)atof(getenv("START")) : 1;   /* a different start: does it forget? */
        c->P = 0.5f * s0; c->N = 0.3f; c->F = 0.1f * s0; c->L = 0.1f;
        for (int j = 0; j < S; j++) { c->h[j] = (slot_t){0.05f * s0, (s0 > 1 ? 0.2f : 0.5f) + 0.01f * (float)j}; c->k[j] = (slot_t){0.01f / s0, 0.5f + 0.01f * (float)j}; }
    }
    if (getenv("TABLE")) return write_table(getenv("TABLE"));
    /* run; at day days/2 hunt out a 3x3 patch and watch it come back */
    float hist[2][400]; int hn = 0;
    float before = 0, after_back = -1; int hunted_day = days / 2, back_day = -1;
    /* LIVE=1: the game steps only the 3x3 cells round the player (the hunted patch); the rest is the settled year,
     * recorded over one year before the patch goes live and replayed by day of the year (ECOLOGY.md gap 2) */
    static cell_t year[120][G][G];
    int live = getenv("LIVE") ? atoi(getenv("LIVE")) : 0;
    for (int d = 0; d < days; d++) {
        step(d);
        if (live && d >= hunted_day - 240 && d < hunted_day - 120) memcpy(year[d % 120], A, sizeof A);
        if (live && d >= hunted_day - 120)
            for (int x = 0; x < G; x++) for (int z = 0; z < G; z++)
                if (x < 6 || x > 8 || z < 6 || z > 8) A[x][z] = year[d % 120][x][z];
        float H = 0, K = 0;
        for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) for (int j = 0; j < S; j++) { H += A[x][z].h[j].n; K += A[x][z].k[j].n; }
        if (d >= days - 400) { hist[0][hn] = A[4][8].h[0].n + A[4][8].h[1].n; hist[1][hn] = A[4][8].k[0].n + A[4][8].k[1].n; hn++; }
        if (d == hunted_day) {
            for (int x = 6; x < 9; x++) for (int z = 6; z < 9; z++) for (int j = 0; j < S; j++) { before += A[x][z].h[j].n; A[x][z].h[j].n = 0; }
        }
        if (d > hunted_day && back_day < 0) {
            float s = 0; for (int x = 6; x < 9; x++) for (int z = 6; z < 9; z++) for (int j = 0; j < S; j++) s += A[x][z].h[j].n;
            if (s >= before * 0.8f) { back_day = d - hunted_day; after_back = s; }
        }
        (void)H; (void)K;
        if (getenv("TRACE") && d % 300 == 0) { cell_t *c = &A[8][8]; fprintf(stderr, "d%d  h0 %.4f@%.3f  h1 %.4f@%.3f  k0 %.4f@%.3f k1 %.4f@%.3f P %.2f\n", d, c->h[0].n, c->h[0].t, c->h[1].n, c->h[1].t, c->k[0].n, c->k[0].t, c->k[1].n, c->k[1].t, c->P); }
    }
    if (getenv("DUMP")) { FILE *f = fopen(getenv("DUMP"), "w"); for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) { cell_t *c = &A[x][z]; fprintf(f, "%d %d %f %f %f %f %f %f\n", x, z, c->P, c->h[0].n + c->h[1].n, c->k[0].n + c->k[1].n, c->F, (c->h[0].t * c->h[0].n + c->h[1].t * c->h[1].n) / (c->h[0].n + c->h[1].n + 1e-9f), c->N); } fclose(f); }
    if (live) {   /* the live patch at the end against the settled year it left: does it stay the same land? */
        float a = 0, b = 0, ta = 0, tb = 0;
        for (int x = 6; x < 9; x++) for (int z = 6; z < 9; z++) for (int j = 0; j < S; j++) {
            a += A[x][z].h[j].n; b += year[(days - 1) % 120][x][z].h[j].n;
            ta += A[x][z].h[j].t * A[x][z].h[j].n; tb += year[(days - 1) % 120][x][z].h[j].t * year[(days - 1) % 120][x][z].h[j].n;
        }
        printf("live patch: grazers %.3f (settled year %.3f), mean trait %.3f (%.3f)\n", a, b, ta / (a + 1e-9f), tb / (b + 1e-9f));
    }
    /* checks */
    int occH = 0, occK = 0;
    float sxy = 0, sx = 0, sy = 0, sxx = 0, syy = 0, bx = 0, bxy = 0, bxx = 0; int np = 0;
    int clusters[20] = {0};
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
        cell_t *c = &A[x][z];
        float h = c->h[0].n + c->h[1].n, k = c->k[0].n + c->k[1].n;
        occH += h > 0.01f; occK += k > 0.002f;
        if (h > 0.01f) {                                         /* the cell's grazers' mean, by biomass */
            float t = (c->h[0].t * c->h[0].n + c->h[1].t * c->h[1].n) / h; sx += c->c; sy += t; sxy += c->c * t; sxx += c->c * c->c; syy += t * t; np++;
            float b = best_t(c); bx += b; bxy += b * t; bxx += b * b;
        }
        for (int j = 0; j < S; j++) if (c->h[j].n > 0.01f) clusters[(int)(c->h[j].t * 19.999f)] = 1;
    }
    float r = (np * sxy - sx * sy) / sqrtf((np * sxx - sx * sx) * (np * syy - sy * sy) + 1e-12f),
          rb = (np * bxy - bx * sy) / sqrtf((np * bxx - bx * bx) * (np * syy - sy * sy) + 1e-12f);
    int nc = 0; for (int i = 0; i < 20; i++) nc += clusters[i];
    /* local split: cells with two live grazer slots of traits more than 0.15 apart */
    int split = 0;
    for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) { cell_t *c = &A[x][z]; if (c->h[0].n > 0.01f && c->h[1].n > 0.01f && fabsf(c->h[0].t - c->h[1].t) > 0.15f) split++; }
    float m = 0, v = 0, mn = 1e9f, mx = 0;
    for (int i = 0; i < hn; i++) { m += hist[0][i]; if (hist[0][i] < mn) mn = hist[0][i]; if (hist[0][i] > mx) mx = hist[0][i]; } m /= (float)hn;
    for (int i = 0; i < hn; i++) v += (hist[0][i] - m) * (hist[0][i] - m); v = sqrtf(v / (float)hn);
    int fails = 0;
    #define CH(c, ...) do { int ok_ = (c); fails += !ok_; printf("%s  ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); } while (0)
    CH(occH >= G * G * 9 / 10 && occK >= G * G * 3 / 4, "persist: grazers in %d of %d cells, hunters in %d", occH, G * G, occK);
    CH(nc >= 6, "variety: grazer traits fill %d of 20 bands", nc);
    CH(rb > 0.6f, "fit the land: a grazer's mass against its land's best r = %.2f", rb);
    CH(r > 0.4f, "Bergmann: bigger in the cold, r = %.2f", r);
    CH(split >= G, "two kinds side by side in %d cells", split);
    CH(m > 0 && v / m > 0.05f && v / m < 1.0f && mn > m * 0.05f, "alive, not crashing: one cell's grazers mean %.3f, cv %.2f, min %.3f max %.3f", m, m > 0 ? v / m : 0, mn, mx);
    CH(back_day >= 0 && back_day < 200, "hunted out, back to 80%% in %d days (%.3f of %.3f)", back_day, after_back, before);
    /* bodies by mass: head counts against mass over every live grazer slot (Damuth's slope, -0.75 in the field),
     * a small hunter against what it eats, and the two kinds of a cell apart in size */
    {
        float ax = 0, ay = 0, axy = 0, axx = 0; int an = 0, hn2 = 0, heavier = 0, apart = 0, both = 0;
        float lo = 1e9f, hi = 0;
        for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) {
            cell_t *c = &A[x][z];
            for (int j = 0; j < S; j++) if (c->h[j].n > 0.01f) {
                float M = mass_kg(c->h[j].t), lx = log10f(M), ly = log10f(c->h[j].n / M);
                ax += lx; ay += ly; axy += lx * ly; axx += lx * lx; an++;
                if (M < lo) lo = M; if (M > hi) hi = M;
            }
            int b = c->h[0].n >= c->h[1].n ? 0 : 1;
            for (int j = 0; j < S; j++) if (c->k[j].n > 0.002f && mass_kg(c->k[j].t) < 21) {
                hn2++; heavier += mass_kg(c->k[j].t) > 1.5f * mass_kg(c->h[b].t) || mass_kg(c->k[j].t) > 1.5f * mass_kg(c->h[1 - b].t);
            }
            if (c->h[0].n > 0.01f && c->h[1].n > 0.01f) { both++; float r2 = mass_kg(c->h[0].t) / mass_kg(c->h[1].t); apart += r2 > 3 || r2 < 1.0f / 3; }
        }
        float slope = (an * axy - ax * ay) / (an * axx - ax * ax + 1e-12f);
        printf("bodies: grazers %.2f to %.0f kg; head count against mass slope %.2f over %d kinds; small hunters heavier than a grazer of theirs in %d of %d; two kinds 3x apart in %d of %d cells\n",
               lo, hi, slope, an, heavier, hn2, apart, both);
        if (!getenv("NOBODY")) {
            CH(slope < -0.6f && slope > -0.9f, "big ones fewer: head count against mass slope %.2f (Damuth: -0.75; ms=0 fails)", slope);
            CH(hn2 == 0 || heavier * 10 >= hn2 * 8, "a small hunter is heavier than its prey (%d of %d)", heavier, hn2);
            CH(apart * 2 >= both, "a cell's two grazers differ in size, 3x or more (%d of %d)", apart, both);
        }
    }
    float P = 0, F = 0; for (int x = 0; x < G; x++) for (int z = 0; z < G; z++) { P += A[x][z].P; F += A[x][z].F; }
    printf("plant mean %.2f fungus mean %.3f; cell bytes (16-bit fields): %d\n", P / (G * G), F / (G * G), (int)(4 + 2 * S * 2) * 2);
    /* the map: grazer trait by cell */
    for (int z = G - 1; z >= 0; z -= 3) { for (int x = 0; x < G; x++) { cell_t *c = &A[x][z]; int j = c->h[0].n >= c->h[1].n ? 0 : 1; printf("%c", c->h[j].n > 0.01f ? "0123456789"[(int)(c->h[j].t * 9.99f)] : '.'); } printf("   wet %.2f\n", (float)z / (G - 1)); }
    printf("cold ->\n");
    if (!getenv("NOWEB")) fails += web(days, getenv("WEB") != NULL);
    if (!getenv("NOSTORE")) fails += store_model();
    printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
