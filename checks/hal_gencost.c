/*
 * hal_gencost.c - what making columns costs, on the Mac in ns a column (the Pico's count is pico-play / prof.sh --update):
 * rows of the live window at several seeds and places (gen_column, the same work world_stream and climate_tick's redo do).
 *
 * usage: build/gencost [seeds]   prints ns a column and a crc of every block made (a speed-up must leave the crc as it was)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec; }

int main(int argc, char **argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 4;
    runner_init();
    double ns = 0; long n = 0; unsigned long crc = 0;
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        crc = crc * 31 + (unsigned long)(px * 8) + (unsigned long)(pz * 8);   /* (where the world starts) */
        for (int z = -600; z < 600; z += 7)                                   /* (the ground's own functions, sparse over 1200 x 1200) */
            for (int x = -600; x < 600; x += 7)
                crc = crc * 31 + (unsigned long)(height_at(x, z) + 4 * coast_at(x, z) + 977 * river_cut(x, z) + 7919 * river_bed(x, z));
        for (int p = 0; p < 4; p++) {
            int x0 = (int)px + p * 700, z0 = p * 500;
            double t0 = now();
            for (int z = 0; z < 48; z++)
                for (int x = 0; x < 48; x++) {
                    uint8_t c[WH];
                    gen_column(x0 + x, z0 + z, c);
                    for (int y = 0; y < WH; y++) crc = crc * 31 + c[y];
                    n++;
                }
            ns += now() - t0;
        }
    }
    printf("gencost: %.0f ns a column, crc %lx (%ld columns; the crc must not change with a speed-up)\n", ns / (double)n, crc, n);
    return 0;
}
