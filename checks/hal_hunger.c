/*
 * hal_hunger.c - test host for LIGHTKEEP's food signs (lightkeep.c food_signs, items.c leaf_apple, render.c apple_px):
 * a hungry player with nothing to eat sees where food is, shown and never told. Checks, each against its model:
 *   odds     the share of leaves holding a ripe apple is the blind roll's odds (block_drop: an apple in 20, autumn 5,
 *            times wild_food_k, of the 11 in 12 that are no sapling) at a hungry, a starting and a full stock: the
 *            food economy (build/food) is the same, only now it can be seen; more apples the hungrier
 *   honest   a leaf drawn with an apple gives one when broken, a plain leaf never does
 *   on/off   the signs come on hungry (stomach 13 or less) with less than an apple's worth in the bag, never fed,
 *            never with food carried, never in creative; they go once there is food in the bag
 *   true     every sign is on food: a ripe apple seen from the air, an eatable mushroom (not the red one), a grazer
 *   rate     the signs' looks find food as often as the cone's own share of food columns says (1 - (1 - q)^6 a look),
 *            oftener the hungrier (a look every 0.8 s at 13, 0.2 s near 0)
 *   first    from 20 spots by trees, the first sign comes as soon as the model says (geometric, 1 / p looks)
 *   trail    TK_FOOD: the signs coming on, the food got while on, their going
 *   answer   raw meat eaten says, once, that a furnace makes more of it (lint: an answer)
 *
 * usage: build/hunger [dir]   (with a dir: hungry.ppm and fed.ppm, the same trees; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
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

static void ppm(const char *name)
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

static int food_keep = 20;                                  /* the stomach held where the check wants it */
static void press(uint16_t held) { input_t in = {0}; in.held = held; P.hp = 20; P.food = food_keep; runner_sim(in); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static int ground_y(int x, int z)                           /* a stander's ground: under a tree's crown, not on it */
{
    for (int k = colh_at(x, z) - 1; k > 0; k--) { int b = get(x, k, z); if (b != LEAVES && b != AIR && !(bflag[b] & F_CROSS)) return k + 1; }
    return 1;
}
static void stand(int x, int z) { P.x = (float)x + 0.5f; P.z = (float)z + 0.5f; P.y = (float)ground_y(x, z); P.vx = P.vy = P.vz = 0; }
static void bag(int apples, int mush)
{
    memset(P.inv, 0, sizeof P.inv);
    if (apples) P.inv[1] = (slot_t){I_APPLE, (uint8_t)apples, 0};
    if (mush) P.inv[2] = (slot_t){I_MUSHROOM, (uint8_t)mush, 0};
}
static uint32_t hour_key = 1000;
static void apples_now(void) { apple_set(hour_key++); }     /* the hour's snapshot taken now */

static double model_share(void)                             /* the blind roll's apple odds at the stock now */
{
    double den = season_now() == AUTUMN ? 5 : 20, c = 256.0 * 11 * wild_food_k(food_stock()) / (den * 12);
    return (c > 65535 ? 65535 : c) / 65536.0;
}
static double leaf_share(int n)
{
    int a = 0;
    for (int i = 0; i < n; i++) a += leaf_apple(i % 61 - 30, 40 + i / 3721, i / 61 % 61 - 30);
    return (double)a / n;
}
static double blind_share(int n)
{
    int a = 0, s;
    for (int i = 0; i < n; i++) a += block_drop(LEAVES, hash4(i, 7, 3, 5150), &s) == I_APPLE;
    return (double)a / n;
}

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int food_events(uint32_t from, int *last)
{
    int n = 0;
    for (uint32_t i = from, to = trail_at(); i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        if (e.kind == TK_FOOD) { n++; *last = (int)e.arg; }
    }
    return n;
}

static bool aims(int x, int y, int z, int sx, int sz)      /* from there the cross is on it (no other leaf in front) */
{
    stand(sx, sz); aim_at((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f);
    hit_t h;
    pick(5.0f, &h);
    return h.x == x && h.y == y && h.z == z;
}
static bool break_at(int x, int y, int z, int sx, int sz)   /* stand by it, aim and break it (only it) */
{
    int b = get(x, y, z);
    for (int i = 0; i < 200 && get(x, y, z) == b; i++) { if (!aims(x, y, z, sx, sz)) return false; press(BTN_R); }
    press(0); press(0);
    return get(x, y, z) != b;
}

/* A sign is true: an apple's glint shows in the open beside (or under) a ripe apple leaf, a mushroom's on an eatable one,
 * a grazer's on it. */
static bool sign_true(int k, int x, int y, int z)
{
    int g;
    if (k == FS_APPLE) {
        static const int d[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        if (get(x, y, z) != AIR) return false;
        for (int i = 0; i < 5; i++) if (food_at(x + d[i][0], y + d[i][1], z + d[i][2], &g, &g, &g) == FS_APPLE) return true;
        return false;
    }
    if (k == FS_MUSH) return food_at(x, y, z, &g, &g, &g) == FS_MUSH && get(x, y, z) != FLOWER_R;
    if (k == FS_MEAT) {
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_BOAR && ffloor(mobs[i].x) == x && ffloor(mobs[i].z) == z) return true;
        return false;
    }
    return false;
}

/* The cone's food share: of the 256 x 16 places one look can try, how many find food in sight (the pick's own geometry). */
static double cone_q(void)
{
    int n = 0, gx, gy, gz;
    for (int ai = 0; ai < 256; ai++) for (int di = 0; di < 16; di++) {
        float a = P.yaw + (float)(ai - 128) * (0.6f / 128), d = 3.0f + (float)di * 0.85f;
        int x = ffloor(P.x + fcos(a) * d), z = ffloor(P.z + fsin(a) * d), top = colh_at(x, z);
        if (top >= WH) continue;
        for (int y = top - 1; y > top - 15 && y > 0; y--) if (food_at(x, y, z, &gx, &gy, &gz) && food_seen(gx, gy, gz)) { n++; break; }
    }
    return n / 4096.0;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NORMAL;
    M.start = 1 + SUMMER; M.day = 4;
    toast_clear();
    mobs_clear();

    /* ---------- odds: the apples on the leaves are the blind roll's, more the hungrier ---------- */
    {
        static const int stomach[3] = {6, 20, 20}, carried[3] = {0, 0, 6};   /* hungry, the start, full with 6 apples carried */
        double sh[3];
        const int N = 100000;
        for (int c = 0; c < 3; c++) {
            P.food = stomach[c]; bag(carried[c], 0); apples_now();
            double p = model_share(), got = leaf_share(N), bl = blind_share(N), sd = sqrt(p * (1 - p) / N);
            sh[c] = got;
            printf("stock %d: leaves with an apple %.4f (model %.4f), blind roll %.4f\n", food_stock(), got, p, bl);
            CHECK(fabs(got - p) <= 4 * sd + 1.0 / N, "stock %d: the apple leaves' share is the roll's odds (%.4f, model %.4f)", food_stock(), got, p);
            CHECK(fabs(got - bl) <= 4 * sqrt(2.0) * sd + 2.0 / N, "stock %d: as many apples as the blind roll gave (%.4f, %.4f)", food_stock(), got, bl);
        }
        CHECK(sh[0] > sh[1] && sh[1] > sh[2], "more apples the hungrier (%.3f, %.3f, %.3f)", sh[0], sh[1], sh[2]);
        P.food = 6; bag(0, 0);
        uint32_t k0 = apple_sig();
        apple_set(hour_key - 1);                                /* the same hour again: no new snapshot */
        P.food = 20; bag(9, 0); apple_set(hour_key - 1);
        CHECK(apple_sig() == k0, "the apples hold through the hour as the stock changes");
        apples_now();
        CHECK(apple_sig() != k0, "a new hour takes the stock anew");
    }

    /* ---------- on and off ---------- */
    {
        bool fed, hungry, carried, mush, creative;
        P.food = 20; bag(0, 0); fed = food_signs();
        P.food = 8; bag(0, 0); hungry = food_signs();
        bag(1, 0); carried = food_signs();
        bag(0, 1); mush = food_signs();
        bag(0, 0); M.mode = MODE_CREATIVE; creative = food_signs(); M.mode = MODE_SURVIVAL;
        CHECK(!fed && hungry && !carried && mush && !creative, "signs: off fed %d, on hungry %d, off with an apple %d, on with one mushroom %d, off in creative %d", fed, hungry, carried, mush, creative);
        P.food = 13; int p13 = food_sign_period(); P.food = 1; int p1 = food_sign_period();
        printf("a look every %d frames at stomach 13, %d at 1\n", p13, p1);
        CHECK(p13 <= 24 && p1 <= 8 && p1 < p13, "oftener the hungrier (%d, %d frames)", p13, p1);
    }

    /* ---------- spots by trees: the first sign, every sign true, the rate against the cone's share ---------- */
    int x0 = ffloor(P.x), z0 = ffloor(P.z), spots = 0, sx[20], sz[20];
    P.food = 6; bag(0, 0); apples_now();
    for (int r = 4; r < 60 && spots < 20; r += 3)
        for (int a = 0; a < 24 && spots < 20; a++) {
            int x = x0 + (int)(r * cosf(a * 0.2618f)), z = z0 + (int)(r * sinf(a * 0.2618f)), gy, ok = 0;
            if (!in_window(x, z) || colh_at(x, z) >= WH || get(x, ground_y(x, z) - 1, z) == WATER) continue;
            bool far = true;
            for (int s = 0; s < spots; s++) far &= abs(sx[s] - x) + abs(sz[s] - z) >= 6;
            for (int dx = -10; dx <= 10 && !ok; dx += 2) for (int dz = -10; dz <= 10 && !ok; dz += 2)
                for (int y = colh_at(x + dx, z + dz) - 1; y > colh_at(x + dx, z + dz) - 15 && y > 0 && !ok; y--) ok = food_at(x + dx, y, z + dz, &gy, &gy, &gy);
            if (far && ok && ground_y(x, z) > SEA) { sx[spots] = x; sz[spots] = z; spots++; }
        }
    printf("%d spots by trees with food near\n", spots);
    CHECK(spots >= 12, "spots with food near enough to look from (%d)", spots);
    int looks = 0, hits = 0, untrue = 0, seen_first = 0, pic_x = 0, pic_z = 0;
    double pic_q = -1;
    float pic_yaw = 0;
    double want = 0, var = 0, first_m = 0, first_v = 0, first_got = 0;
    for (int s = 0; s < spots; s++) {
        stand(sx[s], sz[s]);
        float best = 0; double bq = -1;                     /* face the way with the most food in the cone */
        for (int t = 0; t < 8; t++) { P.yaw = t * 0.7854f; double q = cone_q(); if (q > bq) { bq = q; best = P.yaw; } }
        P.yaw = best; P.pitch = 0;
        if (bq > pic_q) { pic_q = bq; pic_x = sx[s]; pic_z = sz[s]; pic_yaw = best; }
        double ph = 1 - pow(1 - bq, 6);
        int first = -1;
        for (int l = 0; l < 400; l++) {
            int x, y, z, k = food_sign_pick((uint32_t)(s * 7919 + l * 13), &x, &y, &z);
            looks++;
            if (!k) continue;
            hits++;
            if (first < 0) first = l;
            untrue += !sign_true(k, x, y, z);
        }
        want += 400 * ph; var += 400 * ph * (1 - ph);
        if (ph > 0) { first_m += 1 / ph; first_v += (1 - ph) / (ph * ph); seen_first++; first_got += first < 0 ? 400 : first + 1; }
    }
    printf("looks %d: %d found food (model %.0f), %d not on food; first sign after %.1f looks a spot (model %.1f)\n",
           looks, hits, want, untrue, seen_first ? first_got / seen_first : 0, seen_first ? first_m / seen_first : 0);
    CHECK(untrue == 0, "every sign is on food (%d not)", untrue);
    CHECK(fabs(hits - want) <= 4 * sqrt(var) + 2, "the looks find food as often as the cone's share says (%d, model %.0f +- %.0f)", hits, want, 4 * sqrt(var));
    CHECK(fabs(first_got - first_m) <= 4 * sqrt(first_v) + 2, "the first sign comes as soon as the model says (%.0f looks in all, model %.0f)", first_got, first_m);
    P.food = 6;
    double first_s = seen_first ? first_got / seen_first * food_sign_period() / TARGET_FPS : 0;
    printf("hungry (stomach 6): the first sign %.1f s after looking toward the trees\n", first_s);
    CHECK(first_s > 0 && first_s <= 3.0, "hungry, a sign within 3 s of looking at trees (%.1f s)", first_s);

    /* ---------- honest: an apple leaf gives an apple, a plain one never; the trail; the glint in the air ---------- */
    {
        int ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0, sax = 0, saz = 0, sbx = 0, sbz = 0;
        for (int dx = -24; dx <= 24 && !(ax && bx); dx++) for (int dz = -24; dz <= 24 && !(ax && bx); dz++) {
            int x = x0 + dx, z = z0 + dz;
            for (int y = colh_at(x, z) - 1; y > 0; y--) {
                if (get(x, y, z) != LEAVES || get(x, y - 1, z) != AIR) continue;
                int g = ground_y(x, z);
                if (y - g > 3 || y - g < 1) continue;           /* in reach from the ground under it, beside */
                int s2x = x + 2, s2z = z;
                if (get(s2x, g, s2z) != AIR || get(s2x, g + 1, s2z) != AIR || ground_y(s2x, s2z) != g || !aims(x, y, z, s2x, s2z)) continue;
                if (leaf_apple(x, y, z) && !ax) { ax = x; ay = y; az = z; sax = s2x; saz = s2z; }
                if (!leaf_apple(x, y, z) && !bx) { bx = x; by = y; bz = z; sbx = s2x; sbz = s2z; }
            }
        }
        CHECK(ax && bx, "an apple leaf and a plain one in reach (%d %d)", ax, bx);
        if (ax && bx) {
            /* the pictures first: the same tree hungry (more apples, a glint) and fed */
            {                                               /* the picture from the open, the trees before it: back off the spot out from under the crowns */
                int bx0 = pic_x, bz0 = pic_z; double bq = -1;
                for (int back = 0; back <= 10; back++) {
                    int x = bx0 - (int)lroundf(cosf(pic_yaw) * back), z = bz0 - (int)lroundf(sinf(pic_yaw) * back);
                    if (!in_window(x, z) || colh_at(x, z) > ground_y(x, z) + 1 || get(x, ground_y(x, z) - 1, z) == WATER) continue;
                    stand(x, z); P.yaw = pic_yaw; double q = cone_q();
                    if (q > bq) { bq = q; pic_x = x; pic_z = z; }
                }
            }
            food_keep = 20; bag(30, 0); apples_now();
            for (int i = 0; i < 60; i++) { stand(pic_x, pic_z); P.yaw = pic_yaw; P.pitch = 0.1f; press(0); }   /* the spot with the most food in view */
            toast_clear(); game_render_full(lcd); ppm("fed");
            food_keep = 3; bag(0, 0); apples_now();
            uint32_t t0 = trail_at();
            int last = -1, glints = 0;
            for (int i = 0; i < 90; i++) {
                stand(pic_x, pic_z); P.yaw = pic_yaw; P.pitch = 0.1f;
                uint32_t f0 = fx_sig(); press(0); glints += fx_sig() != f0;
            }
            toast_clear(); game_render_full(lcd); ppm("hungry");
            int on = food_events(t0, &last);
            CHECK(on == 1 && last == 3 << 3, "the signs coming on are logged with the stomach (%d events, arg %d)", on, last);
            CHECK(glints > 10, "hungry by the trees, glints rise (%d frames of 90 changed the air)", glints);
            CHECK(leaf_apple(ax, ay, az), "the apple leaf is still one after the hour's snapshot");

            int a0 = inv_count(I_APPLE);
            t0 = trail_at();
            bool broke = break_at(ax, ay, az, sax, saz);
            int got = inv_count(I_APPLE) - a0, n = food_events(t0, &last);
            CHECK(broke && got == 1, "a leaf drawn with an apple gives one (broke %d, +%d)", broke, got);
            CHECK(n >= 1, "the apple got under the signs is logged (%d events, last %d)", n, last);
            press(0);
            CHECK(!food_signs(), "an apple in the bag: the signs go");
            a0 = inv_count(I_APPLE);
            broke = break_at(bx, by, bz, sbx, sbz);
            CHECK(broke && inv_count(I_APPLE) == a0, "a plain leaf gives none (broke %d, +%d)", broke, inv_count(I_APPLE) - a0);

            /* blind: how many leaves for an apple without the signs; with them, one */
            printf("leaves broken for an apple: blind %.1f (hungry), seen 1\n", 1 / model_share());
        }
    }

    /* ---------- the answer: raw meat eaten says a furnace makes more of it, once ---------- */
    {
        food_keep = 10;
        memset(P.inv, 0, sizeof P.inv);
        P.inv[0] = (slot_t){I_RAW_MEAT, 3, 0}; P.sel = 0;
        P.pitch = 1.4f;                                     /* (at the sky: nothing to use but the food) */
        toast_clear(); press(0);
        uint32_t s0 = toast_sig();
        press(BTN_L); press(0);
        bool told = toast_sig() != s0;
        for (int i = 0; i < 20; i++) press(0);
        toast_clear(); press(0);
        uint32_t s1 = toast_sig();
        press(BTN_L); press(0);
        CHECK(told && toast_sig() == s1 && P.inv[0].n == 1, "raw meat eaten: told once (%d, then %d), both eaten (%d left)", told, toast_sig() != s1, P.inv[0].n);
    }

    printf("hunger: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
