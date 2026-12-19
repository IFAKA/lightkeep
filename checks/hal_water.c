/*
 * hal_water.c - water by the weather and the moon (climate.c, world.c gen_column; WORLD.md 5.3): the made world's
 * columns read straight from gen_column.
 *
 *   rivers   after wet days a river's low banks (one over the water) go under; after a dry spell its shallow bed
 *            (one under) lies bare; in usual weather neither
 *   tide     on a day near full or new moon the sea's edge stands up once and falls once in each half day (two
 *            highs, two lows a day, as the real tide); near a half moon (neap) it does not move
 *   ice      the cold land's water freezes in deep winter and is open in summer (rivers and lakes from -5 C, the sea
 *            from -10 C, a month's mean); the start's mild land freezes under a quarter as much
 *   springs  wet hill land has springs where its slope falls 2 (1 or more in 64x64 blocks of such land), a dry year's none
 *
 * usage: build/water   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t col[WH];

static int count(int x0, int z0, int r, int y, int block, bool (*want)(int, int))
{
    int n = 0;
    for (int z = z0 - r; z < z0 + r; z++) for (int x = x0 - r; x < x0 + r; x++) {
        if (want && !want(x, z)) continue;
        gen_column(x, z, col);
        n += cell_id(col[y]) == block;
    }
    return n;
}

static bool river_bank(int x, int z) { return (river_cut(x, z) > 0 || river_bed(x, z)) && !desert_at(x, z) && height_at(x, z) == SEA + 1; }
static int water_near(int x0, int z0)
{
    int n = 0;
    for (int z = z0 - 24; z <= z0 + 24; z++) for (int x = x0 - 24; x <= x0 + 24; x++)
        for (int y = SEA + 2; y < WH; y++) n += get(x, y, z) == WATER;
    return n;
}
static bool river_shallow(int x, int z) { return (river_cut(x, z) > 0 || river_bed(x, z)) && !desert_at(x, z) && height_at(x, z) == SEA - 1; }
static bool low(int x, int z) { return height_at(x, z) < SEA; }
static bool sea_edge(int x, int z) { return !river_cut(x, z) && !river_bed(x, z) && coast_at(x, z) == SEA + 1; }

int main(void)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    int sx = ffloor(P.x), sz = ffloor(P.z), R = 256;

    /* ---------- rivers ---------- */
    int lvl[3][2];
    const int soil[3] = {0, SOIL_MAX, -SOIL_MAX};
    for (int k = 0; k < 3; k++) {
        soil_hold = soil[k];
        lvl[k][0] = count(sx, sz, R, SEA + 1, WATER, river_bank) + count(sx, sz, R, SEA, WATER, river_bank);
        lvl[k][1] = count(sx, sz, R, SEA, WATER, river_shallow);
    }
    soil_hold = SOIL_FREE;
    printf("river banks under water: usual %d, wet days %d, dry spell %d; shallows wet: usual %d, wet %d, dry %d\n",
           lvl[0][0], lvl[1][0], lvl[2][0], lvl[0][1], lvl[1][1], lvl[2][1]);
    CHECK(lvl[1][0] > lvl[0][0] && lvl[0][0] == lvl[2][0], "wet days: a river's low banks go under (%d, %d)", lvl[0][0], lvl[1][0]);
    CHECK(lvl[2][1] < lvl[0][1], "a dry spell: its shallow bed lies bare (%d, %d)", lvl[0][1], lvl[2][1]);

    /* ---------- the tide ---------- */
    int spring = -1, neap = -1;
    for (int d = 1; d < 40 && (spring < 0 || neap < 0); d++) {
        svc_day = (uint32_t)(9000 + d);
        int f = moon_phase();
        if (spring < 0 && (f < 64 || f > 960)) spring = d;
        if (neap < 0 && f > 224 && f < 288) neap = d;
    }
    for (int k = 0; k < 2; k++) {
        svc_day = (uint32_t)(9000 + (k ? neap : spring));
        int highs = 0, lows = 0, last = 0;
        for (int h = 0; h < 96; h++) {                     /* a day by quarter hours */
            M.tod = (uint32_t)h * (LK_DAY_LEN / 96);
            int t = climate_tide();
            if (t != last && t) { if (t > 0) highs++; else lows++; }
            last = t;
        }
        printf("%s day: %d highs, %d lows\n", k ? "neap" : "spring", highs, lows);
        if (!k) CHECK(highs >= 2 && highs <= 3 && lows >= 2 && lows <= 3, "a spring tide: two highs and two lows a day (%d, %d)", highs, lows);
        else CHECK(highs == 0 && lows == 0, "a neap tide: the edge stays (%d, %d)", highs, lows);
    }
    svc_day = (uint32_t)(9000 + spring);
    while (climate_shore_year()) M.day++;                 /* a season the year leaves the edge alone */
    int hi = -1, lo = -1;
    for (int h = 0; h < 96 && (hi < 0 || lo < 0); h++) { M.tod = (uint32_t)h * (LK_DAY_LEN / 96); int t = climate_tide(); if (t > 0 && hi < 0) hi = h; if (t < 0 && lo < 0) lo = h; }
    M.tod = (uint32_t)hi * (LK_DAY_LEN / 96);
    int wet_hi = count(sx, sz, R, SEA, WATER, sea_edge);
    M.tod = (uint32_t)lo * (LK_DAY_LEN / 96);
    int wet_lo = count(sx, sz, R, SEA, WATER, sea_edge);
    printf("the sea's lowest shore under water: high tide %d, low tide %d\n", wet_hi, wet_lo);
    CHECK(wet_hi > wet_lo, "high tide covers the lowest shore (%d, %d)", wet_hi, wet_lo);
    M.tod = LK_DAY_LEN / 3;
    svc_day = 9000;

    /* ---------- ice ---------- */
    int kz = sz;
    for (int d = 16; d < 6000 && (climate_zone(sx, kz) != Z_COLD || climate_at(sx, kz).t > T_FREEZE); d += 16)   /* cold land poleward */
        kz = sz + (climate_lat(sz + 16) > climate_lat(sz) ? d : -d);
    int ice[2], start_ice = 0;
    for (int s = 0; s < 2; s++) {
        M.day = s ? YEAR_D / 2 + 1 : 1;                    /* deep winter, high summer */
        while (s ? climate_season() < 200 : climate_season() > -200) M.day++;
        ice[s] = count(sx, kz, R, SEA, ICE, low);
        if (!s) start_ice = count(sx, sz, R, SEA, ICE, low);
    }
    printf("cold land (z %d): ice at the water's level, winter %d, summer %d; the start in winter %d\n", kz, ice[0], ice[1], start_ice);
    CHECK(ice[0] > 0 && ice[1] == 0, "cold land: frozen in winter, open in summer (%d, %d)", ice[0], ice[1]);
    CHECK(start_ice * 4 < ice[0], "the start's mild land freezes under a quarter of the cold land's (%d, %d)", start_ice, ice[0]);
    M.day = 1;

    /* ---------- springs ---------- */
    int sp[2] = {0}, n = 0;
    for (int k = 0; k < 2; k++) {
        for (int z = sz - 256; z < sz + 256; z++) for (int x = sx - 256; x < sx + 256; x++) {
            int h = height_at(x, z);
            if (h <= SEA + 3 || !spring_at(x, z, h, k ? -256 : 256)) continue;
            sp[k]++;
        }
        if (!k) for (int z = sz - 256; z < sz + 256; z++) for (int x = sx - 256; x < sx + 256; x++) n += height_at(x, z) > SEA + 3;
    }
    printf("springs in 512x512 blocks (%d of hill land): a wet year %d, a dry year %d\n", n, sp[0], sp[1]);
    CHECK(sp[0] * 4096 >= n && sp[1] == 0, "springs: 1 or more in 64x64 of hill land, none in a dry year (%d, %d)", sp[0], sp[1]);

    /* a generated spring runs down its hill (it has no edit to wake it) and stops: bounded by the water-edit cap */
    int fx = 0, fz = 0, found = 0, wet = 1, best = -999;
    for (int d = 1; d <= ENSO_D; d++) { M.day = (uint16_t)d; if (climate_wetyear() > best) { best = climate_wetyear(); wet = d; } }
    M.day = (uint16_t)wet;
    int before = 0, after = 0;
    for (int z = sz - 256; z < sz + 256 && !found; z++) for (int x = sx - 256; x < sx + 256 && !found; x++) {
        int h = height_at(x, z);
        if (h <= SEA + 3 || !spring_at(x, z, h, climate_wetyear()) || snow_at(x, z)) continue;
        world_load((float)x, (float)z);                    /* one with open air beside it (not walled in by a hill or a tree) */
        for (int y = h + 1; y > SEA + 3 && !found; y--)
            if (get(x, y, z) == WATER && (get(x + 1, y, z) == AIR || get(x - 1, y, z) == AIR || get(x, y, z + 1) == AIR || get(x, y, z - 1) == AIR)) { fx = x; fz = z; found = 1; }
    }
    if (found) {
        before = water_near(fx, fz);
        for (uint32_t f = 0; f < 1200; f++) world_tick(f);
        after = water_near(fx, fz);
    }
    printf("a spring at (%d, %d): water within 24 blocks %d, after 20 s %d\n", fx, fz, before, after);
    CHECK(found && after > before && after < 400, "a spring runs down its hill, and stops (%d, %d)", before, after);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
