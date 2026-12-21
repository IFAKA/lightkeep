/*
 * hal_plants.c - plants (climate.c, lightkeep.c, WORLD.md 5.7 rules 24-26), in the game itself.
 *
 *   shade    under a tree's crown the grass thins: a quarter to half of the ground there bare (WORLD.md 25; a closed
 *            canopy's floor holds far less grass than the open), no flowers and no young trees under it, while the open
 *            land round keeps its grass (under a tenth bare) and its flowers
 *   fields   a field left for world years goes wild (WORLD.md 24, old-field succession: woody plants in the first decades
 *            where it is wet): after its grass, young trees on about one cell in 6 at 1.5% a year in plains, 4% in a forest's
 *            climate (the model's count within a quarter); none in the first year
 *   bees     flowers within 4 blocks of a field give it a tenth more wheat (wildflower strips by winter wheat: about
 *            10%, Tschumi et al. 2016): 1 in 8 harvests one more, 7-18% over 400; none without them; and bees are seen
 *            first, gold motes over the flowers by a field on a warm day, none over flowers with no field by them
 *   trees    no two grown trees alike, in the game's own land: over the windows of 16 worlds (about 100 trees) 6
 *            trunk heights or more, round crowns (a full 5x5 layer) and narrow ones (3x3) each on 1 tree in 10 to 3.
 *            Each shape's reason (alone or in a wood, water, cold, wind, a gap) is build/trees' (hal_trees.c)
 *
 * usage: build/plants [dir]   (with a dir: shade.ppm, bees.ppm, trees0-3.ppm; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void shot(const char *name)                          /* the screen as it is now */
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t q = lcd[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static int sx, sz, sy;
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_sim(in); }
static void press(uint16_t held) { input_t in = {0}; in.held = held; P.hp = 20; P.food = 20; runner_sim(in); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static int harvests(int x, int y, int z, int n)              /* n ripe crops on a rich field cut by hand: the wheat */
{
    int w = 0;
    for (int k = 0; k < n; k++) {
        set_block(x, y, z, CROP2);
        P.inv[P.sel] = (slot_t){0}; int w0 = inv_count(I_WHEAT);
        aim_at((float)x + 0.5f, (float)y + 0.3f, (float)z + 0.5f);
        for (int i = 0; i < 60 && get(x, y, z) == CROP2; i++) press(BTN_R);
        press(0); press(0);
        w += inv_count(I_WHEAT) - w0;
    }
    return w;
}
static uint16_t was[SCREEN_W * SCREEN_H];
static bool goldish(uint16_t q) { int r = (q >> 11) * 255 / 31, g = (q >> 5 & 63) * 255 / 63, b = (q & 31) * 255 / 31; return r >= 235 && g >= 170 && g <= 225 && b <= 100; }
static int gold(void)                                       /* a bee's gold mote's pixels, new on the screen (a yellow flower stays put) */
{
    int n = 0;
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) n += goldish(lcd[j]) && !goldish(was[j]);
    memcpy(was, lcd, sizeof lcd);
    return n;
}
static int bee_frames(int fx, int fy, int fz, const char *name)               /* of 600 frames looking at the flowers, those with a bee */
{
    int n = 0;
    for (int i = 0; i < 600; i++) { aim_at((float)fx + 0.5f, (float)fy + 0.4f, (float)fz + 0.5f); press(0); game_render_full(lcd); int g = gold(); if (g > 6 && name) { shot(name); name = NULL; } n += g > 0; }
    return n;
}
static bool flower(int b) { return b >= FLOWER_R && b <= FLOWER_W; }

