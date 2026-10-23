/*
 * hal_shell.c - measurement and proof, no game behaviour: a photo as its "visible shell". hal_visset.c only counted the blocks the
 * camera rays end on; the drawing also reads their neighbours (light, sky, ambient occlusion, the sun's march, water, leaves, doors).
 * Here every read the drawing makes of the world (world.h SH_RD hooks, LK_SHELLREC) is recorded for a photo: the cells with something
 * in them (a block, or a torch's light in air), the columns (height, sky-light heights, look, wetness, flowing-water bit) and the
 * edits it asked for. The shell is those and nothing else. Then the world's arrays are wiped, ONLY the shell is put back, the photo is
 * drawn again and compared pixel for pixel with the full world's picture; every read of the second drawing must be a read of the
 * first (an unlisted cell would have read as air).
 *
 * usage: build/shell      (built with LK_NOSUNMAP: the sun map is only a speed-up, and it would hide the march's reads)
 */
/*
 * (scaffold from hal_visset.c) - measurement, no game behaviour: how many blocks do a photo's camera rays touch? (the "visible shell" a photo could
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
    if (where == 3) {                                      /* built: huts of planks with a window, a door, a torch, a lamp, a bed, steps and a pool that flows */
        int fx = ffloor(x), fz = ffloor(z);
        for (int h = 0; h < 3; h++) {
            int ax = h == 0 ? 3 : h == 1 ? -8 : -2, az = h == 2 ? 4 : -2;
            int gy = colh_at(fx + ax + 2, fz + az + 2);
            for (int dx = 0; dx < 5; dx++) for (int dz = 0; dz < 5; dz++) for (int dy = 0; dy < 5; dy++) {
                int bx = fx + ax + dx, bz = fz + az + dz, by = gy + dy;
                bool wall = dx == 0 || dx == 4 || dz == 0 || dz == 4;
                if (dy == 0) set_block(bx, by - 1, bz, PLANKS);
                else if (dy == 4) set_block(bx, by, bz, PLANKS);
                else set_block(bx, by, bz, wall ? PLANKS : AIR);
            }
            set_block(fx + ax + 2, gy + 2, fz + az, GLASS);
            set_block(fx + ax, gy + 2, fz + az + 2, GLASS);
            set_door(fx + ax + 4, gy, fz + az + 2, h);
            set_block(fx + ax + 2, gy + 1, fz + az + 2, h == 1 ? LAMP : TORCH);
            set_block(fx + ax + 1, gy, fz + az + 1, BED);
            set_block(fx + ax + 2, gy + 1, fz + az + 4, h == 2 ? TORCH : AIR);
            set_block(fx + ax + 3, gy, fz + az - 2, STONE); set_block(fx + ax + 3, gy + 1, fz + az - 2, WATER);   /* a spill down a step */
        }
        set_block(fx + 1, y + 2, fz - 5, DIRT); set_block(fx + 1, y + 3, fz - 5, WATER);
    }
    if (where == 2) {
        for (int k = 0; k < 6; k++) set_block(ffloor(x) + (k % 3) * 2 - 2, y, ffloor(z) + (k / 3) * 3 - 1, TORCH);
        set_block(ffloor(x) + 3, y, ffloor(z) + 1, STONE);
    }
}



#define CELLS (WIN * WIN * WH)
#define NCOLS (WIN * WIN)
#define MAXE 1024
extern uint8_t wcol[(WIN * WIN + 7) / 8];
extern uint32_t world_ver;

static uint8_t rd_vox[CELLS];                                      /* read in the first drawing */
static uint8_t rd_col[8][NCOLS];
static struct { int x, y, z; } rd_edit[MAXE];
static int n_edit;
static int in_hook, phase;                                         /* phase 0: recording, 1: drawing from the shell */
static uint8_t bak_vox[CELLS], bak_colh[NCOLS], bak_colhd[NCOLS][SKY_R], bak_look[NCOLS / 2], bak_wet[NCOLS / 4], bak_wcol[(NCOLS + 7) / 8];
static long viol_cell, viol_col, viol_edit, first_viol[3];

