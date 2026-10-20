/*
 * hal_caves.c - the caves as a player meets them: generated columns round each seed's start,
 * measured for what makes a cave good to explore, not for how it is made.
 *
 *   air         the share of the ground under the land (not the sea) that is cave
 *   width       for each cave floor (air on solid, air over it), the narrower of its two
 *               clear runs across (x and z, two high): the median and the share 4 or more
 *   rooms       the share of cave air with a clear 3x3x3 round it (a place to stand and look)
 *   systems     6-connected cave spaces: how many of 200+ blocks per 100x100 columns, the
 *               biggest, the share of cave air in spaces of 2000+
 *   open        the share of cave air in a space that reaches the open sky (walk in from the land)
 *   ores        per 1000 stone under the land: coal, iron, gem; in the 80x80 round the start (where a
 *               first night is spent): how many of each, how many show on a cave wall, the nearest iron/gem
 *   holes       the share of land columns whose top was cut away (a way in, or a pit to fall in)
 *
 * usage: build/caves [seeds] [out.ppm]   (default 8; with a path, seed 1's slices as a picture; prints each seed and the means; checks the means against the bands)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define R 160                                       /* columns a side, round the start */
static uint8_t vb[R][R][WH];                        /* block ids */
static uint8_t cave[R][R][WH];                      /* 1: cave air */
static int hgt[R][R], sky[R][R];                    /* the land's height; the lowest air open to the sky */
static int stk[R * R * WH][3];

