/*
 * hal_mock.c - land for the design mock screens (blank/mock/mock.py, BLANK.md sections 5-8). LK_DEV only; a picture tool, no game behaviour.
 *
 * Builds a small scene from the game's own set_block, mobs and renderer (no HUD), and writes the frame as PPM: NAME.ppm, and for a scene with
 * something the mock draws as a faint overlay, NAME_VARIANT.ppm with those blocks really placed (the mock diffs the two to find where the
 * overlay goes). The land is seed 4242, as the capture scenes (hal_capture.c).
 *
 * usage: build/mockland DIR [SCENE...]     scenes: morning meeting dusk lineup   (MOCK_KG=60 sets the animal's mass in kg in `meeting`)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

#ifndef LK_DEV
#error "hal_mock.c needs an LK_DEV build"
#endif

static uint16_t lcd[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

static const char *out;
static float pin_hour;
static bool hover;                                  /* the eye held above the ground (a still camera on a rise) */
static void step(void) { input_t in = {0}; runner_step(in); }
static void at_hour(float h)
{
    int set0 = night_start(), L = LK_DAY_LEN;
    if (h >= 6 && h < 19) M.tod = (uint32_t)((h - 6) / 13 * (float)set0);
    else { float n = h >= 19 ? h - 19 : h + 5; M.tod = (uint32_t)(set0 + n / 11 * (float)(L - set0)); }
}
static void hold(int n) { for (int i = 0; i < n; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = hover; at_hour(pin_hour); step(); } }
static void stand(float x, float y, float z, float yaw, float pitch)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false; P.yaw = yaw; P.pitch = pitch;
    world_load(P.x, P.z); world_load_finish();
}
static void snap(const char *name)
{
    static uint16_t fb[SCREEN_W * SCREEN_H];
    render_cap_nohud = true; tgt_y = -1;
    game_render_full(fb);
    render_cap_nohud = false;
    char path[512]; snprintf(path, sizeof path, "%s/%s.ppm", out, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = fb[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("%s\n", path);
}

/* a flat green square around (cx, cz): grass at gy-1, air above; the land beyond is the seed's own */
static int cx, cz, gy;
static void flat_field(int r)
{
    for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) {
        set_block(cx + dx, gy - 3, cz + dz, DIRT); set_block(cx + dx, gy - 2, cz + dz, DIRT); set_block(cx + dx, gy - 1, cz + dz, GRASS);
        for (int y = gy; y < gy + 14 && y < WH; y++) set_block(cx + dx, y, cz + dz, AIR);
    }
}
static bool flat_at(int x, int z, int r)                                   /* within one block of height over the square, dry land */
{
    int h = height_at(x, z);
    if (h < SEA + 2) return false;
    for (int dz = -r; dz <= r; dz += 2) for (int dx = -r; dx <= r; dx += 2) { int d = height_at(x + dx, z + dz) - h; if (d < -1 || d > 1) return false; }
    return true;
}
static void start(float hour, int nth, int r)                              /* the nth flat meadow (r blocks round) of the seed's start */
{
    hover = false;
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);
    M.start = M.season = 1 + SUMMER;
    svc_day = 9056;
    for (int i = 0; i < 10; i++) step();
    pin_hour = hour;
    int sx = ffloor(M.sx), sz = ffloor(M.sz), found = 0;
    cx = sx; cz = sz;
    for (int rr = 6; rr < 300 && found <= nth; rr += 3)
        for (int a = 0; a < 24 && found <= nth; a++) {
            int x = sx + (int)(cosf((float)a * 0.2618f) * (float)rr), z = sz + (int)(sinf((float)a * 0.2618f) * (float)rr);
            if (!in_window(x, z) || !flat_at(x, z, r)) continue;
            if (found++ == nth) { cx = x; cz = z; }
        }
    fprintf(stderr, "meadow %d at %d %d (start %d %d)\n", nth, cx, cz, sx, sz);
    world_load((float)cx, (float)cz); world_load_finish();
    gy = height_at(cx, cz) + 1;
}
static void blk(int x0, int y0, int z0, int x1, int y1, int z1, int b)
{
    for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) set_block(cx + x, gy + y, cz + z, b);
}
static void settle(void) { hold(200); toast_clear(); hold(4); }

