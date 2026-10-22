/*
 * hal_hunt.c - the land's hunter (mobs.c, a fox): it comes from its cell's hunters, stalks the grazers, takes the
 * weak, keeps away from you, and a fox you kill is one fewer in its cell. In the game itself, on a cleared field.
 *
 *   weak     a young bunny 6 blocks from a fox is caught 8 times in 10 or more; a grown one 4 or fewer (open ground:
 *            a grown hare outruns a fox, a leveret does not; foxes take mostly the young, as predators take the weak)
 *   plans    a wet wood's wildcat (stalker) still takes the young; a dry land's gazelle (runner) of 9 kg is too big for
 *            a 7 kg fox (Carbone: under half its mass), its fawn is not
 *   big      a fox does not chase a grown boar much bigger than itself
 *   fed      a fox that has just eaten lets the next young one be for half a minute
 *   shy      a fox 3 blocks from you is FOX_SHY blocks off within 3 s
 *   cell     a fox you kill: its cell has fewer hunters
 *   wary     a wild bunny you walk at looks up from about 12 blocks and runs at about 6; crept at, nearer; with
 *            seeds in hand it lets you come; one running starts another 8 blocks beyond it, and a bird near it
 *   scold    a bird near a fox scolds it; a bunny 11 blocks from the fox that heard it runs from the fox at once,
 *            where without the bird it grazes on till the fox is near
 *   kill     a fox's catch leaves fur where it was caught for two days, and a crow comes to it within a minute
 *   come     where the cells have no hunters, no fox comes in 10 minutes; where they are the usual, two or more
 *            in three dusks of 10 minutes
 *
 * usage: build/hunt   (exit status 1 on a failure)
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

static int sx, sz, gy, tod, home = KIND_TYPICAL_HOME;   /* the land the animals are from: it sets their body plans */
static float px, pz;

static void step(void) { input_t in = {0}; M.tod = (uint32_t)tod; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; runner_sim(in); }

/* The gene nearest g whose wild one in this land is plan p (a land holds two kinds of each, kinds.c kind_body). */
static int as(int type, int g, int p)
{
    for (int d = 0; d < 256; d++) for (int s = -1; s <= 1; s += 2)
        if (g + s * d >= 0 && g + s * d < 256 && kind_body(type, g + s * d, home) == p) return g + s * d;
    return g;
}

static int put(int type, float x, float z, int gene)
{
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) {
        memset(&mobs[i], 0, sizeof mobs[i]);
        mobs[i].type = (uint8_t)type; mobs[i].hp = type == MOB_FOX ? 6 : 10;
        mobs[i].x = x; mobs[i].y = (float)gy; mobs[i].z = z;
        mobs[i].gene = (uint8_t)gene; mobs[i].home = (uint8_t)home;
        return i;
    }
    return -1;
}

/* a fox and a grazer 6 blocks apart, the player far off: 1 caught, 0 not, within t seconds */
static int chase(int type, bool young, int fox_gene, int prey_gene, int o, int t, bool fed)
{
    mobs_clear(); signs_clear();                              /* (the last kill's crow would scold this fox) */
    int f = put(MOB_FOX, (float)sx - 7.5f, (float)sz + 0.5f + (float)o, fox_gene);
    int b = put(type, (float)sx - 1.5f, (float)sz + 0.5f + (float)o, prey_gene);
    if (young) mobs[b].pad4 = 1;
    if (fed) mobs[f].fed = 120;
    for (int k = 0; k < t * TARGET_FPS; k++) {
        step();
        if (mobs[b].dying) return 1;                           /* caught */
        if (mobs[b].type != type) return 0;                    /* gone off past the window */
        float ox = mobs[b].x - px, oz = mobs[b].z - pz;
        if (ox * ox + oz * oz > 22.0f * 22.0f) return 0;        /* outran it off the field */
    }
    return 0;
}

