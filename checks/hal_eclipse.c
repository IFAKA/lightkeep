/*
 * hal_eclipse.c - eclipses on their real dates (sky.c, WORLD.md 5.6 rule 22), in the game itself.
 *
 *   dates    every total lunar eclipse and every central solar one of 2017-2027 (NASA's catalogue) is found within a
 *            day, of the right kind (total, hybrid as total, or annular); over 2000-2099 as many as the century has
 *            (NASA: 85 total lunar, 68 total and 7 hybrid solar, 72 annular; each within 12%)
 *   sun      on a total eclipse's day the light at noon falls to night's (daylight 1, stars out) and the sun is a black
 *            disc in a pale ring; an hour before, a crescent and still day; an annular one's noon is a ring of fire in a
 *            dimmed day (daylight 4 or more)
 *   moon     on a total lunar eclipse's night the moon at midnight is copper and gives no moonlight; at dusk it is
 *            as usual
 *
 * usage: build/eclipse [dir]   (with a dir: sun.ppm, ring.ppm, moon.ppm, crescent.ppm; exit status 1 on a failure)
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

static void shot(const char *name)
{
    game_render_full(lcd);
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

static uint32_t day_of(int y, int m, int d)                 /* days since 2000-01-01 */
{
    static const int cum[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    uint32_t n = 0;
    for (int k = 2000; k < y; k++) n += (k % 4 == 0 && (k % 100 || k % 400 == 0)) ? 366 : 365;
    return n + (uint32_t)cum[m - 1] + (uint32_t)(m > 2 && y % 4 == 0 && (y % 100 || y % 400 == 0)) + (uint32_t)d - 1;
}

static int kind_near(uint32_t d, int *off)                  /* the eclipse within a day of d, and how far */
{
    for (int o = -1; o <= 1; o++) { svc_day = d + (uint32_t)o; int e = sky_eclipse(); if (e) { *off = o; return e; } }
    return 0;
}

static int sx, sz, sy;
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_step(in); }
static void at_hour(float h) { M.tod = (uint32_t)((h - 6) / 13 * (float)night_start()); }   /* by day: dawn (6) at 0, dusk (19) at night_start() */
static void settle(float h, float yaw, float pitch) { for (int i = 0; i < 40; i++) { at_hour(h); P.yaw = yaw; P.pitch = pitch; step(); } }