/* ---- morning: a hut, a bean field, a short line of stakes with the east end open ---- */
static void scene_morning(void)                                              /* the view looks north (+x); east is to the right (+z) */
{
    start(9.5f, 0, 14);
    flat_field(18);
    blk(5, 0, -14, 10, 3, -9, PLANKS); blk(6, 0, -13, 9, 2, -10, AIR); blk(5, 4, -14, 10, 4, -9, LOG);   /* the hut, west of the field */
    blk(7, 0, -9, 8, 1, -9, AIR);                                            /* its door, toward the field */
    blk(3, -1, -4, 10, -1, 4, DIRT);                                         /* the field */
    for (int z = -4; z <= 4; z++) for (int x = 3; x <= 10; x++) set_block(cx + x, gy, cz + z, CROP0 + ((x + z) & 1) + ((x >> 2) & 1));
    for (int z = -6; z <= 0; z += 2) blk(12, 0, z, 12, 1, z, LOG);           /* the stakes along the north side; the east end (right) is open */
    stand((float)cx - 5.5f, (float)gy + 8.0f, (float)cz - 1.5f, 0.0f, -0.78f); hover = true;
    settle();
    snap("morning");
}

/* ---- meeting: one big grazer 12 blocks off by a bush ---- */
static void put_grazer(float kg, float x, float z, float ang)
{
    mobs_clear();
    mob_t *m = &mobs[0];
    memset(m, 0, sizeof *m);
    m->gene = (uint8_t)lroundf(255.0f * log10f(kg / 0.1f) / 3.7f); m->home = (uint8_t)(getenv("MOCK_HOME") ? atoi(getenv("MOCK_HOME")) : 8 << 4 | 12);
    m->type = (uint8_t)kind_type(m->gene); m->hp = 10;
    m->x = x; m->z = z; m->y = (float)gy; m->mx = cosf(ang); m->mz = sinf(ang); m->fed = 200;
}
static void scene_meeting(void)
{
    start(11.0f, 0, 14);
    M.start = M.season = 1 + AUTUMN;                                        /* late autumn */
    flat_field(18);
    float kg = getenv("MOCK_KG") ? (float)atof(getenv("MOCK_KG")) : 150.0f;
    blk(14, 0, 2, 16, 1, 4, LEAVES); blk(15, 2, 3, 15, 2, 3, LEAVES);        /* the bush */
    blk(18, 0, -6, 19, 0, -5, LEAVES);
    stand((float)cx + 0.5f, (float)gy, (float)cz + 0.5f, 0.1f, -0.16f);
    settle();
    snap("meeting_empty");                                                   /* without the animal: the mock diffs it to find where it stands */
    put_grazer(kg, (float)cx + 12.5f, (float)cz + 1.2f, 2.6f);              /* 12 blocks off, its head turned toward us */
    snap("meeting");
    eye_t e;                                                                 /* the same eyes with a 3x lens, aimed at the animal (the camera's own zoom) */
    view_eye(&e);
    float dx = mobs[0].x - e.x, dz = mobs[0].z - e.z, dy = mobs[0].y + 0.6f - e.y;
    e.yaw = atan2f(dz, dx); e.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)); e.th /= 3.0f;
    eye_over = &e; snap("meeting_zoom"); eye_over = NULL;
}

