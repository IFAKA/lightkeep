/*
 * hal_visset.c - measurement, no game behaviour: how many blocks do a photo's camera rays touch? (the "visible shell" a photo could
 * store instead of its 48x48 world window). Photos are taken at several spots and hours as in hal_photoview.c, opened, and each is
 * rendered once with render.c's LK_VISREC hook on (every cell a camera ray tests, and the one it ends on). Per photo: rays, sky
 * share, distinct blocks hit first, distinct blocks hit by any ray (incl. the floor under water, the far side of a leaf gap),
 * distinct (block, face) pairs, bytes flat (4 B a block) and bit-packed (gamma-coded gaps), against the window's own block count.
 *
 * usage: build/visset
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdlib.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches;
#undef CHECK
#define CHECK(ok, ...) do { checks++; if (!(ok)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static void step(uint16_t held)
{
    input_t in = {held, 0, 0, 0, 0, 0, 0, 0, 0};
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }

static uint32_t crc(const uint16_t *p)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static uint16_t shotbuf[SCREEN_W * SCREEN_H];
static uint32_t render_crc(void) { game_render_full(shotbuf); return crc(shotbuf); }

static void put_player(float x, float z, int where)       /* where: 0 land, 1 a cave, 2 torches round the camera */
{
    P.x = x; P.z = z;
    world_load(x, z);
    int y = colh_at(ffloor(x), ffloor(z));
    P.y = (float)y;
    if (where == 1) {                                      /* the lowest air cell with stone over it that has room: a cave if there is one */
        for (int yy = 3; yy < y - 6; yy++)
            if (get(ffloor(x), yy, ffloor(z)) == AIR && get(ffloor(x), yy - 1, ffloor(z)) != AIR) { P.y = (float)yy; break; }
    }
    if (where == 2) {
        for (int k = 0; k < 6; k++) set_block(ffloor(x) + (k % 3) * 2 - 2, y, ffloor(z) + (k / 3) * 3 - 1, TORCH);
        set_block(ffloor(x) + 3, y, ffloor(z) + 1, STONE);
    }
}


#define CELLS (WIN * WIN * WH)
extern void (*vis_hook)(int kind, int x, int y, int z, int side, int b);
extern int vis_ctx;
static uint8_t s_first[CELLS], s_final[CELLS], s_touch[CELLS];       /* 1: in the set */
static uint8_t f_final[CELLS], f_touch[CELLS];                       /* bit mask of faces (bit 6: a cross picture) */
static uint8_t seen_b[CELLS];                                        /* the block id last seen there */
static long rays, misses, outside;

static void hook(int kind, int x, int y, int z, int side, int b)
{
    if (kind == 2) { if (vis_ctx == 1) { rays++; misses++; } return; }
    if (!in_window(x, z) || y < 0 || y >= WH) { outside++; return; }
    int i = ((z - oz) * WIN + (x - ox)) * WH + y;
    seen_b[i] = (uint8_t)b;
    if (kind == 0) { s_touch[i] = 1; f_touch[i] |= (uint8_t)(1 << side); }
    else {
        s_final[i] = 1; f_final[i] |= (uint8_t)(1 << side);
        if (vis_ctx == 1) { s_first[i] = 1; rays++; }
    }
}

static int gbits(unsigned n) { int l = 0; n++; while (n >> (l + 1)) l++; return 2 * l + 1; }   /* Elias gamma of n >= 0 */

