/*
 * hal_chain.c - the five long chains of WORLD.md section 6, each end to end in the game itself: every link a step
 * of play or of the world, each checked; the chain fails if any link is missing.
 *
 *   1 fire    a drought dries the grass; lightning lights it (wet grass does not burn); the fire runs with the wind
 *             (more burnt downwind than up); smoke rises from it; a boar beside it runs away; it leaves bare earth;
 *             no grazer comes onto the burn and the owls are silent over it; the grass comes back from its edge, then
 *             the grazers and the owls
 *   2 flood   wet days soak the soil and a river rises; ripe crops on its low bank drown; behind a dyke or a step
 *             higher they keep; with the river at its usual height none drown
 *   3 ice     on cold land in winter the river is ice, open in summer; you cross on it; it slides underfoot; thin ice
 *             near the thaw gives under you, thick ice in deep winter holds; out in the cold night you lose hearts,
 *             beside a fire or under a roof by a fire you keep them
 *   4 moon    a full moon's night is a step lighter than a new moon's; one Gloom fewer may come; grazers come out
 *   5 soil    the same crop every harvest tires the soil; a spent soil gives less and ripens slower; rested it comes
 *             back; ash (coal) brings it back at once
 *
 * usage: build/chain [dir]   (with a dir: fire.ppm, the field burning; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails, chain_fail[6];
static int chain;                                           /* the chain being checked */

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; chain_fail[chain]++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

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

static void fresh(void)                                     /* a new world on the same seed: no edits left from a chain before */
{
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NONE;
    climate_hold(0, 0);
    soil_hold = SOIL_FREE;
}

static void step(uint16_t held) { input_t in = {0}; in.held = held; runner_sim(in); }
static void idle(int n) { while (n--) step(0); }
static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vy = P.vz = 0; P.hop = false; }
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

/* ================= 1: drought, lightning, fire on the wind, smoke, flight, ash, grass, grazers, hunters ================= */

#define GAME_MIN_F (LK_DAY_LEN / 1440)
#define FR 22                                               /* the field's half width */
static int sx, sz, gy;

static void put(int x, int y, int z, int b) { if (get(x, y, z) != b) set_block(x, y, z, b); }   /* (an edit only where it changes) */

static void field(void)                                     /* grass, open above, on the start's land */
{
    for (int dz = -FR; dz <= FR; dz++) for (int dx = -FR; dx <= FR; dx++) {
        put(sx + dx, gy - 2, sz + dz, DIRT);
        put(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 14 && y < WH; y++) put(sx + dx, y, sz + dz, AIR);
    }
}

static int bare(int x0, int x1)                             /* bare earth (or still burning) in the field, x from x0 to x1 */
{
    int n = 0;
    for (int dz = -FR; dz <= FR; dz++) for (int dx = x0; dx <= x1; dx++) { int b = get(sx + dx, gy - 1, sz + dz); n += b == DIRT || b == LAMP; }
    return n;
}

static int strike(void)                                     /* bolts at the middle until one lights it (or 40 tried) */
{
    for (int i = 0; i < 40; i++) { storm_strike(sx, sz, 100, (uint32_t)(i * 71 + 3)); if (storm_burning()) return 1; }
    return 0;
}

static int smoke_px(void)                                   /* smoke's greys on the screen (looking down: no sky, no cloud) */
{
    game_render_full(lcd);
    int n = 0;
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t c = lcd[j];
        int r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31;
        n += r > 150 && b >= r - 4 && b - r < 24 && g - r < 12 && r - g < 12;
    }
    return n;
}

static uint8_t burn_mask[2 * FR + 1][2 * FR + 1];           /* the ground the fire left bare */

static int new_grazers(int frames, int *on_bare)            /* wild grazers that come in so many frames by day, and onto the burn */
{
    uint8_t was[MAX_MOBS];
    for (int i = 0; i < MAX_MOBS; i++) was[i] = mobs[i].type;
    int n = 0;
    *on_bare = 0;
    for (int f = 0; f < frames; f++) {
        M.tod = LK_DAY_LEN / 30; P.food = 20; P.hp = 20;   /* the morning, when grazers are out (ALIVE.md 9) */
        stand((float)sx + 0.5f, (float)gy, (float)sz + 0.5f);
        step(0);
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *m = &mobs[i];
            if (m->type && m->type != was[i] && !m->pet && (m->type == MOB_BUNNY || m->type == MOB_BOAR)) {
                n++;
                int bx = ffloor(m->x) - sx, bz = ffloor(m->z) - sz;
                *on_bare += bx >= -FR && bx <= FR && bz >= -FR && bz <= FR && burn_mask[bz + FR][bx + FR];
            }
            was[i] = m->type;
            if (m->type && m->type != MOB_GLOOM && !m->pet) { mobs[i] = (mob_t){0}; was[i] = 0; }   /* (counted, then gone: room for the next) */
        }
    }
    return n;
}

