/*
 * hal_pets.c - test host for the pets' bond (mobs.c): it grows with a minute together, a find
 * handed over, a treat it loves, and never falls; each stage is said once and shows in what the
 * pet does: it follows closer, does a trick when you stand still, glows in the dark, and rests by
 * its favourite block, learned from what you build near it. Every frame is also checked like the
 * selftest (dirty-rect LCD == full render).
 *
 * usage: build/pets   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;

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

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}
static void idle(int n) { while (n--) step(0); }

static bool starts(const char *s, const char *pre) { return !strncmp(s, pre, strlen(pre)); }
static bool toast_has(const char *pre)
{
    char a[40], b[40];
    for (int k = 0; k < 6; k++) if (toast_peek(k, a, b) && (starts(a, pre) || starts(b, pre))) return true;
    return false;
}

static mob_t *pet_mob(int p) { for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet == p + 1) return &mobs[i]; return NULL; }

static void put_pet(mob_t *m, float dx, float dz)          /* on the ground, dx dz from the player */
{
    m->x = P.x + dx; m->z = P.z + dz; m->y = P.y; m->vy = 0; m->flee = 0; m->mx = m->mz = 0; m->kx = m->kz = 0;
}

static float dist(const mob_t *m, float x, float z) { return sqrtf((m->x - x) * (m->x - x) + (m->z - z) * (m->z - z)); }

static int luma(void)                                      /* the view's brightness, summed */
{
    long s = 0;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) s += (ref[i] >> 11) + (ref[i] >> 5 & 63) / 2 + (ref[i] & 31);
    return (int)(s / 64);
}

