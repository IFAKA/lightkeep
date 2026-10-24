/*
 * hal_distance.c - what one view costs at one view-distance setting (LK_DEV only; hal/distance.sh builds it once per setting, `make hostvar`).
 *
 * A fixed camera (the capture scenes' meadow and vista: same seed, place, direction, hour) is drawn after the window and the far grid have settled,
 * with the capture hooks counting what the renderer does: rays traced, blocks stepped (the ray march), far-view rays and the height-grid cells they
 * walked, sun-shadow marches. The setting itself is a compile flag of the build (LK_MAX_DIST + WIN, LK_FAR, FAR_FOG, LK_GOV_FIX); this prints one JSON
 * line with the counts and the state it ended in (the fog's end, the made window).
 * usage: build/distance SCENE      scene: meadow | vista
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

#ifndef LK_DEV
#error "hal_distance.c needs an LK_DEV build"
#endif

static uint16_t lcd[SCREEN_W * SCREEN_H], full[SCREEN_W * SCREEN_H];
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }

static long n_rays, n_steps, n_far, n_far_steps, n_marches, n_shadowed, n_real;
static void on_ray(const cap_ray_t *r)
{
    n_rays++; n_steps += r->steps; n_far_steps += r->far_steps; n_marches += r->marches;
    if (r->far_steps) n_far++;
    if (r->path == 1) n_real++;
    if (r->shadow == 2) n_shadowed++;
}
static void at_hour(float h)
{
    int set0 = night_start(), L = LK_DAY_LEN;
    if (h >= 6 && h < 19) M.tod = (uint32_t)((h - 6) / 13 * (float)set0);
    else { float n = h >= 19 ? h - 19 : h + 5; M.tod = (uint32_t)(set0 + n / 11 * (float)(L - set0)); }
}

int main(int argc, char **argv)
{
    bool vista = argc > 1 && !strcmp(argv[1], "vista");
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    toast_clear();
    climate_hold(0, -1);
    M.start = M.season = 1 + SUMMER;
    svc_day = 9056;
    for (int i = 0; i < 10; i++) { input_t in = {0}; runner_step(in); }
    const float hour = vista ? 10.0f : 11.0f;
    float x = vista ? 1470.5f : 1485.5f, z = vista ? -21.5f : 13.5f;
    P.x = x; P.z = z; P.y = vista ? 41.0f : (float)height_at((int)x, (int)z) + 1.0f;
    P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = P.y; P.flying = vista;
    P.yaw = vista ? 2.356f : 0.6f; P.pitch = vista ? -0.2f : -0.08f;
    world_load(P.x, P.z); world_load_finish();
    for (int i = 0; i < 400; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; P.flying = vista; at_hour(hour); input_t in = {0}; runner_step(in); }
    toast_clear();
    for (int i = 0; i < 4; i++) { P.vy = 0; P.vx = P.vz = 0; P.fall_top = P.y; at_hour(hour); input_t in = {0}; runner_step(in); }
    n_rays = n_steps = n_far = n_far_steps = n_marches = n_shadowed = n_real = 0;
    render_cap_ray = on_ray; render_cap_nohud = true; tgt_y = -1;
    game_render_full(full);
    render_cap_ray = NULL; render_cap_nohud = false;
    int lvl = 0;
#ifdef LK_GOV_FIX
    lvl = LK_GOV_FIX;
#endif
    printf("{\"scene\": \"%s\", \"rays\": %ld, \"real_block_rays\": %ld, \"steps\": %ld, \"far_rays\": %ld, \"far_steps\": %ld, \"shadow_marches\": %ld, \"shadowed_rays\": %ld, "
           "\"fog_end\": %d, \"max_dist\": %d, \"win\": %d, \"far_on\": %d, \"far_empty\": %d, \"gov_far\": %d, \"gov_level\": %d}\n",
           vista ? "vista" : "meadow", n_rays, n_real, n_steps, n_far, n_far_steps, n_marches, n_shadowed,
#if LK_FAR
           far_fog, LK_MAX_DIST, WIN, 1, far_empty(), gov_far, lvl
#else
           LK_MAX_DIST, LK_MAX_DIST, WIN, 0, 0, 0, lvl
#endif
           );
    return 0;
}
