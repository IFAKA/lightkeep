/*
 * keeps.c - the hours layer (milestone 10, KEEPER): keeps, the player's founded BEACONs.
 *
 * A keep is a BEACON founded by paying its cost at it (no new block id). Its decisions are where
 * (the site: what the land within KEEP_LAND blocks yields a day, and how much of it other keeps
 * already hold: overlapping land yields once), what (four kinds, each with its own effect and cost
 * mix, each resource in two kinds' costs) and when (the tier: keep n costs n^0.9 times the first).
 * Every number is on a screen when the decision is made: holding a BEACON shows the site where the
 * player stands, placing one opens the founding screen, and PLAN's KEEPS tab lists them all.
 *
 * Each keep's land yields into its store at dawn (in play, not by the real clock: no reward for being
 * away). Founding pays from the bag first, then from the keeps' stores; pressing A on a keep's beacon
 * takes its store into the bag. Nothing decays: keeps never dim, lands never shrink. A town's people eat UPKEEP
 * wheat from its store each dawn (build/balance --keeps: the median winter's break-even); a town that cannot is
 * HUNGRY that day: its wood, stone and ore stop and its works stand still, until the store holds wheat again.
 *
 * Effects (HISTORY.md): WATCH, its lights are watched (siege.c: they hold back hunters up to a dog's
 * boldness); GRANARY, its land's crops 2x; MINE, its land's ore and stone 2x; ROAD, every later keep
 * within ROAD_R costs a quarter less. Keeps are travel hubs (their beacons are); a night's danger is its
 * land's hunters, not the distance (siege.c). Prices and the tier are build/balance --keeps' fit.
 *
 * Milestone 12 (marches.c): any keep can be set to its works (TORCHES or LANTERNS) from the KEEPS tab
 * instead of gathering. Past the home ring a BEACON claims or founds in a march: those keeps (slots
 * MAX_KEEPS..KEEPS_ALL) live in marches.c, on their march's tier and store; this file sees them through
 * K(). What you have is the bag, the home stores and the network (what the roads carried home).
 */
#include "lightkeep.h"

#define LAT      4                         /* the land is sampled on this lattice */
#define ROAD_R   64

const char *const keep_kind_name[NKD] = {"GUARD", "FARM", "MINE", "ROAD"};
const char *const keep_kind_does[NKD] = {
    "ITS LIGHTS HOLD BOLDER HUNTERS", "ITS LAND'S CROPS 2X", "ITS LAND'S ORE AND STONE 2X", "LATER TOWNS NEAR IT COST 25% LESS",
};
const uint8_t keep_res_item[NKR] = {LOG, COBBLE, I_IRON, I_WHEAT};
const char *const keep_res_name[NKR] = {"LOG", "COBBLE", "IRON", "WHEAT"};

/* the economy: a median site's land yields DAY_MED a day; an hour of its income (5 days) is the cost unit */
static const uint16_t DAY_MED[NKR] = {4, 12, 2, 4};
static const uint16_t RATE[NKR] = {250, 27, 44, 47};   /* per 1000 of the land's raw count (fitted to DAY_MED) */
static const uint8_t  USES[NKD][NKR] = {{0, 1, 1, 0}, {1, 0, 0, 1}, {1, 0, 1, 0}, {0, 1, 0, 1}};
static const uint16_t PRICE[NKD] = {78, 159, 149, 54};   /* hundredths of a tier's cost (build/balance --keeps --fit on the night of the hunters at your food) */
#define COST_H  94                         /* hundredths of an hour: half of each mix at the fitted scale (0.5 x 1.884) */
static const uint16_t TIERP[17] = {0, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100, 1200, 1300, 1400, 1500, 1600};   /* hundredths of tier^1.0, the first tier x 1.0: the tier curve's fitted power and first-keep factor (build/balance --keeps, checks/keeps_fit_tier.sh) */

static struct {
    uint32_t magic;
    keep_t   k[MAX_KEEPS];
} KP;
#define KEEPS_MAGIC 0x4B455031u            /* "KEP1" */

static uint8_t unfed[KEEPS_ALL];           /* 1: the town ate nothing at the last dawn (not saved: a loaded town is fed till the next dawn) */
static int hud_cx = 1 << 30, hud_cz;       /* the site the HUD shows: cached by lattice cell */
static uint16_t hud_site[NKR];
static int hud_shared, hud_on;

static int tierp(int t) { return TIERP[t > 16 ? 16 : t]; }   /* (the 16th keep is the last: a 17th is asked about, never founded) */

