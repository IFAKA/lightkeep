/*
 * hal_mine.c - how much iron a minute of tunnelling gives, on the real generated world (prices the iron gate, PLAN/HISTORY).
 *
 * A tunnel is dug straight through the stone at one depth, two high, one block a step. Each dug block costs its break
 * time (items.c break_frames, with the pick held); each step costs WALK frames to walk one block. An ore is mined when it
 * shows: "face" counts the 6 ore cells touching the tunnel (seen without any extra digging), "shell" also the 4 corner
 * cells of the 3x4 cross-section (one stone dug first). Ore in a cave wall is not counted. One ore smelts to one bar with
 * one coal (coal and the furnace are not charged: coal comes in clumps, the furnace is by the table).
 *
 * usage: build/mine [seeds] [walk frames a block]   (default 8, 7: Minecraft's 4.3 blocks a second at 30 fps)
 *   one line a pick and depth: ore a minute, face and shell, and the mean frames a step; exit 1 if the gate price leaves its band.
 *   Depths 22 and up are partly open air (the land is not much higher), so read the price at 10-16.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define R 160
static uint8_t vb[R][R][WH];

int main(int argc, char **argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 8, walk = argc > 2 ? atoi(argv[2]) : 7;
    static const int picks[2] = { I_PICK2, I_PICK3 };
    static const int depths[4] = { 10, 16, 22, 28 };
    double gem_face[2][4] = {{0}}, ore_face[2][4] = {{0}}, ore_shell[2][4] = {{0}}, frames_face[2][4] = {{0}}, frames_shell[2][4] = {{0}}, steps_n[2][4] = {{0}};
    runner_init();
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        int x0 = (int)px - R / 2, z0 = (int)pz - R / 2;
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++) {
                uint8_t c[WH];
                gen_column(x0 + x, z0 + z, c);
                for (int y = 0; y < WH; y++) vb[x][z][y] = (uint8_t)cell_id(c[y]);
            }
        for (int pi = 0; pi < 2; pi++)
            for (int di = 0; di < 4; di++) {
                int Y = depths[di];
                for (int z = 2; z < R - 2; z += 6) {            /* a tunnel every 6 columns, along x */
                    for (int x = 1; x < R - 1; x++) {
                        int fr = 0; bool blocked = false;
                        for (int dy = 0; dy < 2; dy++) {
                            int b = vb[x][z][Y + dy];
                            if (b == WATER || b == BEDROCK) blocked = true;
                            if (b == AIR) continue;
                            bool drops; fr += break_frames(b, picks[pi], &drops);
                        }
                        if (blocked) break;                     /* the tunnel ends at water */
                        fr += walk;
                        int face = 0, shell = 0;
                        for (int dz = -1; dz <= 1; dz += 2)
                            for (int dy = 0; dy < 2; dy++) face += vb[x][z + dz][Y + dy] == IRON_ORE;
                        face += vb[x][z][Y - 1] == IRON_ORE;
                        face += vb[x][z][Y + 2] == IRON_ORE;
                        for (int dz = -1; dz <= 1; dz += 2) { shell += vb[x][z + dz][Y - 1] == IRON_ORE; shell += vb[x][z + dz][Y + 2] == IRON_ORE; }
                        int gf = 0;                             /* sky gems (GEM_ORE, only below y 14) touching the tunnel */
                        for (int dz = -1; dz <= 1; dz += 2) for (int dy = 0; dy < 2; dy++) gf += vb[x][z + dz][Y + dy] == GEM_ORE;
                        gf += vb[x][z][Y - 1] == GEM_ORE; gf += vb[x][z][Y + 2] == GEM_ORE;
                        gem_face[pi][di] += gf; frames_face[pi][di] += gf * break_frames(GEM_ORE, picks[pi], &(bool){0});
                        bool d1; int ore = break_frames(IRON_ORE, picks[pi], &d1), st = break_frames(STONE, picks[pi], &d1);
                        ore_face[pi][di] += face; ore_shell[pi][di] += face + shell;
                        frames_face[pi][di] += fr + face * ore;
                        frames_shell[pi][di] += fr + face * ore + shell * (ore + st);
                        steps_n[pi][di]++;
                    }
                }
            }
    }
    printf("walk %d frames a block, %d seeds\n", walk, seeds);
    for (int pi = 0; pi < 2; pi++)
        for (int di = 0; di < 4; di++) {
            double n = steps_n[pi][di];
            if (n < 1) continue;
            printf("%s depth %2d: face %.2f ore/min, shell %.2f ore/min (%.1f s a step)\n", pi ? "iron pick " : "stone pick", depths[di],
                   ore_face[pi][di] / (frames_face[pi][di] / 1800.0), ore_shell[pi][di] / (frames_shell[pi][di] / 1800.0), frames_face[pi][di] / n / 30.0);
        }
    {   /* PLAN 13: the first gem coat, underground time only (surface wood, stone, table and furnace come before: not counted):
           iron pick (3 bars) + iron coat (5 bars) = 8 bars at a stone pick, depth 16, then 6 gems at an iron pick, depth 10 */
        double iron_min = ore_face[0][1] / (frames_face[0][1] / 1800.0), gem_min = gem_face[1][0] / (frames_face[1][0] / 1800.0);
        printf("gem ore at an iron pick, depth 10: %.2f a minute; first gem coat: %.1f min for 8 bars + %.1f min for 6 gems = %.0f min underground\n",
               gem_min, 8.0 / iron_min, gem_min > 0 ? 6.0 / gem_min : 0.0, 8.0 / iron_min + (gem_min > 0 ? 6.0 / gem_min : 0.0));
    }
    double pm = ore_face[0][1] / (frames_face[0][1] / 1800.0);   /* the band: a 6-bar gate is 1.5 to 4 minutes at a stone pick, depth 16 */
    int ok = pm >= 1.5 && pm <= 4.0;
    printf("%s: a 6-bar gate is %.1f minutes underground at a stone pick, depth 16 (band 1.5-4.0)\n", ok ? "PASS" : "FAIL", 6.0 / pm);
    return ok ? 0 : 1;
}
