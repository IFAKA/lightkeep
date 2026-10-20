/*
 * hal_works.c - the paper test of milestone 12's layers (HISTORY.md), before any game code: does
 * the game stay a stream of real decisions for a player who rushes, for hundreds of hours, without
 * costs that inflate and without abundance that makes every answer affordable?
 *
 * The layers, each automating the one below and opening a new kind of problem:
 *   keeps    gather (built): a home realm of up to 16, costs (keeps + 1) x a tier, as today
 *   works    a keep crafts instead of gathering: TORCH (wood + ore), LANTERN (wood + 2 stone + 2 ore);
 *            works never draw the network below what open charters ask (the game keeps the books)
 *   marches  lands past the home ring, each with two rules of eight, later three (yields changed, shown
 *            first), dealt as a deck so each is a kind not met in its round;
 *            claimed with LANTERNS (2 + 2 a ring, no tier), up to 4 keeps each on the march's own tier;
 *            the frontier holds FRONT claimed marches not yet mastered (knowledge gates the way out);
 *            farther is richer and its nights cost more without a WATCH (Factorio FFF #129)
 *   roads    a march's store is its own; each ROAD keep in it carries RATE a day to the network
 *   charters a claimed march asks for a generated delivery (a product and a raw it lacks); met, its
 *            rules are mastered once more: what is left of their penalties halves everywhere (knowledge)
 *
 * The economy is in hours of model play; a median site's land gives 1 of each raw an hour.
 * Players see what the game would show (site numbers, rules, costs, stores, rates) and nothing else:
 *   planner: every option on offer, each followed for LOOK hours by the gut rule; the best score
 *   gut:     the first affordable option in the list's order (nearest, first-listed kind)
 * With nothing affordable the player takes a vault or ruin trip (a quarter hour, ore by hand):
 * there is no waiting, by construction; the bands check what the decisions are like.
 *
 * usage: build/balance --works [seeds=60] [-v]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

enum { W, S, O, C, T, L, NRES };       /* wood, stone, ore, crops; torches, lanterns */
enum { WATCH, GRANARY, MINE, ROAD, NK };
enum { ASH, FEN, DEEP, BARE, RICH, WILD, DARK, FLOOD, NRULE };

/* a rule's yield multipliers (W S O C); RICH also doubles the claim; WILD keeps cost 1.5x; DARK nights 2x */
static const double RMUL[NRULE][4] = {
    {1, 1, 2, 0}, {2, .5, 1, 1}, {.5, 2, 1.5, 1}, {0, 1.5, 1, 1},
    {1.5, 1.5, 1.5, 1.5}, {1, 1, 1, 2}, {.8, .8, 2.5, .8}, {1, .5, 1, 3}};

#define HOME_MAX  16
#define MARCH_MAX 4          /* keeps a march holds */
#define NMARCH    320
#define KMAX      (1 + HOME_MAX + NMARCH * MARCH_MAX)
#define HOURS     300.0
#define LOOK      8.0        /* the planner's rollout */
#define BASE      0.8        /* a keep's cost, hours of a median site, per resource it uses, per tier */
#define CLAIM_L   2          /* lanterns to claim a march, + 2 a ring */
#define FRONT     2          /* claimed marches not yet mastered, at most */
#define RATE      3.0        /* what a ROAD carries from its march an hour */
#define WORK_R    1.5        /* products a working keep makes an hour per raw its land gives an hour, inputs allowing */
#define NIGHT     0.12       /* a march's night cost without a WATCH, hours a game hour, per ring */
#define TRIP_H    0.25
#define TRIP_O    1.2        /* ore a trip brings */
#define FOUND_H   0.15
#ifndef GUT_WAIT
#define GUT_WAIT  1.0        /* the gut player adds a working keep when the panel says the next price waits over this */
#endif
#define RICHER    0.3        /* each ring out yields this much more (and asks more, and its nights cost more) */
#define RING_N    10         /* marches a ring */
static const double KMIX[NK][4] = {{0, 1, 1, 0}, {1, 0, 0, 1}, {1, 0, 1, 0}, {0, 1, 0, 1}};   /* the cost each kind leans on */

