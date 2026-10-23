/*
 * siege.c - the hunters at a town at night (LIFE.md 14): the town's own cell sends them, by its darkest ways.
 *
 * A town has eight ways in (N, NE, E, ... NW); each way's mouth is the 3 blocks where its bearing crosses the town's
 * border (DK_TOWN_R out). Hunters keep to cover, so the ways rank by how dark they are: the trees and leaves along the
 * approach, less the light at the mouth (dark_cover). At dusk, at the town the player is at, the town's cell sends
 * its pack (life_pack of its hunters). Each hunter's boldness is the cell's (eco_bold: its gene, what it has learned
 * of your food and the lights' fright) spread round the pack, plus its hunger (thin grazers, the moon's hungry week);
 * it comes if bold enough and there is food (the cell's open food or the town's wheat: no food, no raid). It picks a
 * way by rank (half the darkest), and is tested at the mouth (dark_pass): a wall holds what is too light to break it,
 * water what does not swim (born where the land is wet), light what is not bold enough, a dog all but the boldest.
 * Held, it goes round to the darkest way it has not tried, up to 3; then home, and once more later in the night.
 * Through, it takes its night's food from the store, wheat first (life_intake: by its mass, more when hungry). So an answer moves the problem (to another way, to later); it
 * does not delete it. A hunter you kill harms its cell (eco_harm: it forgets your food, the bold gene thins); the
 * fed ones grow bolder in eco (store_day). At dawn the ways crossed wear to gravel: tracks, seen and not told.
 *
 * The trap: a dry pit 2 deep in a mouth's middle; the first hunter there falls in. At dawn, if the pit is lit, a small
 * one (under 8 kg, after the mice) is a CAT, a middle one (8-60 kg) a DOG (tame.c); a bigger one climbs out.
 * Every town has its night while you are away too (the world runs without you): the same draw and rules on its ways as
 * last read (guards_*; a town never read: its ways open), through it takes the same from the store, wheat first; a dog's town
 * pays a day when held. What it lost shows as the store's number and the tracks at its ways at dawn.
 *
 * The rules themselves are the pure dark_* functions at the end, shared with build/dark (hal_dark.c).
 */
#include "lightkeep.h"
#include <math.h>

#define SIEGE_R    32                      /* blocks from the beacon: the night comes while the player is this near */
#define DK_SPAWN   18                      /* hunters appear on their way this far out */
#define DK_GONE    24                      /* and are gone (home) past this */
#define DK_AT_ONCE 4                       /* hunters out at once */
#define DK_AGAIN   (LK_DAY_LEN / 24)       /* a hunter held at every way it tried comes once more, about an hour later */
#define DK_CAT_KG  8.0f                    /* a trapped hunter under this is a cat */
#define DK_DOG_KG  60.0f                   /* and under this a dog; over it, it climbs out */
#define DK_LIT     6                       /* a placed light this strong at the mouth lights it */
#define CAMP       (-2)                    /* N.keep of a night at a camp: no town, only open food (camp_find) */
#define CAMP_R     8                       /* a camp's border: blocks from its centre to each way's mouth (a town's: DK_TOWN_R) */
#define CAMP_MIN   4                       /* food units (a ripe crop 4) a camp needs to be one */
#define CAMP_ARG   127                     /* TK_NIGHT arg: a night began at a camp; 126: a raider ate a crop there */

static const int8_t sdx[DK_WAYS] = { 0, 1, 1, 1, 0, -1, -1, -1 }, sdz[DK_WAYS] = { -1, -1, 0, 1, 1, 1, 0, -1 };
const char *const dark_side_name[DK_WAYS] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
const char *dark_def_word(int d)
{
    return d & DEF_DOG ? "DOG" : d & DEF_IRON ? "IRON" : d & DEF_WALL ? "WALL" : d & DEF_WATER ? "WATER" : d & DEF_LIGHT ? "LIGHT" : "OPEN";
}

/* saved: the book's sums (the old raid record's 28 bytes) */
static struct {
    uint32_t magic;
    uint32_t day;                          /* the day whose night was last played (no second raid that night) */
    uint16_t nights, held;                 /* nights played, held */
    int16_t  luck10, choices10;            /* the book's sums, in tenths */
    uint8_t  last_bites, last_r, last_keep, pad;
    int8_t   last_luck10, last_choices10;
    uint8_t  free_[6];
} SG;
_Static_assert(sizeof SG == 28, "the old raid record's size: the saves after it keep their places");
#define SIEGE_MAGIC 0x53494732u            /* "SIG2" */

enum { R_WAIT, R_OUT, R_LATER, R_DONE };
typedef struct { uint16_t gene, at; uint8_t kg, bold, swim, way, tries, tried, st, again, home; } nraider_t;

/* tonight (RAM): the hunters at one town */
static struct {
    int8_t   keep, on;
    uint8_t  n, came, bites, stopped, killed, broke, round, used;
    uint8_t  order[DK_WAYS], def[DK_WAYS], trap[DK_WAYS];   /* trap: its catch's kg + 1; TRAP_SPENT: killed in it */
    int16_t  pack, cbold, food, lbold;
    float    hunger, big, swim;
    nraider_t r[DK_RMAX];
    char     msg[48];
} N;
static uint32_t hud_h;
#define TRAP_SPENT 255

static int town_of(const keep_t *k) { for (int i = 0; i < KEEPS_ALL; i++) if (keep_get(i) == k) return i; return -1; }

/* A town's land: its region's rules (none at home) and the region's ring (0 at home). */
int dark_land_at(int x, int z, dark_land_t *l)
{
    int ring = 0, sector;
    march_at(x, z, &ring, &sector);
    dark_land(ring ? march_rules(x, z) : 0, l);
    return ring;
}

static keep_t C;                           /* tonight's camp (RAM, rebuilt each dusk from the blocks; never saved) */
static const keep_t *night_keep(void) { return N.keep == CAMP ? &C : keep_get(N.keep); }
static int kr(const keep_t *k) { return k == &C ? CAMP_R : DK_TOWN_R; }

void dark_mouth_xz(const keep_t *k, int w, int o, int out, int *x, int *z)
{
    int d = kr(k) + out, n = sdx[w] && sdz[w] ? (d * 5 + 3) / 7 : d;   /* a diagonal's steps: d / sqrt 2 */
    *x = k->x + sdx[w] * n - sdz[w] * o;
    *z = k->z + sdz[w] * n + sdx[w] * o;
}

static int fire_at(int x, int y, int z)    /* a placed light's level there (not the sky's, not one in hand) */
{
    return y < 0 || y >= WH || !in_window(x, z) ? 0 : cell_light(vox[col_of(x, z) * WH + y]);
}

static bool trap_at(const keep_t *k, int w, int *x, int *y, int *z);

/* The mouth's answers, read from its blocks: water in it, a wall 2 high over the ground as made (IRON: its top all
 * gates), a placed light (not a trap's: a lit pit is bait down in the ground), a dog warding it. A region's land may
 * take one away (ASH: water, BARE: your blocks, DARK: light). */
