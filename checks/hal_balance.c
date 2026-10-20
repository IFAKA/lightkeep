/*
 * hal_balance.c - the backtest of the wonders: hundreds of seeds through the
 * game's own world generation (nothing copied), measured against target bands.
 * A band missed is a failure (exit 1), so a change to the generator or its
 * numbers that breaks the balance is caught like a bug.
 *
 * What is measured, per seed:
 *   - the first trip: how far the nearest wonder is from where the world starts
 *   - reach: how far the nearest wonder of each kind is (some need rare ground)
 *   - the tour: the game's own choice of the next light (nearest, a missing gift
 *     counts nearer) from the start until all seven gifts are had; its legs
 *   - time: the tour on foot (a model, its numbers below), faster with the
 *     swift boots and the wings once they are had
 *   - the structures themselves, built in the RAM window as the game builds
 *     them: the light where it should be, with room to stand at it, the gems of
 *     a geode, a ruin under water, an island in the air, a geode under ground.
 *
 * usage: build/balance [seeds=400] [-v]; build/balance --keeps [seeds] [-v] (hal_keeps.c); build/balance --vaults [trips] (hal_vaults.c)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static const char *const kind_name[NWK] = {"island", "geode", "ruin", "tree", "temple", "spire", "tower"};

/* ---------- the player model (seconds) ---------- */
#define WALK      4.3                      /* blocks a second (lightkeep.c: 0.143 a frame) */
#define TORTUOUS  1.45                     /* paths are this much longer than the straight line: hills, water, trees */
#define BOOTS     1.3                      /* the swift boots */
#define WINGS     1.2                      /* the wings, on average over a trip (down from hills and across valleys) */
#define FIND      25.0                     /* close by, finding the way in */

static double claim_secs(const wonder_t *w)   /* getting to the light once there */
{
    int ground = height_at(w->x, w->z);
    switch (w->kind) {
    case WK_ISLAND: return (w->ly - (ground > SEA ? ground : SEA)) * 1.3;   /* a pillar of blocks, a jump and a place a block */
    case WK_GEODE:  return (ground - w->ly) * 1.1 + 10;                     /* digging down with a stone pickaxe */
    case WK_RUIN:   return (SEA - w->ly) * 0.8 + 8;                         /* down and back up for air */
    case WK_TREE:   return (w->ly - ground) * 0.45 + 5;                     /* the stairs round the trunk */
    case WK_TEMPLE: return 8;
    case WK_SPIRE:  return 12;
    default:        return 16 * 0.45 + 5;                                   /* the tower's stairs */
    }
}

/* ---------- bands ---------- */
static int fails;
static void band(const char *what, double v, double lo, double hi)
{
    bool ok = v >= lo && v <= hi;
    printf("  %-44s %9.1f   [%g .. %g]%s\n", what, v, lo, hi, ok ? "" : "   <-- OUT OF BAND");
    if (!ok) fails++;
}

static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double pct(double *v, int n, double p) { qsort(v, (size_t)n, sizeof *v, cmpd); return n ? v[(int)(p * (n - 1) + 0.5)] : 0; }

/* ---------- the structures, built ---------- */
static int bad_struct, gems_total, geodes;

static bool roomy(int x, int y, int z)       /* can a player stand at (x, y, z)? feet and head open */
{
    int a = get(x, y, z), b = get(x, y + 1, z);
    bool fa = !(bflag[a] & F_SOLID) || a == AIR || a == WATER, fb = !(bflag[b] & F_SOLID) || b == AIR || b == WATER;
    return fa && fb;
}

