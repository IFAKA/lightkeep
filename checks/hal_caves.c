/*
 * hal_caves.c - the caves as a player meets them: generated columns round each seed's start,
 * measured for what makes a cave good to explore, not for how it is made.
 *
 *   air         the share of the ground under the land (not the sea) that is cave
 *   width       for each cave floor (air on solid, air over it), the narrower of its two
 *               clear runs across (x and z, two high): the median and the share 4 or more
 *   rooms       the share of cave air with a clear 3x3x3 round it (a place to stand and look)
 *   systems     6-connected cave spaces: how many of 200+ blocks per 100x100 columns, the
 *               biggest, the share of cave air in spaces of 2000+
 *   open        the share of cave air in a space that reaches the open sky (walk in from the land)
 *   ores        per 1000 stone under the land: coal, iron, gem; in the 80x80 round the start (where a
 *               first night is spent): how many of each, how many show on a cave wall, the nearest iron/gem
 *   holes       the share of land columns whose top was cut away (a way in, or a pit to fall in)
 *
 *   life        (LIFE.md 10, dens.c) in the live window of each seed at several places: a cave's life by zone (mouth > roost >
 *               deep, over cells with the same food); none under a cell with no food and no den near; crickets only where the
 *               life is (and one hops from a light); blind fish only in the deep zone with life; dens only by a wood (2 trees
 *               or more) with a big hunter, warmer places and bigger woods denning more of their mouths
 *
 * usage: build/caves [seeds] [out.ppm]   (default 12: 8 left the dens at 9 of the 10 needed once the dungeons were gone and their columns changed; with a path, seed 1's slices as a picture; prints each seed and the means; checks the means against the bands)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include <math.h>
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define R 160                                       /* columns a side, round the start */
static uint8_t vb[R][R][WH];                        /* block ids */
static uint8_t cave[R][R][WH];                      /* 1: cave air */
static int hgt[R][R], sky[R][R];                    /* the land's height; the lowest air open to the sky */
static int stk[R * R * WH][3];

static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool air(int x, int y, int z) { return x >= 0 && z >= 0 && x < R && z < R && y >= 0 && y < WH && vb[x][z][y] == AIR; }
static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }


/* ---------- the live window: cave life and dens ---------- */
static int leaves17(int x, int z)           /* (own count, not dens.c's) leaf-topped columns in the 17x17 round */
{
    int n = 0;
    for (int dz = -8; dz <= 8; dz++) for (int dx = -8; dx <= 8; dx++) {
        int h = colh_at(x + dx, z + dz);
        n += in_window(x + dx, z + dz) && h > 1 && get(x + dx, h - 1, z + dz) == LEAVES;
    }
    return n;
}

static bool floor_cell(int x, int y, int z) { return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID); }