/* ---- dusk: a river bend, a hut, and (variants) the stakes and the trail really placed ---- */
static void water_cell(int x, int z) { set_block(cx + x, gy - 1, cz + z, WATER); set_block(cx + x, gy - 2, cz + z, WATER); set_block(cx + x, gy - 3, cz + z, SAND); }
static void scene_dusk(void)                                                 /* the view looks +x from above; the river runs away from us (x) and bends right (z); the trail crosses it */
{
    start(getenv("MOCK_HOUR") ? (float)atof(getenv("MOCK_HOUR")) : 19.3f, 0, 14);
    stand((float)cx - 8.5f, (float)gy + 8.0f, (float)cz + 1.0f, 0.0f, -0.52f); hover = true;
    flat_field(18);
    for (int x = -8; x <= 4; x++) for (int z = 0; z <= 2; z++) water_cell(x, z);            /* the river comes toward us ... */
    for (int x = 2; x <= 4; x++) for (int z = 3; z <= 9; z++) water_cell(x, z);            /* ... and bends away to the right */
    for (int x = -1; x <= 1; x++) for (int z = 0; z <= 2; z++) set_block(cx + x, gy - 1, cz + z, SAND);   /* the ford */
    blk(4, 0, -9, 7, 3, -6, PLANKS); blk(5, 0, -8, 6, 2, -7, AIR); blk(4, 4, -9, 7, 4, -6, LOG);   /* the hut */
    blk(3, 0, -5, 3, 0, -5, TORCH); blk(3, 1, -5, 3, 1, -5, TORCH);
    settle();
    eye_t e; view_eye(&e); e.th *= 1.5f; eye_over = &e;                                     /* a wide lens, so a near camera still holds the whole bend */
    snap("dusk");
    static const int sx[6] = { -12, -10, -8, -6, -4, -2 };
    for (int i = 0; i < 6; i++) blk(2, 0, sx[i], 2, 0, sx[i], LOG);                         /* the stake line on the near bank */
    settle(); snap("dusk_stakes");
    for (int i = 0; i < 6; i++) blk(2, 0, sx[i], 2, 0, sx[i], AIR);
    for (int z = -10; z <= 8; z += 2) { set_block(cx, gy - 1, cz + z, GRAVEL); set_block(cx + 1, gy - 1, cz + z + 1, GRAVEL); }   /* the hoof-prints */
    settle(); snap("dusk_trail");
    eye_over = NULL;
}
static void scene_lineup(void)
{
    start(11.0f, 0, 14);
    flat_field(18);
    stand((float)cx + 0.5f, (float)gy, (float)cz + 0.5f, 0.0f, -0.06f);
    settle();
    static const int hm[6][2] = {{12,12},{14,3},{14,12},{8,12},{3,12},{8,3}};
    mobs_clear();
    for (int i = 0; i < 6; i++) {
        mob_t *m = &mobs[i]; memset(m, 0, sizeof *m);
        m->gene = (uint8_t)lroundf(255.0f * log10f((getenv("MOCK_KG") ? (float)atof(getenv("MOCK_KG")) : 100.0f) / 0.1f) / 3.7f); m->home = (uint8_t)(hm[i][0] << 4 | hm[i][1]); m->type = (uint8_t)kind_type(m->gene); m->hp = 10;
        m->x = (float)cx + 9.5f; m->z = (float)cz + (float)i * 2.2f - 5.5f; m->y = (float)gy; m->mx = 0; m->mz = 1; m->fed = 200;
        fprintf(stderr, "lineup %d: home %d,%d type %d called %s\n", i, hm[i][0], hm[i][1], m->type, kind_called(m->type, m->gene, m->home));
    }
    snap("lineup");
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: mockland DIR [morning|meeting|dusk|lineup]\n"); return 2; }
    out = argv[1]; mkdir(out, 0755);
    runner_init();
    for (int i = 0; i < 3; i++) step();
    for (int a = 2; a < argc || (argc == 2 && a == 2); a++) {
        const char *s = argc == 2 ? "all" : argv[a];
        bool all = !strcmp(s, "all");
        if (all || !strcmp(s, "morning")) scene_morning();
        if (all || !strcmp(s, "meeting")) scene_meeting();
        if (all || !strcmp(s, "dusk")) scene_dusk();
        if (!strcmp(s, "lineup")) scene_lineup();
        if (all) break;
    }
    return 0;
}
