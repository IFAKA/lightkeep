/*
 * hal_life.c - the living land in the game (eco.c, ECOLOGY.md): build/eco's checks, on the game's own cells.
 *
 *   settled  the live cells round you, left alone two years, stay their climate's land (grazers 0.6-1.6x the settled
 *            year's, by the day of the year)
 *   waves    a cell's grazers rise and fall each year: 5-100% round their mean (spring's young)
 *   lands    lands differ: a grazer's size follows the cold across the world (r > 0.5), and the counts differ
 *   hunted   taking a cell's grazers drops what may come out to half or less; back to 80% of the unhunted within
 *            200 model days (53 game days)
 *   memory   a hunted cell you walk away from is kept as it was, and fades back to its climate's in 3 x ECO_FADE days
 *   load     a world loaded is every cell its climate's (not saved: the save's sector is full)
 *   cost     RAM under 300 B, a model day well under 1 ms on this computer
 *
 * usage: build/life   (exit status 1 on a failure)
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

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int day0;
/* model day d (from the start): the world's clock set to it (15 model days a 4 game days) */
static void at_day(int d)
{
    int64_t f = ((int64_t)(day0 + d) * 4 * LK_DAY_LEN + 14) / 15;
    M.day = (uint32_t)(f / LK_DAY_LEN); M.tod = (uint32_t)(f % LK_DAY_LEN);
}
static void run_to(int d) { at_day(d); for (int i = 0; i < 200; i++) eco_tick(); }

static int px, pz;
static void stand(int x, int z) { P.x = (float)x + 0.5f; P.z = (float)z + 0.5f; }