static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool air(int x, int y, int z) { return x >= 0 && z >= 0 && x < R && z < R && y >= 0 && y < WH && vb[x][z][y] == AIR; }
static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int main(int argc, char **argv)
{
    int seeds = argc > 1 ? atoi(argv[1]) : 8;
    runner_init();
    double s_air = 0, s_wmed = 0, s_w4 = 0, s_room = 0, s_sys = 0, s_big = 0, s_in2k = 0, s_open = 0, s_holes = 0;
    double ore_rate[3] = {0}, ore_near[3] = {0}, ore_wall[3] = {0}, ore_dist[3] = {0};
    static int widths[R * R * 8];
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        int x0 = (int)px - R / 2, z0 = (int)pz - R / 2;
        long under = 0, cair = 0, rooms = 0, land = 0, holes = 0;
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++) {
                uint8_t c[WH];
                gen_column(x0 + x, z0 + z, c);
                for (int y = 0; y < WH; y++) vb[x][z][y] = (uint8_t)cell_id(c[y]);
                hgt[x][z] = height_at(x0 + x, z0 + z);
                int y = WH - 1;
                while (y > 0 && (vb[x][z][y] == AIR || vb[x][z][y] == LEAVES || vb[x][z][y] == LOG)) y--;
                sky[x][z] = y + 1;
            }
        memset(cave, 0, sizeof cave);
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++) {
                if (hgt[x][z] <= SEA + 1) continue;
                land++; holes += vb[x][z][hgt[x][z]] == AIR;
                for (int y = 1; y <= hgt[x][z]; y++) {
                    under++;
                    if (vb[x][z][y] == AIR) { cave[x][z][y] = 1; cair++; }
                }
            }
        int nw = 0;
        for (int x = 1; x < R - 1; x++)
            for (int z = 1; z < R - 1; z++)
                for (int y = 1; y < WH - 3; y++) {
                    if (!cave[x][z][y]) continue;
                    bool rm = true;
                    for (int a = -1; a <= 1 && rm; a++) for (int b = -1; b <= 1 && rm; b++) for (int k = 0; k < 3 && rm; k++) rm = air(x + a, y + k, z + b);
                    rooms += rm;
                    if (vb[x][z][y - 1] == AIR || vb[x][z][y - 1] == WATER || !air(x, y + 1, z) || nw >= R * R * 8) continue;
                    int wx = 1, wz = 1;
                    for (int d = 1; d < 12 && air(x + d, y, z) && air(x + d, y + 1, z); d++) wx++;
                    for (int d = 1; d < 12 && air(x - d, y, z) && air(x - d, y + 1, z); d++) wx++;
                    for (int d = 1; d < 12 && air(x, y, z + d) && air(x, y + 1, z + d); d++) wz++;
                    for (int d = 1; d < 12 && air(x, y, z - d) && air(x, y + 1, z - d); d++) wz++;
                    widths[nw++] = wx < wz ? wx : wz;
                }
        qsort(widths, (size_t)nw, sizeof widths[0], cmpi);
        int w4 = 0;
        for (int i = 0; i < nw; i++) w4 += widths[i] >= 4;
        /* the spaces: flood fill the cave air */
        long sys = 0, big = 0, in2k = 0, open = 0;
        for (int x = 0; x < R; x++)
            for (int z = 0; z < R; z++)
                for (int y = 1; y < WH; y++) {
                    if (cave[x][z][y] != 1) continue;
                    int n = 0, sp = 0;
                    bool op = false;
                    cave[x][z][y] = 2; stk[sp][0] = x; stk[sp][1] = y; stk[sp][2] = z; sp++;
                    while (sp) {
                        sp--;
                        int cx = stk[sp][0], cy = stk[sp][1], cz = stk[sp][2];
                        n++;
                        if (cy >= sky[cx][cz] - 1) op = true;
                        static const int d[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
                        for (int k = 0; k < 6; k++) {
                            int nx = cx + d[k][0], ny = cy + d[k][1], nz = cz + d[k][2];
                            if (nx < 0 || nz < 0 || nx >= R || nz >= R || ny < 1 || ny >= WH || cave[nx][nz][ny] != 1) continue;
                            cave[nx][nz][ny] = 2; stk[sp][0] = nx; stk[sp][1] = ny; stk[sp][2] = nz; sp++;
                        }
                    }
                    if (n >= 200) sys++;
                    if (n > big) big = n;
                    if (n >= 2000) in2k += n;
                    if (op) open += n;
                }
        if (s == 1 && argc > 2) {                          /* with a path: seed 1's slices as a picture, across at y 16 and down at the middle */
            FILE *f = fopen(argv[2], "wb");
            fprintf(f, "P6 %d %d 255\n", R, R + WH + 4);
            for (int z = 0; z < R; z++)
                for (int x = 0; x < R; x++) {
                    int b = vb[x][z][16];
                    unsigned char px3[3] = {b == AIR ? 20 : b == WATER ? 40 : 150, b == AIR ? 20 : b == WATER ? 60 : 140, b == AIR ? 30 : b == WATER ? 200 : 130};
                    fwrite(px3, 1, 3, f);
                }
            for (int r = 0; r < WH + 4; r++)
                for (int x = 0; x < R; x++) {
                    int y = WH - 1 - r, b = r < WH ? vb[x][R / 2][y] : STONE;
                    bool sk = r < WH && y >= sky[x][R / 2];
                    unsigned char px3[3] = {r >= WH ? 255 : sk ? 140 : b == AIR ? 20 : b == WATER ? 40 : 150, r >= WH ? 255 : sk ? 190 : b == AIR ? 20 : b == WATER ? 60 : 140,
                                            r >= WH ? 255 : sk ? 240 : b == AIR ? 30 : b == WATER ? 200 : 130};
                    fwrite(px3, 1, 3, f);
                }
            fclose(f);
        }
        long stone = 0, on[3] = {0}, near[3] = {0}, wall[3] = {0};
        int nearest[3] = {9999, 9999, 9999};
        for (int x = 1; x < R - 1; x++)
            for (int z = 1; z < R - 1; z++) {
                if (hgt[x][z] <= SEA + 1) continue;
                for (int y = 1; y < hgt[x][z]; y++) {
                    int b = vb[x][z][y], k = b == COAL_ORE ? 0 : b == IRON_ORE ? 1 : b == GEM_ORE ? 2 : -1;
                    if (b == STONE || k >= 0) stone++;
                    if (k < 0) continue;
                    on[k]++;
                    bool show = air(x + 1, y, z) || air(x - 1, y, z) || air(x, y, z + 1) || air(x, y, z - 1) || air(x, y + 1, z) || air(x, y - 1, z);
                    int dx = x - R / 2, dz = z - R / 2, d = abs(dx) + abs(dz) + abs(y - hgt[R / 2][R / 2]);
                    if (abs(dx) <= 40 && abs(dz) <= 40) { near[k]++; wall[k] += show; if (d < nearest[k]) nearest[k] = d; }
                }
            }
        CHECK(near[1] >= 100 && near[0] >= 200, "seed %d: %ld iron, %ld coal round the start (17 iron and 25 coal build and fuel everything: 100 and 200 or more)", s, near[1], near[0]);
        CHECK(near[2] >= 15, "seed %d: %ld gems round the start (the beacon needs 3: 15 or more)", s, near[2]);
        CHECK(nearest[1] <= 20 && nearest[2] <= 40, "seed %d: nearest iron %d, gem %d steps (20 and 40 at most)", s, nearest[1], nearest[2]);
        for (int k = 0; k < 3; k++) { ore_rate[k] += on[k] * 1000.0 / (stone ? stone : 1); ore_near[k] += (double)near[k]; ore_wall[k] += (double)wall[k]; ore_dist[k] += nearest[k]; }
        printf("seed %2d: ores/1000 stone %.1f %.1f %.1f  round start (coal iron gem) %ld %ld %ld, on a cave wall %ld %ld %ld, nearest iron %d gem %d\n",
               s, on[0] * 1000.0 / stone, on[1] * 1000.0 / stone, on[2] * 1000.0 / stone, near[0], near[1], near[2], wall[0], wall[1], wall[2], nearest[1], nearest[2]);
        double area = (double)R * R / 10000.0;
        double fa = cair / (double)(under ? under : 1), wmed = nw ? widths[nw / 2] : 0, f4 = nw ? w4 / (double)nw : 0;
        double fr = rooms / (double)(cair ? cair : 1), fi = in2k / (double)(cair ? cair : 1), fo = open / (double)(cair ? cair : 1);
        printf("seed %2d: air %.1f%%  width median %.0f, 4+ %.0f%%  rooms %.1f%%  systems %.1f per 100x100, biggest %ld, in 2000+ %.0f%%  open %.0f%%  holes %.1f%%\n",
               s, fa * 100, wmed, f4 * 100, fr * 100, sys / area, big, fi * 100, fo * 100, holes * 100.0 / (land ? land : 1));
        s_holes += holes * 100.0 / (land ? land : 1);
        s_air += fa; s_wmed += wmed; s_w4 += f4; s_room += fr; s_sys += sys / area; s_big += (double)big; s_in2k += fi; s_open += fo;
    }
    double n = seeds;
    printf("mean:    air %.1f%%  width median %.1f, 4+ %.0f%%  rooms %.1f%%  systems %.1f per 100x100, biggest %.0f, in 2000+ %.0f%%  open %.0f%%  holes %.1f%%\n",
           s_air / n * 100, s_wmed / n, s_w4 / n * 100, s_room / n * 100, s_sys / n, s_big / n, s_in2k / n * 100, s_open / n * 100, s_holes / n);
    printf("ores:    per 1000 stone %.1f %.1f %.1f  round start %.0f %.0f %.0f, on a cave wall %.0f %.0f %.0f, nearest iron %.0f gem %.0f\n",
           ore_rate[0] / n, ore_rate[1] / n, ore_rate[2] / n, ore_near[0] / n, ore_near[1] / n, ore_near[2] / n, ore_wall[0] / n, ore_wall[1] / n, ore_wall[2] / n, ore_dist[1] / n, ore_dist[2] / n);
    /* the bands (the old caves, for scale: air 3.5%, width 1, 4+ 7%, rooms 0.4%, in 2000+ 0%, open 31%, holes 3.0%) */
    CHECK(ore_wall[2] / n >= 5, "%.0f gems on a cave wall round the start (seen, not only dug for: 5 or more)", ore_wall[2] / n);
    CHECK(ore_rate[0] / n + ore_rate[1] / n + ore_rate[2] / n <= 40, "%.1f ores per 1000 stone (40 at most: stone, not a sieve)", (ore_rate[0] + ore_rate[1] + ore_rate[2]) / n);
    CHECK(s_air / n >= 0.06 && s_air / n <= 0.13, "air %.1f%%: caves to explore, stone left to mine (6-13%%)", s_air / n * 100);
    CHECK(s_wmed / n >= 3.0, "passages %.1f wide (median): walked, not dug (3 or more)", s_wmed / n);
    CHECK(s_w4 / n >= 0.40, "%.0f%% of the floors 4 or more across (40%% or more)", s_w4 / n * 100);
    CHECK(s_room / n >= 0.12, "%.1f%% of the air room to stand and look (12%% or more)", s_room / n * 100);
    CHECK(s_in2k / n >= 0.50, "%.0f%% of the air in systems of 2000+ blocks: one leads to another (50%% or more)", s_in2k / n * 100);
    CHECK(s_open / n >= 0.50, "%.0f%% of the air reached from the open sky (50%% or more)", s_open / n * 100);
    CHECK(s_holes / n <= 8.0, "%.1f%% of the land holed (8%% at most: ways in, not a sieve)", s_holes / n);
    printf("caves: %d checks, %d failed  (%s)\n", checks, failed, failed ? "FAIL" : "PASS");
    return failed ? 1 : 0;
}
