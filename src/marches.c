/*
 * marches.c - the forever layers (milestone 12, HISTORY.md): works, marches, roads, charters, records.
 * Capability compounds, stats don't: each layer does a solved chore of the one below for good and opens
 * a new kind of problem. build/balance --works (hal_works.c) fitted every number here before this code.
 *
 * Works.    Any keep can gather (as before) or make TORCHES (wood + ore) or LANTERNS (wood + 2 stone +
 *           2 ore) at its land's rate. Products are the network's (no item). Works never draw the home
 *           network below what open charters ask: the game keeps the books.
 * Marches.  Past the home ring the land is cut into rings of ten marches. Walking into one deals it a
 *           card from a deck (Clash's cycle): two rules of eight, the 28 pairs first, then the 56 triples,
 *           each a kind of land not met in its round. Ring 1 is open; a ring opens with a claim in the one
 *           before. A march is claimed with lanterns (2 + 2 a ring, RICH twice) at a placed BEACON, its
 *           first keep, a ROAD; it holds four keeps on its own tier; farther is richer (+30% a ring) and an
 *           unwatched march's nights send more Glooms (DARK more again).
 * Roads.    A march's store is its own; each of its ROADs carries 3 an hour (0.6 of a median site's
 *           hour a day) to the network at dawn, of everything in proportion.
 * Charters. A claimed march asks for a product and the raw its rules cut most, more a ring out; paid
 *           from the KEEPS tab, the march is mastered and each of its rules once more: what is left of
 *           that rule's penalty halves everywhere. At most two claimed marches wait unmastered.
 * Records.  Your fewest days to master each kind of land (Opus Magnum's histogram, against yourself).
 *
 * The save is one 3,840-byte sector, so the eight newest mastered marches stay live (keeps added and
 * re-tasked); an older one is settled: it sends what its keeps made, as its roads carried it, for good.
 * (The model with LIVE 8 passes the same bands as with every march live.)
 */
#include "lightkeep.h"
#include <math.h>

#define HOME_R    256                      /* the home ring: blocks from spawn */
#define RING_W    256
#define RING_N    10                       /* marches a ring */
#define NRINGS    48
#define NSEEN     20                       /* dealt, not claimed: at most two rings' worth */
#define NSETTLED  32                       /* settled marches' halls kept (hubs); older ones still give */
#define NKIND     84                       /* kinds of land: 28 pairs, 56 triples */
#define CARRY     60                       /* hundredths of a median site's hour a ROAD carries a day */
#define WORK_K    3                        /* works: hundredths a day = WORK_K x (the land's sum, % of median) / 40 */

const char *const march_rule_name[NMRULE] = {"ASH", "SWAMP", "DEEP", "BARE", "RICH", "WILD", "DARK", "FLOOD"};
const char *const march_rule_does[NMRULE] = {
    "ORE X2, NO CROPS", "WOOD X2, STONE HALF", "STONE X2, ORE X1.5, WOOD HALF", "NO WOOD, STONE X1.5",
    "ALL X1.5, TAKING IT X2", "CROPS X2, TOWNS COST X1.5", "ORE X2.5, THE REST X0.8, NIGHTS X2", "CROPS X3, STONE HALF"};
const char *const prod_name[NPROD] = {"TORCH", "LANTERN"};
static const uint16_t RMUL[NMRULE][NKR] = {
    {100, 100, 200, 0}, {200, 50, 100, 100}, {50, 200, 150, 100}, {0, 150, 100, 100},
    {150, 150, 150, 150}, {100, 100, 100, 200}, {80, 80, 250, 80}, {100, 50, 100, 300}};
static const uint16_t UNIT[NKR] = {20, 60, 10, 20};   /* a median site's hour (5 days of keeps.c's DAY_MED) */
const uint16_t works_in[NPROD][NKR] = {{20, 0, 10, 0}, {20, 120, 20, 0}};   /* a unit of wood and ore; wood, 2 stone, 2 ore */

typedef struct { uint8_t ring, sector, set, pad; } seen_t;
typedef struct { int16_t x, z; uint8_t y, kw, prog, pad; } mk_t;            /* kw: kind | work << 2; k[0].pad: held nights (TAKEN at 3) */
typedef struct {
    uint8_t  ring, sector, set, nk, mastered, charter;                       /* charter: product | lacking raw << 1 */
    uint16_t day0, nth;                                                      /* claimed on; the nth mastered */
    uint16_t store[NKR + NPROD];
    mk_t     k[4];
} live_t;
typedef struct { int16_t x, z; uint8_t y, ring, sector, set; } settled_t;   /* ring | 0x80: watched */

static struct {
    uint32_t  magic;
    uint8_t   round, at, master[NMRULE], gift_acc[NKR + NPROD], prog[MAX_KEEPS];
    uint16_t  nth, net[NKR + NPROD], claimed[NRINGS], settled_at, settled_n;
    uint32_t  gift[NKR + NPROD];           /* hundredths a day from the settled marches */
    seen_t    seen[NSEEN];
    live_t    live[NLIVE];
    settled_t settled[NSETTLED];
    uint8_t   record[NKIND];               /* fewest days to master + 1, 0: none */
} MR;
#define MARCHES_MAGIC 0x4D524331u          /* "MRC1" */

static keep_t MK[MARCH_KEEPS];             /* the live marches' keeps as keeps.c sees them (sites computed, not saved) */
static bool mk_stale;                      /* loaded, sites not yet computed (the world's seed comes after) */
#define REGION_SIGN_T 90                  /* frames the region sign stays after you step in: 3 s at 30 fps */
static int hud_id = -1, hud_t, hud_ring = -1;   /* hud_ring: the ring last stood in, -1 not yet (a load) */

