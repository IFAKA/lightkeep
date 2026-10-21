/*
 * siege.c - the dark (milestone 13, PLAN.md section 4): the nights at a town, against a dark that breeds.
 *
 * Each town has four nests (N, E, S, W, 48-64 blocks out) and a straight trail from each to its BEACON; the
 * mouth is the 3 blocks where a trail crosses the town's border (DK_TOWN_R out). A mouth's defence is read
 * from its blocks: water in it WATER, else filled 2 high WALL, else lit to 6 or more LIGHT, else OPEN. At
 * night, at the town the player is at, R raiders come down each trail (drawn from its nest's mix); at the
 * mouth each is tested (dark_pass): through, it walks to the store and bites; a HULK in water sinks; the rest
 * turn back. A HULK through a WALL breaks its top middle block. After the player has changed a mouth, a
 * raider arriving where the player stands goes, 3 times in 10, round the town to a mouth it passes (the
 * push). At dawn the nests breed from what got through, the book splits the night into luck and choices,
 * and a held night (5 bites or fewer) pays 3 days of the town's yield, else 1. Only nights played breed.
 *
 * The rules themselves are the pure dark_* functions at the end, shared with build/dark (hal_dark.c).
 */
#include "lightkeep.h"
#include <math.h>

#define SIEGE_R    32                      /* blocks from the beacon: the night comes while the player is this near */
#define DK_SPAWN   18                      /* raiders appear on their trail this far out */
#define DK_GONE    24                      /* and are gone (home, or turned back) past this */
#define DK_AT_ONCE 4                       /* raiders out at once */
#define DK_HELD    5                       /* bites or fewer: a held night */

static const int8_t sdx[4] = { 0, 1, 0, -1 }, sdz[4] = { -1, 0, 1, 0 };
const char *const dark_side_name[4] = { "NORTH", "EAST", "SOUTH", "WEST" };
const char *const dark_def_name[8] = { "OPEN", "WALL", "WATER", "GATE", "LIGHT", "GATE", "GATE", "GATE" };   /* GATE: an iron gate counts several */
const char *const dark_kind_name[DK_KINDS] = { "GLOOM", "HULK", "SWIMMER", "HULK-SWIMMER", "SHADE", "HULK-SHADE", "SWIMMER-SHADE", "HULK-SWIMMER-SHADE" };

/* saved: the book's sums (in the old raid record's 24 bytes), and the nests of the 4 towns raided last */
static struct {
    uint32_t magic;
    uint32_t day;                          /* the day whose night was last played (no second raid that night) */
    uint16_t nights, held;                 /* nights played, held */
    int16_t  luck10, choices10;            /* the book's sums, in tenths */
    uint8_t  last_bites, last_r, last_keep, pad;
    int8_t   last_luck10, last_choices10;
    uint8_t  ring[5], pad2;                /* the last 10 nights, 4 bits each: rung (3 bits) | held << 3, at nights % 10 */
} SG;
_Static_assert(sizeof SG == 28, "the old raid record's size: the saves after it keep their places");
#define SIEGE_MAGIC 0x53494732u            /* "SIG2" */

typedef dark_slot_t dslot_t;
static dslot_t DS[DK_SLOTS];
static struct { int8_t keep; uint8_t sides; uint16_t day; } SC = { -1, 0, 0 };   /* scouted today (RAM): a town's nests, a bit a side */

/* tonight (RAM): the raid at one town */
static struct {
    int8_t   keep, slot, on, changed;
    uint8_t  r, nq, next, bites, stopped, sank, killed, broke, pushed;
    uint8_t  kind[4 * DK_RMAX], side[4 * DK_RMAX];
    uint8_t  dusk[4], now[4];              /* the mouths at dusk, and as last read tonight */
    dark_land_t land;                      /* the town's land (its region's rules) */
    uint8_t  trap[4];                      /* a trap's catch tonight: kind + 1; TRAP_SPENT: killed in it */
    float    born[4][DK_KINDS], seen0[4][DK_KINDS];
    char     msg[48];
} N;
static uint32_t hud_h;

static int hd(float dx, float dz) { return (int)(sqrtf(dx * dx + dz * dz) + 0.5f); }

int dark_rung(int x, int z) { return hd((float)x + 0.5f - M.sx, (float)z + 0.5f - M.sz) / 128; }

/* A town's land: its region's rules (none at home) and the region's ring (0 at home). */
int dark_land_at(int x, int z, dark_land_t *l)
{
    int ring = 0, sector;
    march_at(x, z, &ring, &sector);
    dark_land(ring ? march_rules(x, z) : 0, l);
    l->lean |= desert_at(x, z) ? TR_SWIM : cold_at(x, z) ? TR_SHADE : 0;   /* a dry land breeds no swimmers, a cold one no shades, to start (a nest of one trait alone is kind 0..7: kind 0 always stays) */
    return ring;
}

/* Raiders down trail s: at home 3 + rung; in a region its land's raiders a night (build/dark --fit), the trails
 * low in the order getting one more, plus one a trail every second ring out. */
int dark_r_side(int x, int z, int s)
{
    dark_land_t l;
    int ring = dark_land_at(x, z, &l), r = l.base4 ? l.base4 / 4 + (s < l.base4 % 4) + (ring - 1) / 2 : 3 + dark_rung(x, z);
    return r > DK_RMAX ? DK_RMAX : r;
}
int dark_r(int x, int z) { int n = 0; for (int s = 0; s < 4; s++) n += dark_r_side(x, z, s); return n; }
static float cap_at(int x, int z) { dark_land_t l; int ring = dark_land_at(x, z, &l); return (float)(24 + 4 * (ring ? ring : dark_rung(x, z))); }

static void mouth_xz(const keep_t *k, int s, int o, int out, int *x, int *z)   /* o: -1..1 across; out: blocks past the border */
{
    int d = DK_TOWN_R + out;
    *x = k->x + sdx[s] * d + (sdx[s] ? 0 : o);
    *z = k->z + sdz[s] * d + (sdz[s] ? 0 : o);
}

void dark_nest_xz(const keep_t *k, int s, int *x, int *z)
{
    int d = 48 + (int)(hash4(k->x, k->z, s, 61) % 17);
    *x = k->x + sdx[s] * d; *z = k->z + sdz[s] * d;
}

/* An iron gate (GATE) in the mouth's 3 x 2 blocks. */
static bool mouth_gate(const keep_t *k, int s)
{
    for (int o = -1; o <= 1; o++) {
        int x, z; mouth_xz(k, s, o, 0, &x, &z);
        int y0 = height_at(x, z) + 1;
        if (get(x, y0, z) == GATE || get(x, y0 + 1, z) == GATE) return true;
    }
    return false;
}

/* The mouth's defence, by rule (one per mouth): water, a wall 2 high over the ground as made, light, open. A land
 * takes one away (ASH dries the water, BARE's placed blocks are no wall, DARK's light never reaches 6 there) and
 * DEEP's north nest has no mouth at all. An iron gate in the mouth makes it count every defence built there (a
 * mask), for the first DK_GATES gated mouths of a town (N, E, S, W): the rest read as one defence. */
#define DK_GATES 2
int dark_mouth(const keep_t *k, int s)
{
    dark_land_t l; dark_land_at(k->x, k->z, &l);
    if (l.deep && s == 0) return DEF_OPEN;
    int solid = 0; bool wet = false, lit = false;
    for (int o = -1; o <= 1; o++) {
        int x, z; mouth_xz(k, s, o, 0, &x, &z);
        int y0 = height_at(x, z) + 1;     /* the first air on the ground as made */
        for (int y = y0 - 1; y <= y0 + 1; y++) if (get(x, y, z) == WATER) wet = true;
        for (int y = y0; y <= y0 + 1; y++) solid += (bflag[get(x, y, z)] & F_SOLID) && (l.defs & DEF_WALL || !edit_find(x, y, z));
        if (light_at(x, y0, z) >= 7 || light_at(x, y0 + 1, z) >= 7) lit = true;   /* a light beside it */
    }
    int all = (wet && (l.defs & DEF_WATER) ? DEF_WATER : 0) | (solid == 6 ? DEF_WALL : 0) | (lit && (l.defs & DEF_LIGHT) ? DEF_LIGHT : 0);
    if (all & (all - 1) && mouth_gate(k, s)) {   /* two or more built here: a gate makes them all count */
        int before = 0;
        for (int q = 0; q < s; q++) before += mouth_gate(k, q);
        if (before < DK_GATES) return all;
    }
    return all & DEF_WATER ? DEF_WATER : all & DEF_WALL ? DEF_WALL : all ? DEF_LIGHT : DEF_OPEN;
}