static int edit_listed(int x, int y, int z)
{
    for (int i = 0; i < n_edit; i++) if (rd_edit[i].x == x && rd_edit[i].y == y && rd_edit[i].z == z) return 1;
    return 0;
}
static void hook(int kind, int a, int b, int c)
{
    if (in_hook) return;
    in_hook = 1;
    if (phase == 0) {
        if (kind == SHK_VOX) { if ((unsigned)a < CELLS) rd_vox[a] = 1; }
        else if (kind == SHK_EDIT) { if (!edit_listed(a, b, c) && n_edit < MAXE) { rd_edit[n_edit].x = a; rd_edit[n_edit].y = b; rd_edit[n_edit].z = c; n_edit++; } }
        else rd_col[kind][a] = 1;
    } else {
        if (kind == SHK_VOX) { if (!rd_vox[a]) { viol_cell++; if (!first_viol[0]) first_viol[0] = a + 1; } }
        else if (kind == SHK_EDIT) { if (!edit_listed(a, b, c)) { viol_edit++; sh_rd = NULL; if (edit_find(a, b, c)) viol_col += 0; sh_rd = hook; } }
        else if (!rd_col[kind][a]) { viol_col++; if (!first_viol[1]) first_viol[1] = kind * 10000 + a + 1; }
    }
    in_hook = 0;
}

static int gbits(unsigned n) { int l = 0; n++; while (n >> (l + 1)) l++; return 2 * l + 1; }   /* Elias gamma of n >= 0 */

typedef struct { long cells, cols, edits, flat, packed, cellbits, colbits; long hit_cols; } sz_t;

static sz_t size_of_shell(void)
{
    sz_t z = {0};
    long cbits = 0, kbits = 0;
    int last_col = -1, last_colp = -1;
    for (int c = 0; c < NCOLS; c++) {
        int n = 0, last_y = -1;
        long bits = 0;
        for (int y = 0; y < WH; y++) if (rd_vox[c * WH + y] && vox[c * WH + y]) { n++; }
        if (n) {
            bits += gbits((unsigned)(c - last_col - 1)) + gbits((unsigned)(n - 1));
            last_col = c;
            for (int y = 0; y < WH; y++) if (rd_vox[c * WH + y] && vox[c * WH + y]) { bits += gbits((unsigned)(y - last_y - 1)) + 8; last_y = y; }
            z.cells += n;
        }
        cbits += bits;
        int fl = rd_col[SHK_COLH][c] | rd_col[SHK_COLHD][c] | rd_col[SHK_LOOK][c] | rd_col[SHK_WET][c] | rd_col[SHK_WCOL][c];
        if (fl) {
            long b = gbits((unsigned)(c - last_colp - 1)) + 5;
            last_colp = c;
            if (rd_col[SHK_COLH][c] || rd_col[SHK_COLHD][c]) b += 7;
            if (rd_col[SHK_COLHD][c]) { int prev = colh[c]; for (int r = 0; r < SKY_R; r++) { b += gbits((unsigned)(prev - colhd[c][r])); prev = colhd[c][r]; } }
            if (rd_col[SHK_LOOK][c]) b += 4;
            if (rd_col[SHK_WET][c]) b += 2;
            if (rd_col[SHK_WCOL][c]) b += 1;
            kbits += b;
            z.cols++;
        }
    }
    z.edits = 0;
    for (int i = 0; i < n_edit; i++) { sh_rd = NULL; if (edit_find(rd_edit[i].x, rd_edit[i].y, rd_edit[i].z)) z.edits++; }
    z.cellbits = cbits; z.colbits = kbits;
    z.packed = (cbits + kbits + 7) / 8 + n_edit * 5 + 8;            /* + a header (the window's origin, the top, flags) */
    z.flat = z.cells * 4 + z.cols * 12 + n_edit * 6 + 8;
    return z;
}