static int nbr_light(int x, int y, int z)
{
    int m = 0, d[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for (int k = 0; k < 6; k++) { int l = light_at(x + d[k][0], y + d[k][1], z + d[k][2]); if (l > m) m = l; }
    return m;
}

/* the set, bit-packed: per column (in z, x order) the gap to it in columns and its block count, per block the gap in y, 5 bits of type, 3 bits of light */
static long packed_bits(const uint8_t *set)
{
    long bits = 0;
    int last_col = -1;
    for (int c = 0; c < WIN * WIN; c++) {
        int n = 0, last_y = -1;
        for (int y = 0; y < WH; y++) if (set[c * WH + y]) n++;
        if (!n) continue;
        bits += gbits((unsigned)(c - last_col - 1)) + gbits((unsigned)(n - 1));
        last_col = c;
        for (int y = 0; y < WH; y++) if (set[c * WH + y]) { bits += gbits((unsigned)(y - last_y - 1)) + 5 + 3; last_y = y; }
    }
    return bits;
}
static long count(const uint8_t *s) { long n = 0; for (int i = 0; i < CELLS; i++) n += s[i]; return n; }
static long count_faces(const uint8_t *f) { long n = 0; for (int i = 0; i < CELLS; i++) n += __builtin_popcount(f[i]); return n; }

static void measure(int k, const char *label)
{
    memset(s_first, 0, sizeof s_first); memset(s_final, 0, sizeof s_final); memset(s_touch, 0, sizeof s_touch);
    memset(f_final, 0, sizeof f_final); memset(f_touch, 0, sizeof f_touch);
    rays = misses = outside = 0;
    vis_hook = hook;
    render_crc();
    vis_hook = NULL;
    long solid = 0, expo = 0;
    for (int z = oz; z < oz + WIN; z++) for (int x = ox; x < ox + WIN; x++) for (int y = 0; y < WH; y++) {
        if (get(x, y, z) == AIR) continue;
        solid++;
        if (get(x + 1, y, z) == AIR || get(x - 1, y, z) == AIR || get(x, y + 1, z) == AIR || get(x, y - 1, z) == AIR || get(x, y, z + 1) == AIR || get(x, y, z - 1) == AIR) expo++;
    }
    long nf = count(s_first), nfin = count(s_final), nt = count(s_touch);
    long ff = count_faces(f_final), ft = count_faces(f_touch);
    int leaves = 0, water = 0;
    for (int i = 0; i < CELLS; i++) if (s_touch[i]) { if (seen_b[i] == LEAVES) leaves++; if (seen_b[i] == WATER) water++; }
    printf("%-3d %-22s rays %5ld sky %4.1f%% | first %6ld  final(+under water) %6ld  touched %6ld (leaves %d water %d) | faces final %6ld touched %6ld | flat %6ld B  packed %6ld B (touched: flat %6ld packed %6ld) | window solid %ld, exposed %ld (outside win %ld)\n",
           k, label, rays, rays ? 100.0 * (double)misses / (double)rays : 0.0, nf, nfin, nt, leaves, water, ff, ft,
           nfin * 4, (packed_bits(s_final) + 7) / 8, nt * 4, (packed_bits(s_touch) + 7) / 8, solid, expo, outside);
    (void)nbr_light;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    runner_init();
    idle(5);
    start_world(2, MODE_SURVIVAL);
    idle(3);
    float sx = P.x, sz = P.z, wx = sx, wz = sz;
    for (int d = 0; d < 600; d += 3) { if (height_at((int)sx + d, (int)sz) <= SEA + 1) { wx = sx + (float)d; wz = sz; break; } }
    struct { float x, z; int where; uint32_t tod; bool mob; const char *name; } spot[] = {
        {sx, sz, 0, 1500, false, "land, dawn"}, {sx + 9, sz - 5, 0, 9000, true, "land, day, mobs"}, {wx, wz, 0, 15000, false, "shore, afternoon"},
        {wx - 6, wz + 4, 0, 4000, false, "shore inland, morning"}, {sx - 14, sz + 7, 1, 7000, false, "cave"}, {sx + 20, sz + 11, 2, 21000, false, "torches, night"},
        {sx + 3, sz + 30, 2, 12000, true, "torches, dusk, mobs"}, {sx - 30, sz - 12, 0, 20500, false, "land, night"},
        {sx + 40, sz + 5, 0, 6000, false, "land B, noon"}, {sx - 45, sz + 25, 0, 6000, false, "land C, noon"}, {sx + 15, sz - 40, 0, 6000, false, "land D, noon"},
        {wx + 5, wz - 8, 0, 6000, false, "shore B, noon"}, {sx - 70, sz + 60, 0, 6000, false, "land E, noon"}, {sx + 60, sz + 60, 0, 6000, false, "land F, noon"},
    };
    int n = (int)(sizeof spot / sizeof *spot);
    for (int i = 0; i < n; i++) {
        put_player(spot[i].x, spot[i].z, spot[i].where);
        if (spot[i].mob) { mobs[0].type = MOB_BOAR; mobs[0].x = P.x + 2; mobs[0].y = P.y; mobs[0].z = P.z + 1; }
        M.tod = spot[i].tod;
        update_sky();
        camera_open();
        idle(4);
        tap(BTN_R);
        idle(4);
        tap(BTN_START);
        mobs_clear();
        idle(2);
        if (scr == SC_CAMERA) tap(BTN_B);
        idle(2);
    }
    printf("visset: %d photos taken (%d in the album); stored today: medium picture 9604 B, small 3844 B; window %dx%dx%d = %d cells\n", n, photos_count(), WIN, WIN, WH, CELLS);
    put_player(sx, sz, 0);
    M.tod = 6000;
    idle(3);
    photos_open_newest();
    int fr = 0;
    while (photos_loading() && fr < 400) { step(0); fr++; }
    for (int k = n - 1; k >= 0; k--) {
        photos_settle();
        measure(k, spot[k].name);
        if (k == 0) break;
        input_t in = {BTN_LEFT, BTN_LEFT, 0, 0, 0, 0, 0, 0, 0};
        runner_step(in);
        idle(1);
        fr = 0;
        while (photos_loading() && fr < 400) { step(0); fr++; }
    }
    return 0;
}
