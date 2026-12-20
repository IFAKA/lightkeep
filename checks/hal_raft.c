/*
 * hal_raft.c - the raft (raft.c, PLAN 13c): five planks laid on deep water, a boat you sit in. In a flat field with a
 * lake of 33 x 33 blocks, 3 deep (the player's own input path: the use key, the stick).
 *
 *   recipe   five planks at the table make one raft (the recipe row); the item is in the bag, laying it on the water takes it
 *   speed    riding is 2.5 .. 3.5 times the walk (blocks a second, measured over 1 s on flat grass against 1 s on the lake)
 *   water    60 s of riding with turns: the raft is on water two deep with a block of water round it every frame, never over
 *            land; driven into the shore it stops more than a block off it
 *   in/out   the use key gets out (the raft floats on and stays), the use key at it gets in again, the break key takes it up
 *   trail    a trip's blocks are one TK_TRAVEL event at getting out
 *   save     a raft afloat and one ridden both come back from the slot as they were; a save that ends before its record has none
 *   hunter   the night's pack (as hal_harm) bites a player on the shore, and none on the raft (hunters swim: they reach the raft, the bite is
 *            refused in player_hurt; mobs.c is not the raft's to change); how close and how long in the water is printed
 *   screen   the dirty-rect screen equals a full render every frame of laying, riding and getting out
 *
 * usage: build/raft   (exit status 1 on a failure)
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
static int diffs;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define FPS TARGET_FPS
#define LAKE 16                            /* the lake: x, z -16 .. 16 round (sx, sz): 33 x 33, in the 48 wide window the world holds at the start */
#define FIELD 22

static int sx, sz, gy;
static uint32_t tod;

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

static void step(input_t in, bool compare)   /* a frame; the dirty-rect screen against a full render */
{
    M.tod = tod; P.food = 20;
    runner_step(in);
    if (compare) {
        game_render_full(ref);
        if (memcmp(ref, lcd, sizeof ref)) diffs++;
    }
}
static input_t none(void) { input_t in = {0}; return in; }
static void quiet(int n) { for (int i = 0; i < n; i++) step(none(), true); }
static void look_at(float x, float y, float z)
{
    float ex = x - P.x, ey = y - (P.y + 1.6f), ez = z - P.z;
    P.yaw = atan2f(ez, ex); P.pitch = atan2f(ey, sqrtf(ex * ex + ez * ez));
}
static void press(uint16_t b) { input_t in = {0}; in.held = in.pressed = b; step(in, true); step(none(), true); }

static void dig(void)
{
    for (int dz = -FIELD; dz <= FIELD; dz++) for (int dx = -FIELD; dx <= FIELD; dx++) {
        int x = sx + dx, z = sz + dz;
        for (int y = gy - 9; y < gy - 1; y++) set_block(x, y, z, DIRT);
        set_block(x, gy - 1, z, GRASS);
        for (int y = gy; y < gy + 6 && y < WH; y++) set_block(x, y, z, AIR);
        if (dx >= -LAKE && dx <= LAKE && dz >= -LAKE && dz <= LAKE)
            for (int k = 1; k <= 3; k++) set_block(x, gy - k, z, WATER);
    }
}

static bool on_water(void)                 /* the raft over water two deep with the cells round it, at its row */
{
    int wy = gy - 1;
    return raft_fits(raft.x, raft.z, wy) && raft.y > (float)wy && raft.y < (float)wy + 1.001f;
}

static float walk_bps(float x0, float z0, float yaw)   /* blocks a second over 1 s of full stick on the flat, after the first 12 frames */
{
    P.x = x0; P.z = z0; P.y = (float)gy; P.vx = P.vz = P.vy = 0; P.yaw = yaw; P.pitch = 0;
    input_t in = {0};
    in.ly = 127;
    for (int i = 0; i < 12; i++) step(in, false);
    float ax = P.x, az = P.z;
    for (int i = 0; i < FPS; i++) step(in, false);
    return sqrtf((P.x - ax) * (P.x - ax) + (P.z - az) * (P.z - az));
}

typedef struct { int bites, hours, near; float closest; } hres_t;
static int gene_of_kg(float kg) { int best = 0; for (int g = 0; g < 256; g++) if (fabsf(kind_kg(g) - kg) < fabsf(kind_kg(best) - kg)) best = g; return best; }

