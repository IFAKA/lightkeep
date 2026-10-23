/*
 * hal_slots.c - the mob slots go by need (mobs.c mob_slot, LIFE.md 4.1): a hunter coming to you, a pet, a grazer in view, a grazer out of view,
 * and a dungeon's guards, which keep theirs. When the 8 are full and a higher need comes, the lowest goes to cover, never deleted in view.
 *
 *   order    the lowest need is taken first, among equals the one farthest from you; a pet before a hunter, a hunter before a guard:
 *            never a guard, and a guard (a vault's, a march's) asks only for a free slot or a grazer's
 *   cover    a grazer in your sight, the lowest, is sent to cover: it walks off and its slot is given only once it is out of sight; no mob is
 *            taken in sight, in any frame
 *   hunter   at night with every slot held by grazers (out of sight, then in sight) a hunter of the cells (many of them there) still
 *            comes, and no mob in sight is taken for it
 *   trail    each slot given by need is on the trail (TK_SLOT)
 *
 * usage: build/slots   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int sx, sz, gy, tod;
static float px, pz;

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int slot_events(uint32_t from, uint32_t to, int *sent)    /* TK_SLOT events in the trail between; sent: those that sent a grazer to cover */
{
    int n = 0;
    *sent = 0;
    for (uint32_t i = from; i < to; i++) {
        trail_ev_t e = {0};
        svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
        if (e.kind == TK_SLOT) { n++; *sent += e.arg & 1; }
    }
    return n;
}

/* you at (px, pz) looking along +x: what is at x > px is in front, x < px behind */
static void step(void) { input_t in = {0}; M.tod = (uint32_t)tod; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.yaw = 0; P.pitch = 0; runner_sim(in); }

static void put(int i, int type, float dx, float dz)           /* dx, dz: from you */
{
    memset(&mobs[i], 0, sizeof mobs[i]);
    mobs[i].type = (uint8_t)type; mobs[i].hp = 10; mobs[i].gene = type == MOB_BOAR ? 160 : 100;
    mobs[i].x = px + dx; mobs[i].y = (float)gy; mobs[i].z = pz + dz;
}

