/*
 * hal_seasons.c - the season a place shows (climate.c season_at, lightkeep.c season_shown): its grass and leaves by
 * its own warmth now, not the calendar, against the thermal seasons weather services count (SMHI: winter under 0 C,
 * summer from 10 C, between them spring while it warms and autumn while it cools).
 *
 *   rule      over a year at 160 places from equator to pole, every place-day's season is the rule's, the warming
 *             read from the temperature a day before and after (not from the code's own slope)
 *   belts     the equator's lowland (latitude under 30 of 255) summer all year at 95% of place-days or more (its
 *             hills are cooler: the land loses 0.6 C a block); near a pole (over 220) most places have a winter; in
 *             the middle latitudes' lowland (90-150, the start's) most have spring, summer and autumn, a third or
 *             more all four (Earth's: the oceanic west has no thermal winter, the continental half has)
 *   swing     half the year's range of temperature by latitude as Earth's zonal means (about 1 C at an equator, 9 at
 *             40 degrees, 15 at 60): equator 2.5 or under, 35-45 degrees 6-12, 56-67 degrees 11-19
 *   walk      walking 64 blocks at 160 places on every day of a year, the season never turns and back within 32
 *             blocks (it reads the land's warmth over 64 blocks, not the column's: the player saw the whole view turn
 *             autumn a few blocks on and back)
 *   calendar  on the calendar's late autumn day a warm place shows summer and a cold one winter: the shown season is
 *             not the calendar's everywhere (the player's question: why are all the trees autumn?)
 *   sides     on the calendar's high summer the far side of an equator shows no summer (its own winter half)
 *   order     each place's year goes only forward (spring, summer, autumn, winter, skipping one where its summer or
 *             winter never comes), 4 changes a year at most at 8 looks a day; stepping back and forth across the
 *             line between two columns changes it once at most (a degree and a half each side)
 *   game      in play, a warm place on the calendar's autumn shows summer's leaves (no autumn colour in the tile), a
 *             cooling temperate one autumn's; seasons off: summer
 *
 * usage: build/seasons [dir]   (with a dir: warm.ppm and cool.ppm, the calendar's autumn in each; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"
#include "render_int.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define NP 160                                   /* places: 40 along z (a pole to the next pole), 4 across x */
static int px_[NP], pz_[NP];

static void at(int d, int tod) { M.day = (uint32_t)(d % YEAR_D) + 1; M.tod = (uint32_t)tod; }   /* d: the world's day of its year (M.start spring) */
static int temp(int i, int d, int tod) { at(d, tod); return season_temp(px_[i], pz_[i]); }   /* the land's warmth (season_temp: over 64 blocks) */

/* Leaves' tile now: texels coloured as autumn's (red, orange, gold over green) */
static int fall_texels(void)
{
    int n = 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            uint16_t c = tex8(LEAVES, 1, v, u);
            int r = c >> 11 << 3, g = (c >> 5 & 63) << 2;
            n += r >= g + 20;
        }
    return n;
}