static int hdist(float dx, float dz)
{
    float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
}

static keep_t *K(int i) { return i < MAX_KEEPS ? &KP.k[i] : march_keep(i - MAX_KEEPS); }   /* home, then the live marches' */

int keeps_n(void) { int n = 0; for (int i = 0; i < MAX_KEEPS; i++) n += KP.k[i].on != 0; return n; }
int keep_grown(const keep_t *k) { return k->on > TEND_D ? 0 : TEND_D + 1 - k->on; }
const keep_t *keep_get(int i) { return i >= 0 && i < KEEPS_ALL && K(i)->on ? K(i) : NULL; }

int keep_at(int x, int y, int z)
{
    for (int i = 0; i < KEEPS_ALL; i++) { const keep_t *k = K(i); if (k->on && k->x == x && k->y == y && k->z == z) return i; }
    return -1;
}

static bool held(int x, int z)             /* land a founded keep already holds */
{
    for (int i = 0; i < KEEPS_ALL; i++)
        if (K(i)->on) {
            int dx = x - K(i)->x, dz = z - K(i)->z;
            if (dx * dx + dz * dz <= KEEP_LAND * KEEP_LAND) return true;
        }
    return false;
}
bool keep_land_at(int x, int z) { return held(x, z); }

/* A site's land, as generated: trees (trunks and crowns), cave openings (stone), coal and iron, and farmland (grass, 4x by
   water), sampled every LAT blocks within KEEP_LAND; land a keep already holds counts for nothing. */
void keep_site(int x, int z, uint16_t site[NKR], int *shared)
{
    uint32_t raw[NKR] = {0};
    int n = 0, sh = 0;
    uint8_t c[WH];
    x = x / LAT * LAT, z = z / LAT * LAT;
    for (int dz = -KEEP_LAND; dz <= KEEP_LAND; dz += LAT)
        for (int dx = -KEEP_LAND; dx <= KEEP_LAND; dx += LAT) {
            if (dx * dx + dz * dz > KEEP_LAND * KEEP_LAND) continue;
            n++;
            int sx = x + dx, sz = z + dz;
            if (held(sx, sz)) { sh++; continue; }
            gen_column(sx, sz, c);
            int h = height_at(sx, sz), wood = 0, cave = 0, ore = 0;
            for (int y = 1; y < WH; y++) {
                int b = c[y];
                if ((b & BM) == LOG || b == cell_of(LOG_X) || b == cell_of(LOG_Z)) wood += 4;   /* a trunk, */
                else if (b == cell_of(LEAVES)) wood++;                                          /* its crown: the tree */
                else if (y < h - 3 && b == cell_of(AIR)) cave++;
                else if (b == cell_of(COAL_ORE) || b == cell_of(IRON_ORE)) ore++;
            }
            bool grass = h < WH && c[h] == cell_of(GRASS);
            bool wet = height_at(sx + 3, sz) < SEA || height_at(sx - 3, sz) < SEA || height_at(sx, sz + 3) < SEA || height_at(sx, sz - 3) < SEA;
            raw[KR_WOOD] += (uint32_t)wood;
            raw[KR_STONE] += h > SEA ? (uint32_t)(cave > 40 ? 40 : cave) + 2 : 0;
            raw[KR_ORE] += (uint32_t)ore;
            raw[KR_CROP] += grass ? wet ? 4 : 1 : 0;
        }
    for (int r = 0; r < NKR; r++) { uint32_t v = (raw[r] * RATE[r] + 500) / 1000; site[r] = (uint16_t)(v > 999 ? 999 : v); }
    if (shared) *shared = n ? (sh * 100 + n / 2) / n : 0;
}

void keep_yield(int kind, const uint16_t site[NKR], uint16_t out[NKR])
{
    for (int r = 0; r < NKR; r++) {
        int m = (kind == KD_GRANARY && r == KR_CROP) || (kind == KD_MINE && (r == KR_ORE || r == KR_STONE)) ? 2 : 1;
        out[r] = (uint16_t)(site[r] * m);
    }
}

static bool road_near(int x, int z)
{
    for (int i = 0; i < MAX_KEEPS; i++)
        if (KP.k[i].on && KP.k[i].kind == KD_ROAD && hdist((float)(x - KP.k[i].x), (float)(z - KP.k[i].z)) <= ROAD_R) return true;
    return false;
}

