/*
 * hal_clips.c - clips of real play for the explainer site (LK_DEV only; checks/clips.sh turns the raw frames into H.264 with ffmpeg).
 *
 * A creative world (seed 4242) is played through the real runner with scripted input: the frames written are what the game presented to the LCD
 * (the whole screen, HUD included), one per game frame at the game's own 30 fps. The clock is held at the scene's hour, as the capture scenes do.
 * usage: build/clips SCENE OUT.raw [FRAMES [SEED]]   scene: meadow_walk | night_torches | vista_turn | showreel | showreel_oneshot | build_town [FRAMES SEED] | defend_night [FRAMES SEED NIGHT] | wildlife [FRAMES SEED ZONE] | title | raft [FRAMES SEED] | fish | hunter_night | craft;  OUT.raw: 320x240 RGB24 frames
 * showreel is one take: a morning walk, the hour swept to dusk on the spot, a night walk with a torch in hand and far torches set ahead,
 * a rain night with two bolts, the northern lights, the high ground at sunrise and a cave. Placed torches are real blocks the game lights; nothing is drawn but by the game.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

#ifndef LK_DEV
#error "hal_clips.c needs an LK_DEV build"
#endif

static uint16_t lcd[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
/* the game's sound of the last step, written beside each grabbed frame when CLIPS_AUDIO names a file (effects only: the music is turned off) */
static int16_t snd_last[AUDIO_PER_FRAME]; static FILE *snd_out;
static int16_t snd_buf[3000][AUDIO_PER_FRAME];
void hal_audio(const int16_t *s, int n) { memset(snd_last, 0, sizeof snd_last); memcpy(snd_last, s, (size_t)(n < AUDIO_PER_FRAME ? n : AUDIO_PER_FRAME) * 2); }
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
static bool cave_dry;                                         /* the flow take: only a site well above the sea (a low one floods) */
static void cave_set(float x0, float z0, float *ex, float *ez, int *ey, float *eyaw)
{
    float bs = -1e9f, bx = x0, bz = z0, by = 0;
    for (int dx = -30; dx <= 30; dx += 5) for (int dz = -30; dz <= 30; dz += 5) for (int d = 0; d < 4; d++) {
        float a = (float)d * 1.5708f, ax = x0 + (float)dx, az = z0 + (float)dz, sc = 0;
        if (cave_dry) { if (!in_window((int)(ax + cosf(a) * 30 + 4), (int)(az + sinf(a) * 30 + 4)) || !in_window((int)(ax + cosf(a) * 30 - 4), (int)(az + sinf(a) * 30 - 4)) || !in_window((int)(ax - 4), (int)(az - 4)) || !in_window((int)(ax + 4), (int)(az + 4))) continue; }
        else if (!in_window((int)(ax + cosf(a) * 32 + 8), (int)(az + sinf(a) * 32 + 8)) || !in_window((int)(ax + cosf(a) * 32 - 8), (int)(az + sinf(a) * 32 - 8)) || !in_window((int)(ax - 8), (int)(az - 8)) || !in_window((int)(ax + 8), (int)(az + 8))) continue;
        int h0 = height_at((int)ax, (int)az);
        if (cave_dry && h0 < SEA + 1) continue;
        for (int k = -4; k <= 28; k += 4)
            for (int b = -6; b <= 6; b += 3) {                                  /* no water anywhere near the way in; hill enough over the ramp and the chamber */
                int tx = (int)(ax + cosf(a) * (float)k - sinf(a) * (float)b), tz = (int)(az + sinf(a) * (float)k + cosf(a) * (float)b), h = height_at(tx, tz);
                if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) sc -= 1000;
                if (k >= 8 && b >= -3 && b <= 3) { int cover = h - (h0 - (k > 9 ? 3 : (k - 3) / 2)); sc += (float)(cover > 12 ? 12 : cover) - (cover < 7 ? 40.0f : 0.0f); }
            }
        if (sc > bs) { bs = sc; bx = ax; bz = az; by = a; }
    }
    if (getenv("CLIPS_SUN")) fprintf(stderr, "cave site score %.0f at %.0f %.0f\n", (double)bs, (double)bx, (double)bz);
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
    if (snd_out) fwrite(snd_last, 2, AUDIO_PER_FRAME, snd_out);
    S.music = 0;
}
/* ---- scenes of the public page's story: build_town, defend_night, wildlife, title (additive: they share grab() and nothing else of the scenes above) ---- */
static float lerp_ang(float a, float b, float k) { float d = b - a; while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f; return a + d * k; }
/* the eye turns as a hand does: it speeds up, slows down and overshoots a hair (a spring a little under critical damping; k sets how quick); k 1: at once */
static float av_yaw, av_pitch;
static void aim_to(float x, float y, float z, float k)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f);
    float ey = atan2f(dz, dx) - P.yaw, ep = atan2f(dy, sqrtf(dx * dx + dz * dz)) - P.pitch;
    while (ey > 3.14159f) ey -= 6.28318f;
    while (ey < -3.14159f) ey += 6.28318f;
    if (k >= 1.0f) { P.yaw += ey; P.pitch += ep; av_yaw = av_pitch = 0; return; }
    float w = k * 1.6f; if (w > 0.6f) w = 0.6f;
    float den = 1.0f + 1.7f * w + w * w;
    av_yaw = (av_yaw + w * w * ey) / den; av_pitch = (av_pitch + w * w * ep) / den;
    P.yaw += av_yaw; P.pitch += av_pitch;
}
static float aim_off(float x, float y, float z)      /* how far the eye is from a point, rad */
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f);
    float ey = atan2f(dz, dx) - P.yaw; while (ey > 3.14159f) ey -= 6.28318f; while (ey < -3.14159f) ey += 6.28318f;
    return fabsf(ey) + fabsf(atan2f(dy, sqrtf(dx * dx + dz * dz)) - P.pitch);
}
static void fly_hold(void) { P.flying = true; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; }

/* build_town: a 4x4 hut raised with the game's own placing (the L button on the face the cross-hair is on, one block a press), the eye flying round it:
   the south wall (a door gap), the east, north and west walls two high, then from above the ring of the roof, a torch on the floor, the roof's middle.
   A block the press did not land (the cross-hair on a face it did not mean) is counted and set by hand; the count goes to stderr. */
static float bt_tx, bt_ty, bt_tz; static int bt_hand, bt_n;
static void bt_frame(bool press)
{
    input_t in = {0};
    if (press) { in.held = BTN_L; in.pressed = BTN_L; }
    static float vx, vy, vz; const float w = 0.2f, den = 1.0f + 2.0f * w + w * w;
    vx = (vx + w * w * (bt_tx - P.x)) / den; vy = (vy + w * w * (bt_ty - P.y)) / den; vz = (vz + w * w * (bt_tz - P.z)) / den;
    P.x += vx; P.y += vy; P.z += vz;
    fly_hold();
    runner_step(in); grab();
}
static void bt_move(float x, float y, float z, int n, float cx, float cy, float cz)   /* fly there in n frames, the eye on (cx, cy, cz) */
{
    bt_tx = x; bt_ty = y; bt_tz = z;
    for (int i = 0; i < n; i++) { aim_to(cx, cy, cz, 0.15f); bt_frame(false); }
}
static void bt_put(int sel, int cx, int cy, int cz, int sx, int sy, int sz)     /* block in the held slot at (cx, cy, cz), its face against (sx, sy, sz) */
{
    float fx = ((float)cx + (float)sx) * 0.5f + 0.5f, fy = ((float)cy + (float)sy) * 0.5f + 0.5f, fz = ((float)cz + (float)sz) * 0.5f + 0.5f;
    P.sel = sel;
    for (int i = 0; i < 12 && aim_off(fx, fy, fz) > 0.05f; i++) { aim_to(fx, fy, fz, 0.3f); bt_frame(false); }
    aim_to(fx, fy, fz, 1.0f); bt_frame(false);                                     /* (the pick reads the view of the last frame drawn: the aim must stand one frame before the press) */
    aim_to(fx, fy, fz, 1.0f);
    if (getenv("CLIPS_SUN")) { hit_t h; pick(5.0f, &h); fprintf(stderr, "press at %d %d %d: hit %d (%d %d %d) side %d\n", cx, cy, cz, h.b, h.x, h.y, h.z, h.side); }
    bt_frame(true);
    bt_n++;
    if (get(cx, cy, cz) == AIR) { set_block(cx, cy, cz, P.inv[sel].id); bt_hand++; if (getenv("CLIPS_SUN")) fprintf(stderr, "by hand: %d %d %d (support %d %d %d)\n", cx, cy, cz, sx, sy, sz); }
}
static int scene_build_town(int frames, uint32_t seed)
{
    runner_init(); chosen_seed = seed;
    start_world(1, MODE_CREATIVE); toast_clear(); climate_hold(0, -1);
    M.start = M.season = 1 + SUMMER; svc_day = 9056; S.motion = 1;
    for (int i = 0; i < 10; i++) { input_t in = {0}; runner_step(in); }
    memset(P.inv, 0, sizeof P.inv);
    P.inv[0] = (slot_t){PLANKS, 64, 0}; P.inv[1] = (slot_t){COBBLE, 64, 0}; P.inv[2] = (slot_t){TORCH, 64, 0};
    int hx = (int)floorf(P.x) + 6, hz = (int)floorf(P.z) - 2, gh = height_at((int)P.x, (int)P.z);
    for (int dx = -9; dx <= 12; dx++) for (int dz = -9; dz <= 12; dz++) {      /* a level lawn, the air above it clear */
        int x = hx + dx, z = hz + dz; if (!in_window(x, z)) continue;
        for (int y = gh - 3; y < gh; y++) set_block(x, y, z, DIRT);
        set_block(x, gh, z, GRASS);
        for (int y = gh + 1; y < gh + 14; y++) if (get(x, y, z) != AIR) set_block(x, y, z, AIR);
    }
    static const int fl[10][2] = {{-3,-4},{-2,-3},{6,-4},{7,-2},{-4,1},{8,4},{5,7},{-2,6},{9,0},{-5,-2}};
    for (int i = 0; i < 10; i++) set_block(hx + fl[i][0], gh + 1, hz + fl[i][1], (uint8_t)(FLOWER_R + (i & 3)));
    for (int i = 0; i < 4; i++) {
        static const int at[4][2] = {{-4,3},{8,1},{6,6},{-3,-2}};
        mob_t *m = &mobs[i]; memset(m, 0, sizeof *m); m->type = i & 1 ? MOB_BUNNY : MOB_BOAR; m->gene = (uint8_t)(150 + i * 20); m->hp = 40; m->home = (uint8_t)kind_home(hx + at[i][0], hz + at[i][1]); m->pad0 = 64; m->pad2 = 127;
        m->x = (float)(hx + at[i][0]) + 0.5f; m->z = (float)(hz + at[i][1]) + 0.5f; m->y = (float)gh + 1.0f;
    }
    float cx = (float)hx + 2.0f, cz = (float)hz + 2.0f, cy = (float)gh + 2.0f, feet = (float)gh + 1.0f;
    P.x = (float)hx + 2.0f; P.z = (float)hz - 9.0f; P.y = feet + 1.4f; P.yaw = atan2f(cz - P.z, cx - P.x); P.pitch = -0.3f; fly_hold();
    for (int i = 0; i < 60; i++) { at_hour(15.0f); fly_hold(); P.x = (float)hx + 2.0f; P.z = (float)hz - 9.0f; input_t in = {0}; runner_step(in); }
    toast_clear();
    int n0 = 0;
    #define HOUR() at_hour(getenv("CLIPS_HOUR") ? (float)atof(getenv("CLIPS_HOUR")) : 15.0f)
    /* start wide, the lawn empty, then in to the south side */
    HOUR(); bt_tx = P.x; bt_ty = P.y; bt_tz = P.z; for (int i = 0; i < 4; i++) { HOUR(); aim_to(cx, cy - 0.6f, cz, 0.2f); bt_frame(false); }
    struct { float px, pz; int u0, v0, du, dv, n; } side[4] = {
        {(float)hx + 2.0f, (float)hz - 3.0f, 0, 0, 1, 0, 4},                       /* south: the door gap at u = 1 */
        {(float)hx + 7.0f, (float)hz + 2.0f, 3, 1, 0, 1, 3},                       /* east */
        {(float)hx + 2.0f, (float)hz + 7.0f, 2, 3, -1, 0, 3},                      /* north (from the east corner to the west) */
        {(float)hx - 3.0f, (float)hz + 2.0f, 0, 2, 0, -1, 2}                       /* west (v = 2, 1) */
    };
    for (int s = 0; s < 4; s++) {
        HOUR(); bt_move(side[s].px, feet + 0.8f, side[s].pz, s ? 12 : 22, cx, cy, cz);
        for (int l = 1; l <= 2; l++)
            for (int k = 0; k < side[s].n; k++) {
                int u = side[s].u0 + side[s].du * k, v = side[s].v0 + side[s].dv * k;
                if (s == 0 && u == 1) continue;                                     /* the door */
                HOUR(); bt_put(0, hx + u, gh + l, hz + v, hx + u, gh + l - 1, hz + v);
            }
    }
    HOUR(); bt_move(cx, (float)gh + 3.2f, cz, 12, cx, (float)gh + 1.0f, cz + 0.01f);   /* over the middle, low, looking down at the floor */
    HOUR(); bt_put(2, hx + 1, gh + 1, hz + 1, hx + 1, gh, hz + 1);                  /* the torch, on the floor inside, behind the door */
    HOUR(); bt_move(cx, (float)gh + 5.0f, cz, 12, cx, (float)gh + 3.0f, cz + 0.01f);   /* up a little, looking down at the walls' tops */
    static const int ring[12][3] = {{0,0,-1},{1,0,0},{2,0,-1},{3,0,-1},{3,1,-1},{3,2,-1},{3,3,-1},{2,3,-1},{1,3,-1},{0,3,-1},{0,2,-1},{0,1,-1}};
    for (int i = 0; i < 12; i++) {                                                  /* the ring of the roof: on the wall below, over the door on its neighbour */
        int u = ring[i][0], v = ring[i][1];
        HOUR();
        if (ring[i][2] == 0) bt_put(1, hx + u, gh + 3, hz + v, hx + u - 1, gh + 3, hz + v);
        else bt_put(1, hx + u, gh + 3, hz + v, hx + u, gh + 2, hz + v);
    }
    static const int mid[4][4] = {{1,1,0,1},{2,1,3,1},{1,2,0,2},{2,2,3,2}};
    for (int i = 0; i < 4; i++) { HOUR(); bt_put(1, hx + mid[i][0], gh + 3, hz + mid[i][1], hx + mid[i][2], gh + 3, hz + mid[i][3]); }
    /* pull back: out and round to a three-quarter view of the finished hut, the door toward the lens */
    for (int f = 0; f < frames; f++) {
        float u = (float)f / (float)(frames - 20); if (u > 1) u = 1;
        float e = u * u * (3 - 2 * u), a = -1.5708f + 0.7f * e, r = 2.6f + 6.4f * e;   /* from the south, a third of a quarter turn east */
        HOUR(); bt_tx = cx + cosf(a) * r; bt_tz = cz + sinf(a) * r; bt_ty = (float)gh + 1.6f + 2.2f * e;
        aim_to(cx, cy + 0.4f, cz, 0.15f);
        bt_frame(false);
        n0++;
    }
    fprintf(stderr, "build_town: %d blocks pressed, %d set by hand\n", bt_n, bt_hand);
    fclose(out);
    printf("clips: build_town: seed %u, house at %d,%d ground %d\n", seed, hx, hz, gh);
    return 0;
}