/* The rule card: what a town's land does to its night, a line a rule in play (none at home). */
int dark_land_card(int x, int z, const char *out[8])
{
    dark_land_t l;
    int n = 0;
    if (!dark_land_at(x, z, &l)) return 0;
    if (!(l.defs & DEF_WATER)) out[n++] = "ASH: WATER IS NO DEFENCE HERE";
    if (!(l.defs & DEF_WALL)) out[n++] = "BARE: YOUR BLOCKS ARE NO WALL HERE";
    if (!(l.defs & DEF_LIGHT)) out[n++] = "DARK: LIGHT IS NO DEFENCE HERE";
    if (l.flood) out[n++] = "FLOOD: THE LOW MOUTH FILLS AT DUSK";
    if (l.deep) out[n++] = "DEEP: NORTH RAIDERS RISE BY THE BEACON";
    if (l.sight) out[n++] = "SWAMP: RAIDERS SEEN ONLY CLOSE (8)";
    if (l.push10 > 3) out[n++] = "WILD: 6 IN 10 GO ROUND TO A MOUTH";
    if (l.rich) out[n++] = "RICH: READ ALL 4 NESTS AT THE BEACON";
    return n;
}

/* A trap: the mouth's middle dug 2 deep under the ground as made, open above, dry (water in it: a WATER mouth).
 * lined: its floor and four sides are stone, so a HULK's one break is spent on the lining and it stays in. */
#define TRAP_SPENT 9
static bool trap_at(const keep_t *k, int s, int *x, int *y, int *z, bool *lined)
{
    mouth_xz(k, s, 0, 0, x, z);
    int y0 = height_at(*x, *z) + 1;
    *y = y0 - 2;
    if (get(*x, y0, *z) != AIR || get(*x, y0 - 1, *z) != AIR || get(*x, y0 - 2, *z) != AIR) return false;
    static const int8_t nx[5] = { 1, -1, 0, 0, 0 }, nz[5] = { 0, 0, 1, -1, 0 }, ny[5] = { 0, 0, 0, 0, -1 };
    *lined = true;
    for (int i = 0; i < 5; i++) { int b = get(*x + nx[i], y0 - 2 + ny[i], *z + nz[i]); *lined &= b == STONE || b == COBBLE; }
    return true;
}

/* FLOOD: at dusk the lowest mouth fills with water (rebuilt after, in the dark, if the player wants it so). */
static void flood_dusk(const keep_t *k)
{
    int lo = 0, lh = 1 << 30;
    for (int s = 0; s < 4; s++) { int x, z; mouth_xz(k, s, 0, 0, &x, &z); int h = height_at(x, z); if (h < lh) { lh = h; lo = s; } }
    for (int o = -1; o <= 1; o++) {
        int x, z; mouth_xz(k, lo, o, 0, &x, &z);
        int y0 = height_at(x, z) + 1;
        if (get(x, y0, z) == AIR) set_block(x, y0, z, WATER);
    }
}

#define GU_N 12
#define GU_GACTS 2
#define GU_RESET 2
static struct { uint16_t day; uint8_t e[GU_N][4]; } GU;   /* e: town + 1, shares | held << 15 (2 B), mouths (2 bits each) */
_Static_assert(sizeof GU == 50, "the guarded towns' tail: 50 B");
static struct { int8_t n, town[GU_N]; uint8_t bites[GU_N]; } GN;   /* tonight's, for the book at dawn (RAM) */
static void guards_dusk(void), guards_dawn(void);

static int slot_of(const keep_t *k, bool make)
{
    int old = 0;
    for (int i = 0; i < DK_SLOTS; i++) {
        if (DS[i].day && DS[i].x == k->x && DS[i].z == k->z) return i;
        if (DS[i].day < DS[old].day) old = i;
    }
    if (!make) return -1;
    dslot_t *d = &DS[old];                 /* a town met for the first time (or long ago): even nests */
    memset(d, 0, sizeof *d);
    d->x = k->x; d->z = k->z; d->day = (uint16_t)(M.day ? M.day : 1);
    float c = cap_at(k->x, k->z);
    dark_land_t l; dark_land_at(k->x, k->z, &l);   /* a land's nests start without the trait its lost defence stopped */
    int nk = 0;
    for (int q = 0; q < DK_KINDS; q++) nk += !(q & l.lean);
    for (int s = 0; s < 4; s++) for (int q = 0; q < DK_KINDS; q++) { d->nest[s][q] = q & l.lean ? 0 : c / nk; d->seen[s][q] = 1; }
    return old;
}

/* Tonight's draw from one nest: the same raiders the ripe eggs show by day and the night sends. */
int dark_tonight(const keep_t *k, int s, uint8_t *out)
{
    int sl = slot_of(k, false), r = dark_r_side(k->x, k->z, s);
    float even[DK_KINDS]; for (int q = 0; q < DK_KINDS; q++) even[q] = 1;
    uint32_t rng = hash4(k->x ^ (int)M.seed, k->z, (int)M.day, (uint32_t)(70 + s));
    for (int i = 0; i < r; i++) out[i] = (uint8_t)dark_draw(sl >= 0 ? DS[sl].nest[s] : even, &rng);
    return r;
}

static int town_near(float px, float pz, float r)
{
    int best = -1; float bd = r * r;
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (!k) continue;
        float dx = (float)k->x + 0.5f - px, dz = (float)k->z + 0.5f - pz, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static bool open_at(int x, int y, int z) { return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID); }

static void start(int t)
{
    const keep_t *k = keep_get(t);
    memset(&N, 0, sizeof N);
    N.keep = (int8_t)t; N.slot = (int8_t)slot_of(k, true); N.on = 1;
    DS[N.slot].day = (uint16_t)M.day;
    dark_land_at(k->x, k->z, &N.land);
    if (N.land.flood) flood_dusk(k);
    for (int s = 0; s < 4; s++) {
        uint8_t d[DK_RMAX];
        int r = dark_tonight(k, s, d);
        for (int i = 0; i < r; i++) { N.kind[N.nq] = d[i]; N.side[N.nq] = (uint8_t)s; N.nq++; }
        N.dusk[s] = N.now[s] = (uint8_t)dark_mouth(k, s);
        uint8_t *was = &DS[N.slot].dusk[s];
        if (*was && *was != N.dusk[s] + 1) trail(TK_MOUTH, s | N.dusk[s] << 2);
        *was = (uint8_t)(N.dusk[s] + 1);
    }
    uint32_t rng = hash4(k->x, k->z, (int)M.day, 77);
    for (int i = N.nq - 1; i > 0; i--) {
        int j = (int)(dark_rand(&rng) % (uint32_t)(i + 1));
        uint8_t a = N.kind[i]; N.kind[i] = N.kind[j]; N.kind[j] = a; a = N.side[i]; N.side[i] = N.side[j]; N.side[j] = a;
    }
    memcpy(N.seen0, DS[N.slot].seen, sizeof N.seen0);
    SG.day = M.day;
    N.r = N.nq;
    ui_fmt(N.msg, sizeof N.msg, "THE NIGHT COMES: %d RAIDERS", N.r);
    sfx_at(SFX_GROWL, (float)k->x, (float)k->y + 1, (float)k->z);
    tally_dark(TD_NIGHT);
    trail(TK_NIGHT, t);
    if (N.land.base4) trail(TK_RULES, march_rules(k->x, k->z));   /* a region's night: which land, for build/report */
}

static void spawn_one(const keep_t *k)
{
    if (N.next >= N.nq) return;
    int free_i = -1;
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) { free_i = i; break; }
    if (free_i < 0) return;
    int s = N.side[N.next], x = 0, z = 0, y = 0;
    bool below = N.land.deep && s == 0;   /* DEEP: up from under the town, by the beacon */
    for (int t = 0; t < 16; t++) {
        if (below) { x = k->x + t % 5 - 2; z = k->z - 4 - t / 5; y = colh_at(x, z); if (open_at(x, y, z)) break; continue; }         /* the trail's end, or the nearest open ground on it (a tree in the way); else on top */
        mouth_xz(k, s, t < 15 ? t % 5 - 2 : 0, DK_SPAWN - DK_TOWN_R + (t < 15 ? t / 5 * 2 : 0), &x, &z);
        if (!in_window(x, z)) return;      /* the trail's end is out of sight: it waits */
        y = colh_at(x, z);
        if (open_at(x, y, z)) break;
    }
    mob_t *m = &mobs[free_i];
    memset(m, 0, sizeof *m);
    int kind = N.kind[N.next++];
    int tr = ((kind & 1) + (kind >> 1 & 1) + (kind >> 2 & 1));
    m->type = MOB_GLOOM; m->hp = tr <= 1 ? 20 : tr == 2 ? 10 : 5;
    m->pad2 = (uint8_t)(kind + 1); m->pad3 = (uint8_t)(DKR_ON | s | s << 2 | (below ? DKP_IN << 4 : 0));
    m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
}

static int out_now(void)
{
    int n = 0;
    for (int i = 0; i < MAX_MOBS; i++) n += mobs[i].type == MOB_GLOOM && mobs[i].pad3 && !(mobs[i].pad3 & DKR_HELD) && !mobs[i].dying;
    return n;
}

static bool wear(int x, int z, int b)       /* natural ground, never dug or built on, becomes b */
{
    int h = height_at(x, z), g = get(x, h, z);
    return (g == GRASS || g == DIRT || g == SAND || g == SNOW) && !edit_find(x, h, z) && set_block(x, h, z, b);
}