int dark_mouth(const keep_t *k, int w)
{
    dark_land_t l; dark_land_at(k->x, k->z, &l);
    int solid = 0, iron = 0; bool wet = false, lit = false;
    for (int o = -1; o <= 1; o++) {
        int x, z; dark_mouth_xz(k, w, o, 0, &x, &z);
        int y0 = height_at(x, z) + 1;     /* the first air on the ground as made */
        for (int y = y0 - 1; y <= y0 + 1; y++) if (get(x, y, z) == WATER) wet = true;
        for (int y = y0; y <= y0 + 1; y++) solid += (bflag[get(x, y, z)] & F_SOLID) && (l.defs & DEF_WALL || !edit_find(x, y, z));
        iron += get(x, y0 + 1, z) == GATE;
        if (fire_at(x, y0, z) >= DK_LIT || fire_at(x, y0 + 1, z) >= DK_LIT) lit = true;
    }
    int t = town_of(k), tx, ty, tz;
    if (lit && trap_at(k, w, &tx, &ty, &tz)) lit = false;
    return (wet && (l.defs & DEF_WATER) ? DEF_WATER : 0) | (solid == 6 ? DEF_WALL | (iron == 3 ? DEF_IRON : 0) : 0)
         | (lit && (l.defs & DEF_LIGHT) ? DEF_LIGHT : 0) | (t >= 0 && (tame_wards(t) >> w & 1) ? DEF_DOG : 0);
}

/* A way's darkness: tree and leaf columns along its approach (2 to 24 blocks past the mouth, 5 wide), less 12 of
 * them for a lit mouth. Hunters keep to cover (they move along forest edges and away from lit ground). */
int dark_cover(const keep_t *k, int w)
{
    int c = 0;
    for (int t = 2; t <= 24; t += 2)
        for (int o = -2; o <= 2; o++) {
            int x, z; dark_mouth_xz(k, w, o, t, &x, &z);
            if (!in_window(x, z)) continue;
            int b = get(x, colh_at(x, z) - 1, z);
            c += b == LEAVES || b == LOG;
        }
    int x, y, z, lt = 0;
    if (trap_at(k, w, &x, &y, &z)) return c * 4;   /* a lit pit: bait, its way as dark */
    int y0 = y + 2;
    for (y = y0; y <= y0 + 1; y++) { int f = fire_at(x, y, z); if (f > lt) lt = f; }
    return c * 4 - (lt >= DK_LIT ? 48 : 0);
}

int dark_ways(const keep_t *k, uint8_t order[DK_WAYS])
{
    int c[DK_WAYS];
    for (int w = 0; w < DK_WAYS; w++) { c[w] = dark_cover(k, w); order[w] = (uint8_t)w; }
    for (int i = 1; i < DK_WAYS; i++)      /* darkest first; a tie by the town's own draw, so each town has its own */
        for (int j = i; j > 0; j--) {
            int a = order[j - 1], b = order[j];
            bool swap = c[b] > c[a] || (c[b] == c[a] && hash4(k->x, k->z, b, 62) > hash4(k->x, k->z, a, 62));
            if (!swap) break;
            order[j - 1] = (uint8_t)b; order[j] = (uint8_t)a;
        }
    return c[order[0]];
}

int dark_pack_at(int x, int z) { return life_pack(eco_count(x, z, EK_HUNTER)); }

int dark_land_hunters(int x, int z, int *kg)
{
    int t = den_big_trait(x, z, hash4(x >> 5, 0xDE, z >> 5, 0xB16)) & 255;   /* (the cell's, the same anywhere in it) */
    *kg = t ? (int)(kind_kg(t) + 0.5f) : 0;
    return dark_pack_at(x, z);
}

/* the cell's night at a town: its pack, its boldness, its hunger, the food there for it */
static void cell_night(const keep_t *k, int *pack, int *bold, float *hunger, int *food)
{
    *pack = dark_pack_at(k->x, k->z);
    *bold = eco_bold(k->x, k->z);
    *hunger = life_hunger(false, eco_count(k->x, k->z, EK_GRAZER), moon_phase());
    *food = eco_food(k->x, k->z) + k->store[KR_CROP];
}

static int draw_night(const keep_t *k, const uint8_t order[DK_WAYS], nraider_t *r, uint32_t rng);
static uint32_t night_rng(const keep_t *k) { return hash4(k->x ^ (int)M.seed, k->z, (int)M.day, 70); }

/* how many come tonight: the night's own draw (the same dice as the night, so the number shown is the number that comes) */
int dark_tonight(const keep_t *k, int *pack, int *bold, float *hunger)
{
    int food; nraider_t r[DK_RMAX]; uint8_t order[DK_WAYS];
    cell_night(k, pack, bold, hunger, &food);
    for (int w = 0; w < DK_WAYS; w++) order[w] = (uint8_t)w;
    return draw_night(k, order, r, night_rng(k));
}

static int light_bold_of(const keep_t *k) { return k->kind == KD_WATCH ? DK_DOG_BOLD : DK_LIGHT_BOLD; }   /* a GUARD town's lights are watched */

/* the hunters a night sends, ways picked and drawn from the cell (the game's night and a dog's night away) */
static int draw_night(const keep_t *k, const uint8_t order[DK_WAYS], nraider_t *r, uint32_t rng)
{
    int pack, bold, food, n = 0; float hu;
    cell_night(k, &pack, &bold, &hu, &food);
    for (int i = 0; i < pack && n < DK_RMAX; i++) {
        int b = dark_bold(bold, hu, i, pack);
        if (!dark_comes(b, food)) continue;
        if (dark_unit(&rng) >= life_raid_share((float)food)) continue;   /* the food draws only a share of the bold ones (life.h) */
        int g = eco_trait(k->x, k->z, EK_HUNTER, dark_rand(&rng)), w = order[dark_pick(DK_WAYS, &rng)], x, z;
        dark_mouth_xz(k, w, 0, DK_SPAWN - kr(k), &x, &z);
        float kg = kind_kg(g & 255);
        memset(&r[n], 0, sizeof r[n]);
        r[n].gene = (uint16_t)g; r[n].kg = (uint8_t)(kg > 254 ? 254 : kg + 0.5f); r[n].bold = (uint8_t)b; r[n].way = (uint8_t)w;
        r[n].home = (uint8_t)kind_home(x, z); r[n].swim = (r[n].home & 15) >= DK_SWIM_WET;
        n++;
    }
    return n;
}

/* the cell's shares for the book: hunters big enough to break a wall (16 draws), and that swim (its ways' wetness by their pick) */
static void shares(const keep_t *k, const uint8_t order[DK_WAYS], float *big, float *swim)
{
    int b = 0;
    for (int i = 0; i < 16; i++) b += kind_kg(eco_trait(k->x, k->z, EK_HUNTER, hash4(k->x, k->z, i, 63)) & 255) >= DK_BREAK_KG;
    *big = b / 16.0f;
    float s = 0, p = 0.5f;
    for (int i = 0; i < DK_WAYS; i++, p *= 0.5f) {
        int x, z; dark_mouth_xz(k, order[i], 0, DK_SPAWN - kr(k), &x, &z);
        s += (i < DK_WAYS - 1 ? p : p * 2) * ((kind_home(x, z) & 15) >= DK_SWIM_WET);
    }
    *swim = s;
}

/* A trap: the mouth's middle dug 2 deep under the ground as made, open above, dry. */
static bool trap_at(const keep_t *k, int w, int *x, int *y, int *z)
{
    dark_mouth_xz(k, w, 0, 0, x, z);
    int y0 = height_at(*x, *z) + 1;
    *y = y0 - 2;
    return get(*x, y0, *z) == AIR && get(*x, y0 - 1, *z) == AIR && get(*x, y0 - 2, *z) == AIR;
}