/* a frame ring: the last RING_N frames kept, so a clip can open on what led to the moment found (the run is the game's own, not replayed) */
#define RING_N 90
static uint8_t *ring; static int rh, rn;
static void to_rgb(uint8_t *rgb)
{
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        rgb[i * 3] = (uint8_t)((c >> 11) * 255 / 31); rgb[i * 3 + 1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); rgb[i * 3 + 2] = (uint8_t)((c & 31) * 255 / 31);
    }
}
static void ring_push(void) { if (!ring) ring = malloc((size_t)RING_N * SCREEN_W * SCREEN_H * 3); to_rgb(ring + (size_t)rh * SCREEN_W * SCREEN_H * 3); rh = (rh + 1) % RING_N; if (rn < RING_N) rn++; }
static void ring_flush(int pre)                      /* write the last `pre` frames, oldest first */
{
    if (pre > rn) pre = rn;
    for (int i = pre; i > 0; i--) fwrite(ring + (size_t)((rh - i + 2 * RING_N) % RING_N) * SCREEN_W * SCREEN_H * 3, 1, (size_t)SCREEN_W * SCREEN_H * 3, out);
}
static bool seen_from_eye(float x, float y, float z, float maxd, float cone)  /* a point ahead of the eye (within cone rad of the heading), in the open, within maxd */
{
    float ex = P.x, ey = P.y + 1.6f, ez = P.z, dx = x - ex, dy = y - ey, dz = z - ez, d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d > maxd || d < 0.5f) return false;
    float a = atan2f(dz, dx) - P.yaw; while (a > 3.14159f) a -= 6.28318f; while (a < -3.14159f) a += 6.28318f;
    return fabsf(a) < cone && ray_free(ex, ey, ez, dx / d, dy / d, dz / d, d) >= d - 0.6f;
}

/* defend_night: the dev camp (a plot of 8 ripe crops, a torch at the house; dev.c) in real survival at the dusk of night N, a torch on a post at each of the camp's 8
   ways in (what build/loop calls the light policy), the player standing at the plot. The game's own spawn and siege run; the eye turns slowly to the nearest hunter in
   sight. The clip opens 3 s before the first hunter comes within 14 blocks in the open ahead and runs 7 s from there. Nothing is placed but the torches. */
static int scene_defend(int frames, uint32_t seed, int night)
{
    char sb[16]; snprintf(sb, sizeof sb, "%u", seed); setenv("LK_DEV_SEED", sb, 1);
    snprintf(sb, sizeof sb, "%d", night); setenv("LK_DEV_NIGHT", sb, 1); setenv("LK_DEV_FOOD", "rich", 1);
    svc_day = 9000 + 31u * seed % 29;
    runner_init(); start_world(1, MODE_SURVIVAL); toast_clear();
    S.nights = NIGHTS_NORMAL; S.motion = 1; wave_hold = -1; wild_rest = true; climate_hold(0, 0); trail_begin(1, MODE_SURVIVAL);
    int hx = ffloor(P.x), hz = ffloor(P.z);
    M.tod = (uint32_t)night_start();
    for (int f = 0; f < 12; f++) { input_t in = {0}; P.hp = 20; P.food = 20; runner_step(in); }
    int lit = 0; float mx = 0, mz = 0;
    for (int w = 0; w < 8; w++) {   /* a ring of 8 torches 6 blocks out (dark camps were cut, PLAN 19) */
        int x = hx + (int)lroundf(6.0f * cosf((float)w * 0.785f)), z = hz + (int)lroundf(6.0f * sinf((float)w * 0.785f));
        int y0 = height_at(x, z) + 1; set_block(x, y0, z, TORCH); lit++; mx += (float)x; mz += (float)z;
    }
    float px = lit ? mx / (float)lit : (float)hx + 8.0f, pz = lit ? mz / (float)lit : (float)hz;
    float ty = 0;
    P.sel = 0;
    int rec = -1, total = 0, dmin = 99, bites = 0, hunters_seen = 0;
    float yaw = 0.0f;
    for (int f = 0; f < 11 * (LK_DAY_LEN / 24) && (rec < 0 || total < 210); f++) {
        input_t in = {0};
        P.x = px; P.z = pz; P.y = (float)height_at((int)px, (int)pz) + 1.0f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.fall_top = P.y; P.pitch = -0.04f;
        float bd = 1e9f, bx = 0, bz = 0; int near_hunter = 0;
        for (int i = 0; i < MAX_MOBS; i++) {
            mob_t *m = &mobs[i];
            if (!m->type || m->pet || m->type != MOB_FOX) continue;
            float d = hypotf(m->x - P.x, m->z - P.z);
            if (d < bd && d < 30.0f) { bd = d; bx = m->x; bz = m->z; }
            if (d < 14.0f && seen_from_eye(m->x, m->y + 0.4f, m->z, 14.0f, 0.55f)) near_hunter = 1;
        }
        if (getenv("CLIPS_SUN") && rec >= 0 && f % 15 == 0) for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && !mobs[i].pet) fprintf(stderr, "t+%.1fs hunter %d: %.1f blocks, raider %s phase %d, flee %d\n", (double)(f - rec) / 30.0, i, (double)hypotf(mobs[i].x - P.x, mobs[i].z - P.z), mobs[i].pad3 ? "yes" : "no", mobs[i].pad3 >> 4 & 3, mobs[i].flee);
        if (bd < 1e8f) yaw = lerp_ang(yaw, atan2f(bz - P.z, bx - P.x), 0.03f);
        P.yaw = yaw;
        runner_step(in);
        ring_push();
        if (rec < 0 && near_hunter && f > 90) { rec = f; ring_flush(90); total = 90; fprintf(stderr, "defend_night: hunter in sight at frame %d (%.0f%% of the night), %d torches\n", f, 100.0 * f / (11.0 * (LK_DAY_LEN / 24)), lit); }
        else if (rec >= 0) { fwrite(ring + (size_t)((rh - 1 + RING_N) % RING_N) * SCREEN_W * SCREEN_H * 3, 1, (size_t)SCREEN_W * SCREEN_H * 3, out); total++; if (bd < dmin) dmin = (int)bd; }
        (void)bites; (void)hunters_seen; (void)ty; (void)frames;
    }
    fprintf(stderr, "defend_night: %s, %d frames, nearest hunter %d blocks\n", rec >= 0 ? "recorded" : "NO HUNTER IN SIGHT", total, dmin);
    fclose(out);
    return rec >= 0 ? 0 : 3;
}

/* wildlife: a spring morning in survival, the game's own wild life (no staging), one steady heading chosen so the walk never falls, a slow walk with the eye level.
   The clip opens 2 s before the first wild grazer is in sight within 24 blocks ahead and runs 5 s from there (the walker slows to a stop as it sees one). */
static int scene_wildlife(int frames, uint32_t seed, int zone)
{
    svc_day = 9000 + 31u * seed % 29;
    runner_init(); chosen_seed = seed;
    start_world(1, MODE_SURVIVAL); toast_clear();
    S.nights = NIGHTS_NORMAL; S.motion = 1; wave_hold = -1; wild_rest = false; climate_hold(-1, -1);
    M.start = M.season = 1 + SPRING;
    cur_slot = -1;
    for (int i = 0; i < 10; i++) { input_t in = {0}; runner_step(in); }
    if (zone >= 0) {                                       /* as build/walk: the nearest dry land of climate zone `zone`, the world loaded there */
        int x0 = ffloor(P.x), z0 = ffloor(P.z), lx = -1, lz = 0;
        for (int r = 0; r < 3000 && lx < 0; r += 24)
            for (int a = 0; a < 32 && lx < 0; a++) {
                int x = x0 + (int)((float)r * cosf((float)a * 0.19635f)), zz = z0 + (int)((float)r * sinf((float)a * 0.19635f));
                if (climate_zone(x, zz) == zone && height_at(x, zz) > SEA + 1) { lx = x; lz = zz; }
            }
        if (lx < 0) { fprintf(stderr, "wildlife: no land of zone %d\n", zone); return 4; }
        world_load((float)lx + 0.5f, (float)lz + 0.5f);
        P.x = (float)lx + 0.5f; P.z = (float)lz + 0.5f; P.y = (float)height_at(lx, lz) + 1.0f; P.vx = P.vz = P.vy = 0; P.fall_top = P.y;
        for (int i = 0; i < 30; i++) { input_t in = {0}; runner_step(in); }
    }
    float x = P.x, z = P.z, best = 1e9f, yaw = 0;
    for (int a = 0; a < 72; a++) {
        float ya = (float)a * 0.0873f, cost = 0; int prev = height_at((int)x, (int)z);
        for (int k = 1; k <= 120; k++) {
            int tx = (int)(x + cosf(ya) * (float)k), tz = (int)(z + sinf(ya) * (float)k);
            if (!in_window(tx, tz)) { cost += 100; break; }
            int h = height_at(tx, tz), d = h - prev; prev = h;
            if (d < 0) d = -d;
            if (d > 1) cost += (float)d * 10.0f;
            for (int dy = 1; dy <= 3; dy++) if (get(tx, h + dy, tz) != AIR) cost += 12;
            if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) cost += 50;
        }
        if (cost < best) { best = cost; yaw = ya; }
    }
    P.vx = P.vz = P.vy = 0; P.yaw = yaw; P.pitch = -0.05f;
    for (int i = 0; i < 120; i++) { at_hour(7.0f); P.hp = 20; P.food = 20; input_t in = {0}; runner_step(in); }
    toast_clear();
    int rec = -1, total = 0, kinds = 0, vis_frames = 0; uint32_t kseen = 0; float cyaw = yaw, wtgt = yaw; const int wl_frames = getenv("CLIPS_N") ? atoi(getenv("CLIPS_N")) : 210; const float wl_d = getenv("CLIPS_D") ? (float)atof(getenv("CLIPS_D")) : 8.0f;
    for (int f = 0; f < 3600 && (rec < 0 || total < wl_frames); f++) {
        input_t in = {0};
        at_hour(7.0f + (float)f / 3600.0f); P.hp = 20; P.food = 20; in.ly = (int8_t)(rec < 0 ? 70 : 70 * (1.0f - (float)(f - rec) / 45.0f > 0 ? 1.0f - (float)(f - rec) / 45.0f : 0)); if (f % 20 == 0) wtgt = steer(cyaw, yaw); cyaw += (wtgt - cyaw) * 0.08f; P.yaw = cyaw; P.pitch = -0.05f;   /* re-aim every 2/3 s and ease: no sideways shake */
        runner_step(in);
        ring_push();
        bool see = false;
        for (int i = 0; i < MAX_MOBS; i++) {
            mob_t *m = &mobs[i];
            if (!m->type || m->pet || m->type == MOB_FOX) continue;
            if (seen_from_eye(m->x, m->y + 0.4f, m->z, wl_d, 0.3f)) { see = true; if (rec >= 0) { kseen |= 1u << (m->type & 15); vis_frames++; } }
        }
        if (rec < 0 && see && f > 60) { rec = f; ring_flush(60); total = 60; fprintf(stderr, "wildlife: first grazer in sight at frame %d\n", f); }
        else if (rec >= 0) { fwrite(ring + (size_t)((rh - 1 + RING_N) % RING_N) * SCREEN_W * SCREEN_H * 3, 1, (size_t)SCREEN_W * SCREEN_H * 3, out); total++; }
    }
    for (int k = 0; k < 16; k++) kinds += (kseen >> k) & 1;
    fprintf(stderr, "wildlife: %s, %d frames, %d with a grazer within 13 blocks in view, mob types seen mask %x (2 boar, 3 bunny)\n", rec >= 0 ? "recorded" : "NOTHING IN SIGHT", total, vis_frames, kseen);
    (void)frames; (void)kinds;
    fclose(out);
    return rec >= 0 ? 0 : 3;
}

