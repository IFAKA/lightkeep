/*
 * hal_dark.c - the dark's model (milestone 13, PLAN.md sections 4 and 5): nights against a breeding dark, played by
 * model players, through the game's own rules (siege.c's dark_* functions), so the model is the game's code.
 *
 * A night: R raiders a trail from its nest, shuffled; each is tested at its trail's mouth. Before dusk the player
 * rebuilds up to 2 mouths; at night they stand at one mouth and can change it A times (a reaction stops the raider
 * there). After the player's first change, a raider arriving at the player's mouth walks round, Q of the time, to
 * another mouth its kind passes (the push). A HULK through a WALL breaks it: that mouth reads OPEN for the night.
 * Raiders through lay eggs in their nest; nests breed, rescale to their cap and drift.
 *
 * Policies: static (never changes), gut (random mouths, chases bites), reader (mouths from what it has seen, stands
 * where the expected leak is), planner (reader plus one nest's ripe eggs a night, at a cost of one reaction), full
 * (sees every nest's ripe eggs: what can be shown is enough, KEEPER 3).
 *
 * The HULK's broken wall costs the player about a raider a trail: the bands hold at R 5 with it (gut 53, reader
 * 75, planner 84, full sight 98), where without it they held at R 6 (42 / 66 / 79 / 100). So R = 3 + rung. Against a gut player the broken wall also thins the HULKs (a broken wall lets every kind
 * through, so walls stop favouring them): 14% of the dark, still above an even share (12.5%), so the cycle lives.
 *
 * usage: build/dark                   the bands at R 5 (exit 1 on a failure; last line PASS)
 *        build/dark [flags]           one line per policy, no bands:
 *          --policy static,gut,reader,planner,full   --r N (raiders a trail)   --push Q   --acts A
 *          --scout C (reactions a scouting trip costs)   --good B (held: B bites or fewer)   --seeds N   --nights N
 *          --cap N (nest size)   --defs wall,water,light (a land's defences)   --hulk 0|1 (the broken wall)
 *          --lure 1 --funnel 1|2 --pit N (a NEGATIVE experiment, all off by default: the dark sends a pushed raider to the
 *          weakest-looking mouth; the planner leaves a decoy mouth open (1: where it stands, 2: elsewhere) with a pit that holds
 *          N raiders. Planner held 84 -> 78 (decoy where it stands: it is pinned there all night) or 73-77 (decoy elsewhere),
 *          at push 0.3, R 5, any N. A bluff fights the one-position rule; the push only ever hurts the player.)
 *          --day T --yield K --cost W --wear V (a budget experiment, off by default: the day's T trips mine K materials each,
 *          a scouting trip takes --scout trips, a rebuilt mouth costs W, each raider a defence stops spends V). Findings: at the
 *          game's real scale (T 18, K 2) the ladder is the unbudgeted one (87 / 76 / 54): what is mined does not change the night.
 *          With --wear 1 mining matters up to about one material a raider (4 x R), then saturates. Scouting vs mining is a real
 *          choice only at --scout 3 (planner wins 43% of cells, reader 53%); at 1 trip the planner wins 86% (dominant).)
 *          --gates G (iron gates, off by default: G mouths a night, the leakiest, stop what their defence AND a second one stop).
 *          Planner held by raid size R with G gates: G0 84/48/20 at R 5/7/9, G1 96/77/49, G2 100/97/87 (72 at R 11), G3 about
 *          100 everywhere (too strong: cap at 2). The gut gains little (R7: 27 to 31 with 4), so gates amplify reading, not stats:
 *          gut with 4 gates stays under the planner with none at R 5-8 (60/84, 46/67, 34/48, 26/32). One gate holds about 2
 *          more raiders a trail.)
 *          --sweep LO..HI (runs --r from LO to HI)
 *          --extra E (E trails get one more raider)   --land dark,wild (a region's rules, as the game reads them:
 *          siege.c's dark_land)   --lean T (nests start without trait T)   --sight 1 (SWAMP: raiders seen only
 *          near the player or at the store)   --flood N (N low mouths fill with water at dusk; rebuilt for a reaction)
 *          --deep 1 (the north trail has no mouth: only a fight there)   --trap 1 (stage 3: a pit at the mouth that
 *          leaks most holds the first raider there, then the mouth reads OPEN; prints catches per 100 nights)
 *          --policy guard (stage 4: a guard at each mouth, no player): --grebuild N (mouths reset from what was seen at
 *          dusk, 2)  --gacts N (changes a guard makes at its mouth a night, 2)  --gafter 1 (a guard changes only after
 *          a raider is through, never stopping one)
 *        build/dark --lands       every land and every region's 2 or 3 rules at its table's raiders: one line each,
 *                                 planner 70-92, gut 30-58, 15 apart, full sight 85+, no defence 12 over even (exit 1)
 *        build/dark --fit         prints siege.c's LAND_R4 table (about 50 s)
 *
 * Stage 2's lands (PLAN.md 9.1): a land that takes a defence collapses at first (the reader held 100%: the nests'
 * lean must be the trait that got past the lost defence, not the one it beat); FLOOD on every mouth left no skill
 * (gut 48, planner 52), on the lowest mouth gut 53, planner 80; rules do not add up (SWAMP is easy alone, hard
 * beside DARK), so each region's raiders come from a fitted table. Over the 92 lands: gut 40, reader 70, planner
 * 78, full sight 95.
 *
 * Stage 3's trap (PLAN.md 9.2): a trap in the mouth that leaks most anyway costs the planner 14 points (84 to 70)
 * and the gut 11 (53 to 42): about a bite, a real price but not the night; it catches each single kind about a
 * quarter of the time. A SHADE scout (the ripe eggs without the trip, --scout 0) lifts the planner to 86.
 *
 * Stage 4's guards (PLAN.md 9.3): what a guard may do decides everything. One change a guard that stops the raider
 * and 4 mouths reset at dusk held 93% at R 6 and 84% at R 9 (the band wants under 80), with one defence 69-85% of
 * the picks; a guard that changes only after a raider is through held 20% at R 6 (useless); no change at all, 12%.
 * Two mouths reset at dusk (as the player) and two changes a guard: 98% at R 6, 91% at R 7, 79% at R 8, 66% at R 9,
 * one defence at most 47%: guards hold what the player has mastered and fall off past it.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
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

enum { P_STATIC, P_GUT, P_READER, P_PLANNER, P_FULL, P_GUARD, NPOL };
static const char *pol_name[NPOL] = { "static", "gut", "reader", "planner", "full", "guard" };

typedef struct { int r, acts, scout, good, seeds, nights, cap, hulk, ndefs; int defs[3]; float push; int lean, sight, flood, deep, extra, trap, gacts, grebuild, gafter, lure, funnel, pit, day, yield, cost, wear, gates; } cfg_t;
typedef struct { float bites, held, top, mix[DK_KINDS], luck, choices, caught[DK_KINDS]; } out_t;
static float caught_[DK_KINDS];

#define MAXQ 96
static float seen[4][DK_KINDS], nests[4][DK_KINDS];
static int remc[4][DK_KINDS], cur[4], lay_[4];

static int gate_[4], comp_[4];   /* --gates G: a mouth with an iron gate stops what its defence AND a second one (comp_) stop */
static bool gp(int k, int s) { return dark_pass(k, cur[s] | (gate_[s] ? comp_[s] : 0)); }   /* the game's own mask rule (siege.c dark_mouth) */
static int count_pass(int s, int def) { int n = 0; for (int k = 0; k < DK_KINDS; k++) if (dark_pass(k, def)) n += remc[s][k]; return n; }
static int left_(int s) { int n = 0; for (int k = 0; k < DK_KINDS; k++) n += remc[s][k]; return n; }

