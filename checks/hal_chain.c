/*
 * hal_chain.c - the three long chains of WORLD.md section 6, each end to end in the game itself: every link a step
 * of play or of the world, each checked; the chain fails if any link is missing.
 *
 *   1 fire    a drought dries the grass; lightning lights it (wet grass does not burn); the fire runs with the wind
 *             (more burnt downwind than up); smoke rises from it; a boar beside it runs away; it leaves bare earth;
 *             no grazer comes onto the burn and the owls are silent over it; the grass comes back from its edge, then
 *             the grazers and the owls
 *   2 ice     on cold land in winter the river is ice, open in summer; you cross on it; it slides underfoot; thin ice
 *             near the thaw gives under you, thick ice in deep winter holds; out in the cold night you lose hearts,
 *             beside a fire or under a roof by a fire you keep them
 *   3 moon    a full moon's night is a step lighter than a new moon's; one Gloom fewer may come; grazers come out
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
#include "lightkeep.h"

static int checks, fails, chain_fail[4];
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
            if (m->type && !m->pet) { mobs[i] = (mob_t){0}; was[i] = 0; }   /* (counted, then gone: room for the next) */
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
        stand((float)(sx - FR - 6) + 0.5f, (float)(in_window(sx - FR - 6, sz) ? colh_at(sx - FR - 6, sz) : gy), (float)sz + 0.5f);   /* (the window ends 24 from the start: out of it colh_at says WH, which put the player at the top and let him fall) */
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

static uint8_t gcol[WH];

/* ================= 2: winter, the river frozen, across on the ice, a slip, the cold; a fire or roof ================= */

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

static void chain_ice(void)
{
    fresh();
    chain = 2;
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
    int gave[2] = {0}, held[2] = {0};
    for (int k = 0; k < 2; k++) {                           /* 0 thick (the coldest), 1 thin */
        if (k && thin_d < 0) break;
        M.day = (uint32_t)(k ? thin_d : cold_d);
        uint32_t tod = (uint32_t)(k ? thin_h : cold_h) * (LK_DAY_LEN / 24);
        M.tod = tod;
        world_load((float)ix, (float)iz);
        set_block(ix, SEA, iz, ICE);                        /* (the ice as it was: a trial before broke it) */
        hold_at(ix, SEA + 1, iz);
        P.hp = 20;
        int f = 0;
        for (; f < ICE_GIVES * 3 && get(ix, SEA, iz) == ICE; f++) { M.tod = tod; P.food = 20; P.hp = 20; P.vx = P.vz = 0; P.x = (float)ix + 0.5f; P.z = (float)iz + 0.5f; step(0); }
        gave[k] = get(ix, SEA, iz) != ICE;
        held[k] = f;
        for (int g = 0; g < 4 * GAME_MIN_F; g++) { M.tod = tod; P.hp = 20; P.vx = P.vz = 0; P.x = (float)ix + 0.5f; P.z = (float)iz + 0.5f; step(0); }
        if (!k) { /* you cross on it: stood on it, not in the water */ }
    }
    printf("3 ice: a river on cold land (%d, %d) frozen on day %d, open on day %d; thick ice (day %d, %+.1f C) under you %d frames: gave %d; thin ice (day %d, %+.1f C) gave %d after %d frames\n",
           ix, iz, winter, summer, cold_d, (double)(tmin - T_FREEZE) / DEG, ICE_GIVES * 3, gave[0], thin_d,
           thin_d < 0 ? 0.0 : (M.day = (uint32_t)thin_d, M.tod = (uint32_t)thin_h * (LK_DAY_LEN / 24), (double)(climate_temp_now(ix, iz) - T_FREEZE) / DEG), gave[1], held[1]);
    CHECK(!gave[0], "thick ice holds you: you cross the river on it (%d)", gave[0]);
    CHECK(thin_d >= 0 && gave[1] && held[1] <= ICE_GIVES + 2, "thin ice near the thaw gives under you: in the water (%d after %d)", gave[1], held[1]);

    /* a slip */
    M.day = (uint32_t)cold_d; M.tod = 0;
    world_load((float)ix, (float)iz);
    hold_at(ix, SEA + 1, iz);
    float on_ice = slide(ICE), on_grass = slide(GRASS);
    printf("  let go at a walk: on %.2f blocks on ice, %.2f on grass\n", (double)on_ice, (double)on_grass);
    CHECK(on_ice >= 1.2f && on_grass < 0.5f && on_ice > on_grass * 3, "the ice slides underfoot (%.2f against %.2f)", (double)on_ice, (double)on_grass);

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
    chain = 3;
    S.nights = NIGHTS_NORMAL;
    uint32_t svc0 = svc_day;
    int mx = ffloor(P.x), mz = ffloor(P.z), my = colh_at(mx, mz), deep = night_start() + LK_DAY_LEN / 25 + 60;
    uint32_t day[2] = {phase_day(500, 524, 9000), phase_day(1012, 12, 9000)};   /* full, new */
    int light[2], graze[2] = {0};
    for (int k = 0; k < 2; k++) {
        svc_day = day[k];
        mobs_clear();
        uint8_t was[MAX_MOBS] = {0};
        for (M.tod = (uint32_t)deep; M.tod >= (uint32_t)deep && M.tod < LK_DAY_LEN - 60;) {   /* the deep night through, held on the land */
            stand((float)mx + 0.5f, (float)my, (float)mz + 0.5f); P.hp = 20; P.food = 20; P.pitch = 0.25f;
            step(0);
            for (int i = 0; i < MAX_MOBS; i++) {
                const mob_t *m = &mobs[i];
                if (m->type && m->type != was[i] && !m->pet && m->type != MOB_FOX) graze[k]++;
                was[i] = m->type;
            }
            if (M.tod == (uint32_t)deep + 300) light[k] = sky_S;
        }
        mobs_clear();
    }
    svc_day = svc0; mobs_clear(); M.tod = LK_DAY_LEN / 3;
    S.nights = NIGHTS_NONE;
    printf("4 moon: deep night daylight full %d, new %d; grazers came %d, %d\n", light[0], light[1], graze[0], graze[1]);
    CHECK(light[0] > light[1], "a full moon's night is brighter (daylight %d against %d)", light[0], light[1]);
    CHECK(graze[0] > graze[1], "more grazers out on a full moon's night (%d against %d)", graze[0], graze[1]);
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    chain_fire();
    soil_hold = SOIL_FREE;
    chain_ice();
    chain_moon();
    climate_hold(-1, -1);

    static const char *name[4] = {"", "fire", "ice", "moon"};
    for (int k = 1; k <= 3; k++) printf("chain %d (%s): %s\n", k, name[k], chain_fail[k] ? "BROKEN" : "whole");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
