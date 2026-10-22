/*
 * hal_plants.c - plants (climate.c, WORLD.md 5.7 rules 24-26), in the game itself.
 *
 *   shade    under a tree's crown the grass thins: a quarter to half of the ground there bare (WORLD.md 25; a closed
 *            canopy's floor holds far less grass than the open), no flowers and no young trees under it, while the open
 *            land round keeps its grass (under a tenth bare) and its flowers
 *
 * usage: build/plants [dir]   (with a dir: shade.ppm; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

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
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_step(in); }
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
        cover_t *t = leaves ? shaded : open;
        t->ground++; t->bare += b == DIRT; t->flowers += flower(up); t->young += up == SAPLING;
        if (leaves > 2 && b == DIRT && *sbx == 0) { *sbx = x; *sbz = z; }
    }
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    static const uint32_t seeds[4] = {4242, 7, 1234, 99};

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

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