/* FLOOD: at dusk the lowest mouth fills with water. */
static void flood_dusk(const keep_t *k)
{
    int lo = 0, lh = 1 << 30;
    for (int w = 0; w < DK_WAYS; w++) { int x, z; dark_mouth_xz(k, w, 0, 0, &x, &z); int h = height_at(x, z); if (h < lh) { lh = h; lo = w; } }
    for (int o = -1; o <= 1; o++) {
        int x, z; dark_mouth_xz(k, lo, o, 0, &x, &z);
        int y0 = height_at(x, z) + 1;
        if (get(x, y0, z) == AIR) set_block(x, y0, z, WATER);
    }
}

/* ---------- every town's night while you are away (the world runs without you; a dog only makes it likelier held) ---------- */
#define GU_N 6
static struct { uint16_t day; uint8_t e[GU_N][8]; } GU;   /* e: town + 1 | held << 7, 8 ways' answers (4 bits each), their order (3 bits each) */
_Static_assert(sizeof GU == 50, "the guarded towns' tail: 50 B");
static struct { int8_t n, town[KEEPS_ALL]; uint8_t bites[KEEPS_ALL], used[KEEPS_ALL]; } GN;   /* tonight's, for the news at dawn: bites, the ways crossed (RAM) */
static void guards_dusk(void), guards_dawn(void);

static int gu_find(int t) { for (int i = 0; i < GU_N; i++) if ((GU.e[i][0] & 127) == t + 1) return i; return -1; }
static int pack4(int d) { return (d & 7) | (d & DEF_IRON ? 8 : 0); }
static int unpack4(int v) { return (v & 7) | (v & 8 ? DEF_IRON | DEF_WALL : 0); }

/* a town's ways as read now, kept for its nights away; with all 6 entries taken, the farthest town's is given up (a town never
   read plays its night with its ways open, in the order N..NW: the blocks there are not in reach to read) */
static void gu_read(int t, const keep_t *k, const uint8_t order[DK_WAYS])
{
    int i = gu_find(t);
    float far = -1;
    for (int j = 0; j < GU_N && i < 0; j++) if (!(GU.e[j][0] & 127)) i = j;
    for (int j = 0; j < GU_N && i < 0; j++) {
        const keep_t *o = keep_get((GU.e[j][0] & 127) - 1);
        float d = o ? (float)((o->x - k->x) * (o->x - k->x) + (o->z - k->z) * (o->z - k->z)) : 1e30f;
        if (d > far) far = d, i = j;
    }
    if (i < 0) return;
    uint8_t held = gu_find(t) == i ? GU.e[i][0] & 128 : 0;
    memset(GU.e[i], 0, 8);
    GU.e[i][0] = (uint8_t)((t + 1) | held);
    uint32_t o = 0;
    for (int w = 0; w < DK_WAYS; w++) {
        GU.e[i][1 + w / 2] |= (uint8_t)(pack4(dark_mouth(k, w) & ~DEF_DOG) << (w & 1) * 4);
        o |= (uint32_t)order[w] << (w * 3);
    }
    GU.e[i][5] = (uint8_t)o; GU.e[i][6] = (uint8_t)(o >> 8); GU.e[i][7] = (uint8_t)(o >> 16);
}

static void start(int t)
{
    const keep_t *k = t == CAMP ? &C : keep_get(t);
    memset(&N, 0, sizeof N);
    N.keep = (int8_t)t; N.on = 1;
    SG.day = M.day;
    dark_land_t l; dark_land_at(k->x, k->z, &l);
    if (l.flood) flood_dusk(k);
    dark_ways(k, N.order);
    for (int w = 0; w < DK_WAYS; w++) N.def[w] = (uint8_t)dark_mouth(k, w);
    if (t >= 0) gu_read(t, k, N.order);
    int p, b, food;
    cell_night(k, &p, &b, &N.hunger, &food);
    N.pack = (int16_t)p; N.cbold = (int16_t)b; N.food = (int16_t)(food > 9999 ? 9999 : food);
    N.lbold = (int16_t)light_bold_of(k);
    shares(k, N.order, &N.big, &N.swim);
    N.n = (uint8_t)draw_night(k, N.order, N.r, night_rng(k));
    N.came = N.n;
    if (N.n) ui_fmt(N.msg, sizeof N.msg, "HUNTERS NEAR: %d OF THE PACK OF %d", N.n, N.pack);
    else ui_fmt(N.msg, sizeof N.msg, N.food ? "THE HUNTERS STAY AWAY TONIGHT" : "NO FOOD HERE: THE HUNTERS STAY AWAY");
    if (N.n) sfx_at(SFX_GROWL, (float)k->x + 12 * sdx[N.order[0]], (float)k->y + 1, (float)k->z + 12 * sdz[N.order[0]]);   /* from the darkest way */
    tally_dark(TD_NIGHT);
    trail(TK_NIGHT, t == CAMP ? CAMP_ARG : t);
}

/* ---------- the night at your food, no town (PLAN 17.8 step 3): the same siege, a camp for a centre ----------
 * Open food on the ground is what the cell's hunters smell: a ripe crop 4 units, a young one 1-2 (eco.c's sweep counts the
 * same; a chest holds nothing, so it is no food, and a place to store food, a granary or barn, is not built yet). With no
 * town within SIEGE_R, the food within SIEGE_R of you is a camp: its centre the food-weighted centroid of those blocks, its
 * border CAMP_R. The rest is the town's night (ways by darkness, mouths tested, go round, home and once more); only the
 * bite differs: a raider walks to the nearest ripe or growing crop and bites it down to CROP0 (it grows again). How many
 * come follows the food (life_raid_share). */
static struct { int16_t x, z; uint8_t y; } T = { 0, 0, 255 };   /* the block a raider is going to eat (y 255: none picked) */
static int food_w(int b) { return b == CROP0 ? 1 : b == CROP1 ? 2 : b == CROP2 ? 4 : 0; }
static bool food_block(int x, int y, int z) { int b = get(x, y, z); return b == CROP1 || b == CROP2; }   /* (a young crop, CROP0, is bitten to the ground already: nothing left to eat) */

static bool camp_find(void)
{
    int px = ffloor(P.x), pz = ffloor(P.z), tot = 0;
    long sx = 0, sz = 0, sy = 0;
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        int w = food_w(edit_block(e->b));
        if (!w) continue;
        int x = edit_x(e), z = edit_z(e);
        if ((x - px) * (x - px) + (z - pz) * (z - pz) >= SIEGE_R * SIEGE_R) continue;
        tot += w; sx += (long)w * x; sz += (long)w * z; sy += (long)w * e->y;
    }
    if (tot < CAMP_MIN) return false;
    C = (keep_t){ .x = (int16_t)(sx / tot), .z = (int16_t)(sz / tot), .y = (uint8_t)(sy / tot), .kind = KD_GRANARY, .on = 1 };
    T.y = 255;
    return eco_food(C.x, C.z) > 0;         /* the cell must hold the food too (its sweep has seen the blocks) */
}

bool dark_camp_xz(int w, int o, int out, int *x, int *z)      /* a block of tonight's camp's way (the camp as it stands now: for the checks) */
{
    if (!camp_find()) return false;
    dark_mouth_xz(&C, w, o, out, x, z);
    return true;
}

static bool camp_target(float fx, float fz)   /* the open food nearest a raider (kept while it stands) */
{
    if (T.y != 255 && food_block(T.x, T.y, T.z)) return true;
    float bd = 1e9f;
    T.y = 255;
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        int b = edit_block(e->b);
        if (b != CROP1 && b != CROP2) continue;
        int x = edit_x(e), z = edit_z(e);
        if ((x - C.x) * (x - C.x) + (z - C.z) * (z - C.z) > 24 * 24) continue;
        float dx = (float)x + 0.5f - fx, dz = (float)z + 0.5f - fz, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; T.x = (int16_t)x; T.z = (int16_t)z; T.y = e->y; }
    }
    return T.y != 255;
}

