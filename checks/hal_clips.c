/*
 * hal_clips.c - clips of real play for the explainer site (LK_DEV only; hal/clips.sh turns the raw frames into H.264 with ffmpeg).
 *
 * A creative world (seed 4242) is played through the real runner with scripted input: the frames written are what the game presented to the LCD
 * (the whole screen, HUD included), one per game frame at the game's own 30 fps. The clock is held at the scene's hour, as the capture scenes do.
 * usage: build/clips SCENE OUT.raw [FRAMES [SEED]]   scene: meadow_walk | night_torches | vista_turn | showreel;  OUT.raw: 320x240 RGB24 frames
 * showreel is one take: a morning walk, the hour swept to dusk on the spot, a night walk with a torch in hand and far torches set ahead, a climb to
 * the high ground and a slow turn. Placed torches are real blocks the game lights; nothing is drawn but by the game.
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
/* torches scattered 12-35 blocks ahead and to the sides of (x, z) heading yaw, a fixed pattern, on dry open ground; returns how many were set */
static int far_torches(float x, float z, float yaw, int want)
{
    int n = 0; uint32_t r = 12345u;
    for (int tries = 0; tries < 400 && n < want; tries++) {
        r = r * 1664525u + 1013904223u; float d = 10.0f + (float)((r >> 8) & 1023) / 1023.0f * 25.0f;
        r = r * 1664525u + 1013904223u; float a = yaw + ((float)((r >> 8) & 1023) / 1023.0f - 0.5f) * 0.9f;     /* within about 31 degrees either side: in the view */
        int tx = (int)(x + cosf(a) * d), tz = (int)(z + sinf(a) * d);
        if (!in_window(tx, tz) || !in_window(tx - 2, tz - 2) || !in_window(tx + 2, tz + 2)) continue;
        int h = height_at(tx, tz), b = get(tx, h, tz);
        if (b == WATER || get(tx, h + 1, tz) != AIR || b == AIR) continue;
        bool clear = true;
        for (int dy = 1; dy <= 3; dy++) if (get(tx, h + dy, tz) != AIR) clear = false;
        if (clear) { set_block(tx, h + 1, tz, LOG); set_block(tx, h + 2, tz, LOG); set_block(tx, h + 3, tz, TORCH); n++; }   /* a post with a torch on top: a lamp-post that reads from afar */
    }
    return n;
}
/* the walk steers: of the headings within 1 rad of `want`, the one whose next 9 blocks (and a block to each side) have the fewest steps, trees, walls and
   puddles, and the least turn from `want`; the player's yaw then eases to it, so the walk goes round what is in the way */