/* the window's ground: grass or bare soil with open air or a plant over it; shaded if a crown is within 12 above */
typedef struct { int ground, bare, flowers, young; } cover_t;
static void survey(cover_t *open, cover_t *shaded, int *sbx, int *sbz)
{
    for (int x = ox; x < ox + WIN; x++) for (int z = oz; z < oz + WIN; z++) {
        int y = WH - 1, leaves = 0, high = -1;
        for (; y > 0; y--) {
            int b = get(x, y, z);
            if (b == LEAVES) { leaves++; if (high < 0) high = y; continue; }
            if (b == AIR || flower(b) || b == SAPLING) continue;
            break;
        }
        int b = get(x, y, z), up = get(x, y + 1, z);
        if ((b != GRASS && b != DIRT) || (high >= 0 && high > y + 12)) continue;
        if (up == LEAVES) continue;                       /* a bush on the ground (scrub): not ground under a crown */
        cover_t *t = leaves ? shaded : open;
        t->ground++; t->bare += b == DIRT; t->flowers += flower(up) && plant_form(up, x, y + 1, z) == PF_FORB; t->young += up == SAPLING;   /* (flowers: a herb's, not a mushroom, fern or grass) */
        if (leaves > 2 && b == DIRT && *sbx == 0) { *sbx = x; *sbz = z; }
    }
}

/* the window's grown plain and wet trees, each read from its blocks: its trunk's height and its crown's widest layer */
typedef struct { int n, hw[16], ww[32], by_water, h_water, h_dry, dry; } trees_t;
static int cell6(int v) { return v >= 0 ? v / 6 : -((5 - v) / 6); }
static void tree_survey(trees_t *t)
{
    for (int cz = cell6(oz + 2); cz <= cell6(oz + WIN - 3); cz++)
        for (int cx = cell6(ox + 2); cx <= cell6(ox + WIN - 3); cx++) {
            int tx, tz, st;
            if (!tree_of_cell(cx, cz, &tx, &tz, &st) || (st != TS_GROWN && st != TS_OLD)) continue;
            if (tx < ox + 2 || tx >= ox + WIN - 2 || tz < oz + 2 || tz >= oz + WIN - 2) continue;
            int f = tree_form(tx, tz);
            if (f != TF_PLAIN && f != TF_WET) continue;
            int y = 1; while (y < WH - 1 && get(tx, y, tz) != LOG) y++;
            int g = y, h = 0; while (y < WH && get(tx, y, tz) == LOG) { h++; y++; }
            if (!h || edit_find(tx, g, tz)) continue;
            int w = 0;
            for (int ly = g; ly < g + h + 3 && ly < WH; ly++) {
                int k = 0;
                for (int dx = -2; dx <= 2; dx++) for (int dz = -2; dz <= 2; dz++) k += get(tx + dx, ly, tz + dz) == LEAVES;
                if (k > w) w = k;
            }
            t->n++; t->hw[h < 15 ? h : 15]++; t->ww[w < 31 ? w : 31]++;
            bool wet = coast_at(tx + 4, tz) < SEA || coast_at(tx - 4, tz) < SEA || coast_at(tx, tz + 4) < SEA || coast_at(tx, tz - 4) < SEA;
            if (g - 1 > SEA + 16) continue;                     /* (a ridge's: shorter, kept out of the water's mean) */
            if (wet) { t->by_water++; t->h_water += h; } else { t->dry++; t->h_dry += h; }
        }
}

