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
static cap_ray_t rays_[RW * RH];                                           /* the depth pass for the visor mock: what each traced ray hit */
static uint8_t traced_[RW * RH], spr_[RW * RH];
static void on_ray_(const cap_ray_t *r) { if ((unsigned)r->i < RW && (unsigned)r->j < RH) { rays_[r->j * RW + r->i] = *r; traced_[r->j * RW + r->i] = 1; } }
static void on_sprite_(int i, int j) { if ((unsigned)i < RW && (unsigned)j < RH) spr_[j * RW + i] = 1; }
static void snap(const char *name)
{
    eye_t eye; if (eye_over) eye = *eye_over; else view_eye(&eye);
    static uint16_t fb[SCREEN_W * SCREEN_H];
    memset(traced_, 0, sizeof traced_); memset(spr_, 0, sizeof spr_);
    render_cap_ray = on_ray_; render_cap_sprite = on_sprite_;
    render_cap_nohud = true; tgt_y = -1;
    game_render_full(fb);
    render_cap_nohud = false; render_cap_ray = NULL; render_cap_sprite = NULL;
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
    snprintf(path, sizeof path, "%s/%s_dep.ppm", out, name);              /* R,G: distance in 1/64 blocks (65535 none); B: 0 sky, 1 block, 2 far view, 4 water, +8 a creature */
    f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    static unsigned char pos[SCREEN_W * SCREEN_H * 3];
    for (int y = 0; y < SCREEN_H; y++) for (int x = 0; x < SCREEN_W; x++) {
        int i = x / LK_SCALE, j = y / LK_SCALE, q = -1, bd = 1 << 30;
        for (int r = 0; r <= 8 && q < 0; r++)
            for (int dj = -r; dj <= r; dj++) for (int di = -r; di <= r; di++) {
                int ii = i + di, jj = j + dj;
                if ((unsigned)ii >= RW || (unsigned)jj >= RH || !traced_[jj * RW + ii]) continue;
                int d = di * di + dj * dj;
                if (d < bd) { bd = d; q = jj * RW + ii; }
            }
        int dv = 65535, kd = 0;
        if (q >= 0 && rays_[q].path) { dv = (int)((float)rays_[q].t / (float)ONE * 64.0f + 0.5f); if (dv > 65534) dv = 65534; kd = rays_[q].path; }
        if (spr_[j * RW + i]) kd |= 8;
        fputc(dv >> 8, f); fputc(dv & 255, f); fputc(kd, f);
        pos[(y * SCREEN_W + x) * 3] = (unsigned char)255; pos[(y * SCREEN_W + x) * 3 + 1] = pos[(y * SCREEN_W + x) * 3 + 2] = 0;
        if (dv < 65535) {                                                 /* where the ray hit, as fractions of a block: the edges of the blocks are where two of them are 0 */
            float cyw = cosf(eye.yaw), syw = sinf(eye.yaw), cp = cosf(eye.pitch), sp = sinf(eye.pitch);
            float fx = cyw * cp, fy = sp, fz = syw * cp, rx = -syw, rz = cyw, ux = -cyw * sp, uy = cp, uz = -syw * sp;
            float tv = eye.th * (float)RH / (float)RW;
            float b = eye.th * ((2.0f * (float)x + 1.0f) * (1.0f / SCREEN_W) - 1.0f), a = tv * (1.0f - (2.0f * (float)y + 1.0f) * (1.0f / SCREEN_H));
            float s = (float)dv / 64.0f;
            float dx_ = fx + rx * b + ux * a, dy_ = fy + uy * a, dz_ = fz + rz * b + uz * a;
            float hx = eye.x + dx_ * s, hy = eye.y + dy_ * s, hz = eye.z + dz_ * s;
            {                                                              /* the face the ray hit lies in a whole-number plane: put the hit exactly on it (a ray's distance is only known per 2x2 rays) */
                float h3[3] = {hx, hy, hz}, e3[3] = {eye.x, eye.y, eye.z}, d3[3] = {dx_, dy_, dz_}; int bk = 0; float bf = 2;
                for (int k = 0; k < 3; k++) { float fr = fabsf(h3[k] - roundf(h3[k])); if (fr < bf) { bf = fr; bk = k; } }
                if (bf < 0.3f && fabsf(d3[bk]) > 1e-3f) {
                    float s2 = (roundf(h3[bk]) - e3[bk]) / d3[bk];
                    if (s2 > 0 && fabsf(s2 - s) < 0.25f * s + 0.3f) { hx = eye.x + dx_ * s2; hy = eye.y + dy_ * s2; hz = eye.z + dz_ * s2; }
                }
            }
            unsigned char *o = &pos[(y * SCREEN_W + x) * 3];
            o[0] = (unsigned char)((hx - floorf(hx)) * 255.0f); o[1] = (unsigned char)((hy - floorf(hy)) * 255.0f); o[2] = (unsigned char)((hz - floorf(hz)) * 255.0f);
            if (getenv("MOCK_POSDBG") && x % 40 == 0 && y % 40 == 0) fprintf(stderr, "px %d,%d d=%.1f hit %.2f %.2f %.2f\n", x, y, s, hx, hy, hz);
        }
    }
    fclose(f);
    snprintf(path, sizeof path, "%s/%s_pos.ppm", out, name);              /* R,G,B: the fractional parts of the hit's x, y, z (0 = a block boundary) */
    f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H); fwrite(pos, 1, sizeof pos, f); fclose(f);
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
    static const int sx[6] = { -3, -1, 1, 3, 5, 7 };
    {   /* where the posts are on the screen (the visor mock draws them as ghosts itself): 6 pixels of x, y, size per post, as dusk_posts.ppm */
        eye_t pe = *eye_over;
        float cyw = cosf(pe.yaw), syw = sinf(pe.yaw), cp = cosf(pe.pitch), sp = sinf(pe.pitch), tv = pe.th * (float)RH / (float)RW;
        float fx = cyw * cp, fy = sp, fz = syw * cp, rx = -syw, rz = cyw, ux = -cyw * sp, uy = cp, uz = -syw * sp;
        char pp[512]; snprintf(pp, sizeof pp, "%s/dusk_posts.ppm", out); FILE *pf = fopen(pp, "wb");
        if (pf) {
            fprintf(pf, "P6\n12 1\n255\n");
            for (int i = 0; i < 6; i++) {
                float wx = (float)(cx + sx[i]) + 0.5f - pe.x, wy = (float)gy + 0.5f - pe.y, wz = (float)(cz - 3) + 0.5f - pe.z;
                float zc = wx * fx + wy * fy + wz * fz, b = (wx * rx + wz * rz) / zc, a = (wx * ux + wy * uy + wz * uz) / zc;
                int px_ = (int)((b / pe.th + 1.0f) * 0.5f * SCREEN_W), py_ = (int)((1.0f - a / tv) * 0.5f * SCREEN_H), sz = (int)(SCREEN_W * 0.5f / pe.th / zc * 4.0f);
                fputc(px_ >> 8, pf); fputc(px_ & 255, pf); fputc(sz > 255 ? 255 : sz, pf); fputc(py_ >> 8, pf); fputc(py_ & 255, pf); fputc(0, pf);
            }
            fclose(pf);
        }
    }
    for (int i = 0; i < 6; i++) blk(sx[i], 0, -3, sx[i], 0, -3, LOG);                         /* the stake line, across the trail */
    settle(); snap("dusk_stakes");
    for (int i = 0; i < 6; i++) blk(sx[i], 0, -3, sx[i], 0, -3, AIR);
    for (int z = -10; z <= 8; z += 2) { set_block(cx, gy - 1, cz + z, GRAVEL); set_block(cx + 1, gy - 1, cz + z + 1, GRAVEL); }   /* the hoof-prints */
    settle(); snap("dusk_trail");
    eye_over = NULL;
}

