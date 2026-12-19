/*
 * hal_otter.c - the otter (LIFE.md 8b: small.c otters(), fish.c fish_stock / fish_otter_at, signs.c otter_sign). In the game itself, on a lake
 * dug in a cleared field (x -10..10, z 8..40, 4 deep; a one-block puddle beside it), the walker on the bank:
 *
 *   mass     the otter's take rules are the heron's times (8 kg / 1.5 kg)^0.75 = 3.5 (Kleiber: a need goes as M^0.75): OTTER_RATE and
 *            OTTER_FULL are that times the heron's 40 and 200, within 10%
 *   fishless none comes to water with no real take (a one-block puddle, the lake frozen in winter): its chance there is 0 and not one
 *            comes in an hour of dusks
 *   chance   a cell's chance goes with the take there (fish_stock, up to OTTER_FULL), within 2%; none under OTTER_RATE
 *   hour     most at dusk, then the night and dawn, the day least: dusk 1.4x night or more, 4x the day or more
 *   water    one swimming is on a water block; one on the bank is on dry ground beside water; it hauls out (a fish eaten on the bank)
 *   flee     a walker at a walk makes it dive at 12 blocks, a creeper at 6 (its fleeing is counted, not a flush of the heron's: it is gone
 *            some seconds after)
 *   bites    where it fishes the bites drop to a quarter (within 4 blocks, not 9), and recover within 45 s of its going
 *   bank     a fish landed within 6 blocks of it may be taken (about half), none farther, none with no otter near, none too big or small
 *            for 8 kg (the window of life.h)
 *   signs    spraints and slides only on a bank within a block of fish water of at least OTTER_RATE; none by the puddle or the frozen lake;
 *            some by the lake
 *   safe     it never hurts the walker (hp unchanged)
 *
 * usage: build/otter [DIR]   (DIR: a picture of one swimming, one on the bank and the signs; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;
static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define FPS TARGET_FPS

static int sx, sz, gy, tod, day;
static float px, pz, yaw, pitch;
static const char *shots;

static void hold_player(void)
{
    M.tod = (uint32_t)tod; M.day = (uint32_t)day; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20;
    P.yaw = yaw; P.pitch = pitch;
}
static void step(void) { hold_player(); input_t in = {0}; runner_sim(in); }
static void save_ppm(const char *name)
{
    if (!shots) return;
    hold_player();
    game_render_full(ref);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", shots, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = ref[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

#define LZ0 8
#define LZ1 30
#define LD  4
static void sb(int x, int y, int z, int b) { if (get(x, y, z) != b) set_block(x, y, z, b); }   /* (only what differs: the edit cap) */
static void dig(void)
{
    for (int dz = -12; dz <= 30; dz++) for (int dx = -28; dx <= 28; dx++) {
        int x = sx + dx, z = sz + dz;
        for (int y = gy - 9; y < gy - 1; y++) sb(x, y, z, DIRT);
        sb(x, gy - 1, z, GRASS);
        for (int y = gy; y < gy + 12 && y < WH; y++) sb(x, y, z, AIR);
        if (dx >= -10 && dx <= 10 && dz >= LZ0 && dz <= LZ1) for (int k = 1; k <= LD; k++) sb(x, gy - k, z, WATER);
        if (dx >= 16 && dx <= 24 && dz >= LZ0 && dz <= LZ0 + 8) sb(x, gy - 1, z, WATER);   /* a puddle: one block deep */
    }
}
static void settle(int frames) { for (int i = 0; i < frames; i++) step(); }

static int dusk_t(void) { M.day = (uint32_t)day; return night_start() - night_start() / 26; }   /* (the night comes later in summer: the day first) */
static int hour_t(int h) { M.day = (uint32_t)day; int n = night_start(); return h == 0 ? n - n / 26 : h == 1 ? n + n / 5 : h == 2 ? n / 13 / 2 : n * 4 / 10; }   /* dusk, night, dawn, day */
static int total_otters(void) { return small_otters; }