/* What the dark leaves on the land, so it is seen, not told (PLAN.md, learned by playing): each nest in the window
 * gets its bed (GRAVEL round a MOSSY middle) and its trail is worn in GRAVEL from the nest to 2 blocks short of the
 * mouth, so where the trail stops is the mouth. Once each, on ground never dug or built on. */
static void nest_marks(void)
{
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (!k) continue;
        for (int s = 0; s < 4; s++) {
            int x, z; dark_nest_xz(k, s, &x, &z);
            int d = sdx[s] ? (x - k->x) * sdx[s] : (z - k->z) * sdz[s];   /* the nest, blocks out */
            for (int t = DK_TOWN_R + 2; t < d - 1; t++) {
                int tx = k->x + sdx[s] * t, tz = k->z + sdz[s] * t;
                if (in_window(tx, tz)) wear(tx, tz, GRAVEL);
            }
            if (!in_window(x - 1, z - 1) || !in_window(x + 1, z + 1)) continue;
            for (int c = 0; c < 9; c++) wear(x + c % 3 - 1, z + c / 3 - 1, c == 4 ? MOSSY : GRAVEL);
        }
    }
}

/* Ripe eggs, seen: late in the day each nest near the player sends up one mote a raider it will send tonight, in
 * the raider's kind colour (the colour its body has at night). The HUD at the nest keeps the count. */
static void nest_eggs(void)
{
    if (N.on || !dark_ripe()) return;
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (!k) continue;
        for (int s = 0; s < 4; s++) {
            int x, z; dark_nest_xz(k, s, &x, &z);
            float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
            if (dx * dx + dz * dz > 40.0f * 40.0f) continue;
            uint8_t d[DK_RMAX]; int n = dark_tonight(k, s, d);
            for (int e = 0; e < n && e < 8; e++) fx_egg(x, height_at(x, z) + 1, z, d[e], e);
        }
    }
}

/* A town's first meeting with the trap (Mario's World 1-1: the level teaches by where it puts things): the world's
 * first town comes with its nearest mouth's middle already dug 2 deep, an old pit, so the first night's first
 * raider falls in where the player sees it; at dawn the answer says what taming needs. */
void siege_founded(int t)
{
    const keep_t *k = keep_get(t);
    if (!k || keeps_n() != 1 || M.mode == MODE_CREATIVE) return;
    int best = 0; float bd = 1e9f;
    for (int s = 0; s < 4; s++) {
        int x, z; mouth_xz(k, s, 0, 0, &x, &z);
        float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
        if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = s; }
    }
    int x, z; mouth_xz(k, best, 0, 0, &x, &z);
    int y0 = height_at(x, z) + 1;
    if (get(x, y0, z) != AIR || get(x, y0 - 1, z) == WATER) return;
    set_block(x, y0 - 1, z, AIR); set_block(x, y0 - 2, z, AIR);
}

void siege_tick(uint32_t f)
{
    if (f % 6 || M.mode == MODE_CREATIVE || S.nights == NIGHTS_NONE) return;
    if (f % 60 == 0) nest_marks();
    if (f % 30 == 0) nest_eggs();
    if (N.on && f % 48 == 0)                                /* a full trap glints, so it is seen across the dark */
        for (int i = 0; i < MAX_MOBS; i++)
            if ((mobs[i].pad3 & DKR_HELD) && mobs[i].type) fx_glint(ffloor(mobs[i].x), ffloor(mobs[i].y) + 1, ffloor(mobs[i].z), 0);
    if (!N.on && f % 60 == 0 && dark_ripe() && SG.day != M.day) {   /* tame SHADE scouts read their nests' ripe eggs */
        int t = town_near(P.x, P.z, SIEGE_R), bits;
        if (t < 0 && SC.day == M.day && SC.keep >= 0 && tame_scouts(SC.keep)) t = SC.keep;   /* away from towns: the one read today */
        for (int i = 0; i < KEEPS_ALL && t < 0; i++) if (tame_scouts(i)) t = i;
        if (t >= 0 && (bits = tame_scouts(t))) {
            if (SC.keep != t || SC.day != M.day) { SC.keep = (int8_t)t; SC.day = (uint16_t)M.day; SC.sides = 0; }
            if ((SC.sides | bits) != SC.sides) { SC.sides |= (uint8_t)bits; trail(TK_SCOUT, 8 | bits); }
        }
    }
    if (mood.night && M.tod >= (uint32_t)night_start() && GU.day != (uint16_t)M.day && P.hp > 0) guards_dusk();
    if (!N.on) {
        if (!mood.night || M.tod < (uint32_t)night_start() || SG.day == M.day || P.hp <= 0) return;
        int t = town_near(P.x, P.z, SIEGE_R);
        if (t >= 0) start(t);
        return;
    }
    const keep_t *k = keep_get(N.keep);
    if (!k) { N.on = 0; return; }
    if (f % 30 == 0)                       /* the player's changes tonight (a HULK's break is not one) */
        for (int s = 0; s < 4; s++) {
            int d = dark_mouth(k, s);
            if (d != N.now[s]) { N.now[s] = (uint8_t)d; N.changed = 1; trail(TK_MOUTH, s | d << 2 | 32); }
        }
    float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
    if (P.hp > 0 && dx * dx + dz * dz < (float)(SIEGE_R * SIEGE_R) && out_now() < DK_AT_ONCE && f % 30 == 0) spawn_one(k);
}

static int player_mouth(const keep_t *k)   /* the mouth the player stands at (within 6 blocks), or -1 */
{
    for (int s = 0; s < 4; s++) {
        int x, z; mouth_xz(k, s, 0, 0, &x, &z);
        float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
        if (dx * dx + dz * dz < 36.0f) return s;
    }
    return -1;
}

