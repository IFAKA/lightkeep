/* hal_bodies.c - body plans from evolution (ALIVE.md step 7): what each land's wild ones evolved into, by a model of
 * selection on a trait, not a hand table. Writes games/lightkeep/eco_plans.h, which kinds.c's kind_plan reads.
 *
 * Each of the 256 lands (kinds.c kind_home: cold 0..15 x wet 0..15) holds three roles, each a histogram of a trait
 * over 0..1 that evolves (adaptive dynamics on a histogram, Dieckmann & Doebeli 1999): logistic growth against what
 * the trait can eat (K), Gaussian competition with like traits (sigma_a), deaths by the trait's way of life, small
 * mutations (a diffusion between neighbouring bins) and a little migration to and from the four neighbouring lands.
 * Every land starts from one ancestor (a generalist at 0.5), so history and the neighbours count. The trait axes
 * are the levers that exclude each other (Hildebrand: a limb's lever is built for force or for speed, not both):
 *
 *   small grazer   0 digs (a short, strong lever) .. 1 hops (long hind feet). A digger sleeps out the winter in its
 *                  burrow (marmots, ground squirrels), but its burrow floods in soaked ground and it is caught away
 *                  from it in the open; a hopper outruns a hunter in the open (McGowan & Collins 2018, bipedal
 *                  hopping in open deserts) but must feed all winter, which twigs above the snow make easier (the
 *                  snowshoe hare). A burrow is also a refuge from the weather, a small edge everywhere.
 *   big grazer     what it eats, by height: 0 roots (the boar), 0.5 grass in the open (the gazelle, long legs to
 *                  run on it, Polly 2010), 1 browse (the deer, an edge animal: browse is richest where a wood is half
 *                  open, least under a closed canopy). Roots and mast need a wet, soft forest floor.
 *   hunter         0 pursues (a fox, long legs on open ground) .. 1 ambushes from cover (a cat, Moore 2017).
 *
 * The plan is the trait range holding most of the land's animals. Checks (exit 1 on a failure):
 *   - the machine: with sigma_a < sigma_K one ancestor branches into two (Dieckmann & Doebeli), with it wider one peak
 *   - each plan where research puts it: hoppers in a hot dry open land, diggers in a cold open one, runners on
 *     open grass, browsers in half-open woods, rooters in wet woods, pursuers in the open, stalkers in closed woods
 *   - each cause, switched off, takes its plan away: no hunters, fewer hoppers; no winter, fewer diggers; no
 *     cover, no stalkers; no wet forest floor, fewer rooters
 *   - every plan holds some of the world (3%+ of the lands, weighted as kind_home finds them in a world: build/kinds)
 *   - games/lightkeep/eco_plans.h is this model's table
 *   and prints how many lands history (the neighbours and the ancestor) changes against a cold start.
 *
 * usage: build/bodies [-v]   TABLE=games/lightkeep/eco_plans.h build/bodies writes the table; -v prints the maps
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../games/lightkeep/eco_plans.h"

#define NB    24                          /* trait bins */
#define NH    16                          /* cold and wet steps */
#define STEPS 1500

enum { R_SMALL, R_BIG, R_HUNT, NR };
enum { OFF_PRED = 1, OFF_WINTER = 2, OFF_COVER = 4, OFF_ROOTS = 8, NO_MIGRATE = 16, FLAT_START = 32 };

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

typedef struct { float T, prod, W, wet; } env_t;   /* tree cover, growth, winter, wet (each 0..1) */

/* A land's climate back from its home (kinds.c kind_home: c = (170 - t) * 15 / 140, w = (m - 60) * 15 / 140) and
 * what grows there (climate.c tree_share: no trees past the tree line nor in a hot desert, more the wetter). */