/* title: the game's own title screen as it opens (title.c films the world behind the menu), no input */
static float sm(float u) { if (u < 0) u = 0; if (u > 1) u = 1; return u * u * u * (u * (u * 6 - 15) + 10); }

static int scene_title(int frames)
{
    runner_init();
    for (int i = 0; i < 6; i++) { input_t in = {0}; runner_step(in); }
    for (int f = 0; f < frames; f++) { input_t in = {0}; runner_step(in); grab(); }
    fclose(out);
    return 0;
}

/* card: one frame of the game's own lettering for the trailer: LINE1 in the logo's block letters (the largest size
   that fits), LINE2 under it in the plain font, on magenta (keyed out) or black. build/clips card OUT.raw Y LINE1 [LINE2] [black] */
void kit_logo_tones(uint16_t t[3]);                 /* kit.c (kit.h poisons the ui_* calls this card uses) */
static int scene_card(int y, const char *a, const char *b, bool black)
{
    ui_init(); ui_set_clip((rect_t){0, 0, SCREEN_W, SCREEN_H});
    ui_fill(lcd, 0, 0, SCREEN_W, SCREEN_H, black ? 0 : RGB565(255, 0, 255));
    uint16_t t[3]; kit_logo_tones(t);
    int sc = 5; while (sc > 1 && ui_text_w(a, sc) + sc > SCREEN_W - 16) sc--;
    int tw = ui_text_w(a, sc) + sc * 3 / 4;
    ui_text_3d(lcd, (SCREEN_W - tw) / 2, y, a, sc, t[0], t[1], t[2]);
    if (b && *b) { int s2 = ui_text_w(b, 2) <= SCREEN_W - 16 ? 2 : 1; ui_text(lcd, (SCREEN_W - ui_text_w(b, s2)) / 2, y + 7 * sc + 6, b, t[0], s2); }
    grab(); fclose(out);
    return 0;
}


/* ---- trailer scenes: raft, fish, hunter_night, craft (the player's own input through runner_step; the world around is dug flat only where the scene needs it) ---- */
static float sm(float u);
static int lk_sx, lk_sz, lk_gy;
static void plant_tree(int x, int z, int h)
{
    for (int k = 0; k < h; k++) set_block(x, lk_gy + k, z, LOG);
    for (int dy = h - 3; dy <= h; dy++) {
        int r = dy >= h - 1 ? 1 : 2;
        for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++)
            if ((dx || dz || dy >= h - 1) && !(r == 2 && abs(dx) == 2 && abs(dz) == 2)) set_block(x + dx, lk_gy + dy, z + dz, LEAVES);
    }
}
/* a lake of radius R (water 3 deep, a sand rim) in a flat meadow of radius F round (sx, sz), a few trees on the far bank */
static void lake_dig(int R, int F, int ntrees)
{
    int sx = lk_sx, sz = lk_sz, gy = lk_gy;
    for (int dz = -F; dz <= F; dz++) for (int dx = -F; dx <= F; dx++) {
        int d2 = dx * dx + dz * dz; if (d2 > F * F) continue;
        int x = sx + dx, z = sz + dz;
        for (int y = gy - 9; y < gy - 1; y++) set_block(x, y, z, DIRT);
        set_block(x, gy - 1, z, R > 0 && d2 <= (R + 1) * (R + 1) ? SAND : GRASS);
        for (int y = gy; y < gy + 14 && y < WH; y++) set_block(x, y, z, AIR);
        if (R > 0 && d2 <= R * R) for (int k = 1; k <= 3; k++) set_block(x, gy - k, z, WATER);
    }
    uint32_t h = 12345;
    for (int i = 0; i < ntrees; i++) {
        h = h * 1664525u + 1013904223u; float a = (float)(h >> 8 & 1023) / 1024.0f * 6.2832f;
        h = h * 1664525u + 1013904223u; float r = (float)F - 0.5f - (float)(h >> 8 & 255) / 255.0f * 3.0f;
        h = h * 1664525u + 1013904223u;
        plant_tree(sx + (int)lroundf(r * cosf(a)), sz + (int)lroundf(r * sinf(a)), 4 + (int)(h >> 10 & 1));
    }
}
static void world_day(uint32_t seed, int mode, float hour_frac)
{
    runner_init(); chosen_seed = seed; spawn_plain_only = true;
    start_world(1, mode); toast_clear();
    S.nights = NIGHTS_NONE; S.motion = 1; wave_hold = 0; wild_rest = false; climate_hold(0, 0); night_hunt = false;
    lk_sx = ffloor(P.x); lk_sz = ffloor(P.z); lk_gy = colh_at(lk_sx, lk_sz);
    if (lk_gy > WH - 16) lk_gy = WH - 16;
    if (lk_gy < 12) lk_gy = 12;
    M.tod = (uint32_t)((float)night_start() * hour_frac);
    mobs_clear();
}

/* raft: the raft laid on a lake with the use key, boarded, then ridden in a wide slow circle (full stick forward, the eye turning) */
static int scene_raft(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.35f);
    const int R = 18;
    lake_dig(R, 23, 56);
    const uint32_t tod0 = M.tod;
    for (int i = 0; i < 10; i++) {                       /* grazers and hoppers on the shore all round */
        float a = (float)i * 0.63f; int x = lk_sx + (int)lroundf(cosf(a) * (float)(R + 2)), z = lk_sz + (int)lroundf(sinf(a) * (float)(R + 2));
        mob_t *m = &mobs[i]; memset(m, 0, sizeof *m); m->type = i & 1 ? MOB_BUNNY : MOB_BOAR; m->gene = (uint8_t)(120 + i * 9); m->hp = 40; m->home = (uint8_t)kind_home(x, z); m->pad0 = 64; m->pad2 = 127;
        m->x = (float)x + 0.5f; m->z = (float)z + 0.5f; m->y = (float)lk_gy;
    }
    for (int dx = -7; dx <= 4; dx++) for (int dz = -8; dz <= -3; dz++) {   /* a grass spit beside the raft's way, a herd standing on it */
        if ((dx == -7 || dx == 4) && (dz == -8 || dz == -3)) continue;
        set_block(lk_sx + dx, lk_gy - 1, lk_sz + dz, GRASS);
    }
    for (int i = 0; i < 6; i++) { mob_t *m = &mobs[i]; m->x = (float)(lk_sx - 6 + i * 2) + 0.5f; m->z = (float)(lk_sz - 4 - (i % 3)) + 0.5f; }
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_RAFT, 1, 0}; P.sel = 0;
    P.x = (float)(lk_sx - R) - 0.5f; P.z = (float)lk_sz + 0.5f; P.y = (float)lk_gy; P.yaw = 0; P.pitch = -0.37f;
    int on_water_f = 0, ride_f = 0; float dist = 0, lx = 0, lz = 0; bool laid = false, boarded = false;
    for (int f = 0; f < frames; f++) {
        input_t in = {0};
        M.tod = tod0; P.hp = 20; P.food = 20;
        if (raft.on != RAFT_RIDING) { P.vx = P.vz = P.vy = 0; P.x = (float)(lk_sx - R) - 0.5f; P.z = (float)lk_sz + 0.5f; P.y = (float)lk_gy; }
        if (f < 12) { P.yaw = 0; P.pitch = -0.37f; }                 /* the eye on the water four blocks in */
        if (f == 12) { in.held = in.pressed = BTN_L; }
        if (f == 13) laid = raft.on == RAFT_AFLOAT;              /* lay it */
        if (f > 12 && f < 26) aim_to(raft.x, raft.y + 0.15f, raft.z, 0.22f);                     /* turn to it */
        if (f == 26) { in.held = in.pressed = BTN_L; boarded = true; }                           /* get in */
        if (f > 28) {
            float t = (float)(f - 28);
            static float turn;                                /* steer for open water: the way with the most room ahead, the helm moved gently */
            float best = -1e9f, to = 0.008f;
            for (int i = -5; i <= 5; i++) {
                float a = P.yaw + (float)i * 0.2f; int room = 0;
                while (room < 14 && raft_fits(raft.x + cosf(a) * (float)(room + 1), raft.z + sinf(a) * (float)(room + 1), lk_gy - 1)) room++;
                float score = (float)room - fabsf((float)i * 0.2f - 0.15f);
                if (score > best) { best = score; to = (float)i * 0.2f * 0.06f; }
            }
            turn += (to * sm(t / 30.0f) - turn) * 0.08f;
            P.yaw += turn;
            P.pitch += (-0.24f - P.pitch) * 0.1f;
            in.ly = 127;
        }
        for (int i = 0; i < 6; i++) {                        /* the herd stays on the spit as the raft goes by (staged: the game drops far animals) */
            mob_t *m = &mobs[i]; if (!m->type) { memset(m, 0, sizeof *m); m->type = i % 3 ? MOB_BOAR : MOB_BUNNY; m->gene = (uint8_t)(150 + i * 16); m->hp = 40; m->pad0 = 64; m->pad2 = 127;
                m->x = (float)(lk_sx - 6 + i * 2) + 0.5f; m->z = (float)(lk_sz - 4 - (i % 3)) + 0.5f; m->y = (float)lk_gy; m->home = (uint8_t)kind_home((int)m->x, (int)m->z); }
            m->flee = 0;
        }
        runner_step(in); grab();
        if (getenv("CLIPS_SUN") && f % 30 == 0) for (int i = 0; i < 6; i++) fprintf(stderr, "m%d t%d %.1f %.1f %.1f;", i, mobs[i].type, (double)(mobs[i].x - (float)lk_sx), (double)(mobs[i].y - (float)lk_gy), (double)(mobs[i].z - (float)lk_sz));
        if (getenv("CLIPS_SUN") && f % 15 == 0) fprintf(stderr, "f%d rel %.1f %.1f yaw %.2f\n", f, (double)(P.x - (float)lk_sx), (double)(P.z - (float)lk_sz), (double)P.yaw);
        if (raft.on == RAFT_RIDING) { ride_f++; if (raft_fits(raft.x, raft.z, lk_gy - 1)) on_water_f++; if (ride_f > 1) dist += hypotf(P.x - lx, P.z - lz); lx = P.x; lz = P.z; }
    }
    fclose(out);
    fprintf(stderr, "raft: laid %s, boarded %s, riding %d of %d frames, on deep water %d frames, %.0f blocks ridden\n", laid ? "yes" : "no", boarded ? "yes" : "no", ride_f, frames, on_water_f, (double)dist);
    return ride_f > 60 ? 0 : 3;
}

/* fish: on a lake's sand, a rod in hand: cast, the bob waits, the bite is struck, the fight reeled (a player's input: press to cast and strike, hold to reel,
   the eye following the fish's run). The whole try is played (up to 60 s, a new cast if a line is lost); the clip is the first catch: 20 frames before
   the cast, then the cast, the last 40 frames of the wait (a long wait is cut in the middle: the only cut), the bite and the fight to the catch plus 1 s. */