int main(void)
{
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_CREATIVE);
    S.nights = NIGHTS_NONE;                                    /* no Glooms */
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    for (int dz = -20; dz <= 12; dz++) for (int dx = -20; dx <= 20; dx++) {   /* a cleared, flat field */
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 9 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    px = (float)sx - 15.5f; pz = (float)sz + 0.5f;             /* you: behind the fox, past FOX_SHY (a grazer that runs to you is safe) */
    tod = LK_DAY_LEN / 3;
    wave_hold = 0;                                             /* nothing else comes */
    wild_rest = false;                                         /* the test's own grazers stay out */
    climate_hold(0, 0);

    /* ---------- weak ---------- */
    int young = 0, grown = 0;
    for (int o = -4; o < 6; o++) { young += chase(MOB_BUNNY, true, 128, 100, o, 20, false); grown += chase(MOB_BUNNY, false, 128, 100, o, 20, false); }
    printf("weak: a fox caught %d young bunnies of 10, %d grown ones\n", young, grown);
    CHECK(young >= 8, "the young caught (%d of 10)", young);
    CHECK(grown <= 4, "a grown one mostly gets away (%d of 10)", grown);

    /* ---------- kill (signs.c) ---------- */
    int kc = chase(MOB_BUNNY, true, 128, 100, 0, 20, false), crow = -1, kx = 0, kz = 0;
    sign_see_t ks = {0};
    bool kseen = signs_see(SIGN_GRID, &ks) && ks.kind == SG_KILL, early = signs_kill_at(&kx, &kz);
    int tod0 = tod;
    for (int k = 0; k < 90 * TARGET_FPS && crow < 0 && kseen; k++) {
        tod++; step();                                     /* (the day goes on) */
        for (int i = 0; i < SMALL_SEE; i++) {
            small_see_t o;
            if (small_see(i, &o) && o.kind == SK_BIRD && o.look == SONG_CROAK && !o.wing && fabsf(o.x - ks.x) < 2.5f && fabsf(o.z - ks.z) < 2.5f) crow = k / TARGET_FPS;
        }
    }
    M.day += 2; step();
    bool kgone = !signs_kill_at(&kx, &kz) && !signs_see(SIGN_GRID, &ks);
    M.day -= 2; tod = tod0; signs_clear(); small_clear();
    printf("kill: caught %d, its fur at %.0f %.0f (%s), a crow at it after %d s, gone after 2 days %s\n", kc, ks.x - (float)sx, ks.z - (float)sz, kseen ? "seen" : "not seen", crow, kgone ? "yes" : "no");
    CHECK(kc && kseen && fabsf(ks.x - (float)sx) < 8 && fabsf(ks.z - (float)sz) < 8, "a fox's catch leaves its fur where it was caught");
    CHECK(!early && crow >= 10 && crow < 90, "a crow comes to the kill after a while, within a game hour and a half (%d s)", crow);
    CHECK(kgone, "the fur is gone after two days");

    /* ---------- plans: a wet wood's stalker, a dry land's runner ---------- */
    int cy = 0, cg = 0, ry = 0, rg = 0;
    home = 7 << 4 | 12;
    int cat = as(MOB_FOX, 128, KP_STALKER), bun = as(MOB_BUNNY, 100, KP_HOPPER);
    for (int o = -4; o < 6; o++) { cy += chase(MOB_BUNNY, true, cat, bun, o, 20, false); cg += chase(MOB_BUNNY, false, cat, bun, o, 20, false); }
    home = 7 << 4 | 2;
    int fox = as(MOB_FOX, 128, KP_PURSUER), gaz = as(MOB_BOAR, 140, KP_RUNNER);
    for (int o = -4; o < 6; o++) { ry += chase(MOB_BOAR, true, fox, gaz, o, 20, false); rg += chase(MOB_BOAR, false, fox, gaz, o, 20, false); }
    home = KIND_TYPICAL_HOME;
    printf("plans: a wildcat caught %d young bunnies of 10, %d grown ones; a fox caught %d young gazelles of 10, %d grown ones\n", cy, cg, ry, rg);
    CHECK(cy >= 8 && cg <= 4, "a wildcat's ambush takes the young, a grown one mostly gets away (%d, %d)", cy, cg);
    CHECK(ry >= 8 && rg == 0, "a fox takes a gazelle's fawns, never a grown one (%d, %d)", ry, rg);

    /* ---------- big ---------- */
    int big = 0;
    for (int o = -2; o < 2; o++) big += chase(MOB_BOAR, false, 40, 200, o, 15, false);
    printf("big: a small fox caught %d of 4 big boars\n", big);
    CHECK(big == 0, "no chase of a boar much bigger (%d)", big);

    /* ---------- wary ---------- */
    float look_d[2] = {0, 0}, run_d[2] = {0, 0};
    for (int c = 0; c < 2; c++) {                      /* walking at it, then creeping */
        mobs_clear(); small_clear();
        int b = put(MOB_BUNNY, (float)sx + 10.5f, (float)sz + 0.5f, 100);
        float sp = c ? 0.143f * 0.3f : 0.143f, save = px;
        px = (float)sx - 9.5f;
        for (int k = 0; k < 40 * TARGET_FPS && !run_d[c]; k++) {
            px += sp; step();
            if (!mobs[b].flee) { mobs[b].x = (float)sx + 10.5f; mobs[b].z = (float)sz + 0.5f; }   /* on the line: its grazing walk is not the test */
            float d = sqrtf((mobs[b].x - px) * (mobs[b].x - px) + (mobs[b].z - pz) * (mobs[b].z - pz));
            if (!look_d[c] && (mobs[b].pad2 & 127)) look_d[c] = d;
            if (mobs[b].flee) run_d[c] = d;
        }
        px = save;
    }
    mobs_clear(); small_clear();
    int fb = put(MOB_BUNNY, (float)sx + 6.5f, (float)sz + 0.5f, 100), fed_ok = 1;
    slot_t hand = P.inv[P.sel];
    P.inv[P.sel] = (slot_t){I_SEEDS, 8, 0};
    float save = px;
    for (px = (float)sx - 9.5f; px < mobs[fb].x - 1.5f; px += 0.143f) { step(); if (mobs[fb].flee) fed_ok = 0; }
    P.inv[P.sel] = hand; px = save;
    mobs_clear(); small_clear();
    int b1 = put(MOB_BUNNY, (float)sx + 2.5f, (float)sz + 0.5f, 100), b2 = put(MOB_BUNNY, (float)sx + 10.5f, (float)sz + 0.5f, 100);
    small_put(sx + 5, sz + 3);
    int fl0 = small_flushes;
    float spread_d = 0;
    px = (float)sx - 9.5f;
    for (int k = 0; k < 20 * TARGET_FPS && !spread_d; k++) {
        px += 0.143f; step();
        if (mobs[b2].flee) spread_d = mobs[b2].x - px;
    }
    bool ran1 = mobs[b1].flee || mobs[b1].x > (float)sx + 3.0f;
    px = save;
    printf("wary: a bunny looked up at %.1f and ran at %.1f blocks as you walked; crept at: %.1f, %.1f; with seeds in hand it let you to 1.5 (%s); one ran and so did one %.1f blocks from you, and %d birds flew\n",
           look_d[0], run_d[0], look_d[1], run_d[1], fed_ok ? "yes" : "no", spread_d, small_flushes - fl0);
    CHECK(look_d[0] >= 9.0f && look_d[0] <= 13.0f && run_d[0] >= 5.0f && run_d[0] <= 7.0f, "walked at: looks up at 9-13, runs at 5-7 (%.1f, %.1f)", look_d[0], run_d[0]);
    CHECK(run_d[1] > 0 && run_d[1] < run_d[0] * 0.8f, "crept at: runs nearer (%.1f, walked %.1f)", run_d[1], run_d[0]);
    CHECK(fed_ok, "with its food in hand it lets you come");
    CHECK(ran1 && spread_d > 12.0f && small_flushes > fl0, "one running starts another past its own distance (%.1f) and the birds near (%d)", spread_d, small_flushes - fl0);

    /* ---------- scold ---------- */
    float bolt_d[2] = {0, 0};
    bool caught[2] = {false, false};
    float near_d[2] = {99, 99};
    save = px; px = (float)sx + 12.5f;                 /* you: beyond the bunny, far from the fox */
    home = kind_typical(MOB_FOX);                      /* a fox's land (a middling wet one's hunter is a wildcat, build/bodies) */
    for (int c = 0; c < 2; c++) {                      /* with a bird near the fox, then without */
        mobs_clear(); small_clear();
        int sb = put(MOB_BUNNY, (float)sx + 3.5f, (float)sz + 0.5f, as(MOB_BUNNY, 100, KP_HOPPER)), sf = put(MOB_FOX, (float)sx - 7.5f, (float)sz + 0.5f, as(MOB_FOX, 128, KP_PURSUER));
        if (!c) small_put(sx - 4, sz + 4);
        float x0 = mobs[sb].x;
        for (int k = 0; k < 15 * TARGET_FPS && !bolt_d[c] && mobs[sb].type && !mobs[sb].dying; k++) {
            if (c) small_clear();                      /* without: no chorus bird lands near the fox either */
            step();
            near_d[c] = fminf(near_d[c], fabsf(mobs[sb].x - mobs[sf].x));
            if (mobs[sb].x - x0 > 0.08f) bolt_d[c] = mobs[sb].x - mobs[sf].x;   /* a run, not a graze's amble (0.03 a frame) */
            x0 = mobs[sb].x;
        }
        caught[c] = mobs[sb].dying;
    }
    px = save; home = KIND_TYPICAL_HOME;
    printf("scold: a bunny ran from the fox %.1f blocks off when a bird scolded it%s, %.1f without the bird%s (the fox came to %.1f)\n", bolt_d[0], caught[0] ? " (caught)" : "", bolt_d[1], caught[1] ? " (caught)" : "", near_d[1]);
    CHECK(bolt_d[0] > 5.0f && bolt_d[0] > bolt_d[1] + 2.0f && !caught[0], "the bird's scold: the bunny runs sooner (%.1f, %.1f without)", bolt_d[0], bolt_d[1]);

    /* ---------- fed ---------- */
    int full = 0;
    for (int o = -2; o < 2; o++) full += !chase(MOB_BUNNY, true, 128, 100, o, 30, true);
    printf("fed: a fed fox let %d of 4 young ones be for 30 s\n", full);
    CHECK(full == 4, "a fed fox rests (%d of 4)", full);

    /* ---------- shy ---------- */
    mobs_clear();
    int f = put(MOB_FOX, px + 3.0f, pz, 128);
    for (int k = 0; k < 3 * TARGET_FPS; k++) step();
    float d = sqrtf((mobs[f].x - px) * (mobs[f].x - px) + (mobs[f].z - pz) * (mobs[f].z - pz));
    printf("shy: a fox 3 blocks from you is %.1f off after 3 s\n", d);
    CHECK(mobs[f].type == MOB_FOX && d >= FOX_SHY - 0.5f, "keeps away from you (%.1f)", d);

    /* ---------- cell ---------- */
    wave_hold = -1;
    mobs_clear();
    f = put(MOB_FOX, px + 3.0f, pz, 128);
    int fx = ffloor(mobs[f].x), fz = ffloor(mobs[f].z), before = wild_hunters(fx, fz), hits = 0;
    while (mobs[f].type == MOB_FOX && !mobs[f].dying && hits < 20) { mob_hit(f, 4, 0, 0); hits++; }
    int after = wild_hunters(fx, fz);
    printf("cell: its hunters %d before, %d after a fox was killed (%d blows)\n", before, after, hits);
    CHECK(after < before, "a fox you kill: fewer hunters in its cell (%d, %d)", before, after);

    /* ---------- come ---------- */
    int dusk = -1;
    for (int t = LK_DAY_LEN / 2; t < LK_DAY_LEN && dusk < 0; t += LK_DAY_LEN / 200) { tod = t; mobs_clear(); step(); if (sky_S >= 2 && sky_S <= 5) dusk = t; }
    int came[2] = {0, 0}, out[2] = {0, 0};
    for (int r = 0; r < 4; r++) {                      /* one dusk with no hunters, three with the usual (one dusk's foxes are few: luck) */
        int h = r > 0;
        wave_hold = h ? 128 : 0;
        tod = dusk; mobs_clear();
        bool was = false;
        for (int k = 0; k < 10 * 60 * TARGET_FPS; k++) {
            step();
            bool is = false;
            for (int i = 0; i < MAX_MOBS; i++) is |= mobs[i].type == MOB_FOX;
            came[h] += is && !was; was = is; out[h] += is;
        }
    }
    printf("come: at dusk (light %d) in 10 minutes, %d foxes where the cells have no hunters, %d in three dusks where the usual (out %d s)\n", sky_S, came[0], came[1], out[1] / TARGET_FPS);
    CHECK(came[0] == 0, "no hunters, no fox (%d)", came[0]);
    CHECK(came[1] >= 2, "the usual: foxes come at dusk (%d in three)", came[1]);
    wave_hold = -1;
    climate_hold(-1, -1);

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
