/*
 * hal_capture.c - frame capture: one frozen frame of the real renderer split into passes (LK_DEV only).
 *
 * For each scene (a fixed seed, camera and time of day) it steps the game to a still frame, takes one more step to read the game's own dirty
 * rectangles, then draws the frame once more with render.c's capture hooks on: every ray the draw traces reports what ended it (real blocks, the
 * far view's height grid, sky, water), how far, its light, whether the sun-shadow march shadowed it, and its tile's raw colour. The frame is not
 * traced ray by ray: the renderer traces a coarse lattice and fills the cells between (render.c, coarse_row), so a pass holds what the
 * rays traced, each copied to the pixels nearest to it; rays.png says which rays were really traced. Nothing is drawn or computed here
 * that the renderer does not compute.
 *
 * usage: build/capture [OUT_DIR [SCENE...]]   (default build/capture; writes PGM/PPM, `make capture-lk` turns them into PNG and writes meta.json)
 * scenes: meadow_day forest_dusk cave_torch shore_night vista_far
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
#include "lightkeep.h"

#ifndef LK_DEV
#error "hal_capture.c needs an LK_DEV build"
#endif

enum { PW = SCREEN_W, PH = SCREEN_H };
static uint16_t lcd[PW * PH], full[PW * PH];
static uint8_t dmask[PW * PH];
static bool dirty_on;
static int frames;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) {
        memcpy(&lcd[y * PW + r.x], &fb[y * PW + r.x], (size_t)r.w * 2);
        if (dirty_on) memset(&dmask[y * PW + r.x], 255, (size_t)r.w);
    }
}

static void step(void) { input_t in = {0}; runner_step(in); frames++; }
static void idle(int n) { while (n--) step(); }

/* ---------- the rays of one frame ---------- */
static cap_ray_t ray[RW * RH];
static uint8_t traced[RW * RH], spr[RW * RH];
static long n_rays, n_steps, n_far, n_far_steps, n_marches, n_shadowed;
static void on_ray(const cap_ray_t *r)
{
    if ((unsigned)r->i >= RW || (unsigned)r->j >= RH) return;
    ray[r->j * RW + r->i] = *r; traced[r->j * RW + r->i] = 1;
    n_rays++; n_steps += r->steps; n_far_steps += r->far_steps; n_marches += r->marches;
    if (r->far_steps) n_far++;
    if (r->shadow == 2) n_shadowed++;
}
static int far_probe;
static void probe_ray(const cap_ray_t *r) { far_probe += r->path == 2; }
static void on_sprite(int i, int j) { if ((unsigned)i < RW && (unsigned)j < RH) spr[j * RW + i] = 1; }

/* ---------- files ---------- */
static const char *out;
static void put_pnm(const char *scene, const char *name, int ch, const uint8_t *px)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s/%s.%s", out, scene, name, ch == 3 ? "ppm" : "pgm");
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P%d\n%d %d\n255\n", ch == 3 ? 6 : 5, PW, PH);
    fwrite(px, 1, (size_t)PW * PH * (size_t)ch, f);
    fclose(f);
}
static void rgb_of(uint16_t c, uint8_t *o) { o[0] = (uint8_t)((c >> 11) * 255 / 31); o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); o[2] = (uint8_t)((c & 31) * 255 / 31); }

/* ---------- scenes ---------- */
typedef struct { const char *name; float hour; } scene_t;
static const scene_t scenes[] = {{"meadow_day", 11.0f}, {"forest_dusk", 19.15f}, {"cave_torch", 12.0f}, {"shore_night", 23.0f}, {"vista_far", 10.0f}};
#define NSCENE (int)(sizeof scenes / sizeof scenes[0])

static void at_hour(float h)                               /* the day's clock: dawn (6) at 0, dusk (19) at night_start() */
{
    int set0 = night_start(), L = LK_DAY_LEN;
    if (h >= 6 && h < 19) M.tod = (uint32_t)((h - 6) / 13 * (float)set0);
    else { float n = h >= 19 ? h - 19 : h + 5; M.tod = (uint32_t)(set0 + n / 11 * (float)(L - set0)); }
}
static void stand(float x, float y, float z, float yaw, float pitch)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    P.yaw = yaw; P.pitch = pitch;
    world_load(P.x, P.z);
    world_load_finish();
}
static float pin_hour;                                     /* the clock held at this hour while a scene settles */
static bool hover_on;
static void hold(int n) { for (int i = 0; i < n; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = hover_on; at_hour(pin_hour); step(); } }

