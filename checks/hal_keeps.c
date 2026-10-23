/*
 * hal_keeps.c - the paper test of milestone 10's keeps (HISTORY.md), before any game code:
 * real sites from the world generation, a model economy, and two players.
 *
 * A site is a point with the land within KR blocks around it, sampled on a lattice every LAT
 * blocks (the same lattice for every site, so overlapping land is counted once, exactly). Per
 * lattice cell, from gen_column: wood (logs), stone (cave openings below the surface, plus what
 * any dig gives), ore (coal and iron) and farmland (grass, 4x with water within 3). Home, at the spawn, is keep 0, with no kind.
 *
 * The economy, in hours of model play. Each keep's land yields to it (linear in the land, so a
 * median site gives K per hour): wood, stone and ore by the player's work, gathered one after the
 * other; crops grow on their own but are planted and cut by hand (HARVEST). Founding needs the cost,
 * the walk to the site from the nearest keep (keeps are travel hubs), and BUILD_H. Costs rise with the tier.
 *
 * The night (re-derived 2026-10-23: the Gloom is gone). The first model's night killed the player at DEATH_RATE
 * per hour outside a WATCH's light and halved night work (NIGHT_EFF). Today's night is the land's hunters coming
 * to FOOD (siege.c): work at night is not deadly (build/loop: bites on the player 0 in every land, even with
 * 50 kg cold-land hunters, 0.73 a night able to take you and none doing it; build/dark likewise), so night work
 * is as good as day work and DEATH_RATE is gone. What the night costs is crops. Every town is raided, the one the
 * player is at and, in the night it plays away, each other (siege.c guards_dusk: the same draw and mouth tests on its
 * ways as last read, 2 from the store, wheat first), so each town's crops are cut by its own raid. A raided night
 * eats RAID_OPEN = 57% of the ripe crops of an unguarded field (build/loop --bands, rich, 6 lands x 5 nights: 136 of
 * 240) and RAID_WALL = 8% behind a wall (20 of 240; 3 across and 2 high at each of the 8 mouths, 48 blocks, WALL_H hours
 * of the player's, paid at each keep founded).
 * That was a rich field (F_RICH = 160 food units); a smaller town draws fewer hunters, life_raid_share(F) = F/(F+8)
 * against the rich one's. The ripe crops are a third of the day's growing (crops regrow in minutes), so a town loses
 * NIGHT_FRAC x its loss of its crop income. But those two rates are build/loop's small spawn lands (2-17 kg); each site
 * reads its own land's hunters from the game's functions (land_hunters: dark_pack_at, eco_trait, kind_kg, dark_bold): the
 * share `big` heavy enough to break a wall (DK_BREAK_KG, 40 kg) goes through at RAID_OPEN, the rest at RAID_WALL. A WATCH
 * town's own lights (siege.c light_bold_of: DK_DOG_BOLD = 160, not its neighbours') hold the share `wcut` of the hunters that
 * come with a boldness under 160, whatever their mass (build/dark: lights at every way, a fed cell 4.00 of 5 bites, a shy one 1.00).
 * So a watch is for lands whose hunters a wall does not hold; in a land of foxes a wall is enough. That is the world's truth,
 * not a balance choice, so WATCH's effect band is held only where the chosen site has wall-breakers (big >= BREAK_MIN, 10%);
 * over all lands it is printed, not banded. A light alone (112) does nothing (build/loop: rich+light 55% against 57%). Dogs are
 * no kind here.
 *
 * Winter (2026-10-23): the game's fields give no crop on a day the soil is frozen (keeps.c keep_land_yield), so each site
 * has its frozen share of the year fw (climate_at over YEAR_D days against soil_frozen's line), its crop land counts only
 * (1 - fw), and in its frozen nights a hunter through takes life_intake(kg, hunger) wheat from the store (Kleiber's
 * kg^0.75): through a wall only a heavy one, through a WATCH's lights only a bold one that is heavy. The model has no
 * store and no upkeep, only the crop currency the keeps are founded with, so that loss is taken from it, as an hourly
 * rate (a model crop unit is 20 wheat, a game day 1/5 hour). It matters only to a kind that costs crops (GRANARY, ROAD);
 * a WATCH costs stone and ore, so its winter saving shows in the income, not in what it is founded with.
 *
 * The kinds (HISTORY.md, milestone 10): WATCH (its own lights hold the bolder hunters;
 * costs stone, ore), GRANARY (crops 2x in its land, planted and cut by the keep; wood, crops), MINE (ore and stone 2x in its land; wood, ore),
 * ROAD (every later keep within 64 blocks costs 25% less; stone, crops).
 *
 * What the first versions taught (2026-10-20): with the player's work alone (diminishing returns,
 * the square root of the land) the best kind was nearly the same everywhere (one kind best in
 * 90% of situations, flipping to another with a 25% price change): the choice had a dominant
 * answer. With each land yielding to its keep, the site decides which kind pays. Then, priced so
 * each kind is picked a quarter of the time, WATCH and GRANARY were still picked as often with
 * their effects off (for their cost mix, not their effect): a WATCH lighting only its own land
 * lost to working anywhere at night, and crops doubling did not matter while the hand work was
 * the bottleneck. Hence a WATCH lights 96 blocks, and a GRANARY plants and cuts its own crops.
 * Then the skill gap came out wider than the player's 80/50 (about 90/30) at every tier and price:
 * the skill is investing for later keeps, so even showing each choice's hours to found (SHOWN=1)
 * does not narrow it (the soonest is the casual answer). Showing the payback would hand over the
 * answer (an obvious best). So the game shows the inputs, the gap stays, and the bands say so.
 * The intuitive player glances at the biggest numbers of the nearest three (GLANCE=0: nearest). Once a town of its own has a
 * hungry share (it has seen a cold hearth) the glance weighs wheat net of the winter and the people's table (SIGN=0: never).
 *
 * The players see the same numbers the game would show (site numbers, costs, bag, income,
 * danger), and nothing else:
 *   planner:   every (site, kind) pair on offer, each followed to 10 keeps by the greedy rule;
 *              picks the one that ends soonest
 *   intuitive: greedy, nearest, first-listed: the nearest site, the kind that is founded soonest
 * Play has noise (each stretch 0.8-1.25x, deaths drawn): the plan is made on expected values.
 *
 * usage: build/balance --keeps [seeds=100] [-v] [--fit]: --fit prices the kinds and scales the costs first
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../games/lightkeep/lightkeep.h"

enum { R_WOOD, R_STONE, R_ORE, R_CROP, NR };   /* (the same as lightkeep.h's KR_ and KD_: the game's keeps.c) */