typedef struct { double land[4]; int region, kind, work; } keep_t;   /* work: 0 gather, T or L */
typedef struct { int set, ring, claimed, nk, roads, watch, mastered, nth; double charter[NRES]; } march_t;
typedef struct {
    double t, pool[1 + NMARCH][NRES];   /* region 0 is the home network */
    keep_t k[KMAX]; int nk, nhome;
    march_t m[NMARCH]; int nm_seen;
    int master[NRULE];                  /* rules mastered */
    int charters, claims, deck[56], deck_n, deck_at, round;
    /* the record */
    int dec, abund, choice[6], kinds[NK];
    double last_new, max_new_gap, claim_t[NMARCH];
} st_t;

static uint32_t rs = 1;
static double frand(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (rs >> 8) / 16777216.0; }
static double lognorm(void) { double u = frand() + 1e-9, v = frand(); return exp(0.5 * sqrt(-2 * log(u)) * cos(6.2831853 * v)); }

#ifndef LIVE
#define LIVE 8               /* mastered marches kept live (keeps added, re-tasked); older ones are settled: as they are, for good */
#endif
#define SETTLED(s, m) ((m)->mastered && (m)->nth <= (s)->charters - LIVE)

static double rule_mul(const st_t *s, int rule, int r)
{
    double m = RMUL[rule][r];
    return m < 1 ? m + (1 - m) * (1 - pow(0.5, s->master[rule])) : m;   /* each mastery halves what is left of the penalty */
}

static void land_for(const st_t *s, int region, double out[4])
{
    for (int r = 0; r < 4; r++) out[r] = lognorm();
    if (region > 0) {
        const march_t *m = &s->m[region - 1];
        for (int r = 0; r < 4; r++) {
            out[r] *= 1 + RICHER * (m->ring - 1);
            for (int u = 0; u < NRULE; u++) if (m->set >> u & 1) out[r] *= rule_mul(s, u, r);
        }
    }
}

/* ---------- the options ---------- */
enum { OP_HOME, OP_CLAIM, OP_MKEEP, OP_WORK, OP_CHARTER, OP_TRIP };
typedef struct { int op, a, b; double land[4]; double cost[NRES]; int region; } opt_t;

static void keep_cost(const st_t *s, int region, int kind, double out[NRES])
{
    memset(out, 0, sizeof(double) * NRES);
    int tier = region ? s->m[region - 1].nk + 1 : s->nhome + 1;
    double mul = region && (s->m[region - 1].set >> WILD & 1) ? 1.5 : 1;
    double off = region && s->m[region - 1].roads ? 0.75 : 1;
    for (int r = 0; r < 4; r++) out[r] = KMIX[kind][r] * BASE * tier * mul * off;
}

static bool afford(const st_t *s, int region, const double c[NRES])
{
    for (int r = 0; r < NRES; r++) if (c[r] > 1e-9 && s->pool[region][r] + (region ? 0 : 0) < c[r] - 1e-9) return false;
    return true;
}

