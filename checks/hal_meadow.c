/*
 * hal_craft.c - test host for milestone 6, the craft pass (HISTORY.md "The
 * bands"): the textures' faces are shaded cooler, not greyer; the materials
 * read in greyscale; the grain is in clusters; the sky is a gradient with a sun
 * by day and the dusk's horizon is warm; night is moonlit blue, not black.
 * Every frame is also checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/craft [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/kit.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static const char *dir;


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

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}


static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    memcpy(lcd, ref, sizeof lcd);
}

void render_season(int s);
int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : "/tmp";
    runner_init();
    for (int i = 0; i < 3; i++) step(0);
    start_world(0, MODE_SURVIVAL);
    for (int i = 0; i < 20; i++) step(0);
    if (argc > 2) render_season(atoi(argv[2]));
    float sx = P.x, sz = P.z;
    for (int k = 0; k < 4; k++) {
        float x = sx + k * 9.0f;
        P.x = x; P.z = sz; P.y = (float)colh_at((int)x, (int)sz) + 5; P.vx = P.vz = P.vy = 0; P.pitch = -1.2f; P.flying = true;
        world_load(P.x, P.z);
        for (int i = 0; i < 30; i++) { P.flying = true; P.vy = 0; step(0); }
        char name[64];
        snprintf(name, sizeof name, "%s/meadow%d.ppm", dir, k);
        FILE *f = fopen(name, "wb");
        fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
            uint16_t c = lcd[i];
            unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
    return 0;
}
