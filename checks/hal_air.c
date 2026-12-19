/*
 * hal_air.c - the air (climate.c fog; WORLD.md 5.4 rule 16), in the game itself. (Rule 15's wind is seen in the rain,
 * which falls in the world leaning downwind since efc04d5, and in a fire's smoke leaning downwind.)
 *
 *   fog      TFC's rule: on land not a desert, one morning in ten (7-13% of 400 days; three in ten after soaking days,
 *            22-38%), only from 4 o'clock to noon, thickest from 6 to 10; in a valley or by low water, never on a rise,
 *            never in a desert, never while it rains
 *   seen     a full fog brings the view's fog 2.5x nearer (its start under half the clear morning's) and whitens it
 *            (half the sky's colour or less, as light)
 *
 * usage: build/air [dir]   (with a dir: the clear and fog mornings as clear.ppm, fog.ppm;
 *        exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }

static void shot(const char *name)
{
    if (!dir) return;
    mkdir(dir, 0755);
    game_render_full(lcd);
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
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void at_hour(float h)                               /* the day's clock: dawn (6) at 0, dusk (19) at night_start() */
{
    int set0 = night_start(), L = LK_DAY_LEN;
    if (h >= 6 && h < 19) M.tod = (uint32_t)((h - 6) / 13 * (float)set0);
    else { float n = h >= 19 ? h - 19 : h + 5; M.tod = (uint32_t)(set0 + n / 11 * (float)(L - set0)); }
}

static int chroma(uint16_t c)                               /* the colour's strength: its highest channel less its lowest */
{
    int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    return hi - lo;
}
static int lum(uint16_t c) { return ((c >> 11) * 255 / 31 + ((c >> 5) & 63) * 255 / 63 + (c & 31) * 255 / 31) / 3; }

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    climate_hold(0, 0);
    int sx = ffloor(P.x), sz = ffloor(P.z);

    /* ---------- where and how often ---------- */
    int vx = 0, vz = 0, best = 0, hx = 0, hz = 0, dx = 0, dz = 0, desert = 0;
    soil_hold = 0;
    for (int d = 1; d < 40 && !best; d++) {                /* a fog morning, and the valley it fills most */
        M.day = (uint32_t)d; at_hour(8);
        for (int z = sz - 256; z <= sz + 256; z += 8) for (int x = sx - 256; x <= sx + 256; x += 8) {
            int f = climate_fog_at(x, z);
            if (f > best) { best = f; vx = x; vz = z; }
        }
    }
    for (int z = sz - 256; z <= sz + 256 && !hx; z += 8) for (int x = sx - 256; x <= sx + 256 && !hx; x += 8) {   /* a rise in wet land */
        int h = height_at(x, z), ring = height_at(x + 24, z) + height_at(x - 24, z) + height_at(x, z + 24) + height_at(x, z - 24);
        if (h > SEA + 4 && ring / 4 < h - 2 && climate_at(x, z).m >= 110 && !desert_at(x, z)) { hx = x; hz = z; }
    }
    for (int r = 0; r < 6000 && !desert; r += 64) for (int a = 0; a < 4 && !desert; a++) {   /* a desert */
        int x = sx + (a & 1 ? r : -r), z = sz + (a & 2 ? r : -r);
        if (desert_at(x, z)) { dx = x; dz = z; desert = 1; }
    }
    printf("a valley at (%d, %d): fog %d; a rise at (%d, %d); a desert at (%d, %d)\n", vx, vz, best, hx, hz, dx, dz);
    CHECK(best >= 200, "a valley filled thick (%d)", best);
    int days[2] = {0}, rise = 0, dry = 0, rain = 0;
    for (int w = 0; w < 2; w++) {
        soil_hold = w ? SOIL_MAX : 0;
        for (int d = 1; d <= 400; d++) {
            M.day = (uint32_t)d; at_hour(8);
            days[w] += climate_fog_at(vx, vz) > 0;
            if (!w) { rise += climate_fog_at(hx, hz) > 0; dry += desert && climate_fog_at(dx, dz) > 0; }
        }
    }
    M.day = 1; for (int d = 1; d < 40; d++) { M.day = (uint32_t)d; at_hour(8); if (climate_fog_at(vx, vz)) break; }
    int fogday = (int)M.day;
    climate_hold(200, 0); at_hour(8); rain = climate_fog_at(vx, vz); climate_hold(0, 0);
    printf("fog mornings in 400 days: usual soil %d, soaked %d; on the rise %d, in the desert %d; in rain %d\n", days[0], days[1], rise, dry, rain);
    CHECK(days[0] >= 28 && days[0] <= 52, "one morning in ten (%d of 400)", days[0]);
    CHECK(days[1] >= 88 && days[1] <= 152, "three in ten after soaking days (%d of 400)", days[1]);
    CHECK(hx && rise == 0, "never on a rise (%d)", rise);
    CHECK(desert && dry == 0, "never in a desert (%d)", dry);
    CHECK(rain == 0, "never while it rains (%d)", rain);

    /* ---------- the hours ---------- */
    soil_hold = 0;
    int out = 0, thick = 0, thin = 0, n = 0;
    for (int q = 0; q < 96; q++) {                         /* a day by quarter hours, from midnight */
        float h = (float)q / 4;
        M.day = (uint32_t)fogday - (h < 6 ? 1 : 0);        /* before dawn is the night before */
        at_hour(h);
        int f = climate_fog_at(vx, vz);
        if (f && (h < 4 || h > 12)) out++;
        if (h >= 6 && h <= 10) { thick += f == best; n++; }
        if ((h > 4 && h < 5.5f) || (h > 10.5f && h < 12)) thin += f > 0 && f < best;
    }
    printf("the fog morning's hours: %d of %d quarter hours from 6 to 10 at its thickest, %d thinner at 4-6 and 10-12, %d outside 4-12\n", thick, n, thin, out);
    CHECK(out == 0, "only from 4 to 12 (%d outside)", out);
    CHECK(thick == n && thin >= 6, "thickest from 6 to 10, thinner either side (%d of %d, %d)", thick, n, thin);
    soil_hold = SOIL_FREE;

    /* ---------- seen ---------- */
    int t0[2]; uint16_t fc[2];
    for (int k = 0; k < 2; k++) {
        M.day = (uint32_t)(k ? fogday : fogday + 1); while (!k && climate_fog_at(vx, vz)) M.day++;
        P.x = (float)vx + 0.5f; P.z = (float)vz + 0.5f; P.y = (float)colh_at(vx, vz) + 0.1f;
        for (int i = 0; i < 2400; i++) { at_hour(8); input_t in = {0}; P.hp = 20; P.food = 20; runner_step(in); }
        render_fog_info(&t0[k], &fc[k]);
        shot(k ? "fog" : "clear");
        printf("%s morning: the fog %d, starting %d deep, its colour lum %d, chroma %d\n", k ? "a fog" : "a clear", climate_fog(), t0[k], lum(fc[k]), chroma(fc[k]));
    }
    CHECK(t0[1] * 2 < t0[0], "a full fog starts under half the clear morning's depth (%d, %d)", t0[1], t0[0]);
    CHECK(chroma(fc[1]) * 2 < chroma(fc[0]) && lum(fc[1]) >= lum(fc[0]) - 8 && climate_fog() >= 224, "and white: half the colour or less, as light (chroma %d, %d)", chroma(fc[1]), chroma(fc[0]));

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
