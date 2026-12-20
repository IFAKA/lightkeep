/*
 * hal_oldprofile.c - an old player profile (written when the game had an album, hats and photos) still loads: the
 * slot-0 file that ends before album_more keeps every old "ever held" bit, its settings and its unused hat field; a new
 * find past bit 95 survives a save and a load; the profile fits its flash sector; a world saved and loaded again plays on;
 * a world saved when it had towns, regions and wonders (their bytes set in the header and in the cut records) still loads.
 *
 * usage: build/oldprofile   (exit status 1 on a failure)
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
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)


static void zero_found(void) { memset(S.album, 0, sizeof S.album); memset(S.album_more, 0, sizeof S.album_more); }

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    runner_init();
    chosen_seed = 4545;
    start_world(1, MODE_SURVIVAL);
    zero_found();
    S.album[0] = 0xA5A5A5A5u; S.album[1] = 0x0F0F1234u; S.album[2] = 0x80000001u;   /* old finds (bit 95 is the last old one) */
    S.music = 0; S.hat = 5; S.visits = 77; S.motion = 1;
    struct { uint32_t magic; settings_t s; } f = {0x32545356u, S};
    CHECK(sizeof f <= 3840, "the profile fits its flash sector (%zu of 3840)", sizeof f);
    size_t old = sizeof(uint32_t) + offsetof(settings_t, album_more);    /* an older profile ends here */
    CHECK(svc_save_open(0), "the profile slot opens");
    svc_save_write(&f, old); svc_save_close();
    S.album[0] = S.album[1] = S.album[2] = 0; S.music = 1; S.hat = 0; S.visits = 0; S.motion = 0; S.album_more[0] = 0xFFFFFFFFu;
    settings_load();
    CHECK(S.album[0] == 0xA5A5A5A5u && S.album[1] == 0x0F0F1234u && S.album[2] == 0x80000001u, "an old profile keeps every old find (%08x %08x %08x)", S.album[0], S.album[1], S.album[2]);
    CHECK(S.album_more[0] == 0, "an old profile has none of the new finds");
    CHECK(S.music == 0 && S.hat == 5 && S.visits == 77 && S.motion == 1, "an old profile keeps its settings");
    zero_found();
    inv_add(I_APPLE, 1);
    CHECK(item_found(I_APPLE), "an item held is a find");
    settings_save(); zero_found();
    settings_load();
    CHECK(item_found(I_APPLE), "a find survives a save and a load");
    CHECK(save_now(false), "a world saves");
    start_world(1, MODE_SURVIVAL);
    for (int i = 0; i < 30; i++) { input_t in = {0}; runner_sim(in); }
    /* a world from before the cut (PLAN 19 step 3): the towns, sieges, regions, dark log and guards (and the lands) hold bytes,
       the meta's wonder, tame and travel fields are set; it loads, the records after them (fish, eco) are read in place */
    memset(M.cut_wonders, 0x5A, sizeof M.cut_wonders); memset(M.cut_lit, 3, sizeof M.cut_lit); memset(M.cut_tame, 7, sizeof M.cut_tame);
    M.cut_travels = 9; M.cut_tame_magic = 1;
    /* ... and from before the plan cut (PLAN 19 step 4): the plan, the allocator's arms, goal bit 15 (the beacon), an arrow on the plan
       (kind 7) and the old lights' blocks (their ids are retired); all load, the arrow is off, a light loads as stone and a beacon as air */
    M.cut_plan = 3; M.cut_plan_x = 40; M.cut_plan_z = -20; memcpy(M.cut_plan_own, "MY WORDS", 8); M.cut_plans_set = 5; M.cut_plans_done = 2; M.goals |= 1u << 15;
    S.cut_lead = 2; S.cut_lead_on = 1; S.cut_arm_a[1] = 300; S.cut_arm_b[2] = 70;
    int bx = (int)P.x + 3, bz = (int)P.z + 3, by = colh_at(bx, bz);
    set_block(bx, by, bz, RETIRED_LIGHT); set_block(bx + 1, by, bz, RETIRED_GOLDLIGHT); set_block(bx + 2, by, bz, RETIRED_LIT); set_block(bx + 3, by, bz, RETIRED_BEACON);
    guide_to(SP_CUT7, 0, bx + 20, by, bz);
    M.day = 12; P.x += 1; P.hp = 17;
    CHECK(save_now(false), "a world saves (with the old fields set)");
    {
        size_t tail = fish_size() + eco_size() + 3 + raft_size(), cut2 = SAVE_CUT_BYTES - 136, at1 = svc_len[1] - tail - cut2 - sky_size() - 136, at2 = svc_len[1] - tail - cut2;
        CHECK(svc_len[1] > tail + cut2 + sky_size() + 136, "the slot holds the cut records (%zu B)", svc_len[1]);
        memset(&svc_mem[1][at1], 0xA5, 136);                     /* the lands' bloom days */
        memset(&svc_mem[1][at2], 0xA5, cut2);                    /* the towns, raids, regions, dark log, guards */
    }
    float px = P.x; uint32_t day = M.day;
    start_world(1, -1);                                          /* -1: load the slot */
    CHECK(in_world && M.day == day && P.hp == 17 && fabsf(P.x - px) < 0.01f, "the old world loads with its bytes set (day %u, hp %d)", M.day, P.hp);
    for (int i = 0; i < 60; i++) { input_t in = {0}; runner_sim(in); }
    CHECK(in_world && P.hp > 0, "and plays on");
    {
        int k, gx, gz;
        CHECK(get(bx, by, bz) == STONE && get(bx + 1, by, bz) == STONE && get(bx + 2, by, bz) == STONE && get(bx + 3, by, bz) == AIR, "the old lights load as stone and the beacon as air");
        CHECK(!guide_on(&k, &gx, &gz), "an arrow on the cut plan (kind %d) is off", SP_CUT7);
        CHECK(M.goals >> 15 & 1, "goal bit 15 of an old world is kept");
    }
    printf("oldprofile: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