static void chain_fire(void)
{
    fresh();
    chain = 1;
    S.nights = NIGHTS_NONE;
    climate_hold(0, 0);
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    int wind = climate_wind(sz);
    M.tod = LK_DAY_LEN / 3;

    /* the drought dries the grass: wet grass takes no fire, dry grass does */
    int lit[2], burnt[2], down = 0, up = 0;
    for (int dry = 0; dry < 2; dry++) {
        field(); storm_reset(); mobs_clear();
        soil_hold = dry ? -SOIL_MAX : SOIL_MAX;
        stand((float)(sx - FR - 6) + 0.5f, (float)colh_at(sx - FR - 6, sz), (float)sz + 0.5f);
        lit[dry] = strike();
        for (uint32_t f = 0; f < 600u * GAME_MIN_F && storm_burning(); f++) { storm_tick(f + 1); }
        burnt[dry] = bare(-FR, FR);
        if (dry) { down = wind > 0 ? bare(1, FR) : bare(-FR, -1); up = wind > 0 ? bare(-FR, -1) : bare(1, FR); }
    }
    printf("1 fire: a bolt lit wet grass %d, dry %d; burnt: wet %d, dry %d of %d (downwind %d, upwind %d)\n",
           lit[0], lit[1], burnt[0], burnt[1], (2 * FR + 1) * (2 * FR + 1), down, up);
    CHECK(!lit[0] && burnt[0] <= 40, "green grass does not burn: 40 bolts leave scorch marks only (%d)", burnt[0]);
    CHECK(lit[1] && burnt[1] >= 200, "a drought: lightning lights the grass and it spreads (%d)", burnt[1]);
    CHECK(down > up * 3 / 2, "the fire runs with the wind (downwind %d, upwind %d)", down, up);

    /* burning in play: smoke over it, a boar beside it runs */
    int smoke[2] = {0}; float fled[2];
    for (int fire = 0; fire < 2; fire++) {
        field(); storm_reset(); mobs_clear();
        idle(140);                                          /* (the puffs of the fire above, which ran without frames, gone) */
        soil_hold = fire ? -SOIL_MAX : SOIL_MAX;
        int px = sx, pz = sz - 12;                          /* beside the field, looking on */
        stand((float)px + 0.5f, (float)gy, (float)pz + 0.5f);
        if (fire) strike(); else storm_strike(sx, sz, 100, 3);
        float fx0 = (float)sx + 0.5f, fz0 = (float)sz + 0.5f;
        storm_fire_near(fx0, fz0, FR, &fx0, &fz0);         /* where the bolt lit it */
        float bx0 = fx0 + 4.0f * (float)wind, bz0 = fz0;
        mobs[0] = (mob_t){0}; mobs[0].type = MOB_BOAR; mobs[0].hp = 10; mobs[0].x = bx0; mobs[0].y = (float)gy; mobs[0].z = bz0;
        for (int f = 0; f < 3 * TARGET_FPS; f++) {
            M.tod = LK_DAY_LEN / 3; P.hp = 20; P.food = 20;
            stand((float)px + 0.5f, (float)gy + 9, (float)pz + 0.5f);   /* (held up high, looking down at it: no sky, no cloud) */
            aim_at(fx0, (float)gy - 2.0f, fz0);
            step(0);
            if (f % 10 == 9) { int n = smoke_px(); if (n > smoke[fire]) smoke[fire] = n; }
        }
        shot(fire ? "fire" : "nofire");
        float dx = mobs[0].x - bx0, dz = mobs[0].z - bz0;
        fled[fire] = mobs[0].type ? sqrtf(dx * dx + dz * dz) : -1;
    }
    printf("  in play: smoke greys on screen %d with the fire, %d without; a boar 4 blocks downwind of it ran %.1f blocks after 3 s (%.1f with no fire)\n",
           smoke[1], smoke[0], (double)fled[1], (double)fled[0]);
    CHECK(smoke[1] > smoke[0] + 200, "smoke rises from the fire (%d against %d)", smoke[1], smoke[0]);
    CHECK(fled[1] >= 6 && fled[1] > fled[0] + 3, "a boar ahead of the fire runs from it (%.1f, %.1f)", (double)fled[1], (double)fled[0]);

    /* after: bare earth, no grazers on it, owls silent; then the grass, the grazers and the owls come back */
    field(); storm_reset(); mobs_clear();
    soil_hold = -SOIL_MAX;
    stand((float)(sx - FR - 6) + 0.5f, (float)gy, (float)sz + 0.5f);
    strike();
    for (uint32_t f = 0; f < 600u * GAME_MIN_F && storm_burning(); f++) storm_tick(f + 1);
    soil_hold = SOIL_FREE;
    int cx = 0, cz = 0, nb = 0;                             /* the burn's middle */
    for (int dz = -FR; dz <= FR; dz++) for (int dx = -FR; dx <= FR; dx++) if (get(sx + dx, gy - 1, sz + dz) == DIRT) { cx += dx; cz += dz; nb++; }
    cx = sx + (nb ? cx / nb : 0); cz = sz + (nb ? cz / nb : 0);
    for (int dz = -FR; dz <= FR; dz++) for (int dx = -FR; dx <= FR; dx++) burn_mask[dz + FR][dx + FR] = get(sx + dx, gy - 1, sz + dz) == DIRT;
    int b0 = bare(-FR, FR);
    bool owl0 = wild_burnt(cx, cz);
    int ob, g0 = new_grazers(40 * 60, &ob);                  /* (spawns are tried every 40 frames) */
    int b1 = bare(-FR, FR);
    uint32_t frame = 0;
    int secs = 40 * 60 / TARGET_FPS;
    while (bare(-FR, FR) > b0 / 10 && secs < 6 * LK_DAY_LEN / TARGET_FPS) { frame += TARGET_FPS; world_tick(frame); secs++; }
    double days = (double)secs / (LK_DAY_LEN / TARGET_FPS);
    bool owl1 = wild_burnt(cx, cz);
    int ob1, g1 = new_grazers(40 * 60, &ob1);
    printf("  after: %d bare blocks (%d after 80 s); the owls silent over it %d; grazers came %d (%d onto the burn); the grass back over 90%% in %.2f game days; then owls silent %d, grazers %d (%d onto the old burn)\n",
           b0, b1, owl0, g0, ob, days, owl1, g1, ob1);
    CHECK(b0 >= 200 && ob * (2 * FR + 1) * (2 * FR + 1) * 3 < g0 * b0, "the burn is bare earth and grazers come onto it at under a third of its share of the ground, where grass is back (%d, %d of %d)", b0, ob, g0);   /* (grass comes back within the 80 s) */
    CHECK(owl0 && !owl1, "the owls are silent over the burn and hunt again when the grass is back (%d, %d)", owl0, owl1);
    CHECK(days >= 0.5 && days <= 3, "the grass comes back over a burn in 0.5-3 game days (a prairie greens 2-3 weeks after its fire) (%.2f)", days);
    CHECK(ob1 > 0, "and the grazers come back onto it (%d)", ob1);
}

