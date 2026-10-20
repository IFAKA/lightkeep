/*
 * hal_food.c - test host for wild food (items.c, wild_food_k): food on hand settles in a band, however hard
 * the player forages. A model player, a second at a time for four hours: hunger takes a point every 30 s
 * (survival_rules while moving), they eat whenever the bar is 16 or under (healing needs 16), and they
 * break leaves and kill boars at a rate that, at today's odds, would feed them `e` times what hunger takes
 * (half from apples, half from meat). The leaves and boars go through the game's own block_drop and
 * wild_meat, so this is the code's band, not a copy of it.
 *
 * Bands (the model): the stock settles at 30 + 6 log2(e) (within 5), and for e from 1/2 to 4 inside
 * 10 .. 45 (8x at 48, the model's own number) (under 10 you cannot stay at 16 for healing; over 45, a day and a half, food stops
 * being a choice); autumn's four times the apples stays under 45; without the rule (k = 1) 2x would pile
 * past 45, which is why it is there. k runs from 4x to 1/16x so that both ends keep a margin: at a clamp
 * where supply x k only equals demand the stock has nothing pulling it back and wanders off.
 *
 * usage: build/food   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 12345;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static bool eat_one(void)                                  /* the biggest that fits the bar, else the smallest */
{
    int best = -1, small = -1;
    for (int i = 0; i < INV_N; i++) {
        const slot_t *s = &P.inv[i];
        if (!s->n || items[s->id].kind != K_FOOD) continue;
        int f = items[s->id].food;
        if (P.food + f <= 20 && (best < 0 || f > items[P.inv[best].id].food)) best = i;
        if (small < 0 || f < items[P.inv[small].id].food) small = i;
    }
    int i = best >= 0 ? best : small;
    if (i < 0) return false;
    P.food += items[P.inv[i].id].food;
    if (P.food > 20) P.food = 20;
    if (--P.inv[i].n == 0) P.inv[i].id = 0;
    return true;
}

/* e: the supply at k = 1, over what hunger takes; ruled: the game's odds, or k = 1 (block_drop at the stock
 * that gives 256); returns the mean stock over the last three hours, and the share of minutes in 10 .. 45 */
static double run(double e, bool ruled, int *in_band, int *lowest)
{
    memset(P.inv, 0, sizeof P.inv);
    P.food = 20;
    double leaf = 0, boar = 0, sum = 0;
    int n = 0, band = 0, low = 999;
    for (int t = 1; t <= 4 * 3600; t++) {
        if (t % 30 == 0 && P.food) P.food--;
        while (P.food <= 16 && eat_one()) {}
        for (leaf += e / 12.0; leaf >= 1; leaf--) {        /* an apple is 4 at 1 in 20: 0.2 a leaf, half of 2 a minute */
            int c, saved = P.food, id;
            if (!ruled) P.food -= food_stock() - FOOD_TARGET;   /* the odds seen at the target: k = 1 */
            id = block_drop(LEAVES, rnd(), &c);
            P.food = saved;
            if (id == I_APPLE) inv_add(I_APPLE, 1);
        }
        for (boar += e / 360.0; boar >= 1; boar--) {       /* 2 raw meat at 3: 6 a boar */
            int saved = P.food;
            if (!ruled) P.food -= food_stock() - FOOD_TARGET;
            int m = wild_meat(rnd());
            P.food = saved;
            if (m) inv_add(I_RAW_MEAT, m);
        }
        if (t > 3600 && t % 60 == 0) {
            int f = food_stock();
            sum += f; n++;
            if (f >= 10 && f <= 45) band++;
            if (f < low) low = f;
        }
    }
    *in_band = n ? band * 100 / n : 0;
    *lowest = low;
    return sum / n;
}

int main(void)
{
    runner_init();
    chosen_seed = 4343;
    start_world(1, MODE_SURVIVAL);

    CHECK(wild_food_k(30) == 256 && wild_food_k(24) == 512 && wild_food_k(18) == 1024 && wild_food_k(36) == 128
          && wild_food_k(54) == 16 && wild_food_k(0) == 1024 && wild_food_k(99) == 16,
          "k: 1 at 30, 2x at 24, 4x at 18, 1/2 at 36, 1/16 at 54 (%d %d %d %d %d)",
          wild_food_k(30), wild_food_k(24), wild_food_k(18), wild_food_k(36), wild_food_k(54));
    for (int f = 0; f < 99; f++) CHECK(wild_food_k(f + 1) <= wild_food_k(f), "k falls as the stock grows (%d)", f);

    svc_day = 9000;                                        /* 2024-08-23: summer */
    static const double es[] = {0.5, 1, 2, 4, 8};
    printf("effort  stock  model  in 10..45  lowest\n");
    int band, low;
    for (int i = 0; i < 5; i++) {
        double f = run(es[i], true, &band, &low), model = FOOD_TARGET + FOOD_HALF * log2(es[i]);
        printf("%5.1fx  %5.1f  %5.1f  %8d%%  %6d\n", es[i], f, model, band, low);
        CHECK(fabs(f - model) <= 5, "%.1fx settles near the model: %.1f, %.1f", es[i], f, model);
        if (es[i] <= 4) CHECK(f >= 10 && f <= 45 && band >= 80, "%.1fx: the stock stays in 10 .. 45 (%.1f, %d%% of minutes)", es[i], f, band);
    }
    double raw = run(2, false, &band, &low);
    printf("  2.0x  %5.1f  without the rule\n", raw);
    CHECK(raw > 45, "without the rule, 2x piles past 45 (%.1f): the rule is needed", raw);
    svc_day = 9056;                                        /* 2024-10-17: autumn, four times the apples */
    double fa = run(1, true, &band, &low);
    printf("  1.0x  %5.1f  autumn\n", fa);
    CHECK(fa > 30 && fa <= 45, "autumn: more food, still in the band (%.1f)", fa);

    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
