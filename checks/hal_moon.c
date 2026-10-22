/*
 * hal_moon.c - moonlight (sky.c moon_light, WORLD.md 5.6 rule 20 and chain 4), in the game itself on the start's land.
 *
 *   month    a week of bright nights and a week of dark ones a month (each 20-28% of 100 months' nights); cloud hides
 *            the moon; with no date (the always-full moon) no light
 *   light    a clear full moon's deep night is a step lighter (daylight 2, a lighter sky); a new moon's darker
 *            (daylight 1, a darker sky); a full moon behind cloud is as a usual night
 *   dark     the most a night may send is one fewer at full moon, one more at new; in play on the same land over the
 *            same nine nights, Glooms out on the land (in the open or a wood, not under rock) at full moon are 30-55%
 *            of new moon's (the cap alone, 4 against 6, gives 67%: the light must take a fifth more off the open field);
 *            a cave's are as many by any moon (counting all Glooms over three nights once passed by luck: nine give
 *            87%) (real: moonlight 0.1-0.3 lux against starlight's 0.001: an open field is lit, the dark keeps to
 *            woods and caves)
 *   wild     grazers come out by a full moon (none on a new moon's night): fewer Glooms, prey out (chain 4)
 *
 * usage: build/moon [dir]   (with a dir: full.ppm and new.ppm, a full and a new moon's deep night;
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
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

static bool under_rock(int x, int y, int z)               /* a cave: ground over it (leaves and trunks are a wood's) */
{
    for (int h = colh_at(x, z); ++y < h + 1 && y < WH;) { int b = get(x, y, z); if (b != AIR && b != LEAVES && b != LOG && b != WATER) return true; }
    return false;
}

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int lum(uint16_t c) { return ((c >> 11) * 255 / 31 + ((c >> 5) & 63) * 255 / 63 + (c & 31) * 255 / 31) / 3; }

static long screen_lum(void)                               /* the frame's mean light */
{
    game_render_full(lcd);
    long s = 0;
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) s += lum(lcd[j]);
    return s / (SCREEN_W * SCREEN_H);
}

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

static uint32_t day_at(int lo, int hi, uint32_t from)       /* the first day from `from` whose moon's phase is in [lo, hi] (mod 1024) */
{
    for (svc_day = from;; svc_day++) {
        int p = moon_phase(), q = (p - lo) & 1023;
        if (q <= ((hi - lo) & 1023)) return svc_day;
    }
}