static env_t env_of(int c, int w, int off)
{
    env_t e;
    float t = 170.0f - (float)c * 140.0f / 15.0f, m = 60.0f + (float)w * 140.0f / 15.0f;
    float s = 0;
    if (!(t < 40 || (t > 145 && m < 110))) { s = clampf((m - 40) * 64 / 130, 0, 80); if (t < 48) s /= 2; }
    e.T = off & OFF_COVER ? 0 : s / 80;
    e.prod = clampf((t - 30) / 90, 0.1f, 1) * clampf(0.3f + m / 200, 0, 1);
    e.W = off & OFF_WINTER ? 0 : clampf((110 - t) / 80, 0, 1);
    e.wet = (float)w / 15;
    return e;
}

static float bump(float d, float s) { return expf(-d * d / (2 * s * s)); }

/* What a trait x can eat here (its carrying capacity) and its deaths by its way of life. */
static void role_fit(int r, const env_t *e, int off, float x, float *K, float *mort)
{
    float open = 1 - e->T, pred = off & OFF_PRED ? 0 : 1;
    if (r == R_SMALL) {
        *K = e->prod;
        *mort = x * e->W * 0.5f * (1 - 0.6f * e->T)              /* a hopper feeds all winter (twigs above the snow help) */
              + x * 0.05f                                       /* no burrow against the weather */
              + (1 - x) * (0.15f * e->wet * e->wet               /* a burrow floods */
                           + pred * open * 0.3f                  /* a digger caught away from it in the open */
                           + e->T * 0.1f);                       /* roots in the way */
    } else if (r == R_BIG) {
        float gr = e->prod * open * 0.8f, br = e->prod * 4 * e->T * (1 - e->T) * 0.6f,
              rr = off & OFF_ROOTS ? 0 : e->prod * e->T * e->wet * 0.8f;
        *K = gr * bump(x - 0.5f, 0.2f) + br * bump(x - 1, 0.2f) + rr * bump(x, 0.2f);
        *mort = 0;
    } else {
        *K = e->prod * (open * bump(x, 0.25f) + e->T * bump(x - 1, 0.25f));
        *mort = 0;
    }
    *K += 1e-4f;
}

/* A land's kinds: the histogram's clusters (each peak and the bins down to the lows either side), the two holding most.
 * a: each one's mean trait (0..255), s2: the second's share of the two (0..255; 0 if one cluster). */
typedef struct { uint8_t a1, a2, s2; } clus_t;
static clus_t clusters(const float *n)
{
    float mx = 0;
    for (int i = 0; i < NB; i++) if (n[i] > mx) mx = n[i];
    float m[NB] = {0}, ma[NB] = {0};                    /* each bin goes to the peak it climbs to */
    for (int i = 0; i < NB; i++) {
        int j = i;
        for (;;) {
            float l = j > 0 ? n[j - 1] : -1, r = j < NB - 1 ? n[j + 1] : -1;
            if (l > n[j] && l >= r) j--; else if (r > n[j]) j++; else break;
        }
        if (n[j] < 0.1f * mx) { float b = -1; for (int k = 0; k < NB; k++) if (n[k] > b) { b = n[k]; j = k; } }   /* a low bump: to the highest */
        m[j] += n[i]; ma[j] += n[i] * ((float)i + 0.5f) / NB;
    }
    int b1 = 0, b2 = -1;
    for (int i = 1; i < NB; i++) if (m[i] > m[b1]) b1 = i;
    for (int i = 0; i < NB; i++) if (i != b1 && m[i] > 0 && (b2 < 0 || m[i] > m[b2])) b2 = i;
    clus_t c;
    c.a1 = (uint8_t)lroundf(255 * ma[b1] / m[b1]);
    if (b2 < 0) { c.a2 = c.a1; c.s2 = 0; }
    else { c.a2 = (uint8_t)lroundf(255 * ma[b2] / m[b2]); c.s2 = (uint8_t)lroundf(255 * m[b2] / (m[b1] + m[b2])); }
    return c;
}

static int plan_at(int r, int a) { return r == R_BIG ? (a < 85 ? 0 : a < 170 ? 1 : 2) : a >= 128; }   /* kinds.c's kind_plan_at */