static const char *const kd_name[NKD] = {"WATCH", "GRANARY", "MINE", "ROAD"};

#define KR        24          /* a keep's land: blocks around it */
#define LAT       2           /* the lattice the land is sampled on */
#define NSITE     64          /* sites per world, home first */
#define MAXCELL   (NSITE * 480)
#define NOFFER    8           /* sites on offer at each decision */
#define REACH     200         /* a site is on offer within this of a keep */
#define GOAL      10          /* keeps to found */
#define HOURS     15.0        /* within this */

/* the economy (hours) */
static double K[NR]     = {1.0, 1.0, 1.0, 1.0};               /* income at a median site, per hour */
static const bool labour[NR] = {true, true, true, false};
static double COST[NKD][NR] = {                                /* tier 0, in hours of a median site; each resource in two kinds */
    /* WATCH   */ {0, 0.5, 0.5, 0},
    /* GRANARY */ {0.5, 0, 0, 0.5},
    /* MINE    */ {0.5, 0, 0.5, 0},
    /* ROAD    */ {0, 0.5, 0, 0.5},
};
static double PRICE[NKD] = {0.78, 1.59, 1.49, 0.54};          /* each kind's cost, all of it (build/balance --keeps --fit, averaged over its two-cycle: the game's keeps.c PRICE) */
static double SCALE     = 1.884;     /* every cost (--fit: the planner's 80th percentile and the intuitive's median about 15 h; hand-damped, the fit alternates two answers) */
static double BONUS     = 2;        /* what a GRANARY or MINE makes of its land's crops, ore and stone */
static double RAID_WALL = 0.08;     /* and behind a wall at each mouth (the same run) */
static double RAID_OPEN = 0.57;     /* the share of the ripe crops a raided night eats of an unwalled rich field (build/loop --bands, 136 of 240) */
static double BREAK_MIN = 0.10;     /* a land has wall-breakers when this share of its hunters weigh DK_BREAK_KG or more */
static double F_RICH    = 160;      /* food units of build/loop's rich field (40 ripe crops of 4): where RAID_WALL was measured */
static double NIGHT_FRAC = 1.0 / 3; /* the ripe crops at dusk, as a share of a day's growing */
static double WALL_H    = 0.1;      /* hours to quarry and set a wall of 48 blocks at a new town (about 7 s a block) */
static double HARVEST   = 0.5;      /* hours of hand work per hour of a median site's crops */
static double FIRST     = 1.0;      /* the first keep's cost factor (a pricing knob, fitted by hal/keeps_fit_tier.sh with the tier power; FIRST=x holds it) */
static double TIER      = 1.0;      /* the tier's power: costs rise as (keeps + 1)^TIER; fitted by scan (hal/keeps_fit_tier.sh, TIER=x holds it while --fit fits prices and scale) */
static double BUILD_H   = 0.15;
static double WALK      = 6000;     /* blocks per hour (100 a minute, laden) */
static double FLOOR     = 0.3;      /* income with no land for it: the walk to find some */

typedef struct { int16_t x, z; uint8_t r[NR]; uint64_t cover; } cell_t;   /* cover: the sites whose land holds it */
typedef struct { int x, z, c0, nc; float big, wcut; int pack; float fw, take_wall, take_watch; } site_t;   /* big: share of the land's hunters that break a wall; wcut: share of the coming ones a WATCH's lights hold;
    fw: the share of the year its soil is frozen; take_*: wheat a hunter-night takes through a wall (and through a WATCH's lights too) from the store */

static site_t site[NSITE];
static cell_t cell[MAXCELL];
static int nsite, ncell;
static int offer_order[NSITE];       /* the order sites are found in (exploring), per world */
static double med[NR];               /* the median site's land, over the prepass */

typedef struct {
    uint64_t used;                   /* sites founded (home included) */
    int n;                           /* keeps founded (home not counted) */
    double t, stock[NR];
    double land[NR];                 /* weighted by the kinds (GRANARY's crops, MINE's ore, stone) */
    double gcrop;                    /* of it, the crops in a GRANARY's land (planted and cut by the keep) */
    int nk;                          /* keeps in kl, home first */
    int8_t ksite[GOAL + 1], kkind[GOAL + 1];
    float kl[GOAL + 1][NR];          /* each keep's land */
    uint64_t roads;                  /* ROAD keeps */
    int kinds[NKD];
} state_t;

static uint32_t rs = 1;
static double frand(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (rs >> 8) / 16777216.0; }