static int options(st_t *s, opt_t *o)
{
    int n = 0, open_n = 0;
    for (int i = 0; i < s->nm_seen; i++) open_n += s->m[i].claimed && !s->m[i].mastered;
    for (int i = 0; i < s->nm_seen; i++) {
        march_t *m = &s->m[i];
        if (!m->claimed) {
            if (open_n >= FRONT) continue;                 /* the frontier holds FRONT unmastered marches */
            opt_t *p = &o[n]; memset(p, 0, sizeof *p);
            p->op = OP_CLAIM; p->a = i; p->region = 0;
            p->cost[L] = (CLAIM_L + 2 * m->ring) * ((m->set >> RICH & 1) ? 2 : 1);
            if (afford(s, 0, p->cost)) n++;
        } else if (m->nk < MARCH_MAX && !SETTLED(s, m)) {
            double land[4]; land_for(s, i + 1, land);
            for (int k = 0; k < NK; k++) {
                opt_t *p = &o[n]; memset(p, 0, sizeof *p);
                p->op = OP_MKEEP; p->a = i; p->b = k; p->region = i + 1; memcpy(p->land, land, sizeof land);
                keep_cost(s, i + 1, k, p->cost);
                if (afford(s, i + 1, p->cost)) n++;
            }
        }
        if (m->claimed && !m->mastered) {
            opt_t *p = &o[n]; memset(p, 0, sizeof *p);
            p->op = OP_CHARTER; p->a = i; p->region = 0;   /* delivered by the network */
            memcpy(p->cost, m->charter, sizeof p->cost);
            if (afford(s, 0, p->cost)) n++;
        }
    }
    if (s->nhome < HOME_MAX) {                            /* two sites on offer, four kinds */
        for (int i = 0; i < 2; i++) {
            double land[4]; land_for(s, 0, land);
            for (int k = 0; k < NK; k++) {
                opt_t *p = &o[n]; memset(p, 0, sizeof *p);
                p->op = OP_HOME; p->b = k; p->region = 0; memcpy(p->land, land, sizeof land);
                keep_cost(s, 0, k, p->cost);
                if (afford(s, 0, p->cost)) n++;
            }
        }
    }
    /* re-tasking: the panel sorts the keeps by their land; the four richest gathering ones can be set to
     * torches or lanterns, the four poorest working ones back to gathering or to the other product */
    int gi[4], wi[4], ng = 0, nwk = 0;
    for (int pass = 0; pass < 2; pass++) {
        int *out = pass ? wi : gi, *cnt = pass ? &nwk : &ng;
        bool used[KMAX] = {0};
        for (int j = 0; j < 4; j++) {
            int best = -1; double bv = 0;
            for (int i = 1; i < s->nk; i++) {
                if (used[i] || (s->k[i].work != 0) != pass || (s->k[i].region && SETTLED(s, &s->m[s->k[i].region - 1]))) continue;
                double lv = s->k[i].land[W] + s->k[i].land[S] + s->k[i].land[O] + s->k[i].land[C];
                if (best < 0 || (pass ? lv < bv : lv > bv)) best = i, bv = lv;
            }
            if (best < 0) break;
            used[best] = 1; out[(*cnt)++] = best;
        }
    }
    for (int j = 0; j < ng + nwk; j++) {
        int i = j < ng ? gi[j] : wi[j - ng];
        static const int task[3] = {0, T, L};
        for (int t = 0; t < 3; t++) {
            if (task[t] == s->k[i].work) continue;
            opt_t *p = &o[n++]; memset(p, 0, sizeof *p);
            p->op = OP_WORK; p->a = i; p->b = task[t];
        }
    }
    return n;
}

/* ---------- time passes ---------- */
static void flow(st_t *s, double h)
{
    double keep_back[NRES] = {0};                        /* works never draw the network below what open charters ask */
    for (int i = 0; i < s->nm_seen; i++)
        if (s->m[i].claimed && !s->m[i].mastered) for (int r = 0; r < 4; r++) keep_back[r] += s->m[i].charter[r];
    for (int i = 0; i < s->nk; i++) {
        keep_t *k = &s->k[i];
        double *pl = s->pool[k->region], av[4];
        for (int r = 0; r < 4; r++) av[r] = fmax(0, pl[r] - (k->region ? 0 : keep_back[r]));
        if (!k->work) {
            for (int r = 0; r < 4; r++) {
                double m = (k->kind == GRANARY && r == C) || (k->kind == MINE && (r == O || r == S)) ? 2 : 1;
                pl[r] += k->land[r] * m * h;
            }
        } else {
            double want = WORK_R * (k->land[W] + k->land[S] + k->land[O] + k->land[C]) / 4 * h, can = want;
            if (k->work == T) { can = fmin(can, fmin(av[W], av[O])); pl[W] -= can; pl[O] -= can; pl[T] += can; }
            else { can = fmin(can, fmin(av[W], fmin(av[S] / 2, av[O] / 2))); pl[W] -= can; pl[S] -= 2 * can; pl[O] -= 2 * can; pl[L] += can; }
        }
    }
    for (int i = 0; i < s->nm_seen; i++) {                /* roads carry to the network; nights cost */
        march_t *m = &s->m[i];
        if (!m->claimed) continue;
        double *pl = s->pool[i + 1], cap = RATE * m->roads * h, tot = 0;
        for (int r = 0; r < NRES; r++) tot += pl[r];
        if (cap > 0 && tot > 0) {
            double f = fmin(1, cap / tot);
            for (int r = 0; r < NRES; r++) { double x = pl[r] * f; pl[r] -= x; s->pool[0][r] += x; }
        }
    }
    s->t += h;
}

