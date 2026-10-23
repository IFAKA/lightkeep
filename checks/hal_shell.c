/*
 * hal_shell.c - developer test for a photo's visible shell as the game stores and opens it (shell.c, photo.c): photos are taken in the
 * camera (the second drawing, render_rec.c, records the shell over extra frames and writes it into the album's shell place), then opened from the
 * album from the shell (one frame, no world made, the window holds only the shell). Each picture must be the live camera's at the take
 * (a creature a pixel off is allowed, a hundredth of the pixels; the live camera is drawn with the sun map off and on: it is exact, both are the same), for land,
 * low-sun shadows of huts and trees, shore, cave, torches, built huts with running water, creatures,
 * rain and snow, edits made after the photo, a free camera and the eye's lenses, with the player standing elsewhere, on another day. Opened
 * twice the picture is the same; a sensitivity pass leaves cells out of an open shell and
 * the picture must change. Also: the live world comes back as the whole window makes it.
 *
 * usage: build/shell [0|1]   (two parts of the scenes, to keep a run short; SHELL_DUMP=dir writes each live and shell picture as PPM; exit status 1 on a failure)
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
static int frames, mismatches, checks, fails;
#undef CHECK
#define CHECK(ok, ...) do { checks++; if (!(ok)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

uint32_t hal_time_us(void)                                 /* a clock that ticks by frames: the governor (it lowers the detail of a slow frame) must not see the machine's load */
{
    return (uint32_t)frames * 20000u;
}
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static uint32_t freeze_day;                                /* the game day kept still with the hour: a day that turns over remakes the land's cover (a season's pass over the window) while a photo is taken */
static int freeze_tod = -1;                                /* the hour kept still while taking (the live pictures to compare with are of the same sky) */
static int8_t stick_lx, stick_ly, stick_rx;                          /* the left stick held by step (the camera flies) */
static void step(uint16_t held)
{
    if (freeze_tod >= 0) { M.tod = (uint32_t)freeze_tod; M.day = freeze_day; }
    input_t in = {held, 0, stick_lx, stick_ly, stick_rx, 0, 0, 0};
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

typedef struct { float x, z; int where; uint32_t tod; bool mob; int wet, snow; bool edit; int cam; const char *name; } spot_t;
#define VIEW_PX (SCREEN_W * 190)                           /* the picture without the bar of the album's or the camera's keys */
static uint16_t live_pic[24][VIEW_PX];                     /* the live camera at each take, drawn without the sun map */
static uint16_t live_map[24][VIEW_PX];                     /* the same with the sun map on (what the player saw: the map is exact, so the same picture) */
static int map_diff[24];

/* How far a picture is from the live one: the pixels with a channel more than 24 of 255 off (a creature stands a pixel off, a star's one bit
   does not count), and the worst channel. */
static void compare(const uint16_t *a, const uint16_t *b, int *bad, int *worst)
{
    *bad = 0; *worst = 0;
    for (int i = 0; i < VIEW_PX; i++) {
        if (a[i] == b[i]) continue;
        int dr = abs((a[i] >> 11) * 255 / 31 - (b[i] >> 11) * 255 / 31), dg = abs((a[i] >> 5 & 63) * 255 / 63 - (b[i] >> 5 & 63) * 255 / 63), db = abs((a[i] & 31) * 255 / 31 - (b[i] & 31) * 255 / 31);
        int m = dr > dg ? dr : dg;
        if (db > m) m = db;
        if (m > *worst) *worst = m;
        if (m > 24) ++*bad;
    }
}
static void dump_ppm(const char *dir, int k, const char *what, const uint16_t *px)   /* SHELL_DUMP=dir: a picture as a PPM (the 190 rows of the view) */
{
    char path[256];
    snprintf(path, sizeof path, "%s/%02d_%s.ppm", dir, k, what);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, VIEW_PX / SCREEN_W);
    for (int i = 0; i < VIEW_PX; i++) { uint16_t c = px[i]; fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f); }
    fclose(f);
}
#define BAD_MAX (VIEW_PX / 100)                            /* a picture may be off in a hundredth of its pixels */

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    runner_init();
    idle(5);
    start_world(2, MODE_SURVIVAL);
    idle(90);                                              /* (the world's coming up out of the dark is over) */
    freeze_day = M.day;
    float sx = P.x, sz = P.z, wx = sx, wz = sz;
    for (int d = 0; d < 600; d += 3) { if (height_at((int)sx + d, (int)sz) <= SEA + 1) { wx = sx + (float)d; wz = sz; break; } }
    spot_t spot[] = {
        {sx, sz, 0, 1500, false, 0, 0, false, 0, "land, dawn"},
        {sx + 9, sz - 5, 0, 9000, true, 0, 0, false, 0, "land, day, creatures"},
        {wx, wz, 0, 15000, false, 0, 0, false, 0, "shore, afternoon"},
        {sx - 14, sz + 7, 1, 7000, false, 0, 0, false, 0, "cave"},
        {sx + 20, sz + 11, 2, 21000, false, 0, 0, false, 0, "torches, night"},
        {sx - 30, sz - 12, 0, 20500, false, 0, 0, false, 0, "land, night"},
        {sx + 25, sz - 25, 3, 6000, true, 0, 0, false, 0, "built, noon, water runs"},
        {sx + 70, sz - 20, 3, 17000, true, 0, 0, false, 0, "built, dusk"},
        {sx + 40, sz + 5, 0, 6000, false, 200, 0, false, 0, "rain, land noon"},
        {sx - 45, sz + 25, 0, 6000, false, 150, 1, false, 0, "snow, land noon"},
        {wx + 5, wz - 8, 0, 11000, false, 255, 0, false, 0, "heavy rain, shore"},
        {sx + 3, sz + 30, 2, 22000, true, 120, 0, false, 0, "rain, torches, night, creatures"},
        {sx + 15, sz - 40, 0, 6000, false, 0, 0, true, 0, "edits made after the photo"},
        {sx - 60, sz - 40, 0, 6000, false, 0, 0, false, 1, "eyes, lens x3"},
        {sx - 70, sz + 60, 0, 6000, false, 0, 0, false, 2, "free camera moved"},
        {wx + 9, wz + 9, 0, 9000, false, 0, 0, false, 3, "eyes, lens x1, shore"},
        {sx - 20, sz - 30, 3, 1800, false, 0, 0, false, 0, "shadows: huts, low sun, morning"},
        {sx + 55, sz + 40, 3, 15500, true, 0, 0, false, 0, "shadows: huts, low sun, afternoon"},
        {sx + 33, sz - 55, 0, 2600, false, 0, 0, false, 0, "shadows: trees, low sun"},
    };
    int n = (int)(sizeof spot / sizeof *spot);
    /* the scenes are run in two parts (build/shell [0|1]; no argument: both, one process each) */
    int part = argc > 1 ? atoi(argv[1]) : 0, nsplit = 10;
    if (part == 0) n = nsplit; else { memmove(spot, spot + nsplit, (size_t)(n - nsplit) * sizeof *spot); n -= nsplit; }
    long rec_frames = 0, rec_max = 0, shell_sum = 0, shell_max = 0;
    for (int i = 0; i < n; i++) {
        put_player(spot[i].x, spot[i].z, spot[i].where);
        if (spot[i].mob) { mobs[0].type = MOB_BOAR; mobs[0].x = P.x + 2; mobs[0].y = P.y; mobs[0].z = P.z + 1; mobs[1].type = MOB_BUNNY; mobs[1].x = P.x - 1; mobs[1].y = P.y; mobs[1].z = P.z + 3; }
        M.tod = spot[i].tod; freeze_tod = (int)spot[i].tod;
        update_sky();
        if (spot[i].where == 3) idle(150);                  /* the water runs */
        camera_open();
        idle(60);                                          /* (the light of torches just set down has spread, the sky's clouds have come) */
        if (spot[i].cam != 1 && spot[i].cam != 3) {        /* out in front of the player and turned round to them (cam 1, 3: in the eyes) */
            stick_ly = 127; for (int f = 0; f < 17; f++) step(0);
            stick_ly = 0; stick_rx = 127; for (int f = 0; f < 32; f++) step(0);
            stick_rx = 0;
        }
        if (spot[i].cam == 1) { for (int z = 0; z < 4; z++) { tap(BTN_X); idle(1); } }
        if (spot[i].cam == 2) { stick_ly = 127; for (int z = 0; z < 30; z++) step(0); stick_ly = 0; }
        if (spot[i].wet) render_hold(true, spot[i].wet, spot[i].snow, 4000 + 37 * i, P.x, P.y, P.z);
        tap(BTN_R);
        idle(3);                                           /* (the shutter's flash) */
        /* the live camera, as the take left the world, with a photo's own settings: no sun map, no held torch (the shell's rows are drawn over the
           next frames: what moves meanwhile, as flowing water does, is a hair off) */
        clouds_settle();
        held_light(0, 0, 0, 0);
        render_photo(true, true);
        render_crc();
        memcpy(live_pic[i], shotbuf, sizeof live_pic[i]);
        render_photo(true, false);                         /* the same view with the sun map on */
        render_crc();
        memcpy(live_map[i], shotbuf, sizeof live_map[i]);
        { int bd, wd; compare(live_pic[i], live_map[i], &bd, &wd); map_diff[i] = bd; }
        render_photo(false, false);
        int f = 0;
        while (scr == SC_CAMERA && photo_rec_busy() && f < 600) { step(0); f++; }
        printf("  take %2d %-34s shell %4d B, %4d cells%s\n", i, spot[i].name, photo_shell_last, photo_shell_cells, photo_shell_last ? "" : "  (no shell: over a limit)");
        shell_sum += photo_shell_last; if (photo_shell_last > shell_max) shell_max = photo_shell_last;
        rec_frames += f; if (f > rec_max) rec_max = f;
        idle(4);
        render_photo(false, false);
        tap(BTN_START);
        mobs_clear();
        idle(2);
        if (scr == SC_CAMERA) tap(BTN_B);
        idle(2);
        render_hold(false, 0, 0, 0, 0, 0, 0);
        freeze_tod = -1;
        if (spot[i].edit) {                                /* the world changes after the photo: the journal must put it back */
            int fx = ffloor(P.x), fz = ffloor(P.z), y = colh_at(fx, fz);
            for (int k = 0; k < 9; k++) { set_block(fx + k - 4, y + 1, fz + 2, STONE); set_block(fx + k - 4, y + 2, fz + 2, k % 2 ? PLANKS : TORCH); }
            set_block(fx, y - 1, fz, AIR); set_block(fx + 1, y - 1, fz, AIR);
            idle(2);
        }
    }
    printf("shell: %d photos taken (%d in the album), %d with a shell stored (mean %ld B, longest %ld B, cap %d); recording took %.1f frames a photo (longest %ld)\n", n, photos_count(), photo_shells(), shell_sum / n, shell_max, SHELL_CAP, (double)rec_frames / n, rec_max);
    CHECK(photos_count() == n, "all photos taken (%d)", photos_count());
    CHECK(photo_shells() == n, "every photo has its shell (%d of %d)", photo_shells(), n);
    CHECK(photo_smalls() == n, "every photo has its small picture, from the recorder's bands (%d of %d)", photo_smalls(), n);
    /* the live time is another: nothing of the hour or the day it is now may leak into a photo (sky, fog, clouds, light). (Where the player
       stands does leak into the look of the leaves, and is not tested away: see HISTORY.) */
    M.tod = 6000; M.day += 3;
    update_sky();
    idle(3);
    /* pass 0: from the shell, one picture each; pass 1: the shell again (nothing may depend on when it is opened); pass 0 also leaves cells
       out of a shell, and the picture must change */
    uint32_t crc_a[40], crc_b[40];
    int bad_a[40] = {0};
    for (int pass = 0; pass < 2; pass++) {
        photos_open_newest();
        CHECK(!world_loading() && !photos_loading(), "a shell photo opens at once: no world is made (pass %d)", pass);
        for (int k = n - 1; k >= 0; k--) {
            int fr = 0;
            while (photos_loading() && fr < 400) { step(0); fr++; }
            CHECK(fr < 400, "photo %d (%s) is up (pass %d, %d frames)", k, spot[k].name, pass, fr);
            photos_settle();
            uint32_t c = render_crc();
            if (pass == 0) {
                crc_a[k] = c;
                int bad, worst;
                compare(live_pic[k], shotbuf, &bad, &worst);
                bad_a[k] = bad;
                if (getenv("SHELL_DUMP")) { dump_ppm(getenv("SHELL_DUMP"), k, "live", live_pic[k]); dump_ppm(getenv("SHELL_DUMP"), k, "shell", shotbuf); }
                printf("  photo %2d %-34s %5d pixels off the live camera (worst %3d of 255)\n", k, spot[k].name, bad, worst);
                CHECK(bad <= BAD_MAX, "photo %d (%s): the shell's picture is not the live camera at take (%d pixels off)", k, spot[k].name, bad);
                int badm, worstm;
                compare(live_map[k], shotbuf, &badm, &worstm);
                printf("          against the live camera with the sun map on: %d pixels off (worst %d); map on vs off: %d\n", badm, worstm, map_diff[k]);
                CHECK(badm <= BAD_MAX, "photo %d (%s): the shell's picture is not the live camera with the sun map on (%d pixels off)", k, spot[k].name, badm);
                CHECK(map_diff[k] <= BAD_MAX, "photo %d (%s): the sun map changes the live picture (%d pixels)", k, spot[k].name, map_diff[k]);
            } else if (pass == 1) {
                crc_b[k] = c;
                CHECK(c == crc_a[k], "photo %d (%s): opened twice from its shell, two pictures (%08x vs %08x)", k, spot[k].name, crc_a[k], c);
            }
            if (k == 0) break;
            input_t in = {BTN_LEFT, BTN_LEFT, 0, 0, 0, 0, 0, 0, 0};
            runner_step(in);
            idle(1);
        }
        if (pass == 0) {                                   /* sensitivity: leave out cells of the shell, the picture must change */
            int nth = 0;
            for (int i = 0; i < WIN * WIN * WH; i++) if (vox[i] && ++nth % 5 == 0) vox[i] = 0;
            world_ver += 7;
            int bad, worst;
            render_crc();
            compare(live_pic[0], shotbuf, &bad, &worst);
            CHECK(render_crc() != crc_a[0] && bad > bad_a[0] + 100, "leaving cells out of a shell changes the picture (the test can see a missing cell: %d pixels off, was %d)", bad, bad_a[0]);
        }
        tap(BTN_B); tap(BTN_B);
        int fr = 0;
        while (scr == SC_PHOTOS && fr < 400) { step(0); fr++; }
        CHECK(scr != SC_PHOTOS, "the wall closes (pass %d, %d frames)", pass, fr);
        photos_settle();                                   /* (the menu is up at once and the live world comes back under it: made now, no frames. Frames spent in the menu change a shell photo's picture on master too: opened twice 120 frames apart differs, sky/water of the live time; open item) */
    }
    /* the live world comes back, as the whole window makes it */
    uint32_t a = render_crc();
    world_load(P.x, P.z);
    uint32_t b = render_crc();
    CHECK(a == b, "the live world back after the shell photos: the same picture as the whole window (%08x vs %08x)", a, b);
    printf("shell: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
