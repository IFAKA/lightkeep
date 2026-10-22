/*
 * hal_wild.c - the wild and the weather (mobs.c, WORLD.md 5.8 rule 29): animals go under cover in heavy rain and
 * the dark comes out more on dark rainy days, in the game itself on a cleared field.
 *
 *   shelter  a bunny and a boar in the open, a tree's leaves 5 blocks off: in heavy rain both are under them within
 *            30 s (real: deer, hares and cattle take to trees and hedges in heavy rain); in dry weather they wander
 *   storm    a Gloom in the open at noon: a storm's dark makes the sun take 2.5x as long or more to burn it
 *   night    the most a night may send (the HUD's number) is one more in the rain (no moon, no stars)
 *   many     where the grazers are many (wild_grazers, from the living land: build/life) twice or more as many may
 *            be out as where they are few
 *
 * usage: build/wild   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int sx, sz, gy;

static void step(void) { input_t in = {0}; P.x = (float)sx - 9.5f;   /* far enough that the grazers are not wary of you (mobs.c wary) */
    P.y = (float)gy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_sim(in); }

static int put(int type, float x, float z)
{
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) {
        memset(&mobs[i], 0, sizeof mobs[i]);
        mobs[i].type = (uint8_t)type; mobs[i].hp = type == MOB_GLOOM ? 20 : 10; mobs[i].gene = type == MOB_BOAR ? 160 : 100;   /* a bunny's 3.4 kg, a boar's 27 */
        mobs[i].x = x; mobs[i].y = (float)gy; mobs[i].z = z;
        return i;
    }
    return -1;
}

static bool covered(const mob_t *m) { return sky_at(ffloor(m->x), ffloor(m->y), ffloor(m->z)) > 0; }

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    for (int dz = -6; dz <= 6; dz++) for (int dx = -10; dx <= 10; dx++) {   /* a cleared, flat field */
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 8 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    for (int dz = -1; dz <= 1; dz++) for (int dx = 4; dx <= 6; dx++) set_block(sx + dx, gy + 3, sz + dz, LEAVES);   /* a tree's crown */
    set_block(sx + 5, gy, sz, LOG); set_block(sx + 5, gy + 1, sz, LOG); set_block(sx + 5, gy + 2, sz, LOG);

    /* ---------- shelter ---------- */
    for (int rain = 0; rain < 2; rain++) {
        mobs_clear();
        climate_hold(rain ? 200 : 0, 0);
        int b = put(MOB_BUNNY, (float)sx - 0.5f, (float)sz + 0.5f), o = put(MOB_BOAR, (float)sx + 0.5f, (float)sz - 1.5f);
        int t = 0, under = 0;
        for (; t < 30 * TARGET_FPS; t++) {
            M.tod = LK_DAY_LEN / 3;
            step();
            under = covered(&mobs[b]) + covered(&mobs[o]);
            if (rain && under == 2 && mobs[b].type && mobs[o].type) break;
        }
        printf("%s: %d of 2 under the leaves after %d s\n", rain ? "heavy rain" : "dry", under, t / TARGET_FPS);
        if (rain) CHECK(under == 2 && mobs[b].type == MOB_BUNNY && mobs[o].type == MOB_BOAR, "heavy rain: both under cover in 30 s (%d)", under);
        if (rain) {                                        /* and they stay */
            for (int i = 0; i < 10 * TARGET_FPS; i++) { M.tod = LK_DAY_LEN / 3; step(); }
            CHECK(covered(&mobs[b]) && covered(&mobs[o]), "... and stay there while it rains");
        }
    }

    /* ---------- a storm's dark ---------- */
    int life[2];
    for (int storm = 0; storm < 2; storm++) {
        mobs_clear();
        climate_hold(storm ? 220 : 0, 0);
        int g = put(MOB_GLOOM, (float)sx - 3.5f, (float)sz + 4.5f), t = 0;
        while (t < 120 * TARGET_FPS && mobs[g].type == MOB_GLOOM && !mobs[g].dying) { M.tod = LK_DAY_LEN / 3; P.hp = 20; step(); t++; }
        life[storm] = t;
    }
    printf("a Gloom in the noon sun: burnt in %d frames, in a storm %d\n", life[0], life[1]);
    CHECK(life[1] * 2 >= life[0] * 5, "a storm: the sun takes 2.5x as long to burn a Gloom (%d, %d)", life[0], life[1]);

    /* ---------- a rainy night ---------- */
    int most[2];
    while (moon_light() || moon_phase() < 200 || moon_phase() > 320) svc_day++;   /* a half moon's night: the moon neither lights nor darkens it (build/moon) */
    for (int rain = 0; rain < 2; rain++) {
        mobs_clear();
        climate_hold(rain ? 200 : 0, 0);
        M.tod = LK_DAY_LEN - 10;
        for (int i = 0; i < 3; i++) { M.tod = LK_DAY_LEN - 10; director_step(1 << 20); step(); }
        most[rain] = director_danger(&(int){0});
    }
    printf("the most a night may send: dry %d, rain %d\n", most[0], most[1]);
    CHECK(most[1] == most[0] + 1, "a rainy night sends one more (%d, %d)", most[0], most[1]);
    climate_hold(-1, -1);

    /* ---------- the grazers' numbers (how many there are: build/life) ---------- */
    float hi = 0, lo = 0;                                  /* groups out at dawn, averaged over the rounding's dice */
    for (int d = 0; d < 256; d++) hi += wild_cap(SUMMER, 192, false, false, 256, d) / 256.0f, lo += wild_cap(SUMMER, 64, false, false, 256, d) / 256.0f;
    printf("groups out near you at a summer dawn: %.2f at the grazers' peak, %.2f at their low\n", hi, lo);
    CHECK(hi >= 2 * lo && lo > 0, "the peak: twice or more as many out as the low (%.2f, %.2f)", hi, lo);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