static void mul_line(char *t, int n, const uint16_t mul[NKR]);

/* ---------- the land ---------- */

static int hd(float dx, float dz) { float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz; return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f); }

static void place(int x, int z, int *ring, int *sector)
{
    float dx = (float)x + 0.5f - M.sx, dz = (float)z + 0.5f - M.sz, d = sqrtf(dx * dx + dz * dz);
    if (d < HOME_R) { *ring = 0; *sector = 0; return; }
    int r = 1 + (int)((d - HOME_R) / RING_W);
    *ring = r > NRINGS ? NRINGS : r;
    float a = atan2f(dz, dx) / 6.2831853f + 0.31f * (float)*ring;   /* each ring turned: no straight seams */
    a -= floorf(a);
    *sector = (int)(a * RING_N) % RING_N;
}

static int seen_find(int ring, int sector) { for (int i = 0; i < NSEEN; i++) if (MR.seen[i].ring == ring && MR.seen[i].sector == sector) return i; return -1; }
static int live_find(int ring, int sector) { for (int i = 0; i < NLIVE; i++) if (MR.live[i].ring == ring && MR.live[i].sector == sector) return i; return -1; }
static bool is_claimed(int ring, int sector) { return ring >= 1 && MR.claimed[ring - 1] >> sector & 1; }
#define TAKE_NIGHTS 3                      /* held nights at a region's town that take it (milestone 13) */
static bool taken(const live_t *l) { return l->mastered || l->k[0].pad >= TAKE_NIGHTS; }
/* A circle opens when one region of the circle inside it is taken: held TAKE_NIGHTS nights, mastered or finished. */
static bool ring_open(int ring)
{
    if (ring == 1) return true;
    if (ring < 2) return false;
    for (int s = 0; s < 16; s++) if (MR.claimed[ring - 2] >> s & 1) { int l = live_find(ring - 1, s); if (l < 0 || taken(&MR.live[l])) return true; }
    return false;
}
static int open_n(void) { int n = 0; for (int i = 0; i < NLIVE; i++) n += MR.live[i].ring && !MR.live[i].mastered; return n; }

int march_at(int x, int z, int *ring, int *sector)
{
    place(x, z, ring, sector);
    if (!*ring) return MS_HOME;
    if (is_claimed(*ring, *sector)) {
        int l = live_find(*ring, *sector);
        return l < 0 ? MS_SETTLED : MR.live[l].nk >= 4 ? MS_FULL : MS_LIVE;
    }
    if (seen_find(*ring, *sector) < 0) return MS_LOCKED;
    return open_n() >= MARCH_FRONT ? MS_FRONT : MS_OPEN;
}

static int set_of(int ring, int sector)
{
    int i = seen_find(ring, sector);
    if (i >= 0) return MR.seen[i].set;
    i = live_find(ring, sector);
    if (i >= 0) return MR.live[i].set;
    for (int s = 0; s < NSETTLED; s++) if ((MR.settled[s].ring & 0x7F) == ring && MR.settled[s].sector == sector && MR.settled[s].set) return MR.settled[s].set;
    return 0;
}
int march_rules(int x, int z) { int r, s; place(x, z, &r, &s); return r ? set_of(r, s) : 0; }

void march_title(int set, char *out, int n)
{
    out[0] = 0;
    for (int u = 0; u < NMRULE; u++)
        if (set >> u & 1) { int len = (int)strlen(out); ui_fmt(out + len, (size_t)(n - len), "%s%s", len ? " + " : "", march_rule_name[u]); }
}

static float rule_mul(int u, int r)
{
    float m = RMUL[u][r] / 100.0f;
    if (m >= 1) return m;
    float left = 1;
    for (int k = 0; k < MR.master[u]; k++) left *= 0.5f;
    return m + (1 - m) * (1 - left);       /* each mastery halves what is left of the penalty */
}

void march_land(int set, int ring, uint16_t mul[NKR])
{
    for (int r = 0; r < NKR; r++) {
        float m = 1 + 0.3f * (float)(ring - 1);
        for (int u = 0; u < NMRULE; u++) if (set >> u & 1) m *= rule_mul(u, r);
        mul[r] = (uint16_t)(m * 100 + 0.5f);
    }
}

/* ---------- the deck: the 28 pairs, then the 56 triples, each round shuffled ---------- */

static int deck(int round, int at)
{
    uint8_t d[56];
    int n = 0, want = round == 0 ? 2 : 3;
    for (int s = 0; s < 256; s++) if (__builtin_popcount((unsigned)s) == want) d[n++] = (uint8_t)s;
    uint32_t h = (M.seed ^ 0x6D617263u) * 2654435761u + (uint32_t)round * 40503u;
    for (int i = n - 1; i > 0; i--) {
        h ^= h << 13; h ^= h >> 17; h ^= h << 5;
        int j = (int)(h % (uint32_t)(i + 1));
        uint8_t t = d[i]; d[i] = d[j]; d[j] = t;
    }
    return d[at % n];
}

static int kind_index(int set)             /* 0..27 the pairs, 28..83 the triples */
{
    int want = __builtin_popcount((unsigned)set), i = 0;
    for (int s = 0; s < set; s++) i += __builtin_popcount((unsigned)s) == want;
    return want == 2 ? i : want == 3 ? 28 + i : -1;
}

static void deal(int ring, int sector)
{
    int slot = -1;
    for (int i = 0; i < NSEEN && slot < 0; i++) if (!MR.seen[i].ring) slot = i;
    if (slot < 0) return;
    int n = MR.round == 0 ? 28 : 56;
    if (MR.at >= n) { MR.round = (uint8_t)(MR.round < 255 ? MR.round + 1 : 1); MR.at = 0; }
    MR.seen[slot] = (seen_t){(uint8_t)ring, (uint8_t)sector, (uint8_t)deck(MR.round, MR.at++), 0};
}