int main(int argc, char **argv)
{
    spawn_no_wheat = true;                                 /* no wild wheat by the start (PLAN 20): it would be counted here */
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    static const uint32_t seeds[4] = {4242, 7, 1234, 99};

    trees_t tr = {0};
    /* ---------- shade ---------- */
    cover_t open = {0}, shaded = {0};
    int shots = 0;
    for (int s = 0; s < 4; s++) {
        chosen_seed = seeds[s];
        start_world(1, MODE_SURVIVAL);
        toast_clear();
        sx = ffloor(P.x); sz = ffloor(P.z); sy = (int)P.y;
        for (int i = 0; i < 5; i++) step();
        int qx = 0, qz = 0;
        survey(&open, &shaded, &qx, &qz);
        tree_survey(&tr);
        if (qx && !shots++) {                               /* a picture: standing under a crown, looking at its floor */
            sx = qx; sz = qz; sy = colh_at(qx, qz) + 1;
            for (int y = sy; y < sy + 2; y++) if (get(qx, y, qz) != AIR) set_block(qx, y, qz, AIR);
            for (int i = 0; i < 10; i++) { P.yaw = 0.6f; P.pitch = -0.7f; step(); }
            toast_clear(); game_render_full(lcd); shot("shade");
        }
    }
    int ob = open.bare * 1000 / (open.ground ? open.ground : 1), sb = shaded.bare * 1000 / (shaded.ground ? shaded.ground : 1);
    printf("4 worlds' windows: open ground %d, %d.%d%% bare, %d flowers, %d young trees; under crowns %d, %d.%d%% bare, %d flowers, %d young trees\n",
           open.ground, ob / 10, ob % 10, open.flowers, open.young, shaded.ground, sb / 10, sb % 10, shaded.flowers, shaded.young);
    CHECK(shaded.ground > 200 && sb >= 250 && sb <= 500, "under a crown a quarter to half bare (%d.%d%% of %d)", sb / 10, sb % 10, shaded.ground);
    CHECK(shaded.flowers == 0 && shaded.young == 0, "no flowers or young trees in the shade (%d, %d)", shaded.flowers, shaded.young);
    CHECK(ob < 100 && open.flowers > 0, "the open keeps its grass and flowers (%d.%d%% bare, %d flowers)", ob / 10, ob % 10, open.flowers);

    /* ---------- no two trees alike ---------- */
    for (int s = 4; s < 16; s++) {                          /* (12 worlds more: about 100 trees, a few by water) */
        chosen_seed = 1000 + (uint32_t)s * 77; start_world(1, MODE_SURVIVAL); toast_clear(); tree_survey(&tr);
    }
    int hs = 0;
    printf("trees: %d grown plain and wet; trunks", tr.n);
    for (int h = 0; h < 16; h++) if (tr.hw[h]) { hs++; printf(" %d:%d", h, tr.hw[h]); }
    printf("; widest crown layer");
    for (int w = 0; w < 32; w++) if (tr.ww[w]) printf(" %d:%d", w, tr.ww[w]);
    double mw = tr.by_water ? (double)tr.h_water / tr.by_water : 0, md = tr.dry ? (double)tr.h_dry / tr.dry : 0;
    printf("; by water %d trees, %.2f high, else %d, %.2f\n", tr.by_water, mw, tr.dry, md);
    int round = tr.ww[24] + tr.ww[25], narrow = 0;
    for (int w = 0; w <= 10; w++) narrow += tr.ww[w];
    printf("round crowns %d, narrow %d of %d\n", round, narrow, tr.n);
    CHECK(tr.n >= 80 && hs >= 6, "trunks of 6 heights or more (%d trees, %d heights; one tree's own, water and ridge)", tr.n, hs);
    CHECK(round * 10 >= tr.n && round * 3 <= tr.n && narrow * 10 >= tr.n && narrow * 3 <= tr.n, "round and narrow crowns, each on 1 tree in 10 to 3 (a quarter each, an old crown's thinning less) (%d, %d of %d)", round, narrow, tr.n);
    /* (height by water: build/trees, over 4,000 trees, by the land's moisture and a shore near) */

    /* ---------- an old field goes wild ---------- */
    {
        static const int tq[4] = {15, 0, 10, 40};
        static int16_t fx[WIN * WIN], fz[WIN * WIN];
        static uint8_t fh[WIN * WIN];
        int all = 0, y1 = 0, y10 = 0, zn[4] = {0};
        double want = 0;
        for (int s = 0; s < 3; s++) {                         /* the windows of 3 worlds: every open grass a field dug and left */
            chosen_seed = seeds[s];
            start_world(1, MODE_SURVIVAL);
            toast_clear();
            int cells = 0, g, m;
            for (int x = ox; x < ox + WIN; x++) for (int z = oz; z < oz + WIN; z++) {
                int h = colh_at(x, z) - 1, open = 1;
                if (get(x, h, z) != GRASS) continue;
                for (int y = h + 1; y < h + 9 && y < WH; y++) open &= get(x, y, z) == AIR;
                if (!open) continue;
                set_block(x, h, z, DIRT);
                fx[cells] = (int16_t)x; fz[cells] = (int16_t)z; fh[cells] = (uint8_t)h; cells++;
            }
            M.aged = 1; y1 += world_overgrow(1, &g, &m);
            for (int k = 0; k < cells; k++) set_block(fx[k], fh[k], fz[k], DIRT);   /* dug again, left again */
            M.aged = 11;                                     /* (the ages move the zones: the model takes them as they are now) */
            for (int k = 0; k < cells; k++) { int zo = climate_zone(fx[k], fz[k]); zn[zo]++; want += (1 - pow(1 - tq[zo] / 1000.0, 9)) / 6; }
            y10 += world_overgrow(10, &g, &m);
            all += cells;
        }
        printf("fields of %d cells left: young trees after a world year %d, after 10 %d (the model %.0f; cells by zone %d plains, %d cold, %d forest)\n", all, y1, y10, want, zn[0], zn[2], zn[3]);
        CHECK(all > 2000 && y1 == 0 && y10 >= want * 0.75 && y10 <= want * 1.25 && y10 > 0, "an old field: no tree in its first year, then young trees as the model (%d of %.0f)", y10, want);
    }

    /* ---------- bees ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    climate_hold(0, 0);
    soil_hold = 0;
    for (int i = 0; i < 5; i++) press(0);
    int px = ffloor(P.x), pz = ffloor(P.z), fy = ffloor(P.y) + 1, gx = px + 2, gz = pz;
    for (int x = px - 4; x <= px + 9; x++)                   /* a field on a stone floor, open above, no flower near */
        for (int z = pz - 5; z <= pz + 5; z++) {
            set_block(x, fy - 2, z, STONE);
            set_block(x, fy - 1, z, x > px ? GRASS : STONE);
            for (int y = fy; y <= fy + 5; y++) set_block(x, y, z, AIR);
        }
    mobs_clear();
    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)fy; P.vx = P.vy = P.vz = 0;
    for (int i = 0; i < 5; i++) press(0);
    set_block(gx, fy - 1, gz, FARMLAND);
    int bare = harvests(gx, fy, gz, 400);
    for (int z = gz - 3; z <= gz + 2; z++) set_block(gx + 3, fy, z, FLOWER_B);   /* a strip of flowers 3 blocks off */
    int fl = harvests(gx, fy, gz, 400);
    printf("400 harvests: %d wheat with no flower near, %d with a strip of flowers 3 blocks off (+%d%%); warmth %d (bees from %d)\n",
           bare, fl, (fl - bare) * 100 / bare, climate_temp_now(gx, gz), T_FREEZE + 6 * DEG);
    CHECK(bare == 400 && fl >= 428 && fl <= 472, "flowers by a field: a tenth more wheat, 7-18%% (%d against %d)", fl, bare);
    set_block(gx, fy, gz, CROP1);
    for (int i = 0; i < 60; i++) press(0);                   /* the harvest's bits settle */
    int seen = bee_frames(gx + 3, fy, gz, "bees");
    set_block(gx, fy, gz, AIR);
    int none = bee_frames(gx + 3, fy, gz, NULL);
    printf("600 frames looking at the flowers: a bee in %d by a field, %d with no field\n", seen, none);
    CHECK(seen >= 30 && none == 0, "bees over a field's flowers, none over others (%d, %d)", seen, none);

    if (dir) {                                              /* a picture, last (it plays on): a wood seen from a little above */
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); toast_clear(); climate_hold(0, 0);
        sx = ffloor(P.x); sz = ffloor(P.z); sy = colh_at(sx, sz) + 4;
        for (int y = sy; y < sy + 2 && y < WH; y++) if (get(sx, y, sz) != AIR) set_block(sx, y, sz, AIR);
        set_block(sx, sy - 1, sz, STONE);
        for (int k = 0; k < 4; k++) { char nm[16]; snprintf(nm, sizeof nm, "trees%d", k);
            for (int i = 0; i < 10; i++) { P.yaw = 1.57f * (float)k; P.pitch = -0.15f; M.tod = LK_DAY_LEN / 4; step(); }
            toast_clear(); game_render_full(lcd); shot(nm); }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
