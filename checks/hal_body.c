/*
 * hal_body.c - your body's heat and wetness (body.c, WORLD.md 5.1) against the real body's: the model by game
 * minutes, then the game itself in a real world.
 *
 *   model    dry and still in the open at 10 C: a whole night and never cold (a chill at most); wet in the wind at
 *            0 C: shivering first, then the first heart lost in 20..120 minutes (real: hypothermia in 1-3 hours wet);
 *            by a fire, dry or wet, at 0 C: never cold; dry under a roof at 0 C: never cold, at -10 C cold
 *            (a fire needed); half the way to what it feels in 30 minutes; wet clothes dry in 2 hours in still air,
 *            20 minutes by a fire
 *   the year standing in the open at midnight: at the start (a mild land) winter nights chill, never cold, high
 *            summer's not even chill; on the nearest cold land most winter nights are cold (a fire or roof needed),
 *            no summer night; walking warmer than standing
 *   soaked: not cold at 8 C, cold within a night at 2 C (real: wet hypothermia at 0-10 C)
 *   the game rain at 0 C in the open: wet, shivering, then hearts lost to the cold, no healing while chilled; the
 *            same beside a torch: no heart lost; under a roof in the rain: dry
 *
 * usage: build/body [dir]   (with a dir: the signs as breath.ppm and drip.ppm; exit status 1 on a failure)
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

static uint16_t lcd[SCREEN_W * SCREEN_H];
static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define C(t) (T_FREEZE + (t) * DEG)                        /* a heat in degrees C */

/* the model: minutes in still conditions; returns the minute of the first heart lost (-1 none), the coldest state,
   the minute the shiver began */
static int model(int air, int wind, int wet0, int rain, int fire, int roof, int moving, int minutes, int *worst, int *shiver)
{
    int h16 = 0, wet = wet0, cold = 0, first = -1;
    *worst = BS_WELL; *shiver = -1;
    for (int m = 1; m <= minutes; m++) {
        feel_t f = {air, wind, wet * WET_COLD / 255, fire, 0, roof, moving};
        wet = body_dry(wet, rain, 0, fire + (air > BODY_COMFY ? (air - BODY_COMFY) / 2 : 0));
        h16 = body_step(h16, body_target(&f));
        int h = h16 / 16, st = h < BODY_COLD ? BS_COLD : h < BODY_CHILL ? BS_CHILL : BS_WELL;
        if (st > *worst) *worst = st;
        if (st != BS_WELL && *shiver < 0) *shiver = m;
        if (st == BS_COLD && ++cold >= BODY_HURT && first < 0) first = m;
        if (st != BS_COLD) cold = 0;
    }
    return first;
}

static void step(uint16_t held, int8_t ly) { input_t in = {held, 0, 0, ly, 0, 0, 0, 0}; runner_step(in); }

static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; }