/* A march you stand in (or place a BEACON in) is dealt, if its ring is open. */
static void see(int x, int z)
{
    int ring, sector;
    place(x, z, &ring, &sector);
    if (ring && !is_claimed(ring, sector) && seen_find(ring, sector) < 0 && ring_open(ring)) deal(ring, sector);
}

int march_claim_cost(int x, int z)
{
    int ring, sector;
    place(x, z, &ring, &sector);
    return (2 + 2 * ring) * (set_of(ring, sector) >> MR_RICH & 1 ? 2 : 1);
}

/* ---------- the live marches' keeps ---------- */

static void mk_load(int l, int j)          /* MK from the saved record; its land: what no keep before it holds */
{
    keep_t *k = &MK[l * 4 + j];
    const mk_t *m = &MR.live[l].k[j];
    memset(k, 0, sizeof *k);
    if (j >= MR.live[l].nk) return;
    keep_site(m->x, m->z, k->site, NULL);
    k->x = m->x; k->z = m->z; k->y = m->y; k->kind = m->kw & 3; k->work = m->kw >> 2; k->on = 1;
}
static void mk_fresh(void)
{
    if (!mk_stale) return;
    mk_stale = false;
    memset(MK, 0, sizeof MK);
    for (int l = 0; l < NLIVE; l++) for (int j = 0; j < 4; j++) if (MR.live[l].ring) mk_load(l, j);
}

keep_t *march_keep(int j) { mk_fresh(); return j >= 0 && j < MARCH_KEEPS ? &MK[j] : NULL; }
int march_of_keep(int j) { return j / 4; }
uint16_t *march_store_of(int j) { return MR.live[j / 4].store; }

void march_keep_work(int j, int work)
{
    mk_t *m = &MR.live[j / 4].k[j % 4];
    m->kw = (uint8_t)((m->kw & 3) | work << 2);
    m->prog = 0;
    MK[j].work = (uint8_t)work;
}
uint8_t *works_prog(int i) { return i < MAX_KEEPS ? &MR.prog[i] : &MR.live[(i - MAX_KEEPS) / 4].k[(i - MAX_KEEPS) % 4].prog; }

int march_keep_cost_mul(int x, int z, int *tier)
{
    int ring, sector, s = march_at(x, z, &ring, &sector);
    if (s != MS_LIVE && s != MS_FULL) return 0;
    const live_t *l = &MR.live[live_find(ring, sector)];
    *tier = l->nk + 1;
    return l->set >> MR_WILD & 1 ? 150 : 100;
}

static bool watched(const live_t *l) { for (int j = 0; j < l->nk; j++) if ((l->k[j].kw & 3) == KD_WATCH) return true; return false; }

static int charter_byte(int set, int ring, int sector)   /* the raw its rules cut most, and a product */
{
    float lo = 1e9f;
    int lack = 0;
    for (int r = 0; r < NKR; r++) {
        float m = 1;
        for (int u = 0; u < NMRULE; u++) if (set >> u & 1) m *= RMUL[u][r] / 100.0f;
        if (m < lo) lo = m, lack = r;
    }
    return (int)(((M.seed >> 3 ^ (uint32_t)(ring * 7 + sector)) * 2654435761u >> 31) & 1) | lack << 1;
}

static int charter_amount(const live_t *l, int r)   /* r < NKR: the raw it asks; NKR + p: the product */
{
    int p = l->charter & 1, lack = l->charter >> 1;
    if (r == NKR + p) return 3 + 2 * l->ring;
    if (r == lack) return (4 + 3 * l->ring) * UNIT[lack];
    return 0;
}

void march_charter_at(int x, int z, uint16_t raw[NKR], uint16_t prod[NPROD])
{
    live_t l;
    memset(&l, 0, sizeof l);
    int ring, sector;
    place(x, z, &ring, &sector);
    l.ring = (uint8_t)ring;
    l.charter = (uint8_t)charter_byte(set_of(ring, sector), ring, sector);
    for (int r = 0; r < NKR; r++) raw[r] = ring ? (uint16_t)charter_amount(&l, r) : 0;
    for (int p = 0; p < NPROD; p++) prod[p] = ring ? (uint16_t)charter_amount(&l, NKR + p) : 0;
}

int march_night_open(int x, int z)         /* a march's nights without a WATCH, before it is claimed */
{
    int ring, sector;
    place(x, z, &ring, &sector);
    int n = ring + (set_of(ring, sector) >> MR_DARK & 1 ? ring >> MR.master[MR_DARK] : 0);
    return n > 6 ? 6 : n;
}

int march_held(int x, int z)
{
    int ring, sector;
    place(x, z, &ring, &sector);
    int l = ring ? live_find(ring, sector) : -1;
    return l < 0 ? -1 : taken(&MR.live[l]) ? TAKE_NIGHTS : MR.live[l].k[0].pad;
}

void march_night_held(int x, int z)
{
    int ring, sector;
    place(x, z, &ring, &sector);
    int li = ring ? live_find(ring, sector) : -1;
    if (li < 0 || taken(&MR.live[li])) return;
    live_t *l = &MR.live[li];
    if (++l->k[0].pad < TAKE_NIGHTS) return;
    char a[48];
    march_title(l->set, a, sizeof a);
    ui_fmt(a + strlen(a), sizeof a - strlen(a), " IS SAFE");   /* (TAKE on screen is the claim) */
    toast(a, ring < NRINGS ? "THE NEXT CIRCLE IS OPEN" : "THE LAST CIRCLE IS YOURS");
    trail(TK_TAKE, ring);
}

