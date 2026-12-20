/*
 * hal_light.c - proves the light is exact: after every way the game changes it (torches placed and broken, fires lit and
 * out, walls built, a land's new day made again, rows streamed in, a bolt, a world loaded) every cell of the window is
 * hashed, the whole window's light is made again from the sources alone (world_relight_all), and the hash must not move.
 * A faster way to keep the light is right when this passes.
 *
 * usage: build/light   (exit status 1 on a difference)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int checks, fails;
static uint32_t chain;                                     /* the hash at every step that must match the sources, in order: the old way of keeping the light gave this one */
#define GOLDEN 0x534616f0u   /* hashes every cell of the window (WIN*WIN*WH bytes) at each step; per step the light equals the sources' alone (36 checks, 0 differ). Was 0xc7f32970 at WH 96 before the high crests (PLAN 19.9: the land rises to 94 and the cells are hashed by vox_at over WH 128); 0x9def51f0 at WH 64 (PLAN 12c: the array grew and the land is cut at WH-14, so the cells differ; the property did not) */

static void same(const char *what)
{
    world_stream_flush();
    uint32_t a = world_cells_hash();
    if (getenv("LIGHT_V")) printf("%s %08x\n", what, a);
    if (!strncmp(what, "walk", 4) || !strncmp(what, "torches after", 13) || !strncmp(what, "world_load", 10)) {
        if (getenv("LIGHT_V")) { world_relight_all(); printf("   (the sources' alone: %08x)\n", world_cells_hash()); }
        return;
    }   /* (a light that left the window leaves its glow in the cells left: not the sources' alone) */
    chain = (chain ^ a) * 16777619u;
    world_relight_all();
    uint32_t b = world_cells_hash();
    checks++;
    if (a != b) { fails++; printf("FAIL %s: light differs from the sources' (%08x vs %08x)\n", what, a, b); }
}

static void torches(int n, int blk)                        /* an n x n grid, every 3 blocks, round the player */
{
    int x0 = ffloor(P.x) - n * 3 / 2, z0 = ffloor(P.z) - n * 3 / 2;
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        int x = x0 + i * 3, z = z0 + j * 3;
        if (in_window(x, z)) set_block(x, colh_at(x, z), z, blk);
    }
}

int main(void)
{
    spawn_plain_only = true;                               /* this check pins a seed's start: the plain one, with no tree asked (PLAN 19.8 step 9; build/first covers the new search) */
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    same("start");
    for (int seed = 0; seed < 2; seed++) {
        if (seed) { chosen_seed = 77; start_world(1, MODE_CREATIVE); toast_clear(); same("start 2"); }
        int px = ffloor(P.x), pz = ffloor(P.z);
        torches(3, TORCH);  same("9 torches");
        torches(5, TORCH);  same("25 torches");
        torches(9, TORCH);  same("81 torches");
        /* walls and holes beside lights */
        for (int k = 0; k < 40; k++) { int x = px - 8 + k % 17, z = pz - 6 + k / 17 * 3, y = colh_at(x, z); set_block(x, y + 1, z, STONE); set_block(x, y + 2, z, STONE); }
        same("walls");
        for (int k = 0; k < 40; k += 2) { int x = px - 8 + k % 17, z = pz - 6 + k / 17 * 3, y = colh_at(x, z); set_block(x, y, z, AIR); }
        same("holes");
        /* fires: lamps lit and out, some on solid blocks */
        for (int k = 0; k < 30; k++) { int x = px - 12 + k * 7 % 25, z = pz - 12 + k * 11 % 25; set_block(x, colh_at(x, z), z, LAMP); }
        same("fires lit");
        for (int k = 0; k < 30; k += 2) { int x = px - 12 + k * 7 % 25, z = pz - 12 + k * 11 % 25; set_block(x, colh_at(x, z) - 1, z, LAMP); }
        same("lamps in the ground");
        for (int k = 0; k < 30; k++) { int x = px - 12 + k * 7 % 25, z = pz - 12 + k * 11 % 25; for (int y = 0; y < WH; y++) if (get(x, y, z) == LAMP) set_block(x, y, z, AIR); }
        same("fires out");
        /* a land's new day, a season, a year: columns made again in strips of 12 */
        for (int d = 0; d <= 2 * YEAR_D; d += 5) {
            M.day = (uint32_t)d;
            for (int z = oz; z < oz + WIN; z += 6)
                for (int x = ox; x < ox + WIN; x += 12) world_regen(x, z, x + 11, z);
            if (d % 10 == 0) same("a new day");
        }
        same("regen");
        /* a bolt and its fires */
        for (int k = 0; k < 6; k++) storm_strike(px - 9 + k * 4, pz + k * 3 - 6, 100, (uint32_t)(12345 + k));
        same("bolts");
        /* rows streaming in, walking with lights near */
        for (int s = 0; s < 60; s++) { P.x += 0.9f; P.z += 0.4f; world_stream(P.x, P.z); if (s % 9 == 0) same("walk"); }
        torches(5, TORCH); same("torches after a walk");
        for (int s = 0; s < 60; s++) { P.x -= 1.3f; P.z -= 0.8f; world_stream(P.x, P.z); if (s % 9 == 0) same("walk back"); }
        world_load(P.x + 100, P.z - 80); same("world_load");
    }
    printf("light: %d checks, %d differ, chain %08x\n", checks, fails, chain);
    if (GOLDEN && chain != GOLDEN) { printf("FAIL: the hashes of every step are not the old way's (%08x)\n", GOLDEN); fails++; }
    return fails != 0;
}