static void camp_bite(void)
{
    set_block(T.x, T.y, T.z, CROP0);      /* bitten to the ground: it grows again */
    T.y = 255;
    trail(TK_NIGHT, CAMP_ARG - 1);
}

static bool open_at(int x, int y, int z) { return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID); }

static void spawn_one(const keep_t *k)
{
    int i = 0;
    for (; i < N.n; i++) if (N.r[i].st == R_WAIT || (N.r[i].st == R_LATER && M.tod >= N.r[i].at)) break;
    if (i >= N.n) return;
    nraider_t *R = &N.r[i];
    int x = 0, z = 0, y = 0, t = 0;
    for (; t < 16; t++) {                  /* the way's end, or the nearest open ground on it (a tree in the way) */
        dark_mouth_xz(k, R->way, t < 15 ? t % 5 - 2 : 0, DK_SPAWN - kr(k) + (t < 15 ? t / 5 * 2 : 0), &x, &z);
        if (!in_window(x, z)) return;      /* out of sight: it waits */
        y = colh_at(x, z);
        if (open_at(x, y, z)) break;
    }
    int free_i = mob_slot(MN_PET);         /* a free slot, or a grazer's (never a pet's), by need (mobs.h) */
    if (free_i < 0) return;
    mob_t *m = &mobs[free_i];
    memset(m, 0, sizeof *m);
    m->type = MOB_FOX; m->hp = (int8_t)kind_hp(MOB_FOX, R->gene & 255); m->gene = (uint8_t)R->gene; m->home = R->home;
    m->body = (uint8_t)(1 + kind_trait_in(MOB_FOX, m->gene, m->home, eco_body(k->x, k->z, 2)));   /* one of its cell's kinds */
    m->pad2 = (uint8_t)(i + 1); m->pad3 = (uint8_t)(DKR_ON | DKP_COME << 4);
    m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
    R->st = R_OUT;
}

static int out_now(void)
{
    int n = 0;
    for (int i = 0; i < MAX_MOBS; i++) n += mobs[i].type && mobs[i].pad3 && !(mobs[i].pad3 & DKR_HELD) && !mobs[i].dying;
    return n;
}

static bool wear(int x, int z, int b)       /* natural ground, never dug or built on, becomes b */
{
    int h = height_at(x, z), g = get(x, h, z);
    return (g == GRASS || g == DIRT || g == SAND || g == SNOW) && !edit_find(x, h, z) && set_block(x, h, z, b);
}

/* The world's first town comes with its nearest mouth's middle already dug 2 deep, an old pit, so the first night's
   first hunter that way falls in where the player sees it. */
void siege_founded(int t)
{
    const keep_t *k = keep_get(t);
    if (!k || keeps_n() != 1) return;
    int best = 0; float bd = 1e9f;
    for (int w = 0; w < DK_WAYS; w++) {
        int x, z; dark_mouth_xz(k, w, 0, 0, &x, &z);
        float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
        if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = w; }
    }
    int x, z; dark_mouth_xz(k, best, 0, 0, &x, &z);
    int y0 = height_at(x, z) + 1;
    if (get(x, y0, z) != AIR || get(x, y0 - 1, z) == WATER) return;
    set_block(x, y0 - 1, z, AIR); set_block(x, y0 - 2, z, AIR);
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

void siege_tick(uint32_t f)
{
    if (f % 6 || S.nights == NIGHTS_NONE) return;
    if (N.on && f % 48 == 0)                                /* a full trap glints, so it is seen across the dark */
        for (int i = 0; i < MAX_MOBS; i++)
            if ((mobs[i].pad3 & DKR_HELD) && mobs[i].type) fx_glint(ffloor(mobs[i].x), ffloor(mobs[i].y) + 1, ffloor(mobs[i].z), 0);
    if (mood.night && M.tod >= (uint32_t)night_start() && GU.day != (uint16_t)M.day && P.hp > 0) guards_dusk();
    if (!N.on && f % 600 == 0) {           /* at a town: its ways read for its night while you are away */
        int t = town_near(P.x, P.z, SIEGE_R);
        if (t >= 0) { uint8_t o[DK_WAYS]; dark_ways(keep_get(t), o); gu_read(t, keep_get(t), o); }
    }
    if (!N.on) {
        if (!mood.night || M.tod < (uint32_t)night_start() || SG.day == M.day || P.hp <= 0) return;
        int t = town_near(P.x, P.z, SIEGE_R);
        if (t >= 0) start(t);
        else if (f % 120 == 0 && camp_find()) start(CAMP);   /* no town near: the night comes to the food itself */
        return;
    }
    const keep_t *k = night_keep();
    if (!k) { N.on = 0; return; }
    if (f % 30 == 0)                       /* the player's changes tonight */
        for (int w = 0; w < DK_WAYS; w++) {
            int d = dark_mouth(k, w);
            if (d != N.def[w]) { N.def[w] = (uint8_t)d; trail(TK_MOUTH, w | (d & 15) << 3 | 128); }
        }
    float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
    if (P.hp > 0 && dx * dx + dz * dz < (float)(SIEGE_R * SIEGE_R) && out_now() < DK_AT_ONCE && f % 30 == 0) spawn_one(k);
}

static void set_phase(mob_t *m, int ph) { m->pad3 = (uint8_t)((m->pad3 & ~0x30) | ph << 4); }