/* The next keep's cost at x, z: (keeps + 1)^0.9 x a tier-0 cost, its kind's price, a quarter off by a ROAD.
   In a claimed march: the march's own tier, a quarter off (its first keep is a ROAD), WILD half again. */
void keep_cost(int kind, int x, int z, uint16_t out[NKR])
{
    int tier = keeps_n() + 1, off = road_near(x, z) ? 75 : 100, mt, mul = march_keep_cost_mul(x, z, &mt);
    if (mul) tier = mt, off = 75 * mul / 100;
    for (int r = 0; r < NKR; r++) {
        uint32_t unit = DAY_MED[r] * 5u;                    /* an hour of a median site */
        out[r] = USES[kind][r] ? (uint16_t)(((uint64_t)unit * COST_H * PRICE[kind] * tierp(tier) * (uint32_t)off + 50000000) / 100000000) : 0;
    }
}

int keep_stores(int r) { int n = 0; for (int i = 0; i < MAX_KEEPS; i++) if (KP.k[i].on) n += KP.k[i].store[r]; return n; }
int keep_have(int r) { return inv_count(keep_res_item[r]) + keep_stores(r) + net_raw(r); }
int keep_have_at(int r, int x, int z) { int m = march_keep_have(r, x, z); return m < 0 ? keep_have(r) : inv_count(keep_res_item[r]) + m; }

int keep_draw(int r, int n, bool bag)
{
    int got = 0;
    if (bag) { int b = inv_count(keep_res_item[r]), t = n < b ? n : b; if (t) inv_take(keep_res_item[r], t); got = t; }
    for (int i = 0; i < MAX_KEEPS && got < n; i++)
        if (KP.k[i].on) { int s = KP.k[i].store[r] < n - got ? KP.k[i].store[r] : n - got; KP.k[i].store[r] -= (uint16_t)s; got += s; }
    return got;
}

bool keep_afford(int kind, int x, int z)
{
    uint16_t c[NKR];
    keep_cost(kind, x, z, c);
    for (int r = 0; r < NKR; r++) if (keep_have_at(r, x, z) < c[r]) return false;
    return true;
}

bool keep_found(int x, int y, int z, int kind)
{
    int ring, sector, ms = march_at(x, z, &ring, &sector);
    if (ms != MS_HOME) { hud_cx = 1 << 30; return march_found(x, y, z, kind); }
    if (get(x, y, z) != BEACON || keep_at(x, y, z) >= 0 || !keep_afford(kind, x, z)) return false;
    int slot = -1;
    for (int i = 0; i < MAX_KEEPS; i++) if (!KP.k[i].on) { slot = i; break; }
    if (slot < 0) return false;
    uint16_t c[NKR];
    keep_cost(kind, x, z, c);
    for (int r = 0; r < NKR; r++) net_add_raw(r, -(c[r] - keep_draw(r, c[r], true)));   /* the bag, the stores, then the network */
    keep_t *k = &KP.k[slot];
    memset(k, 0, sizeof *k);
    keep_site(x, z, k->site, NULL);                        /* its land: what no other keep holds now */
    k->x = (int16_t)x; k->z = (int16_t)z; k->y = (uint8_t)y; k->kind = (uint8_t)kind; k->on = 1 + TEND_D;   /* (an older save's: 1, grown) */
    hud_cx = 1 << 30;
    trail(TK_KEEP, kind);
    siege_founded(slot);
    return true;
}

void keep_take(int i)
{
    keep_t *k = K(i);
    uint16_t *st = i < MAX_KEEPS ? k->store : march_store_of(i - MAX_KEEPS);
    char a[40], b[40];
    int got = 0;
    b[0] = 0;
    for (int r = 0; r < NKR; r++) {
        if (!st[r]) continue;
        int g = st[r] - inv_add(keep_res_item[r], st[r]);
        st[r] -= (uint16_t)g;
        got += g;
        if (g) { int len = (int)strlen(b); ui_fmt(b + len, sizeof b - (size_t)len, "%s%d %s", len ? " " : "", g, keep_res_name[r]); }
    }
    ui_fmt(a, sizeof a, "YOUR %s TOWN", keep_kind_name[k->kind]);
    if (got) toast(a, b);
    else if (unfed[i]) toast(a, "NO WHEAT: ITS PEOPLE ARE HUNGRY");   /* answer */
    else toast(a, inv_room(LOG) || inv_room(COBBLE) ? "ITS STORAGE FILLS AT DAWN" : "YOUR BAG IS FULL");
}

