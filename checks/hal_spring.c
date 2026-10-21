/*
 * hal_spring.c - build/spring DIR: one picture of a spring after it has run for 20 s (DIR/spring.ppm), standing 5 blocks
 * from it, looking at it. For looking, not a check (build/water checks the flow).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H];

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/tmp/spring";
    mkdir(dir, 0755);
    runner_init();
    for (int i = 0; i < 3; i++) { input_t in = {0}; runner_step(in); }
    start_world(1, MODE_CREATIVE);
    M.tod = LK_DAY_LEN / 4;
    int wet = 1, best = -999;
    for (int d = 1; d <= ENSO_D; d++) { M.day = (uint16_t)d; if (climate_wetyear() > best) { best = climate_wetyear(); wet = d; } }
    M.day = (uint16_t)wet;
    int sx = world_spawn_x(), sz = 0;
    for (int z = sz - 256; z < sz + 256; z++) for (int x = sx - 256; x < sx + 256; x++) {
        int h = height_at(x, z);
        if (h <= SEA + 3 || !spring_at(x, z, h, climate_wetyear()) || snow_at(x, z)) continue;
        world_load((float)x, (float)z);
        for (int y = h + 1; y > SEA + 3; y--) {
            if (get(x, y, z) != WATER || !(get(x + 1, y, z) == AIR || get(x - 1, y, z) == AIR || get(x, y, z + 1) == AIR || get(x, y, z - 1) == AIR)) continue;
            static const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            int k = 0;
            while (get(x + d[k][0], y, z + d[k][1]) != AIR) k++;   /* the open side, where it runs: stand out that way */
            int leaves = 0;
            for (int yy = y; yy < y + 8; yy++) for (int dz = -6; dz <= 6; dz++) for (int dx = -6; dx <= 6; dx++) leaves += get(x + dx, yy, z + dz) == LEAVES;
            if (leaves) continue;                                  /* a bare hill: no tree in the way */
            P.x = (float)x + 0.5f + d[k][0] * 6; P.y = (float)y + 3; P.z = (float)z + 0.5f + d[k][1] * 6; P.vx = P.vz = P.vy = 0; P.flying = true;
            world_load(P.x, P.z);
            P.yaw = atan2f((float)z + 0.5f - P.z, (float)x + 0.5f - P.x); P.pitch = -0.3f;
            for (int f = 0; f < 1200; f++) { input_t in = {0}; runner_step(in); }
            printf("spring at %d %d %d\n", x, y, z);
            char path[256];
            snprintf(path, sizeof path, "%s/spring.ppm", dir);
            FILE *o = fopen(path, "wb");
            fprintf(o, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
            for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
                uint16_t c = lcd[i];
                unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
                fwrite(rgb, 1, 3, o);
            }
            fclose(o);
            return 0;
        }
    }
    puts("no spring found");
    return 1;
}