/* A raider's walk (mobs.c asks each frame): where to, and whether it is done. */
int siege_raider(mob_t *m, float *wx, float *wz, float *sp)
{
    const keep_t *k = N.on ? night_keep() : NULL;
    if (!k || m->pad2 < 1 || m->pad2 > N.n) { m->pad3 = 0; m->pad2 = 0; return DKW_FREE; }
    nraider_t *R = &N.r[m->pad2 - 1];
    int w = R->way, ph = m->pad3 >> 4 & 3;
    float bx = (float)k->x + 0.5f, bz = (float)k->z + 0.5f, tx, tz;
    float rx = m->x - bx, rz = m->z - bz, rd = sqrtf(rx * rx + rz * rz);
    const char *who = kind_called(MOB_FOX, m->gene, m->home);
    *sp = 0.07f * kind_speed(MOB_FOX, m->gene);
    if (m->pad3 & DKR_HELD) { *sp = 0; *wx = *wz = 0; return DKW_WALK; }   /* in a trap till dawn */
    if (ph == DKP_ROUND) {                 /* round the town, outside its border, to way w */
        float a = atan2f(rz, rx), want = atan2f((float)sdz[w], (float)sdx[w]), da = want - a;
        while (da > PI_F) da -= 2 * PI_F;
        while (da < -PI_F) da += 2 * PI_F;
        if (da < 0.2f && da > -0.2f) { set_phase(m, DKP_COME); return DKW_WALK; }
        float na = a + (da > 0 ? 0.5f : -0.5f), rr = kr(k) + 5.0f;
        tx = bx + fcos(na) * rr; tz = bz + fsin(na) * rr;
    } else if (ph == DKP_COME) {
        int x, z; dark_mouth_xz(k, w, 0, 1, &x, &z);
        tx = (float)x + 0.5f; tz = (float)z + 0.5f;
        float ex = tx - m->x, ez = tz - m->z;
        if (ex * ex + ez * ez < 0.8f * 0.8f) {   /* at the mouth: tested */
            int px, py, pz;
            if (N.keep != CAMP && !N.trap[w] && trap_at(k, w, &px, &py, &pz)) {   /* the first to come falls in: held */
                N.trap[w] = (uint8_t)(R->kg + 1 > 254 ? 254 : R->kg + 1); N.stopped++;
                R->st = R_DONE;
                m->x = (float)px + 0.5f; m->z = (float)pz + 0.5f; m->y = (float)py; m->vy = 0;
                m->pad3 |= DKR_HELD; set_phase(m, DKP_GO);
                trail(TK_TRAP, w | (R->kg > 31 ? 31 : R->kg) << 3);
                fx_glint(px, py + 1, pz, 0);
                ui_fmt(N.msg, sizeof N.msg, "A %s FELL IN THE %s TRAP", who, dark_side_name[w]);
                sfx_at(SFX_GROWL, m->x, m->y + 1, m->z);
                return DKW_WALK;
            }
            int def = dark_mouth(k, w);
            dark_raider_t rr = { (float)R->kg, R->bold, R->swim };
            R->tried |= (uint8_t)(1 << w);
            int by = dark_stopper(&rr, def, N.lbold);
            if (by == DEF_OPEN) {
                if ((def & DEF_WALL) && !(def & DEF_IRON)) {   /* too heavy for it: it breaks the top middle block */
                    int x0, z0; dark_mouth_xz(k, w, 0, 0, &x0, &z0);
                    int y0 = height_at(x0, z0) + 1;
                    for (int o = 0; o < 3 && get(x0, y0 + 1, z0) == GATE; o++) { dark_mouth_xz(k, w, o == 0 ? -1 : 1, 0, &x0, &z0); y0 = height_at(x0, z0) + 1; }
                    if (get(x0, y0 + 1, z0) != GATE) set_block(x0, y0 + 1, z0, AIR);
                    N.def[w] = (uint8_t)dark_mouth(k, w);
                    trail(TK_MOUTH, w | (N.def[w] & 15) << 3 | 128 | 64);
                    keep_store_add(N.keep, KR_STONE, 1);
                    N.broke++;
                    ui_fmt(N.msg, sizeof N.msg, "A %s BROKE THE %s WALL", who, dark_side_name[w]);
                    sfx_at(SFX_GROWL, (float)x0, (float)y0 + 1, (float)z0);
                } else ui_fmt(N.msg, sizeof N.msg, "A %s GOT IN BY THE %s", who, dark_side_name[w]);
                N.used |= (uint8_t)(1 << w);
                set_phase(m, DKP_IN);
                return DKW_WALK;
            }
            N.stopped++;
            tally_dark(by == DEF_WALL ? TD_STOP_WALL : by == DEF_WATER ? TD_STOP_WATER : TD_STOP_LIGHT);
            if (R->tries) tally_dark(TD_PUSH_STOP);
            if (++R->tries < DK_TRIES) {   /* round to the darkest way it has not tried */
                int q = 0;
                while (q < DK_WAYS && (R->tried >> N.order[q] & 1)) q++;
                if (q < DK_WAYS) {
                    R->way = N.order[q];
                    N.round++; tally_dark(TD_PUSH);
                    ui_fmt(N.msg, sizeof N.msg, "%s HELD A %s: IT GOES ROUND", dark_def_word(by), who);
                    set_phase(m, DKP_ROUND);
                    return DKW_WALK;
                }
            }
            ui_fmt(N.msg, sizeof N.msg, "A %s TURNED BACK AT THE %s", who, dark_side_name[w]);
            set_phase(m, DKP_GO);
            return DKW_WALK;
        }
    } else if (ph == DKP_IN) {             /* to the store (by the beacon), a bite, then home */
        if (N.keep == CAMP) {              /* a camp's food is on the ground: to the nearest, and eat it */
            if (!camp_target(m->x, m->z)) { R->st = R_DONE; set_phase(m, DKP_GO); return DKW_WALK; }   /* (eaten or gone: home) */
            tx = (float)T.x + 0.5f; tz = (float)T.z + 0.5f;
            float ex = tx - m->x, ez = tz - m->z;
            if (ex * ex + ez * ez < 1.6f * 1.6f) {
                camp_bite();
                N.bites++; tally_dark(TD_BITES);
                R->st = R_DONE;
                set_phase(m, DKP_GO);
                return DKW_WALK;
            }
        } else {
            tx = bx; tz = bz;
            if (rd < 1.6f) {
                int take = life_intake((float)R->kg, N.hunger), r = keep_bite(N.keep, take);
                N.bites++; tally_dark(TD_BITES);
                R->st = R_DONE;
                ui_fmt(N.msg, sizeof N.msg, "A %s TOOK %d %s", who, take, r >= 0 ? keep_res_name[r] : "");
                set_phase(m, DKP_GO);
                return DKW_WALK;
            }
        }
    } else {                               /* home: out the way it came */
        if (rd > DK_GONE) {
            if (R->st == R_OUT && !R->again) {   /* held at every way it tried: once more, later */
                R->st = R_LATER; R->again = 1; R->at = (uint16_t)(M.tod + DK_AGAIN < LK_DAY_LEN ? M.tod + DK_AGAIN : LK_DAY_LEN - 1);
                R->tries = 0; R->tried = 0;
                uint32_t s = hash4((int)M.tod, R->gene, m->pad2, 64);
                R->way = N.order[dark_pick(DK_WAYS, &s)];
            } else R->st = R_DONE;
            return DKW_GONE;
        }
        tx = bx + sdx[w] * (DK_GONE + 4.0f); tz = bz + sdz[w] * (DK_GONE + 4.0f);
    }
    float ex = tx - m->x, ez = tz - m->z, e = sqrtf(ex * ex + ez * ez) + 1e-4f;
    *wx = ex / e; *wz = ez / e;
    int leg = 1 + (m->pad3 & 0x30) + R->way, q = e * 4 < 254 ? (int)(e * 4) : 254;   /* headway: the nearest it came on this leg, in quarter blocks */
    if (m->pad0 != leg) { m->pad0 = (uint8_t)leg; m->pad1 = (uint8_t)q; m->stuck = 0; }
    else if (q + 2 <= m->pad1) { m->pad1 = (uint8_t)q; m->stuck = 0; }   /* half a block nearer: not stuck */
    return DKW_WALK;
}

void siege_killed(mob_t *m)                /* the player killed a raider: its cell learns harm */
{
    eco_harm(ffloor(m->x), ffloor(m->z));
    if (!N.on || m->pad2 < 1 || m->pad2 > N.n) return;
    nraider_t *R = &N.r[m->pad2 - 1];
    if (m->pad3 & DKR_HELD) N.trap[R->way] = TRAP_SPENT;   /* killed in the trap: nothing to tame */
    int ph = m->pad3 >> 4 & 3;
    if (ph == DKP_COME || ph == DKP_ROUND) { N.stopped++; if (R->tries) tally_dark(TD_PUSH_STOP); }
    N.killed++;
    R->st = R_DONE;
    tally_dark(TD_KILL);
}

void siege_lost(mob_t *m)                  /* out of the window: one on its way in comes again later */
{
    if (N.on && m->pad2 >= 1 && m->pad2 <= N.n) {
        nraider_t *R = &N.r[m->pad2 - 1];
        int ph = m->pad3 >> 4 & 3;
        if (R->st == R_OUT) R->st = ph == DKP_COME || ph == DKP_ROUND ? R_WAIT : R_DONE;
    }
    m->pad3 = 0; m->pad2 = 0;
}