static double night_cost(const st_t *s)
{
    double c = 0;
    for (int i = 0; i < s->nm_seen; i++) {
        const march_t *m = &s->m[i];
        if (!m->claimed || m->watch) continue;
        int dark = m->set >> DARK & 1;
        c += NIGHT * m->ring * (dark ? 1 + pow(0.5, s->master[DARK]) : 1) / 3;   /* nights are a third */
    }
    return c;
}

/* The kinds of land come as a deck (Clash's cycle): the 28 pairs of rules shuffled, then the 56 triples,
 * then the triples again; each card is a kind not met in its round. */
static void deal(st_t *s)
{
    int n = 0, want = s->round == 0 ? 2 : 3;
    for (int set = 0; set < 256; set++) if (__builtin_popcount(set) == want) s->deck[n++] = set;
    for (int i = n - 1; i > 0; i--) { int j = (int)(frand() * (i + 1)); int t = s->deck[i]; s->deck[i] = s->deck[j]; s->deck[j] = t; }
    s->deck_n = n; s->deck_at = 0; s->round++;
}

static void see_marches(st_t *s)
{
    int want = s->claims + 3;                            /* the next three past the frontier are on the map */
    while (s->nm_seen < want && s->nm_seen < NMARCH) {
        march_t *m = &s->m[s->nm_seen];
        memset(m, 0, sizeof *m);
        m->ring = 1 + s->nm_seen / RING_N;
        if (s->deck_at >= s->deck_n) deal(s);              /* the next kind of land from the deck */
        m->set = s->deck[s->deck_at++];
        double gap = s->t - s->last_new;                   /* every card is a kind not met in this round */
        if (gap > s->max_new_gap && s->t < 280) s->max_new_gap = gap;
        s->last_new = s->t;
        /* the charter: a product and the raw the march lacks most, scaled by its ring */
        int lack = 0;
        double mul[4] = {1, 1, 1, 1};
        for (int u = 0; u < NRULE; u++) if (m->set >> u & 1) for (int r = 0; r < 4; r++) mul[r] *= RMUL[u][r];
        for (int r = 1; r < 4; r++) if (mul[r] < mul[lack]) lack = r;
        m->charter[frand() < 0.5 ? T : L] = 3 + 2 * m->ring;
        m->charter[lack] = 4 + 3 * m->ring;
        s->nm_seen++;
    }
}

static void apply(st_t *s, const opt_t *p)
{
    for (int r = 0; r < NRES; r++) s->pool[p->region][r] -= p->cost[r];
    switch (p->op) {
    case OP_HOME: case OP_MKEEP: {
        keep_t *k = &s->k[s->nk++];
        memcpy(k->land, p->land, sizeof k->land); k->region = p->region; k->kind = p->b; k->work = 0;
        if (p->op == OP_HOME) s->nhome++;
        else {
            march_t *m = &s->m[p->a]; m->nk++;
            if (p->b == ROAD) m->roads++;
            if (p->b == WATCH) m->watch = 1;
        }
        flow(s, FOUND_H);
        break; }
    case OP_CLAIM: {
        march_t *m = &s->m[p->a]; m->claimed = 1; s->claims++;
        s->claim_t[s->claims - 1] = s->t;
        keep_t *k = &s->k[s->nk++];                      /* its first keep comes with the claim, a ROAD */
        land_for(s, p->a + 1, k->land); k->region = p->a + 1; k->kind = ROAD; k->work = 0;
        m->nk = 1; m->roads = 1;
        see_marches(s);
        flow(s, FOUND_H);
        break; }
    case OP_CHARTER: {
        march_t *m = &s->m[p->a]; m->mastered = 1; m->nth = ++s->charters;
        for (int u = 0; u < NRULE; u++) s->master[u] += m->set >> u & 1;
        flow(s, FOUND_H);
        break; }
    case OP_WORK: s->k[p->a].work = p->b; flow(s, 0.02); break;
    case OP_TRIP: s->pool[0][O] += TRIP_O; flow(s, TRIP_H); break;
    }
    /* the nights the open marches cost come out of the player's hours */
    s->t += night_cost(s) * (p->op == OP_TRIP ? TRIP_H : FOUND_H);
}

