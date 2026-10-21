/*
 * hal_soil.c - the earth (world.c soil food and frozen ground; WORLD.md 5.5 rules 18-19), in the game itself, through
 * the real input path (the hoe, seeds, a harvest, coal).
 *
 *   food     hoed from grass a farmland is rich, from bare dirt already poor; a harvest tires it a step one time in
 *            three (a field cropped without rest is spent in about 9 harvests, 4-18), a spent field grows its crop
 *            2.5x as long (2-3) and gives wheat half the time (0.3-0.7 a harvest) and one seed; left bare it rests a
 *            step a game day (spent to rich in 3 days, 1.5-5); coal spread on it (ash) makes it rich at once
 *   seen     a spent field is paler and greyer than a rich one (lum up a tenth, colour down a tenth or more); the soil's state survives a reload
 *   frozen   in a cold land's winter the hoe and seeds are refused and a crop waits; the start land's summer never
 *
 * usage: build/soil [dir]   (with a dir: rich.ppm and spent.ppm, the same field; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static void shot(const char *name)
{
    game_render_full(lcd);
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

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held) { input_t in = {0}; in.held = held; runner_step(in); }
static void idle(int n) { while (n--) step(0); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static void hold(int id, int n) { P.inv[P.sel] = (slot_t){(uint8_t)id, (uint8_t)n, 0}; }
static void use_on(int x, int y, int z) { aim_at((float)x + 0.5f, (float)y + 1.0f, (float)z + 0.5f); step(BTN_L); idle(2); toast_clear(); }
static void harvest(int x, int y, int z)
{
    aim_at((float)x + 0.5f, (float)y + 0.3f, (float)z + 0.5f);
    for (int i = 0; i < 60 && get(x, y, z) == CROP2; i++) step(BTN_R);
    idle(2);
}
static int lum(uint16_t c) { return ((c >> 11) * 255 / 31 + ((c >> 5) & 63) * 255 / 63 + (c & 31) * 255 / 31) / 3; }
static int chroma(uint16_t c)
{
    int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    return hi - lo;
}

/* Seconds of world ticks for a fresh crop on a farmland of tiredness t to ripen. */
static int ripen(int x, int y, int z, int t, uint32_t *frame)
{
    soil_tire(x, y, z, t);
    set_block(x, y + 1, z, CROP0);
    int s = 0;
    while (get(x, y + 1, z) != CROP2 && s < 5000) { *frame += TARGET_FPS; world_tick(*frame); s++; }
    return s;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    climate_hold(0, 0);
    soil_hold = 0;
    idle(5);

    /* ---------- the field: grass on a stone floor at fy - 1, open above ---------- */
    int px = ffloor(P.x), pz = ffloor(P.z), fy = ffloor(P.y) + 1, gx = px + 2, gz = pz;
    for (int x = px - 4; x <= px + 8; x++)
        for (int z = pz - 4; z <= pz + 4; z++) {
            set_block(x, fy - 2, z, STONE);
            set_block(x, fy - 1, z, x > px ? GRASS : STONE);
            for (int y = fy; y <= fy + 5; y++) set_block(x, y, z, AIR);
        }
    mobs_clear();
    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)fy; P.vx = P.vy = P.vz = 0;
    idle(5);
    CHECK(!soil_frozen(gx, gz), "the start land in its summer is not frozen");

    /* ---------- the hoe: grass rich, dirt poor ---------- */
    hold(I_HOE, 1);
    use_on(gx, fy - 1, gz);
    CHECK(get(gx, fy - 1, gz) == FARMLAND && soil_tired(gx, fy - 1, gz) == 0, "hoed grass: a rich farmland (%d, %d)", get(gx, fy - 1, gz), soil_tired(gx, fy - 1, gz));
    set_block(gx, fy - 1, gz + 1, DIRT);
    use_on(gx, fy - 1, gz + 1);
    CHECK(get(gx, fy - 1, gz + 1) == FARMLAND && soil_tired(gx, fy - 1, gz + 1) == 2, "hoed bare dirt: already poor (%d)", soil_tired(gx, fy - 1, gz + 1));

    /* ---------- cropping without rest: harvests to spent, the yield ---------- */
    int spent_at[4] = {0}, wheat[2] = {0}, seeds[2] = {0}, n[2] = {0};
    for (int f = 0; f < 4; f++) {
        int x = gx + (f & 1), z = gz - 1 - (f >> 1) * 2;
        hold(I_HOE, 1); use_on(x, fy - 1, z);
        for (int k = 0; k < 40; k++) {
            int t = soil_tired(x, fy - 1, z);
            hold(I_SEEDS, 1); use_on(x, fy - 1, z);
            if (get(x, fy, z) != CROP0) break;
            set_block(x, fy, z, CROP2);                    /* (ripening is timed below) */
            P.inv[P.sel] = (slot_t){0}; int w0 = inv_count(I_WHEAT), s0 = inv_count(I_SEEDS);
            harvest(x, fy, z);
            if (t == SOIL_SPENT) { wheat[1] += inv_count(I_WHEAT) - w0; seeds[1] += inv_count(I_SEEDS) - s0; n[1]++; }
            if (!spent_at[f] && soil_tired(x, fy - 1, z) == SOIL_SPENT) spent_at[f] = k + 1;
        }
    }
    for (int k = 0; k < 60; k++) {                         /* a rich field's harvest, kept rich */
        int x = gx, z = gz;
        soil_tire(x, fy - 1, z, 0); set_block(x, fy, z, CROP2);
        P.inv[P.sel] = (slot_t){0}; int w0 = inv_count(I_WHEAT), s0 = inv_count(I_SEEDS);
        harvest(x, fy, z);
        wheat[0] += inv_count(I_WHEAT) - w0; seeds[0] += inv_count(I_SEEDS) - s0; n[0]++;
    }
    double mean = (spent_at[0] + spent_at[1] + spent_at[2] + spent_at[3]) / 4.0;
    printf("harvests to spent: %d %d %d %d (mean %.1f); a harvest gives: rich %.2f wheat %.2f seeds (%d), spent %.2f wheat %.2f seeds (%d)\n",
           spent_at[0], spent_at[1], spent_at[2], spent_at[3], mean, (double)wheat[0] / n[0], (double)seeds[0] / n[0], n[0],
           (double)wheat[1] / n[1], (double)seeds[1] / n[1], n[1]);
    CHECK(spent_at[0] && spent_at[1] && spent_at[2] && spent_at[3] && mean >= 4 && mean <= 18, "a field cropped without rest is spent in 4-18 harvests (%.1f)", mean);
    CHECK(n[0] && wheat[0] == n[0] && seeds[0] * 10 >= n[0] * 13 && seeds[0] * 10 <= n[0] * 17, "a rich field: wheat every harvest, 1-2 seeds (%d, %d of %d)", wheat[0], seeds[0], n[0]);
    CHECK(n[1] >= 10 && wheat[1] * 10 >= n[1] * 3 && wheat[1] * 10 <= n[1] * 7 && seeds[1] == n[1], "a spent field: wheat 0.3-0.7 a harvest, one seed (%d, %d of %d)", wheat[1], seeds[1], n[1]);

    /* ---------- growth ---------- */
    uint32_t frame = 0;
    long ts[2] = {0};
    for (int k = 0; k < 120; k++) for (int w = 0; w < 2; w++) ts[w] += ripen(gx, fy - 1, gz, w ? SOIL_SPENT : 0, &frame);
    double ratio = (double)ts[1] / (double)ts[0];
    printf("ripening: rich %.0f s, spent %.0f s (%.2fx)\n", ts[0] / 120.0, ts[1] / 120.0, ratio);
    CHECK(ratio >= 2.0 && ratio <= 3.0, "a spent field ripens 2-3x as slowly (%.2f)", ratio);

    /* ---------- rest and ash ---------- */
    long rest = 0; int rested = 0;
    for (int f = 0; f < 16; f++) { int x = gx + (f & 3), z = gz - 2 + (f >> 2); set_block(x, fy - 1, z, FARMLAND); set_block(x, fy, z, AIR); soil_tire(x, fy - 1, z, SOIL_SPENT); }
    for (long s = 1; s <= 12L * LK_DAY_LEN / TARGET_FPS && rested < 16; s++) {
        frame += TARGET_FPS; world_tick(frame);
        for (int f = 0; f < 16; f++) {
            int x = gx + (f & 3), z = gz - 2 + (f >> 2);
            if (soil_tired(x, fy - 1, z) == 0 && get(x, fy, z) == AIR) { rest += s; rested++; set_block(x, fy, z, CROP2); }   /* (counted once) */
        }
    }
    double days = rested ? (double)rest / rested / (LK_DAY_LEN / TARGET_FPS) : 99;
    printf("a bare spent field rested back to rich in %.1f game days (%d of 16)\n", days, rested);
    CHECK(rested == 16 && days >= 1.5 && days <= 5, "spent to rich left bare in 1.5-5 days (%.1f)", days);
    soil_tire(gx, fy - 1, gz, SOIL_SPENT); set_block(gx, fy, gz, AIR);
    hold(I_COAL, 3);
    use_on(gx, fy - 1, gz);
    CHECK(soil_tired(gx, fy - 1, gz) == 0 && inv_count(I_COAL) == 2, "ash: coal spread on a spent field makes it rich (%d, coal %d)", soil_tired(gx, fy - 1, gz), inv_count(I_COAL));
    use_on(gx, fy - 1, gz);
    CHECK(inv_count(I_COAL) == 2, "and is not wasted on a rich one (%d)", inv_count(I_COAL));

    /* ---------- seen ---------- */
    for (int x = gx; x <= gx + 5; x++) for (int z = gz - 3; z <= gz + 3; z++) { set_block(x, fy - 1, z, FARMLAND); set_block(x, fy, z, AIR); }
    P.x = (float)px + 0.5f; P.z = (float)gz + 0.5f;
    aim_at((float)gx + 3.0f, (float)fy - 1, (float)gz + 0.5f);
    long L[2] = {0}, C[2] = {0};
    for (int w = 0; w < 2; w++) {
        for (int x = gx; x <= gx + 5; x++) for (int z = gz - 3; z <= gz + 3; z++) soil_tire(x, fy - 1, z, w ? SOIL_SPENT : 0);
        idle(3);
        shot(w ? "spent" : "rich");
        for (int y = SCREEN_H / 2 + 30; y < SCREEN_H - 40; y++) for (int x = 80; x < SCREEN_W - 80; x++) { L[w] += lum(lcd[y * SCREEN_W + x]); C[w] += chroma(lcd[y * SCREEN_W + x]); }
    }
    printf("the field seen: rich lum %ld chroma %ld, spent lum %ld chroma %ld\n", L[0] / 1000, C[0] / 1000, L[1] / 1000, C[1] / 1000);
    CHECK(L[1] > L[0] * 11 / 10 && C[1] < C[0] * 9 / 10, "a spent field is paler and duller");
    soil_tire(gx, fy - 1, gz, 2);
    world_load((float)px, (float)pz);
    CHECK(get(gx, fy - 1, gz) == FARMLAND && soil_tired(gx, fy - 1, gz) == 2, "a reload keeps the farmland and its soil (%d, %d)", get(gx, fy - 1, gz), soil_tired(gx, fy - 1, gz));

    /* ---------- frozen ground ---------- */
    int cx = 0, cz = 0, found = 0, wday = 0;
    for (int d = 0; d < 400 && !wday; d++) { M.day = (uint32_t)d; if (climate_season() <= -240) wday = d; }
    M.day = (uint32_t)wday;
    for (int r = 256; r < 12000 && !found; r += 128)
        for (int a = 0; a < 2 && !found; a++) {
            int z = pz + (a ? r : -r);
            if (soil_frozen(px, z) && height_at(px, z) > SEA + 2) { cx = px; cz = z; found = 1; }
        }
    CHECK(found, "a frozen land in deep winter (day %d)", wday);
    if (found) {
        world_load((float)cx, (float)cz);
        int h = colh_at(cx, cz);
        for (int x = cx - 2; x <= cx + 4; x++) for (int z = cz - 2; z <= cz + 2; z++) {
            set_block(x, h - 1, z, STONE); set_block(x, h, z, x > cx ? GRASS : STONE);
            for (int y = h + 1; y <= h + 4; y++) set_block(x, y, z, AIR);
        }
        P.x = (float)cx + 0.5f; P.z = (float)cz + 0.5f; P.y = (float)h + 1; P.vx = P.vy = P.vz = 0;
        idle(3);
        hold(I_HOE, 1); use_on(cx + 2, h, cz);
        int hoed = get(cx + 2, h, cz);
        set_block(cx + 3, h, cz, FARMLAND);
        hold(I_SEEDS, 2); use_on(cx + 3, h, cz);
        int sown = get(cx + 3, h + 1, cz);
        set_block(cx + 3, h + 1, cz, CROP0);
        for (int s = 0; s < 900; s++) { frame += TARGET_FPS; world_tick(frame); }
        printf("frozen ground at (%d, %d), day %d: hoed %d, sown %d, a crop after 15 minutes %d\n", cx, cz, wday, hoed, sown, get(cx + 3, h + 1, cz));
        CHECK(hoed == GRASS && sown == AIR, "frozen ground: no hoe, no seed");
        CHECK(get(cx + 3, h + 1, cz) == CROP0, "and a crop waits for the thaw");
    }
    climate_hold(-1, -1);
    soil_hold = SOIL_FREE;

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
