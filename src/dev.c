/*
 * dev.c - developer tooling for the loop: see dev.h. The whole file is LK_DEV only; a shipping build compiles it to nothing.
 * Developer-only: it has no tally hook or trail kind on purpose (it measures the game, it is not played).
 */
#include "lightkeep.h"

#ifdef LK_DEV
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int dev_days;

static const char *env(const char *n) { const char *e = getenv(n); return e && *e ? e : 0; }
static int env_int(const char *n, int d) { const char *e = env(n); return e ? atoi(e) : d; }

uint32_t dev_seed(void) { return (uint32_t)env_int("LK_DEV_SEED", 0); }

void dev_crops(int bx, int hz, int gy, int n)
{
    for (int i = 0; i < n; i++) {
        int x = bx - 3 + i % 4, z = hz - 2 + i / 4 * 4;
        set_block(x, gy - 1, z, FARMLAND); set_block(x, gy, z, CROP2);
    }
}

static int moon_off(int want)                 /* days on from the calendar until the moon is at want (0 new, 512 full), within a month */
{
    int best = 0, bd = 1 << 20;
    for (int d = 0; d < 30; d++) {
        dev_days = d;
        int p = moon_phase(), e = p > want ? p - want : want - p;
        if (e > 512) e = 1024 - e;
        if (e < bd) { bd = e; best = d; }
    }
    return best;
}

static bool heal;

static bool dry_flat(int hx, int hz)          /* the house spot, the plot east of it and the walk to its far end: dry (above the sea) and nearly level */
{
    int lo = 1 << 20, hi = -1;
    for (int dx = -5; dx <= 16; dx += 3) for (int dz = -4; dz <= 4; dz += 4) {
        int h = height_at(hx + dx, hz + dz);
        if (h <= SEA + 1) return false;
        if (h < lo) lo = h;
        if (h > hi) hi = h;
    }
    return hi - lo <= 3;
}

static void snap_house(void)                  /* food: a house spot (build/loop's: 6, 16 in a cell) of the player's cell, or the nearest cell that has dry, level ground for it, so the plot lies in one cell */
{
    int cx = ffloor(P.x) >> 5, cz = ffloor(P.z) >> 5, bx = cx, bz = cz;
    for (int r = 0; r <= 6; r++) {
        bool found = false;
        for (int dz = -r; dz <= r && !found; dz++) for (int dx = -r; dx <= r && !found; dx++) {
            if ((dx < 0 ? -dx : dx) != r && (dz < 0 ? -dz : dz) != r) continue;
            if (dry_flat((cx + dx) * 32 + 6, (cz + dz) * 32 + 16)) { bx = cx + dx; bz = cz + dz; found = true; }
        }
        if (found) break;
    }
    P.x = (float)(bx * 32 + 6) + 0.5f; P.z = (float)(bz * 32 + 16) + 0.5f;
}

void dev_at(void)
{
    const char *at = env("LK_DEV_AT");
    int dx = 0, y = (int)P.y, dz = 0;
    if (at && sscanf(at, "%d,%d,%d", &dx, &y, &dz) == 3) { P.x += (float)dx; P.y = (float)y; P.z += (float)dz; }
    if (env("LK_DEV_FOOD")) snap_house();
}

void dev_start(void)
{
    int night = env_int("LK_DEV_NIGHT", 0);
    const char *moon = env("LK_DEV_MOON");
    dev_days = moon ? moon_off(!strcmp(moon, "full") ? 512 : 0) : 0;
    if (night > 0) { M.day = (uint32_t)night; M.tod = (uint32_t)night_start(); }
    const char *food = env("LK_DEV_FOOD");
    if (food) {
        int px = ffloor(P.x), pz = ffloor(P.z), gy = colh_at(px, pz) < WH ? colh_at(px, pz) : (int)P.y;
        int bx = px + 8;                                           /* the plot east of you (build/loop's store): 4 across, 2 rows */
        P.y = (float)gy;
        for (int dz = -4; dz <= 4; dz++) for (int dx = -2; dx <= 18; dx++) {   /* the house, the plot and the walk to its far end: trees and the like cleared (the ground stays) */
            int x = px + dx, z = pz + dz, top = colh_at(x, z);
            for (int y = top; y < top + 8 && y < WH; y++) if (get(x, y, z) != AIR) set_block(x, y, z, AIR);
        }
        for (int dz = -3; dz <= 3; dz++) for (int dx = -5; dx <= 1; dx++) {   /* a small flat patch for the plot */
            set_block(bx + dx, gy - 1, pz + dz, GRASS);
            for (int y = gy; y < gy + 3 && y < WH; y++) set_block(bx + dx, y, pz + dz, AIR);
        }
        dev_crops(bx, pz, gy, !strcmp(food, "lean") ? 2 : 8);
        set_block(px + 1, gy, pz, TORCH);                      /* a basic player's torch at the house */
    }
    eco_clear();                                                   /* every cell its climate's, at this day */
    heal = env_int("LK_DEV_HEAL", 0) != 0;
    dev_frame();
}

void dev_frame(void)
{
    if (heal) { P.hp = 20; P.food = 20; }
}

size_t dev_ram(void) { return 0; }
#endif