/* ---------- sites from the world ---------- */
static void cell_read(int x, int z, uint8_t *r)
{
    uint8_t c[WH];
    gen_column(x, z, c);
    int h = height_at(x, z), wood = 0, cave = 0, ore = 0;
    for (int y = 1; y < WH; y++) {
        int b = c[y];
        if (b == LOG || b == LOG_X || b == LOG_Z) wood++;
        else if (y < h - 3 && b == AIR) cave++;
        else if (b == cell_of(COAL_ORE) || b == cell_of(IRON_ORE)) ore++;
    }
    bool grass = h < WH && c[h] == GRASS;
    bool wet = height_at(x + 3, z) < SEA || height_at(x - 3, z) < SEA || height_at(x, z + 3) < SEA || height_at(x, z - 3) < SEA;
    r[R_WOOD] = (uint8_t)(wood > 255 ? 255 : wood);
    r[R_STONE] = (uint8_t)(h > SEA ? (cave > 40 ? 40 : cave) + 2 : 0);
    r[R_ORE] = (uint8_t)(ore > 255 ? 255 : ore);
    r[R_CROP] = (uint8_t)(grass ? wet ? 4 : 1 : 0);          /* dry grass farms too, by the bucket */
}

/* the site's land's hunters, from the game's own functions (siege.c: shares(), dark_bold, dark_comes): the share heavy enough to
   break a wall (DK_BREAK_KG; 16 draws of the cell's traits as siege.c does), and of the pack that comes the share under a
   WATCH's lights (DK_DOG_BOLD) */
static void land_hunters(site_t *s)
{
    int b = 0, pack = dark_pack_at(s->x, s->z), cb = eco_bold_usual(s->x, s->z), come = 0, held = 0;
    for (int i = 0; i < 16; i++) b += kind_kg(eco_trait(s->x, s->z, EK_HUNTER, hash4(s->x, s->z, i, 63)) & 255) >= DK_BREAK_KG;
    for (int ph = 0; ph < 1024; ph += 256) {                  /* the hunger of the month's four quarters */
        float hu = life_hunger(false, eco_count(s->x, s->z, EK_GRAZER), ph);
        for (int i = 0; i < pack; i++) {
            int bo = dark_bold(cb, hu, i, pack);
            if (!dark_comes(bo, 1)) continue;
            come++;
            held += bo < DK_DOG_BOLD;
        }
    }
    s->big = b / 16.0f, s->pack = pack;
    s->wcut = come ? (float)held / come : 0;
    /* a winter night's take from the store: each hunter that comes, as one of the cell's 16 kinds (its mass), through a wall
       (only a heavy one) or through a wall and a WATCH's lights, at the phase's hunger: life_intake wheat (siege.c) */
    double tw = 0, tl = 0;
    for (int ph = 0; ph < 1024; ph += 256) {
        float hu = life_hunger(false, eco_count(s->x, s->z, EK_GRAZER), ph);
        for (int i = 0; i < pack; i++) {
            int bo = dark_bold(cb, hu, i, pack);
            if (!dark_comes(bo, 1)) continue;
            for (int j = 0; j < 16; j++) {
                float kg = kind_kg(eco_trait(s->x, s->z, EK_HUNTER, hash4(s->x, s->z, j, 63)) & 255);
                dark_raider_t r = { kg, (uint8_t)bo, 0 };
                int take = life_intake(kg, hu);
                tw += dark_pass(&r, DEF_WALL, DK_LIGHT_BOLD) * take / 16.0;
                tl += dark_pass(&r, DEF_WALL | DEF_LIGHT, DK_DOG_BOLD) * take / 16.0;
            }
        }
    }
    s->take_wall = (float)(tw / 4), s->take_watch = (float)(tl / 4);
}

/* the share of the year the site's soil is frozen (world.c soil_frozen over the world's YEAR_D days: climate.c climate_season) */
static float frozen_share(int x, int z)
{
    clim_t c = climate_at(x, z);
    int n = 0;
    for (int d = 0; d < YEAR_D; d++) {
        int season = (int)(256 * cos(((double)d + 0.5 - WARMEST) * (2 * 3.14159265358979 / YEAR_D)));
        n += c.t + c.a * season / 256 < T_FREEZE - 3 * DEG;
    }
    return (float)n / YEAR_D;
}

static void site_add(int x, int z)
{
    x = x / LAT * LAT, z = z / LAT * LAT;
    site_t *s = &site[nsite];
    s->x = x, s->z = z, s->c0 = ncell;
    for (int dz = -KR; dz <= KR; dz += LAT)
        for (int dx = -KR; dx <= KR; dx += LAT)
            if (dx * dx + dz * dz <= KR * KR && ncell < MAXCELL) {
                cell_t *c = &cell[ncell++];
                c->x = (int16_t)(x + dx), c->z = (int16_t)(z + dz), c->cover = 0;
                cell_read(x + dx, z + dz, c->r);
            }
    s->nc = ncell - s->c0;
    land_hunters(s);
    s->fw = frozen_share(x, z);
    nsite++;
}