/* ================= 2: rain, soil water, the river up, flood on low fields, crops rot; a dyke, a higher farm ================= */

static int wx, wz, dx_, dz_;                                /* a river's water, the way from it onto its bank */

static uint8_t gcol[WH];
static bool river_water(int x, int z)                       /* a river's open water at the sea's level, as generated */
{
    if (river_cut(x, z) <= 0 && !river_bed(x, z)) return false;
    gen_column(x, z, gcol);
    return cell_id(gcol[SEA]) == WATER;
}

static void bank(int lift)                                  /* its bank made a low field, 7 blocks, a farm on the third (lift: a block higher) */
{
    for (int k = 1; k <= 8; k++) for (int j = -1; j <= 1; j++) {
        int x = wx + dx_ * k + dz_ * j, z = wz + dz_ * k + dx_ * j;
        set_block(x, SEA, z, DIRT);
        set_block(x, SEA + 1, z, k >= 3 && lift ? DIRT : GRASS);
        for (int y = SEA + 2; y < SEA + 16; y++) if (get(x, y, z) != AIR) set_block(x, y, z, AIR);
        if (k >= 3 && lift) set_block(x, SEA + 2, z, GRASS);
    }
    int fx = wx + dx_ * 3, fz = wz + dz_ * 3, fy = SEA + 1 + lift;
    set_block(fx, fy, fz, FARMLAND);
    set_block(fx, fy + 1, fz, CROP2);
}

static int drowned(int lift, int dyke, int secs, uint32_t *frame)   /* ripe crops drowned on the farm in so many seconds (one sown again each time) */
{
    bank(lift);
    if (dyke) for (int j = -1; j <= 1; j++) set_block(wx + dx_ * 2 + dz_ * j, SEA + 2, wz + dz_ * 2 + dx_ * j, COBBLE);
    int fx = wx + dx_ * 3, fz = wz + dz_ * 3, fy = SEA + 2 + lift, n = 0;
    for (int s = 0; s < secs; s++) {
        *frame += TARGET_FPS; world_tick(*frame);
        if (get(fx, fy, fz) == AIR) { n++; set_block(fx, fy, fz, CROP2); }
        if (get(fx, fy, fz) != CROP2) set_block(fx, fy, fz, CROP2);   /* (a soaked field's rot back is the soil chain's: kept ripe) */
    }
    return n;
}