/* Dawn at the traps: held in a lit one, a small hunter is a cat, a middle one a dog; else it climbs out. */
static void traps_dawn(const keep_t *k)
{
    for (int w = 0; w < DK_WAYS; w++) {
        int x, y, z;
        if (!N.trap[w] || N.trap[w] == TRAP_SPENT) continue;
        float kg = (float)(N.trap[w] - 1);
        for (int i = 0; i < MAX_MOBS; i++)
            if ((mobs[i].pad3 & DKR_HELD) && mobs[i].pad2 >= 1 && mobs[i].pad2 <= N.n && N.r[mobs[i].pad2 - 1].way == w) mobs[i].type = 0;
        bool pit = trap_at(k, w, &x, &y, &z), lit = pit && (fire_at(x, y, z) >= DK_LIT || fire_at(x, y + 1, z) >= DK_LIT);
        int kind = kg < DK_CAT_KG ? TA_CAT : TA_DOG;
        const char *why = !pit ? "THE TRAP WAS FILLED" : !lit ? "LIGHT A TRAP TO TAME" : kg >= DK_DOG_KG ? "TOO BIG TO KEEP" : NULL;
        char a[48], b[48];
        if (!why && tame_add(N.keep, kind)) {
            ui_fmt(a, sizeof a, "A %s STAYED: %d KG", tame_kind_name[kind], (int)kg);
            ui_fmt(b, sizeof b, kind == TA_CAT ? "IT HUNTS THE MICE AT THIS TOWN" : "IT WARDS A WAY (SEE NIGHTS)");
            trail(TK_TAME, 128 | kind);
            fx_glint(x, y, z, 1);                    /* its gold: the tame mark */
        } else {
            ui_fmt(a, sizeof a, "THE TRAPPED ONE CLIMBED OUT");
            ui_fmt(b, sizeof b, "%s", why ? why : "THIS TOWN HAS 4 TAME");
            trail(TK_TAME, 128 | 64 | kind);
        }
        toast(a, b);
    }
}

void siege_dawn(void)
{
    guards_dawn();
    const keep_t *k = N.on ? night_keep() : NULL;
    if (k) traps_dawn(k);
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pad3) { mobs[i].pad3 = 0; mobs[i].pad2 = 0; }   /* the sun sends them home as any hunter */
    if (!N.on) return;
    N.on = 0;
    if (k)                                 /* the ways crossed wear: tracks to read by day */
        for (int w = 0; w < DK_WAYS; w++)
            if (N.used >> w & 1)
                for (int t = 2; t <= 12; t++) { int x, z; dark_mouth_xz(k, w, 0, t, &x, &z); if (in_window(x, z)) wear(x, z, GRAVEL); }
    if (N.keep == CAMP) { trail(TK_NIGHT, 128 | N.bites); return; }   /* a camp is no town: no book, no pay, no toast (the bitten crops and the tracks are the news) */
    dark_raider_t rr[DK_RMAX];
    for (int i = 0; i < N.n; i++) rr[i] = (dark_raider_t){ (float)N.r[i].kg, N.r[i].bold, N.r[i].swim };
    dark_land_t l; if (k) dark_land_at(k->x, k->z, &l); else l.defs = DEF_WALL | DEF_WATER | DEF_LIGHT;
    int defs[3], nd = 0; float ex[3];
    for (int b = DEF_WALL; b <= DEF_LIGHT; b <<= 1) if (l.defs & b) { ex[nd] = dark_expect(N.cbold, N.hunger, N.pack, N.food, N.big, N.swim, b, N.lbold); defs[nd++] = b; }
    float luck = 0, ch = 0;
    if (nd) dark_book(rr, N.n, defs, ex, nd, N.bites, N.lbold, &luck, &ch);
    bool held = N.bites <= DK_HELD;
    if (k) keep_pay(N.keep, held ? 3 : 1);
    if (k && held) march_night_held(k->x, k->z);   /* 3 in a region take it: the next circle opens */
    SG.nights++; SG.held += held;
    SG.luck10 = (int16_t)(SG.luck10 + (int)(luck * 10)); SG.choices10 = (int16_t)(SG.choices10 + (int)(ch * 10));
    SG.last_bites = N.bites; SG.last_r = N.n; SG.last_keep = (uint8_t)N.keep;
    SG.last_luck10 = (int8_t)(luck * 10); SG.last_choices10 = (int8_t)(ch * 10);
    char a[48], b[48];
    ui_fmt(a, sizeof a, "%s: %d BITES, +%d DAYS' WORTH", held ? "NIGHT HELD" : "NIGHT LOST", N.bites, held ? 3 : 1);
    int l10 = (int)(luck * 10), c10 = (int)(ch * 10), la = l10 < 0 ? -l10 : l10, ca = c10 < 0 ? -c10 : c10;
    ui_fmt(b, sizeof b, "LUCK %s%d.%d  YOUR CHOICES %s%d.%d", l10 < 0 ? "-" : "+", la / 10, la % 10, c10 < 0 ? "-" : "+", ca / 10, ca % 10);
    if (N.n) toast(a, b);
    if (held) tally_dark(TD_HELD);
    trail(TK_NIGHT, 128 | N.bites);
}

bool siege_hud(char l[3][48], int *col)
{
    hud_h = 0;
    if (S.nights == NIGHTS_NONE) return false;
    int t = N.on ? N.keep : town_near(P.x, P.z, SIEGE_R);
    if (t < 0) return false;
    const keep_t *k = keep_get(t);
    if (!k) return false;
    if (N.on) {
        int left = 0;
        for (int i = 0; i < N.n; i++) left += N.r[i].st != R_DONE;
        ui_fmt(l[0], 48, "HUNTERS: %d OF %d STILL OUT", left, N.n);
        ui_fmt(l[1], 48, "%s", N.msg);
        ui_fmt(l[2], 48, "BITES %d. %d OR FEWER: HELD, PAYS 3 DAYS", N.bites, DK_HELD);
        *col = N.bites > DK_HELD;
        hud_h = (uint32_t)left ^ (uint32_t)N.bites << 8 ^ hash4(N.msg[2], N.msg[6], N.msg[10], N.msg[14]);
    } else {
        uint8_t o[DK_WAYS];
        dark_ways(k, o);
        int d[3];
        for (int i = 0; i < 3; i++) d[i] = dark_mouth(k, o[i]);
        ui_fmt(l[0], 48, "DARKEST WAYS: %s %s, %s %s, %s %s", dark_side_name[o[0]], dark_def_word(d[0]), dark_side_name[o[1]], dark_def_word(d[1]),
               dark_side_name[o[2]], dark_def_word(d[2]));
        int pack, bold; float hu;
        int n = dark_tonight(k, &pack, &bold, &hu);
        ui_fmt(l[1], 48, "HUNTERS HERE: A PACK OF %d, %d BOLD ENOUGH", pack, n);
        l[2][0] = 0;
        *col = 0;
        hud_h = (uint32_t)(o[0] | o[1] << 3 | o[2] << 6) ^ (uint32_t)(d[0] | d[1] << 5 | d[2] << 10) << 9 ^ (uint32_t)(pack | n << 4) << 24 ^ (uint32_t)t << 28;
    }
    hud_h = hud_h * 2654435761u + 1u;
    return true;
}

uint32_t siege_sig(void) { char l[3][48]; int c; return siege_hud(l, &c) ? hud_h : 0; }

int dark_trap(int w) { return N.on && N.trap[w] != TRAP_SPENT ? N.trap[w] : 0; }