static void world_sites(uint32_t seed)
{
    world_reset(seed);
    float px, py, pz;
    world_spawn(&px, &py, &pz);
    nsite = ncell = 0;
    rs = seed | 1;
    site_add((int)px, (int)pz);
    for (int tries = 0; nsite < NSITE && tries < 4000; tries++) {
        double a = frand() * 6.2831853, d = 30 + sqrt(frand()) * 330;
        int x = (int)px + (int)(cos(a) * d), z = (int)pz + (int)(sin(a) * d);
        if (height_at(x, z) <= SEA) continue;                  /* a keep stands on land */
        bool close = false;
        for (int i = 0; i < nsite && !close; i++) close = abs(site[i].x - x) + abs(site[i].z - z) < 16;
        if (!close) site_add(x, z);
    }
    for (int i = 0; i < nsite; i++)
        for (int c = site[i].c0; c < site[i].c0 + site[i].nc; c++)
            for (int j = 0; j < nsite; j++) {
                int dx = cell[c].x - site[j].x, dz = cell[c].z - site[j].z;
                if (dx * dx + dz * dz <= KR * KR) cell[c].cover |= 1ull << j;
            }
    for (int i = 0; i < nsite; i++) offer_order[i] = i;
    for (int i = nsite - 1; i > 1; i--) { int j = 1 + (int)(frand() * i); int t = offer_order[i]; offer_order[i] = offer_order[j]; offer_order[j] = t; }
}

/* the land site i would add, given what the keeps already hold (cells in a founded site's land count once) */
static void site_land(int i, uint64_t used, double *l, double *cells)
{
    for (int r = 0; r < NR; r++) l[r] = 0;
    *cells = 0;
    for (int c = site[i].c0; c < site[i].c0 + site[i].nc; c++) {
        if (cell[c].cover & used) continue;
        for (int r = 0; r < NR; r++) l[r] += cell[c].r[r];
        *cells += 1;
    }
}

/* the site's shown numbers, summed, against the median: "richest" */
static double site_rich(int i, uint64_t used)
{
    double l[NR], cells, s = 0;
    site_land(i, used, l, &cells);
    for (int r = 0; r < NR; r++) s += l[r] / med[r];
    return s;
}

static double site_dist(int i, uint64_t used)       /* from the nearest keep */
{
    double best = 1e9;
    for (int j = 0; j < nsite; j++)
        if (used >> j & 1) {
            double d = hypot(site[i].x - site[j].x, site[i].z - site[j].z);
            if (d < best) best = d;
        }
    return best;
}

/* ---------- the economy ---------- */
static void state_home(state_t *s)
{
    memset(s, 0, sizeof *s);
    double l[NR], cells;
    site_land(0, 0, l, &cells);
    for (int r = 0; r < NR; r++) s->land[r] = l[r], s->kl[0][r] = (float)l[r];
    s->kkind[0] = -1, s->ksite[0] = 0, s->nk = 1;
    s->used = 1;
}

static int dead = -1;                /* a kind whose effect is off (the test that each effect is why it is chosen) */

/* the share of the crop income the nights' raids take: every town is raided (siege.c: the one you are at, and the others
   in the night they play away), each by its land's pack share (life_raid_share of the food it holds, against the
   rich field build/loop measured, F_RICH units), cut by its wall and, in a WATCH town, by its watched lights (siege.c light_bold_of: the town's own, not its neighbours') */
static double raid_cut(const state_t *s)
{
    if (s->land[R_CROP] <= 0) return 0;
    double cut = 0, share0 = life_raid_share(F_RICH);
    for (int a = 0; a < s->nk; a++) {
        if (s->kl[a][R_CROP] <= 0) continue;
        const site_t *st = &site[s->ksite[a]];
        double through = RAID_WALL * (1 - st->big) + RAID_OPEN * st->big;      /* the small ones stopped by the wall, the heavy break it */
        double loss = through * life_raid_share((float)(F_RICH * s->kl[a][R_CROP] / med[R_CROP])) / share0;
        if (s->kkind[a] == KD_WATCH && dead != KD_WATCH) loss *= 1 - st->wcut;   /* siege.c light_bold_of: a WATCH town's own lights hold what is under DK_DOG_BOLD, whatever its mass */
        cut += loss * s->kl[a][R_CROP];
    }
    return NIGHT_FRAC * cut / s->land[R_CROP];
}

/* Winter (the game's keeps.c keep_land_yield: no crop on a day the soil is frozen). A site's fields give crops only the
   thawed share (1 - fw) of the year; in its frozen nights the town lives on its store, and a hunter through takes
   life_intake wheat from it (nothing regrows). The model has no store but the crop currency the keeps are founded
   with, so that is what a winter raid takes, spread over the year as an hourly loss: a game day is 1/5 of an hour,
   a model crop unit (an hour of a median site's crops) is DAY_MED x 5 = 20 wheat (keeps.c). */
#define WHEAT_UNIT 20.0
#define DAYS_HOUR  5.0
#define DAY_MED_WHEAT 4        /* keeps.c DAY_MED[KR_CROP]: a median site's wheat a day */
#define UPKEEP     3           /* keeps.c UPKEEP: wheat a town's people eat a day (the median winter's break-even, printed by -v) */
static double winter_loss(const state_t *s)
{
    double loss = 0, share = life_raid_share((float)F_RICH);        /* a town stocked for the winter: like the rich field */
    for (int a = 0; a < s->nk; a++) {
        const site_t *st = &site[s->ksite[a]];
        double take = s->kkind[a] == KD_WATCH && dead != KD_WATCH ? st->take_watch : st->take_wall;
        loss += DAYS_HOUR * st->fw * take * share / WHEAT_UNIT;
    }
    return loss;
}

/* A town eats UPKEEP wheat a day (keeps.c keeps_dawn). The model has no store, so over the year its people eat what the town
   makes net of the raids (the fields' thawed share, less the hunters' winter take): eaten = min(UPKEEP, that, a day's mean), and the
   share of days it is fed is eaten / UPKEEP (the store carries a summer's surplus over the winter and a shortfall is the same days
   hungry). A hungry day gives no wood, stone or ore, so a town's other yields count by its fed share; its eating is taken from the
   crop currency (a game day is 1/5 hour, a model crop unit 20 wheat). */
