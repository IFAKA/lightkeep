/*
 * hal_aurora.c - the northern lights (sky.c, WORLD.md 5.6 rule 22), in the game itself.
 *
 *   when     on clear dark nights near a pole: at the auroral oval (latitude 185+ of 255, about 65 degrees) one game
 *            night in 4-2 (real: most clear winter nights at Tromso, about a third of all nights); at its edge (160) 1
 *            in 50-12; at the start's middle latitude never; never by day, under cloud
 *   where    curtains over the poleward sky, green with a pink top (over 400 green pixels looking poleward, none
 *            looking the other way), and they shimmer (the frame 8 frames on differs)
 *
 * usage: build/aurora [dir]   (with a dir: aurora.ppm; exit status 1 on a failure)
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
static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void shot(const char *name)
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

static int sx, sz, sy, z0;
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_step(in); }

static int z_at(int lat)                                    /* the nearest z to the start at this latitude, poleward */
{
    int z = z0, dz = climate_lat(z0 + 8) > climate_lat(z0 - 8) ? 1 : -1;
    while (climate_lat(z) < lat) z += dz;
    return z;
}

static int green(void)                                      /* the frame's green-lit pixels in the view's upper half */
{
    int n = 0;
    for (int y = 0; y < SCREEN_H / 2; y++) for (int x = 0; x < SCREEN_W; x++) {
        uint16_t q = lcd[y * SCREEN_W + x];
        int r = (q >> 11) * 255 / 31, g = (q >> 5 & 63) * 255 / 63, b = (q & 31) * 255 / 31;
        n += g > r + 30 && g > b;
    }
    return n;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    climate_hold(0, 0);
    S.nights = NIGHTS_NORMAL;
    int set0 = night_start(), deep = set0 + LK_DAY_LEN / 25 + 60;
    sx = ffloor(P.x); sz = ffloor(P.z);
    z0 = sz; int l0 = climate_lat(sz);

    /* ---------- when ---------- */
    static const int lats[3] = {195, 160, 0};
    int share[3], day0 = (int)M.day, daylit = 0, cloudy = 0;
    for (int k = 0; k < 3; k++) {
        sz = k < 2 ? z_at(lats[k]) : z0; sy = WH - 4;
        int n = 0;
        for (int d = 0; d < 400; d++) { M.day = (uint32_t)(day0 + d); M.tod = (uint32_t)deep; step(); n += sky_aurora() > 0; }
        share[k] = n;
        if (k == 0) {
            for (int d = 0; d < 400; d++) { M.day = (uint32_t)(day0 + d); M.tod = (uint32_t)(set0 / 2); step(); daylit += sky_aurora() > 0; }
            climate_hold(200, 0);
            for (int d = 0; d < 400; d++) { M.day = (uint32_t)(day0 + d); M.tod = (uint32_t)deep; step(); cloudy += sky_aurora() > 0; }
            climate_hold(0, 0);
        }
    }
    printf("400 nights: at latitude 195 the lights on %d, at 160 on %d, at the start (%d) on %d; by day %d, under cloud %d\n", share[0], share[1], l0, share[2], daylit, cloudy);
    CHECK(share[0] >= 100 && share[0] <= 200, "the oval: a night in 4-2 (%d of 400)", share[0]);
    CHECK(share[1] >= 8 && share[1] <= 33 && share[2] == 0, "its edge 1 in 50-12, the middle latitudes never (%d, %d)", share[1], share[2]);
    CHECK(daylit == 0 && cloudy == 0, "never by day or under cloud (%d, %d)", daylit, cloudy);

    /* ---------- where ---------- */
    sz = z_at(195); sx = ffloor(P.x);
    int h = 0; for (int x = sx - 2; x <= sx + 2; x++) for (int z = sz - 2; z <= sz + 2; z++) if (colh_at(x, z) > h) h = colh_at(x, z);
    sy = h + 20;                                             /* up in the air: the whole sky */
    for (int y = sy - 1; y < sy + 3 && y < WH; y++) set_block(sx, y, sz, y == sy - 1 ? STONE : AIR);
    int d = day0; for (M.day = (uint32_t)d; ; M.day++) { M.tod = (uint32_t)deep; step(); if (sky_aurora() > 160) break; }
    float pole = climate_lat(sz + 8) > climate_lat(sz - 8) ? PI_F / 2 : -PI_F / 2;   /* yaw toward +z or -z */
    int gp, ga, diff = 0;
    for (int i = 0; i < 400; i++) { M.tod = (uint32_t)deep + (uint32_t)i; P.yaw = pole; P.pitch = 0.3f; step(); }
    toast_clear(); game_render_full(lcd); gp = green(); memcpy(ref, lcd, sizeof lcd); shot("aurora");
    for (int i = 0; i < 8; i++) { M.tod++; step(); }
    game_render_full(lcd);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) diff += lcd[j] != ref[j];
    for (int i = 0; i < 30; i++) { P.yaw = pole + PI_F; P.pitch = 0.3f; step(); }
    toast_clear(); game_render_full(lcd); ga = green();
    printf("an aurora night (strength %d): %d green pixels looking poleward, %d the other way; 8 frames on %d pixels changed\n", sky_aurora(), gp, ga, diff);
    CHECK(gp > 400 && ga == 0, "curtains over the poleward sky (%d, %d)", gp, ga);
    CHECK(diff > 50, "and they shimmer (%d)", diff);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
