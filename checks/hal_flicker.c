/*
 * hal_flicker.c - build/flicker [--dump FILE | --cmp FILE]: does the outer band's soft edge (LK_FOVEA_PATCH) shimmer in a slow turn?
 * Stands on open ground, settles 260 frames, then turns 1 degree a frame for 60 frames, drawing every frame in full. --dump writes the
 * frames; --cmp reads a dump made by a build with -DLK_FOVEA_PATCH=0 and counts, in the outer band only, the pixels whose colour steps by
 * 96 or more (sum of the 8-bit channels) between two frames in this build and not in the dump: the flicker the patch adds. Exit 1 over 0.5%.
 * Use: make build/flicker LK=-DLK_FOVEA_PATCH=0 && build/flicker --dump /tmp/f.bin; make build/flicker && build/flicker --cmp /tmp/f.bin
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "game.h"
#include "gfx.h"
#include "svc_mem.h"
#include "runner.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
uint32_t svc_update_insns(void) { return 300000u; }

extern uint8_t gov_far, far_fog;
static uint16_t fb[SCREEN_W * SCREEN_H];

static int frame;
static float hold_y;                                       /* (a flight: the height kept, as a glider's) */
static void run(int n, float fly_dx, float fly_dz, float yaw)
{
    for (int k = 0; k < n; k++, frame++) {
        input_t in; memset(&in, 0, sizeof in);
        game_update(&in);
        if (fly_dx != 0.0f || fly_dz != 0.0f) { P.x += fly_dx; P.z += fly_dz; }
        P.yaw = yaw;
        if (hold_y > 0.0f) { P.y = hold_y; P.vy = 0; }
        dirty_t d; d.n = 0;
        game_plan(&d);
        game_job();
        if (k < n - 1 && k % 2) continue;                   /* (the fog and the grid step in the update and the draw: most frames need no picture) */
        game_render_full(fb);
    }
}


#define NF 60
static uint16_t frames[NF][SCREEN_W * SCREEN_H];
static int outer(int x, int y) { float nx = ((float)x + 0.5f) / (SCREEN_W / 2) - 1.0f, ny = ((float)y + 0.5f) / (SCREEN_H / 2) - 1.0f; return (nx * nx + ny * ny) * 0.5f > 0.30f; }
static int big(uint16_t a, uint16_t b)
{
    int dr = abs((a >> 11) - (b >> 11)) * 8, dg = abs(((a >> 5) & 63) - ((b >> 5) & 63)) * 4, db = abs((a & 31) - (b & 31)) * 8;
    return dr + dg + db >= 96;
}
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--ram-check")) return runner_ram_check();
    game_init();
    float yaw = 0.3f;
    P.x = 10.0f; P.z = 10.0f;
    P.y = (float)height_at(10, 10) + 0.0f; P.vy = 0; P.yaw = yaw; P.pitch = -0.1f;
    world_stream_flush();
    M.tod = 7000u;
    run(260, 0, 0, yaw);
    for (int k = 0; k < NF; k++) {
        yaw += 0.01745f;
        input_t in; memset(&in, 0, sizeof in);
        game_update(&in);
        P.yaw = yaw;
        dirty_t d; d.n = 0;
        game_plan(&d); game_job();
        game_render_full(fb);
        memcpy(frames[k], fb, sizeof fb);
        frame++;
    }
    const char *mode = argc > 2 ? argv[1] : "";
    if (!strcmp(mode, "--dump")) {
        FILE *o = fopen(argv[2], "wb"); if (!o) return 2;
        fwrite(frames, sizeof frames, 1, o); fclose(o);
        printf("flicker: dumped %d frames\n", NF);
        return 0;
    }
    if (!strcmp(mode, "--cmp")) {
        static uint16_t ref[NF][SCREEN_W * SCREEN_H];
        FILE *i = fopen(argv[2], "rb"); if (!i || fread(ref, sizeof ref, 1, i) != 1) return 2;
        fclose(i);
        long n_out = 0, self = 0, base = 0, extra = 0;
        for (int k = 1; k < NF; k++)
            for (int y = 0; y < SCREEN_H; y++) for (int x = 0; x < SCREEN_W; x++) {
                if (!outer(x, y)) continue;
                int p = y * SCREEN_W + x, a = big(frames[k][p], frames[k - 1][p]), b = big(ref[k][p], ref[k - 1][p]);
                n_out++; self += a; base += b; extra += a && !b;
            }
        double e = 100.0 * (double)extra / (double)n_out;
        printf("flicker: outer pixel-steps %ld; big steps this build %.2f%%, full quality %.2f%%, added by the patch %.3f%%  (%s)\n",
               n_out, 100.0 * (double)self / (double)n_out, 100.0 * (double)base / (double)n_out, e, e > 0.5 ? "FAIL" : "PASS");
        return e > 0.5;
    }
    printf("flicker: use --dump FILE or --cmp FILE\n");
    return 2;
}