/* ---- match: a river ford seen from above (about 45 degrees); what the player built, a herd and hunters are added in steps so the mock can diff them out ---- */
static void put_mob(int i, int type, float kg, int home, float x, float z, float ang, int pad0)
{
    mob_t *m = &mobs[i]; memset(m, 0, sizeof *m);
    m->gene = (uint8_t)lroundf(255.0f * log10f(kg / 0.1f) / 3.7f); m->home = (uint8_t)home;
    m->type = (uint8_t)type; if (type != MOB_FOX) m->type = (uint8_t)kind_type(m->gene);
    m->hp = 10; m->x = x; m->z = z; m->y = (float)gy; m->mx = cosf(ang); m->mz = sinf(ang); m->fed = 200; m->pad0 = (uint8_t)pad0;
    if (type == MOB_FOX) m->body = (uint8_t)(1 + (i & 1));
}
static void scene_match(void)
{
    start(getenv("MOCK_HOUR") ? (float)atof(getenv("MOCK_HOUR")) : 19.5f, 0, 14);
    flat_field(18);
    for (int x = -1; x <= 1; x++) for (int z = -16; z <= 16; z++) water_cell(x, z);       /* the river, across the view */
    for (int x = -1; x <= 1; x++) for (int z = -2; z <= 1; z++) set_block(cx + x, gy - 1, cz + z, SAND);   /* the ford */
    for (int z = -16; z <= 16; z++) if (z < -3 || z > 2) { set_block(cx - 2, gy - 1, cz + z, SAND); set_block(cx + 2, gy - 1, cz + z, SAND); }
    blk(5, 0, -3, 7, 0, 3, DIRT); blk(5, 1, -2, 7, 1, 2, DIRT); blk(6, 2, -1, 6, 2, 1, DIRT); blk(6, 3, 0, 6, 3, 0, DIRT);   /* their nest mound */
    blk(7, 0, -5, 7, 0, -5, LEAVES); blk(8, 0, 4, 8, 0, 5, LEAVES);
    stand((float)cx - 9.3f, (float)gy + 10.5f, (float)cz + 0.5f, 0.0f, -1.0f); hover = true;
    settle();
    eye_t e; view_eye(&e); e.th = 0.75f; eye_over = &e;
    mobs_clear();
    snap("match_base");
    blk(-3, 0, -2, -3, 0, -2, LOG); blk(-3, 0, 3, -3, 0, 3, LOG); blk(-2, 0, 6, -2, 0, 6, LOG);   /* the posts */
    blk(-4, 0, -7, -3, 1, -6, PLANKS); blk(-4, 2, -7, -3, 2, -6, LOG);    /* the hut */
    settle(); mobs_clear();
    snap("match_built");
    static const float hx[3] = { 2.5f, 3.3f, 2.2f }, hz[3] = { -4.0f, -1.5f, 1.0f };      /* the herd, on the far bank */
    for (int i = 0; i < 3; i++) put_mob(i, 0, 420.0f - 60.0f * (float)i, 140, (float)cx + hx[i], (float)cz + hz[i] + 0.5f, 3.4f - (float)i, 0);
    static const float ux[4] = { 4.2f, 4.6f, 3.8f, 3.7f }, uz[4] = { -6.0f, 5.0f, 2.5f, -3.0f };   /* the hunters; the third is crouched */
    for (int i = 0; i < 4; i++) put_mob(3 + i, MOB_FOX, 70.0f, 1 << 4 | 1, (float)cx + ux[i], (float)cz + uz[i] + 0.5f, 3.3f, i == 2 ? 4 : 0);
    snap("match");
    mobs[5].pad0 = 0; snap("match_stand");                                   /* the crouched hunter standing: the mock measures the pose difference */
    mobs[5].pad0 = 4;
    FILE *f; char pp[512]; snprintf(pp, sizeof pp, "%s/match_meta.txt", out);
    if ((f = fopen(pp, "w"))) {
        fprintf(f, "eye %f %f %f %f %f %f\n", e.x, e.y, e.z, e.yaw, e.pitch, e.th);
        for (int i = 0; i < 7; i++) fprintf(f, "mob %d %f %f %f %d\n", mobs[i].type == MOB_FOX, mobs[i].x, mobs[i].y, mobs[i].z, mobs[i].pad0 & 4);
        fclose(f);
    }
    eye_over = NULL;
}

