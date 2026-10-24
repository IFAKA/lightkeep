/*
 * hal_worldrec.c - world streaming recording for the explainer site (LK_DEV only; `make worldrec-lk OUT=world.json`).
 *
 * A creative world (fixed seed) is started the way the playing hosts start one (world_progressive: the window grows ring by ring), then a
 * scripted walk (forward, turning, one sprint stretch) runs through the real runner for N ticks. Every tick it reads, from the game's own
 * state and without changing it: the player's x, z; the window's corner (ox, oz: the 48 x 48 made columns, a ring of slots); win_cut (the
 * rows of the window still to be made at each side: the made box is the window less these); the far grid's corner (far_cx0, far_cz0: the
 * 28 x 28 ring of 4 x 4 block cells), its empty cells; the fog's end. The streaming unit is a column (one block x one block x the full height),
 * a row of 48 at a time per block walked; the world has no chunks, so none are invented.
 * With a third argument the same run also writes the frame the game presented at each tick (320x240 RGB24, tick n = frame n), for the page's
 * game view beside the map (hal/clips.sh world_walk); the frames are read after the step and change nothing.
 * usage: build/worldrec OUT.json [TICKS [FRAMES.raw]]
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

#ifndef LK_DEV
#error "hal_worldrec.c needs an LK_DEV build"
#endif

static uint16_t lcd[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

#define MAXT 4000
static int T, px100[MAXT], pz100[MAXT], wox[MAXT], woz[MAXT], cut[MAXT][4], fcx[MAXT], fcz[MAXT], fempty[MAXT], fogv[MAXT], gfar[MAXT], done[MAXT], arr[MAXT], stream[MAXT], yawm[MAXT], thm[MAXT];

static void grab(FILE *fr)
{
    static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        rgb[i * 3] = (uint8_t)((c >> 11) * 255 / 31); rgb[i * 3 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); rgb[i * 3 + 2] = (uint8_t)((c & 31) * 255 / 31);
    }
    fwrite(rgb, 1, sizeof rgb, fr);
}

static void arr_out(FILE *f, const char *name, const int *a, int n, bool delta)
{
    fprintf(f, "  \"%s\": [", name);
    for (int i = 0; i < n; i++) fprintf(f, "%s%d", i ? "," : "", delta ? (i ? a[i] - a[i - 1] : a[i]) : a[i]);
    fprintf(f, "]");
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "world.json";
    int ticks = argc > 2 ? atoi(argv[2]) : 600;
    if (ticks > MAXT) ticks = MAXT;
    FILE *fr = argc > 3 ? fopen(argv[3], "wb") : NULL;
    if (argc > 3 && !fr) { perror(argv[3]); return 1; }
    runner_init();
    world_progressive = true;
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);
    for (int t = 0; t < ticks; t++) {
        input_t in = {0};
        if (t > 20) in.ly = 127;                           /* forward */
        if (t > 20) P.yaw += (t / 150) % 2 ? 0.004f : -0.003f;   /* a slow wander: turns left and right */
        runner_step(in);
        if (fr) grab(fr);
        px100[T] = (int)(P.x * 100.0f + (P.x < 0 ? -0.5f : 0.5f)); pz100[T] = (int)(P.z * 100.0f + (P.z < 0 ? -0.5f : 0.5f));
        wox[T] = ox; woz[T] = oz;
        for (int k = 0; k < 4; k++) cut[T][k] = win_cut[k];
        fcx[T] = far_cx0; fcz[T] = far_cz0; fempty[T] = far_empty(); fogv[T] = far_fog; gfar[T] = gov_far;
        done[T] = world_loading_done(); arr[T] = world_arriving(); stream[T] = world_streaming();
        { eye_t e; view_eye(&e); float ym = e.yaw * 1000.0f; yawm[T] = (int)(ym + (ym < 0 ? -0.5f : 0.5f)); thm[T] = (int)(e.th * 1000.0f + 0.5f); }   /* the camera the renderer uses */
        T++;
    }
    if (fr) fclose(fr);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return 1; }
    fprintf(f, "{\n  \"seed\": 4242,\n  \"mode\": \"creative world, started as the playing hosts start one (the window grows ring by ring), then a scripted walk\",\n"
               "  \"ticks\": %d, \"tick_hz\": %d,\n  \"constants\": {\"WIN\": %d, \"WH\": %d, \"FAR_C\": %d, \"FAR_S\": %d, \"LK_MAX_DIST\": %d, \"FAR_PER_FRAME\": %d, \"FAR_JOB_MAX\": %d, \"far_reach_blocks\": %d},\n",
            T, TARGET_FPS, WIN, WH, FAR_C, FAR_S, LK_MAX_DIST, FAR_PER_FRAME, FAR_JOB_MAX, FAR_C / 2 * FAR_S);
    fprintf(f, "  \"encoding\": \"d_ = delta-coded (first value absolute, then the change per tick). player_x100/z100 are x,z * 100 rounded. window_ox/oz are the world column of the made window's first column (48 columns each way). cut_xlo,cut_xhi,cut_zlo,cut_zhi are the rows of the window still unmade at that side (the made box is [ox+cut_xlo, ox+47-cut_xhi] x [oz+cut_zlo, oz+47-cut_zhi]); all 0 once the window is whole. far_cx0/cz0 are the far grid's first cell (cell = floor(block/4)), the grid is 28 x 28 cells. far_empty = cells of the far grid not made yet. fog_end = blocks where the fog is whole. governor_far = 1 while the frame governor draws the far view. d_yaw_mrad = the camera's yaw (the eye the renderer uses, view_eye) in milliradians, delta-coded; the player looks along (cos yaw, sin yaw) in (x, z). half_width_tan_x1000 = the lens: tan of half the view's width x 1000 (700 = a 70 degree view); a ray column b in [-1, 1] goes along forward + right * b * tan, right = (-sin yaw, cos yaw). The renderer casts rays only inside this wedge; everything else is made and kept, not drawn.\",\n");
    arr_out(f, "d_player_x100", px100, T, true); fprintf(f, ",\n");
    arr_out(f, "d_player_z100", pz100, T, true); fprintf(f, ",\n");
    arr_out(f, "d_window_ox", wox, T, true); fprintf(f, ",\n");
    arr_out(f, "d_window_oz", woz, T, true); fprintf(f, ",\n");
    static const char *cn[4] = {"cut_xlo", "cut_xhi", "cut_zlo", "cut_zhi"};
    for (int k = 0; k < 4; k++) {
        static int tmp[MAXT];
        for (int i = 0; i < T; i++) tmp[i] = cut[i][k];
        arr_out(f, cn[k], tmp, T, false); fprintf(f, ",\n");
    }
    arr_out(f, "d_yaw_mrad", yawm, T, true); fprintf(f, ",\n");
    arr_out(f, "half_width_tan_x1000", thm, T, false); fprintf(f, ",\n");
    arr_out(f, "d_far_cx0", fcx, T, true); fprintf(f, ",\n");
    arr_out(f, "d_far_cz0", fcz, T, true); fprintf(f, ",\n");
    arr_out(f, "far_empty", fempty, T, false); fprintf(f, ",\n");
    arr_out(f, "fog_end", fogv, T, false); fprintf(f, ",\n");
    arr_out(f, "governor_far", gfar, T, false); fprintf(f, ",\n");
    arr_out(f, "window_percent_made", done, T, false); fprintf(f, ",\n");
    arr_out(f, "arriving", arr, T, false); fprintf(f, ",\n");
    arr_out(f, "row_in_progress", stream, T, false); fprintf(f, ",\n");
    fprintf(f, "  \"notes\": \"Real engine output (games/lightkeep/world.c, read from the game's own state each tick, nothing changed). The world has no chunks: the streamed unit is a column, 48 x 48 of them live in RAM as a ring of slots; walking one block makes one row of 48 columns (on the second core) and drops the row left behind. At the start the window is made as a growing square (arrival) while the fog hides the unmade ring. The far view is a separate 28 x 28 ring of 4 x 4 block height-grid cells that moves when the player crosses a 4-block line. Per-tick count of made columns is not exported by the engine; the made box is given by the window corner and the cuts.\"\n}\n");
    fclose(f);
    printf("worldrec: %d ticks, end x %.1f z %.1f, window %d,%d\n", T, (double)P.x, (double)P.z, ox, oz);
    return 0;
}