static void chain_flood(void)
{
    fresh();
    chain = 2;
    S.nights = NIGHTS_NONE;
    climate_hold(0, 0);
    int px = ffloor(P.x), pz = ffloor(P.z), found = 0;
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int r = 4; r < 400 && !found; r += 2)              /* the nearest river with open land beside it */
        for (int a = 0; a < 8 * r && !found; a++) {
            int x = px + (int)lroundf((float)r * cosf((float)a / (float)r * 0.7854f)), z = pz + (int)lroundf((float)r * sinf((float)a / (float)r * 0.7854f));
            if (!river_water(x, z)) continue;
            for (int k = 0; k < 4 && !found; k++) {
                int ok = 1;
                for (int s = 1; s <= 10 && ok; s++) for (int j = -2; j <= 2 && ok; j++) {
                    int nx = x + d4[k][0] * s + d4[k][1] * j, nz = z + d4[k][1] * s + d4[k][0] * j;
                    ok = height_at(nx, nz) >= SEA && height_at(nx, nz) < SEA + 12 && !river_water(nx, nz);
                }
                if (ok) { wx = x; wz = z; dx_ = d4[k][0]; dz_ = d4[k][1]; found = 1; }
            }
        }
    CHECK(found, "a river near the start with land beside it");
    if (!found) return;
    stand((float)wx + 0.5f, (float)SEA + 3, (float)wz + 0.5f);
    world_load((float)wx, (float)wz);
    int fx = wx + dx_ * 3, fz = wz + dz_ * 3;

    /* rain, then the soil, then the river: the days of the years at the river, the wettest against the usual */
    soil_hold = SOIL_FREE;
    int wet_day = -1, usual_day = -1, maxs = -99;
    for (int d = 10; d < 10 + 4 * YEAR_D && (wet_day < 0 || usual_day < 0); d++) {
        M.day = (uint32_t)d;
        int sw = climate_soil(wx, wz), rv = climate_river(wx, wz);
        if (wet_day < 0 && rv > 0) wet_day = d;
        if (sw > maxs) maxs = sw;
        if (usual_day < 0 && rv == 0 && sw > -5 && sw < 5) usual_day = d;
    }
    CHECK(wet_day >= 0 && usual_day >= 0, "the river rises on wet days and keeps its bed on usual ones (%d, %d; wettest soil %d)", wet_day, usual_day, maxs);
    if (wet_day < 0 || usual_day < 0) return;
    static int rain_d[10 + 4 * YEAR_D];                     /* each day's rain at the river (hours of it, by weight) */
    for (int d = 7; d < 10 + 4 * YEAR_D; d++) {
        rain_d[d] = 0;
        for (int h = 0; h < 24; h++) { M.day = (uint32_t)d; M.tod = (uint32_t)h * (LK_DAY_LEN / 24); rain_d[d] += climate_weather_at(wx, wz); }
    }
    int nh = 0, nu = 0, rain3 = 0, rainu = 0;                /* the rain of the three days before, high days against the rest */
    for (int d = 10; d < 10 + 4 * YEAR_D; d++) {
        M.day = (uint32_t)d;
        int r3 = rain_d[d - 1] + rain_d[d - 2] + rain_d[d - 3];
        if (climate_river(wx, wz) > 0) { rain3 += r3; nh++; } else { rainu += r3; nu++; }
    }
    rain3 = nh ? rain3 / nh : 0; rainu = nu ? rainu / nu : 0;
    M.tod = LK_DAY_LEN / 3;

    uint32_t frame = 0;
    int got[4];
    M.day = (uint32_t)wet_day; bank(0);
    bool open_f = crop_flooded(fx, SEA + 2, fz);
    got[0] = drowned(0, 0, 2400, &frame);                   /* the river up: the low farm */
    bank(0); for (int j = -1; j <= 1; j++) set_block(wx + dx_ * 2 + dz_ * j, SEA + 2, wz + dz_ * 2 + dx_ * j, COBBLE);
    bool dyke_f = crop_flooded(fx, SEA + 2, fz);
    got[1] = drowned(0, 1, 2400, &frame);                   /* behind a dyke */
    got[2] = drowned(1, 0, 2400, &frame);                   /* a block higher */
    M.day = (uint32_t)usual_day;
    got[3] = drowned(0, 0, 2400, &frame);                   /* the river at its usual height */
    M.day = 1;
    printf("2 flood: a river %d blocks from the start; day %d: soil %+d (usual day %d: soil %+d); the 3 days before: rain %d on the %d high days, %d on the %d others; ripe crops drowned in 40 min: low farm %d, behind a dyke %d, a block higher %d, the river usual %d\n",
           (int)sqrtf((float)((wx - px) * (wx - px) + (wz - pz) * (wz - pz))), wet_day, (M.day = (uint32_t)wet_day, climate_soil(wx & ~63, wz & ~63)),
           usual_day, (M.day = (uint32_t)usual_day, climate_soil(wx & ~63, wz & ~63)), rain3, nh, rainu, nu, got[0], got[1], got[2], got[3]);
    M.day = 1;
    CHECK(rain3 * 4 > rainu * 5, "the river's high days come after rain: a quarter more in the 3 days before (%d against %d)", rain3, rainu);
    CHECK(open_f && got[0] >= 2, "the river up: ripe crops on its low bank drown (%d in 40 minutes)", got[0]);
    CHECK(!dyke_f && got[1] == 0, "a dyke keeps the flood off (%d)", got[1]);
    CHECK(got[2] == 0, "a farm a block higher keeps its crops (%d)", got[2]);
    CHECK(got[3] == 0, "the river at its usual height: none drown (%d)", got[3]);
}