static void wipe_and_apply(void)
{
    memcpy(bak_vox, vox, sizeof vox); memcpy(bak_colh, colh, sizeof colh); memcpy(bak_colhd, colhd, sizeof colhd);
    memcpy(bak_look, clook, sizeof bak_look); memcpy(bak_wet, cwet, sizeof bak_wet); memcpy(bak_wcol, wcol, sizeof bak_wcol);
    bool any_w = false;
    for (size_t i = 0; i < sizeof wcol; i++) any_w |= wcol[i] != 0;
    memset(vox, 0, sizeof vox); memset(colh, 0, sizeof colh); memset(colhd, 0, sizeof colhd);
    memset(clook, 0, NCOLS / 2); memset(cwet, 0, NCOLS / 4); memset(wcol, 0, sizeof wcol);
    static int drop = -1;
    if (drop < 0) drop = getenv("SHELL_DROP") ? atoi(getenv("SHELL_DROP")) : 0;     /* a sensitivity test: leave out every n-th cell of the shell (mismatches must appear) */
    int nth = 0;
    for (int i = 0; i < CELLS; i++) if (rd_vox[i]) { if (bak_vox[i] && drop && ++nth % drop == 0) continue; vox[i] = bak_vox[i]; }
    for (int c = 0; c < NCOLS; c++) {
        if (rd_col[SHK_COLH][c] || rd_col[SHK_COLHD][c]) colh[c] = bak_colh[c];
        if (rd_col[SHK_COLHD][c]) memcpy(colhd[c], bak_colhd[c], SKY_R);
        if (rd_col[SHK_LOOK][c]) { int v = bak_look[c >> 1] >> ((c & 1) << 2) & 15; clook[c >> 1] = (uint8_t)(clook[c >> 1] | v << ((c & 1) << 2)); }
        if (rd_col[SHK_WET][c]) { int v = bak_wet[c >> 2] >> ((c & 3) << 1) & 3; cwet[c >> 2] = (uint8_t)(cwet[c >> 2] | v << ((c & 3) << 1)); }
        if (rd_col[SHK_WCOL][c] && (bak_wcol[c >> 3] >> (c & 7) & 1)) wcol[c >> 3] = (uint8_t)(wcol[c >> 3] | 1 << (c & 7));
    }
    if (any_w) {                                           /* "some column holds flowing water" is read as a whole: one bit in a column nothing reads */
        bool now = false;
        for (size_t i = 0; i < sizeof wcol; i++) now |= wcol[i] != 0;
        if (!now) for (int c = NCOLS - 1; c >= 0; c--) if (!rd_col[SHK_WCOL][c]) { wcol[c >> 3] |= (uint8_t)(1 << (c & 7)); break; }
    }
    world_ver += 7;
}
static void restore(void)
{
    memcpy(vox, bak_vox, sizeof vox); memcpy(colh, bak_colh, sizeof colh); memcpy(colhd, bak_colhd, sizeof colhd);
    memcpy(clook, bak_look, sizeof bak_look); memcpy(cwet, bak_wet, sizeof bak_wet); memcpy(wcol, bak_wcol, sizeof bak_wcol);
    world_ver += 7;
}

static uint16_t pic_a[SCREEN_W * SCREEN_H], pic_b[SCREEN_W * SCREEN_H], pic_c[SCREEN_W * SCREEN_H];
static long tot_flat, tot_packed, tot_bad, tot_viol, tot_n;
static long max_packed;

