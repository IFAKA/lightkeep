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

int main(int argc, char **argv)
{
    int days = argc > 1 ? atoi(argv[1]) : 3000;
    rs = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    quant = getenv("Q") ? atoi(getenv("Q")) : 0;
    for (int i = 3; i < argc; i++) {
        char k[32]; float v;
        if (sscanf(argv[i], "%31[^=]=%f", k, &v) != 2) continue;
        #define K(n) if (!strcmp(k, #n)) n = v;
        K(rP)K(KP)K(aH)K(eH)K(mH)K(qH)K(sH)K(aK)K(eK)K(mK)K(sK)K(mu)K(Gv)K(sel)K(fire)K(dec)K(fung)K(brd)K(qK)K(hK)K(hP)K(ms)K(pr)K(c0)K(cb)K(ob)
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
    printf("cold ->\n%d failed\n", fails);
    return fails ? 1 : 0;
}