static int logs_near(int x, int z)                         /* tree trunks in the 21 x 21 round a column */
{
    int n = 0;
    for (int dz = -10; dz <= 10; dz++)
        for (int dx = -10; dx <= 10; dx++) {
            int h = colh_at(x + dx, z + dz);
            for (int y = h - 1; y > h - 14 && y > 0; y--) { int b = get(x + dx, y, z + dz) & BM; if (b == LOG || b == LOG_X || b == LOG_Z) { n++; break; } }
        }
    return n;
}
static bool flat(int x, int z, int r)
{
    int h = height_at(x, z);
    if (h < SEA + 2) return false;
    for (int dz = -r; dz <= r; dz += 2) for (int dx = -r; dx <= r; dx += 2) { int d = height_at(x + dx, z + dz) - h; if (d < -1 || d > 1) return false; }
    return true;
}

static void place_scene(int s)
{
    int sx = ffloor(M.sx), sz = ffloor(M.sz);
    switch (s) {
    case 0: {                                              /* open grass, no trunks near */
        for (int r = 6; r < 70; r += 2)
            for (int a = 0; a < 16; a++) {
                int x = sx + (int)(cosf((float)a * 0.3927f) * (float)r), z = sz + (int)(sinf((float)a * 0.3927f) * (float)r);
                if (flat(x, z, 8) && logs_near(x, z) <= 1) { stand((float)x + 0.5f, (float)height_at(x, z) + 1.0f, (float)z + 0.5f, 0.6f, -0.08f); return; }
            }
        stand(M.sx, (float)height_at(sx, sz) + 1.0f, M.sz, 0.6f, -0.08f); return; }
    case 1: {                                              /* the thickest wood in reach */
        int bx = sx, bz = sz, best = -1;
        for (int z = sz - 90; z <= sz + 90; z += 6)
            for (int x = sx - 90; x <= sx + 90; x += 6) {
                if (!in_window(x, z) || height_at(x, z) < SEA + 1) continue;
                int n = logs_near(x, z);
                if (n > best) { best = n; bx = x; bz = z; }
            }
        float by = (float)height_at(bx, bz) + 1.0f, yaw = 0, bs = -1;
        for (int q = 0; q < 16; q++) {                    /* the way with the longest clear run at eye height and the most trunks beside it */
            float a = (float)q * 0.3927f; int run = 0, tr = 0;
            for (int d = 1; d < 24; d++) {
                int x = ffloor((float)bx + 0.5f + cosf(a) * (float)d), z = ffloor((float)bz + 0.5f + sinf(a) * (float)d), y = ffloor(by + 1.6f);
                int b = get(x, y, z) & BM;
                if (bflag[b] & F_SOLID) break;
                run++;
                for (int w = -2; w <= 2; w++) { int bb = get(x - (int)(sinf(a) * (float)w), y, z + (int)(cosf(a) * (float)w)) & BM; tr += bb == LOG || bb == LOG_X || bb == LOG_Z; }
            }
            float sc = (float)run + (float)tr * 0.5f;
            if (run >= 10 && sc > bs) { bs = sc; yaw = a; }
        }
        stand((float)bx + 0.5f, by, (float)bz + 0.5f, yaw, -0.02f); return; }
    case 2: {                                              /* a room cut in rock, a torch on its far wall: made here, the sim's own set_block */
        int x = sx, z = sz, top = colh_at(x, z), y0 = top - 18;
        for (int dy = 0; dy < 4; dy++) for (int dx = -2; dx <= 2; dx++) for (int dz = -1; dz <= 14; dz++) set_block(x + dx, y0 + dy, z + dz, AIR);
        for (int dx = -2; dx <= 2; dx++) for (int dz = -1; dz <= 14; dz++) set_block(x + dx, y0 - 1, z + dz, STONE);
        set_block(x + 1, y0, z + 13, TORCH); set_block(x - 2, y0 + 1, z + 7, TORCH);
        stand((float)x + 0.5f, (float)y0, (float)z + 0.5f, PI_F / 2, -0.05f); return; }
    case 3: {                                              /* land on a shore, water ahead */
        for (int r = 10; r < 90; r += 2)
            for (int a = 0; a < 24; a++) {
                int x = sx + (int)(cosf((float)a * 0.2618f) * (float)r), z = sz + (int)(sinf((float)a * 0.2618f) * (float)r);
                if (!in_window(x, z) || height_at(x, z) < SEA || height_at(x, z) > SEA + 2) continue;
                for (int q = 0; q < 8; q++) {
                    float yaw = (float)q * 0.7854f;
                    int w = 0;
                    for (int d = 3; d < 20; d += 2) w += height_at(x + (int)(cosf(yaw) * (float)d), z + (int)(sinf(yaw) * (float)d)) < SEA - 1;
                    if (w >= 8) {
                        int tx = x + (int)(cosf(yaw) * 3.0f), tz = z + (int)(sinf(yaw) * 3.0f);   /* a torch stuck in the beach ahead: the one warm light on the water's edge */
                        world_load((float)x, (float)z);
                        set_block(tx, height_at(tx, tz) + 1, tz, TORCH);
                        stand((float)x + 0.5f, (float)height_at(x, z) + 1.0f, (float)z + 0.5f, yaw, -0.06f); return; }
                }
            }
        stand(M.sx, (float)height_at(sx, sz) + 1.0f, M.sz, 0.0f, 0.0f); return; }
    default: {                                             /* a rise looking out over the land: the far view */
        int bx = sx, bz = sz, best = 0;
        for (int z = sz - 90; z <= sz + 90; z += 4)
            for (int x = sx - 90; x <= sx + 90; x += 4)
                if (in_window(x, z) && height_at(x, z) > best) { best = height_at(x, z); bx = x; bz = z; }
        stand((float)bx + 0.5f, (float)height_at(bx, bz) + 14.0f, (float)bz + 0.5f, 0.6f, -0.2f);
        hover_on = true;
        int bestfar = -1; float yaw = 0;
        for (int q = 0; q < 8; q++) {                     /* the way that sends most rays out onto the far view */
            P.yaw = (float)q * 0.7854f; hold(3);
            far_probe = 0; render_cap_ray = probe_ray; game_render_full(full); render_cap_ray = NULL;
            if (far_probe > bestfar) { bestfar = far_probe; yaw = P.yaw; }
        }
        P.yaw = yaw; return; }
    }
}