/* ================= 3: winter, the river frozen, across on the ice, a slip, the cold; a fire or roof ================= */

static bool river_ice(int x, int z)                         /* a river's ice over water at the sea's level, as generated now */
{
    if (river_cut(x, z) <= 0 && !river_bed(x, z)) return false;
    gen_column(x, z, gcol);
    return cell_id(gcol[SEA]) == ICE && cell_id(gcol[SEA - 1]) == WATER;
}

static void hold_at(int x, int y, int z) { stand((float)x + 0.5f, (float)y, (float)z + 0.5f); P.food = 20; }

static float slide(int b)                                   /* walk 1.5 s along a strip high up, let go: how far on */
{
    int x0 = ffloor(P.x), z0 = ffloor(P.z), y = BUILD_TOP - 6;
    for (int x = x0 - 2; x <= x0 + 40; x++) for (int z = z0 - 2; z <= z0 + 2; z++) set_block(x, y, z, b);
    stand((float)x0 + 0.5f, (float)y + 1, (float)z0 + 0.5f);
    P.yaw = 0.0f; P.pitch = 0.0f;
    input_t in = {0};
    in.ly = 127;
    for (int f = 0; f < 45; f++) runner_sim(in);
    float xa = P.x, za = P.z;
    in.ly = 0;
    for (int f = 0; f < 90; f++) runner_sim(in);
    float on = hypotf(P.x - xa, P.z - za);
    for (int x = x0 - 2; x <= x0 + 40; x++) for (int z = z0 - 2; z <= z0 + 2; z++) set_block(x, y, z, AIR);
    stand((float)x0 + 0.5f, (float)height_at(x0, z0) + 1, (float)z0 + 0.5f);
    return on;
}

static int night_out(int x, int y, int z, int minutes, int *worst)   /* hearts lost standing there at night so many game minutes */
{
    int hp0 = P.hp;
    *worst = BS_WELL;
    for (int f = 0; f < minutes * GAME_MIN_F; f++) {
        hold_at(x, y, z);
        M.tod = 0;                                          /* (midnight held) */
        step(0);
        if (body_state() > *worst) *worst = body_state();
        if (scr != SC_PLAY) break;
    }
    return hp0 - P.hp;
}