static int scene_fish(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.30f);
    const int R = 13;
    lake_dig(R, 22, 52);
    const uint32_t tod0 = M.tod;
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_ROD, 1, 60}; P.sel = 0;
    const float px = (float)(lk_sx - R) - 1.0f, pz = (float)lk_sz + 0.5f;
    const int CAP = 60 * 30 + 90;
    uint8_t *buf = malloc((size_t)CAP * SCREEN_W * SCREEN_H * 3); uint8_t *ph = malloc((size_t)CAP);
    int n = 0, casts = 0, caught0 = fish_caught, done_at = -1, hooked_f = 0, first_hook = -1, nib_f = 0;
    float yaw = 0.15f, pitch = -0.22f; bool held_b = false; int pstate = FS_IDLE, hold_n = 0;
    fish_clear();
    for (int f = 0; f < CAP && (done_at < 0 || f < done_at + 30); f++) {
        input_t in = {0};
        fish_info_t fi; fish_info(&fi);
        bool btn = false;
        switch (fi.st) {
        case FS_IDLE: if (f >= 20 && !held_b && done_at < 0) { btn = true; casts++; yaw = 0.15f; pitch = -0.2f; } break;      /* cast out across the lake */
        case FS_FLY: case FS_WAIT: break;
        case FS_NIB: if (fi.take) { hold_n++; btn = hold_n >= 8; } else hold_n = 0; break;                       /* strike a quarter second after it goes under */
        default: {
            hold_n = 0;
            float ex = fi.fx - P.x, ez = fi.fz - P.z, d = sqrtf(ex * ex + ez * ez) + 1e-4f, bear = atan2f(ez, ex);
            bool away = fi.run && (fi.vx * ex + fi.vz * ez) / d > 0.2f;
            float ty = bear, tp = -0.30f;
            if (away) { float lat = fi.vx * -ez / d + fi.vz * ex / d; ty = bear - (lat > 0 ? 1.0f : -1.0f) * 0.5f; btn = d < fi.line - 0.4f; }
            else btn = true;
            yaw = lerp_ang(yaw, ty, 0.12f); pitch += (tp - pitch) * 0.1f;
        }
        }
        if (fi.st == FS_HOOK && first_hook < 0) first_hook = f;
        if (fi.st == FS_NIB && !nib_f) nib_f = f;
        if (fi.st == FS_HOOK) hooked_f++;
        if (btn) { in.held = BTN_L; if (!held_b) in.pressed = BTN_L; }
        held_b = btn; pstate = fi.st;
        M.tod = tod0; P.x = px; P.z = pz; P.y = (float)lk_gy; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.yaw = yaw; P.pitch = pitch; P.sel = 0;
        if (fi.st == FS_IDLE && f < 20) { P.yaw = 0.15f; P.pitch = -0.2f; }
        int c = fish_caught;
        runner_step(in);
        to_rgb(buf + (size_t)n * SCREEN_W * SCREEN_H * 3); if (snd_out && n < 3000) memcpy(snd_buf[n], snd_last, sizeof snd_last); S.music = 0; ph[n] = (uint8_t)pstate; n++;
        if (fish_caught != c && done_at < 0) done_at = f;
    }
    /* the window */
    int cast_f = -1, end = done_at >= 0 ? done_at + 30 : n - 1;
    if (end >= n) end = n - 1;
    for (int i = 1; i <= (done_at >= 0 ? done_at : end); i++) if (ph[i] == FS_FLY && ph[i - 1] == FS_IDLE) cast_f = i;   /* the cast that landed the fish */
    int start = cast_f > 20 ? cast_f - 20 : 0, w0 = -1, w1 = -1;
    for (int i = cast_f; i <= end; i++) if (ph[i] == FS_WAIT) { if (w0 < 0) w0 = i; w1 = i; }
    int cut = (end - start + 1) - frames;                         /* frames over the length asked: cut them from the middle of the wait */
    if (cut > 0 && w1 - w0 - 70 > 0) { if (cut > w1 - w0 - 70) cut = w1 - w0 - 70; } else cut = 0;
    int out_n = 0;
    for (int i = start; i <= end; i++) {
        if (cut > 0 && i >= w0 + 30 && i < w0 + 30 + cut) continue;
        fwrite(buf + (size_t)i * SCREEN_W * SCREEN_H * 3, 1, (size_t)SCREEN_W * SCREEN_H * 3, out); out_n++; if (snd_out && i < 3000) fwrite(snd_buf[i], 2, AUDIO_PER_FRAME, snd_out);
    }
    fclose(out);
    fprintf(stderr, "fish: caught %s (%d landed), %d casts, cast at frame %d, bite at %d, hooked %d frames, landed at %d; clip %d frames of the %d played\n", fish_caught > caught0 ? "yes" : "no", fish_caught - caught0, casts, cast_f, nib_f, hooked_f, done_at, out_n, n);
    free(buf); free(ph);
    return fish_caught > caught0 ? 0 : 3;
}

/* hunter_night: the dark of night 1 at a camp (a table, torches on the ground 5 to 9 blocks out; the player's own cell stays dark enough that the hunter comes: a lit
   player drives it off, mobs.c hunter_mind). A night's hunter (the game's own kind of mob and mind, set 11 blocks ahead at the edge of the light: the game's spawn is
   16-21 blocks off at a random bearing) comes in; the player turns to it and fights with a gem sword (five blows), health held at 20. */
static int scene_hunter(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 1.0f);
    S.nights = NIGHTS_NORMAL; night_hunt = false; wave_hold = -1;
    lake_dig(0, 23, 40);
    const int hx = lk_sx, hz = lk_sz, gy = lk_gy;
    const uint32_t tod0 = (uint32_t)night_start() + (uint32_t)((LK_DAY_LEN - night_start()) / 8);
    static const int tp[][2] = {{7, -5}, {8, 5}, {5, 11}, {13, -9}, {-6, -6}, {-6, 6}, {2, -9}, {-2, 10}, {13, 1}};
    for (unsigned i = 0; i < sizeof tp / sizeof tp[0]; i++) set_block(hx + tp[i][0], gy, hz + tp[i][1], TORCH);
    set_block(hx - 3, gy, hz + 2, TABLE);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_SWORD4, 1, 250}; P.inv[1] = (slot_t){TORCH, 12, 0}; P.sel = 0;
    P.x = (float)hx + 0.5f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.yaw = -0.45f; P.pitch = -0.05f;
    M.tod = tod0;
    for (int f = 0; f < 10; f++) { input_t in = {0}; M.tod = tod0; P.hp = 20; P.food = 20; runner_step(in); }
    int lit = light_at(hx, gy, hz);
    int spawned = -1, vis = 0, dmin = 99, dmax = 0, hits = 0, last_hp = 0, gone = 0; bool fled = false, dead = false;
    for (int f = 0; f < frames; f++) {
        input_t in = {0};
        M.tod = tod0; P.hp = 20; P.food = 20; P.x = (float)hx + 0.5f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; P.sel = 0;
        if (f == 24) {                                                  /* it steps out of the dark, off to the right of where the eye looks */
            mob_t *m = &mobs[0]; memset(m, 0, sizeof *m);
            m->type = MOB_FOX; m->gene = 190; m->hp = 56; m->home = (uint8_t)kind_home(hx + 11, hz - 1); m->pad0 = 64; m->pad2 = 127;
            m->x = (float)hx + 11.5f; m->z = (float)hz + 3.5f; m->y = (float)(height_at(hx + 11, hz + 3) + 1); spawned = f; last_hp = m->hp;
        }
        mob_t *m = &mobs[0];
        bool alive = spawned >= 0 && m->type == MOB_FOX && !m->dying;
        float d = alive ? hypotf(m->x - P.x, m->z - P.z) : 99.0f;
        if (alive) {
            if (f < 40) P.yaw = lerp_ang(P.yaw, -0.45f + 0.35f * (float)(f - 10) / 30.0f, 0.2f);                  /* a look round the camp */
            else aim_to(m->x, m->y + 0.7f, m->z, d < 4.0f ? 0.35f : 0.07f);                                      /* the eye finds it and follows */
            if (d < 3.3f && f >= 40) { in.held = BTN_R; if (f % 18 == 0) in.pressed = BTN_R; }                    /* swings while it is in reach */
        } else if (spawned < 0) P.yaw = lerp_ang(P.yaw, -0.45f + 0.35f * (float)f / 30.0f, 0.2f);
        if (alive && m->hp < last_hp) { hits++; last_hp = m->hp; }
        if (alive && m->flee) fled = true;
        if (spawned >= 0 && !alive) dead = true;
        P.hp = 20;
        runner_step(in); grab();
        if (alive) { if (d < dmin) dmin = (int)d; if (d > dmax) dmax = (int)d; if (seen_from_eye(m->x, m->y + 0.7f, m->z, 22.0f, 0.55f)) vis++; }
        else if (spawned >= 0) gone++;
    }
    fclose(out);
    fprintf(stderr, "hunter_night: hunter spawned at frame %d, %d of %d frames in view ahead, distance %d..%d blocks, %d blows landed, %s, player cell light %d\n", spawned, vis, frames, dmin, dmax, hits, dead ? "killed" : fled ? "fled" : "still on", lit);
    return vis > 90 ? 0 : 3;
}

/* craft: at a crafting table in a meadow, a bag of boards, sticks, iron and gem; the use key on the table opens its screen, and the cursor goes
   recipe to recipe by key presses (one step each 4 frames) to the IRON SWORD, makes it (A), on to the IRON PICKAXE, makes it, then B closes.
   The screen's own state (cur, list) is read only to know when the cursor has arrived. */
extern int cur, list[64], nlist;
static int ridx(int out) { for (int r = 0; r < nrecipes; r++) if (recipes[r].out == out) return r; return -1; }
static int scene_craft(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.30f);
    lake_dig(0, 22, 36);
    const uint32_t tod0 = M.tod;
    const int hx = lk_sx, hz = lk_sz, gy = lk_gy;
    set_block(hx + 2, gy, hz, TABLE);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    inv_add(PLANKS, 24); inv_add(I_STICK, 12); inv_add(COBBLE, 12); inv_add(I_IRON, 6); inv_add(I_GEM, 3); inv_add(I_COAL, 4); inv_add(I_HIDE, 5); inv_add(TORCH, 8);
    P.sel = 0;
    P.x = (float)hx + 0.5f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.yaw = 0.35f; P.pitch = -0.1f;
    int targets[2] = {I_SWORD3, I_PICK3}, tgt = 0, made = 0, opened = -1, step_t = 0, closed = -1, moves = 0, made_f[2] = {-1, -1}, wait = 0;
    for (int f = 0; f < frames; f++) {
        input_t in = {0};
        M.tod = tod0; P.hp = 20; P.food = 20;
        bool inmenu = scr == SC_INV;
        if (!inmenu) { P.x = (float)hx + 0.5f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; }
        if (!inmenu && opened < 0) {
            if (f < 40) { P.yaw = lerp_ang(P.yaw, 0.0f, 0.1f); aim_to((float)hx + 2.5f, (float)gy + 0.5f, (float)hz + 0.5f, f > 12 ? 0.12f : 0.0f); }
            if (f == 40) { in.held = in.pressed = BTN_L; }
            if (f == 41) { if (scr == SC_INV) opened = f; }
        } else if (inmenu) {
            if (opened < 0) opened = f;
            if (f < opened + 24) { }                                                    /* the screen settles */
            else if (f < opened + 132) { int d = f - opened; if (d == 72 || d == 92 || d == 112) in.held = in.pressed = BTN_L; }   /* the three tabs, round to the first */
            else if (tgt < 2) {
                int want = -1;
                for (int k = 0; k < nlist; k++) if (list[k] == ridx(targets[tgt])) want = k;
                if (want < 0) { tgt = 2; }
                else if (wait > 0) wait--;
                else if (cur == want) { in.held = in.pressed = BTN_A; made++; made_f[tgt] = f; tgt++; wait = 40; }
                else {
                    step_t++;
                    if (step_t % 4 == 1) {
                        int c = cur % 9, r = cur / 9, wc = want % 9, wr = want / 9;
                        if (c != wc) in.held = in.pressed = wc > c ? BTN_RIGHT : BTN_LEFT;
                        else in.held = in.pressed = wr > r ? BTN_DOWN : BTN_UP;
                        moves++;
                    }
                }
            } else if (wait > 0) wait--;
            else { in.held = in.pressed = BTN_B; closed = f; }
        }
        runner_step(in); grab();
    }
    fclose(out);
    fprintf(stderr, "craft: screen opened at frame %d, %d cursor steps, made %d (iron sword %d, iron pickaxe %d), closed at frame %d, bag now: sword %d pickaxe %d\n", opened, moves, made, inv_count(I_SWORD3), inv_count(I_PICK3), closed, inv_count(I_SWORD3), inv_count(I_PICK3));
    return made == 2 && opened >= 0 ? 0 : 3;
}