bool march_claim(int x, int y, int z)
{
    int ring, sector;
    if (march_at(x, z, &ring, &sector) != MS_OPEN || get(x, y, z) != BEACON || keep_at(x, y, z) >= 0) return false;
    int slot = -1;
    for (int i = 0; i < NLIVE && slot < 0; i++) if (!MR.live[i].ring) slot = i;
    uint16_t raw[NKR] = {0}, prod[NPROD] = {0};
    prod[NP_LANTERN] = (uint16_t)march_claim_cost(x, z);
    if (slot < 0 || !net_pay(raw, prod)) return false;
    int si = seen_find(ring, sector), set = MR.seen[si].set;
    memset(&MR.seen[si], 0, sizeof MR.seen[si]);
    live_t *l = &MR.live[slot];
    memset(l, 0, sizeof *l);
    l->ring = (uint8_t)ring; l->sector = (uint8_t)sector; l->set = (uint8_t)set; l->nk = 1; l->day0 = (uint16_t)M.day;
    l->charter = (uint8_t)charter_byte(set, ring, sector);
    l->k[0] = (mk_t){(int16_t)x, (int16_t)z, (uint8_t)y, KD_ROAD, 0, 0};
    MR.claimed[ring - 1] |= (uint16_t)(1u << sector);
    mk_load(slot, 0);
    trail(TK_CLAIM, ring);
    return true;
}

bool march_found(int x, int y, int z, int kind)
{
    int ring, sector;
    if (march_at(x, z, &ring, &sector) != MS_LIVE || get(x, y, z) != BEACON || keep_at(x, y, z) >= 0 || !keep_afford(kind, x, z)) return false;
    int li = live_find(ring, sector);
    live_t *l = &MR.live[li];
    uint16_t c[NKR];
    keep_cost(kind, x, z, c);
    for (int r = 0; r < NKR; r++) {        /* the bag first, then the march's store */
        int need = c[r], b = inv_count(keep_res_item[r]), t = need < b ? need : b;
        if (t) inv_take(keep_res_item[r], t);
        l->store[r] = (uint16_t)(l->store[r] - (need - t));
    }
    l->k[l->nk] = (mk_t){(int16_t)x, (int16_t)z, (uint8_t)y, (uint8_t)kind, 0, 0};
    mk_load(li, l->nk++);
    trail(TK_KEEP, kind);
    return true;
}

int march_keep_have(int r, int x, int z)
{
    int ring, sector, s = march_at(x, z, &ring, &sector);
    if (s != MS_LIVE && s != MS_FULL) return -1;
    return MR.live[live_find(ring, sector)].store[r];
}

bool march_settled_near(float x, float z, int *d)
{
    bool any = false;
    for (int i = 0; i < NSETTLED; i++)
        if (MR.settled[i].ring) { int e = hd(x - MR.settled[i].x, z - MR.settled[i].z); if (!any || e < *d) *d = e; any = true; }
    return any;
}

int march_night_add(float x, float z)
{
    int ring, sector, s = march_at(ffloor(x), ffloor(z), &ring, &sector), set = set_of(ring, sector);
    if (s == MS_LIVE || s == MS_FULL) { if (watched(&MR.live[live_find(ring, sector)])) return 0; }
    else if (s == MS_SETTLED) {
        for (int i = 0; i < NSETTLED; i++) if ((MR.settled[i].ring & 0x7F) == ring && MR.settled[i].sector == sector) { if (MR.settled[i].ring & 0x80) return 0; break; }
    } else return 0;
    int n = ring + (set >> MR_DARK & 1 ? ring >> MR.master[MR_DARK] : 0);
    return n > 6 ? 6 : n;
}

/* ---------- the network: the bag, the home keeps' stores, what the roads brought; the products ---------- */

int net_have(int r) { return r < NKR ? keep_have(r) : MR.net[r]; }
void net_add_raw(int r, int n) { int v = MR.net[r] + n; MR.net[r] = (uint16_t)(v < 0 ? 0 : v > 60000 ? 60000 : v); }
int net_raw(int r) { return MR.net[r]; }

bool net_pay(const uint16_t raw[NKR], const uint16_t prod[NPROD])
{
    for (int r = 0; r < NKR; r++) if (keep_have(r) < raw[r]) return false;
    for (int p = 0; p < NPROD; p++) if (MR.net[NKR + p] < prod[p]) return false;
    for (int r = 0; r < NKR; r++) { int left = raw[r] - keep_draw(r, raw[r], true); net_add_raw(r, -left); }
    for (int p = 0; p < NPROD; p++) MR.net[NKR + p] = (uint16_t)(MR.net[NKR + p] - prod[p]);
    return true;
}

/* ---------- works ---------- */

int works_rate(int i)
{
    uint16_t y[NKR];
    const keep_t *k = keep_get(i);
    if (!k) return 0;
    if (i < MAX_KEEPS) memcpy(y, k->site, sizeof y);
    else { const live_t *l = &MR.live[(i - MAX_KEEPS) / 4]; uint16_t mul[NKR]; march_land(l->set, l->ring, mul); for (int r = 0; r < NKR; r++) y[r] = (uint16_t)(k->site[r] * mul[r] / 100); }
    static const uint16_t med[NKR] = {4, 12, 2, 4};
    int u = 0;
    for (int r = 0; r < NKR; r++) u += y[r] * 100 / med[r];
    int v = WORK_K * u / 40;
    return v > 150 ? 150 : v;
}

int works_reserve(int r)
{
    int n = 0;
    for (int i = 0; i < NLIVE; i++) if (MR.live[i].ring && !MR.live[i].mastered) n += charter_amount(&MR.live[i], r);
    return n;
}