static float leak(int pol, int s, int scouted)
{
    if (pol == P_FULL || (pol == P_PLANNER && s == scouted)) return (float)count_pass(s, cur[s]);
    return dark_leak(seen[s], cur[s]) * left_(s);
}
static int stand(int pol, int scouted)
{
    int b = 0;
    for (int s = 1; s < 4; s++) if (leak(pol, s, scouted) > leak(pol, b, scouted)) b = s;
    return b;
}

static void night_one(const cfg_t *c, int pol, uint32_t *rng, int *picks, float *bites_out, float *luck, float *choices)
{
    uint8_t kind[MAXQ], trail[MAXQ], home[MAXQ], dk[MAXQ], dt[MAXQ];
    int n = 0;
    for (int s = 0; s < 4; s++) for (int i = 0; i < c->r + (s < c->extra) && n < MAXQ / 2; i++) { kind[n] = (uint8_t)dark_draw(nests[s], rng); trail[n] = home[n] = (uint8_t)s; n++; }
    for (int i = n - 1; i > 0; i--) { int j = (int)(dark_rand(rng) % (uint32_t)(i + 1)); uint8_t t = kind[i]; kind[i] = kind[j]; kind[j] = t; t = trail[i]; trail[i] = trail[j]; trail[j] = t; home[i] = trail[i]; home[j] = trail[j]; }
    memset(remc, 0, sizeof remc);
    for (int i = 0; i < n; i++) remc[trail[i]][kind[i]]++;
    int nd = n; memcpy(dk, kind, (size_t)n); memcpy(dt, trail, (size_t)n);
    float seen0[4][DK_KINDS]; memcpy(seen0, seen, sizeof seen0);   /* the book judges by what was seen at dusk */

    /* the nest worth a trip: the one whose best mouth still leaks most */
    int scouted = 0; float worst = -1;
    for (int q = 0; q < 4; q++) {
        float m = 2;
        for (int d = 0; d < c->ndefs; d++) { float l = dark_leak(seen[q], c->defs[d]); if (l < m) m = l; }
        if (m > worst) { worst = m; scouted = q; }
    }
    /* before dusk: what each mouth should be, then up to 2 rebuilt (FLOOD: every mouth is WATER at dusk, a rebuild
       is done after it, in the dark, for a reaction) */
    for (int s = 0; s < c->flood; s++) lay_[s] = DEF_WATER;   /* the low mouths */
    if (c->deep) lay_[0] = DEF_OPEN;
    int want[4], gain[4];
    for (int s = 0; s < 4; s++) {
        want[s] = lay_[s]; gain[s] = 0;
        if (pol == P_STATIC || (c->deep && s == 0)) continue;
        if (pol == P_GUT) { want[s] = c->defs[dark_rand(rng) % (uint32_t)c->ndefs]; continue; }
        bool sees = pol == P_FULL || (pol == P_PLANNER && s == scouted);
        float bv = 1e9f;
        for (int d = 0; d < c->ndefs; d++) {
            int def = c->defs[d];
            float v = sees ? (float)count_pass(s, def) : dark_leak(seen[s], def);
            v += def != lay_[s] ? 1e-4f : 0;
            if (v < bv) { bv = v; want[s] = def; }
        }
        if (sees) gain[s] = count_pass(s, lay_[s]) - count_pass(s, want[s]);
    }
    int ch[4], nch = 0;
    for (int s = 0; s < 4; s++) if (want[s] != lay_[s]) ch[nch++] = s;
    for (int i = nch - 1; i > 0; i--) { int j = (int)(dark_rand(rng) % (uint32_t)(i + 1)); int t = ch[i]; ch[i] = ch[j]; ch[j] = t; }
    if (pol == P_PLANNER || pol == P_FULL)
        for (int i = 1; i < nch; i++) for (int j = i; j > 0 && gain[ch[j]] > gain[ch[j - 1]]; j--) { int t = ch[j]; ch[j] = ch[j - 1]; ch[j - 1] = t; }
    int mat = 0;   /* --day T --yield K --cost W: the day's T slots mine K materials each (a scouting trip takes slots); a rebuilt mouth costs W, a night action 1 */
    if (c->day && pol != P_STATIC && pol != P_GUARD) mat = (c->day - (pol == P_PLANNER || pol == P_FULL ? c->scout : 0)) * c->yield;
    int rebuilt = 0;
    for (int i = 0; i < nch && i < (c->day ? 4 : c->flood ? 4 : pol == P_GUARD ? c->grebuild : 2); i++) {
        if (c->day) { if (mat < c->cost) break; mat -= c->cost; }
        lay_[ch[i]] = want[ch[i]]; rebuilt += ch[i] < c->flood;
    }
    for (int s = 0; s < 4; s++) { picks[lay_[s]]++; cur[s] = lay_[s]; }
    for (int s = 0; s < 4; s++) gate_[s] = 0;
    if (c->gates && pol != P_GUARD) {   /* the G gates go to the mouths that leak most (the gut: at random), each with its best second defence */
        int order[4] = { 0, 1, 2, 3 };
        for (int i = 3; i > 0; i--) { int j = (int)(dark_rand(rng) % (uint32_t)(i + 1)); int t = order[i]; order[i] = order[j]; order[j] = t; }
        if (pol != P_GUT) for (int i = 1; i < 4; i++) for (int j = i; j > 0 && leak(pol, order[j], scouted) > leak(pol, order[j - 1], scouted); j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
        for (int i = 0; i < c->gates && i < 4; i++) {
            int s = order[i], b = -1; float bl = 9;
            for (int d = 0; d < c->ndefs; d++) if (c->defs[d] != cur[s]) { float l = pol == P_GUT ? (float)(dark_rand(rng) & 255) : dark_leak(seen[s], c->defs[d]); if (l < bl) { bl = l; b = c->defs[d]; } }
            if (b >= 0) { gate_[s] = 1; comp_[s] = b; }
        }
    }
    int trap = -1;   /* stage 3: a pit in the middle of the mouth that leaks most anyway; it holds the first to come, then reads OPEN */
    if (c->trap && pol != P_STATIC) { trap = scouted; cur[trap] = DEF_OPEN; }

    float born[4][DK_KINDS];
    for (int s = 0; s < 4; s++) for (int k = 0; k < DK_KINDS; k++) born[s][k] = 0;
    int acts = c->day ? mat : pol == P_STATIC || pol == P_GUARD ? 0 : (pol == P_PLANNER || pol == P_FULL) ? c->acts - c->scout : c->acts;
    if (c->flood) acts -= rebuilt;
    int pos = pol == P_GUT ? (int)(dark_rand(rng) % 4) : stand(pol, scouted);
    int pit = 0, dpos = 0;   /* --pit N: the funnel's pit holds the first N raiders to come (a kill zone) */
    if (c->funnel && pol == P_PLANNER) { dpos = c->funnel == 2 ? (pos + 1) % 4 : pos; cur[dpos] = DEF_OPEN; pit = c->pit; }
    int wp = mat;
    bool spent = false;
    int bites = 0, gacts[4] = {c->gacts, c->gacts, c->gacts, c->gacts};   /* guards: one change each, at their own mouth (no push: the player is not there) */
    for (int i = 0; i < n; i++) {
        int s = trail[i], k = kind[i], h = home[i];
        remc[s][k]--;
        if (s == h && spent && s == pos && dark_unit(rng) < c->push) {
            int alt[4], na = 0;
            for (int q = 0; q < 4; q++) if (q != pos && gp(k, q)) alt[na++] = q;
            if (c->lure && na > 1) {   /* --lure 1: the dark reads the mouths and goes to the one that looks weakest (passes most kinds) */
                int wv = -1, wn = 0, w[4];
                for (int a = 0; a < na; a++) {
                    int v = 0; for (int kk = 0; kk < DK_KINDS; kk++) v += dark_pass(kk, cur[alt[a]]);
                    if (v > wv) { wv = v; wn = 0; }
                    if (v == wv) w[wn++] = alt[a];
                }
                memcpy(alt, w, sizeof(int) * (size_t)wn); na = wn;
            }
            if (na && n < MAXQ) {
                int q = alt[dark_rand(rng) % (uint32_t)na], at = i + 4 < n + 1 ? i + 4 : n;
                memmove(kind + at + 1, kind + at, (size_t)(n - at)); memmove(trail + at + 1, trail + at, (size_t)(n - at));
                memmove(home + at + 1, home + at, (size_t)(n - at));
                kind[at] = (uint8_t)k; trail[at] = (uint8_t)q; home[at] = (uint8_t)h; n++;
                remc[q][k]++;
                if (pol != P_GUT && acts > 0) pos = stand(pol, scouted);
                continue;
            }
        }
        if (pit > 0 && s == dpos && !dark_pass(k, cur[s]) == 0 && cur[s] == DEF_OPEN) { pit--; caught_[k]++; for (int j = 0; j < DK_KINDS; j++) seen[s][j] *= 0.97f; seen[s][k] += 1; continue; }
        if (s == trap) { trap = -1; caught_[k]++; if (pol != P_GUT && acts > 0) pos = stand(pol, scouted); continue; }
        bool stopped = !gp(k, s);
        if (c->wear && c->day && stopped) { if (wp >= c->wear) wp -= c->wear; else stopped = false; }   /* --wear W: every raider a defence stops spends W of what was carried; with none left it fails */
        if (!c->sight || s == pos || !stopped) {   /* SWAMP: a raider is seen near the player, or at the store */
            for (int j = 0; j < DK_KINDS; j++) seen[s][j] *= 0.97f;
            seen[s][k] += 1;
        }
        if (c->deep && s == 0 && !stopped && acts > 0 && s == pos) { acts--; stopped = true; spent = true; }   /* DEEP: only a fight */
        if (!stopped && ((acts > 0 && s == pos) || (pol == P_GUARD && !c->gafter && gacts[s] > 0))) {
            int stops[3], ns = 0;
            for (int d = 0; d < c->ndefs; d++) if (!dark_pass(k, c->defs[d])) stops[ns++] = c->defs[d];
            if (ns) {
                if (pol == P_GUT) cur[s] = stops[dark_rand(rng) % (uint32_t)ns];
                else { int b = stops[0]; for (int d = 1; d < ns; d++) if (dark_leak(seen[s], stops[d]) < dark_leak(seen[s], b)) b = stops[d]; cur[s] = b; }
                if (pol == P_GUARD) gacts[s]--; else { acts--; spent = true; }
                stopped = true;
            }
        }
        if (!stopped) {
            bites++;
            if (pol == P_GUARD && c->gafter && gacts[s] > 0) {   /* --gafter 1: a guard changes its mouth only once one is through */
                int b = -1;
                for (int d = 0; d < c->ndefs; d++) if (!dark_pass(k, c->defs[d]) && (b < 0 || dark_leak(seen[s], c->defs[d]) < dark_leak(seen[s], b))) b = c->defs[d];
                if (b >= 0) { cur[s] = b; gacts[s]--; }
            }
            if (c->hulk && cur[s] == DEF_WALL && (k & TR_HULK)) cur[s] = DEF_OPEN;
            if (pol == P_GUT) pos = s;
            dark_lay(k, born[h], rng);
        }
        if (pol != P_GUT && acts > 0) pos = stand(pol, scouted);
    }
    for (int s = 0; s < 4; s++) dark_breed(nests[s], born[s], (float)c->cap);
    dark_drift(nests);
    if (pol != P_STATIC) for (int s = 0; s < 4; s++) lay_[s] = cur[s] == DEF_OPEN ? lay_[s] : cur[s];   /* a broken wall is rebuilt */
    *bites_out = (float)bites;
    dark_book((const float (*)[DK_KINDS])seen0, dk, dt, nd, c->defs, c->ndefs, bites, luck, choices);
}

static out_t run(const cfg_t *c, int pol)
{
    out_t o; memset(&o, 0, sizeof o);
    float mix[DK_KINDS] = { 0 };
    int picks[8] = { 0 };
    memset(caught_, 0, sizeof caught_);
    for (int seed = 0; seed < c->seeds; seed++) {
        uint32_t rng = 0x9e3779b9u * (uint32_t)(seed + 1);
        int nk = 0;
        for (int k = 0; k < DK_KINDS; k++) nk += !(k & c->lean);
        for (int s = 0; s < 4; s++) for (int k = 0; k < DK_KINDS; k++) { nests[s][k] = k & c->lean ? 0 : (float)c->cap / nk; seen[s][k] = 1; }
        for (int s = 0; s < 4; s++) lay_[s] = c->defs[dark_rand(&rng) % (uint32_t)c->ndefs];
        if (c->deep) lay_[0] = DEF_OPEN;
        for (int t = 0; t < c->nights; t++) {
            float b, l, ch;
            night_one(c, pol, &rng, picks, &b, &l, &ch);
            o.bites += b; o.held += b <= c->good; o.luck += l; o.choices += ch;
            if (t >= c->nights - 50) for (int s = 0; s < 4; s++) for (int k = 0; k < DK_KINDS; k++) mix[k] += nests[s][k];
        }
    }
    float nn = (float)c->seeds * c->nights, tp = 0, mx = 0, tm = 0;
    o.bites /= nn; o.held = o.held * 100 / nn; o.luck /= nn; o.choices /= nn;
    for (int d = 0; d < 8; d++) { tp += picks[d]; if (picks[d] > mx) mx = picks[d]; }
    o.top = mx * 100 / tp;
    for (int k = 0; k < DK_KINDS; k++) tm += mix[k];
    for (int k = 0; k < DK_KINDS; k++) o.mix[k] = mix[k] * 100 / tm;
    for (int k = 0; k < DK_KINDS; k++) o.caught[k] = caught_[k] * 100 / nn;   /* catches per 100 nights */
    return o;
}

static void line(const cfg_t *c, int pol, const out_t *o)
{
    printf("R%-2d %-8s bites %5.2f held %3.0f%% top %3.0f%% luck %+5.2f choices %+5.2f mix(0 H S HS L HL SL all)",
           c->r, pol_name[pol], o->bites, o->held, o->top, o->luck, o->choices);
    for (int k = 0; k < DK_KINDS; k++) printf(" %.0f", o->mix[k]);
    if (c->trap) { printf(" caught/100"); for (int k = 0; k < DK_KINDS; k++) printf(" %.0f", o->caught[k]); }
    printf("\n");
}

/* a region's rules by name ("dark,wild": the march's rule bits), and the model set from them as the game reads them */
static int land_bits(const char *v)
{
    int b = 0;
    char buf[128]; snprintf(buf, sizeof buf, "%s", v);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
        int r = 0;
        while (r < NMRULE && strcasecmp(t, march_rule_name[r]) && !(r == MR_FEN && !strcasecmp(t, "fen"))) r++;
        if (r == NMRULE) { fprintf(stderr, "build/dark: no land %s\n", t); return -1; }
        b |= 1 << r;
    }
    return b;
}
static void land_cfg(cfg_t *c, int rules)
{
    dark_land_t l; dark_land(rules, &l);
    c->ndefs = 0;
    for (int d = 1; d <= 4; d <<= 1) if (l.defs & d) c->defs[c->ndefs++] = d;
    c->lean = l.lean; c->push = l.push10 / 10.0f; c->sight = l.sight; c->flood = l.flood; c->deep = l.deep;
    if (l.rich) c->scout = 0;
    if (l.base4) { c->r = l.base4 / 4; c->extra = l.base4 % 4; }
}

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void defaults(cfg_t *c)
{
    *c = (cfg_t){ .r = 5, .acts = 5, .scout = 1, .good = 5, .seeds = 60, .nights = 300, .cap = 24, .hulk = 1, .ndefs = 3,
                  .defs = { DEF_WALL, DEF_WATER, DEF_LIGHT }, .push = 0.3f, .gacts = 2, .grebuild = 2 };
}