void keep_set_work(int i, int work)
{
    keep_t *k = K(i);
    if (!k->on || work < 0 || work >= NKW || k->work == work) return;
    if (i < MAX_KEEPS) { k->work = (uint8_t)work; *works_prog(i) = 0; }
    else march_keep_work(i - MAX_KEEPS, work);
    trail(TK_WORK, work);
}

/* Winter: on a day the town's soil is frozen (world.c soil_frozen) its fields give no crop; the store is what the town lives on. */
int keep_land_yield(int i, uint16_t out[NKR])
{
    const keep_t *k = keep_get(i);
    if (!k) { memset(out, 0, sizeof(uint16_t) * NKR); return 0; }
    if (i < MAX_KEEPS) keep_yield(k->kind, k->site, out);
    else {
        int ring, sector;
        uint16_t mul[NKR], s[NKR];
        march_at(k->x, k->z, &ring, &sector);
        march_land(march_rules(k->x, k->z), ring, mul);
        for (int r = 0; r < NKR; r++) { uint32_t v = (uint32_t)k->site[r] * mul[r] / 100; s[r] = (uint16_t)(v > 9999 ? 9999 : v); }
        keep_yield(k->kind, s, out);
    }
    if (soil_frozen(k->x, k->z)) out[KR_CROP] = 0;
    return 1;
}

/* A town eats UPKEEP wheat from its store (st: its own, a region town's its region's). Fed: true. Short: it eats what there is
   and is HUNGRY today: no wood, stone or ore, no works. */
bool keep_eat(int i, uint16_t *st)
{
    bool fed = st[KR_CROP] >= UPKEEP;
    st[KR_CROP] = fed ? (uint16_t)(st[KR_CROP] - UPKEEP) : 0;
    if (i >= 0 && i < KEEPS_ALL) unfed[i] = !fed;
    if (!fed) trail(TK_WORK, 32 | (i >= MAX_KEEPS) << 6);   /* measured: a town woke hungry, its hearth cold (build/report --trail) */
    return fed;
}
bool keep_hungry(int i) { return i >= 0 && i < KEEPS_ALL && unfed[i] && keep_get(i); }
bool keep_fed_today(int i) { return !(i >= 0 && i < KEEPS_ALL && unfed[i]); }

/* A fed town's hearth smokes in the cooking hours (the morning after sunrise, the evening before sunset); a hungry town's is cold. */
const keep_t *keep_smoke(int i)
{
    int L = LK_DAY_LEN, t = (int)M.tod, ns = night_start(), rise = L / 25;
    if (!((t >= rise && t < rise + L / 8) || (t >= ns - L / 8 && t < ns))) return NULL;
    const keep_t *k = keep_get(i);
    return k && keep_fed_today(i) ? k : NULL;
}

uint32_t keep_smoke_sig(void)
{
    uint32_t h = 0;
    for (int i = 0; i < KEEPS_ALL; i++) if (keep_smoke(i)) h = h * 31u + (uint32_t)i + 1;
    return h;
}

void keeps_dawn(void)
{
    for (int i = 0; i < MAX_KEEPS; i++) {
        keep_t *k = &KP.k[i];
        if (k->on > 1 && --k->on == 1) trail(TK_LIFE, LF_TENDED);   /* its land grown */
        if (!k->on) { unfed[i] = 0; continue; }
        uint16_t y[NKR] = {0};
        if (!k->work) keep_land_yield(i, y);               /* a keep at its works makes, it does not gather */
        int w = k->store[KR_CROP] + y[KR_CROP];
        k->store[KR_CROP] = (uint16_t)(w > 9999 ? 9999 : w);
        bool fed = keep_eat(i, k->store);
        for (int r = 0; r < NKR; r++) if (fed && r != KR_CROP) { int v = k->store[r] + y[r]; k->store[r] = (uint16_t)(v > 9999 ? 9999 : v); }
    }
    tame_dawn();                           /* the tame miners, before the roads carry */
    marches_dawn();
}

void keep_add_days(int i, int days)
{
    if (i < 0 || i >= MAX_KEEPS || !KP.k[i].on) return;
    uint16_t y[NKR];
    keep_land_yield(i, y);
    for (int r = 0; r < NKR; r++) { int v = KP.k[i].store[r] + y[r] * days; KP.k[i].store[r] = (uint16_t)(v > 9999 ? 9999 : v); }
}

/* The dark (siege.c): a raider at a town's store takes n of its fullest kind; a held night pays days of its yield;
 * a HULK's broken wall block goes into the store. Any town, home or a region's. */