int main(int argc, char **argv)
{
    shots = argc > 1 ? argv[1] : NULL;
    runner_init();
    spawn_plain_only = true;                               /* the scene is the seed's old start (PLAN 19.8 moved the start to a tree) */
    chosen_seed = 4545;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    if (gy > WH - 16) gy = WH - 16;
    if (gy < 12) gy = 12;
    dig();
    px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    wave_hold = 0; wild_rest = false;
    climate_hold(0, 0);
    M.start = 1 + SPRING; day = SEASON_D + SEASON_D / 2;     /* midsummer */
    tod = dusk_t();
    mobs_clear();
    yaw = 1.5708f; pitch = -0.2f;
    step();
    int top;
    const int summer = SEASON_D + SEASON_D / 2, winter = 3 * SEASON_D + SEASON_D / 2;

    /* ---------- mass ---------- */
    {
        double m = pow(8.0 / 1.5, 0.75);
        printf("mass: OTTER_RATE %d (heron 40 x %.2f = %.0f), OTTER_FULL %d (heron 200 x %.2f = %.0f)\n", OTTER_RATE, m, 40 * m, OTTER_FULL, m, 200 * m);
        CHECK(fabs(OTTER_RATE / (40 * m) - 1) <= 0.1 && fabs(OTTER_FULL / (200 * m) - 1) <= 0.1, "an otter's take needs are the heron's x (8/1.5)^0.75 (%d %d)", OTTER_RATE, OTTER_FULL);
    }

    /* ---------- chance and fishless water ---------- */
    day = summer; tod = dusk_t(); hold_player();
    int k = otter_k();
    long good = 0, poor = 0, zero_bad = 0, prop_bad = 0, pud_over = 0, pud_n = 0, cells = 0;
    double cs_good = 0, cs_poor = 0, st_good = 0, st_poor = 0;
    for (int z = LZ0; z <= LZ1; z += 2) for (int x = -10; x <= 10; x += 2) {
        int wx = sx + x, wz = sz + z;
        int r = fish_stock(wx, wz);
        uint32_t c = small_otter_chance(wx, wz, k), want = r < OTTER_RATE ? 0 : (uint32_t)((long)(OTTER_BASE * k >> 8) * (r > OTTER_FULL ? OTTER_FULL : r) / OTTER_FULL);
        cells++;
        if (r < OTTER_RATE) { zero_bad += c != 0; poor++; cs_poor += c; st_poor += r; }
        else { good++; cs_good += c; st_good += r; prop_bad += fabs((double)c - (double)want) > 0.02 * want + 1; }
    }
    for (int z = LZ0; z <= LZ0 + 8; z += 2) for (int x = 16; x <= 24; x += 2) {
        int wx = sx + x, wz = sz + z;
        pud_n++; pud_over += small_otter_chance(wx, wz, 256) != 0 || fish_stock(wx, wz) >= OTTER_RATE;
    }
    printf("chance (dusk, midsummer): lake cells %ld, with a take >= %d: %ld (mean stock %.0f, mean chance %.0f of 65536), under: %ld (mean stock %.0f, chance %.0f); puddle cells with a take: %ld of %ld\n",
           cells, OTTER_RATE, good, good ? st_good / good : 0, good ? cs_good / good : 0, poor, poor ? st_poor / poor : 0, poor ? cs_poor / poor : 0, pud_over, pud_n);
    CHECK(good >= 20, "the lake has cells with an otter's take (%ld)", good);
    CHECK(zero_bad == 0, "no chance of an otter where the take is under %d (%ld cells)", OTTER_RATE, zero_bad);
    CHECK(prop_bad == 0, "a cell's chance goes with its take, within 2%% (%ld cells off)", prop_bad);
    CHECK(pud_over == 0, "a one-block puddle has no take for an otter (%ld of %ld cells)", pud_over, pud_n);
    day = winter; hold_player();
    long fr_n = 0, fr_bad = 0;
    for (int z = LZ0; z <= LZ1; z += 4) for (int x = -10; x <= 10; x += 4) { fr_n++; fr_bad += small_otter_chance(sx + x, sz + z, 256) != 0; }
    printf("the lake in winter: %ld of %ld cells with a chance (stock at the middle %d)\n", fr_bad, fr_n, fish_stock(sx, sz + 20));
    CHECK(fr_bad == 0, "no chance of an otter on the frozen cold lake (%ld of %ld cells)", fr_bad, fr_n);

    /* ---------- the hour ---------- */
    {
        long n[4] = {0}, st[4] = {0}, pres[4] = {0};     /* dusk, night, dawn, day */
        long hauls = 0, dives = 0, swim_ok = 0, swim_n = 0, bank_ok = 0, bank_n = 0, hp_lost = 0, catches = 0;
        for (int h = 0; h < 4; h++) for (int p = 0; p < 16; p++) {
            day = summer; tod = hour_t(h); px = (float)sx + 0.5f + (float)(p - 8); pz = (float)sz + 0.5f; hold_player();
            small_clear(); settle(20);
            int o0 = small_otters, d0 = small_odives, h0 = small_ohaul, c0 = small_ocatch;
            for (int f = 0; f < 300 * FPS; f++) {
                step();
                if (f % 32 == 0) {
                    int ox, oz, s = small_otter(&ox, &oz);
                    if (s) {
                        pres[h] += 32;
                        int d = fish_depth(ox, oz, &top);
                        if (s == 1) { swim_n++; swim_ok += d >= 1 && get(ox, top, oz) == WATER; }
                        if (s == 3) {
                            bank_n++;
                            bool wn = false;
                            const int dd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                            for (int q = 0; q < 4; q++) for (int w = 1; w <= 2; w++) wn |= fish_depth(ox + dd[q][0] * w, oz + dd[q][1] * w, &top) >= 1;
                            bank_ok += d == 0 && wn && get(ox, colh_at(ox, oz) - 1, oz) != WATER;
                        }
                    }
                }
                hp_lost += P.hp < 20;
            }
            n[h] += small_otters - o0; dives += small_odives - d0; hauls += small_ohaul - h0; catches += small_ocatch - c0;
        }
        printf("otters that came in 16 x 300 s: dusk %ld, night %ld, dawn %ld, day %ld; dives %ld, fish caught %ld, hauled out %ld; seen swimming %ld (on water %ld), on the bank %ld (on dry ground by water %ld)\n",
               n[0], n[1], n[2], n[3], dives, catches, hauls, swim_n, swim_ok, bank_n, bank_ok);
        (void)st;
        printf("frames with an otter present: dusk %ld night %ld dawn %ld day %ld of %d\n", pres[0], pres[1], pres[2], pres[3], 16 * 300 * FPS);
        CHECK(n[0] >= 8, "otters come to the lake at dusk (%ld)", n[0]);
        day = summer; hold_player();
        int kd = 0, kn = 0, kw = 0;   /* the hours' weights (otter_k): the model the counts follow */
        tod = hour_t(0); hold_player(); kd = otter_k(); tod = hour_t(1); hold_player(); kn = otter_k(); tod = hour_t(3); hold_player(); kw = otter_k();
        printf("otter_k: dusk %d, night %d, day %d of 256\n", kd, kn, kw);
        CHECK(kd * 10 >= kn * 14 && kd >= 8 * kw && pres[0] >= pres[1] && pres[0] >= 4 * pres[3], "most at dusk: 1.4x the night's weight and 8x the day's, and the time spent follows (%ld, %ld, %ld frames)", pres[0], pres[1], pres[3]);
        CHECK(swim_n > 0 && swim_ok == swim_n, "a swimming otter is on a water block (%ld of %ld)", swim_ok, swim_n);
        CHECK(dives > 0 && catches > 0, "otters dive and catch fish (%ld, %ld)", dives, catches);
        CHECK(hauls > 0 && bank_n > 0 && bank_ok == bank_n, "an otter hauls out to eat, onto dry ground by the water (%ld hauls, %ld of %ld looks)", hauls, bank_ok, bank_n);
        CHECK(hp_lost == 0, "an otter never hurts the walker (%ld frames of lost hp)", hp_lost);
        (void)total_otters;
    }

    /* ---------- fishless: an hour of dusks by the puddle and the frozen lake ---------- */
    {
        long came = 0;
        px = (float)sx + 20.5f; pz = (float)sz - 8.5f;   /* the walker south of the puddle only (the lake is more than 22 off? no: the puddle is the near water) */
        for (int mode = 0; mode < 2; mode++) for (int p = 0; p < 6; p++) {
            day = mode ? winter : summer; tod = dusk_t();
            px = mode ? (float)sx + 0.5f + (float)(p - 3) * 3 : (float)sx + 20.5f + (float)(p - 3);
            pz = mode ? (float)sz + 0.5f : (float)sz + 4.5f;   /* (the lake is within 22 of the walker at the puddle: the check below moves it off) */
            hold_player();
            small_clear(); settle(20);
            int o0 = small_otters;
            if (mode == 0) {   /* by the puddle: the lake's cells are out of the walker's 22 blocks */
                int lake_near = 0;
                for (int z = LZ0; z <= LZ1; z++) for (int x = -10; x <= 10; x++) { float dx = (float)(sx + x) - px, dz = (float)(sz + z) - pz; lake_near += dx * dx + dz * dz < 22 * 22; }
                if (lake_near) { px = (float)sx + 27.5f; pz = (float)sz - 8.5f; }
            }
            for (int f = 0; f < 300 * FPS; f++) step();
            came += small_otters - o0;
        }
        printf("fishless: otters that came by the puddle and to the frozen lake in 12 x 300 s of dusk: %ld\n", came);
        CHECK(came == 0, "no otter comes to water with no real take (%ld)", came);
    }

    /* ---------- flee ---------- */
    {
        float fd[2] = {0, 0}, fmin[2] = {99, 99}, fmax[2] = {0, 0};
        long fl[2] = {0, 0};
        for (int mode = 0; mode < 2; mode++)
            for (int tries = 0; tries < 6; tries++) {   /* a swimmer put at the lake's end, the walker coming on from the bank */
                day = summer; tod = dusk_t(); px = (float)sx + 0.5f + (float)(tries - 3) * 2; pz = (float)sz + 4.5f; hold_player();
                small_clear(); settle(20);
                int ox = sx + tries - 3, oz = sz + 22;
                small_put_otter(ox, gy - 1, oz, 0, 1 | 1 << 2, 0);
                int f0 = small_oflee[0] + small_oflee[1];
                float sp = mode ? 0.03f : 0.12f, x = px, zz = mode ? pz + 12.0f : pz;   /* a creeper starts 12 blocks on: inside the walker's range, outside its own */
                float dx = (float)ox + 0.5f - x, dz = (float)oz + 0.5f - zz, dd = sqrtf(dx * dx + dz * dz);
                for (int g = 0; g < 900; g++) {
                    x += dx / dd * sp; zz += dz / dd * sp;
                    hold_player(); P.x = x; P.z = zz; P.vx = dx / dd * sp; P.vz = dz / dd * sp;
                    input_t in = {0}; runner_sim(in);
                    if (small_oflee[0] + small_oflee[1] > f0) {
                        float rx = (float)ox + 0.5f - x, rz = (float)oz + 0.5f - zz, r = sqrtf(rx * rx + rz * rz);
                        fl[mode]++; fd[mode] += r; fmin[mode] = fminf(fmin[mode], r); fmax[mode] = fmaxf(fmax[mode], r);
                        break;
                    }
                }
            }
        printf("flee: at a walk %ld (%.1f blocks, %.1f-%.1f), at a creep %ld (%.1f, %.1f-%.1f)\n", fl[0], fl[0] ? fd[0] / fl[0] : 0, fmin[0], fmax[0], fl[1], fl[1] ? fd[1] / fl[1] : 0, fmin[1], fmax[1]);
        CHECK(fl[0] >= 3 && fmax[0] <= 12.8f && fmin[0] >= 11 && fl[1] >= 3 && fmax[1] <= 6.8f && fmin[1] >= 3 && fd[0] / (float)fl[0] > fd[1] / (float)fl[1] + 3,
              "an otter dives away at 12 blocks of a walker and 6 of a creeper (%.1f, %.1f)", fl[0] ? fd[0] / fl[0] : 0, fl[1] ? fd[1] / fl[1] : 0);
        px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    }

    /* ---------- the bites ---------- */
    {
        day = summer; tod = dusk_t(); px = (float)sx + 0.5f; pz = (float)sz + 12.5f; hold_player();
        settle(20); dig(); small_clear(); settle(2);
        int cx = sx + 2, cz = sz + 18, fx = sx + 2, fz = sz + 13;   /* where it swims; a spot 11 blocks off */
        int stock = fish_stock(cx, cz), far_stock = fish_stock(fx, fz);
        for (int i = 0; i < 45 * FPS; i++) { small_clear(); step(); } small_clear();
        small_put_otter(cx, gy - 1, cz, 0, 1 | 1 << 2, 0);
        int before = fish_rate(cx, cz), far_before = fish_rate(fx, fz);
        fish_otter_at(cx, cz);
        int during = fish_rate(cx, cz), near4 = fish_rate(cx + 3, cz), far_during = fish_rate(fx, fz);
        for (int i = 0; i < 45 * FPS; i++) { small_clear(); step(); }
        int after = fish_rate(cx, cz);
        printf("bites: stock %d, rate %d before, %d while it fishes (%d at 3 blocks, %d at 9 off of %d), %d 45 s after it went\n", stock, before, during, near4, far_during, far_before, after);
        CHECK(stock > 0 && before >= stock * 9 / 10 && during * 3 <= before && near4 * 3 <= fish_stock(cx + 3, cz) && far_during * 10 >= far_before * 9 && far_stock > 0,
              "the bites drop to a quarter near a fishing otter and not 9 blocks off (%d -> %d, %d -> %d)", before, during, far_before, far_during);
        CHECK(after * 10 >= stock * 9, "the bites are back 45 s after it went (%d of %d)", after, stock);
    }

    /* ---------- a fish landed near it ---------- */
    {
        small_clear(); pz = (float)sz + 12.5f; hold_player();
        int bx = sx + 2, bz = sz + 18;
        small_put_otter(bx, gy - 1, bz, 0, 1 | 1 << 2, 0);
        long near_t = 0, far_t = 0, big_t = 0, tiny_t = 0;
        for (int i = 0; i < 400; i++) {
            M.tod = (uint32_t)(tod + i * 7); step(); small_clear(); small_put_otter(bx, gy - 1, bz, 0, 1 | 1 << 2, 0);
            near_t += small_otter_takes(bx + 3, bz, 0.5f);
            far_t += small_otter_takes(bx + 8, bz, 0.5f);
            big_t += small_otter_takes(bx + 3, bz, 30.0f);
            tiny_t += small_otter_takes(bx + 3, bz, 0.0001f);
        }
        small_clear();
        long none_t = 0;
        for (int i = 0; i < 400; i++) { small_clear(); step(); small_clear(); none_t += small_otter_takes(bx + 3, bz, 0.5f); }
        printf("a fish landed: taken %ld of 400 within 3 blocks, %ld at 8, %ld of a 30 kg one, %ld of a 0.1 g one, %ld with no otter\n", near_t, far_t, big_t, tiny_t, none_t);
        CHECK(near_t >= 120 && near_t <= 280 && far_t == 0 && big_t == 0 && tiny_t == 0 && none_t == 0,
              "a landed fish within 6 blocks of an otter is taken about half the time, never farther, never too big or small, never with no otter (%ld %ld %ld %ld %ld)", near_t, far_t, big_t, tiny_t, none_t);
    }

    /* ---------- signs ---------- */
    {
        day = summer; tod = dusk_t(); pz = (float)sz + 12.5f; hold_player(); settle(4); dig();
        for (int z = sz + LZ0; z <= sz + 22; z++) for (int x = sx - 27; x <= sx - 13; x++) for (int k = 1; k <= LD; k++) sb(x, gy - k, z, WATER);   /* (a second lake: more bank to count signs on) */
        settle(2);
        long bad = 0, by_pud = 0, far_n = 0, slides = 0, sprs = 0;
        for (int gz = (sz - 12) / SIGN_G; gz <= (sz + 30) / SIGN_G; gz++) for (int gx = (sx - 28) / SIGN_G; gx <= (sx + 28) / SIGN_G; gx++) {
            sign_see_t o;
            if (!signs_square(gx, gz, &o) || (o.kind != SG_SPRAINT && o.kind != SG_SLIDE)) continue;
            int x = ffloor(o.x), z = ffloor(o.z);
            bool ok = false;
            const int dd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (int q = 0; q < 4; q++) if (fish_depth(x + dd[q][0], z + dd[q][1], &top) >= 1 && fish_stock(x + dd[q][0], z + dd[q][1]) >= OTTER_RATE) ok = true;
            bad += !ok;
            if (x >= sx + 14 && x <= sx + 26 && z <= sz + LZ0 + 10) by_pud++;
            else if (!ok) far_n++;
            slides += o.kind == SG_SLIDE; sprs += o.kind == SG_SPRAINT;
        }
        printf("signs: %ld spraints and %ld slides by the lake, %ld by the puddle, %ld elsewhere, %ld not by fish water\n", sprs, slides, by_pud, far_n, bad);
        CHECK(sprs + slides >= 1, "an otter's spraints and slides show on the lake's banks (%ld, %ld)", sprs, slides);
        CHECK(bad == 0 && by_pud == 0, "spraints and slides only by water with fish (%ld not, %ld by the puddle)", bad, by_pud);
        day = winter; hold_player(); settle(4);
        long wsn = 0;
        for (int gz = (sz - 12) / SIGN_G; gz <= (sz + 30) / SIGN_G; gz++) for (int gx = (sx - 28) / SIGN_G; gx <= (sx + 28) / SIGN_G; gx++) {
            sign_see_t o;
            wsn += signs_square(gx, gz, &o) && (o.kind == SG_SPRAINT || o.kind == SG_SLIDE);
        }
        printf("signs by the frozen lake: %ld\n", wsn);
        CHECK(wsn == 0, "none by the frozen lake (%ld)", wsn);
    }

    /* ---------- pictures ---------- */
    if (shots) {
        day = summer; tod = dusk_t(); px = (float)sx + 0.5f; pz = (float)sz + 0.5f; hold_player(); small_clear(); settle(10);
        small_put_otter(sx + 1, gy - 1, sz + 14, 0, 2 | 1 << 2, 0); yaw = atan2f(14.0f, 1.0f); pitch = -0.1f; save_ppm("otter_swim");
        small_clear(); small_put_otter(sx + 2, gy, sz + 7, 2, 2, 0); yaw = atan2f(7.0f, 2.0f); pitch = -0.2f; save_ppm("otter_bank");
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