static int net_free(int r) { int v = keep_stores(r) + MR.net[r] - works_reserve(r); return v < 0 ? 0 : v; }

static void work_home(int i, int p)
{
    uint8_t *pg = works_prog(i);
    int v = *pg + works_rate(i);
    while (v >= 100) {
        bool ok = true;
        for (int r = 0; r < NKR; r++) ok &= net_free(r) >= works_in[p][r];
        if (!ok) { v = 100; break; }
        for (int r = 0; r < NKR; r++) { int left = works_in[p][r] - keep_draw(r, works_in[p][r], false); net_add_raw(r, -left); }
        MR.net[NKR + p]++;
        v -= 100;
    }
    *pg = (uint8_t)v;
}

static void work_march(int i, int p, uint16_t *st)
{
    uint8_t *pg = works_prog(i);
    int v = *pg + works_rate(i);
    while (v >= 100) {
        bool ok = true;
        for (int r = 0; r < NKR; r++) ok &= st[r] >= works_in[p][r];
        if (!ok) { v = 100; break; }
        for (int r = 0; r < NKR; r++) st[r] = (uint16_t)(st[r] - works_in[p][r]);
        if (st[NKR + p] < 9999) st[NKR + p]++;
        v -= 100;
    }
    *pg = (uint8_t)v;
}

/* A product's next price: the cheapest claim on offer, or what an open charter asks. */
int works_wait(char *what, int n)
{
    int best = -2;
    what[0] = 0;
    for (int p = NP_LANTERN; p >= 0; p--) {
        int need = 0;
        char t[40] = "";
        if (p == NP_LANTERN && open_n() < MARCH_FRONT)
            for (int i = 0; i < NSEEN; i++)
                if (MR.seen[i].ring) {
                    int c = (2 + 2 * MR.seen[i].ring) * (MR.seen[i].set >> MR_RICH & 1 ? 2 : 1);
                    if (!need || c < need) { need = c; ui_fmt(t, sizeof t, "TAKING ONE (%d LANTERNS)", c); }
                }
        for (int i = 0; i < NLIVE; i++)
            if (MR.live[i].ring && !MR.live[i].mastered && (MR.live[i].charter & 1) == p) {
                int c = charter_amount(&MR.live[i], NKR + p);
                if (!need || c < need) { need = c; ui_fmt(t, sizeof t, "MASTERING ONE (%d %s)", c, p ? "LANTERNS" : "TORCHES"); }
            }
        if (!need) continue;
        int have = MR.net[NKR + p], rate = 0, d;
        for (int i = 0; i < MAX_KEEPS; i++) { const keep_t *k = keep_get(i); if (k && k->work == KW_TORCH + p) rate += works_rate(i); }
        if (have >= need) d = 0;
        else if (!rate) d = -1;
        else d = ((need - have) * 100 + rate - 1) / rate;
        if (best == -2 || (d >= 0 && (best < 0 || d < best)) ) { best = d; ui_fmt(what, (size_t)n, "%s", t); if (d < 0) ui_fmt(what, (size_t)n, "%s: NO TOWN MAKES %s", t, p ? "LANTERNS" : "TORCHES"); }
    }
    return best == -2 ? -3 : best;
}

/* ---------- dawn ---------- */

static void settle(int li);

void marches_dawn(void)
{
    mk_fresh();
    for (int l = 0; l < NLIVE; l++) {      /* the marches: gather, work, the roads carry */
        live_t *m = &MR.live[l];
        if (!m->ring) continue;
        int roads = 0;
        for (int j = 0; j < m->nk; j++) {
            int i = MAX_KEEPS + l * 4 + j;
            roads += (MK[l * 4 + j].kind == KD_ROAD) + tame_carry(i);   /* a tame SWIMMER carries as a ROAD town does */
            if (MK[l * 4 + j].work) continue;
            uint16_t y[NKR];
            keep_land_yield(i, y);
            for (int r = 0; r < NKR; r++) { int v = m->store[r] + y[r]; m->store[r] = (uint16_t)(v > 9999 ? 9999 : v); }
        }
        for (int j = 0; j < m->nk; j++) if (MK[l * 4 + j].work) work_march(MAX_KEEPS + l * 4 + j, MK[l * 4 + j].work - 1, m->store);
        uint32_t tot = 0, cap = (uint32_t)(CARRY * roads);
        for (int r = 0; r < NKR; r++) tot += m->store[r] * 100u / UNIT[r];
        for (int p = 0; p < NPROD; p++) tot += m->store[NKR + p] * 100u;
        if (!tot) continue;
        for (int r = 0; r < NKR + NPROD; r++) {
            uint32_t mv = cap >= tot ? m->store[r] : (uint32_t)((uint64_t)m->store[r] * cap / tot);
            m->store[r] = (uint16_t)(m->store[r] - mv);
            if (r < NKR) net_add_raw(r, (int)mv); else MR.net[r] = (uint16_t)(MR.net[r] + mv > 60000 ? 60000 : MR.net[r] + mv);
        }
    }
    for (int i = 0; i < MAX_KEEPS; i++) {  /* the home works, after the day's gathering */
        const keep_t *k = keep_get(i);
        if (k && k->work) work_home(i, k->work - 1);
    }
    for (int r = 0; r < NKR + NPROD; r++) { /* the settled marches' gifts */
        uint32_t v = MR.gift_acc[r] + MR.gift[r];
        if (r < NKR) net_add_raw(r, (int)(v / 100)); else MR.net[r] = (uint16_t)(MR.net[r] + v / 100 > 60000 ? 60000 : MR.net[r] + v / 100);
        MR.gift_acc[r] = (uint8_t)(v % 100);
    }
}