/* A town's store: a home keep's own, a region town's its region's (MK is rebuilt, never saved). */
static uint16_t *store_of(int i)
{
    keep_t *k = i >= 0 && i < KEEPS_ALL ? K(i) : NULL;
    return !k || !k->on ? NULL : i < MAX_KEEPS ? k->store : march_store_of(i - MAX_KEEPS);
}

int keep_bite(int i, int n)
{
    uint16_t *st = store_of(i);
    if (!st) return -1;
    int r = 0;
    for (int q = 1; q < NKR; q++) if (st[q] > st[r]) r = q;
    if (st[KR_CROP]) r = KR_CROP;          /* a hunter takes the food first: what it came for */
    st[r] = (uint16_t)(st[r] > n ? st[r] - n : 0);
    return r;
}

void keep_pay(int i, int days)
{
    uint16_t *st = store_of(i);
    if (!st) return;
    uint16_t y[NKR];
    keep_land_yield(i, y);
    for (int r = 0; r < NKR; r++) { int v = st[r] + y[r] * days; st[r] = (uint16_t)(v > 9999 ? 9999 : v); }
}

void keep_store_add(int i, int r, int n)
{
    uint16_t *st = store_of(i);
    if (st) { int v = st[r] + n; st[r] = (uint16_t)(v > 9999 ? 9999 : v); }
}

/* Holding a BEACON in survival: the site where the player stands, before placing it. The site's yield is
   worked out once per lattice cell: keep_hud_prep does it before the frame's parts are drawn (the board's
   cores would both find it stale, and make the world's columns for it on top of each other). */
static bool hud_cell(int *cx, int *cz)
{
    if (!P.inv[P.sel].n || P.inv[P.sel].id != BEACON) return false;
    int ring, sector;
    if (march_at(ffloor(P.x), ffloor(P.z), &ring, &sector) != MS_HOME) return false;   /* (a march's HUD instead) */
    *cx = ffloor(P.x) / LAT, *cz = ffloor(P.z) / LAT;
    return true;
}

void keep_hud_prep(void)
{
    int cx, cz;
    if (hud_cell(&cx, &cz) && (cx != hud_cx || cz != hud_cz)) { keep_site(ffloor(P.x), ffloor(P.z), hud_site, &hud_shared); hud_cx = cx; hud_cz = cz; }
}

bool keep_hud(char l[3][48], int *col)
{
    hud_on = 0;
    int cx, cz;
    if (!hud_cell(&cx, &cz)) return false;
    keep_hud_prep();
    hud_on = 1;
    ui_fmt(l[0], 48, "A DAY HERE: %d LOG %d COBBLE %d IRON %d WHEAT", hud_site[0], hud_site[1], hud_site[2], hud_site[3]);
    ui_fmt(l[1], 48, "HELD BY YOUR TOWNS: %d%%   HUNTERS: A PACK OF %d", hud_shared, dark_pack_at(ffloor(P.x), ffloor(P.z)));
    ui_fmt(l[2], 48, "PLACE IT TO BUILD TOWN %d (COSTS X%d.%02d)", keeps_n() + 1, tierp(keeps_n() + 1) / 100, tierp(keeps_n() + 1) % 100);
    *col = hud_shared >= 50;
    return true;
}

uint32_t keep_sig(void)
{
    if (!hud_on) return 0;
    uint32_t h = 2166136261u;
    int v[7] = {hud_site[0], hud_site[1], hud_site[2], hud_site[3], hud_shared, keeps_n(), dark_pack_at(ffloor(P.x), ffloor(P.z))};
    for (int i = 0; i < 7; i++) h = (h ^ (uint32_t)v[i]) * 16777619u;
    return h | 1u;
}

void keeps_clear(void) { memset(&KP, 0, sizeof KP); memset(unfed, 0, sizeof unfed); hud_cx = 1 << 30; hud_on = 0; }
bool keeps_save(void) { KP.magic = KEEPS_MAGIC; return svc_save_write(&KP, sizeof KP); }
size_t keeps_size(void) { return sizeof KP; }
void keeps_load(bool there)
{
    if (!there || !svc_load_read(&KP, sizeof KP) || KP.magic != KEEPS_MAGIC) memset(&KP, 0, sizeof KP);
    memset(unfed, 0, sizeof unfed);
    hud_cx = 1 << 30; hud_on = 0;
}
size_t keeps_ram(void) { return sizeof KP + sizeof unfed + sizeof hud_site + 4 * sizeof(int); }   /* (the march keeps: marches_ram) */
