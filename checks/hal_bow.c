/*
 * hal_bow.c - the rainbow (sky.c, WORLD.md 5.6 rule 21), in the game itself.
 *
 *   when     the rain stops where you are while the sun is low (under 42 degrees: morning or afternoon): a rainbow
 *            stands 45 s (real: minutes, while the shower passes); none when the rain stops at noon, under snow, at
 *            night, or while it rains; the trail marks it (TK_SKY SKY_BOW)
 *   where    opposite the sun: looking at the point opposite a morning sun, an arc of the six colours, red outside,
 *            its top in the middle of the view and above the horizon, wide (it spans more than half the view); looking
 *            toward the sun, nothing
 *
 * usage: build/bow [dir]   (with a dir: bow.ppm, the rainbow; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void shot(const char *name)
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t q = lcd[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void at_hour(float h) { M.tod = (uint32_t)((h - 6) / 13 * (float)night_start()); }   /* by day: dawn (6) at 0, dusk (19) at night_start() */

static int sx, sz, sy;
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_step(in); }

static int stops(float h, int snow)                        /* rain where you are at hour h, then it stops: the rainbow's frames */
{
    climate_hold(200, snow); at_hour(h); step(); step();
    climate_hold(0, snow); at_hour(h); step();
    return sky_bow_left();
}

/* how many pixels the rainbow changes, the highest row it reaches, and that row's column */
static int seen(float yaw, int *top, int *mid, int *cols)
{
    P.yaw = yaw; P.pitch = 0.2f;
    sky_bow_now(); for (int i = 0; i < 4 * TARGET_FPS; i++) { at_hour(8); P.yaw = yaw; P.pitch = 0.2f; step(); }
    game_render_full(lcd);
    memcpy(ref, lcd, sizeof lcd);
    sky_reset(); at_hour(8); P.yaw = yaw; P.pitch = 0.2f; step();
    game_render_full(lcd);
    int n = 0; *top = SCREEN_H; *mid = -1; *cols = 0;
    for (int x = 0; x < SCREEN_W; x++) {
        bool any = false;
        for (int y = 0; y < SCREEN_H; y++) if (lcd[y * SCREEN_W + x] != ref[y * SCREEN_W + x]) {
            n++; any = true;
            if (y < *top) { *top = y; *mid = x; }
        }
        *cols += any;
    }
    memcpy(lcd, ref, sizeof lcd);
    return n;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); sy = colh_at(sx, sz) + 30;   /* up in the air: the whole sky */
    for (int y = sy - 1; y < sy + 3 && y < WH; y++) set_block(sx, y, sz, y == sy - 1 ? STONE : AIR);

    /* ---------- when ---------- */
    int morning = stops(8, 0), noon = stops(12.5f, 0), evening = stops(17, 0), snow = stops(8, 200);
    sky_reset(); at_hour(8); climate_hold(200, 0); step(); int raining = sky_bow_left();
    climate_hold(0, 0);
    morning = stops(8, 0);
    int last = 0; while (sky_bow_left() && last < 120 * TARGET_FPS) { at_hour(8); step(); last++; }
    printf("rain stops: at 8 a rainbow for %d frames (%.0f s), at 12:30 %d, at 17 %d, snow %d, while it rains %d\n", morning, (double)last / TARGET_FPS, noon, evening, snow, raining);
    CHECK(morning > 0 && evening > 0 && last >= 40 * TARGET_FPS && last <= 50 * TARGET_FPS, "a rainbow when the rain stops by a low sun, for 45 s (%d, %d, %d)", morning, evening, last);
    CHECK(noon == 0 && snow == 0 && raining == 0, "none at noon, from snow, while it rains (%d, %d, %d)", noon, snow, raining);

    /* ---------- where and how big ---------- */
    int top, mid, cols, t2, m2, c2;
    float sun = PI_F * (8.0f - 6) / 13;                     /* the sun's bearing at 8 (sky.c arc_dir: rising at +x, yaw 0) */
    int toward = seen(sun, &t2, &m2, &c2), away = seen(sun + PI_F, &top, &mid, &cols);
    shot("bow");
    printf("opposite the sun: %d pixels changed in %d of %d columns, its top at row %d column %d; toward the sun %d\n", away, cols, SCREEN_W, top, mid, toward);
    CHECK(away > 1500 && toward == 0, "an arc opposite the sun, none toward it (%d, %d)", away, toward);
    CHECK(top < SCREEN_H / 2 && mid > SCREEN_W / 3 && mid < SCREEN_W * 2 / 3 && cols > SCREEN_W / 2, "its top in the middle, above the horizon, and wide (row %d, column %d, %d columns)", top, mid, cols);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
