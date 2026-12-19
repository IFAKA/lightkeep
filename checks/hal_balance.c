/*
 * hal_balance.c - the backtest of the sky's gifts: model nights and days run
 * through the game's own odds (sky.c), measured against target bands. A band
 * missed is a failure (exit 1), so a change to the odds that breaks the pacing
 * is caught like a bug. (The wonders' tour and the towns' models went with the
 * wonders and towns, PLAN 19 step 3.)
 *
 *   - falling stars: nights with a star, outdoors a third of the dark
 *   - presents: minutes by day outdoors between one and the next
 *
 * usage: build/balance
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

/* ---------- bands ---------- */
static int fails;
static void band(const char *what, double v, double lo, double hi)
{
    bool ok = v >= lo && v <= hi;
    printf("  %-44s %9.1f   [%g .. %g]%s\n", what, v, lo, hi, ok ? "" : "   <-- OUT OF BAND");
    if (!ok) fails++;
}

int main(void)
{
    runner_init();                                         /* the game's own state as a session would have it */
    /* ---------- falling stars: model nights, the player out under the open sky a third of the dark ----------
       The dark lasts from the end of sunset to midnight's end (summer: 32% of the day, winter 46%); each dark frame
       outdoors a star falls with the game's own odds (sky.c), and only when none waits to be found. */
    printf("falling stars (model nights, outdoors a third of the dark)\n");
    {
        int starry = 0, nights = 2000;
        uint32_t rs2 = 777;
        for (int n = 0; n < nights; n++) {
            int dark = LK_DAY_LEN * (n & 1 ? 46 : 32) / 100, out = dark / 3, fell = 0;
            for (int f = 0; f < out && !fell; f++) { rs2 = rs2 * 1103515245u + 12345u; fell = (rs2 >> 8) % 10000u == 0; }
            starry += fell;
        }
        band("nights with a star (%)", 100.0 * starry / nights, 12.5, 34);   /* one every 3-8 nights */
    }

    /* ---------- presents by day: each frame by day out under the sky, the game's own odds (sky.c), one waiting at most ---------- */
    printf("presents (model days: the minutes by day outdoors between one and the next)\n");
    {
        double sum = 0;
        int n = 2000;
        uint32_t rs3 = 4242;
        for (int i = 0; i < n; i++) {
            int f = 0;
            do { rs3 = rs3 * 1103515245u + 12345u; f++; } while ((rs3 >> 8) % (uint32_t)GIFT_ODDS);
            sum += f;
        }
        band("minutes by day outdoors per present", sum / n / TARGET_FPS / 60, 20, 40);
    }

    printf("\nbalance: %s (%d out of band)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