static void unit_checks(void)
{
    /* section 4's table: each single trait passes its defence, a mix takes every weakness */
    CHECK(dark_pass(TR_HULK, DEF_WALL) && !dark_pass(TR_HULK, DEF_WATER) && !dark_pass(TR_HULK, DEF_LIGHT), "HULK");
    CHECK(dark_pass(TR_SWIM, DEF_WATER) && !dark_pass(TR_SWIM, DEF_LIGHT) && !dark_pass(TR_SWIM, DEF_WALL), "SWIMMER");
    CHECK(dark_pass(TR_SHADE, DEF_LIGHT) && !dark_pass(TR_SHADE, DEF_WALL) && !dark_pass(TR_SHADE, DEF_WATER), "SHADE");
    CHECK(dark_pass(TR_HULK | TR_SWIM, DEF_WALL) && !dark_pass(TR_HULK | TR_SWIM, DEF_WATER), "HULK-SWIMMER passes only WALL");
    CHECK(dark_pass(TR_HULK | TR_SHADE, DEF_LIGHT) && !dark_pass(TR_HULK | TR_SHADE, DEF_WALL), "HULK-SHADE passes only LIGHT");
    CHECK(dark_pass(TR_SWIM | TR_SHADE, DEF_WATER) && !dark_pass(TR_SWIM | TR_SHADE, DEF_LIGHT), "SWIMMER-SHADE passes only WATER");
    for (int d = 1; d <= 4; d <<= 1) CHECK(!dark_pass(7, d) && !dark_pass(0, d), "all three and GLOOM pass no defence (%d)", d);
    for (int k = 0; k < DK_KINDS; k++) CHECK(dark_pass(k, DEF_OPEN), "everyone passes OPEN (%d)", k);
    CHECK(dark_eggs(0) == 4 && dark_eggs(1) == 3 && dark_eggs(3) == 2 && dark_eggs(7) == 1, "eggs 4 3 2 1");
    float n[DK_KINDS] = { 3, 3, 3, 3, 3, 3, 3, 3 }, b[DK_KINDS] = { 0 };
    uint32_t r = 7;
    for (int i = 0; i < 100; i++) dark_lay(TR_HULK, b, &r);
    CHECK(b[TR_HULK] > 260 && b[TR_HULK] < 300, "about 1 egg in 16 flips a trait (%.0f of 300 stay HULK)", b[TR_HULK]);
    dark_breed(n, b, 24);
    float t = 0; for (int k = 0; k < DK_KINDS; k++) t += n[k];
    CHECK(t > 23.99f && t < 24.01f, "the nest is scaled back to its cap (%.2f)", t);
    float ns[4][DK_KINDS] = { { 24 } };
    dark_drift(ns);
    CHECK(ns[0][0] > 22.7f && ns[0][0] < 22.9f && ns[3][0] > 1.1f && ns[3][0] < 1.3f, "5%% drifts to the next nest round");
}