/* A raider's walk (mobs.c asks each frame): where to, and whether it is done. */
int siege_raider(mob_t *m, float *wx, float *wz, float *sp)
{
    const keep_t *k = N.on ? keep_get(N.keep) : NULL;
    if (!k) { m->pad3 = 0; return DKW_FREE; }
    int s = m->pad3 & 3, home = m->pad3 >> 2 & 3, ph = m->pad3 >> 4 & 3, kind = m->pad2 - 1;
    float bx = (float)k->x + 0.5f, bz = (float)k->z + 0.5f, tx, tz;
    float rx = m->x - bx, rz = m->z - bz, rd = sqrtf(rx * rx + rz * rz);
    *sp = 0.007f * (kind & TR_HULK ? 7 : 10);
    if (m->pad3 & DKR_HELD) { *sp = 0; *wx = *wz = 0; return DKW_WALK; }   /* in a trap till dawn */
    if (m->think) {                        /* sinking: a HULK in the water */
        *sp = 0;
        if (--m->think == 0) return DKW_DIE;
        return DKW_WALK;
    }
    if (ph == DKP_COME || ph == DKP_ROUND) {
        if (ph == DKP_ROUND) {             /* round the town, outside its border, to mouth s */
            float a = atan2f(rz, rx), want = atan2f((float)sdz[s], (float)sdx[s]), da = want - a;
            while (da > PI_F) da -= 2 * PI_F;
            while (da < -PI_F) da += 2 * PI_F;
            if (da < 0.2f && da > -0.2f) { m->pad3 = (uint8_t)((m->pad3 & ~0x30) | DKP_COME << 4); return DKW_WALK; }
            float na = a + (da > 0 ? 0.5f : -0.5f), rr = DK_TOWN_R + 5.0f;
            tx = bx + fcos(na) * rr; tz = bz + fsin(na) * rr;
        } else {
            int x, z; mouth_xz(k, s, 0, 1, &x, &z);
            tx = (float)x + 0.5f; tz = (float)z + 0.5f;
            float ex = tx - m->x, ez = tz - m->z;
            if (ex * ex + ez * ez < 0.8f * 0.8f) {   /* at the mouth: tested */
                int def = dark_mouth(k, s), px, py, pz; bool lined;
                if (!N.trap[s] && trap_at(k, s, &px, &py, &pz, &lined)) {   /* the first to come falls in: held, no eggs */
                    N.trap[s] = (uint8_t)(kind + 1); N.stopped++;
                    m->x = (float)px + 0.5f; m->z = (float)pz + 0.5f; m->y = (float)py; m->vy = 0;
                    m->pad3 = (uint8_t)((m->pad3 & ~0x30) | DKP_GO << 4 | DKR_HELD);
                    trail(TK_TRAP, s | kind << 2);
                    fx_glint(px, py + 1, pz, 0);
                    ui_fmt(N.msg, sizeof N.msg, "A %s FELL IN THE %s TRAP", dark_kind_name[kind], dark_side_name[s]);
                    sfx_at(SFX_GROWL, m->x, m->y + 1, m->z);
                    return DKW_WALK;
                }
                if (s == home && N.changed && player_mouth(k) == s && hash4(ffloor(m->x), (int)M.tod, kind, 78) % 10 < N.land.push10) {
                    int alt[4], na = 0;
                    for (int q = 0; q < 4; q++) if (q != s && dark_pass(kind, dark_mouth(k, q))) alt[na++] = q;
                    if (na) {
                        int q = alt[hash4((int)M.tod, kind, s, 79) % (uint32_t)na];
                        m->pad3 = (uint8_t)(DKR_ON | q | home << 2 | DKP_ROUND << 4);
                        N.pushed++; tally_dark(TD_PUSH);
                        ui_fmt(N.msg, sizeof N.msg, "A %s GOES ROUND TO THE %s", dark_kind_name[kind], dark_side_name[q]);
                        return DKW_WALK;
                    }
                }
                float *sn = DS[N.slot].seen[s];
                bool near = !N.land.sight || (m->x - P.x) * (m->x - P.x) + (m->z - P.z) * (m->z - P.z) < 64.0f;
                const char *kn = near || dark_pass(kind, def) ? dark_kind_name[kind] : "RAIDER";   /* SWAMP: far off, only that one came */
                if (near || dark_pass(kind, def)) {   /* seen near the player, or at the store */
                    for (int q = 0; q < DK_KINDS; q++) sn[q] *= 0.97f;
                    sn[kind] += 1;
                }
                if (dark_pass(kind, def)) {
                    if (def == DEF_WALL && (kind & TR_HULK)) {   /* it breaks the top middle block: the mouth is open now */
                        int x0 = 0, z0 = 0, y0 = 0;   /* the first top block that is not iron (middle, then the sides) */
                        for (int i = 0; i < 3; i++) {
                            mouth_xz(k, s, (int[]){ 0, -1, 1 }[i], 0, &x0, &z0);
                            y0 = height_at(x0, z0) + 1;
                            if (get(x0, y0 + 1, z0) != GATE) break;
                        }
                        if (get(x0, y0 + 1, z0) != GATE) set_block(x0, y0 + 1, z0, AIR);
                        N.now[s] = (uint8_t)dark_mouth(k, s);
                        trail(TK_MOUTH, s | N.now[s] << 2 | 32 | 64);
                        keep_store_add(N.keep, KR_STONE, 1);
                        N.broke++;
                        ui_fmt(N.msg, sizeof N.msg, "A HULK BROKE THE %s WALL", dark_side_name[s]);
                        sfx_at(SFX_GROWL, (float)x0, (float)y0 + 1, (float)z0);
                    } else ui_fmt(N.msg, sizeof N.msg, "A %s GOT IN BY THE %s", dark_kind_name[kind], dark_side_name[s]);
                    m->pad3 = (uint8_t)((m->pad3 & ~0x30) | DKP_IN << 4);
                } else if ((def & DEF_WATER) && (kind & TR_HULK)) {
                    m->think = 60; N.stopped++; N.sank++;
                    tally_dark(TD_STOP_WATER); if (s != home) tally_dark(TD_PUSH_STOP);
                    ui_fmt(N.msg, sizeof N.msg, "A %s SANK IN THE %s WATER", kn, dark_side_name[s]);
                    sfx_at(SFX_SPLASH, m->x, m->y + 0.5f, m->z);
                    return DKW_WALK;
                } else {
                    N.stopped++;
                    int by = dark_stopper(kind, def);
                    tally_dark(by == DEF_WALL ? TD_STOP_WALL : by == DEF_LIGHT ? TD_STOP_LIGHT : TD_STOP_WATER);
                    if (def & (def - 1)) trail(TK_GATE, s | (by == DEF_WALL ? 0 : by == DEF_WATER ? 1 : 2) << 2 | kind << 4);   /* a gate's mask held it */
                    if (s != home) tally_dark(TD_PUSH_STOP);
                    ui_fmt(N.msg, sizeof N.msg, "A %s TURNED BACK AT THE %s", kn, dark_side_name[s]);
                    m->pad3 = (uint8_t)((m->pad3 & ~0x30) | DKP_GO << 4);
                }
                return DKW_WALK;
            }
        }
    } else if (ph == DKP_IN) {             /* to the store (by the beacon), a bite, then home */
        tx = bx; tz = bz;
        if (rd < 1.6f) {
            int r = keep_bite(N.keep, 2);
            N.bites++; tally_dark(TD_BITES);
            dark_lay(kind, N.born[home], &(uint32_t){ hash4((int)M.tod, kind, N.bites, 80) });
            ui_fmt(N.msg, sizeof N.msg, "A %s TOOK 2 %s", dark_kind_name[kind], r >= 0 ? keep_res_name[r] : "");
            m->pad3 = (uint8_t)((m->pad3 & ~0x30) | DKP_GO << 4);
            return DKW_WALK;
        }
    } else {                               /* home: out the way it came */
        if (rd > DK_GONE) return DKW_GONE;
        tx = bx + sdx[s] * (DK_GONE + 4.0f); tz = bz + sdz[s] * (DK_GONE + 4.0f);
    }
    float ex = tx - m->x, ez = tz - m->z, e = sqrtf(ex * ex + ez * ez) + 1e-4f;
    *wx = ex / e; *wz = ez / e;
    int leg = 1 + (m->pad3 & 0x33), q = e * 4 < 254 ? (int)(e * 4) : 254;   /* headway: the nearest it came on this leg, in quarter blocks */
    if (m->pad0 != leg) { m->pad0 = (uint8_t)leg; m->pad1 = (uint8_t)q; m->stuck = 0; }
    else if (q + 2 <= m->pad1) { m->pad1 = (uint8_t)q; m->stuck = 0; }   /* half a block nearer: not stuck */
    return DKW_WALK;
}

void siege_killed(mob_t *m)                /* the player killed a raider: stopped, no eggs */
{
    if (!N.on) return;
    if (m->pad3 & DKR_HELD) N.trap[m->pad3 & 3] = TRAP_SPENT;   /* killed in the trap: nothing to tame */
    int ph = m->pad3 >> 4 & 3;
    if (ph == DKP_COME || ph == DKP_ROUND) { N.stopped++; N.killed++; if ((m->pad3 & 3) != (m->pad3 >> 2 & 3)) tally_dark(TD_PUSH_STOP); }
    tally_dark(TD_KILL);
}

void siege_lost(mob_t *m)                  /* out of the window before its mouth: it comes again later */
{
    int ph = m->pad3 >> 4 & 3;
    if (N.on && (ph == DKP_COME || ph == DKP_ROUND) && N.next > 0 && N.next <= N.nq) {
        N.next--; N.kind[N.next] = (uint8_t)(m->pad2 - 1); N.side[N.next] = (uint8_t)(m->pad3 >> 2 & 3);
    }
    m->pad3 = 0;
}

/* Dawn at the traps: held in a lit one, tame (a HULK only if the pit is stone); else it climbs out and goes home. */
static void traps_dawn(const keep_t *k)
{
    for (int s = 0; s < 4; s++) {
        int kind = N.trap[s] - 1, x, y, z; bool lined = false;
        if (!N.trap[s] || N.trap[s] == TRAP_SPENT) continue;
        for (int i = 0; i < MAX_MOBS; i++) if ((mobs[i].pad3 & DKR_HELD) && (mobs[i].pad3 & 3) == s) mobs[i].type = 0;
        bool pit = trap_at(k, s, &x, &y, &z, &lined), lit = pit && (light_at(x, y, z) >= 7 || light_at(x, y + 1, z) >= 7);
        const char *why = !pit ? "THE TRAP WAS FILLED" : !lit ? "LIGHT A TRAP TO TAME" : (kind & TR_HULK) && !lined ? "A HULK NEEDS A STONE PIT" : NULL;
        char a[48], b[48];
        if (!why && tame_add(N.keep, kind)) {
            int idx[TAME_TOWN], n = tame_of(N.keep, idx);
            ui_fmt(a, sizeof a, "A %s IS TAME", dark_kind_name[kind]);
            ui_fmt(b, sizeof b, "IT %s FOR THIS TOWN (%d OF %d)", tame_job_name[tame_job(idx[n - 1])], n, TAME_TOWN);
            trail(TK_TAME, 128 | kind);
            fx_glint(x, y, z, 1);                    /* its gold: the tame mark */
        } else {
            ui_fmt(a, sizeof a, "THE %s CLIMBED OUT", dark_kind_name[kind]);
            ui_fmt(b, sizeof b, "%s", why ? why : "THIS TOWN HAS 4 TAME");
            trail(TK_TAME, 128 | 64 | kind);
        }
        toast(a, b);
    }
}