int main(void)
{
    runner_init();
    idle(3);
    chosen_seed = 4343;
    start_world(1, MODE_SURVIVAL);
    while (moon_light() || moon_phase() < 200 || moon_phase() > 320) svc_day++;   /* a half moon's night: the moon neither lights nor darkens it (build/moon) */
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 2;                                /* midday */
    toast_clear();
    idle(20);
    int gx = ffloor(P.x), gz = ffloor(P.z), gy = ffloor(P.y);
    for (int dz = -8; dz <= 8; dz++)                      /* flat open ground round you, whatever the land */
        for (int dx = -8; dx <= 8; dx++) {
            set_block(gx + dx, gy - 1, gz + dz, GRASS);
            for (int y = gy; y < gy + 4; y++) set_block(gx + dx, y, gz + dz, AIR);
        }
    idle(10);

    int p = pet_adopt(MOB_BOAR, P.x + 2, P.y, P.z);
    idle(3);
    mob_t *m = pet_mob(p);
    CHECK(p >= 0 && m && M.pets[p].bond == 0, "a new pet, no bond yet (pet %d)", p);
    if (!m) { printf("pets: no pet mob\n"); return 1; }

    /* ---------- a minute together: one point; a pet that waits gets none ---------- */
    put_pet(m, 2, 0);
    mobs_update(60u * TARGET_FPS * 1000u);
    CHECK(M.pets[p].bond == 1, "a minute following near you: 1 (%d)", M.pets[p].bond);
    M.pets[p].sit = 1;
    mobs_update(60u * TARGET_FPS * 1001u);
    M.pets[p].sit = 0;
    CHECK(M.pets[p].bond == 1, "waiting, it did not grow (%d)", M.pets[p].bond);

    /* ---------- the first stage: said once, and it follows closer ---------- */
    toast_clear();
    put_pet(m, 4.5f, 0);
    mobs_update(1);
    CHECK(!m->flee, "4.5 blocks off, not close yet: it does not come (flee %d)", m->flee);
    pet_bond(p, BOND_CLOSE - M.pets[p].bond);
    CHECK(M.pets[p].bond == BOND_CLOSE && toast_has("IT KNOWS YOU WELL"), "the first stage, said");
    toast_clear();
    pet_bond(p, 1);
    CHECK(!toast_has("IT KNOWS YOU WELL"), "said once");
    put_pet(m, 4.5f, 0);
    mobs_update(1);
    CHECK(m->flee, "close now: 4.5 blocks off, it comes");
    pet_bond(p, 255);
    CHECK(M.pets[p].bond == 255, "it stops at 255 (%d)", M.pets[p].bond);

    /* ---------- the trick: you stand still, it spins in a high hop ---------- */
    M.pets[p].bond = BOND_TRICK;
    put_pet(m, 1.8f, 0);
    float top = 0;
    for (int f = 0; f < 12 * TARGET_FPS; f++) { step(0); if (m->vy > top) top = m->vy; if (dist(m, P.x, P.z) > 3.5f) put_pet(m, 1.8f, 0); }
    CHECK(top >= 0.18f, "standing still: a trick (highest hop %.2f)", top);
    M.pets[p].bond = BOND_CLOSE;
    put_pet(m, 1.8f, 0);
    top = 0;
    for (int f = 0; f < 12 * TARGET_FPS; f++) { step(0); if (m->vy > top) top = m->vy; if (dist(m, P.x, P.z) > 3.5f) put_pet(m, 1.8f, 0); }
    CHECK(top < 0.18f, "not yet that close: no trick (%.2f)", top);

    /* ---------- the favourite: what you build near it ---------- */
    M.fav[p] = 0;
    put_pet(m, 2, 0);
    pets_saw_place(PLANKS); pets_saw_place(PLANKS); pets_saw_place(GLASS); pets_saw_place(PLANKS); pets_saw_place(PLANKS);
    CHECK((M.fav[p] & 63) == PLANKS && M.fav[p] >> 6 >= 2, "planks, built most near it, are its favourite (%d, sure %d)", M.fav[p] & 63, M.fav[p] >> 6);
    put_pet(m, 30, 0);
    pets_saw_place(STONE); pets_saw_place(STONE); pets_saw_place(STONE); pets_saw_place(STONE);
    CHECK((M.fav[p] & 63) == PLANKS, "built far from it: it did not see");

    /* ---------- the rest: by its favourite block, when you stand still ---------- */
    int px = ffloor(P.x), py = ffloor(P.y), pz = ffloor(P.z), bx = px + 4, bz = pz;
    for (int y = py; y <= py + 2; y++) for (int x = px + 1; x <= px + 6; x++) for (int z = pz - 2; z <= pz + 2; z++) set_block(x, y, z, AIR);
    for (int x = px + 1; x <= px + 6; x++) for (int z = pz - 2; z <= pz + 2; z++) set_block(x, py - 1, z, STONE);
    set_block(bx, py, bz, PLANKS);
    M.pets[p].bond = BOND_REST;
    put_pet(m, -1.8f, 0);
    idle(8 * TARGET_FPS + 6 * TARGET_FPS);
    float rd = dist(m, (float)bx + 0.5f, (float)bz + 0.5f);
    CHECK(m->fed && rd < 1.6f, "resting by the planks (rests %d, %.1f blocks off)", m->fed, rd);
    P.x += 0.5f; idle(2);
    CHECK(!m->fed, "you move: it gets up");

    /* ---------- the wild ones' year: young in spring, fewest in winter, old age most in winter ---------- */
    {
        int st0 = M.start, d0 = M.day;
        wave_hold = 128;                                     /* the grazers' wave at its usual (build/wild checks the wave) */
        const char *sn[4] = {"spring", "summer", "autumn", "winter"};
        int born[4], moms[4], most[4], died[4];
        for (int s = 0; s < 4; s++) {
            M.start = 1 + s; M.day = 1 + SEASON_D / 2;
            CHECK(season_now() == s, "the %s (%d)", sn[s], season_now());
            born[s] = moms[s] = most[s] = died[s] = 0;
            for (int k = 0; k < 6000; k++) {                 /* one spawn on empty land each time: a mother, and her young? */
                for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
                mobs_update(40u * (uint32_t)(k + 1));
                for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && !mobs[i].pet) { if (mob_young(&mobs[i])) born[s]++; else moms[s]++; }
            }
            for (int k = 0; k < 6000; k++) {                 /* spawns on, nothing taken away: how many are out at once */
                mobs_update(40u * (uint32_t)(k + 1));
                int n = 0;
                for (int i = 0; i < MAX_MOBS; i++) n += mobs[i].type == MOB_BUNNY || mobs[i].type == MOB_BOAR ? !mobs[i].pet : 0;
                most[s] += n;                                /* creature-frames out: the mean, by the model's hour and year */
            }
            for (int k = 0; k < 600; k++) {                  /* six grown ones, a minute at a time: who dies of its age */
                for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
                for (int i = 0, n = 0; i < MAX_MOBS && n < 6; i++) if (!mobs[i].type) {
                    memset(&mobs[i], 0, sizeof mobs[i]);
                    mobs[i].type = n & 1 ? MOB_BOAR : MOB_BUNNY; mobs[i].hp = 10;
                    mobs[i].x = P.x + 3.0f + (float)n; mobs[i].y = P.y; mobs[i].z = P.z + 3.0f; n++;
                }
                mobs_update(60u * TARGET_FPS * (uint32_t)(k + 1) + 30);
                for (int i = 0; i < MAX_MOBS; i++) died[s] += mobs[i].type && !mobs[i].pet && mob_old(&mobs[i]);
            }
            printf("wild ones in the %s: %d mothers, %d young (%d%%), %d creature-frames out, %d of 3600 grew old\n",
                   sn[s], moms[s], born[s], moms[s] ? 100 * born[s] / moms[s] : 0, most[s], died[s]);
        }
        CHECK(moms[0] >= 300 && moms[3] >= 300, "the test's land grows grass enough for spawns (%d, %d)", moms[0], moms[3]);
        CHECK(born[0] * 100 >= moms[0] * 35 && born[0] * 100 <= moms[0] * 65, "spring: about one mother in two has a young (%d of %d)", born[0], moms[0]);
        CHECK(born[1] * 100 >= moms[1] * 12 && born[1] * 100 <= moms[1] * 38, "summer: about one in four (%d of %d)", born[1], moms[1]);
        CHECK(!born[2] && !born[3], "none born in autumn or winter (%d, %d)", born[2], born[3]);
        CHECK(most[3] > 0 && most[3] * 10 <= most[1] * 9 && most[3] * 10 <= most[0] * 9, "fewest out in winter (0.7 of the groups, ALIVE.md 9): %.2f winter, %.2f autumn, %.2f summer, %.2f spring", most[3] / 6000.0, most[2] / 6000.0, most[1] / 6000.0, most[0] / 6000.0);
        CHECK(died[3] >= 3600 / 45 && died[3] <= 3600 / 20, "winter: about one grown one in 30 a minute grows old (%d of 3600)", died[3]);
        CHECK(died[1] <= 3600 / 120 && died[3] >= 3 * died[1], "summer: few grow old, a third of winter's or fewer (%d vs %d)", died[1], died[3]);
        {   /* old age reads as such: an old one is seen minutes before its end, slower, resting, and its end is slow */
            M.start = 1 + SUMMER;
            for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
            int oi = -1, ai = -1;
            for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) { if (oi < 0) oi = i; else if (ai < 0) ai = i; }
            long mins = 0, ends = 0, oldwalk = 0, walk = 0, once = 0;
            for (int t = 0; t < 400; t++) {                  /* an old one, a minute at a time, till it dies: how long it is seen old */
                memset(&mobs[oi], 0, sizeof mobs[oi]);
                mobs[oi].type = t & 1 ? MOB_BOAR : MOB_BUNNY; mobs[oi].hp = 10; mobs[oi].pad4 = 2;
                mobs[oi].x = P.x + 3.0f; mobs[oi].y = P.y; mobs[oi].z = P.z + 3.0f;
                int k = 0;
                while (!mobs[oi].dying && k < 60) { mobs_update(60u * TARGET_FPS * (uint32_t)(++k + t * 64) + 30); }
                mins += k; ends++; once += k == 1;
                mobs[oi].type = 0;
            }
            slot_t hand = P.inv[P.sel];
            P.inv[P.sel] = (slot_t){I_WHEAT, 1, 0};           /* (wheat in hand: a boar is not wary of you, it wanders as it would alone) */
            for (int w = 0; w < 2; w++) {                    /* an old one and a grown one wander 60 s: the ground each covers */
                int i = w ? ai : oi;
                memset(&mobs[i], 0, sizeof mobs[i]);
                mobs[i].type = MOB_BOAR; mobs[i].hp = 10; mobs[i].pad4 = w ? 0 : 2;
                mobs[i].x = P.x + (w ? -3.0f : 3.0f); mobs[i].y = P.y; mobs[i].z = P.z + 3.0f;
            }
            for (int f = 0; f < 60 * TARGET_FPS; f++) {
                float x0 = mobs[oi].x, z0 = mobs[oi].z, x1 = mobs[ai].x, z1 = mobs[ai].z;
                mobs_update(7u + (uint32_t)f * 2u);           /* (never on a minute's year tick) */
                oldwalk += (long)(1000.0f * (fabsf(mobs[oi].x - x0) + fabsf(mobs[oi].z - z0)));
                walk += (long)(1000.0f * (fabsf(mobs[ai].x - x1) + fabsf(mobs[ai].z - z1)));
            }
            P.inv[P.sel] = hand;
            mobs[oi].dying = DIE_OLD_T; mobs[oi].pad4 = 2;   /* its end: frames till the puff */
            int lie = 0;
            while (mobs[oi].type && mobs[oi].dying > PUFF_T) { mobs_update(9u + (uint32_t)lie * 2u); lie++; }
            printf("an old one: seen old %ld.%ld minutes on average before its end (%ld of %ld died the first minute), walks %ld%% of a grown one's ground, lies down for %d frames (a kill: %d)\n",
                   mins / ends, mins * 10 / ends % 10, once, ends, walk ? oldwalk * 100 / walk : 0, lie, DIE_T - PUFF_T);
            CHECK(mins >= ends * 3 && mins <= ends * 5 && once * 100 <= ends * 35, "an old one is seen old 3-5 minutes before its end, rarely under one");
            CHECK(walk > 0 && oldwalk * 100 <= walk * 35, "an old one covers a third of a grown one's ground or less (slow, resting)");
            CHECK(lie >= 2 * TARGET_FPS && lie >= 5 * (DIE_T - PUFF_T), "its end is slow: lies down over 2 s or more, five times a kill's");
            for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
        }
        M.start = 1 + SPRING;                                /* a young one five blocks from its mother goes to her */
        for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
        int mi = -1, yi = -1;
        for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) { if (mi < 0) mi = i; else if (yi < 0) yi = i; }
        memset(&mobs[mi], 0, sizeof mobs[mi]); memset(&mobs[yi], 0, sizeof mobs[yi]);
        mobs[mi].type = mobs[yi].type = MOB_BOAR; mobs[mi].hp = 10; mobs[yi].hp = 4;
        mobs[yi].pad4 = 1; mobs[yi].pad1 = (uint8_t)(mi + 1);
        mobs[mi].x = P.x - 3.0f; mobs[mi].y = P.y; mobs[mi].z = P.z + 4.0f; mobs[mi].think = 30000;   /* she stands still */
        mobs[yi].x = P.x + 2.0f; mobs[yi].y = P.y; mobs[yi].z = P.z + 4.0f;
        float y0 = dist(&mobs[yi], mobs[mi].x, mobs[mi].z);
        slot_t hand = P.inv[P.sel];
        P.inv[P.sel] = (slot_t){I_WHEAT, 1, 0};               /* (not wary of you) */
        for (int k = 0; k < 200; k++) mobs_update(41u + 40u * (uint32_t)k);
        P.inv[P.sel] = hand;
        float y1 = dist(&mobs[yi], mobs[mi].x, mobs[mi].z);
        CHECK(mob_young(&mobs[yi]) && y0 > 4.5f && y1 < 2.2f, "a young one goes to its mother (%.1f -> %.1f blocks)", y0, y1);
        M.start = 1 + AUTUMN; mobs_update(60u * TARGET_FPS + 30);
        CHECK(!mob_young(&mobs[yi]), "by autumn it is grown");
        for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].pet) mobs[i].type = 0;
        M.start = st0; M.day = d0; wave_hold = -1;
    }

    /* ---------- the glow: a close pet in the dark ---------- */
    M.tod = 0;
    for (int k = 0; k < 400 && sky_S > 1; k++) { M.tod += LK_DAY_LEN / 400; idle(1); }
    CHECK(sky_S <= 2, "night (sky %d)", sky_S);
    M.pets[p].sit = 1;
    put_pet(m, 2.5f, 0);
    P.yaw = 0; P.pitch = -0.35f;
    M.pets[p].bond = BOND_TRICK; idle(2);
    int l0 = luma();
    M.pets[p].bond = BOND_GLOW; idle(2);
    int l1 = luma();
    CHECK(l1 > l0, "at night it glows (view %d -> %d)", l0, l1);

    printf("pets: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