static void shot(const char *name)                          /* the view now, as dir/name.ppm */
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    toast_clear(); game_render_full(lcd);
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t q = lcd[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void step(int x, int z) { input_t in = {0}; P.x = (float)x + 0.5f; P.z = (float)z + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_sim(in); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static void go(int x, int z)                                 /* stand there, the land round loaded, looking over it */
{
    world_load((float)x + 0.5f, (float)z + 0.5f);
    P.y = (float)colh_at(x, z) + 1; P.yaw = 0.8f; P.pitch = -0.15f;
    for (int k = 0; k < 4; k++) { at(20, LK_DAY_LEN / 2); step(x, z); }
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    int x0 = ffloor(P.x), z0 = ffloor(P.z);
    M.start = 1 + SPRING;                                  /* the year: day 0 spring, 8 summer, 16 autumn, 24 winter */
    for (int i = 0; i < NP; i++) { px_[i] = x0 + (i % 4) * 160; pz_[i] = z0 + (i / 4) * 52 - 1024; }

    /* ---------- rule, belts ---------- */
    int bad = 0, n = 0, eq_n = 0, eq_s = 0, po_n = 0, po_w = 0, mid_n = 0, mid_3 = 0, mid_4 = 0, sw_n[3] = {0}, sw[3] = {0};
    for (int i = 0; i < NP; i++) {
        int lat = climate_lat(pz_[i]), seen = 0, low = height_at(px_[i], pz_[i]) <= SEA + 5;   /* (the land cools 0.6 C a block up) */
        int lo = 9999, hi = -9999;
        for (int d = 0; d < YEAR_D; d++) {
            int t = temp(i, d, LK_DAY_LEN / 2), warm = temp(i, d + 1, LK_DAY_LEN / 2) > temp(i, d + YEAR_D - 1, LK_DAY_LEN / 2);
            int want = t < T_FREEZE ? WINTER : t >= T_FREEZE + 10 * DEG ? SUMMER : warm ? SPRING : AUTUMN;   /* (from the land's warmth: a knoll does not turn it) */
            at(d, LK_DAY_LEN / 2);
            int s = season_at(px_[i], pz_[i], -1);
            n++; bad += s != want;
            if (t < lo) lo = t;
            if (t > hi) hi = t;
            seen |= 1 << s;
            if (lat < 30 && low) { eq_n++; eq_s += s == SUMMER; }
        }
        if (lat > 220) { po_n++; po_w += seen >> WINTER & 1; }
        if (lat >= 90 && lat <= 150 && low) { mid_n++; mid_3 += (seen & 7) == 7; mid_4 += seen == 15; }
        int b = lat < 30 ? 0 : lat >= 100 && lat <= 128 ? 1 : lat >= 160 && lat <= 190 ? 2 : -1;
        if (b >= 0) { sw_n[b]++; sw[b] += hi - lo; }
    }
    int home[4] = {0};
    for (int d = 0; d < YEAR_D; d++) { at(d, LK_DAY_LEN / 2); home[season_at(x0, z0, -1)]++; }
    printf("rule: %d of %d place-days off the thermal seasons; equator's lowland %d/%d summer; near a pole %d/%d places have a winter; "
           "middle lowland %d/%d have spring, summer and autumn; the start's year %d spring, %d summer, %d autumn, %d winter days\n",
           bad, n, eq_s, eq_n, po_w, po_n, mid_3, mid_n, home[0], home[1], home[2], home[3]);
    float hs[3];
    for (int b = 0; b < 3; b++) hs[b] = sw_n[b] ? (float)sw[b] / sw_n[b] / 2 / DEG : 0;
    printf("swing (half the year's range, C): equator %.1f, 35-45 degrees %.1f, 56-67 degrees %.1f (Earth's zonal means about 1, 9, 15); "
           "middle lowland %d/%d have all four seasons\n", hs[0], hs[1], hs[2], mid_4, mid_n);
    CHECK(sw_n[0] && sw_n[1] && sw_n[2] && hs[0] <= 2.5f && hs[1] >= 6 && hs[1] <= 12 && hs[2] >= 11 && hs[2] <= 19,
          "the year's swing as Earth's by latitude (%.1f, %.1f, %.1f C)", hs[0], hs[1], hs[2]);
    CHECK(mid_4 * 3 >= mid_n, "middle latitudes: a third or more have all four seasons, as Earth's continental half (%d of %d)", mid_4, mid_n);
    CHECK(bad * 200 <= n, "the thermal seasons' rule (%d of %d off; a day either side of a turn)", bad, n);
    CHECK(eq_n > 0 && eq_s * 100 >= eq_n * 95, "the equator's lowland: summer all year (%d of %d)", eq_s, eq_n);
    CHECK(po_n > 0 && po_w * 2 >= po_n, "near a pole: a winter most years (%d of %d places)", po_w, po_n);
    CHECK(mid_n > 0 && mid_3 * 2 > mid_n, "middle latitudes: spring, summer and autumn (%d of %d)", mid_3, mid_n);

    /* ---------- calendar, sides ---------- */
    int cal[4] = {0}, near_s = 0, near_n = 0, far_s = 0, far_n = 0;
    for (int i = 0; i < NP; i++) {
        at(23, LK_DAY_LEN / 2);                            /* the calendar's late autumn (the land's winter starts at the poles) */
        cal[season_at(px_[i], pz_[i], -1)]++;
        int lat = climate_lat(pz_[i]);
        if (lat < 90 || lat > 150) continue;
        bool far = temp(i, WARMEST, 0) < temp(i, WARMEST + YEAR_D / 2, 0);   /* its warmest on the calendar's winter */
        at(WARMEST, 0);
        int s = season_at(px_[i], pz_[i], -1);
        if (far) { far_n++; far_s += s == SUMMER; } else { near_n++; near_s += s == SUMMER; }
    }
    printf("calendar autumn: %d spring, %d summer, %d autumn, %d winter; high summer: near side %d/%d summer, far side %d/%d\n",
           cal[0], cal[1], cal[2], cal[3], near_s, near_n, far_s, far_n);
    CHECK(cal[SUMMER] > 0 && cal[WINTER] > 0 && cal[AUTUMN] > 0, "calendar autumn: warm places summer, cold ones winter, the rest autumn (%d, %d, %d)", cal[SUMMER], cal[WINTER], cal[AUTUMN]);
    CHECK(near_n > 0 && near_s * 2 > near_n, "high summer: summer on the near side (%d of %d)", near_s, near_n);
    CHECK(far_n > 0 && far_s == 0, "high summer: none on the far side of an equator (%d of %d)", far_s, far_n);

    /* ---------- order ---------- */
    int back = 0, most = 0;
    for (int i = 0; i < NP; i++) {
        int was = -1, ch = 0;
        for (int k = 0; k < YEAR_D * 8; k++) {
            at(k / 8, (k % 8) * (LK_DAY_LEN / 8));
            int s = season_at(px_[i], pz_[i], was);
            if (was >= 0 && s != was) {
                ch++;
                bool fwd = s == (was + 1) % 4 || (was == SPRING && s == AUTUMN) || (was == AUTUMN && s == SPRING);
                back += !fwd;
            }
            was = s;
        }
        if (ch > most) most = ch;
    }
    /* a line between two columns: found on the calendar's autumn day, stepped across 200 times */
    int lx = -1, lz = 0, flips = 0;
    at(20, LK_DAY_LEN / 2);
    for (int z = z0 - 1024; z < z0 + 1024 && lx < 0; z++)
        if (season_at(x0, z, -1) != season_at(x0, z + 1, -1)) { lx = x0; lz = z; }
    if (lx >= 0) {
        int was = season_at(lx, lz, -1);
        for (int k = 0; k < 200; k++) { int s = season_at(lx, lz + (k & 1), was); flips += s != was; was = s; }
    }
    printf("order: %d changes backward, at most %d a year; a line at z %d crossed 200 times: %d changes\n", back, most, lz, flips);
    CHECK(back == 0, "each year goes forward (%d backward)", back);
    CHECK(most <= 4, "4 changes a year at most (%d)", most);
    CHECK(lx >= 0 && flips <= 1, "no flicker on a line (%d changes; found %d)", flips, lx >= 0);

    /* a walk: 64 blocks along x from each place, every day of the year at noon, the season carried as the game does;
       the player's bug: a few steps up a knoll turned the whole view from summer to autumn */
    long walked = 0, wch = 0, wback = 0;
    for (int i = 0; i < NP; i++)
        for (int d = 0; d < YEAR_D; d++) {
            at(d, LK_DAY_LEN / 2);
            int was = season_at(px_[i], pz_[i], -1), last = -1, prev = -1;
            for (int k = 1; k <= 64; k++) {
                int s = season_at(px_[i] + k, pz_[i], was);
                if (s != was) { wch++; if (s == prev && k - last <= 32) wback++; prev = was; last = k; }
                was = s;
            }
            walked += 64;
        }
    printf("walk: %ld blocks, %ld changes (%.2f a 1000 blocks), %ld back within 32 blocks\n", walked, wch, 1000.0 * wch / walked, wback);
    CHECK(wback == 0, "a walk does not turn the season and back within 32 blocks (%ld)", wback);

    /* ---------- game ---------- */
    int f_warm = -1, f_cool = -1, s_warm = -1, s_cool = -1, cool = 0;
    for (int want = SUMMER; want <= AUTUMN; want++)             /* a place on land in that season with a tree in sight */
        for (int i = 0; i < NP; i++) {
            at(20, LK_DAY_LEN / 2);
            if (season_at(px_[i], pz_[i], -1) != want || height_at(px_[i], pz_[i]) <= SEA) continue;
            go(px_[i], pz_[i]);
            int lx = 0, ly = 0, lz = 0, best = 1 << 30;
            for (int dx = -14; dx <= 14; dx++)
                for (int dz = -14; dz <= 14; dz++) {
                    int x = px_[i] + dx, z = pz_[i] + dz, d = dx * dx + dz * dz;
                    for (int y = SEA; y < SEA + 60 && y < WH; y++)
                        if (get(x, y, z) == LEAVES && d >= 25 && d < best) { best = d; lx = x; ly = y; lz = z; }
                }
            if (best == 1 << 30) continue;
            aim_at((float)lx + 0.5f, (float)ly - 1.0f, (float)lz + 0.5f);
            at(20, LK_DAY_LEN / 2); step(px_[i], pz_[i]);
            if (want == SUMMER) { s_warm = season_shown(); f_warm = fall_texels(); shot("warm"); }
            else { s_cool = season_shown(); f_cool = fall_texels(); shot("cool"); cool = i; }
            break;
        }
    S.seasons = SEASONS_OFF;
    step(px_[cool], pz_[cool]);
    int s_off = season_shown();
    S.seasons = SEASONS_NORTH;
    printf("game, calendar autumn: a warm place shows %s (%d autumn texels of 64), a temperate one %s (%d); seasons off %s\n",
           s_warm >= 0 ? season_name[s_warm] : "-", f_warm, s_cool >= 0 ? season_name[s_cool] : "-", f_cool, season_name[s_off]);
    CHECK(s_warm == SUMMER && f_warm == 0, "a warm place's leaves: summer's (%d, %d texels)", s_warm, f_warm);
    CHECK(s_cool == AUTUMN && f_cool > 8, "a cooling place's leaves: autumn's (%d, %d texels)", s_cool, f_cool);
    CHECK(s_off == SUMMER, "seasons off: summer (%d)", s_off);

    printf("seasons: %d checks, %d failed  (%s)\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