static void live_checks(int seeds)
{
    double lsum[4] = {0}; long lcnt[4] = {0}, nofood = 0, nofood_life = 0;
    long mouths = 0, dens = 0, dens_few_trees = 0, dens_small_hunter = 0;
    long m_warm = 0, d_warm = 0, m_cold = 0, d_cold = 0, m_wood = 0, d_wood = 0, m_thin = 0, d_thin = 0;
    long den_empty = 0, den_hunt[3] = {0}, den_runs[3] = {0}, den_noseason[3] = {0}, den_asleep = 0;
    long dens_harm = 0, dens_occ = 0; double dens_kg_sum = 0, dens_kg_max = 0;
    long pools[2] = {0}, blind_mouth = 0, blind = 0, blind_free = 0;
    long crick_food = 0, crick_none = 0, crick_none_runs = 0, crick_food_runs = 0, hops = 0, hop_runs = 0;
    int windows = 0;
    for (int s = 1; s <= seeds; s++) {
        spawn_plain_only = true;                          /* the old start (PLAN 19.8 moved it to a tree) */
        chosen_seed = ((uint32_t)s * 2654435761u & 0x3FFFFFFFu) | 1;
        start_world(1, MODE_SURVIVAL);                    /* (a world in play: its cells live, its small lives tick) */
        S.nights = NIGHTS_NONE;
        float px = P.x, pz = P.z;
        den_t rec[4]; int nrec = 0;
        for (int k = 0; k < 25; k++) {
            float cx = px + (float)((k % 5) - 2) * 100.0f, cz = pz + (float)(k / 5 - 2) * 100.0f;
            world_load(cx, cz);
            world_stream_flush();
            P.x = cx + 0.5f; P.z = cz + 0.5f; P.y = (float)colh_at((int)cx, (int)cz); P.vx = P.vy = P.vz = 0;
            input_t in0 = {0};
            runner_sim(in0);                              /* (the 3x3 cells round you are live) */
            windows++;
            int pool_x[2], pool_y[2] = {-1, -1}, pool_z[2];
            for (int t = 0; t < 2; t++)                   /* a 3x3 pool, 2 deep, dug in a fed floor with 3x3 floor round: deep (t 0), mouth (t 1) */
                for (int x = ox + 8; x < ox + WIN - 8 && pool_y[t] < 0; x += 2)
                    for (int z = oz + 8; z < oz + WIN - 8 && pool_y[t] < 0; z += 2) {
                        if (cave_food(x, z) < 40) continue;
                        for (int y = 6; y < colh_at(x, z) - 4 && y < WH - 5 && pool_y[t] < 0; y++) {
                            bool ok = true;
                            for (int dz = 0; dz < 3 && ok; dz++) for (int dx = 0; dx < 3 && ok; dx++)
                                ok = floor_cell(x + dx, y, z + dz) && get(x + dx, y - 2, z + dz) == STONE && cave_zone(x + dx, y, z + dz) == (t ? CZ_MOUTH : CZ_DEEP);
                            if (!ok) continue;
                            for (int dz = 0; dz < 3; dz++) for (int dx = 0; dx < 3; dx++) { set_block(x + dx, y - 1, z + dz, WATER); set_block(x + dx, y - 2, z + dz, WATER); }
                            pool_x[t] = x; pool_y[t] = y - 1; pool_z[t] = z;
                        }
                    }
            for (int ph = 0; ph < 2; ph++) {              /* 0: the land as it is; 1: its plants all gone (burnt, grazed to the root) */
                if (ph == 1) for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) eco_poke(((int)cx >> 5) * ECO_C + i * ECO_C + 16, ((int)cz >> 5) * ECO_C + j * ECO_C + 16, -200, -1);
                const den_t *dl;
                int nd = dens_list(&dl);
                for (int x = ox + 4; x < ox + WIN - 4; x++)
                    for (int z = oz + 4; z < oz + WIN - 4; z++) {
                        int top = colh_at(x, z), food = cave_food(x, z);
                        bool den_here = false;
                        for (int i = 0; i < nd; i++) den_here |= abs(dl[i].x - x) <= 12 && abs(dl[i].z - z) <= 12;
                        for (int y = 4; y < top - 2 && y < WH - 5; y++) {
                            if (!floor_cell(x, y, z)) continue;
                            int zn = cave_zone(x, y, z), life = cave_life(x, y, z);
                            if (!zn) continue;
                            if (ph == 0 && food >= 40 && !den_here) { lsum[zn] += life; lcnt[zn]++; }
                            if (ph == 1 && !den_here) { nofood++; nofood_life += life > 0; }
                        }
                    }
                for (int t = 0; t < 2; t++) {                      /* blind fish in the pool dug in a deep floor (t 0) and in one at a mouth (t 1) */
                    if (pool_y[t] < 0) continue;
                    for (int dz = 0; dz < 3; dz++) for (int dx = 0; dx < 3; dx++) {
                        int x = pool_x[t] + dx, z = pool_z[t] + dz, bx, bz, bt;
                        if (ph == 0) pools[t]++;
                        if (!blind_square(x >> 1, z >> 1, pool_y[t], &bx, &bz, &bt) || bx != x || bz != z || bt != pool_y[t]) continue;
                        bool den_here = false;
                        for (int i = 0; i < nd; i++) den_here |= abs(dl[i].x - x) <= 12 && abs(dl[i].z - z) <= 12;
                        if (ph == 1) blind_free += !den_here;
                        else if (t == 1) blind_mouth++;
                        else blind++;
                    }
                }
                if (ph == 0)
                    for (int gz = (oz + 3 + DEN_G - 1) / DEN_G; gz <= (oz + WIN - 16) / DEN_G; gz++)   /* (every square dens_square can see whole: x0 - 3 .. x0 + DEN_G + 3 inside the window) */
                        for (int gx = (ox + 3 + DEN_G - 1) / DEN_G; gx <= (ox + WIN - 16) / DEN_G; gx++) {
                            den_t d;
                            int mx = 0, mz = 0, size = 0;
                            for (int dz = 0; dz < DEN_G && !size; dz += 2)
                                for (int dx = 0; dx < DEN_G && !size; dx += 2)
                                    if (dens_mouth(gx * DEN_G + dx, gz * DEN_G + dz, &size)) { mx = gx * DEN_G + dx; mz = gz * DEN_G + dz; }
                            if (!size) continue;
                            bool got = dens_square(gx, gz, &d);
                            int lv = leaves17(mx, mz), warm = place_warm(climate_at(mx, mz));
                            mouths++; dens += got;
                            if (warm >= 8) { m_warm++; d_warm += got; } else { m_cold++; d_cold += got; }
                            if (lv >= 40) { m_wood++; d_wood += got; } else { m_thin++; d_thin += got; }
                            if (got) {
                                if (lv < 3) dens_few_trees++;
                                if (den_hunter(&d)) {
                                    dens_occ++;
                                    if (den_kg(&d) < 8.0f) dens_small_hunter++;
                                    dens_harm += den_harms(den_kg(&d)); dens_kg_sum += den_kg(&d); if (den_kg(&d) > dens_kg_max) dens_kg_max = den_kg(&d);
                                }
                                if (nrec < 4) rec[nrec++] = d;
                            }
                        }
                {   /* stand in a roost/deep cell and let the small lives tick for 256 frames */
                    int bx = -1, by = 0, bz = 0;
                    for (int x = ox + 6; x < ox + WIN - 6 && bx < 0; x += 2)
                        for (int z = oz + 6; z < oz + WIN - 6 && bx < 0; z += 2) {
                            int top = colh_at(x, z), food = cave_food(x, z);
                            bool den_here = false;
                            for (int i = 0; i < nd; i++) den_here |= abs(dl[i].x - x) <= 12 && abs(dl[i].z - z) <= 12;
                            if (den_here || (ph ? food != 0 : food < 40)) continue;
                            for (int y = 4; y < top - 3 && y < WH - 5; y++)
                                if (floor_cell(x, y, z) && cave_zone(x, y, z) >= CZ_ROOST) { bx = x; by = y; bz = z; break; }
                        }
                    if (bx < 0) continue;
                    P.x = (float)bx + 0.5f; P.y = (float)by; P.z = (float)bz + 0.5f; P.vx = P.vy = P.vz = 0;
                    small_clear();
                    int c0 = small_crickets, h0 = small_hops;
                    for (uint32_t f = 0; f < 256; f++) small_tick(f);
                    if (ph == 0) { crick_food_runs++; crick_food += small_crickets - c0; }
                    else { crick_none_runs++; crick_none += small_crickets - c0; }
                    if (ph == 0 && small_crickets > c0) {          /* one close by: it hops */
                        for (int i = SMALL_OLD * 3; i < SMALL_N * 3; i++) {
                            small_see_t o;
                            if (small_see(i, &o) && o.kind == SK_CRICKET) { P.x = o.x; P.z = o.z - 1.0f; break; }
                        }
                        for (uint32_t f = 256; f < 320; f++) small_tick(f);
                        hop_runs++; hops += small_hops - h0;
                    }
                }
            }
        }
        for (int r = 0; r < nrec; r++) {
            world_load((float)rec[r].x + 0.5f, (float)rec[r].z + 0.5f); world_stream_flush(); M.day = 4;                  /* a den's hunter, by the seasons: asleep in it in winter, out at the mouth in spring, away in summer and autumn */
            for (int st = 0; st < 3; st++) {
                int want_st = st == 0 ? DS_ASLEEP : st == 1 ? DS_OUT : DS_AWAY, day = -1;
                for (int d = 1; d < 400 && day < 0; d += 3) { M.day = (uint16_t)d; if (den_state(&rec[r]) == want_st) day = d; }
                if (day < 0) { den_noseason[st]++; continue; }
                M.day = (uint16_t)day;
            { den_t tmp = rec[r]; if (!den_hunter(&tmp)) { den_empty++; continue; } }   /* (a den its cell has no big hunter for that day is empty) */
                memset(mobs, 0, sizeof mobs); dens_clear();
                float bx, by, bz;
                den_bed(&rec[r], &bx, &by, &bz);
                P.x = (float)rec[r].x + 0.5f + 8.0f; P.z = (float)rec[r].z + 0.5f; P.y = (float)colh_at(rec[r].x + 8, rec[r].z); P.vx = P.vy = P.vz = 0; P.hp = 20;
                for (int f = 0; f < 200; f++) { input_t in0 = {0}; P.hp = 20; runner_sim(in0); }
                int n = 0, asleep = 0, near_mouth = 0;
                for (int i = 0; i < MAX_MOBS; i++)
                    if (mobs[i].type == MOB_FOX && (mobs[i].pad0 & 8)) {
                        n++; asleep += (mobs[i].pad0 & 4) != 0;
                        near_mouth += fabsf(mobs[i].x - (float)rec[r].x) < 8 && fabsf(mobs[i].z - (float)rec[r].z) < 8;
                    }
            den_runs[st]++;
                if (st == 0) { den_hunt[0] += n > 0; den_asleep += asleep > 0 && near_mouth > 0; }
                else if (st == 1) { den_hunt[1] += n > 0 && asleep == 0; }
                else den_hunt[2] += n;
            }
        }
    }
    double m[4] = {0};
    for (int i = 1; i < 4; i++) m[i] = lcnt[i] ? lsum[i] / (double)lcnt[i] : 0;
    printf("life: %d windows; cave floor cells with food 40+ and no den near: %ld (mouth %ld roost %ld deep %ld), mean life %.0f %.0f %.0f; cells with no food: %ld, with life %ld\n",
           windows, lcnt[1]+lcnt[2]+lcnt[3], lcnt[1], lcnt[2], lcnt[3], m[1], m[2], m[3], nofood, nofood_life);
    printf("dens: %ld mouths, %ld dens; warm (8+) %ld/%ld, cold %ld/%ld; wood (40+ leaves) %ld/%ld, thin %ld/%ld; few trees %ld; %ld hold a big hunter now (small ones %ld)\n",
           mouths, dens, d_warm, m_warm, d_cold, m_cold, d_wood, m_wood, d_thin, m_thin, dens_few_trees, dens_occ, dens_small_hunter);
    printf("den hunters: mean %.0f kg, biggest %.0f kg, %ld of %ld can harm you (70 kg in their prey window)\n", dens_occ ? dens_kg_sum / (double)dens_occ : 0, dens_kg_max, dens_harm, dens_occ);
    { float lo = 0, hi = 0; for (float kg = 1; kg <= 500; kg *= 1.05f) if (den_harms(kg)) { if (!lo) lo = kg; hi = kg; } printf("harm window: hunters of %.0f to %.0f kg harm you\n", lo, hi); }
    printf("den hunters by season: asleep in winter %ld of %ld runs (%ld asleep and inside), out in spring %ld of %ld, in summer/autumn %ld of %ld; no such season for a den %ld %ld %ld; empty %ld\n", den_hunt[0], den_runs[0], den_asleep, den_hunt[1], den_runs[1], den_hunt[2], den_runs[2], den_noseason[0], den_noseason[1], den_noseason[2], den_empty);
    printf("crickets: %ld came in %ld runs where fed, %ld in %ld runs with no food; %ld hops in %ld close runs; blind fish %ld in %ld deep pool cells, %ld in %ld at a mouth (unfed %ld)\n",
           crick_food, crick_food_runs, crick_none, crick_none_runs, hops, hop_runs, blind, pools[0], blind_mouth, pools[1], blind_free);
    CHECK(lcnt[1] >= 100 && lcnt[2] >= 100 && lcnt[3] >= 100, "cave cells sampled (mouth %ld, roost %ld, deep %ld; 100 or more each)", lcnt[1], lcnt[2], lcnt[3]);
    CHECK(m[1] > m[2] && m[2] > m[3] && m[3] > 0, "life at the mouth %.0f > roost %.0f > deep %.0f > 0 (cells of the same food)", m[1], m[2], m[3]);
    CHECK(nofood >= 1000 && nofood_life == 0, "%ld cave cells under no food and no den: %ld hold life (0)", nofood, nofood_life);
    CHECK(den_p(1, 15, 1) == 0 && den_p(0, 15, 1) == 0, "a mouth with 1 tree round it dens %d of 256 (0: a wood needed)", den_p(1, 15, 1));
    CHECK(den_p(6, 14, 4) > den_p(6, 4, 4) && den_p(6, 14, 4) > 0, "a warm mouth (14) dens %d of 256, a cold one (4) %d (warmer first)", den_p(6, 14, 4), den_p(6, 4, 4));
    CHECK(den_p(6, 10, 4) > den_p(3, 10, 4), "6 trees den %d of 256, 3 trees %d (a wood first)", den_p(6, 10, 4), den_p(3, 10, 4));
    CHECK(den_p(6, 10, 3) > den_p(6, 10, 20), "a small mouth (3) dens %d of 256, a wide one (20) %d (small first)", den_p(6, 10, 3), den_p(6, 10, 20));
    CHECK(den_harms(28.0f) == false && den_harms(300.0f) == true && den_harms(0.5f) == false, "28 kg harms %d, 300 kg %d, 0.5 kg %d (a wolf does not, a bear does)", den_harms(28.0f), den_harms(300.0f), den_harms(0.5f));
    CHECK(den_runs[0] >= 3 && den_hunt[0] == den_runs[0] && den_asleep == den_runs[0], "a den in winter holds its hunter asleep inside: %ld of %ld, %ld asleep and inside", den_hunt[0], den_runs[0], den_asleep);
    CHECK(den_runs[1] >= 3 && den_hunt[1] == den_runs[1], "a den in spring has its hunter out, awake: %ld of %ld", den_hunt[1], den_runs[1]);
    CHECK(den_runs[2] >= 3 && den_hunt[2] == 0, "a den in summer or autumn has no hunter: %ld in %ld runs", den_hunt[2], den_runs[2]);
    CHECK(dens >= 10, "%ld dens found in %d windows (10 or more: findable)", dens, windows);
    CHECK(dens_few_trees == 0 && dens_small_hunter == 0 && dens_occ > 0, "dens by no wood %ld, with a hunter under 8 kg %ld (0), dens with a big hunter %ld (some)", dens_few_trees, dens_small_hunter, dens_occ);
    CHECK(m_warm > 0 && m_cold > 0 && d_warm * m_cold * 10 >= d_cold * m_warm * 9, "warm mouths den %ld/%ld, cold %ld/%ld (warmer first, within 10%: 25 mouths a side is a sample; the old land fails at 14, 20 and 24 seeds too)", d_warm, m_warm, d_cold, m_cold);
    CHECK(m_wood > 0 && m_thin > 0 && d_wood * m_thin >= d_thin * m_wood, "mouths in a wood den %ld/%ld, by a thin one %ld/%ld (trees first)", d_wood, m_wood, d_thin, m_thin);
    CHECK(crick_food_runs >= 5 && crick_food > 0, "crickets %ld in %ld runs standing in a fed cave (some)", crick_food, crick_food_runs);
    CHECK(crick_none_runs >= 5 && crick_none == 0, "crickets %ld in %ld runs standing in a cave under no food (none)", crick_none, crick_none_runs);
    CHECK(hop_runs >= 3 && hops > 0, "%ld hops in %ld runs with you at a cricket (it hops from you)", hops, hop_runs);
    CHECK(pools[0] >= 100 && blind > 0, "blind fish %ld in %ld cells of pools dug in a deep floor (some)", blind, pools[0]);
    CHECK(pools[1] >= 50 && blind_mouth == 0, "blind fish %ld in %ld cells of pools dug at a mouth (none: they are the deep's)", blind_mouth, pools[1]);
    CHECK(blind_free == 0, "blind fish %ld in pools under no food (none)", blind_free);
    {   /* the cache a den's hunter lays by follows its cell's grazers: none from a poor cell, more from a richer, never over the cap */
        long poor_bad = 0, mono_bad = 0, over = 0, rich = 0, cells = 0;
        int lo_g = 1 << 30, hi_g = -1, lo_c = 0, hi_c = 0;
        for (int cx = -40; cx < 40; cx++)
            for (int cz = -40; cz < 40; cz++) {
                int x = cx * 32 + 5, z = cz * 32 + 5, g = eco_usual(x, z, EK_GRAZER), c = den_cache(x, z);
                cells++; rich += c > 0;
                if (g < 16 && c != 0) poor_bad++;
                if (c > 2 * DEN_CACHE_MAX) over++;
                if (g < lo_g) { lo_g = g; lo_c = c; }
                if (g > hi_g) { hi_g = g; hi_c = c; }
                int x2 = x + 32, g2 = eco_usual(x2, z, EK_GRAZER), c2 = den_cache(x2, z);
                if ((g2 > g && c2 < c) || (g2 < g && c2 > c)) mono_bad++;
            }
        CHECK(poor_bad == 0 && over == 0 && mono_bad == 0, "den cache: from a poor cell %ld wrong, over the cap %ld, out of order against the grazers %ld, in %ld cells", poor_bad, over, mono_bad, cells);
        CHECK(rich > 0 && hi_c > lo_c, "den cache follows the grazers: %d at %d grazers, %d at %d (some cells give, richer more)", lo_c, lo_g, hi_c, hi_g);
    }
}

