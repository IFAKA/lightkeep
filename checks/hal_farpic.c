/*
 * hal_farpic.c - build/farpic DIR: pictures of the far view and of the edge of the made world, to look at (not a check).
 * It finds the highest hill within 300 blocks, then stands on the ground at 6, 20, 30 and 45 blocks from it, facing it, in the day and at dusk, and
 * flies a ridge; every shot is taken after 260 frames (the far grid full, the fog settled). FARPIC_FAROFF=1 drops the far view after the grid is built
 * (the look of a frame the governor dropped it), so the two builds can be put side by side. PPMs: DIR/NAME.ppm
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
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
uint32_t svc_update_insns(void) { return 300000u; }

extern uint8_t gov_far, far_fog;
static uint16_t fb[SCREEN_W * SCREEN_H];
static const char *dir;
static int faroff;

static void ppm(const char *name)
{
    char path[300];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *o = fopen(path, "wb");
    if (!o) return;
    fprintf(o, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t p = fb[i];
        unsigned char c[3] = {(unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3)};
        fwrite(c, 1, 3, o);
    }
    fclose(o);
}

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
        if (faroff && k >= 60) gov_far = 0;
        if (k < n - 1 && k % 2) continue;                   /* (the fog and the grid step in the update and the draw: most frames need no picture) */
        game_render_full(fb);
    }
}

static void stand(float x, float z, float yaw, float up)
{
    P.x = x; P.z = z; P.y = (float)height_at((int)floorf(x), (int)floorf(z)) + up; P.vy = 0; P.yaw = yaw; P.pitch = -0.12f; hold_y = up > 5.0f ? P.y : 0.0f;
    world_stream_flush();
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--ram-check")) return runner_ram_check();
    dir = argc > 1 ? argv[1] : "/tmp/farpic";
    faroff = getenv("FARPIC_FAROFF") != NULL;
    game_init();
    int hx = 0, hz = 0, hh = 0;
    for (int x = -300; x <= 300; x += 3) for (int z = -300; z <= 300; z += 3) { int h = height_at(x, z); if (h > hh && (x * x + z * z) > 60 * 60) { hh = h; hx = x; hz = z; } }
    printf("hill %d %d top %d\n", hx, hz, hh);
    const int dist[4] = {6, 20, 30, 45};   /* (named by half: the blocks from the hill are twice these) */
    const float yaw = 0.0f;                                    /* (looking along +x) */
    for (int tod = 0; tod < 2; tod++) {
        M.tod = tod ? 14200u : 7000u;
        for (int s = 0; s < 4; s++) {
            char name[64];
            stand((float)hx - (float)dist[s] * 2.0f, (float)hz, yaw, 12.0f);   /* (twice as far as named, so that the hill is a hill and not a wall: 12, 40, 60, 90 blocks) */
            frame = 0;
            run(260, 0, 0, yaw);
            snprintf(name, sizeof name, "%s-hill%d", tod ? "dusk" : "day", dist[s]);
            ppm(name);
        }
    }
    /* a ridge flight: along +x at 12 blocks over the hill's top, from 60 blocks short of it to 60 past it, a picture every 30 blocks */
    M.tod = 7000u;
    stand((float)hx - 60.0f, (float)hz, yaw, 14.0f);
    frame = 0;
    run(260, 0, 0, yaw);
    for (int s = 0; s < 5; s++) {
        char name[64];
        hold_y = (float)hh + 12.0f;
        run(120, 0.25f, 0, yaw);
        snprintf(name, sizeof name, "ridge%d", s);
        ppm(name);
    }
    /* dusk over open ground, looking at the hills: the complaint's picture (17) */
    M.tod = 14200u;
    stand((float)hx - 120.0f, (float)hz + 40.0f, -0.3f, 14.0f);
    frame = 0;
    run(260, 0, 0, -0.3f);
    ppm("dusk-open");
    return 0;
}
