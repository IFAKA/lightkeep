/*
 * hal_loop.c - the Minecraft-only test (PLAN.md 17.5 items 3 and 4, 17.8 step 1): a player who only farms and stores near home,
 * played through the game's own update and spawn (no forced hunter, no poked cell) for 5 nights over several lands.
 *
 *   rich       a farm plot of 8 ripe crops at the store, one torch at the house (a chest holds nothing here, so it is no food; a
 *              place to store food, a granary or barn, is not built yet: there is no sealed policy)
 *   lean       the same place, 2 crops
 *   light        (runs as rich does since the sieges went, PLAN 19 step 3); wall: cobble one block high round the plot
 *   each night the player tends the plot: an hour at the house (torch), an hour at the store, an hour at the far end of the plot (dark in every
 *   policy), round and round from dusk to dawn. A land is one seed (the same lands for every policy: the runs are paired).
 *
 * measures per night: the first meeting (a hunter watching or following you: TK_HARM 0/1, or director_danger), hunter-hours (hours of the
 * night with a hunter on you), bites (TK_HARM 2; the biter is sent off), and where (house, store, far end) and when (hour after dusk) they fell.
 *
 *   bands    (checked only with --bands; a failure is a finding about the game, not a number to tune)
 *            rich: the median first meeting is on night 1-4, and at least 70% of the lands meet hunters by night 4
 *            lean meets fewer hunters a night than rich
 *            the answers are the decision (replaces "neither side wins over 60%", which asked for a coin flip and so for answers that do
 *            nothing): rich+wall loses a smaller share of its ripe crops (crops a raider ate a night, over the ripe ones at dusk) than rich
 *            in at least 60% of the lands, and the wall's loss is not zero over all lands (boars jump it, but no run here reaches their night: each night starts clean; see jumper())
 *   sanity   (always) every run completes its nights; no creature a cell did not make (only fox, bunny, boar); every bite had a watch and a follow before it
 *   light    rich with the mouths lit, against rich: printed (baseline, no band; a bold hunter, about 200, is not held by light: only under 112)
 *
 * usage: build/loop [--bands] [LANDS]   (default 6 lands, 3 more with cold hunters; exit status 1 on a failure; the last line is PASS or FAIL)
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
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
int hal_audio_want(void) { return 0; }                         /* no sound is made: it takes a third of the time and moves nothing the checks read */

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
/* a band: a failure counts only with --bands (the default run prints the numbers) */
static bool bands;
#define BAND(c, ...) do { if (!(c)) { if (bands) { checks++; fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("band not met (not checked without --bands): "); printf(__VA_ARGS__); printf("\n"); } } else if (bands) checks++; } while (0)

enum { P_RICH, P_LEAN, P_LIGHT, P_WALL, P_DEN, NPOL };
static const char *pname[NPOL] = {"rich", "lean", "rich+light", "rich+wall", "rich+den"};
#define NIGHTS 5
#define NSITE 3

static int hx, hz, gy;                 /* the house; the store is 8 blocks east, the far end 16 */
static uint32_t tod;

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

static float sx_of(int site) { return (float)(hx + 8 * site) + 0.5f; }

static void step(int site) { input_t in = {0}; M.tod = tod; P.x = sx_of(site); P.y = (float)gy; P.z = (float)hz + 0.5f; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.yaw = 0; P.pitch = 0; runner_sim(in); }

typedef struct {
    int met_night;                     /* first night (1..) a hunter was on you, 0 none */
    int hh[NIGHTS], bites[NIGHTS];     /* hunter-hours and bites a night */
    int site_hh[NSITE], site_bite[NSITE], driven[NSITE], hour_bite[24];
    int early, uncaused;               /* bites with no watch+follow before; creature-frames of what no cell makes */
    int foxes, big, harmful;           /* wild hunters that came out, of 25 kg or more, that could take you (window, bold) at some frame */
    int hunters_end, bold_end, food_end;   /* the store's cell after the last night: its hunters (128 the usual), their boldness, your food in it */
    int lit[NSITE];                    /* light at each site at the last night */
    int camps, ate, crop_put;          /* camp nights begun, crops a raider ate (TK_NIGHT 126), ripe crops at the dusks (sum over the nights) */
} run_t;