/* The hours of one dark night: each hour a fresh pack-hunter 8 blocks off the player's east; on the shore (rider false) or on the raft. */
static hres_t night(bool rider, int gene, int row)
{
    hres_t r = {0, 0, 0, 1e9f};
    int L = LK_DAY_LEN, ns = night_start(), hmax = (L - ns) * 24 / L - 1;
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) eco_poke_life(sx + 32 * i, sz + 32 * j, 128, gene, 128, 220);
    float rx = (float)(sx + LAKE - 1) + 0.5f, rz = (float)sz + 0.5f;     /* the raft (or the walker's feet) at the east shore */
    for (int h = 0; h < hmax; h++) {
        mobs_clear();
        raft_clear();
        P.hp = 20; P.vx = P.vz = P.vy = 0; P.y = (float)gy; P.yaw = 0; P.pitch = 0;
        if (rider) {
            P.x = rx; P.z = rz; P.y = (float)gy;
            raft.on = RAFT_RIDING; raft.x = rx; raft.z = rz; raft.y = (float)gy - 1 + 0.9f; raft.yaw = 0;
        } else { P.x = (float)(sx + LAKE) + 1.5f; P.z = rz; }
        mob_t *m = &mobs[0];
        memset(m, 0, sizeof *m);
        m->type = MOB_FOX; m->hp = 10; m->gene = (uint8_t)gene;
        m->x = (float)(sx + LAKE) + 4.5f; m->y = (float)gy; m->z = rz + (float)((row * 5 + h * 3) % 9 - 4);
        uint32_t base = (uint32_t)(ns + h * (L / 24));
        for (int f = 0; f < 600; f++) {
            tod = base + (uint32_t)f;
            if (!rider) { P.x = (float)(sx + LAKE) + 1.5f; P.z = rz; P.vx = P.vz = 0; }
            step(none(), false);
            for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX) {
                float d = sqrtf((mobs[i].x - P.x) * (mobs[i].x - P.x) + (mobs[i].z - P.z) * (mobs[i].z - P.z));
                if (d < r.closest) r.closest = d;
                if (get(ffloor(mobs[i].x), ffloor(mobs[i].y), ffloor(mobs[i].z)) == WATER) r.near++;
            }
            if (P.hp < 20) { r.bites++; break; }
        }
        r.hours++;
    }
    return r;
}