void siege_dawn(void)
{
    guards_dawn();
    if (N.on && keep_get(N.keep)) traps_dawn(keep_get(N.keep));
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pad3) mobs[i].pad3 = 0;   /* ordinary Glooms now: the sun has them */
    if (!N.on) return;
    N.on = 0;
    dslot_t *d = &DS[N.slot];
    const keep_t *k = keep_get(N.keep);
    float c = k ? cap_at(k->x, k->z) : 24;
    for (int s = 0; s < 4; s++) dark_breed(d->nest[s], N.born[s], c);
    dark_drift(d->nest);
    uint8_t tr[4 * DK_RMAX];
    int n = 0;
    for (int s = 0; s < 4; s++) for (int i = 0; i < N.nq; i++) if (N.side[i] == s) tr[n++] = (uint8_t)s;
    uint8_t kd[4 * DK_RMAX]; n = 0;
    for (int s = 0; s < 4; s++) for (int i = 0; i < N.nq; i++) if (N.side[i] == s) kd[n++] = N.kind[i];
    int defs[3], nd = 0;
    for (int b = 1; b <= 4; b <<= 1) if (N.land.defs & b) defs[nd++] = b;
    float luck, ch;
    dark_book((const float (*)[DK_KINDS])N.seen0, kd, tr, n, defs, nd, N.bites, &luck, &ch);
    bool held = N.bites <= DK_HELD;
    if (k) keep_pay(N.keep, held ? 3 : 1);
    if (k && held) march_night_held(k->x, k->z);   /* 3 in a region take it: the next circle opens */
    int rung = k ? dark_rung(k->x, k->z) : 0, at = SG.nights % 10;
    SG.ring[at / 2] = (uint8_t)((SG.ring[at / 2] & ~(15 << (at & 1) * 4)) | ((rung > 7 ? 7 : rung) | held << 3) << (at & 1) * 4);
    SG.nights++; SG.held += held;
    SG.luck10 = (int16_t)(SG.luck10 + (int)(luck * 10)); SG.choices10 = (int16_t)(SG.choices10 + (int)(ch * 10));
    SG.last_bites = N.bites; SG.last_r = N.r; SG.last_keep = (uint8_t)N.keep;
    SG.last_luck10 = (int8_t)(luck * 10); SG.last_choices10 = (int8_t)(ch * 10);
    char a[48], b[48];
    ui_fmt(a, sizeof a, "%s: %d BITES, +%d DAYS' WORTH", held ? "NIGHT HELD" : "NIGHT LOST", N.bites, held ? 3 : 1);
    int l10 = (int)(luck * 10), c10 = (int)(ch * 10), la = l10 < 0 ? -l10 : l10, ca = c10 < 0 ? -c10 : c10;
    ui_fmt(b, sizeof b, "LUCK %s%d.%d  YOUR CHOICES %s%d.%d", l10 < 0 ? "-" : "+", la / 10, la % 10, c10 < 0 ? "-" : "+", ca / 10, ca % 10);
    toast(a, b);
    if (held) tally_dark(TD_HELD);
    trail(TK_NIGHT, 128 | N.bites);
}

/* The nest the player is at (within 6 blocks), any town's: its town and side. */
static bool at_nest(int *t, int *side)
{
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (!k) continue;
        for (int s = 0; s < 4; s++) {
            int x, z; dark_nest_xz(k, s, &x, &z);
            float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
            if (dx * dx + dz * dz < 36.0f) { *t = i; *side = s; return true; }
        }
    }
    return false;
}

bool dark_ripe(void) { int L = night_start(), rise = LK_DAY_LEN / 25; return (int)M.tod >= L - (L - rise) / 3; }

static void counts(const uint8_t *d, int n, char *out, int len)   /* "2 HULK, 1 SHADE": the kinds in a draw */
{
    int c[DK_KINDS] = { 0 }, at = 0;
    for (int i = 0; i < n; i++) c[d[i]]++;
    out[0] = 0;
    for (int q = 0; q < DK_KINDS && at < len - 1; q++)
        if (c[q]) at += ui_fmt(out + at, (size_t)(len - at), "%s%d %s", at ? ", " : "", c[q], dark_kind_name[q]);
}

static int top_seen(const float *sn) { int b = 0; for (int q = 1; q < DK_KINDS; q++) if (sn[q] > sn[b]) b = q; return b; }

bool siege_hud(char l[3][48], int *col)
{
    hud_h = 0;
    if (M.mode == MODE_CREATIVE || S.nights == NIGHTS_NONE) return false;
    int t, s;
    for (int i = 0; i < KEEPS_ALL && dark_ripe() && !N.on && SG.day != M.day; i++) {   /* RICH: a town's four nests read from its beacon */
        const keep_t *k = keep_get(i);
        dark_land_t ld;
        float dx = (float)(k ? k->x : 0) + 0.5f - P.x, dz = (float)(k ? k->z : 0) + 0.5f - P.z;
        if (!k || dx * dx + dz * dz >= 36.0f || (dark_land_at(k->x, k->z, &ld), !ld.rich)) continue;
        if (SC.keep != i || SC.day != M.day) { SC.keep = (int8_t)i; SC.day = (uint16_t)M.day; SC.sides = 0; }
        if (SC.sides != 15) { SC.sides = 15; trail(TK_SCOUT, 4); }
        ui_fmt(l[0], 48, "RICH REGION: ALL FOUR NESTS READ");
        ui_fmt(l[1], 48, "THEIR RIPE EGGS: SEE NIGHTS");
        l[2][0] = 0;
        *col = 0;
        hud_h = hash4(i, 4, 1, 81) ^ (uint32_t)M.day;
        return true;
    }
    if (at_nest(&t, &s)) {                 /* scouting: the ripe eggs in the last third of the day */
        const keep_t *k = keep_get(t);
        ui_fmt(l[0], 48, "THE %s NEST OF A TOWN", dark_side_name[s]);
        if (dark_ripe()) {
            uint8_t d[DK_RMAX]; int n = dark_tonight(k, s, d);
            ui_fmt(l[1], 48, "RIPE, COMING TONIGHT:");
            counts(d, n, l[2], 48);
            if (!N.on && SG.day != M.day) {   /* scouted: the NIGHTS tab shows these eggs till dusk */
                if (SC.keep != t || SC.day != M.day) { SC.keep = (int8_t)t; SC.day = (uint16_t)M.day; SC.sides = 0; }
                if (!(SC.sides >> s & 1)) { SC.sides |= (uint8_t)(1 << s); trail(TK_SCOUT, s); }
            }
        } else l[1][0] = l[2][0] = 0;          /* unripe: its eggs do not glow yet (seen, not told) */
        *col = 0;
        hud_h = hash4(t, s, dark_ripe(), 81) ^ (uint32_t)M.day;
        return true;
    }
    t = N.on ? N.keep : town_near(P.x, P.z, SIEGE_R);
    if (t < 0) return false;
    const keep_t *k = keep_get(t);
    if (!k) return false;
    int def[4];
    for (s = 0; s < 4; s++) def[s] = dark_mouth(k, s);
    if (N.on) {
        int left[4] = { 0 };
        for (int i = N.next; i < N.nq; i++) left[N.side[i]]++;
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pad3 && !(mobs[i].pad3 & DKR_HELD) && !mobs[i].dying) left[mobs[i].pad3 & 3]++;
        ui_fmt(l[0], 48, "N %s %d  E %s %d  S %s %d  W %s %d", dark_def_name[def[0]], left[0], dark_def_name[def[1]], left[1],
               dark_def_name[def[2]], left[2], dark_def_name[def[3]], left[3]);
        ui_fmt(l[1], 48, "%s", N.msg);
        ui_fmt(l[2], 48, "BITES %d. %d OR FEWER: HELD, PAYS 3 DAYS", N.bites, DK_HELD);
        *col = N.bites > DK_HELD;
        hud_h = (uint32_t)(left[0] | left[1] << 4 | left[2] << 8 | left[3] << 12) ^ (uint32_t)N.bites << 16 ^ (uint32_t)(def[0] | def[1] << 3 | def[2] << 6 | def[3] << 9) << 20;
        hud_h ^= hash4(N.msg[2], N.msg[6], N.msg[10], N.next);
    } else {
        int sl = slot_of(k, false);
        ui_fmt(l[0], 48, "TONIGHT %d: N %s E %s S %s W %s", dark_r(k->x, k->z), dark_def_name[def[0]], dark_def_name[def[1]],
               dark_def_name[def[2]], dark_def_name[def[3]]);
        if (sl >= 0) ui_fmt(l[1], 48, "SEEN MOST: N %s E %s", dark_kind_name[top_seen(DS[sl].seen[0])], dark_kind_name[top_seen(DS[sl].seen[1])]);
        else if (dark_land_at(k->x, k->z, &(dark_land_t){0})) { march_title(march_rules(k->x, k->z), l[1], 48); ui_fmt(l[1] + strlen(l[1]), 48 - strlen(l[1]), ": SEE NIGHTS"); }
        else l[1][0] = 0;                  /* the worn trails lead to the nests */
        if (sl >= 0) ui_fmt(l[2], 48, "S %s W %s", dark_kind_name[top_seen(DS[sl].seen[2])], dark_kind_name[top_seen(DS[sl].seen[3])]);
        else l[2][0] = 0;
        *col = 0;
        hud_h = (uint32_t)(def[0] | def[1] << 3 | def[2] << 6 | def[3] << 9) ^ (uint32_t)(sl + 1) << 14 ^ (uint32_t)t << 18;
    }
    hud_h = hud_h * 2654435761u + 1u;
    return true;
}

