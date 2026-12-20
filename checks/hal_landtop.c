/*
 * hal_landtop.c - how tall the land is: over NSEEDS worlds, the ground (height_at) of a 1200 x 1200 area at a stride of 4 blocks:
 * the highest ground per land (min / median / max over the lands) and the share of columns at or over rows 48, 64, 80, 96 (the
 * sizes the sparse upper half of PLAN 19.9 splits at).
 *
 * usage: build/landtop [NSEEDS]   (a measurement: it prints, it never fails)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int main(int argc, char **argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 50;
    static const int cut[4] = {48, 64, 80, 96};
    long over[4] = {0, 0, 0, 0}, n = 0;
    int tops[512];
    runner_init();
    for (int s = 1; s <= seeds && s <= 512; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        int top = 0;
        for (int z = -600; z < 600; z += 4)
            for (int x = -600; x < 600; x += 4) {
                int h = height_at(x, z);
                if (h > top) top = h;
                for (int k = 0; k < 4; k++) over[k] += h >= cut[k];
                n++;
            }
        tops[s - 1] = top;
    }
    qsort(tops, (size_t)seeds, sizeof tops[0], cmp);
    printf("landtop: %d lands, highest ground min %d median %d max %d; share of columns at or over row", seeds, tops[0], tops[seeds / 2], tops[seeds - 1]);
    for (int k = 0; k < 4; k++) printf(" %d: %.3f%%", cut[k], 100.0 * (double)over[k] / (double)n);
    printf("\n");
    return 0;
}