int main(int argc, char **argv)
{
    runner_init();
    cfg_t c; defaults(&c);
    int pols[NPOL], np = 0, lo = 0, hi = 0;
    bool query = argc > 1, lands = false, fit = false;
    for (int i = 1; i < argc; i += 2) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--policy")) {
            char buf[128]; snprintf(buf, sizeof buf, "%s", v);
            for (char *t = strtok(buf, ","); t; t = strtok(NULL, ","))
                for (int p = 0; p < NPOL; p++) if (!strcmp(t, pol_name[p])) pols[np++] = p;
        } else if (!strcmp(a, "--defs")) {
            c.ndefs = 0;
            if (strstr(v, "wall")) c.defs[c.ndefs++] = DEF_WALL;
            if (strstr(v, "water")) c.defs[c.ndefs++] = DEF_WATER;
            if (strstr(v, "light")) c.defs[c.ndefs++] = DEF_LIGHT;
        } else if (!strcmp(a, "--sweep")) sscanf(v, "%d..%d", &lo, &hi);
        else if (!strcmp(a, "--r")) c.r = atoi(v);
        else if (!strcmp(a, "--push")) c.push = (float)atof(v);
        else if (!strcmp(a, "--acts")) c.acts = atoi(v);
        else if (!strcmp(a, "--scout")) c.scout = atoi(v);
        else if (!strcmp(a, "--good")) c.good = atoi(v);
        else if (!strcmp(a, "--seeds")) c.seeds = atoi(v);
        else if (!strcmp(a, "--nights")) c.nights = atoi(v);
        else if (!strcmp(a, "--cap")) c.cap = atoi(v);
        else if (!strcmp(a, "--hulk")) c.hulk = atoi(v);
        else if (!strcmp(a, "--land")) { int rules = land_bits(v); if (rules < 0) return 2; land_cfg(&c, rules); }
        else if (!strcmp(a, "--extra")) c.extra = atoi(v);
        else if (!strcmp(a, "--lands")) { lands = true; i--; }
        else if (!strcmp(a, "--fit")) { fit = true; i--; }
        else if (!strcmp(a, "--lean")) c.lean = atoi(v);
        else if (!strcmp(a, "--sight")) c.sight = atoi(v);
        else if (!strcmp(a, "--flood")) c.flood = atoi(v);
        else if (!strcmp(a, "--deep")) c.deep = atoi(v);
        else if (!strcmp(a, "--trap")) c.trap = atoi(v);
        else if (!strcmp(a, "--lure")) c.lure = atoi(v);
        else if (!strcmp(a, "--funnel")) c.funnel = atoi(v);
        else if (!strcmp(a, "--pit")) c.pit = atoi(v);
        else if (!strcmp(a, "--day")) c.day = atoi(v);
        else if (!strcmp(a, "--yield")) c.yield = atoi(v);
        else if (!strcmp(a, "--cost")) c.cost = atoi(v);
        else if (!strcmp(a, "--wear")) c.wear = atoi(v);
        else if (!strcmp(a, "--gates")) c.gates = atoi(v);
        else if (!strcmp(a, "--gacts")) c.gacts = atoi(v);
        else if (!strcmp(a, "--grebuild")) c.grebuild = atoi(v);
        else if (!strcmp(a, "--gafter")) c.gafter = atoi(v);
        else { fprintf(stderr, "build/dark: unknown flag %s (see the comment at the top of hal/hal_dark.c)\n", a); return 2; }
    }
    if (fit) {   /* each land's raiders a night: the planner nearest 78 with the gut in 30-58; the table siege.c keeps */
        printf("static const uint8_t LAND_R4[256] = {   /* build/dark --fit: raiders a night by a region's rule bits */\n");
        for (int rules = 0; rules < 1 << NMRULE; rules++) {
            int best = 0; float bd = 1e9f;
            if (rules && __builtin_popcount((unsigned)rules) <= 3)
                for (int q = 8; q <= 32; q++) {
                    cfg_t d; defaults(&d); d.seeds = 30; land_cfg(&d, rules); d.r = q / 4; d.extra = q % 4;
                    out_t g = run(&d, P_GUT), pl = run(&d, P_PLANNER);
                    float dist = (pl.held - 78) * (pl.held - 78) + (g.held < 30 ? 900 : g.held > 58 ? 900 : 0);
                    if (dist < bd) { bd = dist; best = q; }
                }
            printf("%s%d,%s", rules % 16 ? " " : "    ", best, rules % 16 == 15 ? "\n" : "");
        }
        printf("};\n");
        return 0;
    }
    if (lands) {   /* every land alone and every region's two or three rules: one line each, the bands */
        for (int rules = 1; rules < 1 << NMRULE; rules++) {
            int nb = __builtin_popcount((unsigned)rules);
            if (nb > 3) continue;
            cfg_t d; defaults(&d); d.seeds = 30; land_cfg(&d, rules);
            out_t g = run(&d, P_GUT), rd = run(&d, P_READER), pl = run(&d, P_PLANNER), f = run(&d, P_FULL);
            char nm[64] = ""; for (int r = 0; r < NMRULE; r++) if (rules >> r & 1) { strcat(nm, nm[0] ? "+" : ""); strcat(nm, march_rule_name[r]); }
            bool ok = pl.held >= 70 && pl.held <= 92 && g.held >= 30 && g.held <= 58 && pl.held - g.held >= 15 && f.held >= 85
                   && pl.top < 100.0f / d.ndefs + 12;   /* no dominant defence: within 12 points of an even share (3: 45, 2: 62) */
            printf("%-20s R4 %2d  gut %3.0f reader %3.0f planner %3.0f full %3.0f top %3.0f %s\n", nm, d.r * 4 + d.extra, g.held, rd.held, pl.held, f.held, pl.top, ok ? "" : "OUT");
            checks++; fails += !ok;
        }
        printf("%d lands, %d outside the band: %s\n", checks, fails, fails ? "FAIL" : "PASS");
        return fails ? 1 : 0;
    }
    if (query) {
        if (!np) for (int p = 0; p < NPOL; p++) pols[np++] = p;
        if (!lo) lo = hi = c.r;
        for (int r = lo; r <= hi; r++) { c.r = r; for (int p = 0; p < np; p++) { out_t o = run(&c, pols[p]); line(&c, pols[p], &o); } }
        return 0;
    }

    unit_checks();
    out_t o[NPOL];
    for (int p = 0; p < NPOL; p++) { o[p] = run(&c, p); line(&c, p, &o[p]); }
    CHECK(o[P_PLANNER].held >= 72 && o[P_PLANNER].held <= 85, "planner held 72-85%% (%.0f)", o[P_PLANNER].held);
    CHECK(o[P_GUT].held >= 35 && o[P_GUT].held <= 55, "gut held 35-55%% (%.0f)", o[P_GUT].held);
    CHECK(o[P_READER].held > o[P_GUT].held && o[P_READER].held < o[P_PLANNER].held, "reader between gut and planner (%.0f)", o[P_READER].held);
    CHECK(o[P_STATIC].held < 5, "a frozen defence is eaten: static under 5%% (%.0f)", o[P_STATIC].held);
    CHECK(o[P_PLANNER].top < 45, "the planner's most used defence under 45%% (%.0f)", o[P_PLANNER].top);
    for (int p = 0; p < NPOL; p++)
        for (int k = 1; k <= 4; k <<= 1) CHECK(o[p].mix[k] >= 12.5f, "%s: single kind %d keeps its even share (1/8) of the dark (%.1f)", pol_name[p], k, o[p].mix[k]);
    CHECK(o[P_FULL].held >= 95, "full sight holds 95%% or more (%.0f)", o[P_FULL].held);
    float last = o[P_PLANNER].held;
    for (int r = c.r + 1; r <= c.r + 2; r++) {
        cfg_t d = c; d.r = r;
        out_t q = run(&d, P_PLANNER); line(&d, P_PLANNER, &q);
        CHECK(q.held < last, "the ladder climbs: planner falls at R %d (%.0f)", r, q.held);
        last = q.held;
    }
    {   /* stage 3 (PLAN.md 9.2): a trap costs a night about a bite, never the night; a SHADE scout is the trip for free */
        cfg_t d = c; d.trap = 1;
        out_t tp = run(&d, P_PLANNER), tg = run(&d, P_GUT); line(&d, P_PLANNER, &tp);
        CHECK(tp.held >= 55 && tp.held <= o[P_PLANNER].held - 5, "a trap night: planner 55%% to 5 under its own (%.0f of %.0f)", tp.held, o[P_PLANNER].held);
        CHECK(tg.held >= 30, "a trap night: gut 30%% or more (%.0f)", tg.held);
        for (int k = 1; k <= 4; k <<= 1) CHECK(tp.caught[k] >= 10, "each single kind is caught 10 in 100 or more (%d: %.0f)", k, tp.caught[k]);
        d = c; d.scout = 0;
        out_t sc = run(&d, P_PLANNER); line(&d, P_PLANNER, &sc);
        CHECK(sc.held >= 72 && sc.held <= 90, "a SHADE scout (the trip free): planner 72-90%% (%.0f)", sc.held);
    }
    {   /* stage 4 (PLAN.md 9.3): a town with a guard at each mouth, raided off-screen at its own R, holds the rungs the
           player has mastered and falls as the rung climbs: guards do not climb for the player */
        cfg_t d = c; d.r = 6;
        out_t g6 = run(&d, P_GUARD); line(&d, P_GUARD, &g6);
        d.r = 9;
        out_t g9 = run(&d, P_GUARD); line(&d, P_GUARD, &g9);
        CHECK(g6.held >= 90, "a guarded town at R 6 holds 90%% or more (%.0f)", g6.held);
        CHECK(g9.held < 80, "a guarded town at R 9 holds under 80%% (%.0f)", g9.held);
        CHECK(g6.top < 45 && g9.top < 50, "guards keep no one defence (%.0f, %.0f)", g6.top, g9.top);
        for (int k = 1; k <= 4; k <<= 1) CHECK(g6.mix[k] >= 12.5f, "guarded: single kind %d keeps its even share (%.1f)", k, g6.mix[k]);
    }
    {   /* PLAN.md 15: iron gates, what is mined changes the night: they amplify reading, not stats (the cap is 2 a town) */
        cfg_t d = c; d.r = 7; d.gates = 0;
        out_t p0 = run(&d, P_PLANNER), g0 = run(&d, P_GUT);
        d.gates = 2;
        out_t p2 = run(&d, P_PLANNER), g2 = run(&d, P_GUT); line(&d, P_PLANNER, &p2); line(&d, P_GUT, &g2);
        CHECK(p2.held >= 90, "R 7, 2 gates: the planner holds 90%% or more (%.0f, from %.0f)", p2.held, p0.held);
        CHECK(g2.held >= 25 && g2.held <= 40, "R 7, 2 gates: the gut stays 25-40%% (%.0f, from %.0f)", g2.held, g0.held);
        CHECK(p2.held - p0.held > 2 * (g2.held - g0.held) + 20, "gates help the reader far more than the gut (+%.0f against +%.0f)", p2.held - p0.held, g2.held - g0.held);
        d.r = 5; d.gates = 2;
        out_t gg = run(&d, P_GUT); d.gates = 0;
        out_t pp = run(&d, P_PLANNER);
        CHECK(gg.held < pp.held, "skill beats stats: a gut with gates is under a planner without (%.0f, %.0f)", gg.held, pp.held);
    }
    printf("%d checks, %d failed: %s\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