static void measure(int k, const char *label)
{
    memset(rd_vox, 0, sizeof rd_vox); memset(rd_col, 0, sizeof rd_col); n_edit = 0;
    viol_cell = viol_col = viol_edit = 0; first_viol[0] = first_viol[1] = first_viol[2] = 0;
    game_render_full(pic_c);                                       /* (a warm-up: a first drawing may fill caches) */
    game_render_full(pic_a);
    int self = memcmp(pic_a, pic_c, sizeof pic_a) != 0;            /* the same state drawn twice: must be the same */
    phase = 0; sh_rd = hook;
    world_ver += 7;                                                /* (the drawing's caches keyed by it start empty: a cached lookup reads the world once) */
    game_render_full(pic_a);
    sh_rd = NULL;
    sz_t z = size_of_shell();
    if (getenv("SHELL_ANIM")) {                                    /* does the read set move while the photo stays up? new cells/columns over n more frames */
        int nf = atoi(getenv("SHELL_ANIM")), base_c = 0, base_k = 0;
        for (int i = 0; i < CELLS; i++) base_c += rd_vox[i] && vox[i];
        for (int c = 0; c < NCOLS; c++) base_k += rd_col[SHK_COLH][c] | rd_col[SHK_COLHD][c] | rd_col[SHK_LOOK][c] | rd_col[SHK_WET][c];
        for (int f = 0; f < nf; f++) {
            step(0);
            phase = 0; sh_rd = hook; game_render_full(pic_c); sh_rd = NULL;
        }
        int c1 = 0, k1 = 0;
        for (int i = 0; i < CELLS; i++) c1 += rd_vox[i] && vox[i];
        for (int c = 0; c < NCOLS; c++) k1 += rd_col[SHK_COLH][c] | rd_col[SHK_COLHD][c] | rd_col[SHK_LOOK][c] | rd_col[SHK_WET][c];
        printf("   anim %d frames: cells %d -> %d, columns %d -> %d\n", nf, base_c, c1, base_k, k1);
        return;
    }
    long vcells_read = 0; for (int i = 0; i < CELLS; i++) vcells_read += rd_vox[i];
    wipe_and_apply();
    phase = 1; sh_rd = hook;
    game_render_full(pic_b);
    sh_rd = NULL;
    restore();
    long bad = 0;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) bad += pic_a[i] != pic_b[i];
    if (getenv("SHELL_CRC")) { uint32_t h = 2166136261u; for (int i = 0; i < SCREEN_W * SCREEN_H; i++) h = (h ^ pic_a[i]) * 16777619u; printf("crc %d %08x\n", k, h); }
    printf("%-3d %-22s cells %5ld (read incl. air %6ld) cols %5ld edits %3ld | flat %6ld B packed %6ld B | self %d mismatch px %ld | out-of-set reads: cells %ld cols %ld edits %ld\n",
           k, label, z.cells, vcells_read, z.cols, z.edits, z.flat, z.packed, self, bad, viol_cell, viol_col, viol_edit);
    tot_flat += z.flat; tot_packed += z.packed; tot_bad += bad + self; tot_viol += viol_cell + viol_col + viol_edit; tot_n++;
    if (z.packed > max_packed) max_packed = z.packed;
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
        {sx + 25, sz - 25, 3, 6000, true, "built, noon"}, {sx - 25, sz + 45, 3, 20000, false, "built, night"}, {sx + 70, sz - 20, 3, 17000, true, "built, dusk"},
        {sx - 60, sz - 40, 0, 6000, false, "eyes x3, noon"}, {wx + 9, wz + 9, 0, 9000, false, "eyes x1 shore"},
    };
    int n = (int)(sizeof spot / sizeof *spot);
    for (int i = 0; i < n; i++) {
        put_player(spot[i].x, spot[i].z, spot[i].where);
        if (spot[i].mob) { mobs[0].type = MOB_BOAR; mobs[0].x = P.x + 2; mobs[0].y = P.y; mobs[0].z = P.z + 1; }
        M.tod = spot[i].tod;
        update_sky();
        if (spot[i].where == 3) idle(150);                 /* the water runs */
        camera_open();
        idle(4);
        if (strncmp(spot[i].name, "eyes", 4) == 0) { tap(BTN_SELECT); idle(2); if (spot[i].name[5] == 'x' && spot[i].name[6] == '3') for (int z = 0; z < 4; z++) { tap(BTN_X); idle(1); } }
        tap(BTN_R);
        idle(4);
        tap(BTN_START);
        mobs_clear();
        idle(2);
        if (scr == SC_CAMERA) tap(BTN_B);
        idle(2);
    }
    printf("shell: %d photos taken (%d in the album); stored today: medium picture 9604 B, small 3844 B; window %dx%dx%d = %d cells\n", n, photos_count(), WIN, WIN, WH, CELLS);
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
    printf("shell: %ld photos, total flat %ld B, packed %ld B (mean %ld, max %ld), mismatching pixels %ld, out-of-set reads %ld\n", tot_n, tot_flat, tot_packed, tot_n ? tot_packed / tot_n : 0, max_packed, tot_bad, tot_viol);
    return (tot_bad || tot_viol) ? 1 : 0;
}
