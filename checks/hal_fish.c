/*
 * hal_fish.c - fish and fishing (fish.c, ALIVE.md step 10): fish live in the water from its own conditions, and
 * catching one is a skill. In the game itself, on a pond dug in a cleared field: a shallow strip (1 block), a deep
 * one (3), a deeper one (6), a tree's crown over a corner of the deeper one.
 *
 *   spot     bites per 256 of a usual spot's: one block deep / three at most 0.3 (the small and few live in the
 *            shallows), under a crown / open 1.7 .. 2.1 (woody cover held 1.9 times the trout: Fausch 1995)
 *   hour     bites at dawn and dusk / noon 1.08 .. 1.25 (walleye anglers did 10-15% better: the Escanaba creel)
 *   cold     winter water near freezing, or ice: near no bites (under a tenth of summer's), no rises
 *   wait     the mean wait for a take at a spot is FISH_BASE_S * 256 / its rate, within a quarter
 *   bait     a worm on the hook: the model's rise within the sources' 1.7 .. 2.3 (live bait against lures: Bailey 2019
 *            2.3, PLOS ONE 2021 1.7); the mean wait for a take with a worm the model's within a quarter;
 *            a cast takes one worm from the bag, the fish that takes has it, a cast with no bite keeps it
 *   frog     a frog on the hook: only fish of 0.25 kg up take it (life.h's window for a 25 g frog), bigger than a bare
 *            hook's; one frog a cast; in shallow water with a worm too, the worm goes on
 *   moths    a light by the water with its moths: bites 1.3 .. 1.6 (moths falling in: land insects are 44% of what
 *            stream fish eat, Nakano & Murakami 2001; lamps draw fish, FAO light fishing); one farther off: none more
 *   rises    rings at dusk / noon 3 or more (the evening rise); rings fall on rich water: a deep column / a
 *            shallow one 2.5 or more
 *   blind    no blind white fish in a pond in the open (they live in a cave's deep water only: hal_caves)
 *   depth    a fish's mean mass rises with depth (Heincke's law)
 *   skill    an hour of a player who reads the water (casts where it is deep and covered, strikes as the bob goes
 *            under, reels in the rests, lets a run take line, turns against it) lands 4 times or more what a player
 *            who casts anywhere and strikes and reels at random does
 *   fight    a 5 kg fish is never landed by holding reel (the line snaps), 6 in 10 or more by the skilled player;
 *            a fight lasts longer the bigger the fish
 *   food     fish as the only food, at efforts 1/2 .. 4 times what hunger takes: the stock stays in 10 .. 45
 *            (build/food's band: the wild food rule holds for fish too)
 *   screen   while fishing (the line, the bob, rings, a fish on and its tension bar) the dirty-rect screen equals a
 *            full render every frame
 *
 * usage: build/fish [DIR]   (DIR: pictures of the water's signs, the cast, the bite and the fight; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;
static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define FPS TARGET_FPS

static int sx, sz, gy, tod;               /* the pond's near middle; the ground's top (water's top is gy - 1) */
static float px, pz, yaw, pitch;
static const char *shots;
static uint32_t rng = 777;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int iabs(int v) { return v < 0 ? -v : v; }
static float frnd(void) { return (float)(rnd() & 65535) / 65536; }

static void hold_player(void)
{
    M.tod = (uint32_t)tod; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20;
    P.yaw = yaw; P.pitch = pitch;
    P.inv[0] = (slot_t){I_ROD, 1, 60}; P.sel = 0;
}
static uint16_t held_b;
static void step_in(bool btn)              /* a frame with the use button down or up */
{
    hold_player();
    input_t in = {0};
    if (btn) { in.held = BTN_L; if (!held_b) in.pressed = BTN_L; }
    held_b = btn;
    runner_sim(in);
}
static void step(void) { step_in(false); }

static void aim(float x, float z)          /* look at the water's top there */
{
    float ex = x - P.x, ez = z - P.z, ey = (float)gy - 0.05f - ((float)gy + 1.6f), h = sqrtf(ex * ex + ez * ez);
    yaw = atan2f(ez, ex); pitch = atan2f(ey, h);
}