bool dark_night(int *keep, int *bites, int *left)
{
    if (!N.on || N.keep == CAMP) return false;
    *keep = N.keep; *bites = N.bites; *left = 0;
    for (int i = 0; i < N.n; i++) *left += N.r[i].st != R_DONE;
    return true;
}
void dark_book_sums(int *nights, int *held, float *luck, float *choices)
{
    *nights = SG.nights; *held = SG.held; *luck = SG.luck10 / 10.0f; *choices = SG.choices10 / 10.0f;
}

static int sign10(char *b, int v) { int a = v < 0 ? -v : v; return ui_fmt(b, 12, "%s%d.%d", v < 0 ? "-" : "+", a / 10, a % 10); }

/* The town the NIGHTS tab shows: tonight's, else the near one. */
int dark_town(void)
{
    int t = N.on ? N.keep : town_near(P.x, P.z, SIEGE_R);
    return t >= 0 && keep_get(t) ? t : -1;
}

int dark_lines(char l[][48], int max)
{
    int n = 0;
    char a[12], b[12];
    if (max < 5) return 0;
    ui_fmt(l[n++], 48, "NIGHTS %d  HELD %d  (UP TO %d BITES)", SG.nights, SG.held, DK_HELD);
    sign10(a, SG.luck10); sign10(b, SG.choices10);
    ui_fmt(l[n++], 48, "LUCK %s   YOUR CHOICES %s", a, b);
    if (SG.nights) {
        sign10(a, SG.last_luck10); sign10(b, SG.last_choices10);
        ui_fmt(l[n++], 48, "LAST: %d BITES  LUCK %s  YOU %s", SG.last_bites, a, b);
    }
    int t = dark_town();
    const keep_t *k = t >= 0 ? keep_get(t) : NULL;
    if (!k) { ui_fmt(l[n++], 48, "NO TOWN WITHIN %d BLOCKS", SIEGE_R); return n; }
    int pack, bold, gh = 0; float hu;
    int c = dark_tonight(k, &pack, &bold, &hu);
    if (dark_guarded(t, &gh)) ui_fmt(l[n++], 48, "TOWN: PACK %d, %d BOLD. AWAY: %s", pack, c, gh ? "HELD" : "LOST");
    else ui_fmt(l[n++], 48, "TOWN: A PACK OF %d, %d BOLD ENOUGH", pack, c);
    uint8_t o[DK_WAYS], rank[DK_WAYS];
    dark_ways(k, o);
    for (int i = 0; i < DK_WAYS; i++) rank[o[i]] = (uint8_t)(i + 1);
    for (int w = 0; w < DK_WAYS && n < max; w += 2)   /* by bearing, two a line: its darkness rank and its answer */
        ui_fmt(l[n++], 48, "%s %d %s    %s %d %s", dark_side_name[w], rank[w], dark_def_word(dark_mouth(k, w)),
               dark_side_name[w + 1], rank[w + 1], dark_def_word(dark_mouth(k, w + 1)));
    const char *card[8];
    int nc = dark_land_card(k->x, k->z, card);
    for (int i = 0; i < nc && n < max; i++) ui_fmt(l[n++], 48, "%s", card[i]);
    return n;
}

void siege_clear(void) { tame_fix(); memset(&GU, 0, sizeof GU); memset(&GN, 0, sizeof GN); memset(&SG, 0, sizeof SG); memset(&N, 0, sizeof N); memset(&C, 0, sizeof C); T.y = 255; hud_h = 0; }
bool siege_save(void) { SG.magic = SIEGE_MAGIC; return svc_save_write(&SG, sizeof SG); }
size_t siege_size(void) { return sizeof SG; }
void siege_load(bool there)
{
    if (!there || !svc_load_read(&SG, sizeof SG) || SG.magic != SIEGE_MAGIC) memset(&SG, 0, sizeof SG);
    memset(&N, 0, sizeof N); memset(&C, 0, sizeof C); T.y = 255; hud_h = 0;
}

/* The old nests' tail: kept for its place in the save (the tails after it keep theirs), written as zeros. */
#define DK_TAIL 280
size_t dark_size(void) { return DK_TAIL; }
bool dark_save(void) { uint8_t b[DK_TAIL]; memset(b, 0, sizeof b); return svc_save_write(b, sizeof b); }
void dark_load(bool there) { uint8_t b[DK_TAIL]; tame_fix(); if (there) svc_load_read(b, sizeof b); }

/* One town's night while you are away, on its ways as last read with its dogs as now: its bites. */
static int guard_night(int t, int i, int *used)
{
    const keep_t *k = keep_get(t);
    uint8_t order[DK_WAYS];
    int defs[DK_WAYS], wards = tame_wards(t);
    uint32_t o = GU.e[i < 0 ? 0 : i][5] | (uint32_t)GU.e[i < 0 ? 0 : i][6] << 8 | (uint32_t)GU.e[i < 0 ? 0 : i][7] << 16;
    *used = 0;
    for (int w = 0; w < DK_WAYS; w++) {
        order[w] = (uint8_t)(i < 0 ? (uint32_t)w : o >> (w * 3) & 7);
        defs[w] = (i < 0 ? 0 : unpack4(GU.e[i][1 + w / 2] >> (w & 1) * 4 & 15)) | (wards >> w & 1 ? DEF_DOG : 0);
    }
    nraider_t r[DK_RMAX];
    uint32_t rng = hash4(k->x ^ (int)M.seed, k->z, (int)M.day, 81);
    int n = draw_night(k, order, r, rng), bites = 0, lb = light_bold_of(k), pk, cb, fd; float hu;
    cell_night(k, &pk, &cb, &hu, &fd);
    for (int q = 0; q < n; q++) {
        dark_raider_t rr = { (float)r[q].kg, r[q].bold, r[q].swim };
        int first = 0;
        while (first < DK_WAYS - 1 && order[first] != r[q].way) first++;
        int by = dark_try(&rr, first, order, defs, lb);
        if (by < 0) by = dark_try(&rr, dark_pick(DK_WAYS, &rng), order, defs, lb);   /* held: once more, later */
        if (by < 0) continue;
        *used |= 1 << by;
        bites++;
        keep_bite(t, life_intake((float)r[q].kg, hu));   /* the store: wheat first, by its mass and hunger, as on screen */
    }
    bool held = bites <= DK_HELD;
    if (i >= 0) GU.e[i][0] = (uint8_t)((GU.e[i][0] & 127) | held << 7);
    trail(TK_GUARD, (uint8_t)(held << 7 | (bites > 127 ? 127 : bites)));
    return bites;
}

static void guards_dusk(void)
{
    GU.day = (uint16_t)M.day;
    GN.n = 0;
    for (int t = 0; t < KEEPS_ALL; t++) {
        const keep_t *k = keep_get(t);
        if (!k) continue;
        float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
        if (dx * dx + dz * dz < (float)(SIEGE_R * SIEGE_R)) continue;   /* the player is here: it is the player's night */
        if (in_window(k->x, k->z)) { uint8_t o[DK_WAYS]; dark_ways(k, o); gu_read(t, k, o); }   /* in sight: read now */
        int i = gu_find(t), used;
        if (GN.n >= KEEPS_ALL) continue;
        GN.town[GN.n] = (int8_t)t; GN.bites[GN.n] = (uint8_t)guard_night(t, i, &used); GN.used[GN.n] = (uint8_t)used; GN.n++;
    }
}