/* ---------- charters, mastery, records ---------- */

int marches_rows(void)
{
    int n = 0;
    for (int i = 0; i < NLIVE; i++) n += MR.live[i].ring && !MR.live[i].mastered;
    for (int i = 0; i < NSEEN; i++) n += MR.seen[i].ring != 0;
    return n;
}

static int row_ref(int i, bool *live)      /* row i: a live index or a seen index */
{
    for (int l = 0; l < NLIVE; l++) if (MR.live[l].ring && !MR.live[l].mastered && !i--) { *live = true; return l; }
    for (int s = 0; s < NSEEN; s++) if (MR.seen[s].ring && !i--) { *live = false; return s; }
    return -1;
}

static void centre(int ring, int sector, int *x, int *z)
{
    float a = ((float)sector + 0.5f) / RING_N - 0.31f * (float)ring, d = HOME_R + RING_W * ((float)ring - 0.5f);
    a *= 6.2831853f;
    *x = (int)(M.sx + cosf(a) * d); *z = (int)(M.sz + sinf(a) * d);
}

bool march_row(int i, int *set, int *ring, int *sector, int *state, int *x, int *z)
{
    bool live;
    int k = row_ref(i, &live);
    if (k < 0) return false;
    if (live) {
        const live_t *l = &MR.live[k];
        *set = l->set; *ring = l->ring; *sector = l->sector; *state = MS_LIVE; *x = l->k[0].x; *z = l->k[0].z;
    } else {
        const seen_t *s = &MR.seen[k];
        *set = s->set; *ring = s->ring; *sector = s->sector; *state = open_n() >= MARCH_FRONT ? MS_FRONT : MS_OPEN;
        centre(s->ring, s->sector, x, z);
    }
    return true;
}

void march_charter(int i, uint16_t raw[NKR], uint16_t prod[NPROD])
{
    bool live;
    int k = row_ref(i, &live);
    memset(raw, 0, sizeof(uint16_t) * NKR); memset(prod, 0, sizeof(uint16_t) * NPROD);
    if (k < 0 || !live) return;
    for (int r = 0; r < NKR; r++) raw[r] = (uint16_t)charter_amount(&MR.live[k], r);
    for (int p = 0; p < NPROD; p++) prod[p] = (uint16_t)charter_amount(&MR.live[k], NKR + p);
}

int march_days(int i) { bool live; int k = row_ref(i, &live); return k >= 0 && live ? (int)(uint16_t)(M.day - MR.live[k].day0) : 0; }
int march_record(int set) { int k = kind_index(set); return k >= 0 && MR.record[k] ? MR.record[k] - 1 : -1; }
int march_mastered(int rule) { return MR.master[rule]; }
int marches_claimed(void) { int n = 0; for (int r = 0; r < NRINGS; r++) n += __builtin_popcount(MR.claimed[r]); return n; }

bool march_deliver(int i)
{
    bool live;
    int k = row_ref(i, &live);
    if (k < 0 || !live) return false;
    uint16_t raw[NKR], prod[NPROD];
    march_charter(i, raw, prod);
    if (!net_pay(raw, prod)) return false;
    live_t *l = &MR.live[k];
    l->mastered = 1; l->nth = ++MR.nth;
    for (int u = 0; u < NMRULE; u++) if (l->set >> u & 1 && MR.master[u] < 255) MR.master[u]++;
    int days = (uint16_t)(M.day - l->day0), ki = kind_index(l->set), was = ki >= 0 && MR.record[ki] ? MR.record[ki] - 1 : -1;
    if (ki >= 0 && (was < 0 || days < was)) MR.record[ki] = (uint8_t)(days > 254 ? 255 : days + 1);
    char a[48], b[48];
    march_title(l->set, a, sizeof a);
    ui_fmt(a + strlen(a), sizeof a - strlen(a), " MASTERED IN %d DAY%s", days, days == 1 ? "" : "S");
    if (was < 0) ui_fmt(b, sizeof b, "EVERYWHERE, ITS BAD RULE HURTS HALF");
    else if (days < was) ui_fmt(b, sizeof b, "A NEW RECORD (WAS %d)", was);
    else ui_fmt(b, sizeof b, "YOUR RECORD FOR THIS LAND: %d", was);
    toast(a, b);
    trail(TK_MASTER, l->ring);
    int mastered = 0, old = -1;            /* more than eight live mastered: the oldest settles */
    for (int m = 0; m < NLIVE; m++)
        if (MR.live[m].ring && MR.live[m].mastered) { mastered++; if (old < 0 || MR.live[m].nth < MR.live[old].nth) old = m; }
    if (mastered > NLIVE - MARCH_FRONT) settle(old);
    return true;
}