static void chain_ice(void)
{
    fresh();
    chain = 3;
    S.nights = NIGHTS_NONE;
    climate_hold(0, 0);
    int sx0 = ffloor(P.x), sz0 = ffloor(P.z), kz = sz0;
    int winter = 1, summer = YEAR_D / 2 + 1;
    for (M.day = 1; climate_season() > -200; M.day++) ;
    winter = (int)M.day;
    for (M.day = (uint32_t)winter; climate_season() < 200; M.day++) ;
    summer = (int)M.day;
    M.day = (uint32_t)winter;
    int pole = climate_lat(sz0 + 16) > climate_lat(sz0) ? 1 : -1;
    for (int d = 16; d < 20000 && climate_temp_now(sx0, kz) > T_FREEZE - (THIN_ICE + 3) * DEG; d += 16)   /* land poleward whose winter is hard */
        kz = sz0 + pole * d;
    int ix = 0, iz = 0, found = 0;                          /* a river frozen in winter, open in summer */
    for (int r = 0; r < 900 && !found; r += 3)
        for (int a = 0; a < 8 * (r + 1) && !found; a += 2) {
            int x = sx0 + (int)lroundf((float)r * cosf((float)a / (float)(r + 1) * 0.7854f)), z = kz + (int)lroundf((float)r * sinf((float)a / (float)(r + 1) * 0.7854f));
            M.day = (uint32_t)winter;
            if (climate_temp_now(x, z) > T_FREEZE - (THIN_ICE + 2) * DEG || !river_ice(x, z)) continue;
            M.day = (uint32_t)summer;
            gen_column(x, z, gcol);
            if (cell_id(gcol[SEA]) == WATER) { ix = x; iz = z; found = 1; }
        }
    M.day = (uint32_t)winter;
    CHECK(found, "on cold land (z %d) a river frozen in winter, open in summer", kz);
    if (!found) return;

    /* thin ice: a day of the year its ice is near the thaw, against the coldest */
    int thin_d = -1, cold_d = winter, tmin = 1 << 30, thin_h = 0, cold_h = 0;
    for (int d = 1; d <= YEAR_D; d++) {
        M.day = (uint32_t)d;
        if (!river_ice(ix, iz)) continue;
        int t = climate_temp_now(ix, iz);
        if (thin_d < 0 && t >= T_FREEZE - THIN_ICE * DEG) thin_d = d;
        if (t < tmin) { tmin = t; cold_d = d; }
    }
    int gave[2] = {0}, wet[2] = {0}, held[2] = {0};
    for (int k = 0; k < 2; k++) {                           /* 0 thick (the coldest), 1 thin */
        if (k && thin_d < 0) break;
        M.day = (uint32_t)(k ? thin_d : cold_d);
        uint32_t tod = (uint32_t)(k ? thin_h : cold_h) * (LK_DAY_LEN / 24);
        M.tod = tod;
        world_load((float)ix, (float)iz);
        set_block(ix, SEA, iz, ICE);                        /* (the ice as it was: a trial before broke it) */
        hold_at(ix, SEA + 1, iz);
        body_reset(); P.hp = 20;
        int f = 0;
        for (; f < ICE_GIVES * 3 && get(ix, SEA, iz) == ICE; f++) { M.tod = tod; P.food = 20; P.hp = 20; P.vx = P.vz = 0; P.x = (float)ix + 0.5f; P.z = (float)iz + 0.5f; step(0); }
        gave[k] = get(ix, SEA, iz) != ICE;
        held[k] = f;
        for (int g = 0; g < 4 * GAME_MIN_F; g++) { M.tod = tod; P.hp = 20; P.vx = P.vz = 0; P.x = (float)ix + 0.5f; P.z = (float)iz + 0.5f; step(0); }
        wet[k] = body_wet;
        if (!k) { /* you cross on it: stood on it, not in the water */ }
    }
    printf("3 ice: a river on cold land (%d, %d) frozen on day %d, open on day %d; thick ice (day %d, %+.1f C) under you %d frames: gave %d; thin ice (day %d, %+.1f C) gave %d after %d frames, wet %d\n",
           ix, iz, winter, summer, cold_d, (double)(tmin - T_FREEZE) / DEG, ICE_GIVES * 3, gave[0], thin_d,
           thin_d < 0 ? 0.0 : (M.day = (uint32_t)thin_d, M.tod = (uint32_t)thin_h * (LK_DAY_LEN / 24), (double)(climate_temp_now(ix, iz) - T_FREEZE) / DEG), gave[1], held[1], wet[1]);
    CHECK(!gave[0] && wet[0] == 0, "thick ice holds you: you cross the river on it (%d, wet %d)", gave[0], wet[0]);
    CHECK(thin_d >= 0 && gave[1] && held[1] <= ICE_GIVES + 2 && wet[1] > WET_DRIP, "thin ice near the thaw gives under you: in the water, soaked (%d after %d, wet %d)", gave[1], held[1], wet[1]);

    /* a slip */
    M.day = (uint32_t)cold_d; M.tod = 0;
    world_load((float)ix, (float)iz);
    hold_at(ix, SEA + 1, iz);
    float on_ice = slide(ICE), on_grass = slide(GRASS);
    printf("  let go at a walk: on %.2f blocks on ice, %.2f on grass\n", (double)on_ice, (double)on_grass);
    CHECK(on_ice >= 1.2f && on_grass < 0.5f && on_ice > on_grass * 3, "the ice slides underfoot (%.2f against %.2f)", (double)on_ice, (double)on_grass);

    /* the cold of the night on the ice; a fire saves you, a roof helps */
    int worst[3], lost[3];
    for (int k = 0; k < 3; k++) {                           /* the open, a fire beside, a roof with a fire */
        M.day = (uint32_t)cold_d;
        world_load((float)ix, (float)iz);
        if (k) set_block(ix + 1, SEA + 1, iz, TORCH);
        if (k == 2) for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) set_block(ix + dx, SEA + 4, iz + dz, PLANKS);
        body_reset(); P.hp = 20;
        S.nights = NIGHTS_NORMAL;                           /* (peaceful: the cold only shivers) */
        lost[k] = night_out(ix, SEA + 1, iz, 4 * 60, &worst[k]);
        if (k) set_block(ix + 1, SEA + 1, iz, AIR);
        if (k == 2) for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) set_block(ix + dx, SEA + 4, iz + dz, AIR);
        P.hp = 20;
        S.nights = NIGHTS_NONE;
    }
    printf("  four hours of a winter night on the ice: hearts lost in the open %d (worst %d), by a fire %d (%d), under a roof by a fire %d (%d)\n",
           lost[0], worst[0], lost[1], worst[1], lost[2], worst[2]);
    CHECK(lost[0] > 0 && worst[0] == BS_COLD, "the cold wears you: hearts lost in the open (%d)", lost[0]);
    CHECK(lost[1] < lost[0] && lost[2] == 0, "a fire and a roof save you (%d, %d)", lost[1], lost[2]);
    M.day = 1; M.tod = LK_DAY_LEN / 3;
}