static double town_eats(const state_t *s, int a, double raid, double *fed)
{
    const site_t *st = &site[s->ksite[a]];
    if (s->kkind[a] < 0) { *fed = 1; return 0; }       /* home is no town: nobody eats from its fields (keeps_dawn walks founded towns only) */
    double made = DAY_MED_WHEAT * s->kl[a][R_CROP] / med[R_CROP] * (1 - st->fw) * (1 - raid);
    double take = s->kkind[a] == KD_WATCH && dead != KD_WATCH ? st->take_watch : st->take_wall;
    double net = made - st->fw * take * life_raid_share((float)F_RICH);
    double eaten = net < 0 ? 0 : net < UPKEEP ? net : UPKEEP;
    *fed = eaten / UPKEEP;
    return eaten;
}

/* The sign (SIGN=1, the default; SIGN=0: the player never learns from a cold hearth). A town whose people are not fed all year smokes
   less: its hearth is cold in the cooking hours, and a player who has seen one (st.cold: once any of its towns has a hungry share,
   town_eats' fed < 1) knows a site's wheat is not its plain sum: the winter takes some and the people eat three a day. From then on
   its glance weighs a site's wheat net of that (what town_eats would leave: made on the site's land, less the winter's take, up to
   the day's UPKEEP) and its other numbers by the fed share, instead of the plain sum. The planner's score is unchanged. */
static int sign_on = 1;
static double site_rich_net(const state_t *s, int i, uint64_t used)
{
    double l[NR], cells, sum = 0, raid = raid_cut(s);
    site_land(i, used, l, &cells);
    const site_t *st = &site[i];
    double made = DAY_MED_WHEAT * l[R_CROP] / med[R_CROP] * (1 - st->fw) * (1 - raid);
    double net = made - st->fw * st->take_wall * life_raid_share((float)F_RICH);
    double eaten = net < 0 ? 0 : net < UPKEEP ? net : UPKEEP, fed = eaten / UPKEEP;
    for (int r = 0; r < NR; r++) if (r != R_CROP) sum += fed * l[r] / med[r];
    return sum + (net < 0 ? 0 : net) / DAY_MED_WHEAT;
}
static bool saw_cold(const state_t *s)        /* any town of the state has a hungry share */
{
    double raid = raid_cut(s), fed;
    for (int a = 0; a < s->nk; a++) { town_eats(s, a, raid, &fed); if (s->kkind[a] >= 0 && fed < 1) return true; }
    return false;
}

static double income(const state_t *s, int r)
{
    double raid = raid_cut(s);
    if (r != R_CROP) {
        double land = 0, fed;
        for (int a = 0; a < s->nk; a++) town_eats(s, a, raid, &fed), land += fed * s->kl[a][r];
        return K[r] * (FLOOR + land / med[r]);
    }
    double thawed = 0, eaten = 0, fed;
    for (int a = 0; a < s->nk; a++) thawed += s->kl[a][R_CROP] * (1 - site[s->ksite[a]].fw), eaten += town_eats(s, a, raid, &fed);
    double v = K[r] * (FLOOR + thawed / med[r]) * (1 - raid) - winter_loss(s) - eaten * DAYS_HOUR / WHEAT_UNIT;
    return v > 0.05 ? v : 0.05;
}

static int shown = 0;                /* SHOWN=1: the game shows each site and kind's hours to found, and the intuitive player takes the soonest */
static bool glance = true;           /* the intuitive player glances at the site numbers (GLANCE=0: nearest only) */

static bool road_near(const state_t *s, int i)      /* a ROAD within 64: this site costs less */
{
    for (int j = 0; j < nsite; j++)
        if (s->roads >> j & 1 && hypot(site[i].x - site[j].x, site[i].z - site[j].z) <= 64) return true;
    return false;
}

static void cost_of(const state_t *s, int i, int k, double *c)
{
    double m = SCALE * PRICE[k] * pow(1 + s->n, TIER) * (s->n ? 1 : FIRST);       /* the tier: (keeps + 1)^TIER; the first town x FIRST */
    if (road_near(s, i)) m *= 0.75;
    for (int r = 0; r < NR; r++) c[r] = COST[k][r] * m;
}

/* found keep k at site i: returns the hours it took; noisy play draws the stretches. Labour at the land's
   rate, night and day alike (the night is not deadly; its cost is the raid on the crops, in income()). */
static double found(state_t *s, int i, int k, bool noisy)
{
    double c[NR];
    cost_of(s, i, k, c);
    double work = 0;
    for (int r = 0; r < NR; r++)
        if (labour[r] && c[r] > s->stock[r]) work += (c[r] - s->stock[r]) / income(s, r);
    double grow = c[R_CROP] > s->stock[R_CROP] ? (c[R_CROP] - s->stock[R_CROP]) / income(s, R_CROP) : 0;
    double by_hand = s->land[R_CROP] > 0 ? 1 - s->gcrop / s->land[R_CROP] : 1;
    work += c[R_CROP] * HARVEST * by_hand / K[R_CROP];        /* the crops grow alone, but are planted and cut by hand, but in a GRANARY's land */
    double walk = site_dist(i, s->used) / WALK;
    if (noisy) work *= 0.8 + 0.45 * frand();
    double h = (work > grow ? work : grow) + walk + BUILD_H + WALL_H;
    for (int r = 0; r < NR; r++) {
        if (labour[r]) s->stock[r] = s->stock[r] > c[r] ? s->stock[r] - c[r] : 0;
        else s->stock[r] += income(s, r) * h - c[r];
    }
    double l[NR], cells;
    site_land(i, s->used, l, &cells);
    if (k == KD_GRANARY && k != dead) l[R_CROP] *= BONUS;
    if (k == KD_MINE && k != dead) l[R_ORE] *= BONUS, l[R_STONE] *= BONUS;
    for (int r = 0; r < NR; r++) s->land[r] += l[r];
    if (k == KD_GRANARY && k != dead) s->gcrop += l[R_CROP];
    s->ksite[s->nk] = (int8_t)i, s->kkind[s->nk] = (int8_t)k;
    for (int r = 0; r < NR; r++) s->kl[s->nk][r] = (float)l[r];
    s->nk++;
    if (k == KD_ROAD && k != dead) s->roads |= 1ull << i;
    s->used |= 1ull << i;
    s->kinds[k]++;
    s->n++;
    s->t += h;
    return h;
}