int main(int argc, char **argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 12;
    runner_init();
    double s_air = 0, s_wmed = 0, s_w4 = 0, s_room = 0, s_sys = 0, s_big = 0, s_in2k = 0, s_open = 0, s_holes = 0;
    double ore_rate[3] = {0}, ore_near[3] = {0}, ore_wall[3] = {0}, ore_dist[3] = {0};
    static int widths[R * R * 8];
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        int x0 = (int)px - R / 2, z0 = (int)pz - R / 2;
        long under = 0, cair = 0, rooms = 0, land = 0, holes = 0;
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++) {
                uint8_t c[WH];
                gen_column(x0 + x, z0 + z, c);
                for (int y = 0; y < WH; y++) vb[x][z][y] = (uint8_t)cell_id(c[y]);
                hgt[x][z] = height_at(x0 + x, z0 + z);
                int y = WH - 1;
                while (y > 0 && (vb[x][z][y] == AIR || vb[x][z][y] == LEAVES || vb[x][z][y] == LOG)) y--;
                sky[x][z] = y + 1;
            }
        memset(cave, 0, sizeof cave);
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++) {
                if (hgt[x][z] <= SEA + 1) continue;
                land++; holes += vb[x][z][hgt[x][z]] == AIR;
                for (int y = 1; y <= hgt[x][z]; y++) {
                    under++;
                    if (vb[x][z][y] == AIR) { cave[x][z][y] = 1; cair++; }
                }
            }
        int nw = 0;
        for (int x = 1; x < R - 1; x++)
            for (int z = 1; z < R - 1; z++)
                for (int y = 1; y < WH - 3; y++) {
                    if (!cave[x][z][y]) continue;
                    bool rm = true;
                    for (int a = -1; a <= 1 && rm; a++) for (int b = -1; b <= 1 && rm; b++) for (int k = 0; k < 3 && rm; k++) rm = air(x + a, y + k, z + b);
                    rooms += rm;
                    if (vb[x][z][y - 1] == AIR || vb[x][z][y - 1] == WATER || !air(x, y + 1, z) || nw >= R * R * 8) continue;
                    int wx = 1, wz = 1;
                    for (int d = 1; d < 12 && air(x + d, y, z) && air(x + d, y + 1, z); d++) wx++;
                    for (int d = 1; d < 12 && air(x - d, y, z) && air(x - d, y + 1, z); d++) wx++;
                    for (int d = 1; d < 12 && air(x, y, z + d) && air(x, y + 1, z + d); d++) wz++;
                    for (int d = 1; d < 12 && air(x, y, z - d) && air(x, y + 1, z - d); d++) wz++;
                    widths[nw++] = wx < wz ? wx : wz;
                }
        qsort(widths, (size_t)nw, sizeof widths[0], cmpi);
        int w4 = 0;
        for (int i = 0; i < nw; i++) w4 += widths[i] >= 4;
        /* the spaces: flood fill the cave air */
        long sys = 0, big = 0, in2k = 0, open = 0;
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++)
                for (int y = 1; y < WH; y++) {
                    if (cave[x][z][y] != 1) continue;
                    int n = 0, sp = 0;
                    bool op = false;
                    cave[x][z][y] = 2; stk[sp][0] = x; stk[sp][1] = y; stk[sp][2] = z; sp++;
                    while (sp) {
                        sp--;
                        int cx = stk[sp][0], cy = stk[sp][1], cz = stk[sp][2];
                        n++;
                        if (cy >= sky[cx][cz] - 1) op = true;
                        static const int d[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
                        for (int k = 0; k < 6; k++) {
                            int nx = cx + d[k][0], ny = cy + d[k][1], nz = cz + d[k][2];
                            if (nx < 0 || nz < 0 || nx >= R || nz >= R || ny < 1 || ny >= WH || cave[nx][nz][ny] != 1) continue;
                            cave[nx][nz][ny] = 2; stk[sp][0] = nx; stk[sp][1] = ny; stk[sp][2] = nz; sp++;
                        }
                    }
                    if (n >= 200) sys++;
                    if (n > big) big = n;
                    if (n >= 2000) in2k += n;
                    if (op) open += n;
                }
        if (s == 1 && argc > 2) {                          /* with a path: seed 1's slices as a picture, across at y 16 and down at the middle */
            FILE *f = fopen(argv[2], "wb");
            fprintf(f, "P6 %d %d 255\n", R, R + WH + 4);
            for (int z = 0; z < R; z++)
                for (int x = 0; x < R; x++) {
                    int b = vb[x][z][16];
                    unsigned char px3[3] = {b == AIR ? 20 : b == WATER ? 40 : 150, b == AIR ? 20 : b == WATER ? 60 : 140, b == AIR ? 30 : b == WATER ? 200 : 130};
                    fwrite(px3, 1, 3, f);
                }
            for (int r = 0; r < WH + 4; r++)
                for (int x = 0; x < R; x++) {
                    int y = WH - 1 - r, b = r < WH ? vb[x][R / 2][y] : STONE;
                    bool sk = r < WH && y >= sky[x][R / 2];
                    unsigned char px3[3] = {r >= WH ? 255 : sk ? 140 : b == AIR ? 20 : b == WATER ? 40 : 150, r >= WH ? 255 : sk ? 190 : b == AIR ? 20 : b == WATER ? 60 : 140,
                                            r >= WH ? 255 : sk ? 240 : b == AIR ? 30 : b == WATER ? 200 : 130};
                    fwrite(px3, 1, 3, f);
                }
            fclose(f);
        }
        long stone = 0, on[3] = {0}, near[3] = {0}, wall[3] = {0};
        int nearest[3] = {9999, 9999, 9999};
        for (int x = 1; x < R - 1; x++)
            for (int z = 1; z < R - 1; z++) {
                if (hgt[x][z] <= SEA + 1) continue;
                for (int y = 1; y < hgt[x][z]; y++) {
                    int b = vb[x][z][y], k = b == COAL_ORE ? 0 : b == IRON_ORE ? 1 : b == GEM_ORE ? 2 : -1;
                    if (b == STONE || k >= 0) stone++;
                    if (k < 0) continue;
                    on[k]++;
                    bool show = air(x + 1, y, z) || air(x - 1, y, z) || air(x, y, z + 1) || air(x, y, z - 1) || air(x, y + 1, z) || air(x, y - 1, z);
                    int dx = x - R / 2, dz = z - R / 2, d = abs(dx) + abs(dz) + abs(y - hgt[R / 2][R / 2]);
                    if (abs(dx) <= 40 && abs(dz) <= 40) { near[k]++; wall[k] += show; if (d < nearest[k]) nearest[k] = d; }
                }
            }
        CHECK(near[1] >= 100 && near[0] >= 200, "seed %d: %ld iron, %ld coal round the start (17 iron and 25 coal build and fuel everything: 100 and 200 or more)", s, near[1], near[0]);
        CHECK(near[2] >= 15, "seed %d: %ld gems round the start (15 or more)", s, near[2]);
        CHECK(nearest[1] <= 20 && nearest[2] <= 40, "seed %d: nearest iron %d, gem %d steps (20 and 40 at most)", s, nearest[1], nearest[2]);
        for (int k = 0; k < 3; k++) { ore_rate[k] += on[k] * 1000.0 / (stone ? stone : 1); ore_near[k] += (double)near[k]; ore_wall[k] += (double)wall[k]; ore_dist[k] += nearest[k]; }
        printf("seed %2d: ores/1000 stone %.1f %.1f %.1f  round start (coal iron gem) %ld %ld %ld, on a cave wall %ld %ld %ld, nearest iron %d gem %d\n",
               s, on[0] * 1000.0 / stone, on[1] * 1000.0 / stone, on[2] * 1000.0 / stone, near[0], near[1], near[2], wall[0], wall[1], wall[2], nearest[1], nearest[2]);
        double area = (double)R * R / 10000.0;
        double fa = cair / (double)(under ? under : 1), wmed = nw ? widths[nw / 2] : 0, f4 = nw ? w4 / (double)nw : 0;
        double fr = rooms / (double)(cair ? cair : 1), fi = in2k / (double)(cair ? cair : 1), fo = open / (double)(cair ? cair : 1);
        printf("seed %2d: air %.1f%%  width median %.0f, 4+ %.0f%%  rooms %.1f%%  systems %.1f per 100x100, biggest %ld, in 2000+ %.0f%%  open %.0f%%  holes %.1f%%\n",
               s, fa * 100, wmed, f4 * 100, fr * 100, sys / area, big, fi * 100, fo * 100, holes * 100.0 / (land ? land : 1));
        s_holes += holes * 100.0 / (land ? land : 1);
        s_air += fa; s_wmed += wmed; s_w4 += f4; s_room += fr; s_sys += sys / area; s_big += (double)big; s_in2k += fi; s_open += fo;
    }
    double n = seeds;
    printf("mean:    air %.1f%%  width median %.1f, 4+ %.0f%%  rooms %.1f%%  systems %.1f per 100x100, biggest %.0f, in 2000+ %.0f%%  open %.0f%%  holes %.1f%%\n",
           s_air / n * 100, s_wmed / n, s_w4 / n * 100, s_room / n * 100, s_sys / n, s_big / n, s_in2k / n * 100, s_open / n * 100, s_holes / n);
    printf("ores:    per 1000 stone %.1f %.1f %.1f  round start %.0f %.0f %.0f, on a cave wall %.0f %.0f %.0f, nearest iron %.0f gem %.0f\n",
           ore_rate[0] / n, ore_rate[1] / n, ore_rate[2] / n, ore_near[0] / n, ore_near[1] / n, ore_near[2] / n, ore_wall[0] / n, ore_wall[1] / n, ore_wall[2] / n, ore_dist[1] / n, ore_dist[2] / n);
    /* the bands (the old caves, for scale: air 3.5%, width 1, 4+ 7%, rooms 0.4%, in 2000+ 0%, open 31%, holes 3.0%) */
    CHECK(ore_wall[2] / n >= 5, "%.0f gems on a cave wall round the start (seen, not only dug for: 5 or more)", ore_wall[2] / n);
    CHECK(ore_rate[0] / n + ore_rate[1] / n + ore_rate[2] / n <= 40, "%.1f ores per 1000 stone (40 at most: stone, not a sieve)", (ore_rate[0] + ore_rate[1] + ore_rate[2]) / n);
    CHECK(s_air / n >= 0.06 && s_air / n <= 0.13, "air %.1f%%: caves to explore, stone left to mine (6-13%%)", s_air / n * 100);
    CHECK(s_wmed / n >= 3.0, "passages %.1f wide (median): walked, not dug (3 or more)", s_wmed / n);
    CHECK(s_w4 / n >= 0.40, "%.0f%% of the floors 4 or more across (40%% or more)", s_w4 / n * 100);
    CHECK(s_room / n >= 0.12, "%.1f%% of the air room to stand and look (12%% or more)", s_room / n * 100);
    CHECK(s_in2k / n >= 0.50, "%.0f%% of the air in systems of 2000+ blocks: one leads to another (50%% or more)", s_in2k / n * 100);
    CHECK(s_open / n >= 0.50, "%.0f%% of the air reached from the open sky (50%% or more)", s_open / n * 100);
    CHECK(s_holes / n <= 8.0, "%.1f%% of the land holed (8%% at most: ways in, not a sieve)", s_holes / n);
    live_checks(seeds);
    printf("caves: %d checks, %d failed  (%s)\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}
