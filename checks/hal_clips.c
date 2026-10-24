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
/* one post with a torch on top, `ahead` blocks ahead and `side` blocks to the right of the line of the walk (negative: left), never on it: one light, so its
   glow and the shadows it throws read, and nothing stands in the player's way. A spot that is not dry open ground is nudged along the line until one is.
   Returns how many were set (0 or 1) */
static int far_torches(float x, float z, float yaw, float ahead, float side)
{
    for (int k = 0; k < 12; k++) {
        float d = ahead + (float)((k + 1) / 2) * (k & 1 ? 1.0f : -1.0f);
        int tx = (int)(x + cosf(yaw) * d - sinf(yaw) * side), tz = (int)(z + sinf(yaw) * d + cosf(yaw) * side);
        if (!in_window(tx, tz) || !in_window(tx - 2, tz - 2) || !in_window(tx + 2, tz + 2)) continue;
        int h = height_at(tx, tz), b = get(tx, h, tz);
        if (b == WATER || get(tx, h + 1, tz) != AIR || b == AIR) continue;
        bool clear = true;
        for (int dy = 1; dy <= 3; dy++) if (get(tx, h + dy, tz) != AIR) clear = false;
        if (clear) { set_block(tx, h + 1, tz, LOG); set_block(tx, h + 2, tz, LOG); set_block(tx, h + 3, tz, TORCH); return 1; }
    }
    return 0;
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
/* the shadow set: a bare dead trunk (7 blocks tall) 7 ahead and 2 to the left of (x, z) heading yaw, a fallen log at its foot, two leafy trees behind it; the
   ground around is made level grass and the air above it cleared, so the shadows fall on bare ground */
static void trunk_set(float x, float z, float yaw)
{
    float fx = cosf(yaw), fz = sinf(yaw), rx = -fz, rz = fx;
    int gh = height_at((int)x, (int)z);                            /* a level lawn at the player's ground, 10 blocks wide, 18 long */
    for (int a = -2; a <= 46; a++)
        for (int b = -16; b <= 16; b++) {
            int tx = (int)floorf(x + fx * (float)a * 0.5f + rx * (float)b * 0.5f), tz = (int)floorf(z + fz * (float)a * 0.5f + rz * (float)b * 0.5f);
            if (!in_window(tx, tz)) continue;
            for (int y = gh - 3; y < gh; y++) set_block(tx, y, tz, DIRT);
            set_block(tx, gh, tz, GRASS);
            for (int y = gh + 1; y < gh + 16; y++) if (get(tx, y, tz) != AIR) set_block(tx, y, tz, AIR);
        }
    int tx = (int)floorf(x + fx * 9.0f + rx * -3.0f), tz = (int)floorf(z + fz * 9.0f + rz * -3.0f);
    if (in_window(tx, tz)) {
        int h = height_at(tx, tz);
        for (int i = 1; i <= 7; i++) set_block(tx, h + i, tz, LOG);
        for (int k = 0; k < 3; k++) {                                  /* the fallen log: three blocks across the foot of the trunk */
            int lx = (int)floorf(x + fx * (8.0f + (float)k) + rx * -1.8f), lz = (int)floorf(z + fz * (8.0f + (float)k) + rz * -1.8f);
            if (in_window(lx, lz)) set_block(lx, height_at(lx, lz) + 1, lz, LOG);
        }
        for (int t = 0; t < 2; t++) {
            int ux = (int)floorf(x + fx * (14.0f + 5.0f * (float)t) + rx * (4.0f - 11.0f * (float)t)), uz = (int)floorf(z + fz * (14.0f + 5.0f * (float)t) + rz * (4.0f - 11.0f * (float)t));
            if (!in_window(ux - 2, uz - 2) || !in_window(ux + 2, uz + 2)) continue;
            int uh = height_at(ux, uz);
            for (int i = 1; i <= 4; i++) set_block(ux, uh + i, uz, LOG);
            for (int dx = -2; dx <= 2; dx++) for (int dz = -2; dz <= 2; dz++) for (int dy = 3; dy <= 6; dy++)
                if ((dx * dx + dz * dz + (dy - 5) * (dy - 5) * 2 <= 6) && get(ux + dx, uh + dy, uz + dz) == AIR) set_block(ux + dx, uh + dy, uz + dz, LEAVES);
        }
    }
}
/* the cave of the showreel: a flat approach (open to the sky), a ramp down one block in two, and a chamber 9 wide; a torch on the wall at each side every
   few blocks, none on the walking line. The site is where the land rises most straight ahead, within 30 blocks of (x, z), so the ramp goes under a hill;
   the walk's start (a point on the approach, ground block *ey) and heading come back in *ex, *ez, *ey, *eyaw */
static void cave_set(float x0, float z0, float *ex, float *ez, int *ey, float *eyaw)
{
    float bs = -1e9f, bx = x0, bz = z0, by = 0;
    for (int dx = -30; dx <= 30; dx += 5) for (int dz = -30; dz <= 30; dz += 5) for (int d = 0; d < 4; d++) {
        float a = (float)d * 1.5708f, ax = x0 + (float)dx, az = z0 + (float)dz, sc = 0;
        if (!in_window((int)(ax + cosf(a) * 32 + 8), (int)(az + sinf(a) * 32 + 8)) || !in_window((int)(ax + cosf(a) * 32 - 8), (int)(az + sinf(a) * 32 - 8)) || !in_window((int)(ax - 8), (int)(az - 8)) || !in_window((int)(ax + 8), (int)(az + 8))) continue;
        int h0 = height_at((int)ax, (int)az);
        for (int k = -4; k <= 28; k += 4)
            for (int b = -6; b <= 6; b += 3) {                                  /* no water anywhere near the way in; hill enough over the ramp and the chamber */
                int tx = (int)(ax + cosf(a) * (float)k - sinf(a) * (float)b), tz = (int)(az + sinf(a) * (float)k + cosf(a) * (float)b), h = height_at(tx, tz);
                if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) sc -= 1000;
                if (k >= 8 && b >= -3 && b <= 3) { int cover = h - (h0 - (k > 9 ? 3 : (k - 3) / 2)); sc += (float)(cover > 12 ? 12 : cover) - (cover < 7 ? 40.0f : 0.0f); }
            }
        if (sc > bs) { bs = sc; bx = ax; bz = az; by = a; }
    }
    float x = bx, z = bz, yaw = by;
    float fx = cosf(yaw), fz = sinf(yaw), rx = -fz, rz = fx;
    const float a0 = 0.0f; int gh = height_at((int)x, (int)z);
    for (int k2 = 0; k2 <= 2 * (3 + 6 + 19); k2++) {
        int k = k2 / 2, fy = k < 3 ? gh : k < 9 ? gh - (k - 3) / 2 : gh - 3, hw = k < 9 ? 2 : 4, hh = k < 3 ? 8 : k < 9 ? 3 : 4;
        for (int b2 = -2 * (hw + 1); b2 <= 2 * (hw + 1); b2++) {
            int tx = (int)floorf(x + fx * (a0 + (float)k2 * 0.5f) + rx * (float)b2 * 0.5f), tz = (int)floorf(z + fz * (a0 + (float)k2 * 0.5f) + rz * (float)b2 * 0.5f);
            if (!in_window(tx, tz)) continue;
            bool wall = b2 < -2 * hw || b2 > 2 * hw || k >= 28;
            for (int y = fy - 3; y <= fy; y++) if (get(tx, y, tz) != (k < 3 ? GRASS : STONE) && (k >= 3 || y == fy || get(tx, y, tz) == AIR || get(tx, y, tz) == WATER)) set_block(tx, y, tz, k < 3 ? GRASS : STONE);
            for (int y = fy + 1; y <= fy + hh + (k >= 3 ? 2 : 0); y++) {            /* past the approach: two layers of roof, and walls up to them, where the land is low */
                if (wall || y > fy + hh) { if (k >= 3 && get(tx, y, tz) != STONE) set_block(tx, y, tz, STONE); }       /* sealed: no water or sand from the land round it gets in */
                else if (get(tx, y, tz) != AIR) set_block(tx, y, tz, AIR);
            }
        }
        if (k == 16)
            for (int sd = 1; sd <= 1; sd += 2) {
                float w = (k < 9 ? 2.0f : 3.5f) * (float)sd;
                int tx = (int)floorf(x + fx * (a0 + (float)k) + rx * w), tz = (int)floorf(z + fz * (a0 + (float)k) + rz * w);
                if (in_window(tx, tz)) { set_block(tx, fy + 1, tz, TORCH); if (getenv("CLIPS_SUN")) fprintf(stderr, "torch %d %d %d (start %.1f %.1f yaw %.2f) now %d\n", tx, fy + 1, tz, (double)x, (double)z, (double)yaw, get(tx, fy + 1, tz)); }
            }
    }
    *ex = x + fx * 1.0f; *ez = z + fz * 1.0f; *ey = gh; *eyaw = yaw;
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
    const float hour = vista ? 10.0f : night ? 23.0f : reel ? 6.7f : 8.5f;
    /* no teleport: a moved player outside the made window stands still (the stream is not recentred), so the walk starts where the world put the player */
    float x = P.x, z = P.z, yaw = vista ? 2.356f : 0.6f;
    const bool reel0 = !strcmp(scene, "showreel");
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
    if (reel0) yaw = 1.2f;                                 /* the sun sweeps az 0.4 -> 3.1: facing 1.2, the shadows come toward the lens and rotate across the frame */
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
    float cvx = 0, cvz = 0, cvyaw = 0; int cvy = 0;
    if (reel) { S.motion = 1; trunk_set(x, z, yaw); }
    if (night) { S.motion = 1; P.sel = 7; far_torches(x, z, yaw, 14.0f, -3.6f); }                                  /* the torch in the hand: the game lights the way with it */
    for (int i = 0; i < 300; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = vista; at_hour(hour); input_t in = {0}; runner_step(in); }
    toast_clear();
    if (reel) {
        /* one take, 30 fps, 21.5 s, a steady film: no steering (one clear heading chosen before the take), CALM view (no bob), the eye eased and never steered.
           0-2.5 s Shadows (morning, low sun, a bare trunk in the foreground, a very slow push-in), 2.5-7.5 s Day to night (the camera nearly still while the
           hour sweeps 7.5 -> 19.5, then into dark), 7.5-12 s Torchlight (a walk between two torch posts, torch in hand), 12-15.5 s Far view
           (up to the highest ground, one eased quarter turn, sunrise), 15.5-21.5 s Cave (a cut to the mouth of a cave at noon, a walk down into it past wall torches). CLIPS_LOG=file gets yaw, pitch, x, y, z per frame. */
        cur_slot = -1;                                             /* a take that is not saved: no "DAY 2, GAME SAVED" at the sunrise's day roll */
        FILE *lg = getenv("CLIPS_LOG") ? fopen(getenv("CLIPS_LOG"), "w") : NULL;
        float peakx = x, peakz = z, peaky = 0, sx = 0, sy = 0, sz = 0, syaw = 0, spit = 0, y0 = P.yaw, x0 = P.x, z0 = P.z;
        const float T1 = 12.0f, T2 = 15.5f; const float WALK = 90.0f, CAVEWALK = 80.0f;
        for (int f = 0; f < frames; f++) {
            input_t in = {0}; float t = (float)f / 30.0f;
            if (t < 2.5f) at_hour(6.7f);
            else if (t < 7.5f) { float u = (t - 2.5f) / 5.0f; at_hour(6.7f + u * 12.8f); }                 /* linear: the shadow turns at a steady rate */
            else if (t < 8.5f) at_hour(19.5f + (t - 7.5f) * 3.5f);                                        /* dusk into dark in a second, then night */
            else if (t < T1) at_hour(23.0f);
            else if (t >= T2) at_hour(12.0f);
            else { float h = t < T1 + 0.5f ? 23.0f + (t - T1) * 10.0f : 5.2f + (t - T1 - 0.5f) * 2.2f; if (t >= T1 + 0.5f && h > 10.0f) h = 10.0f; at_hour(h >= 24 ? h - 24 : h); }
            if (f == (int)(7.5f * 30)) { P.sel = 7; int nt = far_torches(P.x, P.z, P.yaw, 9.0f, 3.6f); if (getenv("CLIPS_SUN")) fprintf(stderr, "posts %d\n", nt); }
            if (t < T1) {
                float sp = t < 7.5f ? 0.0f : 127.0f;                                                       /* the push-in is a creep; the night walk a gentle step */
                if (t < 7.5f) { float u = t / 7.5f; P.x = x0 + cosf(y0) * 0.9f * u; P.z = z0 + sinf(y0) * 0.9f * u; P.vx = P.vz = 0; }   /* 0.12 blocks/s */
                else { float r = (t - 7.5f) / 1.2f; if (r > 1) r = 1; in.ly = (int8_t)(WALK * r * r * (3 - 2 * r)); }
                P.yaw = y0; P.pitch = -0.15f;
            }
            if (f == (int)(T1 * 30)) {                         /* find the highest ground in the made window and fly there */
                int bh = 0;
                for (int tx = ox + 6; tx < ox + WIN - 6; tx++)
                    for (int tz = oz + 6; tz < oz + WIN - 6; tz++) { int h = height_at(tx, tz); if (h > bh) { bh = h; peakx = (float)tx + 0.5f; peakz = (float)tz + 0.5f; } }
                peaky = (float)bh + 10.0f; sx = P.x; sy = P.y; sz = P.z; syaw = P.yaw; spit = P.pitch;
            }
            if (t >= T1 && t < T2) {
                float u = (t - T1) / (T2 - T1), e = u * u * u * (u * (u * 6 - 15) + 10);                    /* smootherstep: zero speed and acceleration at both ends */
                float uy = u * 2.0f > 1 ? 1 : u * 2.0f, ux = (u - 0.2f) / 0.8f; if (ux < 0) ux = 0;       /* straight up first (clear of the trees), then over */
                float ky = uy * uy * uy * (uy * (uy * 6 - 15) + 10), k = ux * ux * ux * (ux * (ux * 6 - 15) + 10);
                P.flying = true; P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y;
                P.x = sx + (peakx - sx) * k; P.z = sz + (peakz - sz) * k; P.y = sy + (peaky - sy) * ky;
                P.yaw = syaw + e * 1.3f; P.pitch = spit + (-0.5f - spit) * ky;
            }
            if (f == (int)(T2 * 30)) {                            /* the window has moved with the flight: the cave is made here, in it, and settles unseen for a second */
                cave_set(P.x, P.z, &cvx, &cvz, &cvy, &cvyaw);
                P.flying = false; P.x = cvx; P.z = cvz; P.y = (float)cvy + 1.0f; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; P.yaw = cvyaw; P.pitch = -0.12f;
                for (int i = 0; i < 40; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.yaw = cvyaw; at_hour(12.0f); input_t z0i = {0}; runner_step(z0i); }
            }
            if (t >= T2) { float r = (t - T2) / 0.8f; if (r > 1) r = 1; in.ly = (int8_t)(CAVEWALK * r * r * (3 - 2 * r)); P.yaw = cvyaw; P.pitch = -0.12f; }
            runner_step(in);
            if (getenv("CLIPS_SUN") && f % 30 == 0) fprintf(stderr, "t=%.1f sun %.2f %.2f %.2f az %.2f yaw %.2f\n", (double)t, (double)sun_L[0], (double)sun_L[1], (double)sun_L[2], (double)atan2f(sun_L[2], sun_L[0]), (double)P.yaw);
            if (lg) fprintf(lg, "%d %.5f %.5f %.3f %.3f %.3f\n", f, (double)P.yaw, (double)P.pitch, (double)P.x, (double)P.y, (double)P.z);
            grab();
        }
        if (lg) fclose(lg);
    }
    for (int f = 0; !reel && f < frames; f++) {
        input_t in = {0};
        at_hour(hour);
        if (vista) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = true; P.yaw = yaw + (float)f * 0.0085f; }   /* a slow turn on the spot: 2.5 rad over 8 s */
        else { in.ly = 100; P.yaw = yaw; }                                                  /* forward on the one heading chosen above (no pit, wall or water for 40 blocks), no steering, no sway: a steady film */
        runner_step(in);
        grab();
    }
    fclose(out);
    printf("clips: %s: %d frames, ended at %.1f %.1f %.1f\n", scene, frames, (double)P.x, (double)P.y, (double)P.z);
    return 0;
}
