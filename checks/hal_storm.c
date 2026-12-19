/*
 * hal_storm.c - lightning and thunder (storm.c, WORLD.md rule 6) against the real storm.
 *
 *   sound    thunder comes 3 s a kilometre after the flash (340 m/s), a far one in two parts (the channel is long)
 *   weather  no bolt without a cumulonimbus: fair weather and a plain rain front send none in 5 game minutes
 *   flash    a near bolt is full and gone in a second; a far one dim; through a roof a third (real: flash falls with
 *            distance, a window shows it)
 *   target   a bolt near a tree strikes the tree, not the grass; near you in the open it strikes you (direct: most
 *            of the ten hearts); the ground current beside a tree falls with the square of the distance
 *   water    standing in water you are shocked from further off than on the ground
 *   fire     a strike lights leaves in a dry year far more than in a downpour; the flame passes along the leaves and
 *            leaves them gone; wood stays burning longer than leaves
 *   sand     sand struck fuses to glass
 *
 * usage: build/storm   (exit status 1 on a failure)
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

static int sx, sz, gy;

/* (only what differs is written: an unchanged block near a fire still relights) */
static void put(int x, int y, int z, int b) { if (get(x, y, z) != b) set_block(x, y, z, b); }

static void field(void)
{
    for (int dz = -12; dz <= 12; dz++) for (int dx = -14; dx <= 14; dx++) {
        put(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 10 && y < WH; y++) put(sx + dx, y, sz + dz, AIR);
    }
}

static void tree(int x, int z)
{
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) set_block(x + dx, gy + 3, z + dz, LEAVES);
    for (int y = 0; y < 3; y++) set_block(x, gy + y, z, LOG);
}

static int count_of(int b, int y0, int y1)
{
    int n = 0;
    for (int dz = -12; dz <= 12; dz++) for (int dx = -14; dx <= 14; dx++) for (int y = y0; y <= y1; y++) n += get(sx + dx, y, sz + dz) == b;
    return n;
}

static void me(float dx, float dz) { P.x = (float)sx + 0.5f + dx; P.z = (float)sz + 0.5f + dz; P.y = (float)gy; P.vx = P.vz = P.vy = 0; P.hp = 20; P.hurt_t = 0; }

static int lost(int dist_from_mark_x)                       /* hearts' worth lost standing this far from a bolt on bare grass */
{
    me((float)dist_from_mark_x, 0);
    int before = P.hp;
    storm_strike(sx, sz, 100, 12345);
    int l = before - P.hp;
    P.hp = 20;
    return l;
}