static int offers(const state_t *s, int *out)
{
    int n = 0;
    for (int o = 0; o < nsite && n < NOFFER; o++) {
        int i = offer_order[o];
        if (!(s->used >> i & 1) && site_dist(i, s->used) <= REACH) out[n++] = i;
    }
    return n;
}

static double greedy_finish(state_t s)         /* the greedy rule to GOAL keeps: the hours at the end */
{
    while (s.n < GOAL) {
        int of[NOFFER], no = offers(&s, of), bi = -1, bk = 0;
        double best = 1e18;
        for (int a = 0; a < no; a++)
            for (int k = 0; k < NKD; k++) {
                state_t t = s;
                double h = found(&t, of[a], k, false);
                if (h < best) best = h, bi = of[a], bk = k;
            }
        if (bi < 0) return 1e9;
        found(&s, bi, bk, false);
    }
    return s.t;
}

static double value(const state_t *s, int i, int k)   /* the hours to GOAL keeps if this is the next */
{
    state_t t = *s;
    found(&t, i, k, false);
    return greedy_finish(t);
}

/* ---------- the bands ---------- */
static int fails;
static void band(const char *what, double v, double lo, double hi)
{
    bool ok = v >= lo && v <= hi;
    printf("  %-44s %9.1f   [%g .. %g]%s\n", what, v, lo, hi, ok ? "" : "   <-- OUT OF BAND");
    if (!ok) fails++;
}
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static int best_kind[NKD], breaker_kind[NKD], breaker_sit, situations, lose_near, lose_rich, win[2], runs;
static double per_keep[2][GOAL][1000], total[2][1000], second;

static void play(int seeds, bool verbose)
{
    memset(best_kind, 0, sizeof best_kind);
    situations = lose_near = lose_rich = runs = win[0] = win[1] = 0;
    memset(breaker_kind, 0, sizeof breaker_kind);
    breaker_sit = 0;
    second = 0;
    for (int s = 1; s <= seeds && s <= 1000; s++) {
        uint32_t seed = (uint32_t)(s + 1000) * 2654435761u & 0x3FFFFFFFu;   /* new seeds: not the prepass's */
        world_sites(seed);
        for (int p = 0; p < 2; p++) {
            state_t st;
            bool cold = false;                                 /* the intuitive player has seen a cold hearth */
            state_home(&st);
            rs = seed * 7 + 1;
            while (st.n < GOAL && st.t < 40) {
                int of[NOFFER], no = offers(&st, of), bi = -1, bk = 0;
                if (!no) { st.t = 1e9; break; }
                if (p == 0) {                                  /* the planner, and the situation it is in */
                    double best = 1e18, near_v = 1e18, rich_v = 1e18, kv[NKD] = {1e18, 1e18, 1e18, 1e18};
                    int near_i = of[0], rich_i = of[0];
                    for (int a = 0; a < no; a++) {
                        if (site_dist(of[a], st.used) < site_dist(near_i, st.used)) near_i = of[a];
                        if (site_rich(of[a], st.used) > site_rich(rich_i, st.used)) rich_i = of[a];
                    }
                    for (int a = 0; a < no; a++)
                        for (int k = 0; k < NKD; k++) {
                            double v = value(&st, of[a], k);
                            if (v < best) best = v, bi = of[a], bk = k;
                            if (v < kv[k]) kv[k] = v;
                            if (of[a] == near_i && v < near_v) near_v = v;
                            if (of[a] == rich_i && v < rich_v) rich_v = v;
                        }
                    situations++;
                    best_kind[bk]++;
                    if (site[bi].big >= BREAK_MIN) breaker_kind[bk]++, breaker_sit++;
                    double next = 1e18;                    /* the best other kind, anywhere on offer */
                    for (int k = 0; k < NKD; k++) if (k != bk && kv[k] < next) next = kv[k];
                    second += (next - best) * 60;
                    lose_near += near_v > best * 1.005;
                    lose_rich += rich_v > best * 1.005;
                } else {                                       /* intuitive: the biggest numbers of the nearest three, soonest kind, first listed */
                    int near[3], nn = 0;
                    for (int a = 0; a < no; a++) {
                        int j = nn < 3 ? nn++ : 2;
                        if (nn == 3 && j == 2 && site_dist(of[a], st.used) >= site_dist(near[2], st.used)) continue;
                        near[j] = of[a];
                        for (; j > 0 && site_dist(near[j], st.used) < site_dist(near[j - 1], st.used); j--) { int t = near[j]; near[j] = near[j - 1]; near[j - 1] = t; }
                    }
                    bi = near[0];
                    int bi2 = bi;
                    if (glance) {
                        if (sign_on && !cold) cold = saw_cold(&st);
                        for (int a = 1; a < nn; a++)
                            if (cold ? site_rich_net(&st, near[a], st.used) > site_rich_net(&st, bi, st.used) : site_rich(near[a], st.used) > site_rich(bi, st.used)) bi = near[a];
                    }
                    double best = 1e18;
                    for (int a = 0; a < no; a++)                /* the game shows each pair's hours to found: the soonest */
                        for (int k = 0; k < NKD; k++) {
                            if (shown < 1 && of[a] != bi) continue;
                            state_t t = st;
                            double h = found(&t, of[a], k, false);
                            if (h < best) best = h, bk = k, bi2 = of[a];
                        }
                    bi = bi2;
                }
                int n = st.n;
                double h = found(&st, bi, bk, true);
                per_keep[p][n][s - 1] = h * 60;
            }
            total[p][s - 1] = st.t;
            win[p] += st.n >= GOAL && st.t <= HOURS;
            if (verbose && s <= 5)
                printf("  seed %d %-9s %5.1f h  watch %d granary %d mine %d road %d\n", s, p ? "intuitive" : "planner",
                       st.t, st.kinds[0], st.kinds[1], st.kinds[2], st.kinds[3]);
        }
        runs++;
    }

}