uint32_t siege_sig(void) { char l[3][48]; int c; return siege_hud(l, &c) ? hud_h : 0; }

int dark_trap(int s) { return N.on && N.trap[s] != TRAP_SPENT ? N.trap[s] : 0; }

bool dark_night(int *keep, int *bites, int *left)
{
    if (!N.on) return false;
    *keep = N.keep; *bites = N.bites; *left = N.nq - N.next + out_now();
    return true;
}
const dark_slot_t *dark_slot(int keep)
{
    const keep_t *k = keep_get(keep);
    int s = k ? slot_of(k, false) : -1;
    return s >= 0 ? (const dark_slot_t *)&DS[s] : NULL;
}
void dark_book_sums(int *nights, int *held, float *luck, float *choices)
{
    *nights = SG.nights; *held = SG.held; *luck = SG.luck10 / 10.0f; *choices = SG.choices10 / 10.0f;
}

int dark_edge(void)
{
    int n = SG.nights < 10 ? SG.nights : 10;
    for (int r = 7; r >= 0; r--) {
        int c = 0, h = 0;
        for (int i = 0; i < n; i++) { int v = SG.ring[i / 2] >> (i & 1) * 4 & 15; if ((v & 7) >= r) { c++; h += v >> 3; } }
        if (c >= 2 && 2 * h >= c) return r;
    }
    return -1;
}

static int sign10(char *b, int v) { int a = v < 0 ? -v : v; return ui_fmt(b, 12, "%s%d.%d", v < 0 ? "-" : "+", a / 10, a % 10); }

/* The town the NIGHTS tab shows: tonight's, else the near one, else the one scouted today (away from towns). */
int dark_town(void)
{
    int t = N.on ? N.keep : town_near(P.x, P.z, SIEGE_R);
    if (t < 0 && SC.day == M.day) t = SC.keep;
    return t >= 0 && keep_get(t) ? t : -1;
}

int dark_lines(char l[][48], int max)
{
    int n = 0, e = dark_edge();
    char a[12], b[12];
    if (max < 6) return 0;
    if (e >= 0) ui_fmt(l[n++], 48, "NIGHTS %d  HELD %d  EDGE: %d BLOCKS OUT", SG.nights, SG.held, e * 128);
    else ui_fmt(l[n++], 48, "NIGHTS %d  HELD %d  EDGE: NOT YET", SG.nights, SG.held);
    sign10(a, SG.luck10); sign10(b, SG.choices10);
    ui_fmt(l[n++], 48, "LUCK %s   YOUR CHOICES %s", a, b);
    if (SG.nights) {
        sign10(a, SG.last_luck10); sign10(b, SG.last_choices10);
        ui_fmt(l[n++], 48, "LAST NIGHT: %d BITES, %s", SG.last_bites, SG.last_bites <= DK_HELD ? "HELD" : "LOST");
        ui_fmt(l[n++], 48, "  LUCK %s   YOUR CHOICES %s", a, b);
    } else ui_fmt(l[n++], 48, "%d BITES OR FEWER HOLDS A NIGHT", DK_HELD);
    int t = dark_town();
    const keep_t *k = t >= 0 ? keep_get(t) : NULL;
    if (!k) { ui_fmt(l[n++], 48, "NO TOWN WITHIN %d BLOCKS", SIEGE_R); return n; }
    int out = hd((float)k->x + 0.5f - M.sx, (float)k->z + 0.5f - M.sz), g = tame_guards(t), gh = 0, gn = 0;
    for (int s = 0; s < 4; s++) gn += g >> s & 1;
    if (!gn) ui_fmt(l[n++], 48, "THIS TOWN: %d OUT, %d RAIDERS", out, dark_r(k->x, k->z));
    else if (gn < 4) ui_fmt(l[n++], 48, "TOWN: %d RAIDERS, WARDS %d OF 4", dark_r(k->x, k->z), gn);   /* 4 hold it while you are away */
    else ui_fmt(l[n++], 48, "TOWN: %d RAIDERS, %s", dark_r(k->x, k->z), dark_guarded(t, &gh, NULL) ? gh ? "WARDS HELD" : "WARDS LOST" : "WARDED");
    int sl = slot_of(k, false);
    for (int s = 0; s < 4 && n < max; s++) {
        int dm = dark_mouth(k, s);
        char d[16], sd[2] = { dark_side_name[s][0], 0 };
        if (dm & (dm - 1)) {   /* a gate: every defence it counts, joined */
            d[0] = 0;
            for (int b = 1; b <= DEF_LIGHT; b <<= 1) if (dm & b) ui_fmt(d + strlen(d), 16 - strlen(d), "%s%s", d[0] ? "+" : "", dark_def_name[b]);
        } else ui_fmt(d, sizeof d, "%s", dark_def_name[dm]);
        if (SC.keep == t && SC.day == M.day && (SC.sides >> s & 1) && SG.day != M.day) {   /* scouted: tonight's, flowed over lines of 36 */
            uint8_t dr[DK_RMAX]; char w[96]; int c = dark_tonight(k, s, dr), at = 0;
            counts(dr, c, w, sizeof w);
            for (int first = 1; w[at] && n < max; first = 0) {
                int room = first ? 24 - ((int)strlen(d) > 5 ? (int)strlen(d) - 5 : 0) : 34, len = (int)strlen(w + at), cut = len;
                if (len > room) { cut = room; while (cut > 0 && w[at + cut] != ',') cut--; cut = cut ? cut + 1 : room; }   /* after a comma */
                char piece[40]; memcpy(piece, w + at, (size_t)cut); piece[cut] = 0;
                if (first) ui_fmt(l[n++], 48, "%s %s RIPE: %s", sd, d, piece); else ui_fmt(l[n++], 48, "  %s", piece);
                at += cut; while (w[at] == ' ') at++;
            }
        } else if (sl >= 0) ui_fmt(l[n++], 48, "%s %s SEEN%s: %s", sd, d, strlen(d) > 5 ? "" : " MOST", dark_kind_name[top_seen(DS[sl].seen[s])]);
        else ui_fmt(l[n++], 48, "%s %s NOT SEEN YET", sd, d);
    }
    int gates = 0;
    for (int s = 0; s < 4; s++) gates += mouth_gate(k, s);
    if (gates > DK_GATES && n < max) ui_fmt(l[n++], 48, "ONLY %d OF %d GATES COUNT: N E S W", DK_GATES, gates);
    const char *card[8];
    int nc = dark_land_card(k->x, k->z, card);
    for (int i = 0; i < nc && n < max; i++) ui_fmt(l[n++], 48, "%s", card[i]);
    return n;
}

void siege_clear(void) { tame_fix(); memset(&GU, 0, sizeof GU); memset(&GN, 0, sizeof GN); memset(&SG, 0, sizeof SG); memset(DS, 0, sizeof DS); memset(&N, 0, sizeof N); hud_h = 0; SC.keep = -1; }
bool siege_save(void) { SG.magic = SIEGE_MAGIC; return svc_save_write(&SG, sizeof SG); }
size_t siege_size(void) { return sizeof SG; }
void siege_load(bool there)
{
    if (!there || !svc_load_read(&SG, sizeof SG) || SG.magic != SIEGE_MAGIC) memset(&SG, 0, sizeof SG);
    memset(&N, 0, sizeof N); hud_h = 0;
}

/* The nests (a save's tail): each slot's town, its last night, and the nests and what was seen, in quarters. */
#define DK_TAIL (DK_SLOTS * (6 + 64))
size_t dark_size(void) { return DK_TAIL; }
bool dark_save(void)
{
    uint8_t b[DK_TAIL], *p = b;
    for (int i = 0; i < DK_SLOTS; i++) {
        memcpy(p, &DS[i].x, 2); memcpy(p + 2, &DS[i].z, 2); memcpy(p + 4, &DS[i].day, 2); p += 6;
        for (int s = 0; s < 4; s++) for (int q = 0; q < DK_KINDS; q++) {
            float v = DS[i].nest[s][q] * 4, w = DS[i].seen[s][q] * 4;
            *p++ = (uint8_t)(v > 255 ? 255 : v + 0.5f); *p++ = (uint8_t)(w > 255 ? 255 : w + 0.5f);
        }
    }
    return svc_save_write(b, sizeof b);
}
void dark_load(bool there)
{
    uint8_t b[DK_TAIL];
    tame_fix();
    memset(DS, 0, sizeof DS);
    if (!there || !svc_load_read(b, sizeof b)) return;
    const uint8_t *p = b;
    for (int i = 0; i < DK_SLOTS; i++) {
        memcpy(&DS[i].x, p, 2); memcpy(&DS[i].z, p + 2, 2); memcpy(&DS[i].day, p + 4, 2); p += 6;
        for (int s = 0; s < 4; s++) for (int q = 0; q < DK_KINDS; q++) { DS[i].nest[s][q] = *p++ / 4.0f; DS[i].seen[s][q] = *p++ / 4.0f; }
    }
}
/* ---------- guarded towns (stage 4, PLAN.md 9.3): nights off-screen ----------
 * A town with a tame guard at each of its 4 mouths is raided on each night the player plays, if the player is not
 * within SIEGE_R of it at dusk (then the guards stand down: it is the player's night). The night is build/dark's
 * guard policy with the game's numbers: at dusk the guards reset the 2 mouths whose reading leaks most against
 * what they have seen, then each changes its mouth up to twice to one that stops what is coming; a raider through
 * bites the store, lays eggs, and a HULK breaks a wall. Held pays a day of the town's yield at dawn.
 * Saved compact: a town's nests as the three single kinds' shares (5 bits each; mixes come back by mutation), the
 * last night held, and its 4 mouths. 12 towns at most (48 tame, 4 a town). */