static int lum(uint16_t c) { return ((c >> 11) * 255 / 31 + ((c >> 5) & 63) * 255 / 63 + (c & 31) * 255 / 31) / 3; }

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;

    /* ---------- the dates ---------- */
    static const struct { int y, m, d, k; } cat[] = {
        {2018, 1, 31, ECL_MOON}, {2018, 7, 27, ECL_MOON}, {2019, 1, 21, ECL_MOON}, {2021, 5, 26, ECL_MOON}, {2022, 5, 16, ECL_MOON},
        {2022, 11, 8, ECL_MOON}, {2025, 3, 14, ECL_MOON}, {2025, 9, 7, ECL_MOON}, {2026, 3, 3, ECL_MOON},
        {2017, 8, 21, ECL_SUN}, {2019, 7, 2, ECL_SUN}, {2020, 12, 14, ECL_SUN}, {2021, 12, 4, ECL_SUN}, {2023, 4, 20, ECL_SUN},
        {2024, 4, 8, ECL_SUN}, {2026, 8, 12, ECL_SUN}, {2027, 8, 2, ECL_SUN},
        {2017, 2, 26, ECL_RING}, {2019, 12, 26, ECL_RING}, {2020, 6, 21, ECL_RING}, {2021, 6, 10, ECL_RING}, {2023, 10, 14, ECL_RING},
        {2024, 10, 2, ECL_RING}, {2026, 2, 17, ECL_RING}, {2027, 2, 6, ECL_RING},
    };
    int ncat = (int)(sizeof cat / sizeof cat[0]), found = 0;
    for (int i = 0; i < ncat; i++) {
        int off = 0, e = kind_near(day_of(cat[i].y, cat[i].m, cat[i].d), &off);
        if (e == cat[i].k) found++;
        else printf("  %d-%02d-%02d: kind %d, want %d\n", cat[i].y, cat[i].m, cat[i].d, e, cat[i].k);
    }
    int n[4] = {0};
    for (svc_day = day_of(2000, 1, 1); svc_day < day_of(2100, 1, 1); svc_day++) n[sky_eclipse()]++;
    printf("NASA's 2017-2027: %d of %d found within a day, of the right kind; 2000-2099: %d total lunar, %d total solar, %d annular\n", found, ncat, n[ECL_MOON], n[ECL_SUN], n[ECL_RING]);
    CHECK(found == ncat, "every eclipse of 2017-2027 on its date (%d of %d)", found, ncat);
    CHECK(n[ECL_MOON] >= 75 && n[ECL_MOON] <= 95 && n[ECL_SUN] >= 66 && n[ECL_SUN] <= 84 && n[ECL_RING] >= 64 && n[ECL_RING] <= 80,
          "as many as the century has (%d lunar of 85, %d total solar of 75, %d annular of 72)", n[ECL_MOON], n[ECL_SUN], n[ECL_RING]);

    /* ---------- the sun ---------- */
    runner_init();
    chosen_seed = 4242;
    svc_day = day_of(2024, 4, 8);
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    climate_hold(0, 0);
    sx = ffloor(P.x); sz = ffloor(P.z); sy = colh_at(sx, sz) + 30;   /* up in the air: the whole sky */
    for (int y = sy - 1; y < sy + 3 && y < WH; y++) set_block(sx, y, sz, y == sy - 1 ? STONE : AIR);
    float noon = 12.5f, up = 0.97f;                          /* the sun at noon: 56 degrees up, bearing +z */
    settle(noon - 1.0f, PI_F / 2 - 0.3f, 0.8f); int before = sky_S, pc = sky_eclipse_now(); shot("crescent");
    settle(noon, PI_F / 2, up); int total = sky_S, tc = sky_eclipse_now(); bool stars = sky_on; shot("sun");
    svc_day = day_of(2024, 4, 9); settle(noon, PI_F / 2, up); int next = sky_S;
    printf("2024-04-08: at 11:30 %d/256 covered, daylight %d; at noon %d/256, daylight %d; the next day's noon %d\n", pc, before, tc, total, next);
    CHECK(tc == 256 && total == 1 && stars && pc > 0 && pc < 200 && before >= 6 && next == 7, "a total eclipse: night at noon, still day an hour before (%d, %d, %d)", total, before, next);
    svc_day = day_of(2024, 10, 2); settle(noon, PI_F / 2, up); int ring = sky_S, rc = sky_eclipse_now(); shot("ring");
    printf("2024-10-02: at noon %d/256 covered, daylight %d\n", rc, ring);
    CHECK(rc > 200 && rc < 256 && ring >= 4 && ring < 7, "an annular one: a ring of fire in a dimmed day (daylight %d)", ring);

    /* ---------- the moon ---------- */
    svc_day = day_of(2025, 3, 14);
    int set0 = night_start(), span = LK_DAY_LEN - set0 + LK_DAY_LEN / 25;
    for (int i = 0; i < 40; i++) { M.tod = (uint32_t)(set0 + span / 2); P.yaw = PI_F / 2; P.pitch = up; step(); }
    shot("moon");
    int ml = moon_light(), mc = sky_eclipse_now();
    uint16_t cu = sky_moon_c;
    for (int i = 0; i < 40; i++) { M.tod = (uint32_t)(set0 + span / 5); step(); }
    int ml0 = moon_light();
    printf("2025-03-14: at midnight %d/256 in the shadow, moon %d %d %d, moonlight %d; at 21 o'clock moonlight %d\n", mc, cu >> 11, cu >> 5 & 63, cu & 31, ml, ml0);
    CHECK(mc == 256 && (cu >> 11) * 2 > (cu & 31) * 2 + 4 && ml == 0 && ml0 == 1, "a total lunar eclipse: a copper moon and no moonlight at midnight, as usual before (%d, %d)", ml, ml0);
    (void)lum;

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
