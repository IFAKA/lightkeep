/*
 * hal_wonders.c - test host for the wonders and their lights (wonders.c): each
 * of the seven kinds is visited and lit through the real input path (aim, L),
 * the first of a kind gives its gift (its screen, the bit, the block lit), the
 * lights wake on the first morning (a pillar, the arrow), the pillar of the
 * next light shows in the sky at its bearing, the GOALS screen's LIGHTS tab
 * guides there, the star chart picks another. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render).
 *
 * usage: build/wonders [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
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
#include "../games/lightkeep/lightkeep.h"

#define VIEW_PX0 (SCREEN_W * 190)                          /* the picture without the bar of the "album keys" */
static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static const char *dir;

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int freeze_tod = -1;                                /* the hour kept still while a photo is taken (live and shell pictures are of one sky) */
static void step(uint16_t held)
{
    if (freeze_tod >= 0) M.tod = (uint32_t)freeze_tod;
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        int n = 0, fy = -1, fx = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (ref[i] != lcd[i]) { if (fy < 0) { fy = i / SCREEN_W; fx = i % SCREEN_W; } n++; }
        printf("mismatch frame %d scr %d: %d px, first at %d,%d\n", frames, scr, n, fx, fy);
        mismatches++; memcpy(lcd, ref, sizeof lcd);
    }
}

/* A frame of simulation only, for the long timing loops below (ripen, passives): not drawn. The next step()
 * still compares the whole screen with a full render, so a wrong dirty rect is still caught there. */
static void sim(void) { input_t in = {0}; runner_sim(in); }

static void idle(int n) { while (n--) step(0); }

static void step_in(uint16_t held, int8_t ly)            /* a button and the left stick */
{
    input_t in = {0};
    in.held = held; in.ly = ly;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}
static void tap(uint16_t b) { step(b); step(0); }
static void close_all(void) { for (int i = 0; i < 12 && scr != SC_PLAY; i++) { tap(scr == SC_CAMERA ? BTN_START : BTN_B); photos_settle(); idle(1); } }   /* (a world made over frames is finished at once) */   /* (B flies down in the camera) */

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static bool solid(int x, int y, int z) { return (bflag[get(x, y, z)] & F_SOLID) != 0; }
static bool open_cell(int x, int y, int z) { int b = get(x, y, z); return b == AIR || b == WATER || (bflag[b] & F_CROSS); }

/* A place to stand beside the light (feet and head open, something under the feet or water). */
static bool stand_by(const wonder_t *w)
{
    static const int8_t d[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (int dy = 0; dy >= -1; dy--)
        for (int k = 0; k < 8; k++) {
            int x = w->x + d[k][0], y = w->y + dy, z = w->z + d[k][1];
            if (open_cell(x, y, z) && open_cell(x, y + 1, z) && (solid(x, y - 1, z) || get(x, y, z) == WATER)) {
                stand((float)x + 0.5f, (float)y, (float)z + 0.5f);
                return true;
            }
        }
    return false;
}

static const char *const kind_file[NWK] = {"island", "geode", "ruin", "tree", "temple", "spire", "tower"};

static int blooms_r(const wonder_t *w, int r, int *bad, int *grass);
/* A land's blooms in the window (bad: not on grass, or beyond its reach), and its open grass. */
static int blooms_in(const wonder_t *w, int *bad, int *grass)
{
    return blooms_r(w, 30, bad, grass);
}

static int blooms_r(const wonder_t *w, int r, int *bad, int *grass)
{
    int n = 0;
    *bad = *grass = 0;
    for (int z = w->z - r; z <= w->z + r; z++)
        for (int x = w->x - r; x <= w->x + r; x++) {
            if (!in_window(x, z)) continue;
            int dx = x - w->x, dz = z - w->z, y = colh_at(x, z);
            bool in = dx * dx + dz * dz <= 24 * 24;
            int up = get(x, y, z);                     /* open grass: what a bloom may take (bare, a flower, a young tree) */
            if (in && get(x, y - 1, z) == GRASS && (up == AIR || up == BLOOM || up == SAPLING || (up >= FLOWER_R && up <= FLOWER_W))) ++*grass;
            for (int yy = 1; yy < WH - 1; yy++)
                if (get(x, yy, z) == BLOOM) { n++; if (get(x, yy - 1, z) != GRASS || !in) ++*bad; }
        }
    return n;
}

/* Blooms in the window within r of a column. */
static int blooms_near(int cx, int cz, int r)
{
    int n = 0;
    for (int z = cz - r; z <= cz + r; z++)
        for (int x = cx - r; x <= cx + r; x++) {
            if (!in_window(x, z)) continue;
            for (int yy = 1; yy < WH - 1; yy++) if (get(x, yy, z) == BLOOM) n++;
        }
    return n;
}

/* The picture the camera (a photo's own settings) gives now, its view rows only. */
static uint16_t pic_buf[SCREEN_W * SCREEN_H];
static void camera_pic(uint16_t *out)
{
    clouds_settle();
    held_light(0, 0, 0, 0);
    render_photo(true, true);
    game_render_full(pic_buf);
    render_photo(false, false);
    memcpy(out, pic_buf, (size_t)VIEW_PX0 * 2);
}
static int pic_diff(const uint16_t *a, const uint16_t *b)    /* pixels that differ by more than a creature's edge */
{
    int bad = 0;
    for (int i = 0; i < VIEW_PX0; i++) {
        if (a[i] == b[i]) continue;
        int dr = abs((a[i] >> 11) * 255 / 31 - (b[i] >> 11) * 255 / 31), dg = abs((a[i] >> 5 & 63) * 255 / 63 - (b[i] >> 5 & 63) * 255 / 63), db = abs((a[i] & 31) * 255 / 31 - (b[i] & 31) * 255 / 31);
        if (dr > 24 || dg > 24 || db > 24) bad++;
    }
    return bad;
}
static uint16_t pic_click[VIEW_PX0], pic_today[VIEW_PX0], pic_open[VIEW_PX0];

/* Crops on these cells, from seeds: the mean frames to ripe (cap: not all were). */
static bool water_near(int x, int y, int z)               /* water within 4 blocks: a crop there never feels a drought */
{
    for (int dz = -4; dz <= 4; dz++) for (int dx = -4; dx <= 4; dx++) if (get(x + dx, y - 1, z + dz) == WATER || get(x + dx, y, z + dz) == WATER) return true;
    return false;
}
static double ripen(const int (*c)[3], int n, int cap, int rounds)
{
    double sum = 0;
    for (int k = 0; k < rounds; k++) {
        int at[128] = {0}, left = n;
        for (int i = 0; i < n; i++) set_block(c[i][0], c[i][1], c[i][2], CROP0);
        for (int f = 1; f <= cap && left; f++) {
            sim();
            if (f % 10) continue;
            for (int i = 0; i < n; i++) if (!at[i] && get(c[i][0], c[i][1], c[i][2]) == CROP2) { at[i] = f; left--; }
        }
        for (int i = 0; i < n; i++) { sum += at[i] ? at[i] : cap; set_block(c[i][0], c[i][1], c[i][2], AIR); }
    }
    return sum / n / rounds;
}

/* Bunnies and boars about, on average, over n frames of daylight standing still (pets not counted). */
static double passives(int n)
{
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && !mobs[i].pet) mobs[i].type = 0;
    double sum = 0;
    for (int f = 0; f < n; f++) {
        M.tod = LK_DAY_LEN / 4;
        sim();
        for (int i = 0; i < MAX_MOBS; i++) sum += mobs[i].type && !mobs[i].pet;
    }
    return sum / n;
}