/* ---- trailer scenes: what the player does ---- */
static void step_grab(input_t in) { runner_step(in); grab(); }
/* torch: a dark night; the player walks and sets torches on the ground ahead with the use key */
static int scene_torch(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.3f);
    lake_dig(0, 24, 40);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){TORCH, 30, 0}; P.sel = 0;
    P.x = (float)lk_sx - 8.5f; P.z = (float)lk_sz + 0.5f; P.y = (float)lk_gy; P.yaw = 0; P.pitch = -0.3f;
    const uint32_t tod0 = (uint32_t)night_start() + (uint32_t)((LK_DAY_LEN - night_start()) / 2);
    for (int f = 0; f < 20; f++) { input_t in = {0}; M.tod = tod0; runner_step(in); }
    int put = 0;
    for (int f = 0; f < frames; f++) {
        input_t in = {0}; M.tod = tod0; P.hp = 20; P.food = 20; P.sel = 0;
        P.yaw = 0.28f * sinf((float)f * 0.05f); P.pitch = -0.36f;
        if (f > 15) in.ly = 55;
        if (f % 28 == 14) { in.held = in.pressed = BTN_L; put++; }
        step_grab(in);
    }
    fclose(out); fprintf(stderr, "torch: %d presses, %d torches left\n", put, inv_count(TORCH));
    return 0;
}
/* dig: a stone face with a gem behind the first blocks; the player breaks through to it with a pickaxe */
static int scene_dig(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.3f);
    lake_dig(0, 20, 24);
    const int hx = lk_sx, hz = lk_sz, gy = lk_gy;
    for (int dx = 2; dx <= 6; dx++) for (int dz = -5; dz <= 5; dz++) for (int y = gy; y < gy + 6; y++) set_block(hx + dx, y, hz + dz, STONE);
    set_block(hx + 2, gy + 1, hz + 1, COAL_ORE); set_block(hx + 2, gy + 2, hz - 1, IRON_ORE); set_block(hx + 3, gy + 1, hz, GEM_ORE);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_PICK3, 1, 250}; P.sel = 0;
    P.x = (float)hx + 0.3f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.yaw = 0; P.pitch = -0.1f;
    for (int f = 0; f < 12; f++) { input_t in = {0}; runner_step(in); }
    int gem = -1;
    static const int tg[4][3] = {{2, 1, 1}, {2, 2, -1}, {2, 1, 0}, {3, 1, 0}};
    int k = 0;
    for (int f = 0; f < frames; f++) {
        input_t in = {0}; M.tod = 0; at_hour(11); P.hp = 20; P.food = 20; P.sel = 0;
        P.x = (float)hx + 0.3f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.vx = P.vz = 0;
        if (k < 4) {
            aim_to((float)(hx + tg[k][0]) + 0.5f, (float)(gy + tg[k][1]) + 0.5f, (float)(hz + tg[k][2]) + 0.5f, 0.3f);
            if (f > 8) { in.held = BTN_R; in.pressed = f % 10 == 9 ? BTN_R : 0; }
            if (get(hx + tg[k][0], gy + tg[k][1], hz + tg[k][2]) == AIR) { if (k == 3) gem = f; k++; }
        }
        step_grab(in);
    }
    fclose(out); fprintf(stderr, "dig: %d of 4 blocks broken, gem at frame %d\n", k, gem);
    return 0;
}
/* home: dusk at the player's house: the door opened with the use key, in past the lamp, the chest, the furnace and the table, to bed: the night is slept */
static int scene_home(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.3f);
    S.nights = NIGHTS_NORMAL; night_hunt = false; wave_hold = -1;
    lake_dig(0, 23, 40);
    const int hx = lk_sx, hz = lk_sz, gy = lk_gy;
    for (int dx = 3; dx <= 8; dx++) for (int dz = -3; dz <= 3; dz++) {
        bool wall = dx == 3 || dx == 8 || dz == -3 || dz == 3;
        for (int y = 0; y < 3; y++) set_block(hx + dx, gy + y, hz + dz, wall ? PLANKS : AIR);
        set_block(hx + dx, gy + 3, hz + dz, LOG);
    }
    set_block(hx + 3, gy + 1, hz - 2, GLASS); set_block(hx + 3, gy + 1, hz + 2, GLASS); set_block(hx + 8, gy + 1, hz, GLASS);
    set_door(hx + 3, gy, hz, 1 | 1 << 2);
    set_block(hx + 7, gy, hz + 2, BED); set_block(hx + 7, gy, hz - 2, CHEST); set_block(hx + 6, gy, hz - 2, FURNACE); set_block(hx + 5, gy, hz - 2, TABLE);
    set_block(hx + 7, gy + 1, hz - 2, LAMP);
    set_block(hx + 2, gy, hz - 2, TORCH); set_block(hx + 2, gy, hz + 2, TORCH);
    static const int fl[6][3] = {{1, -3, FLOWER_R}, {2, -4, FLOWER_Y}, {1, 3, FLOWER_B}, {2, 4, FLOWER_W}, {0, -2, FLOWER_Y}, {0, 3, FLOWER_R}};
    for (int i = 0; i < 6; i++) set_block(hx + fl[i][0], gy, hz + fl[i][1], (uint8_t)fl[i][2]);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.sel = 0;
    P.x = (float)hx + 0.4f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.yaw = 0.3f; P.pitch = -0.1f;
    const uint32_t tod0 = (uint32_t)night_start() + (uint32_t)((LK_DAY_LEN - night_start()) / 12);
    for (int f = 0; f < 12; f++) { input_t in = {0}; M.tod = tod0; runner_step(in); }
    M.tod = tod0;
    int opened = -1, slept = -1; bool used = false;
    for (int f = 0; f < frames; f++) {
        input_t in = {0}; P.hp = 20; P.food = 20;
        bool night = M.tod >= (uint32_t)night_start();
        if (night) M.tod = tod0;
        if (!night && slept < 0) slept = f;
        if (f < 12) { aim_to((float)hx + 3.1f, (float)gy + 1.0f, (float)hz + 0.5f, 0.3f); if (f == 8) { in.held = in.pressed = BTN_L; } }
        else if (P.x < (float)hx + 5.0f && !used) { if (P.x < (float)hx + 4.3f) aim_to((float)hx + 8.0f, (float)gy + 1.1f, P.z, 0.2f); else aim_to((float)hx + 7.0f, (float)gy + 0.7f, (float)hz - 1.5f, 0.1f);   /* through the doorway, then a look at the chest and furnace */
            if (f > 13) in.ly = 127; P.z += ((float)hz + 0.66f - P.z) * 0.15f; }
        else {
            aim_to((float)hx + 7.5f, (float)gy + 0.45f, (float)hz + 2.5f, 0.2f);
            if (!used && aim_off((float)hx + 7.5f, (float)gy + 0.45f, (float)hz + 2.5f) < 0.06f) { in.held = in.pressed = BTN_L; used = true; opened = f; }
        }
        step_grab(in);
    }
    fclose(out); fprintf(stderr, "home: inside x %.1f, bed pressed at %d, morning at %d\n", (double)(P.x - (float)hx), opened, slept);
    return slept > 0 ? 0 : 3;
}
/* hunt: dusk at a small field of ripe wheat; a hunter comes to it, the player walks up and fights it off with a gem sword */
static int scene_hunt_food(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.3f);
    S.nights = NIGHTS_NORMAL; night_hunt = false; wave_hold = -1;
    lake_dig(0, 23, 40);
    const int hx = lk_sx, hz = lk_sz, gy = lk_gy;
    for (int dx = 4; dx <= 7; dx++) for (int dz = -4; dz <= -2; dz++) { set_block(hx + dx, gy - 1, hz + dz, FARMLAND); set_block(hx + dx, gy, hz + dz, CROP2); }
    set_block(hx + 3, gy, hz - 4, TORCH); set_block(hx + 10, gy, hz + 4, TORCH); set_block(hx + 3, gy, hz + 4, TORCH); set_block(hx + 10, gy, hz - 4, TORCH);
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_SWORD4, 1, 250}; P.sel = 0;
    P.x = (float)hx - 0.5f; P.z = (float)hz + 0.5f; P.y = (float)gy; P.yaw = 0; P.pitch = -0.2f;
    const uint32_t tod0 = (uint32_t)night_start() + (uint32_t)((LK_DAY_LEN - night_start()) / 10);
    for (int f = 0; f < 12; f++) { input_t in = {0}; M.tod = tod0; runner_step(in); }
    mob_t *m = &mobs[0]; memset(m, 0, sizeof *m);
    m->type = MOB_FOX; m->gene = 190; m->hp = 56; m->home = (uint8_t)kind_home(hx + 9, hz); m->pad0 = 64; m->pad2 = 127;
    m->x = (float)hx + 9.5f; m->z = (float)hz + 1.5f; m->y = (float)gy;
    int hits = 0, last = m->hp;
    for (int f = 0; f < frames; f++) {
        input_t in = {0}; M.tod = tod0; P.hp = 20; P.food = 20; P.sel = 0;
        bool alive = m->type == MOB_FOX && !m->dying;
        if (alive) {
            float d = hypotf(m->x - P.x, m->z - P.z);
            /* staged: it stays at the wheat, eating, and is shoved back a little by each blow */
            m->flee = 0; m->x = (float)hx + 4.6f + 0.35f * (float)hits; m->z = (float)hz - 0.9f; m->y = (float)gy;
            aim_to(m->x, m->y + 0.35f, m->z, f < 30 ? 0.06f : 0.35f);
            if (f >= 40) {
                if (d > 2.2f) in.ly = 55;
                if (d < 3.2f) { in.held = BTN_R; if (f % 18 == 0) in.pressed = BTN_R; }
            }
            if (m->hp < last) { hits++; last = m->hp; }
        }
        step_grab(in);
    }
    fclose(out); fprintf(stderr, "hunt_food: %d hits, hunter %s\n", hits, m->type == MOB_FOX && !m->dying ? "alive" : "gone");
    return hits ? 0 : 3;
}
/* flight: straight ahead, fast, over land that keeps coming (developer flight) */
/* animals: grazers and hoppers in a meadow, going about on their own while the player walks up slowly */
static int scene_animals(int frames, uint32_t seed)
{
    world_day(seed, MODE_SURVIVAL, 0.3f);
    lake_dig(0, 24, 40);
    for (int i = 0; i < 6; i++) {
        int x = lk_sx + 3 + (i % 3), z = lk_sz - 3 + i;
        mob_t *m = &mobs[i]; memset(m, 0, sizeof *m); m->type = i % 3 == 2 ? MOB_BUNNY : MOB_BOAR; m->gene = (uint8_t)(140 + i * 14); m->hp = 40; m->home = (uint8_t)kind_home(x, z); m->pad0 = 64; m->pad2 = 127;
        m->x = (float)x + 0.5f; m->z = (float)z + 0.5f; m->y = (float)lk_gy;
    }
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_WHEAT, 8, 0}; P.sel = 0;                                   /* their food in hand: they do not run */
    P.x = (float)lk_sx - 0.5f; P.z = (float)lk_sz + 0.5f; P.y = (float)lk_gy; P.yaw = 0; P.pitch = -0.3f;
    for (int f = 0; f < frames; f++) {
        input_t in = {0}; at_hour(9); P.hp = 20; P.food = 20; P.sel = 0;
        P.yaw = 0.2f * sinf((float)f * 0.025f);
        step_grab(in);
    }
    fclose(out); fprintf(stderr, "animals: done\n");
    return 0;
}
#ifdef LK_COOP
/* coop: two processes of the real two-player game on one world; the host records, the friend walks in and builds a wall beside */
/* one frame of running over open land: take the heading with the least climbing ahead, ease into it, follow the ground */
static void run_step(float want_yaw, float speed)
{
    float best = 1e9f, by = want_yaw;
    for (int i = -4; i <= 4; i++) {
        float a = want_yaw + 0.16f * (float)i, c = fabsf((float)i) * 0.5f; int last = height_at((int)floorf(P.x), (int)floorf(P.z));
        for (int d = 1; d <= 9; d++) { int h = height_at((int)floorf(P.x + cosf(a) * d), (int)floorf(P.z + sinf(a) * d)); c += (float)abs(h - last) * (h - last > 1 || last - h > 1 ? 6.0f : 1.0f); last = h; }
        if (c < best) { best = c; by = a; }
    }
    P.yaw += remainderf(by - P.yaw, 6.2832f) * 0.05f;
    P.x += cosf(P.yaw) * speed; P.z += sinf(P.yaw) * speed;
    float g = (float)height_at((int)floorf(P.x + cosf(P.yaw) * 0.6f), (int)floorf(P.z + sinf(P.yaw) * 0.6f)) + 1;
    P.y += (g - P.y) * (g > P.y ? 0.3f : 0.18f); P.vy = 0;
}
static int scene_coop(int frames, bool run)
{
    runner_init();
    pid_t kid = fork();
    int who = kid == 0;
    memcpy(S.pname, run ? "        " : who ? "SAM     " : "ALEX    ", 8); S.hood = (uint8_t)(who ? 1 : 0); S.who = who ? 2u : 1u;   /* two people: names overhead, a red hood */
    input_t in = {0};
    int joined = -1, bx = 0, bz = 0, gy = 0;
    for (int f = 0; f < 4000; f++) {
        if (!who && in_world && coop_mode() == COOP_OFF && run) coop_open();
        if (!who && in_world && coop_mode() == COOP_OFF) {
            int hx = (int)floorf(P.x), hz = (int)floorf(P.z); gy = height_at(hx, hz);
            for (int dx = -1; dx <= 9; dx++) for (int dz = -5; dz <= 5; dz++) { set_block(hx + dx, gy, hz + dz, GRASS); for (int y = 1; y < 6; y++) if (get(hx + dx, gy + y, hz + dz) != AIR) set_block(hx + dx, gy + y, hz + dz, AIR); }
            set_block(hx + 4, gy + 1, hz - 3, LOG); set_block(hx + 4, gy + 1, hz + 3, LOG); set_block(hx + 4, gy + 2, hz - 3, LOG);      /* the wall two are building, one high: the friend shows over it */
            for (int dx = 5; dx <= 7; dx++) { set_block(hx + dx, gy + 1, hz - 3, PLANKS); set_block(hx + dx, gy + 2, hz - 3, dx == 6 ? GLASS : PLANKS); }
            set_block(hx + 3, gy + 1, hz - 3, TORCH); set_block(hx + 3, gy + 1, hz + 3, TABLE); set_block(hx + 3, gy + 2, hz + 3, TORCH);
            static const int fl[6][2] = {{1, -2}, {2, -4}, {0, 3}, {2, 4}, {5, 4}, {6, -5}};
            for (int i = 0; i < 6; i++) set_block(hx + fl[i][0], gy + 1, hz + fl[i][1], (uint8_t)(FLOWER_R + (i & 3)));
            coop_open();
        }
        if (who && f == 5) { chosen_seed = 7; start_world(-1, MODE_SURVIVAL); coop_seek(); }
        if (who && coop_mode() == COOP_SEEK && coop_found()) coop_ask(0);
        if (!who && coop_asked()) { coop_answer(true); }
        if (joined >= 0) toast_clear();
        float ox, oy, oz, ow;
        bool both = in_world && coop_peer(&ox, &oy, &oz, &ow);
        if (who && coop_mode() != COOP_GUEST) both = false;
        if (both && joined < 0) { joined = f; bx = (int)floorf(who ? ox : P.x); bz = (int)floorf(who ? oz : P.z); gy = height_at(bx, bz); memset(P.inv, 0, sizeof P.inv); P.inv[0] = (slot_t){who ? COBBLE : PLANKS, 40, 0}; P.inv[1] = (slot_t){TORCH, 12, 0}; P.inv[2] = (slot_t){I_PICK3, 1, 250}; P.sel = 0; }
        if (joined >= 0) {
            int t = f - joined - 30; P.hp = 20; P.food = 20; P.sel = 0;
            const float Y = (float)gy + 1;
            if (!who) toast_clear();
            if (run) {                                   /* both run the same way over open land: the friend stays ahead and to the side, once turning back to you */
                static float open_yaw, lx, lz, hx = 1, hz = 0;
                if (t == -30) {
                    float best = 1e9f;                   /* the most open heading: fewest trees and steps over 30 blocks */
                    for (int i = 0; i < 24; i++) {
                        float ang = 0.2618f * (float)i, c = 0; int last = height_at(bx, bz);
                        for (int d = 2; d <= 30; d++) for (int q = -2; q <= 2; q += 2) {
                            int x = bx + (int)floorf(cosf(ang) * d - sinf(ang) * q), z = bz + (int)floorf(sinf(ang) * d + cosf(ang) * q), h = height_at(x, z), top = get(x, h, z);
                            for (int y = h + 1; y < h + 6; y++) if (get(x, y, z) == LOG || get(x, y, z) == LEAVES) c += 3.0f;
                            c += (top == LOG || top == LEAVES ? 8.0f : 0.0f) + (top == WATER ? 6.0f : 0.0f);
                            if (!q) { c += (float)abs(h - last); last = h; }
                        }
                        if (c < best) { best = c; open_yaw = ang; }
                    }
                    P.yaw = open_yaw; lx = ox; lz = oz; hx = 1; hz = 0;
                    if (who) { P.x = ox + 4.0f; P.z = oz + 1.5f; P.y = oy; hx = cosf(open_yaw); hz = sinf(open_yaw); }
                }
                if (who && both) {
                    float dx = ox - lx, dz = oz - lz, d = sqrtf(dx * dx + dz * dz), w = (float)(t + 30); lx = ox; lz = oz;
                    if (d > 0.01f && d < 1.0f) { hx += (dx / d - hx) * 0.08f; hz += (dz / d - hz) * 0.08f; }
                    float side = 2.0f + 0.6f * sinf(w * 0.035f), tx = ox + hx * 2.4f - hz * side, tz = oz + hz * 2.4f + hx * side;
                    float px = P.x, pz = P.z; P.x += (tx - P.x) * 0.12f; P.z += (tz - P.z) * 0.12f;
                    float g = (float)height_at((int)floorf(P.x), (int)floorf(P.z)) + 1;
                    P.y += (g - P.y) * (g > P.y ? 0.35f : 0.2f); P.vy = 0;
                    if (t >= 62 && t < 86) { aim_to(ox, oy + 1.4f, oz, 0.22f); if (t >= 68 && t < 82) P.y += 0.35f * sinf((float)(t - 68) * (3.14159f / 14.0f)); }
                    else { aim_to(P.x + (P.x - px) * 30, P.y + 1.3f, P.z + (P.z - pz) * 30, 0.14f); }
                } else if (!who) {
                    run_step(open_yaw + 0.1f * sinf((float)(t + 30) * 0.025f), 0.165f);
                    P.pitch = 0;
                    static eye_t cam; static float gs, cyaw;           /* the camera: close behind the two, then up and back so the land opens ahead */
                    if (t == -30) { gs = P.y; cyaw = open_yaw; }
                    gs += (P.y - gs) * 0.06f; cyaw += remainderf(P.yaw - cyaw, 6.2832f) * 0.04f;
                    float u = (float)t / 150.0f; if (u < 0) u = 0; if (u > 1) u = 1; u = u * u * (3 - 2 * u);
                    float back = 4.5f + 4.0f * u, up = 3.0f + 5.0f * u;
                    eye_over = NULL; view_eye(&cam);
                    cam.x = P.x - cosf(cyaw) * back - sinf(cyaw) * 0.8f; cam.z = P.z - sinf(cyaw) * back + cosf(cyaw) * 0.8f; cam.y = gs + up;
                    cam.yaw = atan2f(P.z + sinf(cyaw) * 2.0f - cam.z, P.x + cosf(cyaw) * 2.0f - cam.x); cam.pitch = -0.38f - 0.14f * u;
                    cam.me = true; cam.mx = P.x; cam.my = P.y; cam.mz = P.z; cam.myaw = P.yaw;
                    eye_over = &cam;
                }
            } else if (who) {                                   /* the friend, as a person plays: turns, then walks the way they face; stops to look at a block and set it; turns to you, hops, goes back */
                static const float go[][3] = {{14, 5.6f, 2.5f}, {66, 5.6f, 1.5f}, {136, 6.3f, 0.6f}, {150, 5.6f, 2.5f}, {190, 6.4f, 3.4f}};   /* from that frame: where they head */
                static float x, z, v; static bool set;
                if (!set) { set = true; x = 6.6f; z = 3.4f; }
                int n = -1; while (n < 4 && t >= go[n + 1][0]) n++;
                const float hx = n < 0 ? 0 : (float)bx + go[n][1] - ((float)bx + x), hz = n < 0 ? 0 : (float)bz + go[n][2] - ((float)bz + z), d = sqrtf(hx * hx + hz * hz);
                bool walking = false;
                if (d > 0.06f) {
                    const float off = fabsf(remainderf(atan2f(hz, hx) - P.yaw, 6.2832f));
                    float want = off > 0.6f ? 0.0f : 0.095f; if (want > d * 0.22f) want = d * 0.22f;      /* first the turn; slow into the stop */
                    v += (want - v) * 0.3f; x += hx / d * v; z += hz / d * v; walking = true;
                    aim_to((float)bx + x + hx / d * 4.0f, Y + 1.2f, (float)bz + z + hz / d * 4.0f, 0.2f);
                } else v = 0;
                P.x = (float)bx + x; P.z = (float)bz + z; P.vy = 0;
                P.y = Y + (t >= 110 && t < 124 ? 0.6f * sinf((float)(t - 110) * (3.14159f / 14.0f)) : 0.0f);
                if (!walking) {
                    if (t >= 92 && t < 134) aim_to((float)bx + 1.2f, Y + 1.5f, (float)bz + 0.3f, 0.12f);   /* at you */
                    else if (t < 70) aim_to((float)bx + 4.5f, Y + 0.6f, (float)bz + 2.5f, 0.14f);
                    else if (t < 92) aim_to((float)bx + 4.5f, Y + 0.6f, (float)bz + 1.5f, 0.14f);
                    else if (t < 182) aim_to((float)bx + 4.5f, Y + 1.6f, (float)bz + 2.5f, 0.14f);
                    else aim_to((float)bx + 4.0f, Y + 1.2f, (float)bz - 0.5f, 0.05f);                      /* a look along the wall */
                }
                if (t == 52) { set_block(bx + 4, gy + 1, bz + 2, COBBLE); P.push_t = 10; }
                if (t == 86) { set_block(bx + 4, gy + 1, bz + 1, COBBLE); P.push_t = 10; }
                if (t == 176) { set_block(bx + 4, gy + 2, bz + 2, COBBLE); P.push_t = 10; }
            } else {                                     /* you: two planks onto the wall, a look at your friend, one more */
                static const int cell[4][2] = {{1, -2}, {1, -1}, {1, 0}, {2, -2}};
                static const int from[4] = {38, 62, 84, 140};
                static int k_done = 0;
                float w = (float)(t < 0 ? 0 : t);
                float go = ((float)t - 100.0f) / 24.0f; if (go < 0) go = 0; if (go > 1) go = 1;          /* then you walk up to the wall */
                const float idle = w < 82 ? w : 82;          /* a little footwork from inside your head; still once they see you */
                P.x = (float)bx + 0.6f + 0.3f * sinf(idle * 0.021f) + 1.9f * go; P.z = (float)bz + 0.4f - 0.5f * sinf(idle * 0.017f); P.y = Y; P.vy = 0;
                if (k_done < 4 && t >= from[k_done]) {
                    float tx = (float)(bx + 4) + 0.5f, ty = (float)(gy + cell[k_done][0]) - 0.02f, tz = (float)(bz + cell[k_done][1]) + 0.5f;
                    aim_to(tx, ty, tz, 0.22f);
                    if (aim_off(tx, ty, tz) < 0.045f) { in.held = in.pressed = BTN_L; k_done++; }
                } else if (t >= 98 && t < 132 && both) aim_to(ox, oy + 1.3f, oz, 0.11f);
                else aim_to((float)bx + 4.0f, Y + 1.1f, (float)bz - 0.2f, 0.08f);
            }
        }
        if (!who && !run && joined >= 0) {
            static eye_t cam; const int t = f - joined - 30;
            eye_over = NULL; render_cap_nohud = false;
            if (t > 82) {
                toast_clear(); render_cap_nohud = true;              /* outside your head there are no bars or aim */
                float u = (float)(t - 82) / 42.0f; if (u > 1) u = 1; u = u * u * (3 - 2 * u);
                view_eye(&cam);
                const float ex = (float)bx - 1.2f, ey = (float)gy + 4.6f, ez = (float)bz + 5.6f, tx = (float)bx + 3.4f, tz = (float)bz + 0.3f;
                cam.x += (ex - cam.x) * u; cam.y += (ey - cam.y) * u; cam.z += (ez - cam.z) * u;
                cam.yaw += remainderf(atan2f(tz - ez, tx - ex) - cam.yaw, 6.2832f) * u;
                cam.pitch += (atan2f((float)gy + 1.8f - ey, sqrtf((tx - ex) * (tx - ex) + (tz - ez) * (tz - ez))) - cam.pitch) * u;
                cam.me = u > 0.2f; cam.mx = P.x; cam.my = P.y; cam.mz = P.z; cam.myaw = P.yaw;
                eye_over = &cam;
            }
        }
        runner_step(in);
        in.held = in.pressed = 0;                             /* one press per block: held, it retries and beeps */
        if (!who && joined >= 0 && f - joined >= 30) { grab(); if (f - joined - 30 >= frames) break; }
        if (who && joined >= 0 && f - joined >= frames + 90) break;
        usleep(20000);
    }
    if (who) _exit(0);
    fclose(out); waitpid(kid, NULL, 0);
    int built = 0; for (int dz = -2; dz <= 2; dz++) built += get(bx + 4, gy + 1, bz + dz) != AIR;
    if (run) fprintf(stderr, "run: joined at %d, ran to %.0f %.0f\n", joined, (double)P.x, (double)P.z);
    else fprintf(stderr, "coop: joined at %d, wall %d of 5\n", joined, built);
    return joined >= 0 ? 0 : 3;
}
#endif