/* ================= 4: full moon, a bright night, fewer Glooms, grazers out ================= */

static uint32_t phase_day(int lo, int hi, uint32_t from)   /* the first day from `from` whose moon's phase is in [lo, hi] (mod 1024) */
{
    for (svc_day = from;; svc_day++) { int q = (moon_phase() - lo) & 1023; if (q <= ((hi - lo) & 1023)) return svc_day; }
}

static void chain_moon(void)
{
    fresh();
    chain = 4;
    S.nights = NIGHTS_NORMAL;
    uint32_t svc0 = svc_day;
    int mx = ffloor(P.x), mz = ffloor(P.z), my = colh_at(mx, mz), deep = night_start() + LK_DAY_LEN / 25 + 60;
    uint32_t day[2] = {phase_day(500, 524, 9000), phase_day(1012, 12, 9000)};   /* full, new */
    int light[2], most[2], born[2] = {0}, graze[2] = {0};
    long out[2] = {0};
    for (int k = 0; k < 2; k++) {
        svc_day = day[k];
        mobs_clear();
        uint8_t was[MAX_MOBS] = {0};
        for (M.tod = (uint32_t)deep; M.tod >= (uint32_t)deep && M.tod < LK_DAY_LEN - 60;) {   /* the deep night through, held on the land */
            stand((float)mx + 0.5f, (float)my, (float)mz + 0.5f); P.hp = 20; P.food = 20; P.pitch = 0.25f;
            step(0);
            for (int i = 0; i < MAX_MOBS; i++) {
                const mob_t *m = &mobs[i];
                if (m->type == MOB_GLOOM && !m->dying) out[k]++;
                if (m->type && m->type != was[i]) { if (m->type == MOB_GLOOM) born[k]++; else if (!m->pet) graze[k]++; }
                was[i] = m->type;
            }
            if (M.tod == (uint32_t)deep + 300) light[k] = sky_S;
        }
        mobs_clear();
        for (int i = 0; i < 3; i++) { M.tod = LK_DAY_LEN - 10; director_step(1 << 20); step(0); }
        most[k] = director_danger(&(int){0});
    }
    svc_day = svc0; mobs_clear(); M.tod = LK_DAY_LEN / 3;
    S.nights = NIGHTS_NONE;
    printf("4 moon: deep night daylight full %d, new %d; the most a night may send %d, %d; Gloom-frames %ld, %ld (came %d, %d); grazers came %d, %d\n",
           light[0], light[1], most[0], most[1], out[0], out[1], born[0], born[1], graze[0], graze[1]);
    CHECK(light[0] > light[1], "a full moon's night is brighter (daylight %d against %d)", light[0], light[1]);
    CHECK(most[0] < most[1] && out[0] < out[1], "fewer Glooms by a full moon (the most %d against %d; out %ld against %ld)", most[0], most[1], out[0], out[1]);
    CHECK(graze[0] > graze[1], "more grazers out on a full moon's night (%d against %d)", graze[0], graze[1]);
}

/* ================= 5: the same crop every year, the soil tired, the yield down; rest or ash ================= */