static void save_ppm(const char *name)
{
    if (!shots) return;
    game_render_full(ref);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", shots, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = ref[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11 & 31) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* The pond: x -6..6 by z 2..14 from the start, the player on the bank at z 0; depth 1 for x -6..-3, 3 for -2..1,
   6 for 2..6; leaves 3 above the water over x 3..6, z 11..14. */
#define PZ0 2
#define PZ1 14
static int pond_d(int dx) { return dx <= -3 ? 1 : dx <= 1 ? 3 : 6; }
static void dig(void)
{
    for (int dz = -12; dz <= 20; dz++) for (int dx = -14; dx <= 14; dx++) {
        int x = sx + dx, z = sz + dz;
        for (int y = gy - 9; y < gy - 1; y++) set_block(x, y, z, DIRT);
        set_block(x, gy - 1, z, GRASS);
        for (int y = gy; y < gy + 12 && y < WH; y++) set_block(x, y, z, AIR);
        if (dx >= -6 && dx <= 6 && dz >= PZ0 && dz <= PZ1)
            for (int k = 1; k <= pond_d(dx); k++) set_block(x, gy - k, z, WATER);
        if (dx >= 3 && dx <= 6 && dz >= 11 && dz <= PZ1) set_block(x, gy + 2, z, LEAVES);
    }
}

/* ---------- a player ---------- */

typedef struct { int landed, hooked, snapped, thrown, early, late, casts; long fight_f; } score_t;
static score_t T;
static int ph;                             /* frames in the policy's state */

/* One frame of a player who reads the water. tx, tz: where to cast. Returns the frame's button. */
static bool skilled(float tx, float tz)
{
    fish_info_t f;
    fish_info(&f);
    ph++;
    switch (f.st) {
    case FS_IDLE: aim(tx, tz); ph = 0; T.casts++; return !held_b;   /* (a fresh press) */
    case FS_FLY: case FS_WAIT: return false;
    case FS_NIB: if (!f.take) { ph = 0; return false; } return ph >= 8;   /* struck a quarter second after it goes under */
    }
    /* a fish on: watch it; let a run away take line, turned against its side; reel in the rests and when slack */
    float ex = f.fx - P.x, ez = f.fz - P.z, d = sqrtf(ex * ex + ez * ez) + 1e-4f, bear = atan2f(ez, ex);
    bool away = f.run && (f.vx * ex + f.vz * ez) / d > 0.2f;
    yaw = bear; pitch = -0.4f;
    if (away) {
        float lat = f.vx * -ez / d + f.vz * ex / d;
        yaw = bear - (lat > 0 ? 1 : -1) * 0.6f;    /* the rod to the other side */
        return d < f.line - 0.4f;                   /* only the slack */
    }
    return true;
}

/* One frame of a player who does not read it: casts anywhere in reach, strikes at a random moment, reels at random. */
static int rwait, rtog;
static bool chance(float tx, float tz)
{
    (void)tx; (void)tz;
    fish_info_t f;
    fish_info(&f);
    switch (f.st) {
    case FS_IDLE: {
        float a = 1.5708f + (frnd() - 0.5f) * 1.6f, r = 3 + frnd() * 12;
        aim(px + cosf(a) * r, pz + sinf(a) * r);
        rwait = (int)(-logf(1 - frnd() * 0.999f) * 40 * FPS);   /* a strike after 40 s on average */
        T.casts++;
        return !held_b;
    }
    case FS_FLY: return false;
    case FS_WAIT: case FS_NIB: return --rwait <= 0 && !held_b;
    }
    if (--rtog <= 0) { rtog = 15; return frnd() < 0.5f; }
    return held_b;
}

static void count(int st0)                 /* what the frame did */
{
    fish_info_t f;
    fish_info(&f);
    if (st0 != FS_HOOK && f.st == FS_HOOK) T.hooked++;
    if (f.st == FS_HOOK) T.fight_f++;
}

/* An hour (or n frames) of a player; returns fish landed. */
static int play(bool (*who)(float, float), int frames, const float *spots, int nspot)
{
    memset(&T, 0, sizeof T);
    fish_clear();
    int c0 = fish_caught, k = 0;
    for (int i = 0; i < frames; i++) {
        fish_info_t f;
        fish_info(&f);
        int c = fish_caught;
        step_in(who(spots[k * 2], spots[k * 2 + 1]));
        count(f.st);
        if (fish_caught != c) k = (k + 1) % nspot;  /* fished out: the next spot */
    }
    T.landed = fish_caught - c0;
    return T.landed;
}

/* A fight with a fish of gene g hooked 9 blocks out; returns 1 landed, 0 lost, and the frames it took. */
static int fight(int g, bool hold_reel, int *frames)
{
    fish_clear(); signs_clear();
    yaw = 1.5708f; pitch = -0.4f; held_b = 0;
    hold_player();
    fish_hook_at(px + 0.3f, pz + 9, g);
    int c = fish_caught, l = fish_lost;
    for (int i = 0; i < 180 * FPS; i++) {
        step_in(hold_reel ? true : skilled(0, 0));
        if (fish_caught != c || fish_lost != l || !fish_hooked()) { *frames = i; return fish_caught != c; }
    }
    *frames = 180 * FPS;
    return 0;
}

int main(int argc, char **argv)
{
    shots = argc > 1 ? argv[1] : NULL;
    runner_init();
    spawn_plain_only = true;                               /* the scene is the seed's old start (PLAN 19.8 moved the start to a tree) */
    chosen_seed = 4545;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    if (gy > WH - 16) gy = WH - 16;
    if (gy < 12) gy = 12;
    dig();
    px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    tod = LK_DAY_LEN / 3;
    wave_hold = 0;
    wild_rest = false;
    climate_hold(0, 0);
    M.start = 1 + SPRING; M.day = SEASON_D + SEASON_D / 2;     /* midsummer */
    mobs_clear();
    yaw = 1.5708f; pitch = -0.5f;
    step();

    int noon = night_start() / 2, dusk = night_start(), h = night_start() / 13;
    int deep_x = sx + 4, open_z = sz + 6, cov_z = sz + 13;
    int top;
    printf("pond: depth %d %d %d at x -5 -1 4; air %.1f C, the place's year %.1f C\n",
           fish_depth(sx - 5, open_z, &top), fish_depth(sx - 1, open_z, &top), fish_depth(deep_x, open_z, &top),
           (season_temp(sx, sz) - T_FREEZE) / (float)DEG, (climate_at(sx, sz).t - T_FREEZE) / (float)DEG);

    /* ---------- spot ---------- */
    tod = noon; step();
    int r1 = fish_rate(sx - 5, open_z), r3 = fish_rate(sx - 1, open_z), r6 = fish_rate(deep_x, open_z), rc = fish_rate(deep_x, cov_z);
    printf("spot: rate 1 deep %d, 3 deep %d, 6 deep %d, under a crown %d (per 256 of a usual spot's)\n", r1, r3, r6, rc);
    CHECK(r3 > 0 && r1 * 10 <= r3 * 3, "one block deep / three at most 0.3 (%d / %d)", r1, r3);
    CHECK(r6 > 0 && rc * 10 >= r6 * 17 && rc * 10 <= r6 * 21, "under a crown / open 1.7 .. 2.1 (%d / %d)", rc, r6);

    /* ---------- hour ---------- */
    tod = h / 2; step(); int rd = fish_rate(deep_x, open_z);
    tod = dusk; step(); int rk = fish_rate(deep_x, open_z);
    tod = noon; step();
    printf("hour: dawn %d, dusk %d, noon %d\n", rd, rk, r6);
    CHECK(rd * 100 >= r6 * 108 && rd * 100 <= r6 * 125 && rk * 100 >= r6 * 108 && rk * 100 <= r6 * 125, "dawn and dusk / noon 1.08 .. 1.25 (%d %d / %d)", rd, rk, r6);

    /* ---------- moths: a light by the water ---------- */
    small_put_moths(deep_x + 2, gy, open_z, MOTH_PER); int rm = fish_rate(deep_x, open_z);
    small_put_moths(deep_x + 6, gy, open_z, MOTH_PER); int rf = fish_rate(deep_x, open_z);
    small_clear();
    printf("moths: a light 2 blocks off with %d moths %d, 6 off %d, none %d\n", MOTH_PER, rm, rf, r6);
    CHECK(rm * 100 >= r6 * 130 && rm * 100 <= r6 * 160, "moths falling in from a light by the water: bites 1.3 .. 1.6 (%d / %d)", rm, r6);
    CHECK(rf == r6, "a light farther than the moths fall: no change (%d / %d)", rf, r6);

    /* ---------- cold ---------- */
    M.day = SEASON_D * 3 + SEASON_D / 2;                       /* midwinter */
    step();
    int tw = season_temp(sx, sz), rw = fish_rate(deep_x, open_z);
    set_block(deep_x, gy, open_z, ICE);
    int ri = fish_rate(deep_x, open_z), di = fish_depth(deep_x, open_z, &top);
    set_block(deep_x, gy, open_z, AIR);
    printf("cold: midwinter air %.1f C, rate %d (summer %d); under ice %d (depth seen %d)\n", (tw - T_FREEZE) / (float)DEG, rw, r6, ri, di);
    if (tw < T_FREEZE + 4 * DEG) CHECK(rw * 10 < r6, "near-freezing water: under a tenth of summer's bites (%d / %d)", rw, r6);
    CHECK(ri == 0 && di == 0, "under ice: no bites");
    M.day = SEASON_D + SEASON_D / 2; step();

    /* ---------- rises ---------- */
    int rings[2] = {0, 0}, rich = 0, poor = 0;
    for (int w = 0; w < 2; w++) {
        tod = w ? dusk - h : noon;
        fish_clear();
        for (int i = 0; i < 20 * 60 * FPS; i++) {
            step();
            fish_see_t o;
            for (int k = 0; k < FISH_RINGS; k++)
                if (fish_see(k, &o) && o.look == 48) {
                    rings[w]++;
                    int d = fish_depth(ffloor(o.x), ffloor(o.z), &top), dx = ffloor(o.x) - sx;
                    if (d == 1) poor++;
                    else if (d == 6 && dx <= 5 && ffloor(o.z) - sz < 10) rich++;
                }
        }
    }
    printf("rises: 20 minutes at noon %d rings, near dusk %d; 1-deep columns %d, open 6-deep %d (4 x 8 columns each)\n", rings[0], rings[1], poor, rich);
    CHECK(rings[0] > 0 && rings[1] >= rings[0] * 3, "the evening rise: dusk / noon 3 or more (%d / %d)", rings[1], rings[0]);
    CHECK(rich >= poor * 5 / 2 && rich > 0, "rings fall on rich water: deep / shallow 2.5 or more (%d / %d)", rich, poor);
    tod = noon; step();

    /* ---------- depth ---------- */
    double kg[7] = {0};
    for (int d = 1; d <= 6; d++) { for (int i = 0; i < 400; i++) kg[d] += fish_kg(fish_gene(d, rnd())); kg[d] /= 400; }
    printf("depth: mean kg 1 %.2f, 2 %.2f, 3 %.2f, 6 %.2f\n", kg[1], kg[2], kg[3], kg[6]);
    CHECK(kg[1] < kg[2] && kg[2] < kg[3] && kg[3] < kg[6], "a fish's mass rises with depth");

    /* ---------- wait ---------- */
    double wait_bare = 0;
    {
        double sum = 0; int n = 0;
        int r = fish_rate(deep_x, open_z);
        fish_clear();
        for (int b = 0; b < 40; b++) {
            float spot_x = (float)deep_x + 0.5f, spot_z = (float)(sz + 4 + b % 4) + 0.5f;   /* (cast to fresh water each time) */
            aim(spot_x, spot_z);
            step_in(true); step_in(false);
            int t0 = -1;
            for (int i = 0; i < 1200 * FPS; i++) {
                fish_info_t f;
                fish_info(&f);
                if (f.st == FS_WAIT && t0 < 0) t0 = i;
                if (f.st == FS_NIB && f.take) { if (t0 >= 0) { sum += (double)(i - t0) / FPS; n++; } break; }
                if (f.st == FS_IDLE && i > 2) break;
                step();
            }
            step_in(true); step_in(false); step_in(true); step_in(false);   /* (strike, then reel in what is left) */
            fish_clear();
        }
        double want = FISH_BASE_S * 256.0 / r, mean = n ? sum / n : 0;
        printf("wait: %d takes, mean %.0f s (the model %.0f s at rate %d; the nibbles add %.1f s)\n", n, mean, want, r, 1.5 * 37.5 / FPS);
        CHECK(n >= 30 && fabs(mean - want) <= want / 4 + 3, "the mean wait for a take is the model's within a quarter (%.0f, %.0f)", mean, want);
        wait_bare = mean;
    }

    /* ---------- bait: a worm on the hook ---------- */
    {
        CHECK(FISH_BAIT_K >= 256 * 17 / 10 && FISH_BAIT_K <= 256 * 23 / 10, "a worm on the hook raises the bites within live bait's 1.7 .. 2.3 (%.2f)", FISH_BAIT_K / 256.0);
        double sum = 0, want_sum = 0; int n = 0, took = 0, kept = 0, gone = 0, nibs = 0, casts = 200;
        fish_clear();
        for (int b = 0; b < casts; b++) {
            inv_take(I_WORM, inv_count(I_WORM));
            inv_add(I_WORM, 1);
            float spot_x = (float)deep_x + 0.5f, spot_z = (float)(sz + 4 + b % 4) + 0.5f;
            aim(spot_x, spot_z);
            step_in(true); step_in(false);
            took += inv_count(I_WORM) == 0 && fish_baited();
            want_sum += FISH_BASE_S * 256.0 / (fish_rate(ffloor(spot_x), ffloor(spot_z)) * FISH_BAIT_K >> 8);   /* (the clock runs: the model at each cast) */
            int t0 = -1, bit = 0;
            for (int i = 0; i < 1200 * FPS; i++) {
                fish_info_t f;
                fish_info(&f);
                if (f.st == FS_WAIT && t0 < 0) t0 = i;
                if (f.st == FS_NIB && !bit) { bit = 1; nibs++; gone += !fish_baited(); }
                if (f.st == FS_NIB) { if (f.take) { if (t0 >= 0) { sum += (double)(i - t0) / FPS; n++; } break; } }
                if (f.st == FS_IDLE && i > 2) break;
                step();
            }
            step_in(true); step_in(false); step_in(true); step_in(false);
            fish_clear();
        }
        /* a cast with no bite: reeled in, the worm is still on, and the next cast takes none from the bag */
        inv_take(I_WORM, inv_count(I_WORM)); inv_add(I_WORM, 2);
        aim((float)deep_x + 0.5f, (float)(sz + 4) + 0.5f);
        step_in(true); step_in(false);
        for (int i = 0; i < 4 * FPS; i++) { fish_info_t f; fish_info(&f); if (f.st == FS_WAIT) break; step(); }
        step_in(true); step_in(false);                     /* reeled in as it lands, before any bite */
        for (int i = 0; i < FPS; i++) step();
        aim((float)deep_x + 0.5f, (float)(sz + 5) + 0.5f);
        step_in(true); step_in(false);
        kept = fish_baited() && inv_count(I_WORM) == 1;
        step_in(true); step_in(false); fish_clear(); inv_take(I_WORM, inv_count(I_WORM));
        double mean = n ? sum / n : 0, ratio = mean > 0 ? wait_bare / mean : 0;
        printf("bait: %d takes of %d casts with a worm, mean wait %.0f s (the model %.0f s) against %.0f s bare: %.2f times the bites (the model %.2f); a worm went on at %d casts, gone at %d of %d bites\n",
               n, casts, mean, want_sum / casts, wait_bare, ratio, FISH_BAIT_K / 256.0, took, gone, nibs);
        double want = want_sum / casts;
        CHECK(n >= 180 && fabs(mean - want) <= want / 4 + 3, "the mean wait for a take with a worm is the model's within a quarter (%.0f, %.0f; bare %.0f)", mean, want, wait_bare);
        CHECK(took == casts, "each cast with a worm in the bag put it on the hook (%d of %d)", took, casts);
        CHECK(nibs > 0 && gone == nibs, "the fish that bites has the worm (%d of %d bites left the hook bare)", gone, nibs);
        CHECK(kept, "a cast with no bite keeps its worm: the next cast takes none from the bag");
    }

    /* ---------- bait: a frog on the hook (LIFE.md step 6) ---------- */
    {
        int n = 0, small = 0, took = 0, casts = 160, bare_n = 0, bare_big = 0, top;
        double kg = 0, bare_kg = 0;
        fish_clear();
        for (int b = 0; b < casts; b++) {
            inv_take(I_WORM, inv_count(I_WORM)); inv_take(I_FROG, inv_count(I_FROG));
            if (b & 1) inv_add(I_FROG, 1);         /* every other cast bare: the same water's fish to set against */
            float spot_x = (float)deep_x + 0.5f, spot_z = (float)(sz + 4 + b % 4) + 0.5f;
            aim(spot_x, spot_z);
            step_in(true); step_in(false);
            took += (b & 1) && inv_count(I_FROG) == 0 && fish_bait() == 2;
            for (int i = 0; i < 1200 * FPS; i++) {
                fish_info_t f;
                fish_info(&f);
                if (f.st == FS_NIB) {
                    float m = fish_kg(f.gene);
                    if (b & 1) { n++; kg += m; small += m < 0.25f; } else { bare_n++; bare_kg += m; bare_big += m >= 0.25f; }
                    break;
                }
                if (f.st == FS_IDLE && i > 2) break;
                step();
            }
            step_in(true); step_in(false); step_in(true); step_in(false);
            fish_clear();
        }
        /* in water under 3 deep with a worm and a frog in the bag, the worm goes on (a frog is for the deep's big fish) */
        int sx2 = -1, sz2 = 0;
        for (int dz = -12; dz <= 12 && sx2 < 0; dz++) for (int dx = -12; dx <= 12; dx++) { int d = fish_depth(deep_x + dx, sz + dz, &top); if (d >= 1 && d <= 2) { sx2 = deep_x + dx; sz2 = sz + dz; break; } }
        int shallow = -1;
        if (sx2 >= 0) {
            inv_take(I_WORM, inv_count(I_WORM)); inv_take(I_FROG, inv_count(I_FROG)); inv_add(I_WORM, 1); inv_add(I_FROG, 1);
            aim((float)sx2 + 0.5f, (float)sz2 + 0.5f);
            step_in(true); step_in(false);
            shallow = fish_bait();
            step_in(true); step_in(false); fish_clear();
        }
        inv_take(I_WORM, inv_count(I_WORM)); inv_take(I_FROG, inv_count(I_FROG));
        printf("frog bait: %d bites of %d casts, mean %.2f kg, %d under 0.25 kg; bare: %d bites, mean %.2f kg, %d of 0.25 kg up; a frog went on at %d casts; shallow with a worm too: bait %d\n",
               n, casts / 2, n ? kg / n : 0, small, bare_n, bare_n ? bare_kg / bare_n : 0, bare_big, took, shallow);
        CHECK(n >= 10 && small == 0, "only a fish big enough to eat a frog takes one (life.h's window, 0.25 kg up: %d under of %d)", small, n);
        int fit[7] = {0};                          /* the share of each depth's fish that would take a frog */
        for (int d = 1; d <= 6; d++) for (uint32_t h = 0; h < 4096; h++) fit[d] += fish_kg(fish_gene(d, h * 16)) >= 0.25f;
        printf("frog bait: the fish of 0.25 kg up by depth 1-6: %d%% %d%% %d%% %d%% %d%% %d%%\n", fit[1] * 100 / 4096, fit[2] * 100 / 4096, fit[3] * 100 / 4096, fit[4] * 100 / 4096, fit[5] * 100 / 4096, fit[6] * 100 / 4096);
        CHECK(took == casts / 2, "each cast with a frog in the bag put it on the hook (%d of %d)", took, casts / 2);
        CHECK(shallow == 1, "in shallow water with both, the worm goes on (%d)", shallow);
    }

    /* ---------- bait: a crayfish on the hook (LIFE.md step 8): a 30 g prey, so only a fish whose window holds 30 g takes it ---------- */
    {
        int n = 0, bad = 0, took = 0, casts = 320, bare_n = 0, bare_fit = 0;
        double wait = 0, wait_bare = 0;
        fish_clear();
        for (int b = 0; b < casts; b++) {
            inv_take(I_WORM, inv_count(I_WORM)); inv_take(I_FROG, inv_count(I_FROG)); inv_take(I_CRAYFISH, inv_count(I_CRAYFISH));
            if (b & 1) inv_add(I_CRAYFISH, 1);
            float spot_x = (float)deep_x + 0.5f, spot_z = (float)(sz + 4 + b % 4) + 0.5f;
            aim(spot_x, spot_z);
            step_in(true); step_in(false);
            took += (b & 1) && inv_count(I_CRAYFISH) == 0 && fish_bait() == 3;
            int t0 = -1;
            for (int i = 0; i < 1200 * FPS; i++) {
                fish_info_t f;
                fish_info(&f);
                if (f.st == FS_WAIT && t0 < 0) t0 = i;
                if (f.st == FS_NIB) {
                    float lo, hi, m = fish_kg(f.gene);
                    life_window(m, LM_WATER, 1, false, &lo, &hi);
                    bool fits = log10f(0.03f) >= lo && log10f(0.03f) <= hi;
                    if (b & 1) { n++; bad += !fits; wait += i - t0; } else { bare_n++; bare_fit += fits; wait_bare += i - t0; }
                    break;
                }
                if (f.st == FS_IDLE && i > 2) break;
                step();
            }
            step_in(true); step_in(false); step_in(true); step_in(false);
            fish_clear();
        }
        inv_take(I_CRAYFISH, inv_count(I_CRAYFISH));
        printf("crayfish bait: %d bites of %d casts, %d of a fish whose window misses 30 g; bare: %d bites, %d of them a fish that would take 30 g; a crayfish went on at %d casts\n",
               n, casts / 2, bad, bare_n, bare_fit, took);
        CHECK(n >= 10 && bad == 0, "only a fish that eats a 30 g crayfish takes one (%d wrong of %d)", bad, n);
        double ratio = n && bare_n && wait > 0 ? (wait_bare / bare_n) / (wait / n) : 0;
        printf("crayfish bait: mean wait %.0f s on the hook, %.0f s bare, bites %.2fx as fast\n", n ? wait / n / FPS : 0, bare_n ? wait_bare / bare_n / FPS : 0, ratio);
        CHECK(ratio > 1.4 && ratio < 2.8, "live bait brings bites about twice as fast, the model's %.1fx within 40%% (Bailey 2019 1.7-2.3x; %.2fx)", FISH_BAIT_K / 256.0, ratio);
        CHECK(took == casts / 2, "each cast with a crayfish in the bag put it on the hook (%d of %d)", took, casts / 2);
    }

    /* ---------- fight ---------- */
    int g5 = 0;
    while (fish_kg(g5) < 5) g5++;
    int hold = 0, sk = 0, ft[4] = {0}, fn[4] = {0};
    for (int i = 0; i < 10; i++) { int fr; hold += fight(g5, true, &fr); if (fight(g5, false, &fr)) { sk++; } }
    static const float masses[4] = {0.1f, 0.5f, 2, 5};
    for (int m = 0; m < 4; m++) {
        int g = 0;
        while (fish_kg(g) < masses[m]) g++;
        for (int i = 0; i < 8; i++) { int fr; if (fight(g, false, &fr)) { ft[m] += fr; fn[m]++; } }
    }
    printf("fight: a 5 kg fish landed holding reel %d of 10, by skill %d of 10; seconds to land 0.1 kg %.1f, 0.5 kg %.1f, 2 kg %.1f, 5 kg %.1f\n",
           hold, sk, fn[0] ? ft[0] / (float)fn[0] / FPS : 0, fn[1] ? ft[1] / (float)fn[1] / FPS : 0, fn[2] ? ft[2] / (float)fn[2] / FPS : 0, fn[3] ? ft[3] / (float)fn[3] / FPS : 0);
    CHECK(hold == 0, "a 5 kg fish is never landed by holding reel (%d)", hold);
    CHECK(sk >= 6, "a 5 kg fish is landed 6 in 10 or more by skill (%d)", sk);
    bool rising = true;
    for (int m = 1; m < 4; m++) if (!fn[m] || !fn[m - 1] || ft[m] * fn[m - 1] <= ft[m - 1] * fn[m]) rising = false;
    CHECK(rising, "a fight lasts longer the bigger the fish");

    /* ---------- skill ---------- */
    {
        float spots[4] = {(float)deep_x + 0.5f, (float)cov_z + 0.5f, (float)sx + 5.5f, (float)sz + 12.5f};
        int a = play(skilled, 3600 * FPS, spots, 2);
        score_t ta = T;
        int b = play(chance, 3600 * FPS, spots, 2);
        score_t tb = T;
        printf("skill: an hour reading the water lands %d (%d casts, %d hooked); at random %d (%d casts, %d hooked)\n", a, ta.casts, ta.hooked, b, tb.casts, tb.hooked);
        CHECK(a >= 4 * b && a >= 8, "skill lands 4 times or more what chance does (%d, %d)", a, b);
    }

    /* ---------- food ---------- */
    {
        bool ok = true;
        static const double es[] = {0.5, 1, 2, 4};
        for (int e = 0; e < 4; e++) {
            memset(P.inv, 0, sizeof P.inv);
            P.food = 20;
            double catch_ = 0, sum = 0; int n = 0, band = 0;
            for (int t = 1; t <= 4 * 3600; t++) {
                if (t % 30 == 0 && P.food) P.food--;
                while (P.food <= 16) {                     /* eat a cooked fish */
                    int i = 0;
                    while (i < INV_N && !(P.inv[i].n && P.inv[i].id == I_COOKED_FISH)) i++;
                    if (i == INV_N) break;
                    P.food += items[I_COOKED_FISH].food;
                    if (P.food > 20) P.food = 20;
                    if (--P.inv[i].n == 0) P.inv[i].id = 0;
                }
                /* a fish of depth 3 (about 1.3 kept at the target): e times what hunger takes */
                for (catch_ += es[e] / 30.0 / (1.3 * items[I_COOKED_FISH].food); catch_ >= 1; catch_--) {
                    int k = fish_keep(fish_gene(3, rnd()), rnd());
                    if (k) inv_add(I_COOKED_FISH, k);
                }
                if (t > 3600 && t % 60 == 0) { int f = food_stock(); sum += f; n++; if (f >= 10 && f <= 45) band++; }
            }
            printf("food: fish at %.1fx what hunger takes: the stock %.1f, in 10 .. 45 %d%% of minutes\n", es[e], sum / n, band * 100 / n);
            if (sum / n < 10 || sum / n > 45 || band * 100 < n * 80) ok = false;
        }
        CHECK(ok, "fish as the only food: the stock stays in 10 .. 45");
        memset(P.inv, 0, sizeof P.inv);
    }

    /* ---------- screen, and the pictures ---------- */
    {
        fish_clear(); toast_clear();
        tod = noon;
        float pts[4] = {(float)deep_x + 0.5f, (float)sz + 8.5f, (float)deep_x + 0.5f, (float)sz + 8.5f};
        int bad = 0, frames = 0;
        bool shot_cast = false, shot_bob = false, shot_bite = false, shot_fight = false, shot_run = false;
        fish_ring_at((float)sx - 2.5f, (float)sz + 6.5f, 0);
        fish_ring_at((float)sx + 1.2f, (float)sz + 9.2f, 1);
        for (int i = 0; i < 20; i++) { yaw = 1.5708f; pitch = -0.3f; step_in(false); }
        hold_player(); input_t in0 = {0}; runner_step(in0);
        save_ppm("rings");
        memset(&T, 0, sizeof T);
        for (int i = 0; i < 900 * FPS && frames < 9000; i++) {
            fish_info_t f;
            fish_info(&f);
            bool b = skilled(pts[0], pts[1]);
            hold_player();
            input_t in = {0};
            if (b) { in.held = BTN_L; if (!held_b) in.pressed = BTN_L; }
            held_b = b;
            bool near = f.st != FS_WAIT || i % 30 == 0;   /* (the long wait: a frame in 30 drawn) */
            if (near) {
                runner_step(in); frames++;
                game_render_full(ref);
                if (memcmp(ref, lcd, sizeof lcd)) bad++;
            } else runner_sim(in);
            fish_info(&f);
            if (f.st == FS_FLY && !shot_cast && near) { fish_see_t o; if (fish_see(FISH_RINGS, &o) && o.y > (float)gy + 1.5f) { save_ppm("cast"); shot_cast = true; } }
            if (f.st == FS_WAIT && !shot_bob && near) { save_ppm("bob"); shot_bob = true; }
            if (f.st == FS_NIB && f.take && !shot_bite && near) { save_ppm("bite"); shot_bite = true; }
            if (f.st == FS_HOOK && f.ten > 0.3f && !shot_fight && near) { save_ppm("fight"); shot_fight = true; fish_hook_at(px + 2, pz + 10, g5); }
            if (f.st == FS_HOOK && f.ten >= 0.5f && f.run && shot_fight && !shot_run && near) { save_ppm("run"); shot_run = true; }
            if (shot_run && f.st == FS_IDLE) break;
        }
        printf("screen: %d frames drawn while fishing, %d unlike a full render; pictures: cast %d, bob %d, bite %d, fight %d, run %d\n",
               frames, bad, shot_cast, shot_bob, shot_bite, shot_fight, shot_run);
        CHECK(frames > 300 && bad == 0, "the dirty-rect screen equals a full render while fishing (%d of %d)", bad, frames);
        CHECK(shot_bob && shot_bite && shot_fight, "the skilled player got to a bite and a fight on the screen");
    }


    /* ---------- seen (LIFE.md step 4) ---------- */
    {
        /* the pond made shallow: 1 deep for x -8..-1, 2 for 0..5, 3 for 6..8; crowns over both shallow parts' far end */
        for (int dz = -12; dz <= 20; dz++) for (int dx = -14; dx <= 14; dx++) {
            int x = sx + dx, z = sz + dz;
            for (int y = gy - 9; y < gy - 1; y++) set_block(x, y, z, DIRT);
            set_block(x, gy - 1, z, GRASS);
            for (int y = gy; y < gy + 12 && y < WH; y++) set_block(x, y, z, AIR);
            if (dx >= -8 && dx <= 8 && dz >= PZ0 && dz <= PZ1)
                for (int k = 1; k <= (dx < 0 ? 1 : dx <= 5 ? 2 : 3); k++) set_block(x, gy - k, z, WATER);
            if (((dx >= -5 && dx <= -2) || (dx >= 2 && dx <= 5)) && dz >= 10 && dz <= PZ1) set_block(x, gy + 2, z, LEAVES);
        }
        fish_clear(); toast_clear(); tod = noon;
        for (int i = 0; i < 4; i++) step();
        /* shown against bites, square by square: 300 slots of 30 s; a square's bite density the mean of its blocks' rates */
        int gx0 = (sx - 8 + 1) >> 1, gx1 = (sx + 5 - 1) >> 1, gz0 = (sz + PZ0 + 1) >> 1, gz1 = (sz + PZ1 - 1) >> 1;
        double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, nsq = 0, deep = 0, rs = 0, rn = 0, all_r = 0, all_n = 0;
        int shown = 0, x, z, g;
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = gx0; gx <= gx1; gx++) {
            double r = 0; int top;
            for (int k = 0; k < 4; k++) r += fish_rate(gx * 2 + (k & 1), gz * 2 + (k >> 1)) / 4.0;
            int n = 0;
            for (int t = 0; t < 300; t++) if (fish_square(gx, gz, t, &x, &z, &g)) { n++; rs += fish_rate(x, z); rn++; }
            for (int k = 0; k < 4; k++) { all_r += fish_rate(gx * 2 + (k & 1), gz * 2 + (k >> 1)); all_n++; }
            double f = n / 300.0;
            sa += r; sb += f; saa += r * r; sbb += f * f; sab += r * f; nsq++; shown += n;
            (void)top;
        }
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = (sx + 6) >> 1; gx <= (sx + 8) >> 1; gx++)
            for (int t = 0; t < 300; t++) if (fish_square(gx, gz, t, &x, &z, &g)) { int top; if (fish_depth(x, z, &top) > 2) deep++; }
        double cov = sab / nsq - sa / nsq * sb / nsq, va = saa / nsq - sa / nsq * sa / nsq, vb = sbb / nsq - sb / nsq * sb / nsq;
        double rr = va > 0 && vb > 0 ? cov / sqrt(va * vb) : 0, pay = rn ? rs / rn / (all_r / all_n) : 0;
        printf("seen: %d shallow squares, fish shown in %.0f%% of 30 s slots; shown against bite density r = %.2f; casting where fish show bites %.2f times a blind cast; shown over 3 deep %.0f\n",
               (int)nsq, 100.0 * shown / (nsq * 300), rr, pay, deep);
        CHECK(rr > 0.8, "fish shown where bites are: shown against bite density r > 0.8 (%.2f)", rr);
        CHECK(deep == 0, "none shown in water over 2 deep (%.0f)", deep);
        CHECK(pay >= 1.2, "casting where fish show pays: bites 1.2 times or more a blind cast in the same water (%.2f)", pay);

        /* the dark, a murky water: none */
        int dark = 0, murk = 0;
        tod = dusk + h * 2; step();
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = gx0; gx <= gx1; gx++) for (int t = 0; t < 60; t++) dark += fish_square(gx, gz, t, &x, &z, &g);
        int sky_night = sky_S;
        tod = noon; step();
        for (int dz = PZ0; dz <= PZ1; dz++) for (int dx = -8; dx <= 8; dx++) {
            int c = col_of(sx + dx, sz + dz);
            clook[c >> 1] = (uint8_t)((clook[c >> 1] & ~(15 << ((c & 1) << 2))) | (LOOK_LUSH << ((c & 1) << 2)));
        }
        for (int gz = gz0; gz <= gz1; gz++) for (int gx = gx0; gx <= gx1; gx++) for (int t = 0; t < 60; t++) murk += fish_square(gx, gz, t, &x, &z, &g);
        float pa[2] = {(float)sx + 0.5f, (float)sz - 1.5f};
        px = (float)sx + 0.5f; pz = (float)sz + 1.3f; yaw = 1.5708f; pitch = -0.8f;
        for (int i = 0; i < 12; i++) step();
        hold_player(); { input_t in0 = {0}; runner_step(in0); }
        save_ppm("seen_murky");
        for (int dz = PZ0; dz <= PZ1; dz++) for (int dx = -8; dx <= 8; dx++) {
            int c = col_of(sx + dx, sz + dz);
            clook[c >> 1] = (uint8_t)(clook[c >> 1] & ~(15 << ((c & 1) << 2)));
        }
        printf("seen: at night (daylight %d of 7) %d, in murky water %d\n", sky_night, dark, murk);
        CHECK(dark == 0 && murk == 0, "none in the dark or in murky water (%d, %d)", dark, murk);

        /* the pictures: shallow clear water at noon from the bank's edge, then a night */
        pitch = -0.8f;
        for (int i = 0, most = -1; i < 120 * FPS; i++) {   /* (the moment with the most fish ahead) */
            step();
            if (i % 8) continue;
            int n = 0;
            for (int k = 0; k < FISH_SHOW; k++) {
                fish_see_t o;
                if (fish_see(FISH_RINGS + 2 + k, &o) && o.s > 0.3f && o.z - P.z > 1 && fabsf(o.x - P.x) < (o.z - P.z) * 0.7f) n++;
            }
            if (n > most) { most = n; if (n >= 4) break; }
        }
        hold_player(); { input_t in0 = {0}; runner_step(in0); }
        save_ppm("seen");
        int nseen = 0;
        for (int k = 0; k < FISH_SHOW; k++) { fish_see_t o; nseen += fish_see(FISH_RINGS + 2 + k, &o); }
        tod = dusk + h * 2; for (int i = 0; i < 12; i++) step();
        hold_player(); { input_t in0 = {0}; runner_step(in0); }
        save_ppm("seen_night");
        tod = noon; for (int i = 0; i < 12; i++) step();
        CHECK(nseen > 0, "fish shown from the bank at noon (%d)", nseen);
        int nblind = 0;                    /* (LIFE.md 10: a blind white fish lives only in a cave's deep water: a pond in the open shows none) */
        for (int i = 0; i < 20 * FPS; i++) { step(); for (int k = 0; k < FISH_SHOW; k++) { fish_see_t o; if (fish_see(FISH_RINGS + 2 + k, &o) && o.kind == FV_BLIND) nblind++; } }
        printf("seen: blind white fish in a pond in the open over 20 s: %d\n", nblind);
        CHECK(nblind == 0, "no blind white fish in an open pond (%d)", nblind);

        /* scatter: walk at a fish (the dirty-rect screen against a full render each frame); a sneak does not */
        int gone_f = -1, near_f = -1, bad = 0, frames = 0, sneak_gone = 0, back[3] = {0, 0, 0};
        bool shot = false;
        for (int pass = 0; pass < 2; pass++) {
            fish_clear();
            px = pa[0]; pz = pa[1];
            for (int i = 0; i < 30; i++) step();
            fish_see_t o;
            float tx = 0, tz = 0, best = 1e9f;
            for (int k = 0; k < FISH_SHOW; k++)
                if (fish_see(FISH_RINGS + 2 + k, &o) && o.s > 0.2f && (o.kind == FV_FISH || o.kind == FV_SWIM || o.kind == FV_SCHOOL)) {   /* (a fish: not a strider, a crayfish or tadpoles) */
                    float e = (o.x - px) * (o.x - px) + (o.z - pz) * (o.z - pz);
                    if (e < best) best = e, tx = o.x, tz = o.z;
                }
            if (best > 1e8f) { printf("seen: no fish to walk at\n"); break; }
            int ox = ffloor(tx), oz = ffloor(tz), at = -1, r0 = fish_rate(ox, oz);
            P.x = px; P.z = pz; P.vx = P.vz = 0;
            for (int i = 0; i < 6 * FPS; i++) {
                float ex = tx - P.x, ez = tz - P.z, d = sqrtf(ex * ex + ez * ez);
                P.yaw = atan2f(ez, ex); P.pitch = -0.6f; M.tod = (uint32_t)tod;
                input_t in = {0};
                if (d > 0.8f) in.ly = 127;
                if (pass) in.held = BTN_SNEAK;
                runner_step(in); frames++;
                if (!pass) { game_render_full(ref); if (memcmp(ref, lcd, sizeof lcd)) bad++; }
                bool there = false;
                for (int k = 0; k < FISH_SHOW; k++)
                    if (fish_see(FISH_RINGS + 2 + k, &o) && (o.kind == FV_FISH || o.kind == FV_SWIM || o.kind == FV_SCHOOL) && iabs(ffloor(o.x) - ox) <= 2 && iabs(ffloor(o.z) - oz) <= 2) there = true;
                float fx_ = tx - P.x, fz_ = tz - P.z;
                if (at < 0 && fx_ * fx_ + fz_ * fz_ <= 4) at = i;
                if (!pass && at >= 0 && !shot && i == at + 4) { save_ppm("seen_scatter"); shot = true; }
                if (!pass && at >= 0 && !there) { near_f = at; gone_f = i; break; }
            }
            if (pass) sneak_gone = at < 0 ? 2 : fish_rate(ox, oz) < r0;   /* (scattered: the spot scared; 2: never came near) */
            if (pass && at < 0) printf("seen: the sneak never came within 2 blocks\n");
            if (!pass && gone_f >= 0) {            /* back after a while: off 8 blocks, the scattered square's fish return */
                int gx = (ox - (ox & 1)) / 2, gz = (oz - (oz & 1)) / 2;
                for (int t = 0; t < 300; t++) back[0] += fish_square(gx, gz, t, &x, &z, &g);
                px = pa[0]; pz = pa[1] - 6;
                for (int i = 0; i < 41 * FPS; i++) { step(); if (i == 20 * FPS) for (int t = 0; t < 300; t++) back[1] += fish_square(gx, gz, t, &x, &z, &g); }
                for (int t = 0; t < 300; t++) back[2] += fish_square(gx, gz, t, &x, &z, &g);
            }
        }
        printf("seen: walking at a fish it was gone %d frames after you came within 2 blocks; sneaking it stayed %s; screen %d of %d frames unlike a full render\n",
               gone_f - near_f, sneak_gone == 1 ? "no" : sneak_gone ? "(never near)" : "yes", bad, frames);
        CHECK(near_f >= 0 && gone_f - near_f <= FPS, "a fish walked at is gone within 1 s of coming within 2 blocks (%d frames)", gone_f - near_f);
        CHECK(!sneak_gone, "a sneak within 2 blocks does not scatter them (%d)", sneak_gone);
        printf("seen: the scattered square shows fish in %d of 300 slots just after, %d 20 s on, %d 41 s on\n", back[0], back[1], back[2]);
        CHECK(back[0] < back[2] / 2 && back[1] < back[2] / 2 && back[2] > 0, "scattered fish come back after 40 s, not before (%d %d %d)", back[0], back[1], back[2]);
        CHECK(bad == 0, "the dirty-rect screen equals a full render with fish swimming and scattering (%d of %d)", bad, frames);
    }

    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