int main(int argc, char **argv)
{
    const char *scene = argc > 1 ? argv[1] : "meadow_walk";
    out = fopen(argc > 2 ? argv[2] : "clip.raw", "wb");
    int frames = argc > 3 ? atoi(argv[3]) : 240;
    if (!out) return 1;
    if (getenv("CLIPS_AUDIO")) snd_out = fopen(getenv("CLIPS_AUDIO"), "wb");
    render_cap_nohud = getenv("CLIPS_NOHUD") != NULL;               /* a wide shot: the world without its bars */
    if (!strcmp(scene, "build_town")) return scene_build_town(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "defend_night")) return scene_defend(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 3, argc > 5 ? atoi(argv[5]) : 3);
    if (!strcmp(scene, "wildlife")) return scene_wildlife(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242, argc > 5 ? atoi(argv[5]) : -1);
    if (!strcmp(scene, "raft")) return scene_raft(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "fish")) return scene_fish(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "hunter_night")) return scene_hunter(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "craft")) return scene_craft(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
#ifdef LK_COOP
    if (!strcmp(scene, "coop")) return scene_coop(frames, false);
    if (!strcmp(scene, "run")) return scene_coop(frames, true);
#endif
    if (!strcmp(scene, "animals")) return scene_animals(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "torch")) return scene_torch(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "home")) return scene_home(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "dig")) return scene_dig(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "hunt_food")) return scene_hunt_food(frames, argc > 4 ? (uint32_t)atoi(argv[4]) : 4242);
    if (!strcmp(scene, "title")) return scene_title(frames);
    if (!strcmp(scene, "card")) return scene_card(frames, argc > 4 ? argv[4] : "", argc > 5 ? argv[5] : "", argc > 6 && !strcmp(argv[6], "black"));
    const bool vista = !strcmp(scene, "vista_turn"), night = !strcmp(scene, "night_torches"), one = !strcmp(scene, "showreel_oneshot"), flow = !strcmp(scene, "showreel_flow"), reel = !strcmp(scene, "showreel") || one || flow;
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
    const bool reel0 = reel;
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
    if (flow) {
        /* showreel_flow: ONE place, NO swap, NO teleport. The land at the start, then the eye flies poleward over the same ground (a crane, a pan, eased) to the latitude
           where the game's northern lights shine; the sunrise is met with the eye tilted up (the game's light changes step at the day's start, out of frame) and the
           cave is built then, beside where the eye will come down. CLIPS_LOG=file: yaw pitch x y z hour per frame. */
        cur_slot = -1;
        FILE *lg = getenv("CLIPS_LOG") ? fopen(getenv("CLIPS_LOG"), "w") : NULL;
        const float TS = 12.0f, TF = 15.0f, TF1 = 26.0f;                     /* storm from 12; the flight 15..26; hover and tilt after */
        const float AH = 26.0f;                                              /* the eye's height over the land in flight */
        int day = 1; for (; day < 4000; day++) if ((hash4(day, 0, 0, 91) & 255) >= 245) break;
        M.day = (uint32_t)day;
        float pz = climate_lat((int)P.z + 8) > climate_lat((int)P.z - 8) ? 1.0f : -1.0f;
        float D = 0; for (int k = 0; k < 4000; k++) if (climate_lat((int)(P.z + pz * (float)k)) >= 190) { D = (float)k; break; }
        float y0 = P.yaw, x0 = P.x, z0 = P.z, polyaw = pz > 0 ? 1.5708f : -1.5708f;
        float fyaw = 0, fp = 0, fx = 0, fy = 0, fz = 0, ysm = 0, cvx = 0, cvz = 0, cvyaw = 0, hx = 0, hz = 0, hy = 0, hyaw = 0, hp = 0; int cvy = 0, cave_done = 0;
        const float TH = 26.0f, TC = 28.3f, TG0 = 30.8f, TG1 = 37.0f, TEND = 45.5f;   /* hover end, the tilt up, cave built, the descent begins, arrival */
        for (int f = 0; f < frames; f++) {
            input_t in = {0}; float t = (float)f / 30.0f;
            /* the hour */
            float h;
            if (t < 2.5f) h = 6.7f;
            else if (t < 7.5f) h = 6.7f + (t - 2.5f) / 5.0f * 12.8f;
            else if (t < 8.5f) h = 19.5f + (t - 7.5f) * 3.5f;
            else if (t < TC) h = 23.0f;
            else if (t < TC + 0.6f) h = 23.0f + sm((t - TC) / 0.6f) * 6.8f;                      /* dark: quickly to the small hours (5.8) */
            else if (t < TC + 3.0f) h = 29.8f + (t - TC - 0.6f) * (1.4f / 2.4f);                  /* the dawn: 5.8 to 7.2, slowly (the sun is up at 6.9) */
            else h = 31.2f + (t - TC - 3.0f) * 0.5f;
            if (h > 36.0f) h = 36.0f;
            at_hour(h >= 24 ? h - 24 : h);
            if (f == (int)(7.5f * 30)) { P.sel = 7; far_torches(P.x, P.z, P.yaw, 9.0f, 3.6f); }
            if (t < TF) {
                if (t < 7.5f) { float u = t / 7.5f; P.x = x0 + cosf(y0) * 0.9f * u; P.z = z0 + sinf(y0) * 0.9f * u; P.vx = P.vz = 0; }
                else { float r = (t - 7.5f) / 1.2f; if (r > 1) r = 1; float q = t < TS ? 1.0f : 1.0f - (t - TS) / 2.5f; if (q < 0) q = 0; in.ly = (int8_t)(90.0f * r * r * (3 - 2 * r) * q * q * (3 - 2 * q)); }
                P.yaw = y0; P.pitch = -0.15f;
                if (t >= TS) {
                    float u = (t - TS) / 5.0f, w = (t - TS) / 1.5f; if (w > 1) w = 1;
                    climate_hold((int)(255.0f * w), 0);
                    P.pitch = -0.15f + 0.17f * (u * u * (3 - 2 * u));
                    if (f == (int)((TS + 2.0f) * 30)) storm_strike((int)(P.x + cosf(y0) * 70.0f), (int)(P.z + sinf(y0) * 70.0f), 70, 0x1234567u);
                    if (f == (int)((TS + 3.6f) * 30)) storm_strike((int)(P.x + cosf(y0) * 600.0f), (int)(P.z + sinf(y0) * 600.0f), 600, 0x7654321u);
                }
                if (f == (int)(TF * 30) - 1) { fx = P.x; fy = P.y; fz = P.z; fp = P.pitch; ysm = P.y; }
            } else if (t < TH) {                                    /* the flight poleward: a crane up, the eye turns to the pole, the rain clears, the lights come up ahead */
                float u = (t - TF) / (TF1 - TF); if (u > 1) u = 1;
                float k = u * u * u * (u * (u * 6 - 15) + 10);
                float rr = 255.0f * (1.0f - sm((t - TF - 1.0f) / 2.5f)); climate_hold((int)rr, rr > 0 ? 0 : -1);
                P.flying = true; P.vx = P.vz = P.vy = 0;
                P.x = fx + 14.0f * k; P.z = fz + pz * D * k;
                int g = 0; for (int a = 0; a <= 16; a += 4) { int tx = (int)P.x, tz = (int)(P.z + pz * (float)a); if (in_window(tx, tz)) { int hh = height_at(tx, tz); if (hh > g) g = hh; } }
                float want = (float)g + 3.0f + (AH - 3.0f) * sm((t - TF) / 3.5f);
                ysm += (want - ysm) * 0.07f; if (ysm < want - 1.0f && t > TF + 2.0f) ysm = want - 1.0f;
                P.y = ysm; P.fall_top = P.y;
                float d = polyaw - y0; while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f;
                P.yaw = y0 + d * sm((t - TF) / 3.5f);
                P.pitch = fp + (-0.40f - fp) * sm((t - TF) / 2.5f) + 0.70f * sm((t - 19.3f) / 6.7f);   /* eyes down on the land while the sky changes its colours and the lights switch on, then up */
                if (f == 528) storm_strike((int)(P.x + cosf(polyaw) * 0.0f), (int)(P.z + pz * 250.0f), 250, 0x2468aceu);   /* a last bolt covers the rain-fade's sky step */
                toast_clear();
                hx = P.x; hz = P.z; hy = P.y; hyaw = P.yaw; hp = P.pitch;
            } else if (t < TG0) {                                   /* hover over the pole's land: the eye tilts up and turns its back on the lights toward the sunrise; the cave is built meanwhile */
                float u = sm((t - TH) / (TC - TH)), uy = sm((t - TH) / (TC - TH));
                P.flying = true; P.vx = P.vz = P.vy = 0; P.x = hx + 2.0f * u; P.z = hz + pz * 2.0f * u; P.y = hy + 8.0f * uy; P.fall_top = P.y;
                { float d = polyaw + 3.14159f - hyaw; while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f; P.yaw = hyaw + d * sm((t - TH) / (TC - TH - 0.3f)); }
                P.pitch = hp + (1.0f - hp) * sm((t - TH) / (TC - TH));
                if (!cave_done && t >= TC - 0.2f) {
                    if (getenv("CLIPS_SUN")) { for (int zz = -80; zz <= 80; zz += 10) { for (int xx = -80; xx <= 80; xx += 10) fprintf(stderr, in_window((int)P.x + xx, (int)P.z + zz) ? "%3d" : "  .", height_at((int)P.x + xx, (int)P.z + zz)); fprintf(stderr, "\n"); } }
                    cave_dry = true; cave_set(P.x, P.z, &cvx, &cvz, &cvy, &cvyaw);
                    cave_done = 1; if (getenv("CLIPS_SUN")) fprintf(stderr, "cave mouth %.1f %.1f y %d yaw %.2f\n", (double)cvx, (double)cvz, cvy, (double)cvyaw); fx = P.x; fy = P.y; fz = P.z; fyaw = P.yaw;
                }
            } else {                                                /* the descent from the sunrise sky: pitch down to the far view, the eye glides to the mouth of the cave (a glide in from behind and above), then the walk in */
                float u = sm((t - TG0) / (TG1 - TG0));
                P.flying = u < 1.0f; if (u < 1.0f) P.vx = P.vz = P.vy = 0;
                float bx = cvx - cosf(cvyaw) * 14.0f, bz = cvz - sinf(cvyaw) * 14.0f;        /* a point behind the mouth, at height */
                float e1 = sm((t - TG0) / 3.2f);                        /* first to above the approach ... */
                float ex = fx + (bx - fx) * e1, ez = fz + (bz - fz) * e1, ey = fy + ((float)cvy + 14.0f - fy) * e1;
                float e2 = sm((t - TG0 - 2.4f) / (TG1 - TG0 - 2.4f));   /* ... then down and in along the heading */
                if (u < 1.0f) { P.x = ex + (cvx - bx) * e2; P.z = ez + (cvz - bz) * e2; P.y = ey + ((float)cvy + 1.0f - ((float)cvy + 14.0f)) * e2; }
                { float d = cvyaw - fyaw; while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f; P.yaw = fyaw + d * sm((t - TG0) / 3.0f); }
                P.pitch = 1.0f + (-0.30f - 1.0f) * sm((t - TG0) / 2.0f); if (t > TG0 + 2.4f) P.pitch = -0.30f + (-0.12f + 0.30f) * e2;
                if (u >= 1.0f) {
                    static bool landed = false;
                    if (!landed) { landed = true; P.flying = false; P.x = cvx; P.z = cvz; P.y = (float)cvy + 1.0f; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; }
                    P.yaw = cvyaw; P.pitch = -0.12f; float r = (t - TG1) / 0.8f; if (r > 1) r = 1;
                    float q = 1.0f - sm((t - (TEND - 2.0f)) / 2.0f);                        /* the walk eases to a stop at the end */
                    in.ly = (int8_t)(80.0f * r * r * (3 - 2 * r) * q); if (getenv("CLIPS_SUN") && f % 15 == 0) { fprintf(stderr, "walk f %d ly %d z %.2f y %.2f fl %d col:", f, in.ly, (double)P.z, (double)P.y, P.flying); for (int dz = 0; dz >= -4; dz--) fprintf(stderr, " [%d %d %d]", get((int)P.x, (int)P.y - 1, (int)floorf(P.z) + dz), get((int)P.x, (int)P.y, (int)floorf(P.z) + dz), get((int)P.x, (int)P.y + 1, (int)floorf(P.z) + dz)); fprintf(stderr, "\n"); }
                }
            }
            runner_step(in);
            if (lg) fprintf(lg, "%d %.4f %.4f %.1f %.1f %.1f %.2f\n", f, (double)P.yaw, (double)P.pitch, (double)P.x, (double)P.y, (double)P.z, (double)h);
            grab();
        }
        if (lg) fclose(lg);
    }
    if (reel && !flow) {
        /* one take, 30 fps, 30 s, a steady film: no steering (one clear heading chosen before the take), CALM view (no bob), the eye eased and never steered.
           0-2.5 s Shadows (morning, low sun, a bare trunk in the foreground, a very slow push-in), 2.5-7.5 s Day to night (the camera nearly still while the
           hour sweeps 7.5 -> 19.5, then into dark), 7.5-12 s Torchlight (a walk between two torch posts, torch in hand), 12-17 s Storm (the
           walk eases to a stop, rain comes up, two bolts forced with storm_strike: one 70 blocks off, one 600), 17-21.5 s Aurora (a cut to a polar night: the eye is flown
           unseen to latitude 200+, a day whose roll is high, clear sky; a slow tilt up to the curtains; the game's own sky_aurora, no override), 21.5-25 s Far view
           (up to the highest ground, one eased quarter turn, sunrise), 25-30 s Cave (a cut to the mouth of a cave at noon, a walk down into it past wall torches). CLIPS_LOG=file gets yaw, pitch, x, y, z per frame. */
        cur_slot = -1;                                             /* a take that is not saved: no "DAY 2, GAME SAVED" at the sunrise's day roll */
        FILE *lg = getenv("CLIPS_LOG") ? fopen(getenv("CLIPS_LOG"), "w") : NULL;
        float peakx = x, peakz = z, peaky = 0, sx = 0, sy = 0, sz = 0, syaw = 0, spit = 0, y0 = P.yaw, x0 = P.x, z0 = P.z;
        /* showreel_oneshot: no cut. Each world swap is hidden in a crane move: the eye lifts to the empty sky (TL..TA, yaw and hour eased), the swap is made while only sky is in frame, and the eye comes down at the new place (yaw eased to the new heading). Storm 12-16, lift 16-17.5, aurora 17.5-22, far view 22-26.5 (ends tilting up), cave 26.5-32 */
        const float TS = 12.0f, TL = 16.0f, TA = one ? 17.5f : 17.0f, T1 = one ? 22.0f : 21.5f, T2 = one ? 26.5f : 25.0f; const float WALK = 90.0f, CAVEWALK = 80.0f;
        const float SKY = 1.5f; float lyaw0 = 0, lp0 = 0, lpy = 0, fy1 = 0, cyaw0 = 0, gr = 0, apz = 1; const float AH = 30.0f, CD = 3.6f, BK = 26.0f;   /* a crane: the eye is lifted AH blocks too, so no tree or slope is in frame at either side of a swap */   /* storm 12-17, aurora 17-21.5, far view 21.5-25, cave 25-30 */
        float auyaw = 0; int au_ok = 0;
        for (int f = 0; f < frames; f++) {
            input_t in = {0}; float t = (float)f / 30.0f;
            if (t < 2.5f) at_hour(6.7f);
            else if (t < 7.5f) { float u = (t - 2.5f) / 5.0f; at_hour(6.7f + u * 12.8f); }                 /* linear: the shadow turns at a steady rate */
            else if (t < 8.5f) at_hour(19.5f + (t - 7.5f) * 3.5f);                                        /* dusk into dark in a second, then night */
            else if (one && t >= TL && t < TA) { float h = 23.0f + 2.0f * sm((t - TL) / (TA - TL)); at_hour(h >= 24 ? h - 24 : h); }
            else if (t < TA) at_hour(23.0f);
            else if (t < T1) at_hour(1.0f);
            else if (t >= T2) at_hour(12.0f);
            else if (one && t >= T2 - 2.0f) at_hour(10.0f + 2.0f * sm((t - T2 + 2.0f) / 2.0f));
            else { float hs = one ? 1.4f : 0.5f, h = t < T1 + hs ? 1.0f + (t - T1) * (4.2f / hs) : 5.2f + (t - T1 - hs) * 2.2f; if (t >= T1 + hs && h > 10.0f) h = 10.0f; at_hour(h >= 24 ? h - 24 : h); }
            if (f == (int)(7.5f * 30)) { P.sel = 7; int nt = far_torches(P.x, P.z, P.yaw, 9.0f, 3.6f); if (getenv("CLIPS_SUN")) fprintf(stderr, "posts %d\n", nt); }
            if (t < TA) {
                float sp = t < 7.5f ? 0.0f : 127.0f;                                                       /* the push-in is a creep; the night walk a gentle step */
                if (t < 7.5f) { float u = t / 7.5f; P.x = x0 + cosf(y0) * 0.9f * u; P.z = z0 + sinf(y0) * 0.9f * u; P.vx = P.vz = 0; }   /* 0.12 blocks/s */
                else { float r = (t - 7.5f) / 1.2f; if (r > 1) r = 1; float q = t < TS ? 1.0f : 1.0f - (t - TS) / 2.5f; if (q < 0) q = 0; in.ly = (int8_t)(WALK * r * r * (3 - 2 * r) * q * q * (3 - 2 * q)); }
                P.yaw = y0; P.pitch = -0.15f;
                if (t >= TS && !(one && t >= TL)) {                /* the storm: rain comes up over a second and a half; the walk eases to a stop; the eye lifts a little. Two bolts forced on cue */
                    float u = (t - TS) / (TA - TS), w = (t - TS) / 1.5f; if (w > 1) w = 1;
                    climate_hold((int)(255.0f * w), 0);
                    P.pitch = -0.15f + 0.17f * (u * u * (3 - 2 * u));
                    if (f == (int)((TS + 2.0f) * 30)) storm_strike((int)(P.x + cosf(y0) * 70.0f), (int)(P.z + sinf(y0) * 70.0f), 70, 0x1234567u);
                    if (f == (int)((TS + 3.6f) * 30)) storm_strike((int)(P.x + cosf(y0) * 600.0f), (int)(P.z + sinf(y0) * 600.0f), 600, 0x7654321u);
                }
            }
            if (one && t >= TL && t < TA) {                    /* the lift: rain fades, the eye tilts up to the sky and turns to the heading it will have at the pole */
                if (f == (int)(TL * 30)) { lp0 = P.pitch; lpy = P.y; apz = climate_lat((int)P.z + 8) > climate_lat((int)P.z - 8) ? 1.0f : -1.0f; }
                float u = sm((t - TL) / (TA - TL));
                climate_hold((int)(255.0f * (1.0f - u)), 0);
                P.pitch = lp0 + (SKY - lp0) * u; P.flying = true; P.y = lpy + AH * u; P.vy = 0;
                { float aw = (apz > 0 ? 1.5708f : -1.5708f) + 3.14159f, d = aw - y0; while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f; P.yaw = y0 + d * u; lyaw0 = P.yaw; }   /* turn the back to the pole: the curtain is not in frame at the swap */ P.vx = P.vz = 0; P.fall_top = P.y;
            }
            if (f == (int)(TA * 30)) {                          /* a cut to a polar night: the sky cleared, a night of the northern lights (a day whose roll is high), the land at the pole's latitude.
                                                                   The eye is flown there unseen (the window streams with it, as the far view's flight does), then set down facing the pole */
                climate_hold(0, -1);
                int day = 1; for (; day < 4000; day++) if ((hash4(day, 0, 0, 91) & 255) >= 240) break;
                M.day = (uint32_t)day;
                float pz = climate_lat((int)P.z + 8) > climate_lat((int)P.z - 8) ? 1.0f : -1.0f;
                P.flying = true;
                for (int i = 0; i < 6000 && climate_lat((int)P.z) < 200; i++) {
                    P.z += pz * 2.0f; P.vx = P.vz = P.vy = 0; P.fall_top = P.y; P.flying = true; at_hour(1.0f);
                    input_t zi = {0}; runner_step(zi);
                    if (lg && i % 100 == 0) fprintf(lg, "# fly %d z %.1f lat %d\n", i, (double)P.z, climate_lat((int)P.z));
                }
                {                                               /* open ground: dry, nothing overhead, no tree or wall within 4 blocks that would crowd the sky toward the pole */
                    int bx = (int)P.x, bz = (int)P.z, bc = 1 << 30;
                    for (int dx = -14; dx <= 14; dx++) for (int dz = -14; dz <= 14; dz++) {
                        int tx = (int)P.x + dx, tz = (int)P.z + dz;
                        if (!in_window(tx - 5, tz - 5) || !in_window(tx + 5, tz + 5)) continue;
                        int h = height_at(tx, tz), c = dx * dx + dz * dz;
                        if (get(tx, h, tz) == WATER || get(tx, h + 1, tz) == WATER) c += 100000;
                        for (int ax = -4; ax <= 4; ax++) for (int az = -4; az <= 4; az++) for (int y = h + 1; y <= h + 14; y++) if (get(tx + ax, y, tz + az) != AIR) c += 400;
                        if (c < bc) { bc = c; bx = tx; bz = tz; }
                    }
                    P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f;
                }
                int gh2 = height_at((int)P.x, (int)P.z);
                gr = (float)gh2 + 1.0f; P.flying = one; P.y = gr + (one ? AH : 0.0f); P.vx = P.vz = P.vy = 0; P.fall_top = P.y;
                auyaw = pz > 0 ? 1.5708f : -1.5708f; if (one) { P.yaw = lyaw0; P.pitch = SKY; } else { P.yaw = auyaw; P.pitch = -0.02f; } sx = P.x;
                for (int i = 0; i < 60; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.yaw = one ? lyaw0 : auyaw; if (one) P.pitch = SKY; at_hour(1.0f); input_t zi = {0}; runner_step(zi); toast_clear(); }
                au_ok = sky_aurora(); if (getenv("CLIPS_SUN")) fprintf(stderr, "wet %d space %d tod %u aurora %d lat %d day %d at %.1f %.1f ground %d\n", climate_wet(), (int)mood.space, (unsigned)M.tod, au_ok, climate_lat((int)P.z), day, (double)P.x, (double)P.z, gh2);
            }
            if (t >= TA && t < T1) M.tod += (uint32_t)(f - (int)(TA * 30));   /* the night clock runs: the curtains shimmer and drift as in play */
            if (t >= TA && t < T1) {                            /* the aurora: the eye tilts up to the curtains, eased */
                float u = (t - TA) / (T1 - TA); u = u * u * u * (u * (u * 6 - 15) + 10);
                if (one) { float v = (t - TA) / (T1 - TA), w = sm((v - 0.3f) / 0.7f), dn = sm(v / 0.55f);     /* down first (the back to the pole), then the pan round to the curtains */
                    P.yaw = auyaw + 3.14159f * (1.0f - w); P.pitch = SKY + (0.32f - SKY) * sm(v / 0.8f); P.flying = dn < 1.0f; P.y = gr + AH * (1.0f - dn); }
                else { P.yaw = auyaw; P.pitch = -0.02f + 0.34f * u; } toast_clear(); P.vx = P.vz = 0; P.fall_top = P.y;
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
                if (one && u > 0.55f) { float w = sm((u - 0.55f) / 0.45f); P.pitch = -0.5f + (SKY + 0.5f) * w; }       /* the last second: the eye tilts up to the sky */
                fy1 = P.yaw;
            }
            if (f == (int)(T2 * 30)) {                            /* the window has moved with the flight: the cave is made here, in it, and settles unseen for a second */
                cave_set(P.x, P.z, &cvx, &cvz, &cvy, &cvyaw);
                P.flying = one; P.x = cvx - (one ? cosf(cvyaw) * BK : 0.0f); P.z = cvz - (one ? sinf(cvyaw) * BK : 0.0f); P.y = (float)cvy + 1.0f + (one ? AH : 0.0f); P.vx = P.vz = P.vy = 0; P.fall_top = P.y; P.yaw = one ? fy1 : cvyaw; P.pitch = one ? SKY : -0.12f; cyaw0 = fy1;
                for (int i = 0; i < 40; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.yaw = one ? fy1 : cvyaw; if (one) P.pitch = SKY; at_hour(12.0f); input_t z0i = {0}; runner_step(z0i); }
            }
            if (t >= T2) {
                float r = (t - T2 - (one ? CD - 0.2f : 0.0f)) / 0.8f; if (r < 0) r = 0; if (r > 1) r = 1; in.ly = (int8_t)(CAVEWALK * r * r * (3 - 2 * r)); P.yaw = cvyaw; P.pitch = -0.12f;
                if (one) { float u = sm((t - T2) / CD), d = cvyaw - cyaw0; P.flying = u < 1.0f; P.y = (float)cvy + 1.0f + AH * (1.0f - u); P.x = cvx - cosf(cvyaw) * BK * (1.0f - u); P.z = cvz - sinf(cvyaw) * BK * (1.0f - u); while (d > 3.14159f) d -= 6.28318f; while (d < -3.14159f) d += 6.28318f; P.yaw = cyaw0 + d * u; P.pitch = SKY + (-0.12f - SKY) * u; }
            }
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