static double score(const st_t *s)
{
    double v = s->charters * 10 + s->claims * 4 + s->nk;
    for (int r = 0; r < NRES; r++) v += 0.01 * s->pool[0][r];
    for (int i = 0; i < s->nm_seen; i++) {             /* the open charters' numbers, as the panel shows them */
        const march_t *m = &s->m[i];
        if (!m->claimed || m->mastered) continue;
        double need = 0, got = 0;
        for (int r = 0; r < NRES; r++) if (m->charter[r] > 0) need += m->charter[r], got += fmin(s->pool[0][r], m->charter[r]);
        v += 8 * got / need;
    }
    return v;
}

static const st_t *gut_s;
static int gut_pick(const opt_t *o, int n)
{
    int lw = 0;
    for (int i = 0; i < gut_s->nk; i++) lw += gut_s->k[i].work == L;
    int tw = 0;
    for (int i = 0; i < gut_s->nk; i++) tw += gut_s->k[i].work == T;
    bool want_t = false;                                /* an open charter asks for torches */
    for (int i = 0; i < gut_s->nm_seen; i++) want_t |= gut_s->m[i].claimed && !gut_s->m[i].mastered && gut_s->m[i].charter[T] > 0;
    if (!lw && gut_s->nhome >= 4)                       /* lanterns, by the first gathering keep */
        for (int i = 0; i < n; i++) if (o[i].op == OP_WORK && o[i].b == L && !gut_s->k[o[i].a].work) return i;
    if (want_t && !tw)                                  /* torches, the same way */
        for (int i = 0; i < n; i++) if (o[i].op == OP_WORK && o[i].b == T && !gut_s->k[o[i].a].work) return i;
    /* the first non-work option (nearest, first-listed); re-tasking only when nothing else is on offer */
    /* the panel says what the next price waits on: one more keep on it while that is over 3 h */
    const double *pl = gut_s->pool[0];
    double rate[NRES] = {0};                            /* the panel: what the works make an hour */
    for (int i = 0; i < gut_s->nk; i++) if (gut_s->k[i].work) {
        const keep_t *k = &gut_s->k[i];
        rate[k->work] += WORK_R * (k->land[W] + k->land[S] + k->land[O] + k->land[C]) / 4;
    }
    double wait = 1e9;                                  /* how long the soonest price still unmet waits on them */
    for (int i = 0; i < gut_s->nm_seen; i++) {
        const march_t *m = &gut_s->m[i];
        double nt = 0, nl = 0;
        if (m->claimed && !m->mastered) nt = m->charter[T], nl = m->charter[L];
        else if (!m->claimed) nl = CLAIM_L + 2 * m->ring;
        else continue;
        double w = fmax(fmax(0, nt - pl[T]) / fmax(rate[T], 1e-3), fmax(0, nl - pl[L]) / fmax(rate[L], 1e-3));
        if (w > 0) wait = fmin(wait, w);
    }
    if (wait > GUT_WAIT && wait < 1e8) {                /* the panel says it waits too long */
        double needT = 0, needL = 0;
        for (int i = 0; i < gut_s->nm_seen; i++) {
            const march_t *m = &gut_s->m[i];
            if (m->claimed && !m->mastered) { needT += fmax(0, m->charter[T] - gut_s->pool[0][T]); needL += fmax(0, m->charter[L] - gut_s->pool[0][L]); }
            else if (!m->claimed) needL += fmax(0, CLAIM_L + 2 * m->ring - gut_s->pool[0][L]) / 3;
        }
        int want = needL >= needT ? L : T;
        for (int i = 0; i < n; i++) if (o[i].op == OP_WORK && o[i].b == want && !gut_s->k[o[i].a].work) return i;
    }
    for (int i = 0; i < n; i++) if (o[i].op != OP_WORK) return i;
    return -1;                                          /* nothing else: a trip */
}

static void step(st_t *s, bool plan);

static void rollout(st_t *s, double until)
{
    while (s->t < until) step(s, false);
}

static opt_t O_buf[2][600];
static int depth;