static const uint8_t def_of[4] = { DEF_OPEN, DEF_WALL, DEF_WATER, DEF_LIGHT };
static int def_ix(int d) { return d == DEF_LIGHT ? 3 : d; }

static int gu_find(int t) { for (int i = 0; i < GU_N; i++) if (GU.e[i][0] == t + 1) return i; return -1; }
static unsigned gu_shares(int i) { return (unsigned)GU.e[i][1] | (unsigned)GU.e[i][2] << 8; }

/* the entry's nest as a mix: the singles from their shares, a mutation's share of each pair and of GLOOM */
static void gu_nest(int i, float cap, float n[DK_KINDS])
{
    unsigned v = gu_shares(i);
    float a = (float)(v & 31), b = (float)(v >> 5 & 31), c = (float)(v >> 10 & 31), t = a + b + c;
    if (t <= 0) { a = b = c = 1; t = 3; }
    memset(n, 0, sizeof(float) * DK_KINDS);
    n[TR_HULK] = a / t; n[TR_SWIM] = b / t; n[TR_SHADE] = c / t;
    n[TR_HULK | TR_SWIM] = (n[1] + n[2]) / 16; n[TR_HULK | TR_SHADE] = (n[1] + n[4]) / 16; n[TR_SWIM | TR_SHADE] = (n[2] + n[4]) / 16; n[0] = 1.0f / 16;
    float s = 0; for (int k = 0; k < DK_KINDS; k++) s += n[k];
    for (int k = 0; k < DK_KINDS; k++) n[k] *= cap / s;
}
static void gu_keep(int i, const float n[4][DK_KINDS], bool held)
{
    float sh[3] = { 0 }, mx = 0;
    for (int s = 0; s < 4; s++) for (int k = 0; k < DK_KINDS; k++)
        for (int q = 0; q < 3; q++) if (k >> q & 1) sh[q] += n[s][k] / (float)((k & 1) + (k >> 1 & 1) + (k >> 2 & 1));
    for (int q = 0; q < 3; q++) if (sh[q] > mx) mx = sh[q];
    unsigned v = held ? 1u << 15 : 0;
    for (int q = 0; q < 3; q++) v |= (unsigned)(mx > 0 ? (int)(sh[q] * 31 / mx + 0.5f) : 10) << (q * 5);
    GU.e[i][1] = (uint8_t)v; GU.e[i][2] = (uint8_t)(v >> 8);
}

/* the slot for a whole-guarded town: its own, else one whose town is no longer whole, else none */
static int gu_slot(int t, const keep_t *k, const dark_land_t *l)
{
    int i = gu_find(t);
    if (i >= 0) return i;
    for (int j = 0; j < GU_N && i < 0; j++) { int o = GU.e[j][0] - 1; if (o < 0 || tame_guards(o) != 15) i = j; }
    if (i < 0) return -1;
    GU.e[i][0] = (uint8_t)(t + 1);
    int sl = slot_of(k, false);
    float n[4][DK_KINDS];
    for (int s = 0; s < 4; s++) for (int q = 0; q < DK_KINDS; q++) n[s][q] = sl >= 0 ? DS[sl].nest[s][q] : q & l->lean ? 0 : 1;
    gu_keep(i, (const float (*)[DK_KINDS])n, false);
    uint8_t m = 0;                         /* the mouths: what the guards would set against what they know */
    for (int s = 0; s < 4; s++) {
        int best = DEF_OPEN; float bv = 2;
        for (int d = 1; d <= 4; d <<= 1) if ((l->defs & d) && dark_leak(n[s], d) < bv) { bv = dark_leak(n[s], d); best = d; }
        m |= (uint8_t)(def_ix(best) << (s * 2));
    }
    GU.e[i][3] = m;
    return i;
}

/* One guarded town's night, off-screen: returns its bites. */
static int guard_night(int t, int i)
{
    const keep_t *k = keep_get(t);
    dark_land_t l; dark_land_at(k->x, k->z, &l);
    float cap = cap_at(k->x, k->z), n[DK_KINDS], nests[4][DK_KINDS], born[4][DK_KINDS];
    int sl = slot_of(k, false);
    gu_nest(i, cap, n);
    for (int s = 0; s < 4; s++) memcpy(nests[s], sl >= 0 ? DS[sl].nest[s] : n, sizeof n);
    memset(born, 0, sizeof born);
    int cur[4], gacts[4];
    for (int s = 0; s < 4; s++) { cur[s] = def_of[GU.e[i][3] >> (s * 2) & 3]; gacts[s] = GU_GACTS; if (l.deep && s == 0) { cur[s] = DEF_OPEN; gacts[s] = 0; } }
    for (int r = 0; r < GU_RESET; r++) {    /* dusk: the mouths that would leak most, reset */
        int bs = -1, bd = 0; float bg = 1e-4f;
        for (int s = 0; s < 4; s++) {
            if (l.deep && s == 0) continue;
            for (int d = 1; d <= 4; d <<= 1)
                if ((l.defs & d) && dark_leak(nests[s], cur[s]) - dark_leak(nests[s], d) > bg) { bg = dark_leak(nests[s], cur[s]) - dark_leak(nests[s], d); bs = s; bd = d; }
        }
        if (bs < 0) break;
        cur[bs] = bd;
    }
    uint8_t kind[4 * DK_RMAX], side[4 * DK_RMAX];
    int nq = 0, bites = 0;
    uint32_t rng = hash4(k->x ^ (int)M.seed, k->z, (int)M.day, 81);
    for (int s = 0; s < 4; s++) for (int q = dark_r_side(k->x, k->z, s); q > 0 && nq < 4 * DK_RMAX; q--) { kind[nq] = (uint8_t)dark_draw(nests[s], &rng); side[nq++] = (uint8_t)s; }
    for (int a = nq - 1; a > 0; a--) {
        int b = (int)(dark_rand(&rng) % (uint32_t)(a + 1));
        uint8_t x = kind[a]; kind[a] = kind[b]; kind[b] = x; x = side[a]; side[a] = side[b]; side[b] = x;
    }
    for (int q = 0; q < nq; q++) {
        int s = side[q], kd = kind[q];
        bool stopped = !dark_pass(kd, cur[s]);
        if (!stopped && gacts[s] > 0) {      /* the guard changes its mouth to what stops this one */
            int b = -1;
            for (int d = 1; d <= 4; d <<= 1) if ((l.defs & d) && !dark_pass(kd, d) && (b < 0 || dark_leak(nests[s], d) < dark_leak(nests[s], b))) b = d;
            if (b >= 0) { cur[s] = b; gacts[s]--; stopped = true; }
        }
        if (stopped) continue;
        bites++;
        keep_bite(t, 2);
        if (cur[s] == DEF_WALL && (kd & TR_HULK)) cur[s] = DEF_OPEN;
        dark_lay(kd, born[s], &rng);
    }
    for (int s = 0; s < 4; s++) dark_breed(nests[s], born[s], cap);
    dark_drift(nests);
    if (sl >= 0) memcpy(DS[sl].nest, nests, sizeof nests);
    bool held = bites <= DK_HELD;
    gu_keep(i, (const float (*)[DK_KINDS])nests, held);
    uint8_t m = 0;
    for (int s = 0; s < 4; s++) m |= (uint8_t)(def_ix(cur[s] == DEF_OPEN ? def_of[GU.e[i][3] >> (s * 2) & 3] : cur[s]) << (s * 2));   /* a broken wall is rebuilt */
    GU.e[i][3] = m;
    trail(TK_GUARD, (uint8_t)(held << 7 | (bites > 127 ? 127 : bites)));
    return bites;
}

static void guards_dusk(void)
{
    GU.day = (uint16_t)M.day;
    GN.n = 0;
    for (int t = 0; t < KEEPS_ALL; t++) {
        const keep_t *k = keep_get(t);
        if (!k || tame_guards(t) != 15) continue;
        float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
        if (dx * dx + dz * dz < (float)(SIEGE_R * SIEGE_R)) continue;   /* the player is here: the guards stand down */
        dark_land_t l; dark_land_at(k->x, k->z, &l);
        int i = gu_slot(t, k, &l);
        if (i < 0) continue;
        GN.town[GN.n] = (int8_t)t; GN.bites[GN.n] = (uint8_t)guard_night(t, i); GN.n++;
    }
}

