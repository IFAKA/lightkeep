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
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 2;                                /* midday */
    toast_clear();
    idle(20);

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

    /* ---------- finds handed over: 3 each ---------- */
    int b0 = M.pets[p].bond;
    M.last_today = svc_today() - 2;
    requests_away(2);
    finds_flush();
    CHECK(M.pets[p].bond == b0 + 2, "two finds handed over: +2 (%d -> %d)", b0, M.pets[p].bond);
    {
        char a[40], b[40], nm[9], want[40];
        bool told = false;
        pet_name(&M.pets[p], nm);
        snprintf(want, sizeof want, ", %s:", nm);
        for (int k = 0; k < 6; k++) if (toast_peek(k, a, b) && b[0] == '+' && strstr(a, want) && strlen(a) > strlen(want)) told = true;
        CHECK(told, "where it found them: \"<WHERE>, %s:\"", nm);
    }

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