static void step(st_t *s, bool plan)
{
    opt_t *o = O_buf[depth > 0];
    int n = options(s, o);
    int real = 0;
    for (int i = 0; i < n; i++) real += o[i].op != OP_WORK;
    int pick = -1;
    if (plan && n > 0) {
        double best = -1e18;
        depth++;
        for (int i = 0; i < n; i++) {
            static st_t c;
            c = *s;
            uint32_t keep = rs;
            apply(&c, &o[i]);
            rollout(&c, s->t + LOOK);
            rs = keep;
            double v = score(&c) - (o[i].op == OP_WORK ? 1.0 : 0);   /* re-tasking must pay for itself */
            if (v > best) best = v, pick = i;
        }
        /* doing a trip instead of the options is also a choice */
        { static st_t c; c = *s; uint32_t keep = rs; opt_t t = {.op = OP_TRIP}; apply(&c, &t); rollout(&c, s->t + LOOK); rs = keep;
          if (score(&c) > best) pick = -1; }
        depth--;
    } else if (n > 0) { gut_s = s; pick = gut_pick(o, n); }
    if (plan || depth == 0) {                       /* the record: only the real decision */
        if (real >= 2) {
            s->dec++;
            /* abundance: every kind of option affordable, all at once */
            int kinds = 0; bool seen[6] = {0};
            for (int i = 0; i < n; i++) if (o[i].op != OP_WORK && !seen[o[i].op]) seen[o[i].op] = 1, kinds++;
            if (kinds >= 3) s->abund++;
        }
        if (pick >= 0 && real >= 2) s->choice[o[pick].op]++;
        if (pick >= 0 && (o[pick].op == OP_HOME || o[pick].op == OP_MKEEP)) s->kinds[o[pick].b]++;
    }
    if (pick >= 0) apply(s, &o[pick]);
    else { opt_t t = {.op = OP_TRIP}; apply(s, &t); }
}

static void start(st_t *s)
{
    memset(s, 0, sizeof *s);
    keep_t *k = &s->k[s->nk++];                      /* home: keep 0 */
    for (int r = 0; r < 4; r++) k->land[r] = 1;
    k->kind = -1;
    see_marches(s);
}