static int wolf_gene(void) { int best = 0; for (int g = 0; g < 256; g++) if (fabsf(kind_kg(g) - 50.0f) < fabsf(kind_kg(best) - 50.0f)) best = g; return best; }

static int put_crops;

static void put_store(int policy)
{
    int bx = hx + 8, crops = policy == P_LEAN ? 2 : 8;
    dev_crops(bx, hz, gy, crops);                                      /* (dev.c: the same plot ./dev.sh puts beside you) */
    put_crops = crops;
    if (policy == P_WALL)                                              /* a wall one block high round the plot */
        for (int x = bx - 4; x <= bx + 1; x++) for (int z = hz - 3; z <= hz + 3; z++)
            if (x == bx - 4 || x == bx + 1 || z == hz - 3 || z == hz + 3) set_block(x, gy, z, COBBLE);
}

/* PLAN 20 step 4, the jumper: a rabbit walled off the field one night brings the boars the next; a wall one high lets
   one over, a wall two high does not. Returns the bites of night 2 with a boar put 4 blocks outside the wall. */
static int jumper(int seed, int high)
{
    runner_init(); chosen_seed = (uint32_t)seed; start_world(1, MODE_SURVIVAL); toast_clear();
    hx = (ffloor(P.x) & ~31) + 6; hz = (ffloor(P.z) & ~31) + 16; gy = colh_at(ffloor(P.x), ffloor(P.z));
    for (int dz = -9; dz <= 9; dz++) for (int dx = -9; dx <= 18; dx++) { set_block(hx+dx, gy-1, hz+dz, GRASS); for (int y = gy; y < gy+5; y++) set_block(hx+dx, y, hz+dz, AIR); }
    put_store(P_WALL);
    for (int h = 1; h < high; h++) for (int x = hx + 4; x <= hx + 9; x++) for (int z = hz - 3; z <= hz + 3; z++)
        if (x == hx + 4 || x == hx + 9 || z == hz - 3 || z == hz + 3) set_block(x, gy + h, z, COBBLE);
    input_t in = {0};
    int bites = 0;
    for (int n = 0; n < 2; n++) {
        uint32_t t0 = trail_at();
        for (int f = 0; f < 2400; f++) {
            M.tod = (uint32_t)(night_start() + 100 + f); if (n == 1 && f == 0) M.tod = (uint32_t)(night_start() + 100);
            if (f == 0) {
                for (int i = 0; i < MAX_MOBS; i++) mobs[i].type = 0;
                mobs[0] = (mob_t){0}; mobs[0].type = n ? MOB_BOAR : MOB_BUNNY; mobs[0].hp = 10; mobs[0].x = hx + 2.5f; mobs[0].y = (float)gy; mobs[0].z = hz + 0.5f;
            }
            P.x = hx - 7.5f; P.y = (float)gy; P.z = hz + 8.5f; P.vx = P.vy = P.vz = 0; P.hp = 20;
            runner_step(in);
        }
        if (n == 1) for (uint32_t i = t0, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; bites += trail_ev(i, &e) == TK_NIGHT && e.arg == 126; }
        M.tod = LK_DAY_LEN / 4; for (int f = 0; f < 5; f++) runner_step(in);
    }
    return bites;
}

/* a night slept through (night_wake): the open field is bitten, the walled one is not */
static int slept(int policy)
{
    runner_init(); chosen_seed = 1; start_world(1, MODE_SURVIVAL); toast_clear();
    hx = (ffloor(P.x) & ~31) + 6; hz = (ffloor(P.z) & ~31) + 16; gy = colh_at(ffloor(P.x), ffloor(P.z));
    for (int dz = -9; dz <= 9; dz++) for (int dx = -9; dx <= 18; dx++) { set_block(hx+dx, gy-1, hz+dz, GRASS); for (int y = gy; y < gy+5; y++) set_block(hx+dx, y, hz+dz, AIR); }
    put_store(policy);
    P.x = hx - 2.5f; P.y = (float)gy; P.z = hz + 0.5f; M.tod = LK_DAY_LEN / 4;
    uint32_t t0 = trail_at(); int bites = 0;
    night_wake();
    for (uint32_t i = t0, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; bites += trail_ev(i, &e) == TK_NIGHT && e.arg == 126; }
    return bites;
}