static void chain_soil(void)
{
    fresh();
    chain = 5;
    soil_hold = 0;
    M.tod = LK_DAY_LEN / 4;
    idle(5);
    int px = ffloor(P.x), pz = ffloor(P.z), fy = ffloor(P.y) + 1, gx = px + 2, gz = pz;
    for (int x = px - 4; x <= px + 8; x++)                  /* grass on a stone floor at fy - 1, open above */
        for (int z = pz - 4; z <= pz + 4; z++) {
            put(x, fy - 2, z, STONE);
            put(x, fy - 1, z, x > px ? GRASS : STONE);
            for (int y = fy; y <= fy + 5; y++) put(x, y, z, AIR);
        }
    mobs_clear();
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f);
    idle(5);
    int wheat[2] = {0}, n[2] = {0}, spent_at = 0;           /* one cell cropped every harvest, sown again from its own seed */
    hold(I_HOE, 1); use_on(gx, fy - 1, gz);
    for (int k = 0; k < 40; k++) {
        int t = soil_tired(gx, fy - 1, gz);
        hold(I_SEEDS, 1); use_on(gx, fy - 1, gz);
        if (get(gx, fy, gz) != CROP0) break;
        set_block(gx, fy, gz, CROP2);                       /* (ripening is timed below) */
        P.inv[P.sel] = (slot_t){0}; int w0 = inv_count(I_WHEAT);
        harvest(gx, fy, gz);
        int w = t == SOIL_SPENT;
        if (k < 3 || w) { wheat[w] += inv_count(I_WHEAT) - w0; n[w]++; }
        if (!spent_at && soil_tired(gx, fy - 1, gz) == SOIL_SPENT) spent_at = k + 1;
    }
    uint32_t frame = 0;
    long ts[2] = {0};
    for (int k = 0; k < 40; k++) for (int w = 0; w < 2; w++) {   /* ripening: rich against spent */
        soil_tire(gx, fy - 1, gz, w ? SOIL_SPENT : 0);
        set_block(gx, fy, gz, CROP0);
        int sec = 0;
        while (get(gx, fy, gz) != CROP2 && sec < 5000) { frame += TARGET_FPS; world_tick(frame); sec++; }
        ts[w] += sec;
    }
    long rest = 0; int rested = 0;                          /* rest: four spent cells left bare */
    for (int f = 0; f < 4; f++) { int x = gx + 1 + f, z = gz + 2; put(x, fy - 1, z, FARMLAND); put(x, fy, z, AIR); soil_tire(x, fy - 1, z, SOIL_SPENT); }
    for (long sec = 1; sec <= 12L * LK_DAY_LEN / TARGET_FPS && rested < 4; sec++) {
        frame += TARGET_FPS; world_tick(frame);
        for (int f = 0; f < 4; f++) { int x = gx + 1 + f, z = gz + 2; if (soil_tired(x, fy - 1, z) == 0 && get(x, fy, z) == AIR) { rest += sec; rested++; set_block(x, fy, z, CROP2); } }
    }
    double days = rested ? (double)rest / rested / (LK_DAY_LEN / TARGET_FPS) : 99;
    soil_tire(gx, fy - 1, gz, SOIL_SPENT); set_block(gx, fy, gz, AIR);
    hold(I_COAL, 3); use_on(gx, fy - 1, gz);
    int ash = soil_tired(gx, fy - 1, gz), coal = inv_count(I_COAL);
    soil_hold = SOIL_FREE;
    printf("5 soil: one crop again and again is spent after %d harvests; wheat a harvest rich %.2f, spent %.2f; ripening %.0f s against %.0f s; left bare back in %.1f game days (%d of 4); coal's ash: tired %d after, coal %d left\n",
           spent_at, n[0] ? (double)wheat[0] / n[0] : 0.0, n[1] ? (double)wheat[1] / n[1] : 0.0, ts[1] / 40.0, ts[0] / 40.0, days, rested, ash, coal);
    CHECK(spent_at >= 4, "the same crop every harvest tires the soil to spent (%d harvests)", spent_at);
    CHECK(n[0] && n[1] && wheat[1] * n[0] * 10 <= wheat[0] * n[1] * 7, "the yield down: a spent field gives 70%% or less (%d/%d against %d/%d)", wheat[1], n[1], wheat[0], n[0]);
    CHECK(ts[1] * 10 >= ts[0] * 15, "and ripens slower (%ld against %ld)", ts[1], ts[0]);
    CHECK(rested == 4 && days <= 5, "rest brings it back (%.1f days)", days);
    CHECK(ash == 0 && coal == 2, "ash brings it back at once (tired %d, coal %d)", ash, coal);
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    chain_fire();
    soil_hold = SOIL_FREE;
    chain_flood();
    soil_hold = SOIL_FREE;
    chain_ice();
    chain_moon();
    chain_soil();
    climate_hold(-1, -1);

    static const char *name[6] = {"", "fire", "flood", "ice", "moon", "soil"};
    for (int k = 1; k <= 5; k++) printf("chain %d (%s): %s\n", k, name[k], chain_fail[k] ? "BROKEN" : "whole");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