static int plan_of(int r, const float *n)     /* the main kind's: 0 dig / 1 hop; 0 root, 1 run, 2 browse; 0 pursue / 1 stalk */
{
    return plan_at(r, clusters(n).a1);
}

static float A[NB][NB];
static float sig_a = 0.1f;
/* competition between traits d apart: exp(-(d / sa)^4 / 2), flat-topped. With a Gaussian kernel against a Gaussian K
 * the model is the degenerate case: one smear sqrt(sK^2 - sa^2) wide, never clusters (Pigolotti et al. 2007, Species
 * clustering in competitive Lotka-Volterra models); a kernel flatter than a Gaussian clusters, as real kinds do. */
static void set_comp(float sa) { sig_a = sa; for (int i = 0; i < NB; i++) for (int j = 0; j < NB; j++) { float d = (float)(i - j) / NB / sa; A[i][j] = expf(-d * d * d * d / 2); } }

/* one histogram a step: logistic growth against K, competition, deaths, mutation */
static void step(float *n, const float *K, const float *mort)
{
    float g[NB], o[NB];
    for (int i = 0; i < NB; i++) {
        float C = 0;
        for (int j = 0; j < NB; j++) C += A[i][j] * n[j];
        g[i] = 1 - C / K[i] - mort[i];
    }
    for (int i = 0; i < NB; i++) { n[i] *= expf(0.2f * clampf(g[i], -5, 1)); if (n[i] < 1e-9f) n[i] = 1e-9f; }
    const float mu = 0.004f;
    for (int i = 0; i < NB; i++) o[i] = (1 - 2 * mu) * n[i] + mu * (n[i > 0 ? i - 1 : i] + n[i < NB - 1 ? i + 1 : i]);
    memcpy(n, o, sizeof o);
}

static float H[NH][NH][NB], Kt[NH][NH][NB], Mt[NH][NH][NB];
static clus_t CL[NR][NH][NH];                 /* the world's kinds (off 0) */

/* evolve one role over every land; plans out */
static void evolve(int r, int off, uint8_t plan[NH][NH])
{
    set_comp(0.1f);
    for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) {
        env_t e = env_of(c, w, off);
        for (int i = 0; i < NB; i++) {
            float x = ((float)i + 0.5f) / NB;
            role_fit(r, &e, off, x, &Kt[c][w][i], &Mt[c][w][i]);
            H[c][w][i] = off & FLAT_START ? 0.01f : 0.05f * bump(x - 0.5f, 0.05f) + 1e-6f;   /* the ancestor: a generalist */
        }
    }
    static float N2[NH][NH][NB];
    for (int s = 0; s < STEPS; s++) {
        for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) step(H[c][w], Kt[c][w], Mt[c][w]);
        if (off & NO_MIGRATE) continue;
        const float mig = 0.01f;                                  /* to and from the four neighbours */
        for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) for (int i = 0; i < NB; i++) {
            float sum = 0; int k = 0;
            if (c > 0) { sum += H[c - 1][w][i]; k++; }
            if (c < NH - 1) { sum += H[c + 1][w][i]; k++; }
            if (w > 0) { sum += H[c][w - 1][i]; k++; }
            if (w < NH - 1) { sum += H[c][w + 1][i]; k++; }
            N2[c][w][i] = (1 - mig) * H[c][w][i] + mig * sum / k;
        }
        memcpy(H, N2, sizeof H);
    }
    for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) {
        plan[c][w] = (uint8_t)plan_of(r, H[c][w]);
        if (!off) CL[r][c][w] = clusters(H[c][w]);
    }
}

static int peaks(const float *n)              /* local highs above a tenth of the highest */
{
    float mx = 0; int k = 0;
    for (int i = 0; i < NB; i++) if (n[i] > mx) mx = n[i];
    for (int i = 0; i < NB; i++) {
        float l = i > 0 ? n[i - 1] : 0, r = i < NB - 1 ? n[i + 1] : 0;
        if (n[i] > 0.1f * mx && n[i] > l && n[i] >= r) k++;
    }
    return k;
}

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* lands holding plan v (build/kinds weighs them as a world holds them) */
static int share(uint8_t p[NH][NH], int v)
{
    int n = 0;
    for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) n += p[c][w] == v;
    return n;
}