static void capture(int s)
{
    const scene_t *sc = &scenes[s];
    char dir[512]; snprintf(dir, sizeof dir, "%s/%s", out, sc->name); mkdir(dir, 0755);
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);                                   /* a clear sky */
    M.start = M.season = 1 + SUMMER;
    svc_day = 9056;
    idle(10);
    pin_hour = sc->hour; hover_on = false;
    place_scene(s);
    hold(getenv("CAP_SETTLE") ? atoi(getenv("CAP_SETTLE")) : s == 4 ? 1200 : 200); toast_clear(); hold(4);   /* (the vista: until the second far map is full and the haze open) */
    /* The game's own dirty rectangles. Over a stretch of still play most frames redraw nothing and a frame in which anything in the view moved
       (a creature, the water, a leaf's sway, the sun) redraws the whole view; a bar changing redraws that bar. Counted over 300 frames; the
       pass is the next frame after a quiet one in which a toast comes up (the game's own redraw of that strip). */
    long dpx = 0; int d_none = 0, d_part = 0, d_whole = 0;
    for (int k = 0; k < 300; k++) {
        memset(dmask, 0, sizeof dmask);
        dirty_on = true; hold(1); dirty_on = false;
        dpx = 0; for (int q = 0; q < PW * PH; q++) dpx += dmask[q] != 0;
        if (dpx == 0) d_none++; else if (dpx < LK_VIEW_W * LK_VIEW_H) d_part++; else d_whole++;
    }
    for (int k = 0; k < 600 && dpx; k++) { memset(dmask, 0, sizeof dmask); dirty_on = true; hold(1); dirty_on = false; dpx = 0; for (int q = 0; q < PW * PH; q++) dpx += dmask[q] != 0; }
    memset(dmask, 0, sizeof dmask);
    toast_now("FRAME", "CAPTURE");
    dirty_on = true; hold(1); dirty_on = false;
    dpx = 0; for (int q = 0; q < PW * PH; q++) dpx += dmask[q] != 0;
    toast_clear();

    memset(ray, 0, sizeof ray); memset(traced, 0, sizeof traced); memset(spr, 0, sizeof spr);
    n_rays = n_steps = n_far = n_far_steps = n_marches = n_shadowed = 0;
    render_cap_ray = on_ray; render_cap_sprite = on_sprite; render_cap_nohud = true; tgt_y = -1;
    game_render_full(full);
    render_cap_ray = NULL; render_cap_sprite = NULL; render_cap_nohud = false;

    /* the rays not traced take the nearest traced one's values (the lattice's cells are filled from their corners) */
    static int near_of[RW * RH];
    for (int j = 0; j < RH; j++)
        for (int i = 0; i < RW; i++) {
            int best = -1, bd = 1 << 30;
            for (int r = 0; r <= 8 && best < 0; r++)
                for (int dj = -r; dj <= r; dj++)
                    for (int di = -r; di <= r; di++) {
                        int ii = i + di, jj = j + dj;
                        if ((unsigned)ii >= RW || (unsigned)jj >= RH || !traced[jj * RW + ii]) continue;
                        int d = di * di + dj * dj;
                        if (d < bd) { bd = d; best = jj * RW + ii; }
                    }
            near_of[j * RW + i] = best;
        }

    static uint8_t rgb[PW * PH * 3], g[PW * PH], dep[PW * PH * 3];
    memset(rgb, 0, sizeof rgb);
    for (int i = 0; i < PW * PH; i++) rgb_of(full[i], &rgb[i * 3]);
    put_pnm(sc->name, "final", 3, rgb);

    uint8_t *kind = g;
    static uint8_t lightp[PW * PH], shadowp[PW * PH], raysp[PW * PH];
    static uint8_t tile[PW * PH * 3];
    memset(kind, 0, sizeof g); memset(lightp, 0, sizeof lightp); memset(shadowp, 128, sizeof shadowp);
    memset(raysp, 0, sizeof raysp); memset(tile, 0, sizeof tile); memset(dep, 0, sizeof dep);
    long px_kind[5] = {0};
    for (int y = 0; y < PH; y++)
        for (int x = 0; x < PW; x++) {
            int o = y * PW + x, i = (x - VX) / LK_SCALE, j = (y - VY) / LK_SCALE;
            int dv = 65535;
            if (x < VX || y < VY || i >= RW || j >= RH) { dep[o * 3] = 255; dep[o * 3 + 1] = 255; continue; }
            int ri = j * RW + i, q = near_of[ri];
            raysp[o] = traced[ri] ? 255 : 0;
            if (q < 0) { dep[o * 3] = 255; dep[o * 3 + 1] = 255; continue; }
            const cap_ray_t *r = &ray[q];
            int kd = r->path;
            if (kd) {
                float d = (float)r->t / (float)ONE;
                dv = (int)(d * 64.0f + 0.5f); if (dv > 65534) dv = 65534;
                lightp[o] = (uint8_t)(r->k * 255 / 32);
                shadowp[o] = r->shadow == 2 ? 255 : r->shadow == 1 ? 0 : 128;
                rgb_of(r->raw, &tile[o * 3]);
            } else { shadowp[o] = 128; }
            if (spr[ri]) kd = 3;
            kind[o] = (uint8_t)kd; px_kind[kd]++;
            dep[o * 3] = (uint8_t)(dv >> 8); dep[o * 3 + 1] = (uint8_t)(dv & 255);
        }
    put_pnm(sc->name, "depth", 3, dep);
    put_pnm(sc->name, "kind", 1, kind);
    put_pnm(sc->name, "light", 1, lightp);
    put_pnm(sc->name, "shadow", 1, shadowp);
    put_pnm(sc->name, "tile", 3, tile);
    put_pnm(sc->name, "rays", 1, raysp);
    put_pnm(sc->name, "dirty", 1, dmask);

    char path[512]; snprintf(path, sizeof path, "%s/%s/meta.json", out, sc->name);
    FILE *f = fopen(path, "w");
    fprintf(f, "{\n  \"scene\": \"%s\",\n  \"seed\": 4242,\n  \"time_of_day\": {\"hour\": %.2f, \"tod_frames\": %u, \"day_len_frames\": %d},\n", sc->name, (double)sc->hour, (unsigned)M.tod, LK_DAY_LEN);
    fprintf(f, "  \"player\": {\"x\": %.2f, \"y\": %.2f, \"z\": %.2f, \"yaw\": %.3f, \"pitch\": %.3f},\n  \"frame\": %d,\n", (double)P.x, (double)P.y, (double)P.z, (double)P.yaw, (double)P.pitch, frames);
    fprintf(f, "  \"render_ms_pico_model\": null,\n");
    fprintf(f, "  \"counts\": {\"rays\": %ld, \"ray_grid\": [%d, %d], \"steps\": %ld, \"far_rays\": %ld, \"far_steps\": %ld, \"shadow_marches\": %ld, \"shadowed_rays\": %ld,\n"
               "             \"pixels_by_kind\": {\"sky\": %ld, \"blocks\": %ld, \"far\": %ld, \"sprite\": %ld, \"water\": %ld}, \"dirty_pixels\": %ld,\n             \"dirty_frames_of_300\": {\"none\": %d, \"partial\": %d, \"whole_view\": %d}},\n",
            n_rays, RW, RH, n_steps, n_far, n_far_steps, n_marches, n_shadowed, px_kind[0], px_kind[1], px_kind[2], px_kind[3], px_kind[4], dpx, d_none, d_part, d_whole);
    fprintf(f, "  \"dirty_event\": \"%s\",\n", dpx < LK_VIEW_W * LK_VIEW_H ? "a toast came up over a still view: only its strip was redrawn" : "something in the view moved (no still frame found): the whole view was redrawn");
    fprintf(f, "  \"passes\": [\"final\", \"depth\", \"kind\", \"light\", \"shadow\", \"tile\", \"rays\", \"dirty\"],\n");
    fprintf(f, "  \"notes\": \"Captured from the real renderer (src/render.c) in a developer build. The renderer traces a coarse lattice of rays "
               "(%d x %d rays, 2x2 pixels each; corners every 4 rays, cells that need it split to 2) and fills the cells between; depth, kind, light, shadow and tile hold "
               "what the traced rays found, each copied to the pixels nearest to it, and rays.png marks the pixels whose ray was traced. depth: R,G = high,low byte of "
               "round(blocks*64), sky and fog 65535. light: the brightness after the sun shadow, ambient occlusion and cloud shade (k/32 * 255); sky is 0. "
               "shadow: 255 shadowed by the sun march, 0 lit, 128 not tested (no sun march for this ray). tile: the 16x16 tile colour at full light, no tint and no fog "
               "(the look-mixture of blended grass is not in it). sun, torch and ambient are not separate passes: the renderer keeps one light level per face. "
               "kind 3 (sprite) marks rays a creature or the hand covers; their depth is the world behind them. dirty: the rectangles the game redrew in the "
               "step before the capture frame, in which a toast came up in an otherwise still view (a step where anything in the view moves redraws all of it; dirty_frames_of_300 counts the three kinds over 300 still frames). heat: absent here (no per-pixel cost in the host build).\"\n}\n",
            RW, RH);
    fclose(f);
    printf("%-12s rays %ld steps %ld far %ld (steps %ld) sun marches %ld shadowed %ld dirty %ld px  at %.1f %.1f %.1f\n", sc->name, n_rays, n_steps, n_far, n_far_steps, n_marches, n_shadowed, dpx, (double)P.x, (double)P.y, (double)P.z);
}

int main(int argc, char **argv)
{
    out = argc > 1 ? argv[1] : "build/capture";
    mkdir(out, 0755);
    runner_init();
    idle(3);
    for (int s = 0; s < NSCENE; s++) {
        bool want = argc <= 2;
        for (int a = 2; a < argc; a++) want |= !strcmp(argv[a], scenes[s].name);
        if (want) capture(s);
    }
    return 0;
}