/* What its keeps make a day, as its roads carry it, from now on to the network; its store goes there now. */
static void settle(int li)
{
    mk_fresh();
    live_t *l = &MR.live[li];
    uint32_t out[NKR + NPROD] = {0}, tot = 0, cap = 0;
    for (int j = 0; j < l->nk; j++) {
        cap += MK[li * 4 + j].kind == KD_ROAD ? CARRY : 0;
        if (MK[li * 4 + j].work) continue;
        uint16_t y[NKR];
        keep_land_yield(MAX_KEEPS + li * 4 + j, y);
        for (int r = 0; r < NKR; r++) out[r] += y[r];
    }
    for (int j = 0; j < l->nk; j++) {
        int p = MK[li * 4 + j].work - 1;
        if (p < 0) continue;
        uint32_t can = (uint32_t)works_rate(MAX_KEEPS + li * 4 + j);   /* hundredths a day, as its land's raw allows */
        for (int r = 0; r < NKR; r++) if (works_in[p][r]) { uint32_t c = out[r] * 100 / works_in[p][r]; if (c < can) can = c; }
        for (int r = 0; r < NKR; r++) out[r] -= works_in[p][r] * can / 100;
        out[NKR + p] += can;               /* (products in hundredths) */
    }
    for (int r = 0; r < NKR; r++) { out[r] *= 100; tot += out[r] / UNIT[r]; }
    for (int p = 0; p < NPROD; p++) tot += out[NKR + p];
    for (int r = 0; r < NKR + NPROD; r++) {
        uint32_t g = tot > cap ? (uint32_t)((uint64_t)out[r] * cap / tot) : out[r];
        MR.gift[r] += g;
        if (r < NKR) net_add_raw(r, l->store[r]); else MR.net[r] = (uint16_t)(MR.net[r] + l->store[r] > 60000 ? 60000 : MR.net[r] + l->store[r]);
    }
    settled_t *s = &MR.settled[MR.settled_at];
    *s = (settled_t){l->k[0].x, l->k[0].z, l->k[0].y, (uint8_t)(l->ring | (watched(l) ? 0x80 : 0)), l->sector, l->set};
    MR.settled_at = (uint16_t)((MR.settled_at + 1) % NSETTLED);
    if (MR.settled_n < 65535) MR.settled_n++;
    memset(l, 0, sizeof *l);
    for (int j = 0; j < 4; j++) memset(&MK[li * 4 + j], 0, sizeof(keep_t));
}

/* ---------- the edges, in the world ----------
 * The region the player stands in, as geometry: render.c draws its four sides as a seam of light in the
 * ground (the side met per ray column, the ground's distance to it measured there): nothing is stored here. */
bool march_region(region_t *g)
{
    int ring, sector;
    place((int)floorf(P.x), (int)floorf(P.z), &ring, &sector);
    g->sx = M.sx; g->sz = M.sz;
    int ms = march_at((int)floorf(P.x), (int)floorf(P.z), &ring, &sector);
    g->state = ms == MS_HOME ? 3 : ms == MS_LOCKED ? 0 : ms == MS_OPEN || ms == MS_FRONT ? 1 : 2;
    if (!ring) { g->r0 = 0; g->r1 = HOME_R; g->wedge = false; g->a0 = g->a1 = 0; return true; }
    g->r0 = (float)(HOME_R + (ring - 1) * RING_W); g->r1 = g->r0 + RING_W;
    g->a0 = ((float)sector / RING_N - 0.31f * (float)ring) * 6.2831853f;
    g->a1 = g->a0 + 6.2831853f / RING_N;
    g->wedge = true;
    return true;
}

bool march_goal(int *x, int *z, int *town)
{
    int px = (int)floorf(P.x), pz = (int)floorf(P.z), ring, sector, s = march_at(px, pz, &ring, &sector);
    float best = 1e30f;
    if (s == MS_OPEN) {                                   /* here: short of lanterns, a town to set; else nothing to find */
        if (MR.net[NKR + NP_LANTERN] >= march_claim_cost(px, pz)) return false;
        for (int i = 0; i < MAX_KEEPS; i++) {
            const keep_t *k = keep_get(i);
            float d = k ? (k->x - P.x) * (k->x - P.x) + (k->z - P.z) * (k->z - P.z) : 1e30f;
            if (d < best) best = d, *x = k->x, *z = k->z;
        }
        *town = 1;
        return best < 1e30f;
    }
    for (int r = 1; r <= NRINGS; r++)
        for (int c = 0; c < RING_N; c++) {                /* each region's middle, tested by asking what stands there */
            float a = (((float)c + 0.5f) / RING_N - 0.31f * (float)r) * 6.2831853f, rad = (float)(HOME_R + r * RING_W) - RING_W / 2;
            int cx = (int)(M.sx + rad * cosf(a)), cz = (int)(M.sz + rad * sinf(a)), r2, c2;
            float d = (cx - P.x) * (cx - P.x) + (cz - P.z) * (cz - P.z);
            if (d < best && march_at(cx, cz, &r2, &c2) == MS_OPEN && r2 == r && c2 == c) best = d, *x = cx, *z = cz;
        }
    *town = 0;
    return best < 1e30f;
}

/* The seam's breath: 8 steps over 64 frames (about 2 s), the same in render.c. */
int march_wall_phase(void) { return (int)(M.frames >> 3 & 7); }

/* Blocks from the player to the nearest of the region's four sides (the player stands inside it: the
   straight sides' distance is across them, the arcs' is from their ring). */
static float region_near(const region_t *g)
{
    float dx = P.x - g->sx, dz = P.z - g->sz;
    float d = sqrtf(dx * dx + dz * dz);
    if (!g->wedge) return fabsf(d - g->r1);
    float c0 = cosf(g->a0), s0 = sinf(g->a0), c1 = cosf(g->a1), s1 = sinf(g->a1);
    float m = fabsf(-s0 * dx + c0 * dz), q = fabsf(-s1 * dx + c1 * dz);   /* the two straight sides */
    if (q < m) m = q;
    q = fabsf(d - g->r0); if (q < m) m = q;                                /* its two arcs */
    q = fabsf(d - g->r1); if (q < m) m = q;
    return m;
}

/* What the seam shows besides the camera: its colour, and its breath when it lies in the drawn ground. */
uint32_t march_wall_sig(void)
{
    region_t g;
    if (!march_region(&g)) return 0;
    uint32_t sig = 1u + (uint32_t)g.state;
    if (region_near(&g) < 34.0f) sig += (uint32_t)march_wall_phase() * 16u;   /* (the window is 48 wide: its corner is 34 blocks away) */
    return sig;
}