/* the first night with nothing built: the wild wheat by the start is found and bitten (PLAN 20) */
static int first_night(int seed)
{
    spawn_plain_only = false;
    runner_init(); chosen_seed = (uint32_t)seed; start_world(1, MODE_SURVIVAL); toast_clear(); spawn_plain_only = true;
    input_t in = {0};
    M.tod = LK_DAY_LEN / 4; for (int f = 0; f < 30; f++) runner_step(in);
    uint32_t t0 = trail_at(); int bites = 0;
    for (int f = 0; f < 2400; f++) { M.tod = (uint32_t)(night_start() - 30 + f); P.hp = 20; runner_step(in); }
    for (uint32_t i = t0, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; bites += trail_ev(i, &e) == TK_NIGHT && e.arg == 126; }
    return bites;
}

/* the third raider: an owl flies over a wall two high and eats dark wheat; lit wheat it leaves */
static int owl(int lit)
{
    runner_init(); chosen_seed = 1; start_world(1, MODE_SURVIVAL); toast_clear();
    hx = (ffloor(P.x) & ~31) + 6; hz = (ffloor(P.z) & ~31) + 16; gy = colh_at(ffloor(P.x), ffloor(P.z));
    for (int dz = -9; dz <= 9; dz++) for (int dx = -9; dx <= 18; dx++) { set_block(hx+dx, gy-1, hz+dz, GRASS); for (int y = gy; y < gy+5; y++) set_block(hx+dx, y, hz+dz, AIR); }
    put_store(P_WALL);
    for (int x = hx + 4; x <= hx + 9; x++) for (int z = hz - 3; z <= hz + 3; z++)
        if (x == hx + 4 || x == hx + 9 || z == hz - 3 || z == hz + 3) set_block(x, gy + 1, z, COBBLE);
    if (lit) set_block(hx + 7, gy, hz, TORCH);
    for (int i = 0; i < MAX_MOBS; i++) mobs[i].type = 0;
    mobs_raid_set(4, NULL);
    input_t in = {0};
    M.tod = LK_DAY_LEN / 4; for (int f = 0; f < 5; f++) runner_step(in);
    uint32_t t0 = trail_at(); int bites = 0;
    for (int f = 0; f < 2400; f++) { M.tod = (uint32_t)(night_start() - 30 + f); P.x = hx - 2.5f; P.y = (float)gy; P.z = hz + 0.5f; P.vx = P.vy = P.vz = 0; P.hp = 20; runner_step(in); }
    for (uint32_t i = t0, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; bites += trail_ev(i, &e) == TK_NIGHT && e.arg == 126; }
    return bites;
}

/* that a wall held is kept: saved, another world played, loaded again (PLAN 20) */
static bool held_kept(void)
{
    runner_init(); chosen_seed = 3; start_world(1, MODE_SURVIVAL); toast_clear();
    mobs_raid_set(2, NULL);
    bool saved = save_world(1);
    start_world(2, MODE_SURVIVAL);
    bool fresh = !mobs_raid_held();
    start_world(1, -1);
    return saved && fresh && mobs_raid_held() == 2;
}