static int sx, sz, sy;
static void step(void) { input_t in = {0}; P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_sim(in); }

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    climate_hold(0, 0);
    sx = ffloor(P.x); sz = ffloor(P.z); sy = colh_at(sx, sz);
    int set0 = night_start(), deep = set0 + LK_DAY_LEN / 25 + 60;   /* past dusk: daylight 1 */

    /* ---------- the month ---------- */
    int bright = 0, darkn = 0, n = 0;
    for (svc_day = 9000; svc_day < 9000 + 2953; svc_day++, n++) { int m = moon_light(); bright += m > 0; darkn += m < 0; }
    climate_hold(200, 0); uint32_t full = day_at(500, 524, 9000); int cloud = moon_light(); climate_hold(0, 0);
    uint32_t keep = svc_day; svc_day = 0; int nodate = moon_light(); svc_day = keep;
    printf("100 months: %d bright nights, %d dark, of %d; a full moon under cloud %d, with no date %d\n", bright, darkn, n, cloud, nodate);
    CHECK(bright * 100 >= n * 20 && bright * 100 <= n * 28, "a week of bright nights a month (%d of %d)", bright, n);
    CHECK(darkn * 100 >= n * 20 && darkn * 100 <= n * 28, "a week of dark nights a month (%d of %d)", darkn, n);
    CHECK(cloud == 0 && nodate == 0, "cloud hides the moon, no date no light (%d, %d)", cloud, nodate);

    /* ---------- the light ---------- */
    uint32_t newm = day_at(1012, 12, 9000);
    int ds[3], sk[3]; long sl[3];
    uint32_t dd[3] = {full, newm, full};
    for (int k = 0; k < 3; k++) {
        svc_day = dd[k]; climate_hold(k == 2 ? 200 : 0, 0);
        for (int i = 0; i < 300; i++) { M.tod = (uint32_t)deep; P.pitch = 0.25f; step(); }   /* the view settled, looking a little up */
        ds[k] = sky_S; sk[k] = lum(sky_col); sl[k] = screen_lum();
        if (k < 2) shot(k ? "new" : "full");
    }
    climate_hold(0, 0);
    printf("deep night: full moon daylight %d sky %d screen %ld; new moon %d, %d, %ld; full moon under cloud %d\n", ds[0], sk[0], sl[0], ds[1], sk[1], sl[1], ds[2]);
    CHECK(ds[0] == 2 && ds[1] == 1 && ds[2] == 1, "a full moon a step lighter, a new moon and a clouded one not (%d, %d, %d)", ds[0], ds[1], ds[2]);
    CHECK(sk[0] > sk[1] + 10 && sl[0] > sl[1], "and seen: the sky and the land lighter (sky %d, %d; screen %ld, %ld)", sk[0], sk[1], sl[0], sl[1]);

    /* ---------- the dark and the wild, in play ---------- */
    int most[2];
    long out[2] = {0}, all[2] = {0}, frames[2] = {0};
    int born[2] = {0}, graze[2] = {0};
    for (int k = 0; k < 2; k++) {
        for (int night = 0; night < 9; night++) {
            svc_day = (k ? newm : full) + (uint32_t)night;
            mobs_clear();
            uint8_t was[MAX_MOBS];
            memset(was, 0, sizeof was);
            for (M.tod = (uint32_t)deep; M.tod >= (uint32_t)deep && M.tod < LK_DAY_LEN - 60;) {
                step();
                for (int i = 0; i < MAX_MOBS; i++) {
                    const mob_t *m = &mobs[i];
                    if (m->type == MOB_GLOOM && !m->dying) { all[k]++; if (!under_rock(ffloor(m->x), (int)m->y, ffloor(m->z))) out[k]++; }   /* out on the land: in the open or a wood */
                    if (m->type && m->type != was[i]) { if (m->type == MOB_GLOOM) born[k]++; else if (!m->pet && (m->type == MOB_BUNNY || m->type == MOB_BOAR)) graze[k]++; }   /* a fox is a hunter, out any night */
                    was[i] = m->type;
                }
                frames[k]++;
            }
        }
        svc_day = k ? newm : full; mobs_clear();
        for (int i = 0; i < 3; i++) { M.tod = LK_DAY_LEN - 10; director_step(1 << 20); step(); }
        most[k] = director_danger(&(int){0});
    }
    printf("in play, nine nights: Glooms out on the land on the mean %.2f full, %.2f new (in all, caves too, %.2f, %.2f; %d and %d came); grazers came %d, %d; the most a night may send %d, %d\n",
           (double)out[0] / (double)frames[0], (double)out[1] / (double)frames[1], (double)all[0] / (double)frames[0], (double)all[1] / (double)frames[1], born[0], born[1], graze[0], graze[1], most[0], most[1]);
    CHECK(most[1] == most[0] + 2, "the most a night may send: one fewer at full moon, one more at new (%d, %d)", most[0], most[1]);
    CHECK(out[0] * 10 >= out[1] * 3 && out[0] * 20 <= out[1] * 11, "Glooms out on the land at full moon 30-55%% of new moon's (%ld, %ld)", out[0], out[1]);
    CHECK(graze[0] > 0 && graze[1] == 0, "grazers out by a full moon, none at new (%d, %d)", graze[0], graze[1]);

    /* ---------- creative: the same night (Glooms come as ever), only they let you be ---------- */
    M.mode = MODE_CREATIVE;
    int cborn = 0, hurt = 0, cmost;
    for (int night = 0; night < 3; night++) {
        svc_day = newm + (uint32_t)night;
        mobs_clear();
        uint8_t was[MAX_MOBS];
        memset(was, 0, sizeof was);
        for (M.tod = (uint32_t)deep; M.tod >= (uint32_t)deep && M.tod < LK_DAY_LEN - 60;) {
            step();
            hurt += P.hp < 20;
            for (int i = 0; i < MAX_MOBS; i++) { if (mobs[i].type == MOB_GLOOM && was[i] != MOB_GLOOM) cborn++; was[i] = mobs[i].type; }
        }
    }
    svc_day = newm; mobs_clear();
    for (int i = 0; i < 3; i++) { M.tod = LK_DAY_LEN - 10; director_step(1 << 20); step(); }
    cmost = director_danger(&(int){0});
    printf("creative, three new-moon nights: %d Glooms came, the most a night may send %d, frames hurt %d\n", cborn, cmost, hurt);
    CHECK(cborn > 0 && cmost == most[1] && hurt == 0, "creative: the same night's Glooms and danger, you unhurt (%d, %d, %d)", cborn, cmost, hurt);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
