/*
 * hal_gov.c - the frame governor on the Mac (build/gov SCENE): the prof.sh scenes (still, walk, turn, tree; the night build is
 * build/gov-night) with LK_GOV=1 at the board's clock, 260 frames each from a fresh world, and what the governor does with them.
 * The cost is the governor's own model (render.c: 4.7 M plus the weighted rays, per level), the same on every host, so no board
 * or QEMU is needed; ./prof.sh measures the real instructions. It must hold:
 *   - budget: of the whole frames after the first SKIP, at most 5% cost more than the budget, none more than 10% over;
 *   - no flicker: a level change that turns the direction of the one before it, within 8 whole frames, is rare (the settling at the start, then
 *     at most 1 in 4 of the changes), and the level changes at most once every 3 whole frames.
 * usage: build/gov SCENE   (exit 1 on a failure)
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "gfx.h"
#include "svc_mem.h"

extern void render_gov_info(int *lvl, uint32_t *est, uint32_t *bud);
extern uint8_t gov_far, far_fog;
extern uint32_t render_gov_farw(void);

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define FRAMES 260

/* (the Mac has no clock for the update: a model, 30 k and 30 k a column the window's streaming made, 300 k a row that came) */
extern uint32_t world_work;
static uint32_t heavy;   /* (scene "heavy": an update of 2.5 M, more than the frame holds: the budget must be 0, not wrap round to a huge one) */
uint32_t svc_update_insns(void) { static uint32_t last; uint32_t d = world_work - last; last = world_work; return heavy ? heavy : 30000u + d * 1000u; }

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--ram-check")) return runner_ram_check();
    const char *sc = argc > 1 ? argv[1] : "walk";
    int skip = 60;
    if (!strcmp(sc, "still")) skip = 170;
    else if (!strcmp(sc, "heavy")) heavy = 2500000u;
    else if (strcmp(sc, "walk") && strcmp(sc, "turn") && strcmp(sc, "tree")) { fprintf(stderr, "scene: still walk turn tree heavy\n"); return 2; }
    runner_init();
    int whole = 0, floor_n = 0, over = 0, over10 = 0, changes = 0, reversals = 0, quick = 0, hist[16] = {0};
    int prev_lvl = 0, last_dir = 0, last_change = -1000, far_on = 0, far_flips = 0, prev_far = 1;
    uint32_t worst = 0, bud = 0, sum = 0; uint64_t farw = 0;
    for (int f = 0; f < FRAMES; f++) {
        input_t in; memset(&in, 0, sizeof in);
        if (!strcmp(sc, "walk") || !strcmp(sc, "heavy") || (!strcmp(sc, "still") && f < 160)) in.ly = 127;
        if (!strcmp(sc, "turn")) in.rx = 100;
        if (!strcmp(sc, "tree") && f < 15) in.rx = -127;
        runner_step(in);
        int lvl; uint32_t est;
        render_gov_info(&lvl, &est, &bud);
        static uint32_t last_est;
        if (est == last_est && lvl == prev_lvl) { /* (not a new whole frame, or nothing changed) */ }
        if (f >= skip && est) {
            whole++; sum += est;
            if (est > worst) worst = est;
            if (est > bud && lvl < 13) over++;                 /* (at the coarsest level there is nothing left to give up: counted apart) */
            if (est > bud + bud / 10 && lvl < 13) over10++;
            if (est > bud && lvl == 13) floor_n++;
        }
        hist[lvl & 15]++;
        if (f >= skip) { far_on += gov_far; farw += render_gov_farw(); far_flips += gov_far != prev_far; } prev_far = gov_far;
        if (lvl != prev_lvl) {
            int dir = lvl > prev_lvl ? 1 : -1;
            changes++;
            if (f - last_change < 3) quick++;
            if (last_dir && dir != last_dir && f - last_change < 8) reversals++;
            last_dir = dir; last_change = f; prev_lvl = lvl;
        }
        last_est = est;
    }
    /* (heavy: the budget was once unsigned arithmetic that wrapped past 0, so the governor saw 4 G to spend and drew at level 0: 15-27 M a frame) */
    int wrapped = heavy && (bud > 1000000u || hist[13] < whole / 2);
    int ok = !wrapped && (heavy || far_on * 10 >= (FRAMES - skip) * 9) && far_flips <= 2 && over * 20 <= whole && over10 == 0 && quick == 0 && reversals <= 1 + changes / 4;
    printf("gov %s: %d frames measured, model cost mean %.2f M, worst %.2f M, budget %.2f M; over budget %d, over by 10%% %d, at the coarsest level and still over %d; "
           "%d level changes, %d reversals, %d too quick; far view on %d of %d frames (%d switches), its cost %.2f M, fog end %d; frames per level:",
           sc, whole, whole ? sum / 1e6 / whole : 0.0, worst / 1e6, bud / 1e6, over, over10, floor_n, changes, reversals, quick, far_on, FRAMES - skip, far_flips, farw / 1e6 / (FRAMES - skip), far_fog);
    for (int l = 0; l < 14; l++) if (hist[l]) printf(" %d:%d", l, hist[l]);
    printf("  %s\n", ok ? "(PASS)" : "<-- FAIL");
    return ok ? 0 : 1;
}