static int count_if(bool (*f)(const mob_t *)) { int n = 0; for (int i = 0; i < MAX_MOBS; i++) n += mobs[i].type && f(&mobs[i]); return n; }
static bool is_hunter(const mob_t *m) { return !m->pet && m->type == MOB_FOX; }
static bool is_guard(const mob_t *m) { return m->room || m->pad3 || (m->type == MOB_GLOOM && m->pad4); }

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    for (int dz = -24; dz <= 24; dz++) for (int dx = -26; dx <= 26; dx++) {   /* a cleared, flat field */
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 9 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    tod = LK_DAY_LEN / 3;
    wave_hold = 0;                                             /* no other life comes */
    wild_rest = false;
    climate_hold(0, 0);
    P.yaw = 0; P.pitch = 0; P.x = px; P.z = pz; P.y = (float)gy;
    trail_begin(1, MODE_SURVIVAL);
    uint32_t tr0 = trail_at();

    /* ---------- order: the lowest need first ---------- */
    mobs_clear();
    put(0, MOB_FOX, -10, 0);                                   /* a hunter */
    put(1, MOB_BUNNY, -10, 3); mobs[1].pet = 1;                /* two pets, behind you */
    put(2, MOB_BOAR, -12, 3); mobs[2].pet = 2;
    put(3, MOB_BUNNY, 4, 1);                                   /* three grazers in sight */
    put(4, MOB_BOAR, 5, -1);
    put(5, MOB_BUNNY, 6, 0);
    put(6, MOB_BUNNY, -9, -4);                                 /* two out of sight, 9 and 13 blocks behind */
    put(7, MOB_BOAR, -13, 2);
    CHECK(mob_need(&mobs[0]) == MN_HUNTER && mob_need(&mobs[1]) == MN_PET && mob_need(&mobs[3]) == MN_SEEN && mob_need(&mobs[6]) == MN_FAR,
          "needs: hunter %d pet %d grazer in sight %d out of sight %d", mob_need(&mobs[0]), mob_need(&mobs[1]), mob_need(&mobs[3]), mob_need(&mobs[6]));
    int a = mob_slot(MN_HUNTER);
    put(a >= 0 ? a : 0, MOB_FOX, -30, 0);                      /* (the hunter that took it) */
    int b = mob_slot(MN_HUNTER);
    CHECK(a == 7, "the first slot for a hunter is the grazer out of sight and farthest (got %d, want 7)", a);
    CHECK(b == 6, "the second is the other out of sight (got %d, want 6)", b);
    put(6, MOB_FOX, -30, 0);
    int c = mob_slot(MN_HUNTER), sent = 0;
    for (int i = 3; i < 6; i++) sent += (mobs[i].pad0 & 64) != 0;
    CHECK(c == -1 && sent == 1, "a grazer in sight is not taken: sent to cover (slot %d, %d sent)", c, sent);
    CHECK(mobs[1].type && mobs[2].type, "the pets are kept while a grazer is left");
    printf("order: out of sight first (slots %d, %d), then one in sight sent to cover (%d), pets kept\n", a, b, sent);

    /* a pet's ask is only a grazer's; a hunter's takes a pet when no grazer is left */
    mobs_clear();
    for (int i = 0; i < 4; i++) put(i, MOB_FOX, -12.0f - (float)i, 0);
    for (int i = 4; i < 7; i++) { put(i, MOB_BUNNY, -10.0f - (float)i, 3); mobs[i].pet = (uint8_t)(i - 3); }
    put(7, MOB_BUNNY, 4, 0);
    int pa = mob_slot(MN_PET);
    CHECK(pa == -1 && (mobs[7].pad0 & 64) && count_if(is_hunter) == 4, "a pet's slot is a grazer's, not a hunter's or a pet's (slot %d)", pa);
    mobs[7].x = px - 20;                                       /* gone behind you, still on its way to cover */
    CHECK(mob_slot(MN_HUNTER) == 7, "the one sent to cover goes first");
    put(7, MOB_FOX, -30, 0);
    int pd = mob_slot(MN_HUNTER);
    CHECK(pd >= 4 && pd <= 6 && !mobs[pd].type && count_if(is_hunter) == 5, "with no grazer left a hunter takes a pet out of sight (%d)", pd);

    mobs_clear();                                              /* guards keep theirs */
    for (int i = 0; i < 4; i++) { put(i, MOB_GLOOM, -12.0f - (float)i, 0); mobs[i].room = 1; }
    for (int i = 4; i < 8; i++) { put(i, MOB_GLOOM, -12.0f - (float)i, 3); mobs[i].pad3 = 1; }
    CHECK(mob_slot(MN_HUNTER) == -1 && mob_slot(MN_PET) == -1 && count_if(is_guard) == 8, "a vault's guards and a march's raiders are never taken (%d of 8 left)", count_if(is_guard));
    put(7, MOB_BUNNY, -14, 0);
    CHECK(mob_slot(MN_PET) == 7, "a guard asking takes a grazer out of sight");
    int ev, sv;
    ev = slot_events(tr0, trail_at(), &sv);
    printf("trail: %d slots given by need, %d sent to cover\n", ev, sv);
    CHECK(ev >= 6 && sv >= 2, "each slot given by need is on the trail (%d, %d sent to cover)", ev, sv);

    /* ---------- a night, every slot a grazer: out of sight, then in sight ---------- */
    int came[2] = {-1, -1}, gone_in_view[2] = {0, 0}, left[2] = {0, 0};
    for (int view = 0; view < 2; view++) {
        mobs_clear();
        tod = LK_DAY_LEN * 17 / 20;
        wave_hold = 255;                                       /* a land of many hunters (and grazers, who take only a free slot) */
        for (int i = 0; i < MAX_MOBS; i++)
            put(i, i & 1 ? MOB_BOAR : MOB_BUNNY, view ? 5.0f + (float)(i % 4) * 2.0f : -10.0f - (float)(i % 4) * 2.0f, (float)(i / 4) * 3.0f - 1.5f);
        mob_t prev[MAX_MOBS];
        for (int k = 0; k < 4 * 60 * TARGET_FPS && came[view] < 0; k++) {
            memcpy(prev, mobs, sizeof prev);
            step();
            for (int i = 0; i < MAX_MOBS; i++)
                if (prev[i].type && !prev[i].dying && !mobs[i].type && !mob_unseen(&prev[i])) gone_in_view[view]++;
            for (int i = 0; i < MAX_MOBS; i++) if (is_hunter(&mobs[i]) && mobs[i].type && came[view] < 0) came[view] = k / TARGET_FPS;
        }
        for (int i = 0; i < MAX_MOBS; i++) left[view] += mobs[i].type && !is_hunter(&mobs[i]);
        printf("night, 8 grazers %s: a hunter came after %d s, %d taken in sight, %d grazers left\n", view ? "in sight" : "out of sight", came[view], gone_in_view[view], left[view]);
        CHECK(came[view] >= 0, "a hunter comes though every slot is a grazer's (%s)", view ? "in sight" : "out of sight");
        CHECK(gone_in_view[view] == 0, "no mob is taken while you can see it (%d)", gone_in_view[view]);
    }

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