int main(void)
{
    runner_init();
    spawn_plain_only = true;
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    if (gy > WH - 16) gy = WH - 16;
    if (gy < 12) gy = 12;
    dig();
    wave_hold = 0; wild_rest = false; climate_hold(0, 0); night_hunt = false;
    mobs_clear();
    trail_begin(1, MODE_SURVIVAL);
    tod = LK_DAY_LEN / 3;
    P.hp = 20; P.food = 20; P.x = (float)(sx - LAKE) - 3.5f; P.z = (float)(sz - FIELD) + 1.5f; P.y = (float)gy; P.yaw = 0; P.pitch = 0;
    quiet(5);

    /* ---------- the recipe ---------- */
    int ri = -1;
    for (int i = 0; i < nrecipes; i++) if (recipes[i].out == I_RAFT) ri = i;
    CHECK(ri >= 0 && recipes[ri].n == 1 && recipes[ri].station == ST_TABLE && recipes[ri].in[0][0] == PLANKS && recipes[ri].in[0][1] == 5 && recipes[ri].in[1][1] == 0,
          "the raft's recipe is not five planks at the table (%d)", ri);

    /* ---------- the walk ---------- */
    float walk = walk_bps((float)(sx - LAKE) - 3.5f, (float)(sz - FIELD) + 1.5f, 1.5708f);        /* the 4.3 blocks/s of a walk, over 1 s: blocks */
    printf("walk: %.2f blocks a second (%d frames a second)\n", walk, FPS);

    /* ---------- lay it on the water ---------- */
    P.x = (float)(sx - LAKE) - 0.5f; P.z = (float)sz + 0.5f; P.y = (float)gy; P.vx = P.vz = 0;
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    P.inv[0] = (slot_t){I_RAFT, 1, 0}; P.sel = 0;
    P.yaw = 0; P.pitch = -atanf(1.55f / 4.0f);                 /* the water four blocks in */
    quiet(2);
    press(BTN_L);
    CHECK(raft.on == RAFT_AFLOAT, "the raft was not laid on the water (on %d)", raft.on);
    CHECK(inv_count(I_RAFT) == 0, "laying it took %d rafts from the bag, left %d", 1, inv_count(I_RAFT));
    CHECK(on_water(), "the laid raft is not on deep water");
    CHECK(raft.x > (float)(sx - LAKE) + 1.4f, "laid %.2f blocks into the lake: too close to the shore", raft.x - (float)(sx - LAKE));
    /* on dry land or in shallow water it is not laid */
    P.pitch = 0.4f; quiet(1);
    P.inv[0] = (slot_t){I_RAFT, 1, 0};
    raft_t keep = raft;
    raft_clear();
    press(BTN_L);
    CHECK(raft.on == RAFT_NONE && inv_count(I_RAFT) == 1, "a raft was laid on the ground (on %d)", raft.on);
    raft = keep; P.inv[0] = (slot_t){0, 0, 0};

    /* ---------- get in ---------- */
    look_at(raft.x, raft.y + 0.15f, raft.z);
    quiet(1);
    press(BTN_L);
    CHECK(raft.on == RAFT_RIDING, "aimed at it, the use key did not get in (on %d)", raft.on);
    CHECK(fabsf(P.x - raft.x) < 0.01f && fabsf(P.z - raft.z) < 0.01f && fabsf(P.y - raft.y) < 0.2f, "the rider is not on the raft");

    /* ---------- the speed ---------- */
    float rbps;
    {
        P.yaw = 0; P.pitch = 0;
        input_t in = {0};
        in.ly = 127;
        for (int i = 0; i < FPS / 2; i++) step(in, true);                     /* up to speed */
        float ax = P.x, az = P.z;
        for (int i = 0; i < FPS; i++) step(in, true);
        rbps = sqrtf((P.x - ax) * (P.x - ax) + (P.z - az) * (P.z - az));
    }
    printf("raft: %.2f blocks a second, %.2f times the walk\n", rbps, rbps / walk);
    CHECK(rbps / walk > 2.5f && rbps / walk < 3.5f, "the raft is %.2f times the walk (2.5 .. 3.5 asked)", rbps / walk);

    /* ---------- 60 s on the water, with turns; never on land ---------- */
    uint32_t t0 = trail_at();
    float cx = (float)sx + 0.5f, cz = (float)sz + 0.5f, dist = 0, lx = P.x, lz = P.z;
    int offwater = 0, sunk = 0;
    for (int f = 0; f < 60 * FPS; f++) {
        float dx = cx - P.x, dz = cz - P.z;
        if (dx * dx + dz * dz > 10.0f * 10.0f) P.yaw = atan2f(dz, dx) + 0.5f;   /* the stick turns it back to the lake's middle */
        else if (f % 90 == 0) P.yaw += 0.9f;                                      /* turns of its own */
        input_t in = {0};
        in.ly = 127;
        step(in, f < 300);
        dist += sqrtf((P.x - lx) * (P.x - lx) + (P.z - lz) * (P.z - lz)); lx = P.x; lz = P.z;
        if (!on_water() || raft.on != RAFT_RIDING) offwater++;
        if (fabsf(P.y - raft.y) > 0.05f) sunk++;
    }
    printf("ride: 60 s, %.0f blocks, off the water %d frames\n", dist, offwater);
    CHECK(offwater == 0, "the raft left the water or the rider the raft in %d frames", offwater);
    CHECK(sunk == 0, "the rider was off the raft's face in %d frames", sunk);
    CHECK(dist > 60.0f * 4.0f * 2.5f / 2, "60 s covered only %.0f blocks", dist);

    /* ---------- drive into the shore ---------- */
    {
        P.x = raft.x = cx; P.z = raft.z = cz; P.yaw = 0;
        input_t in = {0};
        in.ly = 127;
        for (int f = 0; f < 6 * FPS; f++) { P.yaw = 0; step(in, false); }
        float off = (float)(sx + LAKE) + 1.0f - raft.x;                       /* to the shore's first land cell's face */
        printf("shore: stopped %.2f blocks from the land\n", off);
        CHECK(off >= 1.25f && on_water(), "driven at the shore the raft came to %.2f blocks from the land (on water %d)", off, on_water());
    }

    /* ---------- out and in and up ---------- */
    P.x = raft.x = cx; P.z = raft.z = cz; P.vx = P.vz = 0;
    uint32_t t1 = trail_at();
    float ox = raft.x, oz = raft.z;
    quiet(2);
    press(BTN_L);
    CHECK(raft.on == RAFT_AFLOAT, "the use key did not get out (on %d)", raft.on);
    CHECK(fabsf(raft.x - ox) < 0.01f && fabsf(raft.z - oz) < 0.01f, "the raft moved on getting out");
    int trips = 0, last = -1;
    for (uint32_t i = t0; i < trail_at(); i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) == TK_TRAVEL) { trips++; last = e.arg; } }
    CHECK(trips >= 1 && last > 0, "the trail shows %d trips, the last of %d blocks", trips, last);
    (void)t1;
    for (int i = 0; i < 20; i++) step(none(), true);
    CHECK(raft.on == RAFT_AFLOAT && fabsf(raft.x - ox) < 0.01f, "the raft drifted while empty");
    P.inv[0] = (slot_t){0, 0, 0};
    P.x = ox - 2.0f; P.y = (float)gy - 1.0f; P.z = oz;                         /* in the water, beside it */
    quiet(3);
    look_at(raft.x, raft.y + 0.15f, raft.z);
    quiet(1);
    press(BTN_L);
    CHECK(raft.on == RAFT_RIDING, "getting in again did not work (on %d)", raft.on);

    /* ---------- the save ---------- */
    CHECK(save_world(1), "save failed with the raft ridden");
    float sxr = raft.x, szr = raft.z, syr = raft.y, yawr = raft.yaw;
    raft_clear();
    CHECK(load_world(1), "load failed");
    CHECK(raft.on == RAFT_RIDING && raft.x == sxr && raft.z == szr && raft.y == syr && raft.yaw == yawr, "the ridden raft came back as %d at %.2f %.2f", raft.on, raft.x, raft.z);
    CHECK(fabsf(P.x - raft.x) < 0.01f && fabsf(P.z - raft.z) < 0.01f, "the rider is not on the raft after a load");
    raft_leave();
    CHECK(save_world(1) && (raft_clear(), load_world(1)) && raft.on == RAFT_AFLOAT && raft.x == sxr && raft.z == szr, "the raft afloat did not come back (on %d)", raft.on);
    raft_load(false);
    CHECK(raft.on == RAFT_NONE, "a save that ends before the record has a raft");
    /* take it up: the break key at it */
    raft.on = RAFT_AFLOAT; raft.x = sxr; raft.z = szr; raft.y = syr;
    P.x = sxr - 2.0f; P.y = (float)gy - 1.0f; P.z = szr; P.vx = P.vz = 0;
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0, 0, 0};
    quiet(3);
    look_at(raft.x, raft.y + 0.15f, raft.z);
    quiet(1);
    press(BTN_R);
    CHECK(raft.on == RAFT_NONE && inv_count(I_RAFT) == 1, "the break key did not take it up (on %d, %d in the bag)", raft.on, inv_count(I_RAFT));
    CHECK(raft_sig() == 0, "a raft that is not there changes the view");

    /* ---------- the hunter ---------- */
    int gene = gene_of_kg(50);
    int full0 = -1;
    for (int d = 9000; d < 9040 && full0 < 0; d++) { svc_day = (uint32_t)d; if (life_moon_age(moon_phase()) < 0.5f) full0 = d; }
    svc_day = (uint32_t)(full0 > 0 ? full0 + 3 : 9003);
    S.nights = NIGHTS_NORMAL;
    hres_t shore = {0, 0, 0, 1e9f}, boat = {0, 0, 0, 1e9f};
    for (int row = 0; row < 4; row++) {
        hres_t a = night(false, gene, row), b = night(true, gene, row);
        shore.bites += a.bites; shore.hours += a.hours; shore.near += a.near; if (a.closest < shore.closest) shore.closest = a.closest;
        boat.bites += b.bites; boat.hours += b.hours; boat.near += b.near; if (b.closest < boat.closest) boat.closest = b.closest;
    }
    printf("hunter: on the shore %d bites in %d hours (closest %.1f); on the raft %d bites in %d hours (closest %.1f, %d frames in the water)\n",
           shore.bites, shore.hours, shore.closest, boat.bites, boat.hours, boat.closest, boat.near);
    CHECK(shore.bites > 0, "the control: a pack never bit the player on the shore (%d hours)", shore.hours);
    CHECK(boat.bites == 0, "a rider on the raft was bitten %d times", boat.bites);

    CHECK(diffs == 0, "%d frames where the dirty-rect screen differs from a full render", diffs);
    printf("raft: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