static bool starts(const char *s, const char *pre) { return !strncmp(s, pre, strlen(pre)); }
static bool toast_has(const char *pre)
{
    char a[40], b[40];
    for (int k = 0; k < 6; k++) if (toast_peek(k, a, b) && (starts(a, pre) || starts(b, pre))) return true;
    return false;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);

    /* a seed with every kind near its start */
    wonder_t found[NWK];
    uint32_t seed = 0;
    for (uint32_t s = 1; s < 400 && !seed; s++) {
        world_reset(s * 7919u);
        int sx = wonder_cell(world_spawn_x()), have = 0;
        for (int cz = -5; cz <= 5; cz++)
            for (int cx = sx - 5; cx <= sx + 5; cx++) {
                wonder_t w;
                if (wonder_in_cell(cx, cz, &w) && (!(have >> w.kind & 1) || abs(cx - sx) + abs(cz) < abs(wonder_cell(found[w.kind].x) - sx) + abs(wonder_cell(found[w.kind].z))))
                    { found[w.kind] = w; have |= 1 << w.kind; }   /* each kind's nearest */
            }
        if (have == (1 << NWK) - 1) seed = s * 7919u;
    }
    CHECK(seed, "a seed with all seven kinds near the start");

    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(10);

    /* ---------- asleep on the first day: no pillar, no arrow ---------- */
    const pillar_t *pl;
    int k, gx, gz;
    CHECK(!M.awake && wonders_pillars(&pl) == 0 && !guide_on(&k, &gx, &gz), "day 1: the lights sleep (awake %d)", M.awake);

    /* ---------- the first morning: they wake, a pillar rises, the arrow points ---------- */
    M.tod = LK_DAY_LEN - 3;
    idle(4);
    CHECK(M.day == 2 && M.awake, "morning of day 2: the lights are awake (day %u)", M.day);
    wonder_t nx;
    for (int i = 0; i < 120 && !wonders_next(&nx); i++) idle(1);   /* (the search for it takes a second or two of frames, not one) */
    CHECK(wonders_next(&nx) && !guide_on(&k, &gx, &gz), "a next light, and no arrow: the pillar is the guide (arrow kind %d)", k);
    CHECK(wonders_pillars(&pl) >= 1 && pl[0].kind == PIL_NEXT, "its pillar is in the list");
    CHECK(wonders_rise() > 0, "and rising");
    idle(50);
    CHECK(wonders_rise() == 0, "risen after a second and a half");

    /* ---------- the pillar in the sky: at its bearing, over the sky colour ---------- */
    M.tod = LK_DAY_LEN / 4;
    climate_hold(0, -1);                                   /* a clear sky: a cloud is not the pillar */
    stand(M.sx, (float)(colh_at(ffloor(M.sx), ffloor(M.sz))), M.sz);
    for (int i = 0; i < 30; i++) {                          /* up in the open air: nothing in front of the sky */
        P.y = 52; P.vy = 0; P.flying = true;
        idle(1);
    }
    aim_at((float)nx.x + 0.5f, P.y + 1.6f + 6.0f, (float)nx.z + 0.5f);
    P.pitch = 0.5f;
    toast_clear();
    idle(3);
    shot("01-pillar");
    int cxp = VX + LK_VIEW_W / 2, beam = 0, beside = 0;     /* rows under the toasts, over the crosshair */
    for (int y = VY + 50; y < VY + 110; y += 4) {           /* (a far pillar is one ray wide: a ray column beside the middle one counts) */
        bool on = false;
        for (int x = cxp - 2; x <= cxp + 3; x++) on |= lcd[y * SCREEN_W + x] != render_sky_at(y);
        beam += on;
    }
    for (int y = VY + 50; y < VY + 110; y += 4) beside += lcd[y * SCREEN_W + cxp + 60] != render_sky_at(y);
    CHECK(beam >= 14 && beside <= 2, "a pillar straight ahead in the sky (%d of 15 rows), not beside it (%d)", beam, beside);
    P.yaw += PI_F;
    idle(3);
    beam = 0;
    for (int y = VY + 50; y < VY + 110; y += 4) beam += lcd[y * SCREEN_W + cxp] != render_sky_at(y);
    CHECK(beam <= 1, "none behind (%d)", beam);
    climate_hold(-1, -1);
    P.flying = false;

    /* ---------- every kind: come upon it, light it ---------- */
    int lit0 = M.lit;
    guide_off();                                           /* no arrow asked for: the arrivals turn it on */
    {                                                       /* come upon one, 10 blocks off: its light glints, no arrow; stuck, the arrow */
        wonder_t *w = &found[WK_TOWER];
        toast_clear();
        stand((float)w->x + 0.5f, (float)colh_at(w->x, w->z + 10) + 1, (float)w->z + 10.5f);
        P.flying = true;
        idle(16);
        P.flying = false;
        CHECK(!guide_on(&k, &gx, &gz) && !toast_has("FIND THE"), "come upon a tower: no arrow, no words on its light");
        for (int t = 0; t < (int)ARRIVE_STUCK + 30; t += 30) {   /* looking about, kept safe (the night would end it) */
            P.hp = 20; P.food = 20; P.air = 300; P.flying = true;
            idle(30);
        }
        P.flying = false;
        CHECK(guide_on(&k, &gx, &gz) && k == SP_LIGHT && gx == w->x && gz == w->z, "3 minutes there unlit: the arrow to its light (kind %d at %d %d, light %d %d)", k, gx, gz, w->x, w->z);
        guide_off();
    }
    for (int kd = 0; kd < NWK; kd++) {
        wonder_t *w = &found[kd];
        char nm[48];
        toast_clear();                                     /* a look at it: from the side (inside a geode, in the sea at a ruin) */
        if (w->kind == WK_GEODE) { stand((float)w->ax + 0.5f, (float)w->lvl - 1, (float)w->az - 2.5f); P.flying = true; aim_at((float)w->ax + 0.5f, (float)w->ly, (float)w->az + 3.5f); }
        else if (w->kind == WK_RUIN) { stand((float)w->ax + 0.5f, (float)w->ly + 1, (float)w->az + 9.5f); P.flying = true; aim_at((float)w->ax + 0.5f, (float)w->ly, (float)w->az + 0.5f); }
        else {
            int top = w->kind == WK_TREE ? w->lvl + 6 : w->kind == WK_ISLAND ? w->lvl + 2 : w->kind == WK_TOWER ? w->lvl : w->base + 6;
            stand((float)w->ax + 0.5f, (float)top + 2, (float)w->az + 13.5f);
            P.flying = true;
            aim_at((float)w->ax + 0.5f, (float)(top - 6), (float)w->az + 0.5f);
        }
        idle(2);
        snprintf(nm, sizeof nm, "1%d-%s-view", kd, kind_file[kd]); shot(nm);
        P.flying = false;
        int b = get(w->x, w->y, w->z);
        CHECK(b == (w->gold ? GOLDLIGHT : LIGHT), "%s: its light is there (block %d)", kind_file[kd], b);
        CHECK(stand_by(w), "%s: room to stand by its light", kind_file[kd]);
        toast_clear();
        idle(20);
        CHECK(M.seen >> kd & 1, "%s: come upon (seen)", kind_file[kd]);
        aim_at((float)w->x + 0.5f, (float)w->y + 0.5f, (float)w->z + 0.5f);
        idle(1);
        snprintf(nm, sizeof nm, "1%d-%s-light", kd, kind_file[kd]); shot(nm);
        tap(BTN_L);
        CHECK(get(w->x, w->y, w->z) == LIT, "%s: lit (block %d)", kind_file[kd], get(w->x, w->y, w->z));
        CHECK(has_gift(kd), "%s: its gift", kind_file[kd]);
        CHECK(scr == SC_GIFT, "%s: the gift's screen (scr %d)", kind_file[kd], scr);
        snprintf(nm, sizeof nm, "1%d-%s-gift", kd, kind_file[kd]); shot(nm);
        tap(BTN_A);
        if (scr == SC_NAMES) tap(BTN_A);                    /* (the owl: a name) */
        close_all();
        CHECK(scr == SC_PLAY, "%s: back to play (scr %d)", kind_file[kd], scr);
        CHECK(!guide_on(&k, &gx, &gz), "%s: lit, the arrow the arrival turned on is gone (kind %d)", kind_file[kd], k);
        tap(BTN_L);                                         /* using it again: alone it says so; with another lit, travel's list */
        CHECK(kd == 0 ? scr == SC_PLAY : scr == SC_TRAVEL, "%s: a lit light used again (scr %d)", kind_file[kd], scr);
        close_all();
        if (!w->nochest) {                                  /* its chest: opened, it says what it gave */
            int gems = 0, hats = __builtin_popcount(S.hats);
            for (int i = 0; i < INV_N; i++) if (P.inv[i].n && P.inv[i].id == I_GEM) gems += P.inv[i].n;
            stand((float)(w->ax + w->kx) + 0.5f, (float)w->ky, (float)(w->az + w->kz) + 1.5f);
            if (get(w->ax + w->kx, w->ky, w->az + w->kz + 1) != AIR && get(w->ax + w->kx, w->ky, w->az + w->kz + 1) != WATER)
                stand((float)(w->ax + w->kx) + 1.5f, (float)w->ky, (float)(w->az + w->kz) + 0.5f);
            toast_clear();
            aim_at((float)(w->ax + w->kx) + 0.5f, (float)w->ky + 0.5f, (float)(w->az + w->kz) + 0.5f);
            idle(1);
            tap(BTN_L);
            int g2 = 0;
            for (int i = 0; i < INV_N; i++) if (P.inv[i].n && P.inv[i].id == I_GEM) g2 += P.inv[i].n;
            CHECK(get(w->ax + w->kx, w->ky, w->az + w->kz) == CHEST_OPEN && g2 > gems, "%s: its chest opened, gems in it (%d -> %d)", kind_file[kd], gems, g2);
            snprintf(nm, sizeof nm, "1%d-%s-chest", kd, kind_file[kd]); shot(nm);
            (void)hats;
            close_all();
        }
        CHECK(M.lit == (uint16_t)(lit0 + kd + 1), "%s: lit once (lit %u)", kind_file[kd], M.lit);
    }
    CHECK(M.gifts == (1 << NWK) - 1, "all seven gifts");
    int nlit = 0;
    for (int i = 0; i < wonders_pillars(&pl); i++) nlit += pl[i].kind == PIL_LIT || pl[i].kind == PIL_GOLD;
    CHECK(nlit >= NWK - 1, "the lit ones stand in the sky (%d)", nlit);

    /* ---------- the gifts at work ---------- */
    int owl = -1;
    for (int p = 0; p < MAX_PETS; p++) if (M.pets[p].type == MOB_OWL) owl = p;
    CHECK(owl >= 0, "the giant tree's owl is a pet");
    /* the wings: off a height, jump held: a slow fall, far, a soft landing */
    stand(M.sx, (float)colh_at(ffloor(M.sx), ffloor(M.sz)) + 24, M.sz);
    P.yaw = 0; P.pitch = 0;
    int hp0 = P.hp;
    float x0 = P.x, fastest = 0;
    for (int i = 0; i < 90; i++) { step_in(BTN_A, 0); if (-P.vy > fastest) fastest = -P.vy; }
    CHECK(fastest <= 0.061f, "gliding: falls at most 0.06 a frame (%.3f)", fastest);
    CHECK(P.x - x0 > 9.0f, "gliding: carried on the way you face (%.1f blocks)", P.x - x0);
    for (int i = 0; i < 300 && !P.on_ground; i++) step_in(BTN_A, 0);
    idle(5);
    CHECK(P.hp == hp0 && P.y < (float)colh_at(ffloor(M.sx), ffloor(M.sz)) + 10, "a soft landing, ground or water (hp %d -> %d, y %.1f)", hp0, P.hp, P.y);
    shot("22-landed");
    /* the owl came along, to your shoulder */
    idle(60);
    float od = 99;
    for (int i = 0; i < MAX_MOBS; i++)
        if (mobs[i].type == MOB_OWL && mobs[i].pet == owl + 1) od = sqrtf((mobs[i].x - P.x) * (mobs[i].x - P.x) + (mobs[i].z - P.z) * (mobs[i].z - P.z));
    CHECK(od < 3.0f, "the owl flew after you (%.1f blocks away)", od);
    P.yaw = PI_F / 2 + 0.6f; P.pitch = 0.1f; idle(2);
    shot("23-owl");
    /* the swift boots: faster on foot */
    stand(M.sx, M.sy, M.sz);
    idle(10);
    {
        int gx = ffloor(P.x), gz = ffloor(P.z), gy = ffloor(P.y);
        for (int dz = -2; dz <= 2; dz++)                  /* open flat ground ahead, whatever the land */
            for (int dx = -10; dx <= 1; dx++) {
                set_block(gx + dx, gy - 1, gz + dz, GRASS);
                for (int y = gy; y < gy + 4; y++) set_block(gx + dx, y, gz + dz, AIR);
            }
    }
    P.yaw = PI_F; x0 = P.x;
    float z0 = P.z;
    for (int i = 0; i < 40; i++) step_in(0, 127);
    float walked = sqrtf((P.x - x0) * (P.x - x0) + (P.z - z0) * (P.z - z0));
    CHECK(walked > 40 * 0.143f * 1.12f || P.vx * P.vx + P.vz * P.vz > 0.17f * 0.17f, "the swift boots: faster than walking (%.1f blocks in 40 frames)", walked);
    /* the bubble helmet: breath lasts */
    stand((float)found[WK_RUIN].x + 0.5f, (float)found[WK_RUIN].y + 1, (float)found[WK_RUIN].z + 2.5f);
    P.air = 300;
    for (int i = 0; i < 120; i++) { P.vy = 0; step(0); }
    CHECK(P.air >= 300 - 31, "the bubble helmet: 4 s under water cost a quarter (air %d)", P.air);
    /* the gem bell rings in the geode (its gems are near) */
    stand((float)found[WK_GEODE].x + 1.5f, (float)found[WK_GEODE].y, (float)found[WK_GEODE].z + 0.5f);
    bell_dist = -1;
    for (int i = 0; i < 60 && bell_dist < 0; i++) idle(1);
    CHECK(bell_dist >= 0, "the gem bell rang (%d)", bell_dist);
    /* a sun stone: a light (the shy hunters keep off a light: eco_bold, build/harm) */
    stand(M.sx, M.sy, M.sz);
    int fx0 = ffloor(P.x) + 2, fz0 = ffloor(P.z), fy0 = colh_at(fx0, fz0);
    set_block(fx0, fy0, fz0, SUNSTONE);
    idle(2);
    int sl = cell_light(vox[col_of(fx0, fz0) * WH + fy0 + 1]);
    CHECK(sl >= 6, "a sun stone shines (its light %d of 7 over it, not the sky's)", sl);

    /* ---------- the LIGHTS tab: A guides to the next; the star chart picks another ---------- */
    guide_off();
    tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);              /* RESUME, PLAN */
    CHECK(scr == SC_GOALS, "PLAN opens (scr %d)", scr);
    tap(BTN_L); tap(BTN_L);                                 /* PLAN, KEEPS, LIGHTS, NIGHTS: L wraps to NIGHTS, then LIGHTS */
    idle(1);
    shot("20-lights-tab");
    wonder_t before;
    CHECK(wonders_next(&before), "a next light");
    tap(BTN_DOWN); tap(BTN_A);                              /* the chart's first other one */
    wonder_t after;
    CHECK(wonders_next(&after) && (after.cx != before.cx || after.cz != before.cz) && M.tgt_on, "the chart made another the next");
    shot("21-chart-chose");
    tap(BTN_A);                                             /* (the cursor is back on NEXT) guide me */
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_LIGHT && gx == after.x && gz == after.z, "A on NEXT: the arrow (kind %d)", k);

    /* ---------- the arrow turned off stays off, wherever the next light goes ---------- */
    guide_off();
    stand((float)after.x + 300.5f, 60, (float)after.z + 0.5f);
    for (int i = 0; i < 130; i++) { P.flying = true; P.vy = 0; idle(1); }
    CHECK(!guide_on(&k, &gx, &gz), "turned off, the arrow stays off (kind %d)", k);
    stand(M.sx, M.sy, M.sz);                                /* on the ground for the rest */
    idle(10);

    /* ---------- the pets: no ideas, no finds while away (KEEPER: requests and away gifts are cut) ---------- */
    stand(M.sx, M.sy, M.sz);
    P.yaw = 0; P.pitch = 0;
    idle(60);                                               /* the owl comes to the shoulder */
    tap(BTN_START); for (int i = 0; i < 3; i++) tap(BTN_DOWN); tap(BTN_A);   /* RESUME, PLAN, PLACES, CAMERA: the free view, the player in it */
    CHECK(scr == SC_CAMERA, "the camera (scr %d)", scr);
    idle(3);
    shot("35-owl-in-photo");
    tap(BTN_R); idle(3);
    for (int w = 0; photo_rec_busy() && w < 3000; w++) idle(1);   /* (the camera stays up till the photo's shell is stored) */
    close_all();
    tap(BTN_START); tap(BTN_DOWN); tap(BTN_A); tap(BTN_R); tap(BTN_R);   /* PLAN (it remembers LIGHTS): R to NIGHTS, R back to the plan */
    CHECK(scr == SC_GOALS, "four tabs: R from the lights, R again, back to the plan");
    close_all();
    {
        int held0 = 0, after0 = 0;
        for (int i = 0; i < INV_N; i++) if (P.inv[i].n) held0 += P.inv[i].n;
        CHECK(save_world(1), "saved");
        svc_day = 9002;
        start_world(1, -1);
        for (int f = 0; f < 10 * TARGET_FPS; f++) idle(1);
        for (int i = 0; i < INV_N; i++) if (P.inv[i].n) after0 += P.inv[i].n;
        CHECK(after0 == held0, "two days away: nothing handed over (%d -> %d)", held0, after0);
    }
    svc_day = 9000;
    idle(2);

    /* ---------- a lit light wakes its land: blooms day by day, fertile ground, creatures come ---------- */
    {
        int best = 0, bestg = -1, bad, g;
        for (int kd = 0; kd < NWK; kd++) {                  /* the land with the most open grass */
            stand((float)found[kd].x + 0.5f, (float)found[kd].y + 1, (float)found[kd].z + 0.5f);
            blooms_in(&found[kd], &bad, &g);
            if (g > bestg) { bestg = g; best = kd; }
        }
        const wonder_t *w = &found[best];
        float sx = (float)w->x + 0.5f, sz = (float)w->z + 0.5f;
        stand(sx, (float)w->y + 1, sz);                    /* (its columns loaded first: colh_at reads the window) */
        stand(sx, (float)colh_at(w->x, w->z), sz);
        idle(TARGET_FPS + 2);
        int n0 = blooms_in(w, &bad, &g);
        CHECK(land_stage(w->x, w->z) == 0 && n0 == 0, "%s's land: no bloom on the day of lighting (%d, stage %d)", kind_file[best], n0, land_stage(w->x, w->z));
        svc_day = 9001; idle(TARGET_FPS + 2);
        int n1 = blooms_in(w, &bad, &g);
        int nA = 0;
        blooms_in(w, &bad, &g);
        CHECK(n1 > 0 && !bad, "the next day: the first blooms (%d of %d grass, %d astray)", n1, g, bad);
        int gk;
        { int ng = lands_growing(&gk); CHECK(SES.land && ng >= 1 && gk == best, "walking in it: GROW taken up; it grows, the nearest is this one: the card can say so (%d growing)", ng); }
        M.tod = LK_DAY_LEN / 4;
        int fx = 0, fy = 0, fz = 0, fnd = 0;               /* a first-day bloom, and a camera 3.5 blocks off looking at it (its cell is read by the picture) */
        for (int z = w->z - 16; z <= w->z + 16 && !fnd; z++)
            for (int x = w->x - 16; x <= w->x + 16 && !fnd; x++) {
                if (!in_window(x, z)) continue;
                int y = colh_at(x, z);
                if (get(x, y, z) == BLOOM && in_window(x, z - 4) && get(x, colh_at(x, z - 4), z - 4) == AIR) { fx = x; fy = y; fz = z; fnd = 1; }
            }
        CHECK(fnd, "a first-day bloom with room to stand before it");
        float cx_ = (float)fx + 0.5f, cz_ = (float)fz - 3.5f;
        stand(cx_, (float)colh_at(fx, fz - 4), cz_);
        aim_at((float)fx + 0.5f, (float)fy + 0.5f, (float)fz + 0.5f);
        M.tod = LK_DAY_LEN / 4; freeze_tod = (int)M.tod; idle(2);
        nA = blooms_near(fx, fz, 8);
        tap(BTN_UP);                                         /* D-pad up in play: the camera */
        CHECK(scr == SC_CAMERA, "the camera before the first blooms (scr %d)", scr);
        idle(3);
        camera_pic(pic_click);                              /* the live picture at the click: the first day's blooms in it */
        tap(BTN_R); for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0); close_all();   /* a photo on the first day of blooms */
        freeze_tod = -1;
        stand(sx, (float)colh_at(w->x, w->z), sz);          /* (and back in the middle of its land) */
        CHECK(save_world(1), "saved");
        svc_day = 9003;
        start_world(1, -1);
        idle(TARGET_FPS + 2);
        char wl[40];
        ui_fmt(wl, sizeof wl, "NEW FLOWERS AT THE %s!", wonder_name[best]);
        CHECK(toast_has(wl), "back two days later, the welcome says: %s", wl);
        int n3 = blooms_in(w, &bad, &g);
        svc_day = 9007; idle(TARGET_FPS + 2);
        int n7 = blooms_in(w, &bad, &g);
        CHECK(!lands_growing(&gk), "full: no more to promise");
        CHECK(n1 < n3 && n3 < n7, "more each day (%d, %d, %d)", n1, n3, n7);
        CHECK(!bad && n7 * 64 >= g * 10 * 6 / 10 && n7 * 64 <= g * 10 * 14 / 10, "full by day 7, about 10 in 64 of its grass, only there (%d of %d, %d astray)", n7, g, bad);
        CHECK(lands_look(w->x, w->z) == (best == WK_ISLAND || best == WK_TOWER ? 0 : best <= WK_RUIN ? 1 : best == WK_SPIRE ? 3 : 2),
              "the bloom's look is its land's (%d)", lands_look(w->x, w->z));
        int ag = 0, nb = -1;
        for (int k = 0; k <= 2; k++) ag += album_has(k + nalbum - NWK) && album[k + nalbum - NWK].id == PL_LAND0 + best;
        for (int k = 0; k < nalbum; k++) if (album[k].kind == AL_PLACE && album[k].id == PL_LAND0 + best) nb = k;
        CHECK(nb >= 0 && album_has(nb), "the collection: %s", land_name[best]);
        (void)ag;
        svc_day = 9030; idle(TARGET_FPS + 2);
        CHECK(blooms_in(w, &bad, &g) == n7 && land_stage(w->x, w->z) == 7, "and stays full");
        int bx = 0, by = 0, bz = 0, cx = 0, cy = 0, cz = 0, nf = 0;   /* one picked, one with its grass dug */
        for (int z = w->z - 20; z <= w->z + 20 && nf < 2; z++)
            for (int x = w->x - 20; x <= w->x + 20 && nf < 2; x++) {
                int y = colh_at(x, z);
                if (get(x, y, z) != BLOOM) continue;
                if (!nf) { bx = x; by = y; bz = z; } else { cx = x; cy = y; cz = z; }
                nf++;
            }
        stand((float)bx + 0.5f, (float)by, (float)bz - 3.5f);   /* on the ground, looking across it */
        P.yaw = 1.5708f; P.pitch = -0.25f; M.tod = LK_DAY_LEN / 4; toast_clear(); idle(2);
        shot("46-land-in-bloom");
        stand(sx, (float)colh_at(w->x, w->z), sz);
        set_block(bx, by, bz, AIR);
        set_block(cx, cy - 1, cz, DIRT);
        CHECK(save_world(1), "saved");
        start_world(1, -1);
        idle(TARGET_FPS + 2);
        int nr = blooms_in(w, &bad, &g);
        CHECK(nf == 2 && get(bx, by, bz) != BLOOM && get(cx, cy, cz) != BLOOM && nr == n7 - 2, "after a reload: a picked one stays picked, none on a dug column (%d of %d)", nr, n7);
        int nT = blooms_near(fx, fz, 8);                    /* today's, round the same spot */
        stand(cx_, (float)colh_at(fx, fz - 4), cz_); aim_at((float)fx + 0.5f, (float)fy + 0.5f, (float)fz + 0.5f);
        M.tod = LK_DAY_LEN / 4; freeze_tod = (int)M.tod;
        tap(BTN_UP);
        idle(3); camera_pic(pic_today); freeze_tod = -1;                     /* today's picture from the same place: the full crop */
        close_all();
        stand(sx, (float)colh_at(w->x, w->z), sz);
        photos_open_newest();
        photos_settle();
        idle(2);
        int np = blooms_near(fx, fz, 8);                    /* (what the opened photo's window holds: only the shell) */
        game_render_full(pic_buf); memcpy(pic_open, pic_buf, (size_t)VIEW_PX0 * 2);
        int d_click = pic_diff(pic_open, pic_click), d_today = pic_diff(pic_open, pic_today);
        CHECK(scr == SC_PHOTOS && nA > 0 && np > 0 && np <= nA && np < nT, "the photo of the first day holds that day's blooms in view, never today's crop (%d in the photo, %d that day round it, %d today)", np, nA, nT);
        CHECK(d_click <= VIEW_PX0 / 100, "and shows the picture of the click, blooms and all (%d pixels off)", d_click);
        CHECK(d_today > VIEW_PX0 / 100 && d_today > 4 * d_click, "not today's picture from the same place (%d pixels off today's, %d off the click's)", d_today, d_click);
        printf("wonders: photo blooms %d (that day %d, today %d), pixels off the click %d, off today %d\n", np, nA, nT, d_click, d_today);
        close_all();
        CHECK(blooms_in(w, &bad, &g) == nr, "back from the photos: today's again");
        CHECK(save_world(1), "saved");
        svc_len[1] -= lands_size() + sky_size() + keeps_size() + siege_size() + marches_size() + dark_size() + guards_size(); /* a save from before the lands */
        svc_day = 9001;
        start_world(1, -1);
        idle(TARGET_FPS + 2);
        CHECK(blooms_in(w, &bad, &g) == nr, "an older save: its lands are full (%d)", blooms_in(w, &bad, &g));
        svc_day = 9000;

        /* fertile and lively: the same cells and the same spot, lit and not */
        int cells[128][3], nc = 0;
        for (int z = w->z - 16; z <= w->z + 16 && nc < 128; z += 2)
            for (int x = w->x - 16; x <= w->x + 16 && nc < 128; x += 1) {
                int y = colh_at(x, z);
                if (y < WH - 1 && (get(x, y, z) == AIR || get(x, y, z) == BLOOM) && get(x, y + 1, z) == AIR && (get(x, y - 1, z) == GRASS || get(x, y - 1, z) == DIRT) && !water_near(x, y, z)) {   /* (on the ground, not a crown; dry land: a drought's own) */
                    cells[nc][0] = x; cells[nc][1] = y; cells[nc][2] = z; nc++;
                }
            }
        int lb = get(w->x, w->y, w->z);
        soil_hold = 0; climate_hold(0, -1);                 /* (the soil and the weather as usual: this is the land's own) */
        wave_hold = 128;                                    /* (the grazers the land's usual: the land's lift alone, not the living land's count) */
        double tin = ripen((const int (*)[3])cells, nc, 9000, 8), pin = passives(6000);
        set_block(w->x, w->y, w->z, w->gold ? GOLDLIGHT : LIGHT);   /* not lit, for a moment */
        CHECK(land_stage(w->x, w->z) < 0, "unlit: not a land");
        double tout = ripen((const int (*)[3])cells, nc, 9000, 8), pout = passives(6000);
        set_block(w->x, w->y, w->z, lb);
        wave_hold = -1;
        CHECK(nc >= 48 && tin >= 0.45 * tout && tin <= 0.55 * tout, "crops in a land ripen in 45-55%% of the time (%.0f vs %.0f frames, %d crops)", tin, tout, nc);
        /* a crop's water: a drought slows it and wilts it back, water within 4 blocks saves it, soaked ground slows it and rots the ripe */
        double tw[4];
        static uint8_t was[128];
        const int sv[4] = {0, -SOIL_MAX, -SOIL_MAX, SOIL_MAX};
        int day0 = M.day, tod0 = M.tod;
        for (int v = 0; v < 4; v++) {
            soil_hold = sv[v]; M.day = day0; M.tod = tod0;  /* (the same season and hour for each) */
            if (v == 2) for (int i = 0; i < nc; i++) { was[i] = get(cells[i][0], cells[i][1] - 1, cells[i][2] + 1); set_block(cells[i][0], cells[i][1] - 1, cells[i][2] + 1, WATER); }   /* (irrigated: water beside each, between the rows) */
            tw[v] = ripen((const int (*)[3])cells, nc, 24000, 1);
            if (v == 2) for (int i = 0; i < nc; i++) set_block(cells[i][0], cells[i][1] - 1, cells[i][2] + 1, was[i]);
        }
        int rot[2] = {0, 0};
        for (int v = 0; v < 2; v++) {
            soil_hold = v ? SOIL_MAX : 0; M.day = day0; M.tod = tod0;
            for (int i = 0; i < nc; i++) set_block(cells[i][0], cells[i][1], cells[i][2], CROP2);
            for (int f = 0; f < TARGET_FPS * 60; f++) sim();
            for (int i = 0; i < nc; i++) { rot[v] += get(cells[i][0], cells[i][1], cells[i][2]) != CROP2; set_block(cells[i][0], cells[i][1], cells[i][2], AIR); }
        }
        soil_hold = SOIL_FREE; climate_hold(-1, -1);
        printf("crops' water: ripe in %.0f frames as usual, %.0f in a deep drought, %.0f irrigated in it, %.0f soaked; ripe ones rotted in a minute: %d of %d soaked, %d as usual\n",
               tw[0], tw[1], tw[2], tw[3], rot[1], nc, rot[0]);
        CHECK(tw[1] >= 2.2 * tw[0], "a deep drought: half pace and wilting, over twice as long to ripen (%.2f)", tw[1] / tw[0]);
        CHECK(tw[2] >= 0.85 * tw[0] && tw[2] <= 1.15 * tw[0], "water within 4 blocks: a drought does not touch it (%.2f)", tw[2] / tw[0]);
        CHECK(tw[3] >= 2.5 * tw[0] && tw[3] <= 4.0 * tw[0], "soaked ground: half pace and the ripe rotting back, 2.5-4x as long (%.2f)", tw[3] / tw[0]);
        CHECK(rot[0] == 0 && rot[1] * 100 >= nc * 5 && rot[1] * 100 <= nc * 30, "a ripe crop rots in soaked ground (5-30%% a minute; measured 9%%), never in the usual");
        printf("lands: %s, %d grass; blooms by day 1/3/7: %d/%d/%d; crops ripe in %.0f%% of the time; bunnies and boars %.2f vs %.2f\n",
               kind_file[best], g, n1, n3, n7, 100 * tin / tout, pin, pout);
        CHECK(pin >= 1.5 * pout && pout > 0, "bunnies and boars: at least 1.5x as many in a land (%.2f vs %.2f)", pin, pout);
    }

    /* ---------- game feel: a broken block's bits fly and fall, then are gone ---------- */
    stand(M.sx, M.sy, M.sz);
    idle(5);
    {
        int bx = ffloor(P.x) + 2, bz = ffloor(P.z), by = colh_at(bx, bz);
        set_block(bx, by, bz, STONE);
        P.inv[P.sel] = (slot_t){I_PICK3, 1, 250};
        aim_at((float)bx + 0.5f, (float)by + 0.5f, (float)bz + 0.5f);
        int f = 0;
        while (get(bx, by, bz) == STONE && f++ < 60) step(BTN_R);
        step(0);
        CHECK(get(bx, by, bz) != STONE && fx_sig() != 0, "broken: its bits in the air");
        shot("45-bits");
        idle(25);
        CHECK(fx_sig() == 0, "and soon gone");
    }

    /* ---------- the night's danger is the world's: with no hungry hunter on you, no tension and no number ---------- */
    idle(30);
    CHECK(director_tension() == 0 && director_danger(&(int){0}) == 0, "no hunter on you: tension %d, the HUD's number %d", director_tension(), director_danger(&(int){0}));

    /* ---------- the year: the world's own, begun in the real date's season, on game days ---------- */
    CHECK(season_of_date() == SUMMER, "day 9000 (August 2024): summer in the north");
    M.start = 1 + SUMMER; M.day = 1; idle(2);
    CHECK(season_now() == SUMMER, "a world begun in August: its year starts in summer");
    uint16_t leaf_summer = TEXC(LEAVES, 0, 3, 3), grass_summer = TEXC(GRASS, 1, 2, 2);
    int night_summer = night_start();
    M.day = 1 + SEASON_D + 2;                               /* a season of game days on */
    idle(16);
    CHECK(season_now() == AUTUMN && night_start() < night_summer, "eight game days on: autumn, the sun sets earlier");
    CHECK(TEXC(LEAVES, 0, 3, 3) != leaf_summer || TEXC(LEAVES, 0, 4, 4) != leaf_summer, "autumn leaves look different");
    int k_aut = 0;
    while (k_aut < nalbum && !(album[k_aut].kind == AL_PLACE && album[k_aut].id == PL_AUTUMN)) k_aut++;
    CHECK(k_aut < nalbum && album_has(k_aut), "the collection: AUTUMN LEAVES");
    P.yaw = 0.3f; P.pitch = -0.2f; idle(2);
    shot("40-autumn");
    tap(BTN_UP);                                            /* the camera: D-pad up in play */
    CHECK(scr == SC_CAMERA, "the camera (scr %d)", scr);
    int nph = photos_count(), ph_season = season_shown();   /* (the land's own: here still summer on the calendar's autumn, its warmest day 13) */
    uint16_t leaf_ph[2] = {TEXC(LEAVES, 0, 3, 3), TEXC(LEAVES, 0, 4, 4)};
    tap(BTN_R); for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0);
    close_all();
    CHECK(photos_count() == nph + 1, "a photo on the calendar's autumn");
    S.seasons = SEASONS_SOUTH; svc_day = 9054;             /* 2024-10-15 */
    CHECK(season_of_date() == SPRING, "the south: a world begun in October starts in spring");
    S.seasons = SEASONS_NORTH; svc_day = 9000;
    M.day = 1 + 2 * SEASON_D + 2;                           /* winter */
    idle(2);
    shot("41-winter");
    CHECK(TEXC(GRASS, 1, 2, 2) != grass_summer || TEXC(GRASS, 1, 3, 3) != grass_summer, "winter: snow on the grass");
    int land_season = season_shown();                       /* (the shell open pins the photo's day while it is open, so the land's is read before) */
    photos_open_newest();
    photos_settle();
    idle(2);
    CHECK(scr == SC_PHOTOS && photo_season() == ph_season && ph_season != land_season, "the photo keeps the season the land showed (%d, %d, now %d)", photo_season(), ph_season, land_season);
    CHECK(TEXC(LEAVES, 0, 3, 3) == leaf_ph[0] && TEXC(LEAVES, 0, 4, 4) == leaf_ph[1], "and shows its leaves");
    shot("42-autumn-photo-in-winter");
    close_all();
    CHECK(save_world(1), "saved");
    svc_day = 9236;                                         /* 2025-04-15: spring outside, the next visit */
    start_world(1, -1);
    idle(2);
    CHECK(season_now() == WINTER && M.season == WINTER + 1, "back in April: the world is where it was left, still winter (season %d)", season_now());
    svc_day = 9000;
    idle(2);

    /* ---------- the goodbye card says it ---------- */
    tap(BTN_START);
    tap(BTN_UP); tap(BTN_A);                                /* up from RESUME: the last row, SAVE AND QUIT */
    CHECK(scr == SC_BYE, "the goodbye card (scr %d)", scr);
    shot("30-bye");
    tap(BTN_A);

    /* ---------- today's race: splits against today's best run ---------- */
    start_world(-1, MODE_DAILY);
    idle(60);
    goal(G_LOG);
    unsigned first = SES.split[G_LOG];
    CHECK(first >= 2, "the race: a split at GET WOOD (%u)", first);
    goal(G_PICK3);                                          /* (the finish) */
    CHECK(scr == SC_DAILY && S.split[G_LOG] == first, "the best run's splits kept");
    tap(BTN_A);
    start_world(-1, MODE_DAILY);
    idle(10);
    goal(G_LOG);
    CHECK(SES.split[G_LOG] < S.split[G_LOG], "a faster run: ahead of the best at GET WOOD (%u vs %u)", SES.split[G_LOG], S.split[G_LOG]);
    idle(2);
    shot("50-race-split");

    printf("wonders: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