int works_model(int seeds, bool v)
{
    static st_t s;
    double win = 25, dec_w[2][12] = {{0}}, cl[2][12] = {{0}}, gap_max = 0, abund = 0, decs = 0;
    int choice[6] = {0}, kinds[NK] = {0}, nwin = (int)(HOURS / win);
    double mastered[2] = {0}, h_mid = 0, h_late = 0;
    for (int p = 0; p < 2; p++) {
        for (int sd = 0; sd < seeds; sd++) {
            rs = 0x9E3779B9u ^ (uint32_t)(sd * 2654435761u) ^ (uint32_t)p;
            start(&s);
            int w = 0, last_dec = 0, last_cl = 0;
            while (s.t < HOURS) {
                step(&s, p == 0);
                while (w < nwin && s.t >= (w + 1) * win) {
                    dec_w[p][w] += (s.dec - last_dec) / win; cl[p][w] += s.claims - last_cl;
                    last_dec = s.dec; last_cl = s.claims; w++;
                }
            }
            mastered[p] += s.charters;
            if (p == 0) {                                   /* hours a claim: hours 25-75 against the last 50 */
                int a = 0, b = 0, c = 0;
                for (int i = 0; i < s.claims; i++) { a += s.claim_t[i] >= 25 && s.claim_t[i] < 75; b += s.claim_t[i] >= 250; }
                (void)c;
                h_mid += a; h_late += b;                     /* claims in each 50 h, summed over the seeds */
            }
            if (p == 0) {
                if (s.max_new_gap > gap_max) gap_max = s.max_new_gap;
                abund += s.abund; decs += s.dec;
                for (int i = 0; i < 6; i++) choice[i] += s.choice[i];
                for (int i = 0; i < NK; i++) kinds[i] += s.kinds[i];
            }
            if (v) for (int i = 0; i < s.nm_seen; i++) if (s.m[i].claimed && !s.m[i].mastered) {
                printf("  open march %d ring %d rules %02x charter", i, s.m[i].ring, s.m[i].set);
                for (int r = 0; r < NRES; r++) printf(" %.0f/%.0f", s.m[i].charter[r], s.pool[0][r]);
                printf("\n");
            }
            if (v) printf("%s seed %d: claims %d charters %d keeps %d decisions %d\n", p ? "gut" : "plan", sd, s.claims, s.charters, s.nk, s.dec);
            if (v) { int wt = 0, wl = 0; for (int i = 0; i < s.nk; i++) wt += s.k[i].work == T, wl += s.k[i].work == L;
                     printf("  pool W %.0f S %.0f O %.0f C %.0f T %.0f L %.0f; works T %d L %d; night %.2f h/h\n", s.pool[0][W], s.pool[0][S], s.pool[0][O], s.pool[0][C], s.pool[0][T], s.pool[0][L], wt, wl, night_cost(&s)); }
        }
    }
    printf("works model, %d seeds, %.0f hours (planner / gut)\n", seeds, HOURS);
    printf("  hours        "); for (int w = 0; w < nwin; w++) printf("%5.0f", (w + 1) * win); printf("\n");
    printf("  dec/h plan   "); for (int w = 0; w < nwin; w++) printf("%5.1f", dec_w[0][w] / seeds); printf("\n");
    printf("  claims plan  "); for (int w = 0; w < nwin; w++) printf("%5.1f", cl[0][w] / seeds); printf("\n");
    printf("  claims gut   "); for (int w = 0; w < nwin; w++) printf("%5.1f", cl[1][w] / seeds); printf("\n");
    int tot = 0; for (int i = 0; i < 6; i++) tot += choice[i];
    printf("  planner's choices: home %.0f%% claim %.0f%% march keep %.0f%% work %.0f%% charter %.0f%%\n",
           100.0 * choice[0] / tot, 100.0 * choice[1] / tot, 100.0 * choice[2] / tot, 100.0 * choice[3] / tot, 100.0 * choice[4] / tot);
    double ab = abund / decs, ratio = h_mid / fmax(1, h_late);
    double d0 = dec_w[0][0] / seeds, dl = dec_w[0][nwin - 1] / seeds, dmin = 1e9;
    for (int w = 0; w < nwin; w++) if (dec_w[0][w] / seeds < dmin) dmin = dec_w[0][w] / seeds;
    double sk = mastered[1] / mastered[0];
    int fails = 0;
#define BAND(ok, ...) do { bool _ok = (ok); fails += !_ok; printf("  %s  ", _ok ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); } while (0)
    BAND(dmin >= 1.0 && dl >= 0.7 * d0, "decisions never starve: %.1f/h at the least, the last 25 h %.1f against the first %.1f", dmin, dl, d0);
    BAND(ab < 0.25, "no abundance: every kind of option affordable at once in %.0f%% of decisions (< 25%%)", 100 * ab);
    BAND(ratio >= 0.67 && ratio <= 1.5, "no inflation, no deflation: hours a claim, the last 50 h against hours 25-75: %.1f against %.1f (%.2fx)", 50 * seeds / fmax(1, h_late), 50 * seeds / fmax(1, h_mid), ratio);
    BAND(gap_max <= 10, "a new kind of land (rules not met this round) at least every 10 h through 280 h: longest gap %.1f h", gap_max);
    BAND(sk >= 0.35 && sk <= 0.7, "skill compounds: marches mastered in 300 h, gut %.1f against planner %.1f (%.2f, 0.35-0.7)", mastered[1] / seeds, mastered[0] / seeds, sk);
    int kt = 0; double top = 0; for (int i = 0; i < NK; i++) kt += kinds[i];
    for (int i = 0; i < NK; i++) if ((double)kinds[i] / kt > top) top = (double)kinds[i] / kt;
    printf("  the planner's keeps: WATCH %.0f%% GRANARY %.0f%% MINE %.0f%% ROAD %.0f%%\n", 100.0 * kinds[0] / kt, 100.0 * kinds[1] / kt, 100.0 * kinds[2] / kt, 100.0 * kinds[3] / kt);
    BAND(top < 0.6, "no dominant kind of keep: the planner's most picked %.0f%% (< 60%%)", 100 * top);
    printf("%s: %d bands failed\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