static void play(run_t *r, int policy, int seed, bool wolves)
{
    memset(r, 0, sizeof *r);
    runner_init();
    chosen_seed = (uint32_t)seed;
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    hx = (ffloor(P.x) & ~31) + 6; hz = (ffloor(P.z) & ~31) + 16;       /* a house with the whole plot (24 blocks) inside one cell */
    gy = colh_at(ffloor(P.x), ffloor(P.z));
    for (int dz = -26; dz <= 26; dz++) for (int dx = -8; dx <= 34; dx++) {   /* a cleared, flat field: the plot and the walk round it */
        set_block(hx + dx, gy - 1, hz + dz, GRASS);
        for (int y = gy; y < gy + 5 && y < WH; y++) set_block(hx + dx, y, hz + dz, AIR);
    }
    wave_hold = -1; wild_rest = true;                                  /* the game's own spawn, the cells' own life */
    climate_hold(0, 0);
    set_block(hx + 1, gy, hz, TORCH);                                  /* what a basic player has: a torch at the house */
    trail_begin(1, MODE_SURVIVAL);
    svc_day = 9000 + 31u * (uint32_t)seed % 29; M.day = svc_day; M.tod = LK_DAY_LEN / 3;
    eco_clear();                                                       /* every cell its climate's, at this day */
    for (int f = 0; f < 12; f++) step(0);
    if (wolves) for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) {   /* a cold land's hunters instead: 50 kg, the usual count, the land's boldness */
        int x = hx + 32 * i, z = hz + 32 * j;
        eco_poke_life(x, z, 128, wolf_gene(), eco_count(x, z, EK_GRAZER), eco_bold_usual(x, z));
    }
    if (policy == P_DEN) {                                             /* the cell's cave den cleared before the first night: its one hunter killed, by the call mobs.c's kill() makes */
        int x = hx + 8, z = hz;
        eco_killed(x, z, EK_HUNTER, eco_trait(x, z, EK_HUNTER, hash4(x, z, 0, 99)) & 255);
    }
    int L = LK_DAY_LEN, ns = night_start(), hmax = (L - L / 25 - ns) * 24 / L, hour = L / 24;
    uint32_t day0 = svc_day;                                           /* a day for the moon: each land its own */
    for (int n = 0; n < NIGHTS; n++) {
        svc_day = day0 + (uint32_t)n; M.day = svc_day;
        put_store(policy);
        mobs_clear();
        tod = (uint32_t)(ns - 240);                                     /* a few frames before dusk to settle */
        uint32_t tpre = trail_at();
        for (int f = 0; f < 240; f++, tod++) step(0);
        for (uint32_t i = tpre, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) == TK_NIGHT && e.arg == 127) r->camps++; }   /* (the night begins at dusk) */
        bool fox_before = false, seen_fox[MAX_MOBS] = {false};
        int warned = 0;                                                /* this night: 1 a hunter watched, 2 then followed */
        for (int h = 0; h < hmax; h++) {
            int site = h % NSITE;
            uint32_t t0 = trail_at();
            bool on = false;
            for (int f = 0; f < hour; f++, tod++) {
                step(site);
                int out = 0;
                if (director_danger(&out)) on = true;
                bool fox_now = false;
                for (int i = 0; i < MAX_MOBS; i++) {
                    mob_t *m = &mobs[i];
                    if (m->type == MOB_FOX && !m->pet) {
                        fox_now = true;
                        if (!fox_before) r->foxes++;
                        if (!seen_fox[i] ) {
                            seen_fox[i] = true;
                            float kg = kind_kg(m->gene); int cx = ffloor(m->x), cz = ffloor(m->z);
                            if (kg >= 25.0f) {
                                r->big++;
                                float hu = life_hunger(false, eco_count(cx, cz, EK_GRAZER));
                                if (life_takes(kg, LIFE_PLAYER_KG, life_pack(eco_count(cx, cz, EK_HUNTER)), hu) && life_drive(eco_bold(cx, cz), hu)) r->harmful++;
                            }
                        }
                    } else seen_fox[i] = false;
                    r->uncaused += m->type && m->type != MOB_FOX && m->type != MOB_BUNNY && m->type != MOB_BOAR && !m->pet;
                    if (P.hp < 20 && m->type == MOB_FOX && m->cd == 30) m->type = 0;     /* the biter is beaten off or tires */
                }
                fox_before = fox_now;
            }
            uint32_t t1 = trail_at();
            int bites = 0; bool early = false;
            for (uint32_t i = t0; i < t1; i++) {
                trail_ev_t e = {0};
                if (trail_ev(i, &e) != TK_HARM || (e.arg & 64)) continue;   /* (64: a delver's event, mobs.c DV_TK; this check is the hunters') */
                int st = e.arg & 7;
                if (st == 0) { on = true; if (!warned) warned = 1; }
                if (st == 1) { on = true; if (warned == 1) warned = 2; }
                if (st == 2) { bites++; early |= warned < 2; }
                if (st == 3) { r->driven[site]++; on = true; }
            }
            for (uint32_t i = t0; i < t1; i++) {                     /* the siege's own events: a camp night, a raider that ate */
                trail_ev_t e = {0};
                if (trail_ev(i, &e) != TK_NIGHT) continue;
                if (e.arg == 127) r->camps++;
                if (e.arg == 126) { r->ate++; on = true; }
            }
            r->early += early;
            if (on) { r->hh[n]++; r->site_hh[site]++; if (!r->met_night) r->met_night = n + 1; }
            r->bites[n] += bites; r->site_bite[site] += bites; r->hour_bite[h < 24 ? h : 23] += bites;
        }
        r->crop_put += put_crops;                                      /* (ripe at the dusk: put fresh each day) */
        if (n == NIGHTS - 1) { r->hunters_end = eco_count(hx + 8, hz, EK_HUNTER); r->bold_end = eco_bold(hx + 8, hz); r->food_end = eco_food(hx + 8, hz); }
        if (n == NIGHTS - 1) for (int s = 0; s < NSITE; s++) r->lit[s] = light_at(ffloor(sx_of(s)), gy, hz);
        /* the day: the cells catch up a few days, the player eats (the farm plot gives the day's food) */
        tod = (uint32_t)(L / 3);
        for (int f = 0; f < 12; f++) step(0);
    }
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* one set of lands, every policy: print the numbers, then the bands (checked only with --bands and only for the real lands) */
static void report(const char *label, bool checked, int lands, int seed0, bool wolves)
{
    static run_t R[NPOL][64];
    for (int s = 0; s < lands; s++) for (int p = 0; p < NPOL; p++) play(&R[p][s], p, seed0 + s, wolves);
    int foxes[NPOL] = {0}, big[NPOL] = {0}, harmful[NPOL] = {0}, met_by4[NPOL] = {0}, nights_run[NPOL] = {0}, hh_all[NPOL] = {0}, bites_all[NPOL] = {0}, uncaused = 0, early = 0;
    int site_hh[NPOL][NSITE] = {{0}}, site_bite[NPOL][NSITE] = {{0}}, driven[NPOL][NSITE] = {{0}}, dawn[NPOL] = {0}, dusk[NPOL] = {0};
    printf("== %s: %d lands x %d nights ==\n", label, lands, NIGHTS);
    for (int p = 0; p < NPOL; p++) {
        int mets[64], nm = 0;
        for (int s = 0; s < lands; s++) {
            run_t *r = &R[p][s];
            if (r->met_night && r->met_night <= 4) met_by4[p]++;
            mets[nm++] = r->met_night ? r->met_night : NIGHTS + 1;
            nights_run[p] += NIGHTS;
            for (int n = 0; n < NIGHTS; n++) { hh_all[p] += r->hh[n]; bites_all[p] += r->bites[n]; }
            for (int k = 0; k < NSITE; k++) { site_hh[p][k] += r->site_hh[k]; site_bite[p][k] += r->site_bite[k]; driven[p][k] += r->driven[k]; }
            for (int h = 0; h < 24; h++) { if (h < 5) dusk[p] += r->hour_bite[h]; else dawn[p] += r->hour_bite[h]; }
            foxes[p] += r->foxes; big[p] += r->big; harmful[p] += r->harmful;
            uncaused += r->uncaused; early += r->early;
        }
        qsort(mets, (size_t)nm, sizeof mets[0], cmp_int);
        int med = mets[nm / 2];
        printf("%-10s first meeting: median night %s, %d of %d lands by night 4; hunters out a night %.2f (25 kg or more %.2f, able to take you %.2f); hunter-hours a night %.2f; bites a night %.2f (%d)\n",
               pname[p], med > NIGHTS ? "none" : (med == 1 ? "1" : med == 2 ? "2" : med == 3 ? "3" : med == 4 ? "4" : med == 5 ? "5" : "6"), met_by4[p], lands,
               (double)foxes[p] / nights_run[p], (double)big[p] / nights_run[p], (double)harmful[p] / nights_run[p], (double)hh_all[p] / nights_run[p], (double)bites_all[p] / nights_run[p], bites_all[p]);
        { int he = 0, be = 0, fe = 0; for (int s = 0; s < lands; s++) { he += R[p][s].hunters_end; be += R[p][s].bold_end; fe += R[p][s].food_end; }
          printf("%-10s   the store's cell after night %d (mean): hunters %d (128 the usual), their boldness %d (%d needed), your food %d units\n", "", NIGHTS, he / lands, be / lands, LIFE_ATTACK_BOLD, fe / lands); }
        printf("%-10s   by site (house/store/far end): hunter-hours %d/%d/%d, bites %d/%d/%d, driven off %d/%d/%d; bites in the first 5 hours %d, later %d; light at the sites %d/%d/%d\n",
               "", site_hh[p][0], site_hh[p][1], site_hh[p][2], site_bite[p][0], site_bite[p][1], site_bite[p][2], driven[p][0], driven[p][1], driven[p][2], dusk[p], dawn[p],
               R[p][0].lit[0], R[p][0].lit[1], R[p][0].lit[2]);
    }
    for (int p = 0; p < NPOL; p++) {                             /* the siege's own: nights at the food (no town), what was eaten */
        int camps = 0, ate = 0, crp = 0;
        for (int s = 0; s < lands; s++) { run_t *r = &R[p][s]; camps += r->camps; ate += r->ate; crp += r->crop_put; }
        printf("%-10s at your food (the siege, no town): camp nights %d of %d; crops eaten %d times (%.2f a night), %.0f%% of the %d ripe at the dusks (a bitten crop drops a step and ripens again in minutes)\n",
               pname[p], camps, nights_run[p], ate, (double)ate / nights_run[p], crp ? 100.0 * ate / crp : 0.0, crp);
    }
    { int ar = 0, ad = 0, pr = 0, pd = 0, nr = 0, nd = 0;           /* the den cleared against not, paired by land: what a cleared den does to raids on the farm */
      for (int s = 0; s < lands; s++) { ar += R[P_RICH][s].ate; ad += R[P_DEN][s].ate; pr += R[P_RICH][s].crop_put; pd += R[P_DEN][s].crop_put;
                                        nr += R[P_RICH][s].camps; nd += R[P_DEN][s].camps; }
      printf("den cleared (one hunter of the cell killed before night 1): crops eaten %d -> %d (%.1f%% -> %.1f%% of the ripe), camp nights %d -> %d, hunters in the cell after night %d: ", ar, ad, pr ? 100.0 * ar / pr : 0.0, pd ? 100.0 * ad / pd : 0.0, nr, nd, NIGHTS);
      int hr = 0, hd = 0; for (int s = 0; s < lands; s++) { hr += R[P_RICH][s].hunters_end; hd += R[P_DEN][s].hunters_end; }
      printf("%d -> %d (128 the usual)\n", hr / lands, hd / lands); }
    CHECK(uncaused == 0, "%s: %d creature-frames of a kind no cell makes (a Gloom)", label, uncaused);
    CHECK(early == 0, "%s: %d hours had a bite with no watch and follow earlier that night", label, early);

    int rich_ate = 0, lean_ate = 0;
    for (int i = 0; i < lands; i++) { rich_ate += R[P_RICH][i].ate; lean_ate += R[P_LEAN][i].ate; }
    int wall_ate = 0;
    for (int i = 0; i < lands; i++) wall_ate += R[P_WALL][i].ate;
    CHECK(wall_ate < rich_ate, "%s the wall (PLAN 20 step 2): it loses %d crops, the open farm %d (fewer behind a wall)", label, wall_ate, rich_ate);
    CHECK(lean_ate > 0 && rich_ate > lean_ate, "%s raiders (PLAN 20 step 1): a rich farm loses %d crops, a lean one %d (more on the rich, and not zero)", label, rich_ate, lean_ate);
    /* the answers: rich+wall against rich, paired by land: the share of the ripe crops a raider ate */
    int wall_better = 0, wall_lost = 0, rich_lost = 0;
    for (int s = 0; s < lands; s++) {
        run_t *rr = &R[P_RICH][s], *rw = &R[P_WALL][s];
        double sr = rr->crop_put ? (double)rr->ate / rr->crop_put : 0, sw = rw->crop_put ? (double)rw->ate / rw->crop_put : 0;
        wall_better += sw < sr; wall_lost += rw->ate; rich_lost += rr->ate;
    }
    { int low = 0, two = 0;
      for (int s = 1; s <= 6; s++) { low += jumper(s, 1); two += jumper(s, 2); }
      printf("jumper: a boar bit %d crops over a wall one high, %d over two high (6 lands)\n", low, two);
      CHECK(low > 0 && two == 0, "%s the jumper (PLAN 20 step 4): 6 lands, a boar bit %d crops over a wall one high, %d over two high (some, and none)", label, low, two); }
    { int open = slept(P_RICH), shut = slept(P_WALL);
      printf("slept: the open field lost %d, the walled one %d\n", open, shut);
      CHECK(open > 0 && shut == 0, "%s a slept night: the open field lost %d crops (some), the walled one %d (none)", label, open, shut); }
    { int got = 0; for (int s = 1; s <= 10; s++) got += first_night(s) > 0;
      printf("first night, nothing built: the wild wheat by the start was bitten in %d of 10 lands\n", got);
      CHECK(got >= 7, "%s first night: the wild wheat was bitten in %d of 10 lands (at least 7)", label, got); }
    { int dark = owl(0), bright = owl(1);
      printf("owl: over a wall two high it bit %d dark crops and %d lit ones\n", dark, bright);
      CHECK(dark > 0 && bright == 0, "%s the owl flies over the wall: %d bites in the dark, %d with a torch (some, and none)", label, dark, bright); }
    CHECK(held_kept(), "%s that a wall held is saved and loaded, and a new world starts without it", label);
    printf("outcome (crops a raider ate, a share of the ripe at the dusks): rich+wall loses a smaller share than rich in %d of %d lands (%d crops against %d)\n", wall_better, lands, wall_lost, rich_lost);

    int mets[64], nm = 0;
    for (int s = 0; s < lands; s++) mets[nm++] = R[P_RICH][s].met_night ? R[P_RICH][s].met_night : NIGHTS + 1;
    qsort(mets, (size_t)nm, sizeof mets[0], cmp_int);
    int med = mets[nm / 2];
    bool b1 = med >= 1 && med <= 4, b2 = met_by4[P_RICH] * 100 >= 70 * lands, b3 = hh_all[P_LEAN] < hh_all[P_RICH], b4 = wall_better * 100 >= 60 * lands && wall_lost > 0;
    printf("bands%s: rich median first meeting night 1-4: %s (night %d; %d = none in %d); 70%% of lands meet by night 4: %s (%d of %d); lean meets fewer hunter-hours: %s (%.2f against %.2f a night); a wall loses a smaller share in 60%% of lands and not zero: %s (%d of %d lands, %d crops lost behind walls)\n",
           checked ? "" : " (not checked here)", b1 ? "ok" : "NOT MET", med, NIGHTS + 1, NIGHTS, b2 ? "ok" : "NOT MET", met_by4[P_RICH], lands, b3 ? "ok" : "NOT MET",
           (double)hh_all[P_LEAN] / nights_run[P_LEAN], (double)hh_all[P_RICH] / nights_run[P_RICH], b4 ? "ok" : "NOT MET", wall_better, lands, wall_lost);
    if (checked && bands) {
        CHECK(b1, "%s rich: median first meeting is night %d (band 1-4)", label, med);
        CHECK(b2, "%s rich: %d of %d lands met hunters by night 4 (band 70%%)", label, met_by4[P_RICH], lands);
        CHECK(b3, "%s lean meets %.2f hunter-hours a night, rich %.2f (lean should meet fewer)", label, (double)hh_all[P_LEAN] / nights_run[P_LEAN], (double)hh_all[P_RICH] / nights_run[P_RICH]);
        CHECK(b4, "%s the wall is not a decision: it loses a smaller share in %d of %d lands, %d crops lost behind walls (band 60%% and not zero)", label, wall_better, lands, wall_lost);
    }
    printf("light at the mouths (baseline, no band): rich -> rich+light: bites %d -> %d (house %d -> %d, store %d -> %d, far end %d -> %d); hunter-hours %d -> %d; driven off %d -> %d\n",
           bites_all[P_RICH], bites_all[P_LIGHT], site_bite[P_RICH][0], site_bite[P_LIGHT][0], site_bite[P_RICH][1], site_bite[P_LIGHT][1], site_bite[P_RICH][2], site_bite[P_LIGHT][2],
           hh_all[P_RICH], hh_all[P_LIGHT], driven[P_RICH][0] + driven[P_RICH][1] + driven[P_RICH][2], driven[P_LIGHT][0] + driven[P_LIGHT][1] + driven[P_LIGHT][2]);
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* no wild wheat but in first_night: the farm alone is measured */
    int lands = 6;
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--bands")) bands = true; else lands = atoi(argv[i]); }
    if (lands < 2) lands = 2;
    if (lands > 64) lands = 64;
    uint32_t t0 = hal_time_us();
    report("today's lands round the spawn (the real test)", true, lands, 100, false);
    report("the same houses with a cold land's hunters (50 kg, the usual count): what the machinery does when a hunter can take you", false, (lands + 1) / 2, 100, true);
    printf("%d runs in %.1f s; %d checks, %d failed\n", NPOL * (lands + (lands + 1) / 2), (hal_time_us() - t0) / 1e6, checks, fails);
    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