static void show(const char *name, uint8_t p[NH][NH], const char *glyph)
{
    printf("%s (rows cold 0..15 down, wet 0..15 across)\n", name);
    for (int c = 0; c < NH; c++) { printf("  "); for (int w = 0; w < NH; w++) putchar(glyph[p[c][w]]); putchar('\n'); }
}

int main(int argc, char **argv)
{
    bool verbose = argc > 1 && !strcmp(argv[1], "-v");

    /* ---------- the machine: branching (Dieckmann & Doebeli 1999) ---------- */
    for (int k = 0; k < 2; k++) {
        float sa = k ? 0.35f : 0.1f, n[NB], K[NB], M[NB] = {0};
        set_comp(sa);
        for (int i = 0; i < NB; i++) { float x = ((float)i + 0.5f) / NB; K[i] = bump(x - 0.5f, 0.2f) + 1e-4f; n[i] = 0.05f * bump(x - 0.5f, 0.05f) + 1e-6f; }
        for (int s = 0; s < 6000; s++) step(n, K, M);
        int pk = peaks(n);
        printf("branching: sigma_a %.2f against sigma_K 0.20: %d peak%s\n", sa, pk, pk == 1 ? "" : "s");
        if (k) CHECK(pk == 1, "a wide competition keeps one peak (%d)", pk);
        else CHECK(pk >= 2, "a narrow competition branches the ancestor (%d peaks)", pk);
    }

    /* ---------- the world ---------- */
    static uint8_t P[NR][NH][NH], Q[NH][NH];
    for (int r = 0; r < NR; r++) evolve(r, 0, P[r]);
    if (verbose) { show("small: d dig, h hop", P[R_SMALL], "dh"); show("big: o root, r run, b browse", P[R_BIG], "orb"); show("hunter: p pursue, s stalk", P[R_HUNT], "ps"); }

    CHECK(P[R_SMALL][2][2] == 1, "a hot dry open land's small grazer hops");
    CHECK(P[R_SMALL][12][4] == 0, "a cold open land's small grazer digs");
    CHECK(P[R_SMALL][10][14] == 1, "a cold wet wood's small grazer hops (twigs over the snow)");
    CHECK(P[R_BIG][7][2] == 1, "open grass: a runner");
    CHECK(P[R_BIG][7][7] == 2, "a half-open wood: a browser");
    CHECK(P[R_BIG][7][13] == 0, "a wet wood: a rooter");
    CHECK(P[R_HUNT][7][3] == 0, "an open land's hunter pursues");
    CHECK(P[R_HUNT][7][13] == 1, "a closed wood's hunter stalks");

    /* ---------- causes off ---------- */
    struct { int r, off, v; const char *what; } cause[] = {
        {R_SMALL, OFF_PRED, 1, "no hunters: fewer hoppers"},
        {R_SMALL, OFF_WINTER, 0, "no winter: fewer diggers"},
        {R_HUNT, OFF_COVER, 1, "no cover: fewer stalkers"},
        {R_BIG, OFF_ROOTS, 0, "no wet forest floor: fewer rooters"},
    };
    for (size_t i = 0; i < sizeof cause / sizeof *cause; i++) {
        evolve(cause[i].r, cause[i].off, Q);
        int a = share(P[cause[i].r], cause[i].v), b = share(Q, cause[i].v);
        printf("cause off: %s (%d to %d lands of 256)\n", cause[i].what, a, b);
        CHECK(b * 4 < a * 3, "%s (%d to %d)", cause[i].what, a, b);
    }

    /* ---------- every plan somewhere ---------- */
    static const char *pn[NR][3] = {{"digger", "hopper"}, {"rooter", "runner", "browser"}, {"pursuer", "stalker"}};
    for (int r = 0; r < NR; r++) for (int v = 0; v < (r == R_BIG ? 3 : 2); v++) {
        int n = share(P[r], v);
        printf("plans: %s %d of 256 lands\n", pn[r][v], n);
        CHECK(n * 100 >= 256 * 3, "%s on 3%%+ of the lands (%d)", pn[r][v], n);
    }

    /* ---------- history ---------- */
    int moved = 0;
    for (int r = 0; r < NR; r++) {
        evolve(r, NO_MIGRATE | FLAT_START, Q);
        for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++) moved += Q[c][w] != P[r][c][w];
    }
    printf("history: %d of 768 land-roles differ with no neighbours and no ancestor\n", moved);

    /* ---------- the table ---------- */
    uint8_t tab[256];
    for (int c = 0; c < NH; c++) for (int w = 0; w < NH; w++)
        tab[c << 4 | w] = (uint8_t)((P[R_SMALL][c][w] ? 0 : EP_DIG) | (P[R_BIG][c][w] == 0 ? EP_ROOT : P[R_BIG][c][w] == 1 ? EP_RUN : EP_BROWSE)
                                    | (P[R_HUNT][c][w] ? EP_STALK : 0));
    const char *out = getenv("TABLE");
    if (out) {
        FILE *f = fopen(out, "w");
        if (!f) { perror(out); return 1; }
        fprintf(f, "/* eco_plans.h - made by build/bodies (TABLE=games/lightkeep/eco_plans.h build/bodies), not by hand: the body\n"
                   " * plan each land's wild ones evolved (hal/hal_bodies.c), by home (kinds.c kind_home: cold << 4 | wet). */\n"
                   "#ifndef LK_ECO_PLANS_H\n#define LK_ECO_PLANS_H\n"
                   "#define EP_DIG    1                        /* the small grazer digs (else it hops) */\n"
                   "#define EP_BIG    6                        /* the big grazer: */\n"
                   "#define EP_RUN    0                        /*   runs on open grass */\n"
                   "#define EP_BROWSE 2                        /*   browses */\n"
                   "#define EP_ROOT   4                        /*   roots */\n"
                   "#define EP_STALK  8                        /* the hunter stalks (else it pursues) */\n"
                   "static const unsigned char eco_plans[256] = {\n");
        for (int i = 0; i < 256; i++) fprintf(f, "%s%d,%s", i % 16 ? " " : "    ", tab[i], i % 16 == 15 ? "\n" : "");
        fprintf(f, "};\n/* each land's two kinds per role (small grazer, big grazer, hunter): the main one's body trait, the second's,\n"
                   " * and the second's share of the wild ones (0..255); the trait runs 0 dig..255 hop, 0 root..128 run..255 browse,\n"
                   " * 0 pursue..255 stalk (kinds.c draws and names a wild one from its own) */\n"
                   "static const unsigned char eco_kinds[256][3][3] = {\n");
        for (int i = 0; i < 256; i++) {
            fprintf(f, "    {");
            for (int r = 0; r < NR; r++) { clus_t c = CL[r][i >> 4][i & 15]; fprintf(f, "{%d, %d, %d}%s", c.a1, c.a2, c.s2, r < NR - 1 ? ", " : ""); }
            fprintf(f, "},\n");
        }
        fprintf(f, "};\n#endif\n");
        fclose(f);
        printf("wrote %s\n", out);
    } else {
        int diff = 0;
        for (int i = 0; i < 256; i++) diff += tab[i] != eco_plans[i];
        for (int i = 0; i < 256; i++) for (int r = 0; r < NR; r++) {
            clus_t c = CL[r][i >> 4][i & 15];
            diff += c.a1 != eco_kinds[i][r][0] || c.a2 != eco_kinds[i][r][1] || c.s2 != eco_kinds[i][r][2];
        }
        CHECK(diff == 0, "eco_plans.h is this model's (%d lands differ: TABLE=games/lightkeep/eco_plans.h build/bodies)", diff);
    }

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