/* stand at (x, y, z) for n game minutes; returns the hearts lost and the coldest state */
static int stay(int x, int y, int z, int minutes, int *worst, int *shivered)
{
    int hp0 = P.hp;
    *worst = BS_WELL; *shivered = 0;
    for (int f = 0; f < minutes * (LK_DAY_LEN / 1440); f++) {
        stand((float)x + 0.5f, (float)y, (float)z + 0.5f);
        M.tod = LK_DAY_LEN / 3;                            /* (the hour held: noon's light, no night's Glooms) */
        P.food = 20;
        step(0, 0);
        if (body_state() > *worst) *worst = body_state();
        if (body_state() != BS_WELL && P.hp == hp0) *shivered = 1;   /* a shiver before the first heart */
        if (scr != SC_PLAY) break;
    }
    return hp0 - P.hp;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    int worst, shiver, first;

    /* ---------- the model ---------- */
    first = model(C(10), 3 * DEG, 0, 0, 0, 0, 0, 12 * 60, &worst, &shiver);
    printf("dry, still, open, 10 C, 12 hours: worst %d, first heart %d\n", worst, first);
    CHECK(first < 0 && worst < BS_COLD, "dry and still at 10 C: a night and never cold (worst %d)", worst);
    first = model(C(0), 3 * DEG, 255, 100, 0, 0, 0, 6 * 60, &worst, &shiver);
    printf("wet, wind, rain, 0 C: shiver at %d min, first heart at %d min\n", shiver, first);
    CHECK(first >= 20 && first <= 120, "wet in the wind at 0 C: a heart lost in 20..120 minutes (%d)", first);
    CHECK(shiver >= 0 && shiver + 10 <= first, "... after shivering 10 minutes or more (%d, %d)", shiver, first);
    first = model(C(0), 3 * DEG, 0, 0, 4 * 5 * DEG, 0, 0, 24 * 60, &worst, &shiver);
    CHECK(worst == BS_WELL, "dry by a fire at 0 C in the wind: never cold, no shiver (%d)", worst);
    first = model(C(0), 3 * DEG, 255, 0, 4 * 5 * DEG, 0, 0, 24 * 60, &worst, &shiver);
    CHECK(first < 0 && worst < BS_COLD, "soaked by a fire at 0 C: dries before the cold wears you (%d)", worst);
    first = model(C(0), 0, 0, 0, 0, 5 * DEG, 0, 24 * 60, &worst, &shiver);
    CHECK(first < 0 && worst < BS_COLD, "dry under a roof at 0 C: never cold (%d)", worst);
    first = model(C(-20), 0, 0, 0, 0, 5 * DEG, 0, 24 * 60, &worst, &shiver);
    CHECK(first >= 0, "under a roof at -20 C: cold, a fire needed (%d)", first);
    first = model(C(-20), 0, 0, 0, 4 * 5 * DEG, 5 * DEG, 0, 24 * 60, &worst, &shiver);
    CHECK(worst < BS_COLD, "under a roof by a fire at -20 C: not cold (%d)", worst);
    first = model(C(-10), 3 * DEG, 0, 0, 0, 0, 0, 12 * 60, &worst, &shiver);
    CHECK(first >= 0, "dry and still in the open at -10 C: cold within a night (%d)", first);
    first = model(C(8), 3 * DEG, 255, 100, 0, 0, 0, 12 * 60, &worst, &shiver);
    CHECK(first < 0, "soaked in the rain at 8 C: not cold (%d)", first);
    first = model(C(2), 3 * DEG, 255, 100, 0, 0, 0, 12 * 60, &worst, &shiver);
    CHECK(first >= 0, "soaked in the rain at 2 C: cold within a night (%d)", first);
    int h16 = 0;
    for (int m = 0; m < BODY_HALF; m++) h16 = body_step(h16, -200);
    CHECK(h16 / 16 <= -95 && h16 / 16 >= -105, "half the way in %d minutes (%d of -200)", BODY_HALF, h16 / 16);
    int w = 255, m = 0;
    while (w > 0 && m < 1000) w = body_dry(w, 0, 0, 0), m++;
    CHECK(m >= 100 && m <= 140, "wet clothes dry in about 2 hours in still air (%d min)", m);
    for (w = 255, m = 0; w > 0 && m < 1000; m++) w = body_dry(w, 0, 0, 4 * 5 * DEG);
    CHECK(m >= 15 && m <= 30, "... and in about 20 minutes by a fire (%d min)", m);
    for (w = 0, m = 0; w < 255 && m < 1000; m++) w = body_dry(w, 255, 0, 0);
    CHECK(m >= 5 && m <= 12, "heavy rain soaks you in about 8 minutes (%d min)", m);

    /* ---------- the year at the start ---------- */
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    int sx = ffloor(P.x), sz = ffloor(P.z), kz = sz;
    for (int d = 16; d < 6000 && (climate_zone(sx, kz) != Z_COLD || height_at(sx, kz) <= SEA); d += 16)   /* the nearest cold land poleward */
        kz = sz + (climate_lat(sz + 16) > climate_lat(sz) ? d : -d);
    const char *pn[2] = {"the start", "cold land"};
    for (int p = 0; p < 2; p++) {
        int z = p ? kz : sz, hot_chill = 0, chill[2] = {0}, cold[2] = {0}, colw[2] = {0}, n[2] = {0};
        clim_t c = climate_at(sx, z);
        for (int d = 0; d < YEAR_D; d++) {
            M.day = (uint32_t)d + 1; M.tod = 0;            /* each night of the year at midnight */
            int air = body_air(sx, WH - 1, z), s = climate_season() > 0;
            feel_t still = {air, 3 * DEG, 0, 0, 0, 0, 0}, walk = {air, 3 * DEG, 0, 0, 0, 0, 2 * DEG};
            int t = body_target(&still);
            n[s]++; chill[s] += t < BODY_CHILL; hot_chill += t < BODY_CHILL && climate_season() > 128; cold[s] += t < BODY_COLD; colw[s] += body_target(&walk) < BODY_COLD;
        }
        printf("%s (z %d, t %d, swing %d): nights standing in the open, chilled/cold: winter half %d/%d of %d, summer half %d/%d of %d; walking cold %d\n",
               pn[p], z, c.t, c.a, chill[0], cold[0], n[0], chill[1], cold[1], n[1], colw[0]);
        CHECK(cold[1] == 0, "%s: summer nights never cold (%d)", pn[p], cold[1]);
        if (!p) CHECK(hot_chill == 0, "the start: high summer's nights never chill (%d)", hot_chill);
        CHECK(colw[0] <= cold[0], "%s: walking is warmer than standing (%d, %d)", pn[p], colw[0], cold[0]);
        if (!p) CHECK(cold[0] == 0 && chill[0] > 0, "the start: winter nights chill, never cold (%d, %d)", chill[0], cold[0]);
        else CHECK(cold[0] >= n[0] / 2, "cold land: most winter nights cold, a fire or roof needed (%d of %d)", cold[0], n[0]);
    }
    M.day = 1;
    svc_day = 9000;

    /* ---------- the game ---------- */
    S.nights = NIGHTS_NORMAL;                              /* (the hour is held at noon: no Glooms) */
    body_air_hold = C(0);
    climate_hold(200, 0);                                  /* rain at 0 C */
    int x = sx, z = sz, gy = colh_at(sx, sz), lost, shivered;
    body_reset(); P.hp = 20;
    lost = stay(x, gy, z, 3 * 60, &worst, &shivered);
    printf("in the rain at 0 C, 3 hours: %d hearts lost, wet %d, worst %d\n", lost, body_wet, worst);
    CHECK(body_wet > WET_DRIP, "the rain wets you (%d)", body_wet);
    CHECK(lost > 0 && worst == BS_COLD, "rain at 0 C in the open: hearts lost to the cold (%d)", lost);
    CHECK(shivered, "a shiver before the first heart");
    if (dir) {                                             /* the signs: your breath, a drip */
        mkdir(dir, 0755);
        for (int i = 0; i < 2; i++) {
            while (M.frames % (i ? 24 : 80) != (i ? 10 : 8)) step(0, 0);
            game_render_full(lcd);
            char path[256];
            snprintf(path, sizeof path, "%s/%s.ppm", dir, i ? "drip" : "breath");
            FILE *f = fopen(path, "wb");
            if (!f) continue;
            fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
            for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
                uint16_t q = lcd[j];
                unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
    }
    int hp_now = P.hp;
    for (int i = 0; i < 300; i++) step(0, 0);
    CHECK(P.hp <= hp_now, "no healing while cold (%d, %d)", hp_now, P.hp);

    body_reset(); P.hp = 20;
    set_block(x + 1, gy, z, TORCH);
    lost = stay(x, gy, z, 3 * 60, &worst, &shivered);
    printf("beside a torch: %d hearts lost, worst %d\n", lost, worst);
    CHECK(lost == 0 && worst < BS_COLD, "rain at 0 C beside a torch: no heart lost (%d, worst %d)", lost, worst);
    set_block(x + 1, gy, z, AIR);

    body_reset(); P.hp = 20;
    int ry = gy + 3;
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) set_block(x + dx, ry, z + dz, PLANKS);
    lost = stay(x, gy, z, 2 * 60, &worst, &shivered);
    printf("under a roof in the rain: wet %d, %d hearts lost, worst %d\n", body_wet, lost, worst);
    CHECK(body_wet == 0, "a roof keeps the rain off (%d)", body_wet);
    CHECK(lost == 0, "under a roof at 0 C: no heart lost (%d)", lost);
    climate_hold(-1, -1);
    body_air_hold = BODY_FREE;

    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