/* ---- map: the planet from high above. The far fog (56 blocks) would hide it from a camera, so the mock reads the land's own functions: one pixel a 4x4-block cell,
   R height x4, G flags (1 sea, 2 river, 4 sand, 8 snow, look << 4), B trees x? ---- */
static void scene_map(void)
{
    start(17.0f, 0, 14);
    int mx = getenv("MOCK_MAPX") ? atoi(getenv("MOCK_MAPX")) : cx - 248, mz = getenv("MOCK_MAPZ") ? atoi(getenv("MOCK_MAPZ")) : cz + 48;
    char pp[512]; snprintf(pp, sizeof pp, "%s/map_world.ppm", out);
    FILE *f = fopen(pp, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_H; j++) for (int i = 0; i < SCREEN_W; i++) {
        int x = mx + (i - SCREEN_W / 2) * 4, z = mz + (j - SCREEN_H / 2) * 4;
        int h = height_at(x, z), fl = 0, tr = 0;
        if (h < SEA) fl |= 1;
        if (river_bed(x, z)) fl |= 2;
        if (desert_at(x, z) || h <= SEA + 1) fl |= 4;
        if (snow_at(x, z)) fl |= 8;
        fl |= (climate_look(x, z, 1) & 3) << 4;
        { int tx, tz, st; if (tree_of_cell(x / 6, z / 6, &tx, &tz, &st) > 0) tr = 3; }
        fputc(h * 4 > 255 ? 255 : h * 4, f); fputc(fl, f); fputc(tr > 3 ? 3 : tr, f);
    }
    fclose(f);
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
        if (all || !strcmp(s, "match")) scene_match();
        if (all || !strcmp(s, "map")) scene_map();
        if (!strcmp(s, "lineup")) scene_lineup();
        if (all) break;
    }
    return 0;
}