static float steer(float cur, float want)
{
    float best = 1e9f, by = cur;
    for (int i = -12; i <= 12; i++) {
        float a = cur + (float)i * 0.08f, cost = fabsf((float)i * 0.08f) * 2.0f + fabsf(sinf((a - want) * 0.5f)) * 14.0f;
        int prev = height_at((int)P.x, (int)P.z);
        for (int k = 1; k <= 9; k++)
            for (int sd = -1; sd <= 1; sd++) {
                float fx = P.x + cosf(a) * (float)k - sinf(a) * (float)sd * 0.8f, fz = P.z + sinf(a) * (float)k + cosf(a) * (float)sd * 0.8f;
                int tx = (int)floorf(fx), tz = (int)floorf(fz);
                if (!in_window(tx, tz)) { cost += 3; continue; }
                int h = height_at(tx, tz), d = h - prev;
                if (sd == 0) prev = h;
                if (d < 0) d = -d;
                if (d > 1) cost += 12.0f * (float)d;
                for (int dy = 1; dy <= 2; dy++) if (get(tx, h + dy, tz) != AIR) cost += 25.0f / (float)k + 4;
                if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) cost += 20;
            }
        if (cost < best) { best = cost; by = a; }
    }
    float d = by - cur; if (d > 0.04f) d = 0.04f; if (d < -0.04f) d = -0.04f;
    return cur + d;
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
    const bool vista = !strcmp(scene, "vista_turn"), night = !strcmp(scene, "night_torches"), reel = !strcmp(scene, "showreel");
    runner_init();
    chosen_seed = argc > 4 ? (uint32_t)atoi(argv[4]) : 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);
    M.start = M.season = 1 + SUMMER;
    svc_day = 9056;
    for (int i = 0; i < 10; i++) { input_t in = {0}; runner_step(in); }
    const float hour = vista ? 10.0f : night ? 23.0f : 8.5f;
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
    if (vista) {                                           /* the highest ground in the made window, seen from a little above, looking over the lower land */
        int bx = (int)x, bz = (int)z, bh = 0;
        for (int tx = ox + 6; tx < ox + WIN - 6; tx++)
            for (int tz = oz + 6; tz < oz + WIN - 6; tz++) { int h = height_at(tx, tz); if (h > bh) { bh = h; bx = tx; bz = tz; } }
        x = P.x = (float)bx + 0.5f; z = P.z = (float)bz + 0.5f; P.y = (float)bh + 10.0f;
        float cx = (float)(ox + WIN / 2) - x, cz = (float)(oz + WIN / 2) - z;     /* face the middle of the window: the most land ahead */
        yaw = atan2f(cz, cx) - 0.6f;
    }
    P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = P.y; P.flying = vista;
    P.yaw = yaw; P.pitch = vista ? -0.5f : -0.08f;
    if (night) { P.sel = 7; far_torches(x, z, yaw, 14); }                                  /* the torch in the hand: the game lights the way with it */
    for (int i = 0; i < 300; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = vista; at_hour(hour); input_t in = {0}; runner_step(in); }
    toast_clear();
    if (reel) {
        /* one take, 30 fps: 0-7 s walk (morning), 7-13 s stand while the hour sweeps 8.5 -> 19.5, 13-19 s night walk, torch in hand, 19-24 s climb + turn */
        cur_slot = -1;                                             /* a take that is not saved: no "DAY 2, GAME SAVED" at the sunrise's day roll */
        float want = yaw, peakx = x, peakz = z, peaky = 0, sx = 0, sy = 0, sz = 0, syaw = 0, spit = 0;
        for (int f = 0; f < frames; f++) {
            input_t in = {0}; float t = (float)f / 30.0f;
            if (t < 7) at_hour(8.5f);
            else if (t < 13) { float u = (t - 7) / 6; u = u * u * (3 - 2 * u); at_hour(8.5f + u * 11.0f); }
            else if (t < 14) at_hour(19.5f + (t - 13) * 3.5f);      /* dusk into dark in a second, then night */
            else if (t < 19) at_hour(23.0f);
            else { float h = t < 19.6f ? 23.0f + (t - 19) * 10.0f : 5.2f + (t - 19.6f) * 1.6f; if (t >= 19.6f && h > 10.0f) h = 10.0f; at_hour(h >= 24 ? h - 24 : h); }   /* the night ends in a sunrise as the camera climbs */
            if (f == 13 * 30) { P.sel = 7; want = P.yaw; far_torches(P.x, P.z, P.yaw, 14); }
            if (t < 7 || (t >= 13 && t < 19)) { in.ly = 127; P.yaw = steer(P.yaw, want); }
            else if (t < 13) { P.vx = P.vz = 0; P.yaw += 0.004f; P.pitch = -0.08f - 0.14f * sinf((t - 7) / 6 * 3.14159f); }
            if (f == 19 * 30) {                                   /* find the highest ground in the made window and fly there */
                int bh = 0;
                for (int tx = ox + 6; tx < ox + WIN - 6; tx++)
                    for (int tz = oz + 6; tz < oz + WIN - 6; tz++) { int h = height_at(tx, tz); if (h > bh) { bh = h; peakx = (float)tx + 0.5f; peakz = (float)tz + 0.5f; } }
                peaky = (float)bh + 10.0f; sx = P.x; sy = P.y; sz = P.z; syaw = P.yaw; spit = P.pitch;
            }
            if (t >= 19) {
                float u = (t - 19) / 5.0f, e = u * u * (3 - 2 * u);
                float uy = u * 2.2f > 1 ? 1 : u * 2.2f, ux = (u - 0.25f) / 0.75f; if (ux < 0) ux = 0;       /* straight up first (clear of the trees), then over */
                float ky = uy * uy * (3 - 2 * uy), k = ux * ux * (3 - 2 * ux);
                P.flying = true; P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y;
                P.x = sx + (peakx - sx) * k; P.z = sz + (peakz - sz) * k; P.y = sy + (peaky - sy) * ky;
                P.yaw = syaw + e * 3.0f; P.pitch = spit + (-0.5f - spit) * ky;
            }
            runner_step(in);
            grab();
        }
    }
    for (int f = 0; !reel && f < frames; f++) {
        input_t in = {0};
        at_hour(hour);
        if (vista) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = true; P.yaw = yaw + (float)f * 0.0085f; }   /* a slow turn on the spot: 2.5 rad over 8 s */
        else { in.ly = 127; P.yaw = yaw + (float)sinf((float)f * 0.02f) * 0.12f; }        /* forward, the head swaying a little */
        runner_step(in);
        grab();
    }
    fclose(out);
    printf("clips: %s: %d frames, ended at %.1f %.1f %.1f\n", scene, frames, (double)P.x, (double)P.y, (double)P.z);
    return 0;
}
