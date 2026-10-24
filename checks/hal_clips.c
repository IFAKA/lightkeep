/*
 * hal_clips.c - clips of real play for the explainer site (LK_DEV only; hal/clips.sh turns the raw frames into H.264 with ffmpeg).
 *
 * A creative world (seed 4242) is played through the real runner with scripted input: the frames written are what the game presented to the LCD
 * (the whole screen, HUD included), one per game frame at the game's own 30 fps. The clock is held at the scene's hour, as the capture scenes do.
 * usage: build/clips SCENE OUT.raw [FRAMES]      scene: meadow_walk | night_torches | vista_turn;  OUT.raw: 320x240 RGB24 frames
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

#ifndef LK_DEV
#error "hal_clips.c needs an LK_DEV build"
#endif

static uint16_t lcd[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }

static void at_hour(float h)
{
    int set0 = night_start(), L = LK_DAY_LEN;
    if (h >= 6 && h < 19) M.tod = (uint32_t)((h - 6) / 13 * (float)set0);
    else { float n = h >= 19 ? h - 19 : h + 5; M.tod = (uint32_t)(set0 + n / 11 * (float)(L - set0)); }
}
static FILE *out;
static void grab(void)
{
    static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        rgb[i * 3] = (uint8_t)((c >> 11) * 255 / 31); rgb[i * 3 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); rgb[i * 3 + 2] = (uint8_t)((c & 31) * 255 / 31);
    }
    fwrite(rgb, 1, sizeof rgb, out);
}

int main(int argc, char **argv)
{
    const char *scene = argc > 1 ? argv[1] : "meadow_walk";
    out = fopen(argc > 2 ? argv[2] : "clip.raw", "wb");
    int frames = argc > 3 ? atoi(argv[3]) : 240;
    if (!out) return 1;
    const bool vista = !strcmp(scene, "vista_turn"), night = !strcmp(scene, "night_torches");
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);
    M.start = M.season = 1 + SUMMER;
    svc_day = 9056;
    for (int i = 0; i < 10; i++) { input_t in = {0}; runner_step(in); }
    const float hour = vista ? 10.0f : night ? 22.5f : 11.0f;
    /* no teleport: a moved player outside the made window stands still (the stream is not recentred), so the walk starts where the world put the player */
    float x = P.x, z = P.z, yaw = vista ? 2.356f : 0.6f;
    if (!vista) {                                          /* pick the heading whose 40-block line has no pit, cliff or water, so the walk never falls */
        float best = 1e9f, by = yaw;
        for (int a = 0; a < 72; a++) {
            float ya = (float)a * 0.0873f, cost = 0; int prev = height_at((int)x, (int)z);
            for (int k = 1; k <= 40; k++) {
                int tx = (int)(x + cosf(ya) * (float)k), tz = (int)(z + sinf(ya) * (float)k);
                if (!in_window(tx, tz)) { cost += 100; break; }
                int h = height_at(tx, tz), d = h - prev; prev = h;
                if (d < 0) d = -d;
                if (d > 1) cost += (float)d * 10.0f;
                cost += (float)d;
                for (int dy = 1; dy <= 3; dy++) if (get(tx, h + dy, tz) != AIR) cost += 30;   /* a tree or wall in the way */
                if (get(tx, h, tz) != GRASS) cost += 6.0f;                                  /* keep to green ground */
                if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) cost += 50;
            }
            if (cost < best) { best = cost; by = ya; }
        }
        yaw = by;
    }
    if (vista) P.y += 16.0f;
    P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = P.y; P.flying = vista;
    P.yaw = yaw; P.pitch = vista ? -0.45f : -0.08f;
    if (night) {                                           /* two rows of torches along the way, set by the game's own set_block */
        for (int k = 2; k < 40; k += 3) {
            for (int s = -1; s <= 1; s += 2) {
                int tx = (int)(x + cosf(yaw) * (float)k - sinf(yaw) * (float)s * 2.0f), tz = (int)(z + sinf(yaw) * (float)k + cosf(yaw) * (float)s * 2.0f);
                if (in_window(tx, tz)) set_block(tx, height_at(tx, tz), tz, TORCH);
            }
        }
    }
    for (int i = 0; i < 300; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = vista; at_hour(hour); input_t in = {0}; runner_step(in); }
    toast_clear();
    for (int f = 0; f < frames; f++) {
        input_t in = {0};
        at_hour(hour);
        if (vista) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = true; P.yaw = yaw + (float)f * 0.0105f; }   /* a slow turn on the spot: 2.5 rad over 8 s */
        else { in.ly = 127; P.yaw = yaw + (float)sinf((float)f * 0.02f) * 0.12f; }        /* forward, the head swaying a little */
        runner_step(in);
        grab();
    }
    fclose(out);
    printf("clips: %s: %d frames, ended at %.1f %.1f %.1f\n", scene, frames, (double)P.x, (double)P.y, (double)P.z);
    return 0;
}