static void check_struct(const wonder_t *w, bool verbose)
{
    world_load((float)w->ax, (float)w->az);
    int b = get(w->x, w->y, w->z);
    bool ok = b == (w->gold ? GOLDLIGHT : LIGHT);
    bool stand = false;                         /* a cell beside or on top of the light to stand in */
    for (int k = 0; k < 5 && !stand; k++) {
        static const int8_t d[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        int x = w->x + d[k][0], y = w->y + d[k][1], z = w->z + d[k][2];
        stand = roomy(x, y, z) && (k == 0 || (bflag[get(x, y - 1, z)] & F_SOLID) || get(x, y, z) == WATER);
    }
    bool kind_ok = true;
    int ground = height_at(w->x, w->z);
    switch (w->kind) {
    case WK_ISLAND: kind_ok = w->ly - 1 >= (ground > SEA ? ground : SEA) + 12; break;
    case WK_GEODE: {
        kind_ok = w->lvl + 6 < ground - 3;
        int g = 0;
        for (int y = w->lvl - 6; y <= w->lvl + 6; y++)
            for (int z = w->az - 6; z <= w->az + 6; z++)
                for (int x = w->ax - 6; x <= w->ax + 6; x++) g += get(x, y, z) == GEM_ORE;
        gems_total += g; geodes++;
        break;
    }
    case WK_RUIN: kind_ok = get(w->x, w->y + 1, w->z) == WATER; break;
    default: break;
    }
    if (!w->nochest) kind_ok &= get(w->ax + w->kx, w->ky, w->az + w->kz) == CHEST;
    if (!ok || !stand || !kind_ok) {
        bad_struct++;
        if (verbose) printf("    bad %s at %d %d %d: light %d stand %d kind %d (block %d; above %d, chest cell %d)\n", kind_name[w->kind], w->x, w->y, w->z, ok, stand, kind_ok, b,
                            get(w->x, w->y + 1, w->z), w->nochest ? -1 : get(w->ax + w->kx, w->ky, w->az + w->kz));
    }
}

/* ---------- the tour ---------- */
#define SEARCH 6                                /* cells round the player looked at (as wonders.c) */
#define MAXW   ((2 * SEARCH + 1) * (2 * SEARCH + 1) * 4)

static double dist2(double ax, double az, double bx, double bz) { return sqrt((ax - bx) * (ax - bx) + (az - bz) * (az - bz)); }

/* A stretch of dark driven through the real director (mobs.c), for comparing one kind of dark with
   another: returns the hits the player takes a minute, and puts the Glooms out on average in *out_mean.
   find: of 100 spawn tries, those that find a dark spot to stand in -- a night in the open is half (the
   lit and the sunlit ones fail), a cave by day is nearly all of them. */
static double dark_stretch(uint32_t *rs, int rate, int hit_s, int kill_s, int find, int minutes, int runs, double *out_mean)
{
    #define RNDP() (*rs = *rs * 1103515245u + 12345u, (*rs >> 16) & 0x7FFF)
    double hits = 0, sum_out = 0;
    long frames_all = (long)runs * minutes * 60 * 30;
    for (int n = 0; n < runs; n++) {
        director_event(2); director_step(0);               /* a death, then its calm runs out: every run starts alike */
        for (int f = 0; f < 2 * 60 * 30; f++) director_step(0);
        for (int f = 0; f < 300; f++) director_step(0);
        director_event(0); director_event(0);              /* tension low-ish going in */
        int out = 0;
        for (int f = 0; f < minutes * 60 * 30; f++) {
            director_step(rate);
            int cap = director_cap(5);
            if (f % 40 == 0 && out < cap && (int)(RNDP() % 100) < find) out++;
            for (int g = 0; g < out; g++) {
                if (hit_s && RNDP() % (unsigned)(hit_s * 30) == 0) { director_event(1); hits++; }
                if (RNDP() % (unsigned)(kill_s * 30) == 0) { director_event(0); out--; }
            }
            if (out > cap) out = cap;
            sum_out += out;
        }
    }
    if (out_mean) *out_mean = sum_out / (double)frames_all;
    return hits / ((double)runs * minutes);
    #undef RNDP
}

int keeps_model(int seeds, bool verbose, bool fit);   /* hal_keeps.c: milestone 10's keeps, on paper */
int vaults_model(int n, bool verbose);                /* hal_vaults.c: the vaults' doors, on paper */
int works_model(int seeds, bool v);                   /* hal_works.c: milestone 12's layers */
int ruins_model(int n);                               /* hal_frontier.c: the ruins' ways in and traps */
int siege_model(int n);                               /* hal_frontier.c: the sieges, fought or passed */

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--ruins")) return ruins_model(argc > 2 ? atoi(argv[2]) : 2000);
    if (argc > 1 && !strcmp(argv[1], "--works")) return works_model(argc > 2 && argv[2][0] != '-' ? atoi(argv[2]) : 60, argc > 2 && !strcmp(argv[argc - 1], "-v"));
    if (argc > 1 && !strcmp(argv[1], "--siege")) return siege_model(argc > 2 ? atoi(argv[2]) : 4000);
    if (argc > 1 && !strcmp(argv[1], "--vaults"))
        return vaults_model(argc > 2 && argv[2][0] != '-' ? atoi(argv[2]) : 2000, argc > 2 && !strcmp(argv[argc - 1], "-v"));
    if (argc > 1 && !strcmp(argv[1], "--keeps")) {
        runner_init();
        bool v = false, fit = false;
        for (int i = 2; i < argc; i++) v |= !strcmp(argv[i], "-v"), fit |= !strcmp(argv[i], "--fit");
        return keeps_model(argc > 2 && argv[2][0] != '-' ? atoi(argv[2]) : 100, v, fit);
    }
    int seeds = argc > 1 && argv[1][0] != '-' ? atoi(argv[1]) : 400;
    bool verbose = argc > 2 || (argc > 1 && argv[1][0] == '-');
    runner_init();                                         /* the game's own state as a session would have it */
    static double first[2000], reach[NWK][2000], leg[20000], tour_d[2000], tour_t[2000], legs_n[2000], density[2000], tour_tt[2000];
    static double home_cut[2000], far_cut[2000];
    int same2 = 0;
    int nleg = 0, seen_kind[NWK] = {0}, nw = 0, ngold = 0, all7 = 0, within1k[NWK] = {0};
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        int c0x = wonder_cell(ffloor(px)), c0z = wonder_cell(ffloor(pz));
        /* every wonder within reach of the start */
        static wonder_t list[MAXW];
        int n = 0;
        for (int cz = c0z - SEARCH * 2; cz <= c0z + SEARCH * 2; cz++)
            for (int cx = c0x - SEARCH * 2; cx <= c0x + SEARCH * 2; cx++) {
                wonder_t w;
                if (n < MAXW && wonder_in_cell(cx, cz, &w)) list[n++] = w;
            }
        double area = pow((4 * SEARCH + 1) * wonder_cell_size() / 1000.0, 2);
        density[s - 1] = n / area;
        double best = 1e9, kbest[NWK];
        for (int k = 0; k < NWK; k++) kbest[k] = 1e9;
        for (int i = 0; i < n; i++) {
            double d = dist2(list[i].x, list[i].z, px, pz);
            if (d < best) best = d;
            if (d < kbest[list[i].kind]) kbest[list[i].kind] = d;
            seen_kind[list[i].kind]++; nw++; ngold += list[i].gold;
        }
        first[s - 1] = best;
        for (int k = 0; k < NWK; k++) { reach[k][s - 1] = kbest[k] > 9e8 ? 1e4 : kbest[k]; within1k[k] += kbest[k] <= 1000; }
        /* the tour, as the game chooses: on foot, and again with travel by light (a leg may start from any lit light) */
        double leg2[2][40] = {{0}};
        for (int travel = 0; travel < 2; travel++) {
            uint8_t lit[MAXW] = {0};
            unsigned gifts = 0;
            double x = px, z = pz, d_all = 0, t_all = 0;
            int legs = 0;
            while (gifts != (1u << NWK) - 1 && legs < 40) {
                int bi = -1;
                double bd = 1e9;
                for (int i = 0; i < n; i++) {
                    if (lit[i]) continue;
                    double d = dist2(list[i].x, list[i].z, x, z), score = d * ((gifts >> list[i].kind & 1) ? 2.0 : 1.0);
                    if (d > SEARCH * wonder_cell_size()) continue;     /* the game looks this far round you */
                    if (score < bd) { bd = score; bi = i; }
                }
                if (bi < 0) break;
                double d = dist2(list[bi].x, list[bi].z, x, z);
                if (travel)                                            /* from a lit light, if that is nearer */
                    for (int i = 0; i < n; i++) if (lit[i]) { double e = dist2(list[i].x, list[i].z, list[bi].x, list[bi].z); if (e < d) d = e; }
                double v = WALK / TORTUOUS * ((gifts >> GF_BOOTS & 1) ? BOOTS : 1) * ((gifts >> GF_WINGS & 1) ? WINGS : 1);
                t_all += d / v + FIND + claim_secs(&list[bi]);
                d_all += d;
                if (!travel && nleg < 20000) leg[nleg++] = d;
                if (legs < 40) leg2[travel][legs] = d;
                lit[bi] = 1; gifts |= 1u << list[bi].kind;
                x = list[bi].x; z = list[bi].z; legs++;
            }
            if (!travel) { all7 += gifts == (1u << NWK) - 1; tour_d[s - 1] = d_all; tour_t[s - 1] = t_all / 60; legs_n[s - 1] = legs; }
            else {
                tour_tt[s - 1] = t_all / 60;
                /* after the tour: home on foot from the last light, or by light to the hub nearest home; and a later
                   round trip from home to the farthest lit light, on foot, or by light from that nearest hub */
                double home = dist2(x, z, px, pz), near_home = 1e9, farthest = 0;
                for (int i = 0; i < n; i++) if (lit[i]) {
                    double e = dist2(list[i].x, list[i].z, px, pz);
                    if (e < near_home) near_home = e;
                    if (e > farthest) farthest = e;
                }
                if (near_home > 9e8) near_home = home;
                home_cut[s - 1] = home > 0 ? 100.0 * (home - (near_home < home ? near_home : home)) / home : 0;
                far_cut[s - 1] = farthest > 0 ? 100.0 * (2 * farthest - 2 * near_home) / (2 * farthest) : 0;
            }
        }
        same2 += leg2[0][0] == leg2[1][0] && leg2[0][1] == leg2[1][1];
        if (s <= 60) for (int i = 0; i < n; i++) if (dist2(list[i].x, list[i].z, px, pz) < 700) check_struct(&list[i], verbose);
    }

    printf("balance: %d seeds, %d wonders near their starts (%d golden)\n", seeds, nw, ngold);
    printf("kinds:");
    for (int k = 0; k < NWK; k++) printf(" %s %.0f%%", kind_name[k], 100.0 * seen_kind[k] / (nw ? nw : 1));
    printf("\n\n");
    printf("the first trip (blocks to the nearest wonder from the start)\n");
    band("median", pct(first, seeds, 0.5), 60, 200);
    band("90th percentile", pct(first, seeds, 0.9), 0, 340);
    printf("reach: blocks to the nearest of each kind (90th percentile)\n");
    for (int k = 0; k < NWK; k++) {
        char b[48];
        snprintf(b, sizeof b, "%s", kind_name[k]);
        band(b, pct(reach[k], seeds, 0.9), 0, k == WK_RUIN || k == WK_TEMPLE || k == WK_SPIRE ? 1500 : 900);
    }
    printf("reach: seeds with each kind within 1000 blocks (%%)\n");
    for (int k = 0; k < NWK; k++) {
        char b[48];
        snprintf(b, sizeof b, "%s", kind_name[k]);
        band(b, 100.0 * within1k[k] / seeds, k == WK_RUIN || k == WK_TEMPLE || k == WK_SPIRE ? 85 : 97, 100);
    }
    printf("the tour to all seven gifts\n");
    band("seeds that get all seven (%)", 100.0 * all7 / seeds, 95, 100);
    band("legs, median", pct(legs_n, seeds, 0.5), 7, 11);
    band("leg length, median (blocks)", pct(leg, nleg, 0.5), 110, 320);
    band("leg length, 90th percentile (blocks)", pct(leg, nleg, 0.9), 0, 760);
    band("tour length, median (blocks)", pct(tour_d, seeds, 0.5), 1500, 4500);
    /* minutes of going for lights only; mixed with mining, building and nights (a third of play, say) that is a
       light every ~5 minutes of play and the seven gifts within the first hour or two after they show */
    band("tour on foot, median (minutes, model)", pct(tour_t, seeds, 0.5), 12, 30);
    band("tour on foot, 90th percentile (minutes)", pct(tour_t, seeds, 0.9), 0, 45);
    band("wonders per square km", pct(density, seeds, 0.5), 10, 30);
    printf("travel by light (the gift tour goes nearest-first, so it hardly changes; the way home does)\n");
    band("seeds whose first two legs are unchanged (%)", 100.0 * same2 / seeds, 100, 100);
    {
        double a = pct(tour_t, seeds, 0.5), b = pct(tour_tt, seeds, 0.5);
        band("the gift tour itself, shortened (%)", a > 0 ? 100.0 * (a - b) / a : 0, 0, 40);
    }
    band("the way home after the tour, shortened (%)", pct(home_cut, seeds, 0.5), 25, 95);
    band("a round trip to the farthest light later, shortened (%)", pct(far_cut, seeds, 0.5), 50, 100);
    printf("structures (the first 60 seeds, built in the window)\n");
    band("broken (light missing, no room, not where it belongs)", bad_struct, 0, 0);
    band("gems in a geode, mean", geodes ? (double)gems_total / geodes : 0, 2.5, 6);
    /* ---------- the night's pacing: the director, driven through nights by three kinds of player ----------
       A model night (6 minutes of 30 fps): a Gloom is made every 40 frames if fewer than the cap are out
       (half the tries find a dark spot); each one out hits a weak player every ~25 s, an average one every
       ~40 s; a strong player defeats one every ~10 s, an average one every ~25 s, a weak one every ~60 s. */
    printf("the night's pacing (model nights, normal monsters: at most 5)\n");
    static const char *const who[3] = {"weak", "average", "strong"};
    static const int rate[3] = {2, 3, 6}, hit_s[3] = {25, 40, 0}, kill_s[3] = {60, 25, 10};
    uint32_t rs = 12345;
    #define RND() (rs = rs * 1103515245u + 12345u, (rs >> 16) & 0x7FFF)
    for (int p = 0; p < 3; p++) {
        double sum_out = 0, peaks = 0, calm_max = 0, top3 = 0, top5 = 0;
        int nights = 200;
        for (int n = 0; n < nights; n++) {
            director_event(2); director_step(0);           /* (reset: a death, then the calm runs out below) */
            for (int f = 0; f < 2 * 60 * 30; f++) director_step(0);
            for (int f = 0; f < 300; f++) director_step(0);
            director_event(0); director_event(0);          /* tension low-ish at dusk */
            int out = 0, calm = 0, prev_cap = 0, top = 0;
            for (int f = 0; f < 6 * 60 * 30; f++) {
                director_step(rate[p]);
                int cap = director_cap(5);
                if (f % 40 == 0 && out < cap && RND() % 2) out++;
                for (int g = 0; g < out; g++) {
                    if (hit_s[p] && RND() % (unsigned)(hit_s[p] * 30) == 0) director_event(1);
                    if (RND() % (unsigned)(kill_s[p] * 30) == 0) { director_event(0); out--; }
                }
                if (out > cap) out = cap;                      /* (more than the cap wander off) */
                calm = out ? 0 : calm + 1;
                if (calm > calm_max) calm_max = calm;
                if (cap >= 4 && prev_cap <= 2) { peaks++; prev_cap = cap; }   /* a wave: up to 4 after a lull (2 or less) */
                else if (cap <= 2) prev_cap = cap;
                sum_out += out;
                if (cap > top) top = cap;
            }
            top3 += top >= 3; top5 += top >= 5;
        }
        double frames_all = (double)nights * 6 * 60 * 30;
        char b[64];
        snprintf(b, sizeof b, "%s: Glooms out on average", who[p]);
        band(b, sum_out / frames_all, p == 0 ? 0.3 : p == 1 ? 0.8 : 1.5, p == 0 ? 1.6 : p == 1 ? 2.6 : 4.0);
        snprintf(b, sizeof b, "%s: nights that build to 3+ (%%)", who[p]);
        band(b, 100 * top3 / nights, p == 0 ? 0 : p == 1 ? 60 : 90, p == 0 ? 50 : 100);
        snprintf(b, sizeof b, "%s: nights with the full 5 (%%)", who[p]);
        band(b, 100 * top5 / nights, 0, p == 2 ? 100 : p == 1 ? 40 : 5);
        if (p == 2) { snprintf(b, sizeof b, "%s: waves (to 4 after a lull) a night", who[p]); band(b, peaks / nights, 1, 6); }
        snprintf(b, sizeof b, "%s: longest quiet in a night (s)", who[p]);
        band(b, calm_max / 30, p == 2 ? 0 : 10, p == 2 ? 120 : 200);
    }

    /* ---------- a dig by day against a night: the same director, a cave's dark instead of a night's ----------
       director_tick (mobs.c) only stops tension building in daylight *in the open*, so underground at noon
       paces like midnight, and the walkable caves (9877ceb) took underground air from 3.5% to 10.8%, so far
       more of the spawn ring's tries find a dark spot to stand in. The playtest's longest visit took 13 hits
       in 22 minutes with no night at all and 48% of it underground, which is what sent us looking here.
       The yardstick is the night, not a number picked by hand: a dig should not hit harder than a night does. */
    printf("a dig by day against a night (model stretches, normal monsters: at most 5)\n");
    for (int p = 0; p < 2; p++) {                          /* the strong player takes no hits in this model */
        double night_out = 0, cave_out = 0;
        uint32_t s1 = 999, s2 = 999;                       /* the same draws for both, so only the dark differs */
        double night_hits = dark_stretch(&s1, rate[p], hit_s[p], kill_s[p], 50, 6, 200, &night_out);
        double cave_hits  = dark_stretch(&s2, rate[p], hit_s[p], kill_s[p], 95, 6, 200, &cave_out);
        char b[64];
        snprintf(b, sizeof b, "%s: hits a minute, a night in the open", who[p]);
        band(b, night_hits, 0, 3);
        snprintf(b, sizeof b, "%s: hits a minute, a cave by day", who[p]);
        band(b, cave_hits, 0, 3);
        snprintf(b, sizeof b, "%s: the cave over the night (hits)", who[p]);
        band(b, night_hits > 0 ? cave_hits / night_hits : 0, 0, 1.2);
        snprintf(b, sizeof b, "%s: Glooms out in a cave by day", who[p]);
        band(b, cave_out, 0, 2.6);
    }

    /* ---------- falling stars: model nights, the player out under the open sky a third of the dark ----------
       The dark lasts from the end of sunset to midnight's end (summer: 32% of the day, winter 46%); each dark frame
       outdoors a star falls with the game's own odds (sky.c), and only when none waits to be found. */
    printf("falling stars (model nights, outdoors a third of the dark)\n");
    {
        int starry = 0, nights = 2000;
        uint32_t rs2 = 777;
        for (int n = 0; n < nights; n++) {
            int dark = LK_DAY_LEN * (n & 1 ? 46 : 32) / 100, out = dark / 3, fell = 0;
            for (int f = 0; f < out && !fell; f++) { rs2 = rs2 * 1103515245u + 12345u; fell = (rs2 >> 8) % 10000u == 0; }
            starry += fell;
        }
        band("nights with a star (%)", 100.0 * starry / nights, 12.5, 34);   /* one every 3-8 nights */
    }

    /* ---------- presents by day: each frame by day out under the sky, the game's own odds (sky.c), one waiting at most ---------- */
    printf("presents (model days: the minutes by day outdoors between one and the next)\n");
    {
        double sum = 0;
        int n = 2000;
        uint32_t rs3 = 4242;
        for (int i = 0; i < n; i++) {
            int f = 0;
            do { rs3 = rs3 * 1103515245u + 12345u; f++; } while ((rs3 >> 8) % (uint32_t)GIFT_ODDS);
            sum += f;
        }
        band("minutes by day outdoors per present", sum / n / TARGET_FPS / 60, 20, 40);
    }

    printf("\nbalance: %s (%d out of band)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
