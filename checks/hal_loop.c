/*
 * hal_loop.c - the Minecraft-only test (PLAN.md 17.5 items 3 and 4, 17.8 step 1): a player who only farms and stores near home,
 * played through the game's own update and spawn (no forced hunter, no poked cell) for 5 nights over several lands.
 *
 *   rich       a farm plot of 8 ripe crops and open chests at the store (2 at first, one more each day, 8 at most), one torch at the house
 *   lean       the same place, 2 crops and no chest
 *   light      rich with two torches at the store
 *   each night the player tends the plot: an hour at the house (torch), an hour at the store, an hour at the far end of the plot (dark in every
 *   policy), round and round from dusk to dawn. A land is one seed (the same lands for every policy: the runs are paired).
 *
 * measures per night: the first meeting (a hunter watching or following you: TK_HARM 0/1, or director_danger), hunter-hours (hours of the
 * night with a hunter on you), bites (TK_HARM 2; the biter is sent off), and where (house, store, far end) and when (hour after dusk) they fell.
 *
 *   bands    (checked only with --bands; a failure is a finding about the game, not a number to tune)
 *            rich: the median first meeting is on night 1-4, and at least 70% of the lands meet hunters by night 4
 *            lean meets fewer hunters a night than rich
 *            lean against rich, paired by land: the outcome (food kept in chests, one chest-full of 8 units a point, up to 3 points, minus a point a
 *            bite) is won by neither side in over 60% of the pairs (ties split)
 *   sanity   (always) every run completes its nights; no creature a cell did not make (only fox, bunny, boar); every bite had a watch and a follow before it
 *   light    rich with the store lit, against rich: printed (baseline, no band): bites and hunter-hours at the store and at the far end, driven off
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
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
int hal_audio_want(void) { return 0; }                         /* no sound is made: it takes a third of the time and moves nothing the checks read */

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
/* a band: a failure counts only with --bands (the default run prints the numbers) */
static bool bands;
#define BAND(c, ...) do { if (!(c)) { if (bands) { checks++; fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("band not met (not checked without --bands): "); printf(__VA_ARGS__); printf("\n"); } } else if (bands) checks++; } while (0)

enum { P_RICH, P_LEAN, P_LIGHT, NPOL };
static const char *pname[NPOL] = {"rich", "lean", "rich+light"};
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
    int early, uncaused, kept;         /* bites with no watch+follow before; creature-frames of what no cell makes; chests' food at the end (units) */
    int foxes, big, harmful;           /* wild hunters that came out, of 25 kg or more, that could take you (window, bold) at some frame */
    int hunters_end, bold_end, food_end;   /* the store's cell after the last night: its hunters (128 the usual), their boldness, your food in it */
    int lit[NSITE];                    /* light at each site at the last night */
    int camps, ate, ate_chest, chest_dawn, chest_put, crop_lost, crop_put;   /* camp nights begun, food blocks a raider ate (TK_NIGHT 126), chests standing at the dawns and chests put (sums over the nights), ripe crops lost and put */
} run_t;

static int wolf_gene(void) { int best = 0; for (int g = 0; g < 256; g++) if (fabsf(kind_kg(g) - 50.0f) < fabsf(kind_kg(best) - 50.0f)) best = g; return best; }

static int put_chests, put_crops;