int main(void)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    field();
    M.tod = LK_DAY_LEN / 3;

    /* ---------- sound: 340 m/s ---------- */
    CHECK(storm_thunder_wait(340) == TARGET_FPS && storm_thunder_wait(1000) >= 87 && storm_thunder_wait(1000) <= 89, "flash-to-bang %d, %d", storm_thunder_wait(340), storm_thunder_wait(1000));
    me(0, 8); storm_reset();
    storm_strike(sx + 700, sz, 1000, 7);
    int w = storm_thunder_wait(1000), t = 0;
    for (; t < w - 1; t++) storm_tick(1000 + (uint32_t)t * 7 + 1);
    CHECK(storm_count(ST_THUNDER) == 0, "no thunder before its time (%d)", storm_count(ST_THUNDER));
    for (; t < w + 3; t++) storm_tick(1000 + (uint32_t)t * 7 + 1);
    CHECK(storm_count(ST_THUNDER) == 1, "the thunder at %d frames (%d)", w, storm_count(ST_THUNDER));
    for (; t < w + 6 * TARGET_FPS; t++) storm_tick(1000 + (uint32_t)t * 7 + 1);
    CHECK(storm_count(ST_THUNDER) == 2, "a far bolt rolls on: a second part (%d)", storm_count(ST_THUNDER));
    printf("sound: 1 km after %d frames (%.1f s), %d parts\n", w, (double)w / TARGET_FPS, storm_count(ST_THUNDER));

    /* ---------- weather: only under a cumulonimbus ---------- */
    for (int rain = 0; rain < 2; rain++) {
        storm_reset(); climate_hold(rain ? 200 : 0, 0);
        for (uint32_t f = 0; f < 5 * 60 * TARGET_FPS / 2; f++) storm_tick(f * 3 + 1);
        CHECK(storm_count(ST_STRIKE) == 0, "%s: no cumulonimbus, no bolt (%d)", rain ? "rain front" : "fair", storm_count(ST_STRIKE));
    }

    /* ---------- flash ---------- */
    storm_reset(); me(0, 8);
    storm_strike(sx + 90, sz + 90, 120, 3);
    int near_f = storm_flash();
    for (int i = 0; i < 40; i++) storm_tick((uint32_t)i + 1);
    CHECK(near_f == 255 || near_f > 150, "a near bolt is bright (%d)", near_f);
    CHECK(storm_flash() == 0, "and gone in a second (%d)", storm_flash());
    storm_strike(sx + 5000, sz, 8000, 3);
    int far_f = storm_flash();
    CHECK(far_f > 0 && far_f < 60, "a far bolt is dim, not dark (%d)", far_f);
    storm_reset();
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) set_block(sx + dx, gy + 3, sz + 8 + dz, PLANKS);   /* a roof */
    int roof_f = 0;
    storm_strike(sx + 90, sz + 90, 120, 3); roof_f = storm_flash();
    storm_reset(); me(0, 30);
    storm_strike(sx + 90, sz + 90, 120, 3); int open_f = storm_flash();
    me(0, 8);
    CHECK(roof_f > 0 && roof_f * 2 < open_f, "through a roof less (%d against %d)", roof_f, open_f);
    printf("flash: near %d, 8 km %d, roofed %d of %d\n", near_f, far_f, roof_f, open_f);
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) set_block(sx + dx, gy + 3, sz + 8 + dz, AIR);

    /* ---------- the ground current ---------- */
    climate_hold(0, 0);
    int d0 = lost(0), d6 = lost(6), d9 = lost(9), d14 = lost(14);
    CHECK(d0 >= 14, "a direct hit in the open: most of ten hearts (%d of 20)", d0);
    CHECK(d6 >= 3 && d6 <= 5 && d9 <= 1 && d14 == 0, "ground current falls off: 6 blocks %d, 9 blocks %d, 14 blocks %d", d6, d9, d14);
    int fatal = 0;                                          /* a direct hit: one time in four the heart stops (real: 10 to 30 in 100 die) */
    for (uint32_t k = 0; k < 64; k++) { me(0, 0); P.hurt_t = 0; storm_strike(sx, sz, 100, k << 9); if (P.hp <= 0) fatal++; P.hp = 20; }
    CHECK(fatal >= 10 && fatal <= 22, "a direct hit kills about one in four (%d of 64)", fatal);
    printf("shock (of 20): direct %d, 6 blocks %d, 9 blocks %d, 14 blocks %d\n", d0, d6, d9, d14);
    me(11, 0);                                              /* in water 11 blocks off: still hurt */
    set_block(sx + 11, gy, sz, WATER); set_block(sx + 11, gy + 1, sz, WATER);
    P.hurt_t = 0; int before = P.hp; storm_strike(sx, sz, 100, 12345); int wl = before - P.hp;
    CHECK(wl > d9 + 1, "in water the current reaches further (%d against %d on land)", wl, lost(11));
    set_block(sx + 11, gy, sz, AIR); set_block(sx + 11, gy + 1, sz, AIR);

    /* ---------- the tallest thing ---------- */
    tree(sx + 3, sz);
    me(-9, 0);
    int fires0 = storm_count(ST_FIRE);
    int n_before = count_of(LEAVES, gy + 3, gy + 3);
    int hit_tree = 0, hit_grass = 0;
    for (int i = 0; i < 10; i++) {
        field(); tree(sx + 3, sz);
        climate_hold(0, 0); storm_reset(); me(-9, 0);
        storm_strike(sx, sz, 100, (uint32_t)(i * 977 + 5));
        if (count_of(LAMP, gy, gy + 5) + count_of(LEAVES, gy + 3, gy + 3) < n_before + 1 && get(sx + 3, gy + 3, sz) != AIR) hit_tree += get(sx + 3, gy + 3, sz) == LAMP || count_of(LAMP, gy, gy + 5) > 0;
        if (count_of(LAMP, gy - 1, gy - 1) > 0) hit_grass++;
    }
    (void)fires0;
    CHECK(hit_grass == 0, "a tree stands near: the bolt never takes the grass (%d)", hit_grass);
    printf("target: the tree lit in %d of 10 dry strikes\n", hit_tree);
    CHECK(hit_tree >= 4, "a dry strike lights the tree's leaves often (%d of 10)", hit_tree);

    /* ---------- fire: dry year against downpour ---------- */
    int lit[2];
    for (int rain = 0; rain < 2; rain++) {
        lit[rain] = 0;
        for (int i = 0; i < 40; i++) {
            field(); tree(sx + 3, sz);
            storm_reset(); climate_hold(rain ? 255 : 0, 0);
            for (int k = 0; k < 90; k++) { input_t in = {0}; P.hp = 20; runner_sim(in); }
            me(-9, 0);
            storm_strike(sx + 3, sz, 100, (uint32_t)(i * 313 + 11));
            lit[rain] += storm_count(ST_FIRE) > 0;
        }
    }
    printf("fire: lit in %d of 40 dry, %d of 40 in a downpour\n", lit[0], lit[1]);
    CHECK(lit[0] >= 15 && lit[1] * 3 < lit[0], "dry lights more than a downpour (%d against %d)", lit[0], lit[1]);

    /* ---------- the flame passes along the leaves, then is ash ---------- */
    int gone[2];
    for (int rain = 0; rain < 2; rain++) {
        field();
        for (int dz = -3; dz <= 3; dz++) for (int dx = -3; dx <= 3; dx++) set_block(sx + dx, gy + 3, sz + dz, LEAVES);   /* a crown */
        set_block(sx, gy, sz, LOG); set_block(sx, gy + 1, sz, LOG); set_block(sx, gy + 2, sz, LOG);
        storm_reset(); climate_hold(rain ? 255 : 0, 0);
        for (int k = 0; k < 90; k++) { input_t in = {0}; P.hp = 20; runner_sim(in); }
        me(-11, 0);
        int started = 0;
        for (int i = 0; i < 60 && !started; i++) { storm_strike(sx, sz, 100, (uint32_t)(i * 71 + 3)); started = storm_burning(); }
        for (uint32_t f = 0; f < 120 * TARGET_FPS; f++) storm_tick(f * 15 + 1500);
        gone[rain] = 49 - count_of(LEAVES, gy + 3, gy + 3);
        printf("burn (%s): started %d, %d of 49 leaves gone, burning after %d\n", rain ? "downpour" : "dry", started, gone[rain], storm_burning());
        if (!rain) CHECK(started && gone[0] >= 10 && storm_burning() == 0, "dry: it spreads (%d gone) and goes out when spent (%d)", gone[0], storm_burning());
    }
    CHECK(gone[1] < gone[0], "a downpour holds it back (%d gone against %d dry)", gone[1], gone[0]);

    /* ---------- a fulgurite ---------- */
    field(); climate_hold(0, 0); storm_reset();
    for (int dz = -6; dz <= 6; dz++) for (int dx = -6; dx <= 6; dx++) { set_block(sx + dx, gy - 1, sz + dz, SAND); set_block(sx + dx, gy - 2, sz + dz, SAND); }
    set_block(sx, gy - 2, sz, SAND);
    me(-11, 0);
    storm_strike(sx, sz, 100, 5);
    CHECK(count_of(GLASS, gy - 2, gy - 1) >= 1 && storm_count(ST_FULG) == 1, "sand fused to glass (%d)", count_of(GLASS, gy - 2, gy - 1));

    /* ---------- wood splits, rock cracks, animals share the ground ---------- */
    field(); climate_hold(255, 0); storm_reset(); me(-11, 0);   /* a downpour: nothing burns, so what is gone was split */
    set_block(sx, gy, sz, LOG); set_block(sx, gy + 1, sz, LOG); set_block(sx, gy + 2, sz, LOG);
    storm_strike(sx, sz, 100, 5);
    CHECK(get(sx, gy + 2, sz) == AIR && storm_count(ST_SPLIT) == 1, "a struck log is blasted off its trunk (%d)", get(sx, gy + 2, sz));
    storm_reset(); field(); me(-11, 0);
    set_block(sx, gy, sz, STONE); set_block(sx, gy + 1, sz, STONE);
    storm_strike(sx, sz, 100, 5);
    CHECK(get(sx, gy + 1, sz) == COBBLE && storm_count(ST_SPLIT) == 1, "a struck rock cracks to cobble (%d)", get(sx, gy + 1, sz));
    storm_strike(sx, sz, 100, 5);
    CHECK(get(sx, gy + 1, sz) == GRAVEL, "and to gravel the next time (%d)", get(sx, gy + 1, sz));
    field(); storm_reset(); me(-11, 0); mobs_clear();
    mobs[0].type = MOB_BOAR; mobs[0].hp = 10; mobs[0].x = (float)sx + 2.5f; mobs[0].z = (float)sz + 0.5f; mobs[0].y = (float)gy;   /* 2 blocks off */
    mobs[1].type = MOB_BOAR; mobs[1].hp = 10; mobs[1].x = (float)sx + 12.5f; mobs[1].z = (float)sz + 0.5f; mobs[1].y = (float)gy;  /* 12 blocks off */
    mobs[2].type = MOB_BOAR; mobs[2].hp = 10; mobs[2].pet = 1; mobs[2].x = (float)sx + 0.5f; mobs[2].z = (float)sz + 1.5f; mobs[2].y = (float)gy;   /* a pet, beside it */
    set_block(sx, gy, sz, STONE);
    storm_strike(sx, sz, 100, 5);
    CHECK(mobs[0].dying, "an animal 2 blocks from the strike dies");
    CHECK(!mobs[1].dying && mobs[1].hp >= 8, "one 12 blocks off is only shaken (%d of 10 left)", mobs[1].hp);
    CHECK(!mobs[2].dying && mobs[2].hurt, "a pet beside it is stunned, never killed");
    mobs_clear();

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