/* ---------- walking in: the deal, the HUD ---------- */

void marches_tick(uint32_t frame)
{
    if (frame % 15) return;
    int x = ffloor(P.x), z = ffloor(P.z), ring, sector;
    see(x, z);
    place(x, z, &ring, &sector);
    int id = ring ? ring * RING_N + sector : -1;
    if (id != hud_id) {
        if (hud_ring >= 0) { sfx_degree(SFX_BELL, ring > hud_ring ? 3 : ring < hud_ring ? -3 : 0); trail(TK_EDGE, ring); }   /* answer: the edge crossed */
        hud_id = id; hud_t = ring ? REGION_SIGN_T : 0;
    }
    else if (hud_t > 0) hud_t -= 15;
    hud_ring = ring;
}
void march_see(int x, int z) { see(x, z); }

void march_land_text(int set, int ring, char *t, int n)
{
    uint16_t mul[NKR];
    march_land(set, ring, mul);
    mul_line(t, n, mul);
}

static void mul_line(char *t, int n, const uint16_t mul[NKR])
{
    static const char *const w[NKR] = {"WOOD", "STONE", "ORE", "CROPS"};
    t[0] = 0;
    for (int r = 0; r < NKR; r++) {
        int len = (int)strlen(t);
        if (mul[r] % 100) ui_fmt(t + len, (size_t)(n - len), "%s%s X%d.%d", len ? " " : "", w[r], mul[r] / 100, mul[r] % 100 / 10);
        else ui_fmt(t + len, (size_t)(n - len), "%s%s X%d", len ? " " : "", w[r], mul[r] / 100);
    }
}

bool march_hud(char l[3][48], int *col)
{
    int x = ffloor(P.x), z = ffloor(P.z), ring, sector, s = march_at(x, z, &ring, &sector);
    bool beacon = P.inv[P.sel].n && P.inv[P.sel].id == BEACON;
    if (!ring || (!beacon && hud_t <= 0)) return false;
    int set = set_of(ring, sector);
    char t[40];
    uint16_t mul[NKR];
    *col = 0;
    if (s == MS_LOCKED) {
        ui_fmt(l[0], 48, "A REGION YOU CANNOT REACH YET");
        ui_fmt(l[1], 48, "OWN A REGION IN CIRCLE %d FIRST", ring - 1);
        ui_fmt(l[2], 48, "HUNTERS HERE: A PACK OF %d", dark_pack_at(ffloor(P.x), ffloor(P.z)));
        *col = 1;
        return true;
    }
    march_title(set, t, sizeof t);
    march_land(set, ring, mul);
    mul_line(l[1], 48, mul);                 /* at most 38 letters: a longer line shrinks the whole panel to 1x */
    if (s == MS_OPEN || s == MS_FRONT) {
        ui_fmt(l[0], 48, "NEW %dX%d REGION: %s", (int)((float)(HOME_R + ring * RING_W - RING_W / 2) * (6.2831853f / RING_N) / 10.0f) * 10, RING_W, t);
        int c = march_claim_cost(x, z), have = MR.net[NKR + NP_LANTERN];
        if (s == MS_FRONT) ui_fmt(l[2], 48, "MASTER AN OPEN REGION FIRST (%d OPEN)", MARCH_FRONT), *col = 1;
        else if (have < c) ui_fmt(l[2], 48, "NEED %d LANTERNS (HAVE %d): SET A TOWN", c, have), *col = 1;   /* PAUSE, PLAN, TOWNS: A (menus_goals.c) */
        else ui_fmt(l[2], 48, "BEACON HERE: %d LANTERNS (YOU HAVE %d)", c, have);
    } else if (s == MS_SETTLED) {
        ui_fmt(l[0], 48, "YOUR FINISHED %s REGION", t);
        ui_fmt(l[2], 48, "IT SENDS WHAT IT MAKES TO YOUR TOWNS");
    } else {
        const live_t *lv = &MR.live[live_find(ring, sector)];
        ui_fmt(l[0], 48, "YOUR %s REGION%s", t, lv->mastered ? ", MASTERED" : "");
        int n = march_night_add(P.x, P.z);
        if (n) ui_fmt(l[2], 48, "TOWNS %d/4 NIGHTS +%d GLOOMS NO GUARD", lv->nk, n), *col = 1;
        else ui_fmt(l[2], 48, "TOWNS %d/4   STORED: %d LOG %d IRON", lv->nk, lv->store[KR_WOOD], lv->store[KR_ORE]);
    }
    return true;
}

uint32_t march_sig(void)                   /* what the HUD shows, exactly */
{
    char l[3][48];
    int col;
    if (!march_hud(l, &col)) return 0;
    uint32_t h = 2166136261u ^ (uint32_t)col;
    for (int i = 0; i < 3; i++) for (const char *c = l[i]; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    return h | 1u;
}

/* ---------- the save ---------- */

void marches_clear(void) { memset(&MR, 0, sizeof MR); memset(MK, 0, sizeof MK); mk_stale = false; hud_id = -1; hud_t = 0; hud_ring = -1; }
bool marches_save(void) { MR.magic = MARCHES_MAGIC; return svc_save_write(&MR, sizeof MR); }
size_t marches_size(void) { return sizeof MR; }
void marches_load(bool there)
{
    if (!there || !svc_load_read(&MR, sizeof MR) || MR.magic != MARCHES_MAGIC) memset(&MR, 0, sizeof MR);
    hud_id = -1; hud_t = 0; hud_ring = -1;
    memset(MK, 0, sizeof MK);
    mk_stale = true;
}
size_t marches_ram(void) { return sizeof MR + sizeof MK + 8 * sizeof(int); }