static void put_store(int policy, int day)
{
    int bx = hx + 8;
    int chests = policy == P_LEAN ? 0 : 2 + day < 8 ? 2 + day : 8, crops = policy == P_LEAN ? 2 : 8;
    for (int i = 0; i < crops; i++) { int x = bx - 3 + i % 4, z = hz - 2 + i / 4 * 4; set_block(x, gy - 1, z, FARMLAND); set_block(x, gy, z, CROP2); }
    for (int i = 0; i < chests; i++) set_block(bx + 2 + i % 4, gy, hz - 2 + i / 4 * 2, CHEST_OPEN);
    if (policy == P_LIGHT) { set_block(bx + 1, gy, hz + 1, TORCH); set_block(bx - 1, gy, hz + 1, TORCH); }
    put_chests = chests; put_crops = crops;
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
    int L = LK_DAY_LEN, ns = night_start(), hmax = (L - L / 25 - ns) * 24 / L, hour = L / 24;
    uint32_t day0 = svc_day;                                           /* a day for the moon: each land its own */
    for (int n = 0; n < NIGHTS; n++) {
        svc_day = day0 + (uint32_t)n; M.day = svc_day;
        put_store(policy, n);
        mobs_clear();
        tod = (uint32_t)(ns - 240);                                     /* a few frames before dusk to settle */
        uint32_t tpre = trail_at();
        for (int f = 0; f < 240; f++, tod++) step(0);
        for (uint32_t i = tpre, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) == TK_NIGHT && e.arg == 127) r->camps++; }   /* (the night begins at dusk) */
        bool fox_before = false, seen_fox[MAX_MOBS] = {false};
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
                                float hu = life_hunger(false, eco_count(cx, cz, EK_GRAZER), moon_phase());
                                if (life_takes(kg, LIFE_PLAYER_KG, life_pack(eco_count(cx, cz, EK_HUNTER)), hu) && life_drive(eco_bold(cx, cz), hu)) r->harmful++;
                            }
                        }
                    } else seen_fox[i] = false;
                    if (m->type && !m->pet && (m->pad3 & DKR_ON)) on = true;     /* a raider out for your food: a hunter on you, in the siege's own word */
                    r->uncaused += m->type && m->type != MOB_FOX && m->type != MOB_BUNNY && m->type != MOB_BOAR && !m->pet;
                    if (P.hp < 20 && m->type == MOB_FOX && m->cd == 30) m->type = 0;     /* the biter is beaten off or tires */
                }
                fox_before = fox_now;
            }
            uint32_t t1 = trail_at();
            int sw = -1, sf = -1, sb = -1, bites = 0;
            for (uint32_t i = t0; i < t1; i++) {
                trail_ev_t e = {0};
                if (trail_ev(i, &e) != TK_HARM) continue;
                int st = e.arg & 7;
                if (st == 0) { on = true; if (sw < 0) sw = (int)(i - t0); }
                if (st == 1) { on = true; if (sf < 0) sf = (int)(i - t0); }
                if (st == 2) { bites++; if (sb < 0) sb = (int)(i - t0); }
                if (st == 3) { r->driven[site]++; on = true; }
            }
            for (uint32_t i = t0; i < t1; i++) {                     /* the siege's own events: a camp night, a raider that ate */
                trail_ev_t e = {0};
                if (trail_ev(i, &e) != TK_NIGHT) continue;
                if (e.arg == 127) r->camps++;
                if (e.arg == 126 || e.arg == 125) { r->ate++; r->ate_chest += e.arg == 125; on = true; }
            }
            if (sb >= 0 && !(sw >= 0 && sf >= 0 && sw < sf && sf < sb)) r->early++;
            if (on) { r->hh[n]++; r->site_hh[site]++; if (!r->met_night) r->met_night = n + 1; }
            r->bites[n] += bites; r->site_bite[site] += bites; r->hour_bite[h < 24 ? h : 23] += bites;
        }
        { int ch = 0, cr = 0;                                           /* what stands at the dawn */
          for (int dz = -4; dz <= 4; dz++) for (int dx = 4; dx <= 16; dx++) { int b = get(hx + dx, gy, hz + dz); ch += b == CHEST_OPEN; cr += b == CROP2; }
          r->chest_dawn += ch; r->chest_put += put_chests; r->crop_lost += put_crops - cr; r->crop_put += put_crops; }
        if (n == NIGHTS - 1) { r->hunters_end = eco_count(hx + 8, hz, EK_HUNTER); r->bold_end = eco_bold(hx + 8, hz); r->food_end = eco_food(hx + 8, hz); }
        if (n == NIGHTS - 1) for (int s = 0; s < NSITE; s++) r->lit[s] = light_at(ffloor(sx_of(s)), gy, hz);
        /* the day: the cells catch up a few days, the player eats (the farm plot gives the day's food) */
        siege_dawn();                                                   /* (the game's clock wrap does this at sunrise; the test sets the clock itself) */
        tod = (uint32_t)(L / 3);
        for (int f = 0; f < 12; f++) step(0);
    }
    int chests = 0;
    for (int dz = -4; dz <= 4; dz++) for (int dx = 8; dx <= 16; dx++) chests += get(hx + dx, gy, hz + dz) == CHEST_OPEN;
    r->kept = r->chest_dawn * 8 / NIGHTS;                              /* the chests standing at a dawn, on average over the nights (units) */
    (void)chests;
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
        int camps = 0, ate = 0, ac = 0, cd = 0, cp = 0, cl = 0, crp = 0;
        for (int s = 0; s < lands; s++) { run_t *r = &R[p][s]; camps += r->camps; ate += r->ate; ac += r->ate_chest; cd += r->chest_dawn; cp += r->chest_put; cl += r->crop_lost; crp += r->crop_put; }
        printf("%-10s at your food (the siege, no town): camp nights %d of %d; food eaten %d times (%.2f a night: %d ripe crops, %d chests knocked over); chests standing at the dawns %d of %d put; ripe crops still ripe at the dawns %d of %d (they regrow in minutes)\n",
               pname[p], camps, nights_run[p], ate, (double)ate / nights_run[p], ate - ac, ac, cd, cp, crp - cl, crp);
    }
    CHECK(uncaused == 0, "%s: %d creature-frames of a kind no cell makes (a Gloom)", label, uncaused);
    CHECK(early == 0, "%s: %d bites came with no watch and follow before them", label, early);

    /* lean against rich, paired by land: points = chests of food kept (up to 3) minus bites */
    double wins_lean = 0, wins_rich = 0;
    int kept_rich = 0, unhurt[2] = {0, 0};
    for (int s = 0; s < lands; s++) {
        int bl = 0, br = 0;
        for (int n = 0; n < NIGHTS; n++) { bl += R[P_LEAN][s].bites[n]; br += R[P_RICH][s].bites[n]; unhurt[0] += R[P_RICH][s].bites[n] == 0; unhurt[1] += R[P_LEAN][s].bites[n] == 0; }
        int fr = R[P_RICH][s].kept / 8; if (fr > 3) fr = 3;
        int pl = -bl, pr = fr - br;
        kept_rich += R[P_RICH][s].kept;
        if (pl > pr) wins_lean += 1; else if (pr > pl) wins_rich += 1; else { wins_lean += 0.5; wins_rich += 0.5; }
    }
    double top = (wins_lean > wins_rich ? wins_lean : wins_rich) / lands;
    printf("outcome (chests standing at the dawns, 8 units a point, 3 at most, minus a point a bite): rich keeps %d units a land; lean wins %.1f of %d pairs, rich %.1f (better side %.0f%%); nights unhurt: rich %d of %d, lean %d of %d\n",
           kept_rich / lands, wins_lean, lands, wins_rich, top * 100, unhurt[0], nights_run[P_RICH], unhurt[1], nights_run[P_LEAN]);

    int mets[64], nm = 0;
    for (int s = 0; s < lands; s++) mets[nm++] = R[P_RICH][s].met_night ? R[P_RICH][s].met_night : NIGHTS + 1;
    qsort(mets, (size_t)nm, sizeof mets[0], cmp_int);
    int med = mets[nm / 2];
    bool b1 = med >= 1 && med <= 4, b2 = met_by4[P_RICH] * 100 >= 70 * lands, b3 = hh_all[P_LEAN] < hh_all[P_RICH], b4 = top <= 0.60;
    printf("bands%s: rich median first meeting night 1-4: %s (night %d; %d = none in %d); 70%% of lands meet by night 4: %s (%d of %d); lean meets fewer hunter-hours: %s (%.2f against %.2f a night); neither side over 60%%: %s (%.0f%%)\n",
           checked ? "" : " (not checked here)", b1 ? "ok" : "NOT MET", med, NIGHTS + 1, NIGHTS, b2 ? "ok" : "NOT MET", met_by4[P_RICH], lands, b3 ? "ok" : "NOT MET",
           (double)hh_all[P_LEAN] / nights_run[P_LEAN], (double)hh_all[P_RICH] / nights_run[P_RICH], b4 ? "ok" : "NOT MET", top * 100);
    if (checked && bands) {
        CHECK(b1, "%s rich: median first meeting is night %d (band 1-4)", label, med);
        CHECK(b2, "%s rich: %d of %d lands met hunters by night 4 (band 70%%)", label, met_by4[P_RICH], lands);
        CHECK(b3, "%s lean meets %.2f hunter-hours a night, rich %.2f (lean should meet fewer)", label, (double)hh_all[P_LEAN] / nights_run[P_LEAN], (double)hh_all[P_RICH] / nights_run[P_RICH]);
        CHECK(b4, "%s storing is not a decision: the better side wins %.0f%% of the pairs (band 60%%)", label, top * 100);
    }
    printf("light at the store (baseline, no band): rich -> rich+light: bites %d -> %d (house %d -> %d, store %d -> %d, far end %d -> %d); hunter-hours %d -> %d; driven off %d -> %d\n",
           bites_all[P_RICH], bites_all[P_LIGHT], site_bite[P_RICH][0], site_bite[P_LIGHT][0], site_bite[P_RICH][1], site_bite[P_LIGHT][1], site_bite[P_RICH][2], site_bite[P_LIGHT][2],
           hh_all[P_RICH], hh_all[P_LIGHT], driven[P_RICH][0] + driven[P_RICH][1] + driven[P_RICH][2], driven[P_LIGHT][0] + driven[P_LIGHT][1] + driven[P_LIGHT][2]);
}

int main(int argc, char **argv)
{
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