static void guards_dawn(void)
{
    if (!GN.n) return;
    int held = 0, worst = 0;
    for (int q = 0; q < GN.n; q++) {
        bool h = GN.bites[q] <= DK_HELD;
        held += h;
        if (h && keep_get(GN.town[q])) keep_pay(GN.town[q], 1);
        if (GN.bites[q] > worst) worst = GN.bites[q];
    }
    char a[48], b[48];
    ui_fmt(a, sizeof a, "WARDS HELD %d OF %d TOWN%s", held, GN.n, GN.n == 1 ? "" : "S");
    if (held == GN.n) ui_fmt(b, sizeof b, "EACH HELD TOWN: +1 DAY'S WORTH");
    else ui_fmt(b, sizeof b, "THE WORST: %d BITES (SEE NIGHTS)", worst);
    toast(a, b);
    GN.n = 0;
}

int dark_guarded(int t, int *held, int *mouths)
{
    int i = gu_find(t);
    if (i < 0 || tame_guards(t) != 15) return 0;
    if (held) *held = (int)(gu_shares(i) >> 15 & 1);
    if (mouths) { *mouths = 0; for (int s = 0; s < 4; s++) *mouths |= def_of[GU.e[i][3] >> (s * 2) & 3] << (s * 4); }
    return GU.day ? 1 : 0;
}

size_t guards_size(void) { return sizeof GU; }
bool guards_save(void) { return svc_save_write(&GU, sizeof GU); }
void guards_load(bool there) { memset(&GN, 0, sizeof GN); if (!there || !svc_load_read(&GU, sizeof GU)) memset(&GU, 0, sizeof GU); }

size_t siege_ram(void) { return sizeof SG + sizeof DS + sizeof N + sizeof hud_h + sizeof SC + sizeof GU + sizeof GN; }

/* ---------- the dark's rules (milestone 13, PLAN.md section 4): pure functions, no world ----------
 * A kind is its trait bits; a defence is the bit of the trait that gets past it. Each trait is beaten by one
 * defence: HULK by WATER, SWIMMER by LIGHT, SHADE by WALL. A raider passes if it has the trait that gets past
 * and none weak to the defence, so a mix takes every weakness of its parts; everyone passes OPEN. */
uint32_t dark_rand(uint32_t *s) { uint32_t x = *s ? *s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
float dark_unit(uint32_t *s) { return (float)(dark_rand(s) >> 8) / 16777216.0f; }

int dark_weak(int def) { return def == DEF_WALL ? TR_SHADE : def == DEF_WATER ? TR_HULK : def == DEF_LIGHT ? TR_SWIM : 0; }

/* A mask (a gate, PLAN.md 15) is every defence at once: a raider passes only if it passes each one set. */
int dark_stopper(int kind, int def)   /* the first defence in the mask that holds this kind, or OPEN */
{
    for (int b = 1; b <= DEF_LIGHT; b <<= 1)
        if ((def & b) && !((kind & b) && !(kind & dark_weak(b)))) return b;
    return DEF_OPEN;
}

bool dark_pass(int kind, int def) { return dark_stopper(kind, def) == DEF_OPEN; }

int dark_eggs(int kind) { return 4 - (((kind & 1) + ((kind >> 1) & 1) + ((kind >> 2) & 1))); }

float dark_leak(const float mix[DK_KINDS], int def)
{
    float p = 0, t = 0;
    for (int k = 0; k < DK_KINDS; k++) { t += mix[k]; if (dark_pass(k, def)) p += mix[k]; }
    return t > 0 ? p / t : 0;
}

int dark_draw(const float nest[DK_KINDS], uint32_t *s)
{
    float t = 0;
    for (int k = 0; k < DK_KINDS; k++) t += nest[k];
    float x = dark_unit(s) * t;
    for (int k = 0; k < DK_KINDS; k++) if ((x -= nest[k]) < 0) return k;
    return DK_KINDS - 1;
}

void dark_lay(int kind, float born[DK_KINDS], uint32_t *s)
{
    for (int e = dark_eggs(kind); e > 0; e--) {
        int c = kind;
        if (dark_unit(s) < 1.0f / 16) c ^= 1 << (dark_rand(s) % 3);
        born[c] += 1;
    }
}

void dark_breed(float nest[DK_KINDS], const float born[DK_KINDS], float cap)
{
    float t = 0;
    for (int k = 0; k < DK_KINDS; k++) t += nest[k] = nest[k] * 1.25f + born[k];
    if (t > 0) for (int k = 0; k < DK_KINDS; k++) nest[k] *= cap / t;
}

void dark_drift(float nests[4][DK_KINDS])
{
    float o[4][DK_KINDS];
    memcpy(o, nests, sizeof o);
    for (int s = 0; s < 4; s++)
        for (int k = 0; k < DK_KINDS; k++) nests[s][k] = 0.95f * o[s][k] + 0.05f * o[(s + 1) & 3][k];
}

/* The dawn book: against the mouths best for what the player had seen (`seen`), luck is what this draw cost
 * those mouths beyond what they expect, choices what the player's own mouths cost beyond those. n raiders,
 * draw[i] the kind, trail[i] its trail; luck + choices = bites - expected. */
void dark_book(const float seen[4][DK_KINDS], const uint8_t *draw, const uint8_t *trail, int n,
               const int *defs, int ndefs, int bites, float *luck, float *choices)
{
    int best[4], per[4] = { 0 };
    float expect = 0;
    for (int i = 0; i < n; i++) per[trail[i] & 3]++;
    for (int s = 0; s < 4; s++) {
        best[s] = defs[0];
        for (int d = 1; d < ndefs; d++) if (dark_leak(seen[s], defs[d]) < dark_leak(seen[s], best[s])) best[s] = defs[d];
        expect += per[s] * dark_leak(seen[s], best[s]);
    }
    int at_best = 0;
    for (int i = 0; i < n; i++) at_best += dark_pass(draw[i], best[trail[i] & 3]);
    *luck = at_best - expect;
    *choices = (float)(bites - at_best);
}

/* A region's land (milestone 13 stage 2, PLAN.md 9.1): its rules change the triangle or the sight, not a
 * number. ASH dries water at a mouth, BARE's placed blocks never wall it, DARK's light never reaches 6 there:
 * each takes one defence and starts its nests without the trait that got past it; a land takes at most one
 * (the first of its rules in that order), so no land is a coin between two kinds. WILD pushes 6 in 10; SWAMP
 * shows raiders only near the player; FLOOD fills the lowest mouth with water at dusk (every mouth left no
 * skill: gut 48, planner 52); DEEP's north nest is under
 * the town (no mouth: only a fight); RICH shows its ripe eggs from the town. Rules do not add up (SWAMP is
 * easy alone and hard beside DARK), so the raiders a night (over the four trails: R x 4 and the trails with one
 * more) are a table by rule bits, fitted by build/dark --fit (the planner nearest 78% held, the gut 30-58%) and
 * checked by build/dark --lands. */
static const uint8_t LAND_R4[256] = {   /* build/dark --fit: raiders a night by a region's rule bits */
    0, 14, 22, 14, 16, 12, 16, 12, 16, 14, 16, 14, 13, 12, 13, 0,
    23, 15, 23, 15, 17, 13, 17, 0, 16, 15, 17, 0, 13, 0, 0, 0,
    20, 13, 20, 14, 15, 12, 16, 0, 15, 13, 15, 0, 13, 0, 0, 0,
    21, 14, 21, 0, 16, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    14, 14, 14, 14, 12, 12, 12, 0, 16, 14, 16, 0, 13, 0, 0, 0,
    15, 15, 15, 0, 13, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    13, 13, 13, 0, 12, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0,
    14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    20, 14, 20, 14, 16, 12, 16, 0, 16, 14, 16, 0, 14, 0, 0, 0,
    22, 15, 22, 0, 17, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    19, 13, 19, 0, 16, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0,
    20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    14, 14, 14, 0, 12, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
void dark_land(int rules, dark_land_t *o)
{
    *o = (dark_land_t){ .defs = DEF_WALL | DEF_WATER | DEF_LIGHT, .push10 = 3 };
    static const uint8_t cut_rule[3] = { MR_ASH, MR_BARE, MR_DARK }, cut_def[3] = { DEF_WATER, DEF_WALL, DEF_LIGHT };
    int cut = -1;
    for (int i = 0; i < 3 && cut < 0; i++)
        if (rules >> cut_rule[i] & 1) { cut = cut_rule[i]; o->defs &= (uint8_t)~cut_def[i]; o->lean = cut_def[i]; }
    if (rules >> MR_WILD & 1) o->push10 = 6;
    o->sight = rules >> MR_FEN & 1;
    o->flood = (rules >> MR_FLOOD & 1) && (o->defs & DEF_WATER);   /* the lowest mouth; ASH dries it */
    o->deep = rules >> MR_DEEP & 1;
    o->rich = rules >> MR_RICH & 1;
    o->base4 = LAND_R4[rules & 255];
}
