/*
 * hal_farm.c - the farm (world.c world_tick, farm_wet): a crop on farmland with water within 4 blocks ripens in
 * about 60 s, on dry farmland in about 120 s; nothing wilts, rots or drowns, so a ripe crop stays ripe.
 *
 *   wet      water within 4 blocks: ripe in 55-65 s on average (each crop has its own beat: 40-80 s)
 *   dry      none within 4: ripe in 110-130 s on average (80-160 s), and a young one never wilts in a drought
 *   kept     ripe crops 30 game minutes later, in a drought, in soaked ground and in rain: 100% still ripe
 *
 * usage: build/farm   (exit status 1 on a failure)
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
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define NC 20                                              /* cells a row; 2 rows of wet and 2 of dry */
static int px, pz, fy;
static uint8_t done[2][NC];

/* Plants CROP0 on the 2 rows from z0 and ticks 400 s from second start_s: the mean seconds to ripe (x10), the ones never ripe in *left. */
static int ripen(int z0, int start_s, int *left)
{
    long sum = 0; int n = 0;
    for (int r = 0; r < 2; r++) for (int c = 0; c < NC; c++) set_block(px + 1 + c, fy, z0 + r, CROP0);
    memset(done, 0, sizeof done);
    uint32_t frame = (uint32_t)start_s * TARGET_FPS;
    for (int s = 1; s <= 400; s++) {
        frame += TARGET_FPS; world_tick(frame);
        for (int r = 0; r < 2; r++) for (int c = 0; c < NC; c++)
            if (!done[r][c] && get(px + 1 + c, fy, z0 + r) == CROP2) { done[r][c] = 1; sum += s; n++; }
    }
    *left = 2 * NC - n;
    return n ? (int)(sum * 10 / n) : 0;
}

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    climate_hold(0, 0);
    soil_hold = 0;
    for (int i = 0; i < 5; i++) { input_t in = {0}; runner_sim(in); }
    px = ffloor(P.x); pz = ffloor(P.z); fy = ffloor(P.y) + 1;
    /* a stone floor with farmland at fy - 1 on x px+1 .. px+NC, a strip of water at z pz-3, wet rows pz-2, pz-1; dry rows pz+3, pz+4 (6-7 blocks from it) */
    for (int x = px - 2; x <= px + NC + 2; x++)
        for (int z = pz - 6; z <= pz + 6; z++) {
            set_block(x, fy - 2, z, STONE);
            set_block(x, fy - 1, z, z == pz - 3 ? WATER : x > px && x <= px + NC && ((z >= pz - 2 && z <= pz - 1) || (z >= pz + 3 && z <= pz + 4)) ? FARMLAND : STONE);
            for (int y = fy; y <= fy + 3; y++) set_block(x, y, z, AIR);
        }
    mobs_clear();
    CHECK(farm_wet(px + 3, fy - 1, pz - 1) && !farm_wet(px + 3, fy - 1, pz + 3), "water within 4 blocks makes farmland wet (%d, dry one %d)", farm_wet(px + 3, fy - 1, pz - 1), farm_wet(px + 3, fy - 1, pz + 3));

    int lw = 0, ld = 0, tw = 0, td = 0;
    for (int k = 0; k < 4; k++) {                          /* from 4 starts in the beat, in a drought and in soaked ground, as it comes */
        soil_hold = k & 1 ? SOIL_MAX : -SOIL_MAX;
        int l;
        tw += ripen(pz - 2, k * 11, &l); lw += l;
        for (int r = 0; r < 2; r++) for (int c = 0; c < NC; c++) set_block(px + 1 + c, fy, pz - 2 + r, AIR);
        td += ripen(pz + 3, k * 11, &l); ld += l;
        for (int r = 0; r < 2; r++) for (int c = 0; c < NC; c++) set_block(px + 1 + c, fy, pz + 3 + r, AIR);
    }
    tw /= 4; td /= 4;
    printf("farm: wet farmland ripe in %.1f s, dry in %.1f s (never ripe: wet %d, dry %d)\n", tw / 10.0, td / 10.0, lw, ld);
    CHECK(tw >= 550 && tw <= 650, "wet farmland: ripe in 55-65 s (%.1f)", tw / 10.0);
    CHECK(td >= 1100 && td <= 1300, "dry farmland: ripe in 110-130 s (%.1f)", td / 10.0);
    CHECK(lw == 0 && ld == 0, "no crop wilts back: all ripen (%d wet, %d dry never)", lw, ld);

    /* ripe stays ripe: 30 game minutes (1800 s) in a drought, then in soaked ground, then in rain */
    int total = 0, kept = 0;
    for (int w = 0; w < 3; w++) {
        soil_hold = w == 0 ? -SOIL_MAX : SOIL_MAX;
        if (w == 2) climate_hold(200, 0);
        for (int z = pz - 2; z <= pz + 4; z++) for (int c = 0; c < NC; c++) if (get(px + 1 + c, fy - 1, z) == FARMLAND) set_block(px + 1 + c, fy, z, CROP2);
        uint32_t frame = 100000;
        for (int s = 0; s < 1800; s++) { frame += TARGET_FPS; world_tick(frame); }
        for (int z = pz - 2; z <= pz + 4; z++) for (int c = 0; c < NC; c++) if (get(px + 1 + c, fy - 1, z) == FARMLAND) { total++; kept += get(px + 1 + c, fy, z) == CROP2; }
    }
    printf("farm: ripe crops after 30 game minutes in drought, soaked ground and rain: %d of %d still ripe\n", kept, total);
    CHECK(total && kept == total, "a ripe crop stays ripe: %d of %d", kept, total);
    int ripe = 0; world_crops_take(&ripe);
    climate_hold(-1, -1);
    soil_hold = SOIL_FREE;
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
