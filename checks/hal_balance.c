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
 * usage: ./balance [seeds=400] [-v]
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
#include "../games/mc/mc.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static const char *const kind_name[NWK] = {"island", "geode", "ruin", "tree", "temple", "spire", "tower"};

/* ---------- the player model (seconds) ---------- */
#define WALK      4.3                      /* blocks a second (mc.c: 0.143 a frame) */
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

int main(int argc, char **argv)
{
    int seeds = argc > 1 && argv[1][0] != '-' ? atoi(argv[1]) : 400;
    bool verbose = argc > 2 || (argc > 1 && argv[1][0] == '-');
    runner_init();                                         /* the game's own state as a session would have it */
    static double first[2000], reach[NWK][2000], leg[20000], tour_d[2000], tour_t[2000], legs_n[2000], density[2000];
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
        /* the tour, as the game chooses */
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
            double v = WALK / TORTUOUS * ((gifts >> GF_BOOTS & 1) ? BOOTS : 1) * ((gifts >> GF_WINGS & 1) ? WINGS : 1);
            t_all += d / v + FIND + claim_secs(&list[bi]);
            d_all += d;
            if (nleg < 20000) leg[nleg++] = d;
            lit[bi] = 1; gifts |= 1u << list[bi].kind;
            x = list[bi].x; z = list[bi].z; legs++;
        }
        all7 += gifts == (1u << NWK) - 1;
        tour_d[s - 1] = d_all; tour_t[s - 1] = t_all / 60; legs_n[s - 1] = legs;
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
    printf("structures (the first 60 seeds, built in the window)\n");
    band("broken (light missing, no room, not where it belongs)", bad_struct, 0, 0);
    band("gems in a geode, mean", geodes ? (double)gems_total / geodes : 0, 2.5, 6);
    printf("\nbalance: %s (%d out of band)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