/* the cell's grazers each model day from d0 to d1 (the player standing in it), into g[] */
static void track(int d0, int d1, int *g, bool hunt_at_d0)
{
    for (int d = d0; d < d1; d++) {
        run_to(d);
        if (d == d0 && hunt_at_d0) for (int k = 0; k < 60; k++) { eco_killed(px, pz, EK_GRAZER, 0); eco_killed(px, pz, EK_GRAZER, 255); }
        g[d - d0] = eco_count(px, pz, EK_GRAZER);
    }
}

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    px = ffloor(P.x); pz = ffloor(P.z);
    day0 = (int)(M.day * 15 / 4) + 2;
    stand(px, pz);
    run_to(0);

    /* ---------- settled: two years alone ---------- */
    static int g[1200], h[1200];
    track(0, 960, g, false);
    double live = 0, set = 0;
    for (int d = 720; d < 960; d++) live += g[d];
    eco_clear();                                             /* the same days, never lived: its climate's settled year, */
    stand(px + 40 * ECO_C, pz);                              /* read with the player far off (the cell not live) */
    for (int d = 720; d < 960; d++) { at_day(d); set += eco_count(px, pz, EK_GRAZER); }
    stand(px, pz);
    printf("settled: the live cell's grazers %.0f a day, its climate's settled year %.0f (128 the usual)\n", live / 240, set / 240);
    CHECK(set > 0 && live / set > 0.6 && live / set < 1.6, "the live cell stays its climate's land (%.2fx)", live / set);

    /* ---------- waves ---------- */
    double mean = 0; int lo = 1 << 30, hi = 0;
    for (int d = 720; d < 960; d++) { mean += g[d]; if (g[d] < lo) lo = g[d]; if (g[d] > hi) hi = g[d]; }
    mean /= 240;
    double swing = (hi - lo) / 2.0 / mean;
    printf("waves: grazers %d .. %d a year (mean %.0f): %.0f%% round it\n", lo, hi, mean, swing * 100);
    CHECK(swing > 0.05 && swing < 1.0, "a cell's grazers rise and fall each year, 5-100%% round their mean (%.0f%%)", swing * 100);

    /* ---------- lands ---------- */
    double sc = 0, st = 0, scc = 0, stt = 0, sct = 0; int n = 0, differ = 0, first = -1;
    stand(px + 100 * ECO_C, pz + 100 * ECO_C);
    at_day(720);
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) {
        int x = px + (i - 8) * 4 * ECO_C, z = pz + (j - 8) * 4 * ECO_C;
        clim_t k = climate_at(x + 16, z + 16);
        double t = 0; for (int r = 0; r < 32; r++) t += eco_trait(x, z, EK_GRAZER, (uint32_t)r * 2654435761u) & 255;
        t /= 32;
        double c = -k.t;
        sc += c; st += t; scc += c * c; stt += t * t; sct += c * t; n++;
        int v = eco_count(x, z, EK_GRAZER);
        if (first < 0) first = v; else differ += v != first;
    }
    double r = (sct - sc * st / n) / sqrt((scc - sc * sc / n) * (stt - st * st / n));
    printf("lands: a grazer's size against the cold r = %.2f; %d of 255 lands' counts differ from the first\n", r, differ);
    CHECK(r > 0.5, "a grazer's size follows the cold (r %.2f)", r);
    CHECK(differ > 128, "lands differ (%d)", differ);
    stand(px, pz);

    /* ---------- hunted ---------- */
    eco_clear(); run_to(1000);
    track(1000, 1200, g, false);
    eco_clear(); run_to(1000);
    track(1000, 1200, h, true);
    int back = -1;
    for (int d = 1; d < 200; d++) if (h[d] >= 0.8 * g[d]) { back = d; break; }
    printf("hunted: grazers %d, unhunted %d; back to 80%% in %d model days\n", h[0], g[0], back);
    CHECK(h[0] * 2 <= g[0], "hunting halves the grazers or more (%d of %d)", h[0], g[0]);
    CHECK(back > 0 && back <= 200, "a hunted cell is back to 80%% within 200 model days (%d)", back);

    /* ---------- memory ---------- */
    eco_clear(); run_to(1000);
    for (int k = 0; k < 60; k++) { eco_killed(px, pz, EK_GRAZER, 0); eco_killed(px, pz, EK_GRAZER, 255); }
    int hunted = eco_count(px, pz, EK_GRAZER);
    stand(px + 10 * ECO_C, pz);
    eco_tick();
    int left = eco_count(px, pz, EK_GRAZER);
    int fade_d = 3 * ECO_FADE * 15 / 4;                     /* model days */
    run_to(1000 + fade_d);
    int later = eco_count(px, pz, EK_GRAZER);
    eco_clear(); run_to(1000 + fade_d);
    int settled_now = eco_count(px, pz, EK_GRAZER);
    printf("memory: hunted %d, just left %d, %d game days on %d (settled %d)\n", hunted, left, 3 * ECO_FADE, later, settled_now);
    CHECK(left == hunted, "a left cell is kept as it was (%d, %d)", left, hunted);
    CHECK(later >= 0.8 * settled_now && later <= 1.25 * settled_now + 2, "and fades back to its climate's (%d of %d)", later, settled_now);

    /* ---------- save ---------- */
    eco_clear(); stand(px, pz); run_to(1000);
    for (int k = 0; k < 60; k++) { eco_killed(px, pz, EK_GRAZER, 0); eco_killed(px, pz, EK_GRAZER, 255); }
    int before = eco_count(px, pz, EK_GRAZER);
    CHECK(save_world(1), "saved");
    CHECK(load_world(1), "loaded");
    stand(px, pz);
    run_to(1000);
    int after = eco_count(px, pz, EK_GRAZER);
    eco_clear(); run_to(1000);
    int fresh = eco_count(px, pz, EK_GRAZER);
    printf("load: a hunted cell %d before a save, %d after a load, its climate's %d\n", before, after, fresh);
    CHECK(after == fresh && before < fresh, "a world loaded: the cell its climate's (%d, %d)", after, fresh);

    /* ---------- cost ---------- */
    uint32_t t0 = hal_time_us();
    for (int d = 2000; d < 2400; d++) { at_day(d); eco_tick(); }
    double us = (hal_time_us() - t0) / 400.0;
    printf("cost: %zu B of RAM, %.1f us a model day here\n", eco_ram(), us);
    CHECK(eco_ram() < 300, "RAM under 300 B (%zu)", eco_ram());
    CHECK(us < 1000, "a model day well under 1 ms here (%.1f us)", us);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