static void guards_dawn(void)
{
    if (!GN.n) return;
    int held = 0, worst = 0, dogs = 0;
    for (int q = 0; q < GN.n; q++) {
        const keep_t *k = keep_get(GN.town[q]);
        if (!k) continue;
        for (int w = 0; w < DK_WAYS; w++)       /* the ways crossed wear to gravel where the ground is in reach: tracks, seen and not told */
            if (GN.used[q] >> w & 1)
                for (int t = 2; t <= 12; t++) { int x, z; dark_mouth_xz(k, w, 0, t, &x, &z); if (in_window(x, z)) wear(x, z, GRAVEL); }
        if (!tame_wards(GN.town[q])) continue;  /* a town with no dog: its news is its store and its tracks */
        bool h = GN.bites[q] <= DK_HELD;
        dogs++;
        held += h;
        if (h) keep_pay(GN.town[q], 1);
        if (GN.bites[q] > worst) worst = GN.bites[q];
    }
    GN.n = 0;
    if (!dogs) return;
    char a[48], b[48];
    ui_fmt(a, sizeof a, "DOGS HELD %d OF %d TOWN%s", held, dogs, dogs == 1 ? "" : "S");
    if (held == dogs) ui_fmt(b, sizeof b, "EACH HELD TOWN: +1 DAY'S WORTH");
    else ui_fmt(b, sizeof b, "THE WORST: %d BITES (SEE NIGHTS)", worst);
    toast(a, b);
}

int dark_guarded(int t, int *held)
{
    int i = gu_find(t);
    if (i < 0) return 0;
    if (held) *held = GU.e[i][0] >> 7;
    return GU.day ? 1 : 0;
}

size_t guards_size(void) { return sizeof GU; }
bool guards_save(void) { return svc_save_write(&GU, sizeof GU); }
void guards_load(bool there)
{
    memset(&GN, 0, sizeof GN);
    if (!there || !svc_load_read(&GU, sizeof GU)) memset(&GU, 0, sizeof GU);
    for (int i = 0; i < GU_N; i++) if ((GU.e[i][0] & 127) > KEEPS_ALL) memset(GU.e[i], 0, 8);   /* an old save's (12 towns, 4 B each): free */
}

size_t siege_ram(void) { return sizeof SG + sizeof N + sizeof C + sizeof T + sizeof hud_h + sizeof GU + sizeof GN; }

/* The rule card: what a town's land does to its night, a line a rule in play (none at home). */
int dark_land_card(int x, int z, const char *out[8])
{
    dark_land_t l;
    int n = 0;
    if (!dark_land_at(x, z, &l)) return 0;
    if (!(l.defs & DEF_WATER)) out[n++] = "ASH: WATER IS NO ANSWER HERE";
    if (!(l.defs & DEF_WALL)) out[n++] = "BARE: YOUR BLOCKS ARE NO WALL HERE";
    if (!(l.defs & DEF_LIGHT)) out[n++] = "DARK: LIGHT IS NO ANSWER HERE";
    if (l.flood) out[n++] = "FLOOD: THE LOW MOUTH FILLS AT DUSK";
    return n;
}

/* A region's land: ASH dries water at a mouth, BARE's placed blocks never wall it, DARK's light never holds there;
 * a land takes at most one answer (the first of its rules in that order). FLOOD fills the lowest mouth at dusk. */
void dark_land(int rules, dark_land_t *o)
{
    *o = (dark_land_t){ .defs = DEF_WALL | DEF_WATER | DEF_LIGHT };
    static const uint8_t cut_rule[3] = { MR_ASH, MR_BARE, MR_DARK }, cut_def[3] = { DEF_WATER, DEF_WALL, DEF_LIGHT };
    for (int i = 0; i < 3; i++)
        if (rules >> cut_rule[i] & 1) { o->defs &= (uint8_t)~cut_def[i]; break; }
    o->flood = (rules >> MR_FLOOD & 1) && (o->defs & DEF_WATER);   /* ASH dries it */
}

/* ---------- the night's rules: pure functions, no world ---------- */
uint32_t dark_rand(uint32_t *s) { uint32_t x = *s ? *s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
float dark_unit(uint32_t *s) { return (float)(dark_rand(s) >> 8) / 16777216.0f; }

/* A pack is not of one mind: its hunters' boldness spreads evenly round the cell's, and hunger adds to each. */
int dark_bold(int cell_bold, float hunger, int i, int pack)
{
    int off = pack > 1 ? -DK_SPREAD + 2 * DK_SPREAD * i / (pack - 1) : 0;
    float b = (float)(cell_bold + off) + LIFE_HUNGER_BOLD * hunger;
    return b < 0 ? 0 : b > 255 ? 255 : (int)b;
}

bool dark_comes(int bold, int food) { return food > 0 && bold >= DK_COME_BOLD; }

int dark_stopper(const dark_raider_t *r, int def, int light_bold)
{
    if ((def & DEF_DOG) && r->bold < DK_DOG_BOLD) return DEF_DOG;
    if ((def & DEF_WALL) && ((def & DEF_IRON) || r->kg < DK_BREAK_KG)) return DEF_WALL;
    if ((def & DEF_WATER) && !r->swim) return DEF_WATER;
    if ((def & DEF_LIGHT) && r->bold < light_bold) return DEF_LIGHT;
    return DEF_OPEN;
}
bool dark_pass(const dark_raider_t *r, int def, int light_bold) { return dark_stopper(r, def, light_bold) == DEF_OPEN; }

int dark_pick(int n, uint32_t *s)
{
    int i = 0;
    while (i < n - 1 && (dark_rand(s) & 1)) i++;
    return i;
}

int dark_try(const dark_raider_t *r, int rank, const uint8_t order[DK_WAYS], int defs[DK_WAYS], int light_bold)
{
    int tried = 0, w = order[rank];
    for (int t = 0; t < DK_TRIES; t++) {
        tried |= 1 << w;
        if (dark_pass(r, defs[w], light_bold)) {
            if ((defs[w] & DEF_WALL) && !(defs[w] & DEF_IRON)) defs[w] &= ~DEF_WALL;   /* it broke the wall: open for the rest */
            return w;
        }
        int q = 0;
        while (q < DK_WAYS && (tried >> order[q] & 1)) q++;
        if (q >= DK_WAYS) break;
        w = order[q];
    }
    return -1;
}

/* Hunters expected through one answer at every way: the pack's spread of boldness, a share big and a share that swims. */
float dark_expect(int cell_bold, float hunger, int pack, int food, float big, float swim, int def, int light_bold)
{
    float e = 0;
    for (int i = 0; i < pack; i++) {
        int b = dark_bold(cell_bold, hunger, i, pack);
        if (!dark_comes(b, food)) continue;
        for (int c = 0; c < 4; c++) {
            dark_raider_t r = { c & 1 ? DK_BREAK_KG : 0, (uint8_t)b, (uint8_t)(c >> 1) };
            e += (c & 1 ? big : 1 - big) * (c >> 1 ? swim : 1 - swim) * dark_pass(&r, def, light_bold);
        }
    }
    return e * life_raid_share((float)food);
}

void dark_book(const dark_raider_t *r, int n, const int *defs, const float *expect, int ndefs, int bites, int light_bold, float *luck, float *choices)
{
    int best = 0;
    for (int d = 1; d < ndefs; d++) if (expect[d] < expect[best]) best = d;
    int at_best = 0;
    for (int i = 0; i < n; i++) at_best += dark_pass(&r[i], defs[best], light_bold);
    *luck = (float)at_best - expect[best];
    *choices = (float)(bites - at_best);
}