int keeps_model(int seeds, bool verbose, bool fit)
{
    if (getenv("GLANCE")) glance = atoi(getenv("GLANCE"));
    if (getenv("TIER")) TIER = atof(getenv("TIER"));
    if (getenv("FIRST")) FIRST = atof(getenv("FIRST"));
    if (getenv("SHOWN")) shown = atoi(getenv("SHOWN"));
    if (getenv("SIGN")) sign_on = atoi(getenv("SIGN"));
    /* the prepass: the median site's land, per resource */
    {
        static double v[NR][40 * NSITE], fwall[40 * NSITE];
        int nfw = 0, nbk = 0, bkw0 = 0; double bkfw = 0, bkw = 0, bkl = 0;
        int n = 0;
        for (int s = 1; s <= 40; s++) {
            world_sites((uint32_t)s * 2246822519u & 0x3FFFFFFFu);
            for (int i = 0; i < nsite; i++, n++) {
                fwall[nfw++] = site[i].fw;
                if (site[i].big >= BREAK_MIN) { nbk++; bkfw += site[i].fw; bkw += site[i].take_wall; bkl += site[i].take_watch; bkw0 += site[i].fw > 0; }
                double l[NR], cells;
                site_land(i, 0, l, &cells);
                for (int r = 0; r < NR; r++) v[r][n] = l[r];
            }
        }
        if (verbose) {
            int z = 0, q1 = 0, q2 = 0, q3 = 0;
            for (int i = 0; i < nfw; i++) { z += fwall[i] == 0; q1 += fwall[i] > 0 && fwall[i] <= 0.25; q2 += fwall[i] > 0.25 && fwall[i] <= 0.5; q3 += fwall[i] > 0.5; }
            printf("wall-breaker sites (%d): %d with any winter, frozen %.2f of the year, a winter night takes %.1f wheat through a wall, %.1f through a WATCH's lights\n", nbk, bkw0, nbk ? bkfw / nbk : 0, nbk ? bkw / nbk : 0, nbk ? bkl / nbk : 0);
            printf("frozen share of the year over %d sites in 40 worlds: none %d, up to a quarter %d, to a half %d, over half %d\n", nfw, z, q1, q2, q3);
            double wv[40 * NSITE]; int nw = 0;
            for (int i = 0; i < nfw; i++) if (fwall[i] > 0) wv[nw++] = fwall[i];
            qsort(wv, (size_t)nw, sizeof(double), cmpd);
            printf("median winter (sites with any): frozen %.3f of the year; break-even upkeep = %d wheat/day x (1 - %.3f) = %.2f a day (game: UPKEEP %d)\n", wv[nw / 2], DAY_MED_WHEAT, wv[nw / 2], DAY_MED_WHEAT * (1 - wv[nw / 2]), UPKEEP);
        }
        for (int r = 0; r < NR; r++) { qsort(v[r], (size_t)n, sizeof(double), cmpd); med[r] = v[r][n / 2] > 0 ? v[r][n / 2] : 1; }
        if (verbose) {
            int nf = 0, nw = 0; double sf = 0, st = 0, sl = 0;
            for (int i = 0; i < nsite; i++) { sf += site[i].fw; nf += site[i].fw > 0; nw += site[i].fw > 0.5; st += site[i].take_wall; sl += site[i].take_watch; }
            printf("winter (last prepass world, %d sites): frozen share of the year %.2f mean, %d with any winter, %d frozen over half; a winter night takes %.1f wheat through a wall, %.1f through a WATCH\n", nsite, sf / nsite, nf, nw, st / nsite, sl / nsite);
        }
        if (verbose) printf("median site: wood %.0f stone %.0f ore %.0f farmland %.0f (lattice cells x counts)\n", med[0], med[1], med[2], med[3]);
    }

    if (fit) {                                            /* price the kinds so none dominates, then scale to the 15 h */
        for (int it = 0; it < 25; it++) {
            play(30, false);
            double g = 1;
            for (int k = 0; k < NKD; k++) PRICE[k] *= pow((best_kind[k] + 3.0) / (situations / 4.0 + 3.0), 0.12), g *= PRICE[k];
            for (int k = 0; k < NKD; k++) PRICE[k] /= pow(g, 1.0 / NKD);
            qsort(total[0], (size_t)runs, sizeof(double), cmpd);
            qsort(total[1], (size_t)runs, sizeof(double), cmpd);
            double lo = total[0][runs / 2] / total[1][runs / 2];   /* (the skill gap, printed: a steeper tier curve widens it) */
            SCALE *= pow(HOURS / ((total[0][runs * 8 / 10] + total[1][runs / 2]) / 2), 0.7);   /* the planner's 80th and the intuitive's median, about the 15 h */
            printf("  fit %2d: price %.2f %.2f %.2f %.2f, scale %.3f, first %.2f, tier power %.3f (planner/intuitive hours %.2f, intuitive median %.1f h)\n", it, PRICE[0], PRICE[1], PRICE[2], PRICE[3], SCALE, FIRST, TIER, lo, total[1][runs / 2]);
        }
    }
    double alone[NKD], alone_b[NKD];                      /* each kind's share with its effect off, at the same price (_b: where the chosen site's land has wall-breakers) */
    int alone_bn[NKD];
    for (int k = 0; k < NKD; k++) {
        dead = k;
        play(seeds / 2, false);
        alone[k] = 100.0 * best_kind[k] / situations;
        alone_b[k] = breaker_sit ? 100.0 * breaker_kind[k] / breaker_sit : 0;
        alone_bn[k] = breaker_sit;
    }
    dead = -1;
    play(seeds, verbose);
    {
        int ns = 0, nb = 0;                               /* the share of the worlds' sites with wall-breakers (the last world's) */
        for (int i = 0; i < nsite; i++) ns++, nb += site[i].big >= BREAK_MIN;
        printf("wall-breaker land (>= %.0f%% of the hunters weigh %d kg or more): %d of %d sites in the last world; the planner's chosen site in %.0f%% of %d situations\n",
               100 * BREAK_MIN, (int)DK_BREAK_KG, nb, ns, 100.0 * breaker_sit / situations, situations);
    }
    printf("keeps (model: %d new seeds, %d situations, the planner and the intuitive player)\n", runs, situations);
    printf("  the planner's kind:");
    for (int k = 0; k < NKD; k++) printf("  %s %d%%", kd_name[k], 100 * best_kind[k] / situations);
    printf("\n");
    double most = 0, least = 100;
    for (int k = 0; k < NKD; k++) {
        double v = 100.0 * best_kind[k] / situations;
        if (v > most) most = v;
        if (v < least) least = v;
    }
    printf("  the second-best kind costs the planner %.0f min to the 10th keep (mean)\n", second / situations);
    for (int k = 0; k < NKD; k++) {
        char b[64];
        snprintf(b, sizeof b, "%s's effect: its share without it (%% of with)", kd_name[k]);
        if (k == KD_WATCH) {                                /* a watch is for lands whose hunters a wall does not hold: banded there only */
            printf("  %-44s %9.1f   (all lands: no band; a land of foxes needs only a wall)\n", b, 100 * alone[k] / (100.0 * best_kind[k] / situations));
            snprintf(b, sizeof b, "WATCH's effect in wall-breaker land (%% of with)");
            double with_b = breaker_sit ? 100.0 * breaker_kind[k] / breaker_sit : 0;
            printf("  (wall-breaker situations: %d with, %d without; WATCH %.1f%% with, %.1f%% without)\n", breaker_sit, alone_bn[k], with_b, alone_b[k]);
            band(b, with_b > 0 ? 100 * alone_b[k] / with_b : 100, 0, 67);
        } else
        band(b, 100 * alone[k] / (100.0 * best_kind[k] / situations), 0, 67);
    }
    band("most chosen kind (% of situations)", most, 0, 40);
    band("least chosen kind (% of situations)", least, 10, 100);
    band("nearest site loses to the planner (%)", 100.0 * lose_near / situations, 30, 100);
    band("richest site loses to the planner (%)", 100.0 * lose_rich / situations, 30, 100);
    band("planner: 10 keeps within 15 h (%)", 100.0 * win[0] / runs, 70, 95);
    for (int p = 0; p < 2; p++) {
        qsort(total[p], (size_t)runs, sizeof(double), cmpd);
        printf("  %-9s hours to 10 keeps: median %.1f, 10th %.1f, 90th %.1f\n", p ? "intuitive" : "planner",
               total[p][runs / 2], total[p][runs / 10], total[p][runs * 9 / 10]);
    }
    /* The intuitive player's band is its median, not a share within the planner's 15 h: since towns eat, knowing a site's food
       is a skill (skill beats luck), so the intuitive player may be up to a fifth slower than the 15 h line, never faster than it */
    band("intuitive: median hours to 10 keeps", total[1][runs / 2], HOURS, HOURS * 1.2);
    double lo = 1e9, hi = 0, ihi = 0;
    for (int n = 0; n < GOAL; n++) {
        double m[2];
        for (int p = 0; p < 2; p++) { qsort(per_keep[p][n], (size_t)runs, sizeof(double), cmpd); m[p] = per_keep[p][n][runs / 2]; }
        if (verbose) printf("  keep %2d: planner %.0f min, intuitive %.0f min (medians)\n", n + 1, m[0], m[1]);
        if (m[0] < lo) lo = m[0];
        if (m[0] > hi) hi = m[0];
        if (m[1] > ihi) ihi = m[1];
    }
    band("planner's shortest keep (median minutes)", lo, 30, 90);
    band("planner's longest keep (median minutes)", hi, 30, 90);
    band("intuitive's longest keep (median minutes)", ihi, 0, 120);
    printf("\nkeeps: %s (%d out of band)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
