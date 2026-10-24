/*
 * fish.c - fish and fishing (ALIVE.md step 10): fish live in the water from its own conditions, and catching one is a
 * skill. No fixed kinds: a fish is a size (gene 0..255, 20 g .. 10 kg), bigger in deeper water (Heincke's law). How
 * many bite at a spot, per 256 of a usual spot's (deep, open water, the warmth's best, by day: one bite in FISH_BASE_S):
 *
 *   depth     one block a quarter, two 0.7 (the small and few live in the shallows)
 *   cover     a tree's crown over the water or a log in it 1.9 (woody cover held 1.9 times the trout: Fausch 1995),
 *             a bank's edge 1.3
 *   warmth    the water's (0.7 of the air's swing round its year: Mohseni 1998): best within 4 C of the place's own best (its year's mean + 6 C,
 *             14..26 C), a quarter 12 C colder, a fifth 10 C warmer (trout feed most at 10-18 C, sluggish under, stressed over)
 *   the hour  dawn and dusk a sixth more (walleye anglers did 10-15% better then: the Escanaba creel)
 *   moths     a light open to the sky within 3 blocks of the water on a warm night (small.c): its moths fall in, an
 *             eighth more for each (four: half again). Land insects falling in are 44% of a forest stream fish's food in
 *             the year (Nakano & Murakami 2001), and lights over water draw fish to feed (the lamps of light fishing,
 *             FAO); the bait's twice stays the bigger lever. The rises and the fish seen show it first
 *   fished    a spot fished out at half till the next day; one scared at a quarter for 40 s
 *   bait      a worm on the hook (signs.c: picked up off wet ground, or dug) twice: live bait caught 2.3 times the
 *             fish an hour of artificial lures (0.44 against 0.19 a hour: Bailey et al. 2019, Wisconsin creel) and
 *             1.7 times the odds of a catch (0.58 against 0.34: PLOS ONE 2021, no gain for muskellunge). A cast
 *             with a worm in the bag baits the hook; the fish that takes, takes the worm. A frog (small.c, caught
 *             on its bank) goes on instead where the water is 3 deep: twice the bites too, but only from a fish whose
 *             prey window holds a 25 g frog (life.h: two decades under its mass in water, 0.25 kg up); a smaller one
 *             leaves it (pike and bass take frogs; a perch's mouth is too small)
 *
 * Tadpoles: while the year warms toward its peak (spawn to froglet: spring into early summer) a black cloud of them in
 * shallows 6 C up (they grow from about 5 C), 1-2 deep, not a river's run, as often as the land holds frogs (small.c
 * frog_k), fewer where fish are many (fish eat them: frogs breed where fish are few). After the warmest day, none.
 *
 * Rises show where fish are before any text: rings on the water as many as the spot holds, four times the day's at
 * dusk (the evening rise: insects hatch most then), twice at dawn; none in rain or under 8 C. A big one jumps. Not
 * pressure (no clear effect), nor the moon (a small one next to the light: Shaw et al. 2021).
 *
 * The line: a cast flies where you aim (up to FISH_CAST); a fish nibbles 0 to 3 times (the bob dips), then takes (the
 * bob goes under, a plunk): strike then, in half a second to a second; too soon scares it off, too late it is gone.
 * Hooked, the fish runs and rests by its body: a run's pull grows with its mass^2/3, its speed with its length, its
 * runs last as long as its stamina (fish burst at ~10 lengths a second for under 20 s: Videler & Wardle 1991). Reel
 * while it rests; reeling against a run snaps the line, slack line lets it throw the hook; a turn of your view to the
 * side away from its run tires it faster (side pressure). Brought to your feet tired, it is yours.
 */
#include <math.h>
#include <string.h>
#include "lightkeep.h"

static int iab(int v) { return v < 0 ? -v : v; }   /* (the board links no libc abs) */

#define RING_T   48                        /* frames a ring is seen */
#define REEL     0.12f                     /* blocks of line a frame reeling */
#define DRAG     0.55f                     /* the line's pull while it pays out (of what breaks it) */
#define COVER_K  486
#define BANK_K   333
#define SPOOK_T  (40 * 30)                 /* frames a scared spot bites a quarter */
#define FLEE     10                        /* frames a scattered fish is seen darting off */
#define SHOW_R   5                         /* grid squares (2 blocks) out from yours that fish show in */
#define SHOW_K   100                       /* a square's chance of fish in it, per 65536, a unit of bite rate */
#define SHOW_LIT 4                         /* the light (of 7) at the water a shadow is seen in */
#define SLOT     (30 * 30)                 /* frames a fish keeps its square */
#define TADS_K   5                         /* a shallow square's chance of tadpoles, per frog_k: a quarter of a warm spring pond's */
#define FROG_KG  0.025f                    /* a frog on the hook: a fish takes it if its prey window holds this */
#define MOTH_FALL 3                        /* blocks from a light its moths fall in the water */
#define STRIDER_K 2400                     /* a still-water square's chance of a water strider a slot, per 65536, at 22 C up (a pond edge
                                              shows a few, a game-scale knob; the warmth carries the place) */
#define CRAY_K   2600                      /* a clear shallow square's chance of a crayfish, per 65536, in a stream (a third of it in still water) */
#define CRAY_SLOT (240 * 30)               /* frames a crayfish keeps its stone */
#define CRAY_KG  0.03f                     /* a crayfish on the hook: a fish takes it if its prey window holds this (a signal crayfish of 8 cm: 30 g) */
#define MOTH_FISH 32                       /* bites per 256 for each moth at it: four, half again */

typedef struct { float x, z; uint8_t y, t, big, pad; } ring_t;
static ring_t ring[FISH_RINGS];
static struct {
    float bx, by, bz, ox, oy, oz;          /* the bob; a cast's start */
    float fx, fz, head, line, ten, stam;   /* the fish on; its heading; line out; its tension; stamina 0..1 */
    uint16_t t, n, next, phase;            /* frames in the state; a cast's flight; to the next nibble; left of a run or rest */
    uint8_t st, gene, nib, dip, take, run, over, slack, jump, top, reel, lean, bait;   /* bait: a worm on the hook */
} F;
static struct { int16_t x, z; uint16_t day; } fished[4];   /* day: the game day + 1 (0 none) */
static struct { int16_t x, z; uint16_t t; } spooked[4];   /* scared fish: frames left of SPOOK_T */
typedef struct { int16_t x, z; uint8_t y, gene, d, pad; } show_t;
static show_t show[FISH_SHOW];             /* the nearest fish seen in the water now (scan) */
static uint8_t nshow;
static show_t stage[FISH_SHOW];
static float stage_d[FISH_SHOW];
static uint8_t nstage;
static uint32_t now;
static uint8_t told;                       /* the answers given this visit */
static uint8_t tads_on;                    /* tadpoles in sight (the trail's once a sighting) */
static show_t pin;                         /* (tests) a strider or crayfish kept in view: pad 0 none */
static uint8_t life_on;                    /* water striders (1) and crayfish (2) in sight (the trail's once a sighting) */
static struct { int16_t gx, gz; uint16_t slot; } cray_took[2];   /* crayfish squares picked bare: the slot (low 16 bits, | 1; 0 none) */
int fish_caught, fish_lost;
uint16_t fish_best_g, fish_count;

size_t fish_ram(void) { return sizeof ring + sizeof F + sizeof fished + sizeof spooked + sizeof show + sizeof nshow + sizeof stage + sizeof stage_d + sizeof nstage + sizeof now + sizeof told + sizeof tads_on + sizeof life_on + sizeof cray_took + sizeof pin + sizeof fish_caught * 2 + sizeof fish_best_g * 2 + sizeof(int) + 1; }   /* (+ scan's tk and cave) */
static void calm(void) { memset(ring, 0, sizeof ring); memset(&F, 0, sizeof F); memset(fished, 0, sizeof fished); memset(spooked, 0, sizeof spooked); memset(cray_took, 0, sizeof cray_took); memset(&pin, 0, sizeof pin); nshow = 0; told = 0; life_on = 0; }
void fish_clear(void) { calm(); fish_best_g = fish_count = 0; }
size_t fish_size(void) { return 4; }
bool fish_save(void) { uint16_t t[2] = {fish_best_g, fish_count}; return svc_save_write(t, sizeof t); }
void fish_load(bool there)
{
    uint16_t t[2] = {0, 0};
    calm();
    if (!there || !svc_load_read(t, sizeof t)) t[0] = t[1] = 0;
    fish_best_g = t[0]; fish_count = t[1];
}

static float surf(float x, int top, float z) { return (float)top + (float)water_h16(ffloor(x), top, ffloor(z)) / 16; }   /* the water's face */
static float fsurf(void) { return surf(F.fx, F.top, F.fz); }
static uint32_t roll(int salt) { return hash4((int)now, salt, F.gene, 991); }
float fish_kg(int gene) { return 0.02f * powf(10, 2.7f * (float)gene / 255); }
int fish_gene(int d, uint32_t h)          /* a fish at depth d: 40 + 25 a block (to 6) give or take 60 */
{
    int g = 40 + 25 * (d < 6 ? d : 6) + (int)(h % 121) - 60;
    return g < 0 ? 0 : g > 255 ? 255 : g;
}
static float len_m(float kg) { return cbrtf(kg * 100000) * 0.01f; }   /* a fish's length: W = 0.01 L^3 (g, cm) */

/* ---------- the water ---------- */

int fish_depth(int x, int z, int *top)
{
    if (!in_window(x, z)) return 0;
    int y = colh_at(x, z), b = get(x, y, z);
    if (b == WATER) while (y < WH - 2 && get(x, y + 1, z) == WATER) y++;   /* the bed is the top opaque block */
    else {                                 /* a crown or a log over the water: down through them */
        for (y--; y > 0; y--) {
            b = get(x, y, z);
            if (b == WATER || b == ICE) break;
            if (b != AIR && b != LEAVES && b != LOG && b != LOG_X && b != LOG_Z) return 0;
        }
        if (y <= 0 || b != WATER) return 0;
    }
    if (get(x, y + 1, z) == ICE) return 0;
    int d = 0;
    while (d < 8 && y - d > 0 && get(x, y - d, z) == WATER) d++;
    *top = y;
    return d;
}

static bool cover_b(int b) { return b == LEAVES || b == LOG || b == LOG_X || b == LOG_Z; }
static int cover_k(int x, int y, int z)
{
    bool bank = false;
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            for (int h = 0; h <= 4; h++) if (cover_b(get(x + dx, y + h, z + dz))) return COVER_K;
            int b = get(x + dx, y, z + dz);
            if (b != WATER && (bflag[b] & F_SOLID)) bank = true;
        }
    return bank ? BANK_K : 256;
}

static int water_t(int x, int z)           /* water swings 0.7 of the air's year round the year's mean, not under 0 C
                                              (streams follow the air at a slope of about 0.7: Mohseni 1998) */
{
    int m = climate_at(x, z).t, t = m + (season_temp(x, z) - m) * 7 / 10;
    return t < T_FREEZE ? T_FREEZE : t;
}

static int temp_k(int x, int z)            /* how lively the water's warmth makes them, per 256 */
{
    int t = water_t(x, z), opt = climate_at(x, z).t + 6 * DEG;
    if (opt < T_FREEZE + 14 * DEG) opt = T_FREEZE + 14 * DEG;
    if (opt > T_FREEZE + 26 * DEG) opt = T_FREEZE + 26 * DEG;
    int d = t - opt;
    if (iab(d) <= 4 * DEG) return 256;
    if (d > 0) return d >= 10 * DEG ? 51 : 256 - 205 * (d - 4 * DEG) / (6 * DEG);
    if (d >= -12 * DEG) return 64 + 192 * (d + 12 * DEG) / (8 * DEG);
    int c = t - (T_FREEZE + DEG), span = opt - 12 * DEG - (T_FREEZE + DEG);   /* toward near nothing at 1 C */
    return c <= 0 || span <= 0 ? 13 : 13 + 51 * c / span;
}

static int bite_hour(void)                 /* dawn and dusk, an hour and a half either side: a sixth more */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    return t < h * 3 / 2 || (t >= set - h * 3 / 2 && t < set + h * 3 / 2) || t >= LK_DAY_LEN - h * 3 / 2 ? 294 : 256;
}

int fish_rise_k(void)                      /* the evening rise four times the day's, the dawn's twice, the night's 1.5 */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t >= set - 2 * h && t < set + h) return 1024;
    if (t < 2 * h || t >= LK_DAY_LEN - h) return 512;
    return t >= set ? 384 : 256;
}

static int spot_k2(int x, int z, int *top, int *d, bool scared)   /* the fish a spot holds, per 256 of a usual one's (not the hour); scared: with the scared spots counted */
{
    *d = fish_depth(x, z, top);
    if (!*d) return 0;
    int r = *d == 1 ? 64 : *d == 2 ? 179 : 256;
    r = r * cover_k(x, *top, z) >> 8;
    r = r * temp_k(x, z) >> 8;
    r = r * (256 + MOTH_FISH * small_moths(x, z, MOTH_FALL)) >> 8;   /* moths at a light by the water fall in */
    for (int k = 0; k < 4; k++)
        if (fished[k].day == (uint16_t)(M.day + 1) && iab(fished[k].x - x) <= 3 && iab(fished[k].z - z) <= 3) r >>= 1;
    for (int k = 0; k < 4; k++)
        if (scared && spooked[k].t && iab(spooked[k].x - x) <= 4 && iab(spooked[k].z - z) <= 4) { r >>= 2; break; }
    return r;
}
static int spot_k(int x, int z, int *top, int *d) { return spot_k2(x, z, top, d, true); }

int fish_rate(int x, int z) { int top, d, r = spot_k(x, z, &top, &d); return r * bite_hour() >> 8; }
/* the take a spot holds with no fish scared off it: what an otter or a heron comes for (their own taking must not drive them off, LIFE.md 9 step 8b) */
int fish_stock(int x, int z) { int top, d, r = spot_k2(x, z, &top, &d, false); return r * bite_hour() >> 8; }

/* ---------- what shows ---------- */

static void add_ring(float x, float z, int y, int big)
{
    int k = 0;
    for (int i = 1; i < FISH_RINGS; i++) if (ring[i].t < ring[k].t) k = i;   /* a free one or the oldest */
    ring[k] = (ring_t){x, z, (uint8_t)y, RING_T, (uint8_t)big, 0};
}
void fish_ring_at(float x, float z, int big) { int top; if (fish_depth(ffloor(x), ffloor(z), &top)) add_ring(x, z, top, big); }

static void rises(void)                    /* every 20 frames: a column near you, a ring as often as the spot holds fish */
{
    uint32_t h = roll(1);
    float a = (float)(h & 1023) * (6.2832f / 1024), r = (float)(3 + (h >> 10) % 14);
    int x = ffloor(P.x + fcos(a) * r), z = ffloor(P.z + fsin(a) * r), top, d;
    int k = spot_k(x, z, &top, &d);
    if (!k || water_t(x, z) < T_FREEZE + 8 * DEG || climate_weather_at(x, z)) return;
    float p = (float)k * (float)fish_rise_k() * (0.15f / 65536);
    if ((float)(h >> 16 & 1023) >= p * 1024) return;
    int gene = fish_gene(d, roll(2));
    float fx = (float)x + 0.2f + (float)(h >> 26 & 7) * 0.08f, fz = (float)z + 0.2f + (float)(h >> 29) * 0.08f;
    add_ring(fx, fz, top, gene > 150);
    if (gene > 150) fx_splash(fx, surf(fx, top, fz), fz);
    sfx_at_pitch(SFX_PLIP, gene > 150 ? -7 : 0, fx, (float)top + 1, fz);
    food_sign_at(x, top + 1, z);   /* hungry: the rise glints as food does */
}

/* ---------- fish seen in the water (LIFE.md step 4) ----------
 * The bites' own fish, shown: a 2x2-block square of water holds a fish, or a school of small ones, as often as its
 * bite rate has it (fish_rate x SHOW_K / 65536: the depth, cover, warmth, hour, a fished-out or scared spot), so what
 * you see is what bites. Seen only through clear water: 2 blocks deep at most, not murky (a lush land's water), lit,
 * no rain breaking the face. A fish keeps its square SLOT frames, cruising round its block, and sinks out of sight at
 * the end (another square's turn). Walking (faster than a sneak) within 2 blocks scatters them: each darts off in
 * FLEE frames leaving a swirl, and the spot is scared (a quarter of the bites) for SPOOK_T, as a strike too soon does
 * (fish see a walker against the sky through their window, a sneaking one hardly). */

static void spook_at(int x, int z)         /* fish scared there: a free entry or the oldest */
{
    int k = 0;
    for (int i = 1; i < 4; i++) if (spooked[i].t < spooked[k].t) k = i;
    spooked[k].x = (int16_t)x; spooked[k].z = (int16_t)z; spooked[k].t = SPOOK_T;
}

void fish_otter_at(int x, int z)           /* an otter fishing there: the fish round it are scared as by a strike too soon (a quarter of the bites within 4 blocks), kept so while it is */
{
    for (int k = 0; k < 4; k++)
        if (spooked[k].t && iab(spooked[k].x - x) <= 2 && iab(spooked[k].z - z) <= 2) { spooked[k].x = (int16_t)x; spooked[k].z = (int16_t)z; spooked[k].t = SPOOK_T; return; }
    spook_at(x, z);
}

static int half(int v) { return (v - (v & 1)) / 2; }   /* a block's grid square (the floor of v / 2) */
static uint32_t sq_phase(int gx, int gz) { return hash4(gx, 0, gz, 0xF15A); }

static bool square(int gx, int gz, uint32_t slot, show_t *o)   /* the fish seen in a grid square in that slot */
{
    uint32_t h = hash4(gx, (int)slot, gz, 0xF15B);
    if ((h & 65535) >= 400 * SHOW_K) return false;      /* (no shallow spot bites more than 400) */
    int x = gx * 2 + (int)(h >> 16 & 1), z = gz * 2 + (int)(h >> 17 & 1), top, d = fish_depth(x, z, &top);
    if (d < 1 || d > 2 || (col_look(x, z) & 3) == LOOK_LUSH) return false;
    if (light_at(x, top + 1, z) < SHOW_LIT || climate_weather_at(x, z)) return false;
    for (int k = 0; k < 4; k++)
        if (spooked[k].t && spooked[k].x == x && spooked[k].z == z && spooked[k].t <= SPOOK_T - FLEE) return false;   /* scattered */
    if ((h & 65535) >= (uint32_t)(fish_rate(x, z) * SHOW_K)) return false;
    *o = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, (uint8_t)fish_gene(d, h >> 18), (uint8_t)d, 0};
    return true;
}
static uint32_t slot_of(int gx, int gz) { return (now + sq_phase(gx, gz) % SLOT) / SLOT; }

/* Blind fish (LIFE.md step 10, R13): in the water of a cave's deep zone, where its life is (dens.c cave_life: the cell above's food,
   2 of 8 in the deep), small white fish with no eye to show, seen by your light and not the sky's: no light test, no clear-water
   test (a cave's water is still and clear). A square holds one as often as the life is thick: pad 4. */
static int pool(int x, int z, int py, int *top)   /* a cave pool in this column near your level: its water blocks (0 none), its surface y */
{
    if (!in_window(x, z) || colh_at(x, z) < py + 3) return 0;
    for (int y = py + 2; y >= py - 8 && y > 0; y--)
        if (get(x, y, z) == WATER && get(x, y + 1, z) == AIR) {
            int d = 1;
            while (d < 4 && get(x, y - d, z) == WATER) d++;
            *top = y;
            return d;
        }
    return 0;
}

static bool blind(int gx, int gz, uint32_t slot, int py, show_t *o)
{
    uint32_t h = hash4(gx, (int)slot, gz, 0xB11D);
    if ((int)(h & 65535) >= 6000) return false;                        /* (no cave pool holds more than a few) */
    int x = gx * 2 + (int)(h >> 16 & 1), z = gz * 2 + (int)(h >> 17 & 1), top, d = pool(x, z, py, &top);
    if (d < 1 || cave_zone(x, top + 1, z) != CZ_DEEP) return false;
    int life = cave_life(x, top + 1, z);
    if (life < 6 || (int)(h & 65535) >= life * 350) return false;
    *o = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, (uint8_t)(20 + (h >> 18 & 15)), (uint8_t)d, 4};
    return true;
}

bool blind_square(int gx, int gz, int py, int *x, int *z, int *top)   /* (tests) the blind fish in a grid square in its slot now, for a player at level py */
{
    show_t o;
    if (!blind(gx, gz, slot_of(gx, gz), py, &o)) return false;
    *x = o.x; *z = o.z; *top = o.y;
    return true;
}

static bool tads(int gx, int gz, uint32_t slot, int k, show_t *o)   /* a tadpole cloud in a grid square in that slot (k: the land's chance) */
{
    uint32_t h = hash4(gx, (int)slot, gz, 0x7AD5) & 65535;
    if (h >= (uint32_t)k) return false;
    int x = gx * 2 + (int)(h & 1), z = gz * 2 + (int)(h >> 1 & 1), top, d = fish_depth(x, z, &top);
    if (d < 1 || d > 2 || river_bed(x, z) || water_t(x, z) < T_FREEZE + 6 * DEG) return false;
    if (light_at(x, top + 1, z) < SHOW_LIT || climate_weather_at(x, z)) return false;
    int fr = fish_rate(x, z);
    if (fr >= 512 || h >= (uint32_t)(k * (512 - fr) / 512)) return false;   /* where fish are many, few: they eat them */
    *o = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, 0, (uint8_t)d, 1};
    return true;
}
/* Water striders (LIFE.md step 8): on still water (a river's current sweeps them off) from 12 C in the water, all by 22 C
 * (they are active in the warm months and slow below 22 C: Gerridae accounts), by day, none in rain; a few dimples
 * skating on the face. Crayfish: in clear shallows, a stream's most, on a stone or gravel bed, from 8 C in the water; they
 * are nocturnal and hide under stones by day (half as many then); a square keeps one CRAY_SLOT; one taken by hand leaves
 * its square bare for the slot. */
static bool strider(int gx, int gz, uint32_t slot, show_t *o)
{
    uint32_t h = hash4(gx, (int)slot, gz, 0xF15C);
    if ((h & 65535) >= STRIDER_K || M.tod >= (uint32_t)night_start()) return false;
    int x = gx * 2 + (int)(h >> 16 & 1), z = gz * 2 + (int)(h >> 17 & 1), top, d = fish_depth(x, z, &top);
    if (d < 1 || river_bed(x, z)) return false;
    int wt = water_t(x, z) - T_FREEZE;
    if (wt < 12 * DEG || (int)(h >> 20 & 255) * 10 * DEG >= 256 * (wt - 12 * DEG)) return false;   /* the warmth thins them: 12 C none, 22 C all */
    if (light_at(x, top + 1, z) < SHOW_LIT || climate_weather_at(x, z)) return false;
    *o = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, 0, (uint8_t)d, 2};
    return true;
}
static uint32_t cray_slot(int gx, int gz) { return (now + sq_phase(gx, gz) % CRAY_SLOT) / CRAY_SLOT; }
static bool cray(int gx, int gz, show_t *o)
{
    uint32_t sl = cray_slot(gx, gz), h = hash4(gx, (int)sl, gz, 0xF15D);
    if ((h & 65535) >= CRAY_K) return false;
    int x = gx * 2 + (int)(h >> 16 & 1), z = gz * 2 + (int)(h >> 17 & 1), top, d = fish_depth(x, z, &top);
    if (d < 1 || d > 2 || (col_look(x, z) & 3) == LOOK_LUSH || water_t(x, z) < T_FREEZE + 8 * DEG) return false;
    int bed = get(x, top - d, z), t = (int)M.tod, set = night_start();
    if (bed != STONE && bed != COBBLE && bed != GRAVEL && bed != MOSSY && bed != SAND) return false;   /* (clean sand and stones: not mud) */
    if (!river_bed(x, z) && (h >> 18 & 255) >= 85) return false;               /* still water: a third as many */
    if ((t > set / 13 * 2 && t < set - set / 13 * 2) && (h >> 26 & 1)) return false;   /* by day, half hide */
    if (light_at(x, top + 1, z) < SHOW_LIT || climate_weather_at(x, z)) return false;
    for (int k = 0; k < 2; k++) if (cray_took[k].slot == (uint16_t)(sl | 1) && cray_took[k].gx == gx && cray_took[k].gz == gz) return false;
    *o = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, 0, (uint8_t)d, 3};
    return true;
}

bool crayfish_take(int x, int y, int z)    /* the break press on block x, y, z: a crayfish in that column's shallows taken by hand (the caller gives I_CRAYFISH) */
{
    for (int i = 0; i < nshow; i++) {
        const show_t *s = &show[i];
        if (s->pad != 3 || s->x != x || s->z != z || y > s->y || y < s->y - s->d) continue;
        float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
        if (dx * dx + dz * dz > 3.0f * 3.0f) return false;
        int gx = half(x), gz = half(z), k = cray_took[0].slot ? 1 : 0;
        cray_took[k].gx = (int16_t)gx; cray_took[k].gz = (int16_t)gz; cray_took[k].slot = (uint16_t)(cray_slot(gx, gz) | 1);
        show[i] = show[--nshow];
        trail(TK_HERON, 5);
        return true;
    }
    return false;
}

static bool prey_fits(int gene, float kg)  /* a fish's prey window (life.h, in water) holds a prey of kg */
{
    float lo, hi, f = log10f(kg);
    life_window(fish_kg(gene), LM_WATER, 1, false, &lo, &hi);
    return f >= lo && f <= hi;
}
static bool frog_fits(int gene) { return prey_fits(gene, FROG_KG); }

bool fish_square(int gx, int gz, int slot, int *x, int *z, int *gene)
{
    show_t o;
    if (!square(gx, gz, slot < 0 ? slot_of(gx, gz) : (uint32_t)slot, &o)) return false;
    *x = o.x; *z = o.z; *gene = o.gene;
    return true;
}

/* The scan is 97 squares of water, shade and climate tests, a million instructions on a frame over a lake: it is done in eight passes (a pass a
   frame, every eighth row of squares), the nearest kept in a staging list; the last pass publishes it (what a frame over a lake cost). */
#define SCAN_PASSES 8

static void scan(int pass)                 /* the nearest FISH_SHOW squares with a fish seen */
{
    int pgx = half(ffloor(P.x)), pgz = half(ffloor(P.z)), tn = 0;
    static int tk;                                         /* the land's tadpole chance, looked at once a scan (its first pass), not every pass: frog_k is a climate read */
    static bool cave;
    if (pass == 0) { nstage = 0; tk = climate_warming(ffloor(P.x), ffloor(P.z)) ? frog_k(ffloor(P.x), ffloor(P.z)) * TADS_K : 0; cave = cave_under(); }
    for (int dz = -SHOW_R + pass; dz <= SHOW_R; dz += SCAN_PASSES)
        for (int dx = -SHOW_R; dx <= SHOW_R; dx++) {
            show_t o;
            if (dx * dx + dz * dz > SHOW_R * SHOW_R + 1) continue;
            uint32_t sl = slot_of(pgx + dx, pgz + dz);
            if (!square(pgx + dx, pgz + dz, sl, &o) && !(cave && blind(pgx + dx, pgz + dz, sl, ffloor(P.y), &o)) && !(tk && tads(pgx + dx, pgz + dz, sl, tk, &o)) && !strider(pgx + dx, pgz + dz, sl, &o) && !cray(pgx + dx, pgz + dz, &o)) continue;
            float ex = (float)o.x + 0.5f - P.x, ez = (float)o.z + 0.5f - P.z, e = ex * ex + ez * ez;
            int k = nstage < FISH_SHOW ? nstage++ : FISH_SHOW;
            if (k == FISH_SHOW) { if (e >= stage_d[FISH_SHOW - 1]) continue; k = FISH_SHOW - 1; }
            for (; k > 0 && stage_d[k - 1] > e; k--) { stage_d[k] = stage_d[k - 1]; stage[k] = stage[k - 1]; }
            stage_d[k] = e; stage[k] = o;
        }
    if (pass < SCAN_PASSES - 1) return;
    memcpy(show, stage, sizeof show); nshow = nstage;
    if (pin.pad) { int n = nshow < FISH_SHOW ? nshow++ : FISH_SHOW - 1; for (; n > 0; n--) show[n] = show[n - 1]; show[0] = pin; }
    int sn = 0, cn = 0, bn = 0;
    for (int k = 0; k < nshow; k++) tn += show[k].pad == 1, sn += show[k].pad == 2, cn += show[k].pad == 3, bn += show[k].pad == 4;
    if (tn && !tads_on) trail(TK_FROG, 5);
    tads_on = tn > 0;
    if (sn && !(life_on & 1)) trail(TK_HERON, 6);
    if (cn && !(life_on & 2)) trail(TK_HERON, 4);
    if (bn && !(life_on & 4)) trail(TK_CAVE, 2 | 1 << 2 | CZ_DEEP << 4);
    life_on = (uint8_t)((sn > 0) | (cn > 0) << 1 | (bn > 0) << 2);
    static const uint8_t lv[5] = {LV_FISH, LV_TADPOLE, LV_STRIDER, LV_CRAYFISH, LV_BLIND};   /* what the album holds of them (a tadpole cloud: its own) */
    for (int k = 0; k < nshow; k++) {                      /* the nearest first: the first one close in view (album.c) */
        int p = show[k].pad;
        if (life_known(lv[p])) continue;
        life_seen(lv[p], (float)show[k].x + 0.5f, (float)show[k].y - 0.3f, (float)show[k].z + 0.5f, p == 0 ? 7 : 8);   /* (a tadpole cloud in the shallows: 8) */
    }
}

void fish_pin(int x, int z, int pad)       /* (tests) a strider (2) or crayfish (3) kept at this water; 0 none */
{
    int top, d = fish_depth(x, z, &top);
    pin = (show_t){(int16_t)x, (int16_t)z, (uint8_t)top, 0, (uint8_t)d, (uint8_t)(d ? pad : 0)};
}

static bool seen_fish(int k, fish_see_t *o)   /* a shown one where it swims now */
{
    if (k >= nshow) return false;
    const show_t *s = &show[k];
    uint32_t ph = sq_phase(half(s->x), half(s->z));
    int age = (int)((now + ph % SLOT) % SLOT), edge = age < SLOT - age ? age : SLOT - age;
    float a1 = (float)(uint16_t)(now * 219u + ph) * (6.2832f / 65536), a2 = (float)(uint16_t)(now * 167u + (ph >> 16)) * (6.2832f / 65536);
    float cx = (float)s->x + 0.5f, cz = (float)s->z + 0.5f, x = cx + 0.28f * fcos(a1), z = cz + 0.28f * fsin(a2);
    float head = atan2f(167 * fcos(a2), -219 * fsin(a1)), fade = edge >= 20 ? 1 : (float)edge / 20;
    if (s->pad == 2) {                         /* a strider: skating a hand's breadth now and then on the face */
        float k = (float)((now >> 4) % 6), sx = (float)(sq_phase(s->x, s->z) >> 8 & 7) - 3.5f;
        x = cx + 0.25f * fsin((float)(now % 300) * 0.021f + sx) + 0.04f * k; z = cz + 0.25f * fsin((float)(now % 370) * 0.017f + (float)(ph & 255) * 0.0245f);
        *o = (fish_see_t){x, surf(cx, s->y, cz) + 0.01f, z, 0.5f * fade, FV_STRIDER, (uint8_t)(s->d | 8 << 4), (uint8_t)(now >> 3 & 1), (uint8_t)(ph >> 8)};
        return true;
    }
    if (s->pad == 3) {                         /* a crayfish: seen on the bed through the water, shown at its face like the fish are (the stone beside it), a claw lifted now and then */
        *o = (fish_see_t){cx, surf(cx, s->y, cz) + 0.01f, cz, 0.55f * fade, FV_CRAY, (uint8_t)(s->d | 8 << 4), (uint8_t)((now >> 6 & 3) == 0), (uint8_t)(ph >> 8)};
        return true;
    }
    if (s->pad == 4) {                         /* a blind fish: drifting slowly, a lazy circle, no hurry at a light */
        x = cx + 0.4f * fcos(a1 * 0.3f); z = cz + 0.4f * fsin(a2 * 0.3f);
        *o = (fish_see_t){x, surf(cx, s->y, cz) + 0.01f, z, 1.0f * fade, FV_BLIND, (uint8_t)(s->d | 1 << 4), (uint8_t)(int)(atan2f(-fsin(a1 * 0.3f), fcos(a2 * 0.3f)) * (256 / 6.2832f)), (uint8_t)(ph >> 8)};
        return true;
    }
    if (s->pad) {                              /* tadpoles: a cloud drifting slowly round its spot, wriggling */
        x = cx + 0.12f * fcos(a1 * 0.25f); z = cz + 0.12f * fsin(a2 * 0.25f);
        *o = (fish_see_t){x, surf(cx, s->y, cz) + 0.01f, z, 0.8f * fade, FV_TADS, (uint8_t)(s->d | 8 << 4), (uint8_t)(now >> 3 & 1), (uint8_t)(ph >> 8)};
        return true;
    }
    for (int i = 0; i < 4; i++)
        if (spooked[i].t && spooked[i].x == s->x && spooked[i].z == s->z) {
            int f = SPOOK_T - spooked[i].t;
            if (f >= FLEE) return false;
            float ex = x - P.x, ez = z - P.z, e = sqrtf(ex * ex + ez * ez) + 1e-3f;
            x += ex / e * (0.15f * (float)f); z += ez / e * (0.15f * (float)f);   /* a dart: 4.5 blocks a second */
            head = atan2f(ez, ex); fade = 1 - (float)f / (2 * FLEE);
        }
    float kg = fish_kg(s->gene), L = len_m(kg) * 2.2f;   /* (drawn larger than life, as birds are: a 30 cm fish 5 blocks off is 2 pixels) */
    bool school = kg < 0.1f;
    if (L < 0.45f) L = 0.45f;
    *o = (fish_see_t){x, surf(cx, s->y, cz) + 0.01f, z, (school ? 0.9f : L) * fade, (uint8_t)(school ? FV_SCHOOL : FV_SWIM),
                      (uint8_t)(s->d | (school ? 3 + (ph >> 24) % 3 : 1) << 4), (uint8_t)(int)(head * (256 / 6.2832f)), (uint8_t)(ph >> 8)};
    return true;
}

static void scatter(void)                  /* walking within 2 blocks: the fish there dart off */
{
    if (P.vx * P.vx + P.vz * P.vz < 0.08f * 0.08f) return;
    for (int k = 0; k < nshow; k++) {
        fish_see_t o;
        if (show[k].pad || !seen_fish(k, &o) || o.s <= 0) continue;   /* (tadpoles stay) */
        float ex = o.x - P.x, ez = o.z - P.z;
        if (ex * ex + ez * ez > 2.0f * 2.0f) continue;
        bool done = false;
        for (int i = 0; i < 4; i++) done |= spooked[i].t && spooked[i].x == show[k].x && spooked[i].z == show[k].z;
        if (done) continue;
        spook_at(show[k].x, show[k].z);
        add_ring(o.x, o.z, show[k].y, 0);  /* the swirl it leaves */
        trail(TK_FISH, 7 | (show[k].gene >> 5) << 3);
    }
}

bool fish_see(int i, fish_see_t *o)
{
    if (i < FISH_RINGS) {
        const ring_t *g = &ring[i];
        if (!g->t) return false;
        *o = (fish_see_t){g->x, surf(g->x, g->y, g->z) + 0.02f, g->z, (0.3f + (float)(RING_T - g->t) * 0.035f) * (g->big ? 1.6f : 1), FV_RING, g->t, 0, 0};
        return true;
    }
    if (i == FISH_RINGS) {
        if (F.st != FS_FLY && F.st != FS_WAIT && F.st != FS_NIB) return false;
        int look = F.take ? 2 : F.dip ? 1 : 0;
        *o = (fish_see_t){F.bx, F.by - (look == 1 ? 0.08f : 0), F.bz, 0.2f, FV_BOB, (uint8_t)look, 0, 0};
        float ex = F.bx - P.x, ez = F.bz - P.z;
        return look != 2 && ex * ex + ez * ez > 2.5f * 2.5f;   /* (not seen leaving the rod: at the eye it fills the view) */
    }
    if (i >= FISH_RINGS + 2) return seen_fish(i - FISH_RINGS - 2, o);
    if (F.st != FS_HOOK) return false;
    float L = len_m(fish_kg(F.gene)) * 1.6f;
    if (L < 0.35f) L = 0.35f;
    if (F.jump) {
        float s = (float)F.jump * (PI_F / 20);
        *o = (fish_see_t){F.fx, fsurf() + 0.2f + fsin(s) * (0.5f + L * 0.5f), F.fz, L, FV_FISH, F.jump, 0, 0};
    } else *o = (fish_see_t){F.fx, fsurf() + 0.01f, F.fz, L, FV_SHADOW, F.run, 0, 0};
    return true;
}

bool fish_line(float *x, float *y, float *z, float *ten, float *slack)
{
    if (F.st == FS_IDLE) return false;
    if (F.st == FS_HOOK) {
        float ex = F.fx - P.x, ez = F.fz - P.z, d = sqrtf(ex * ex + ez * ez);
        *x = F.fx; *y = fsurf() + 0.02f; *z = F.fz; *ten = F.ten; *slack = F.line - d > 0 ? F.line - d : 0;
    } else { *x = F.bx; *y = F.by; *z = F.bz; *ten = 0; *slack = F.st == FS_FLY ? 0 : 0.6f; }
    return true;
}

void fish_info(fish_info_t *o)
{
    *o = (fish_info_t){F.st, F.gene, F.take, F.dip, F.run, F.nib, F.fx, F.fz, F.line, F.ten, F.stam, fcos(F.head), fsin(F.head)};
}

uint32_t fish_sig(void)
{
    uint32_t h = F.st;
    for (int i = 0; i < FISH_RINGS; i++) if (ring[i].t) { uint32_t b; memcpy(&b, &ring[i].x, 4); h = (h ^ b ^ ring[i].t) * 16777619u; }
    if (F.st) {
        const float v[5] = {F.bx, F.by, F.bz, F.fx, F.fz};
        for (int i = 0; i < 5; i++) { uint32_t b; memcpy(&b, &v[i], 4); h = (h ^ b) * 16777619u; }
        h = (h ^ (uint32_t)(F.dip != 0) ^ (uint32_t)(F.take != 0) << 1 ^ (uint32_t)F.jump << 2 ^ (uint32_t)(int)(F.ten * 16) << 8 ^ (uint32_t)(int)(F.line * 8) << 14) * 16777619u;
    }
    for (int k = 0; k < nshow; k++) {
        fish_see_t o;
        if (!seen_fish(k, &o)) continue;
        const float v[3] = {o.x, o.z, o.s};
        for (int i = 0; i < 3; i++) { uint32_t b; memcpy(&b, &v[i], 4); h = (h ^ b) * 16777619u; }
        h = (h ^ o.dir) * 16777619u;
    }
    return h;
}

/* ---------- the line ---------- */

static void line_in(int why)               /* the line comes in (why: a trail's, -1 none) */
{
    if (why >= 0) trail(TK_FISH, why | (F.gene >> 5) << 3);
    F.st = FS_IDLE; F.take = F.dip = F.nib = 0; F.ten = 0;
}

static void spook(void)
{
    spook_at(ffloor(F.bx), ffloor(F.bz));
    add_ring(F.bx, F.bz, ffloor(F.by), 0);
}

static void answer(int bit, const char *a, const char *b)   /* once a visit */
{
    if (told >> bit & 1) return;
    told |= (uint8_t)(1 << bit);
    toast_now(a, b);
}

static void hook(void)
{
    F.st = FS_HOOK; F.t = 0; F.fx = F.bx; F.fz = F.bz;
    float ex = F.fx - P.x, ez = F.fz - P.z;
    F.line = sqrtf(ex * ex + ez * ez) + 0.5f; F.stam = 1; F.run = 1; F.phase = 30; F.take = F.dip = 0;
    F.head = atan2f(ez, ex); F.over = F.slack = F.jump = 0;
    P.swing_t = 10;
    sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz);
    fx_splash(F.fx, fsurf(), F.fz);
    trail(TK_FISH, 3 | (F.gene >> 5) << 3);
}

void fish_hook_at(float x, float z, int gene)
{
    int top;
    if (!fish_depth(ffloor(x), ffloor(z), &top)) return;
    F.bx = x; F.bz = z; F.by = surf(x, top, z) + 0.04f; F.top = (uint8_t)top; F.gene = (uint8_t)gene;
    hook();
}

bool fish_hooked(void) { return F.st == FS_HOOK; }
bool fish_waiting(void) { return F.st == FS_WAIT || F.st == FS_NIB; }
bool fish_baited(void) { return F.bait; }
int  fish_bait(void) { return F.bait; }

bool fish_use(bool pressed, bool held, bool usable)
{
    switch (F.st) {
    case FS_IDLE: {
        if (!pressed) return false;
        hit_t h;
        pick_wet((float)FISH_CAST, &h);
        int top;
        if (h.b != WATER || !fish_depth(h.x, h.z, &top)) {
            if (!usable) answer(0, "NO WATER IN REACH", NULL);   /* answer */
            return false;
        }
        F.ox = P.x + fcos(P.yaw) * 0.6f; F.oy = P.y + 1.6f; F.oz = P.z + fsin(P.yaw) * 0.6f;
        F.fx = (float)h.x + 0.5f; F.fz = (float)h.z + 0.5f; F.top = (uint8_t)top;
        float ex = F.fx - F.ox, ez = F.fz - F.oz;
        F.n = (uint16_t)(8 + (int)(sqrtf(ex * ex + ez * ez) * 0.6f));
        F.bx = F.ox; F.by = F.oy; F.bz = F.oz;
        F.st = FS_FLY; F.t = 0; F.gene = 0;
        P.swing_t = 10;
        sfx(SFX_CAST);
        trail(TK_FISH, 0);
        bool frog = inv_count(I_FROG) > 0 && (fish_depth(h.x, h.z, &top) >= 3 || !inv_count(I_WORM));
        bool cray = inv_count(I_CRAYFISH) > 0 && (fish_depth(h.x, h.z, &top) >= 2 || !inv_count(I_WORM));
        if (!F.bait && frog) {                           /* a frog in the bag goes on where the big fish are (3 deep), or with no worm */
            inv_take(I_FROG, 1); F.bait = 2;
            trail(TK_FROG, 3);
            answer(4, "A FROG ON THE HOOK", "ONLY A BIG FISH TAKES IT");   /* answer */
        } else if (!F.bait && cray) {                    /* a crayfish: the bait of bass, from 2 deep, or with no worm */
            inv_take(I_CRAYFISH, 1); F.bait = 3;
            trail(TK_HERON, 7);
            answer(5, "A CRAYFISH ON THE HOOK", "ONLY A BIG FISH TAKES IT");   /* answer */
        } else if (!F.bait && inv_count(I_WORM) > 0) {   /* a worm in the bag goes on the hook */
            inv_take(I_WORM, 1); F.bait = 1;
            trail(TK_WORM, 3);
            answer(3, "A WORM ON THE HOOK", NULL);   /* answer */
        }
        return true;
    }
    case FS_FLY: return true;
    case FS_WAIT:
        if (pressed) { line_in(-1); sfx_pitch(SFX_REEL, 3); }
        return true;
    case FS_NIB:
        if (!pressed) return true;
        if (F.take) { hook(); return true; }   /* struck on the take: hooked */
        spook();                           /* struck at a nibble: it flees */
        line_in(1);
        answer(1, "TOO SOON", "WAIT TILL IT GOES UNDER");   /* answer */
        return true;
    case FS_HOOK:
        F.reel = held;
        return true;
    }
    return false;
}

int fish_keep(int gene, uint32_t r)       /* 1 + a fish per kg (at most 4), times wild_food_k as a boar's meat */
{
    int n = 1 + (int)fish_kg(gene);
    if (n > 4) n = 4;
    return (n * wild_food_k(food_stock()) + (int)(r & 255)) >> 8;
}

static void landed(void)
{
    float kg = fish_kg(F.gene);
    int g = (int)(kg * 1000), kept = fish_keep(F.gene, roll(9));
    bool stolen = small_otter_takes(ffloor(F.fx), ffloor(F.fz), kg);   /* an otter at this water takes the landed fish (LIFE.md 9 step 8b) */
    bool best = !stolen && g > fish_best_g;
    if (best) fish_best_g = (uint16_t)(g > 65535 ? 65535 : g);
    if (!stolen && fish_count < 65535) fish_count++;
    if (!stolen) fish_caught++;
    if (stolen) kept = 0;
    char a[24], b[24];
    if (g < 1000) ui_fmt(a, sizeof a, "A FISH, %d G", g); else ui_fmt(a, sizeof a, "A FISH, %d.%d KG", g / 1000, g % 1000 / 100);
    if (stolen) toast("AN OTTER TOOK IT", "IT FISHES THIS WATER");   /* answer */
    else if (kept) {
        inv_add(I_RAW_FISH, kept);
        food_got(FS_FISH);
        if (best) ui_fmt(b, sizeof b, "YOUR BEST YET"); else if (fish_best_g >= 1000) ui_fmt(b, sizeof b, "BEST %d.%d KG", fish_best_g / 1000, fish_best_g % 1000 / 100);
        else ui_fmt(b, sizeof b, "BEST %d G", fish_best_g);
        toast(a, b);
        sfx(SFX_PICKUP);
    } else toast(a, "LET GO: FOOD ENOUGH");   /* answer: the wild food rule */
    for (int k = 3; k > 0; k--) fished[k] = fished[k - 1];
    fished[0].x = (int16_t)ffloor(F.fx); fished[0].z = (int16_t)ffloor(F.fz); fished[0].day = (uint16_t)(M.day + 1);
    fx_splash(P.x, P.y + 0.5f, P.z);
    tool_wear(1);
    line_in(6);
}

static void lost(int why)                  /* 4 snapped, 5 the hook thrown */
{
    fish_lost++;
    spook_at(ffloor(F.fx), ffloor(F.fz));
    if (why == 4) { sfx(SFX_SNAP); tool_wear(4); }
    else sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz);
    fx_splash(F.fx, fsurf(), F.fz);
    line_in(why);
}

static void new_phase(float ux, float uz)  /* a run or a rest: by its stamina */
{
    uint32_t h = roll(5);
    float kg = fish_kg(F.gene);
    if (F.run || F.stam < 0.08f) { F.run = 0; F.phase = (uint16_t)(30 + h % 45); return; }
    F.run = 1; F.phase = (uint16_t)(45 + (h >> 8) % 75); F.t = 0;
    float out = atan2f(uz, ux), sw = ((float)(h >> 16 & 255) / 255 - 0.5f);
    F.head = h >> 24 & 7 ? out + sw * 3.5f : out + PI_F + sw * 1.4f;   /* most away or across, one in five toward you */
    if (kg < 1.5f && !(h >> 27 & 3)) { F.jump = 20; fx_splash(F.fx, fsurf(), F.fz); sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz); }
}

static void fight(void)
{
    const float dt = 1.0f / 30;
    float kg = fish_kg(F.gene), L = len_m(kg);
    float ex = F.fx - P.x, ez = F.fz - P.z, d = sqrtf(ex * ex + ez * ez) + 1e-4f, ux = ex / d, uz = ez / d;
    if (F.phase) F.phase--; else new_phase(ux, uz);
    F.t++;
    if (F.jump) F.jump--;
    float ramp = F.run ? (F.t < 8 ? (float)F.t / 8 : 1) : 0.1f;
    float pow_ = 0.572f * powf(kg, 0.6667f) * (0.4f + 0.6f * F.stam);
    float hx = fcos(F.head), hz = fsin(F.head);
    float sp = F.run ? fminf(6 * L, 3.5f) * (0.4f + 0.6f * F.stam) * ramp : 0.2f;
    /* side pressure: your view turned away from the run's side */
    float lat = hx * -uz + hz * ux, off = P.yaw - atan2f(uz, ux);
    while (off > PI_F) off -= 2 * PI_F;
    while (off < -PI_F) off += 2 * PI_F;
    F.lean = F.run && fabsf(lat) > 0.3f && lat * off < 0 && fabsf(off) > 0.21f && fabsf(off) < 1.05f;
    if (F.lean) { F.head -= (lat > 0 ? 1 : -1) * 0.03f; if (F.phase) F.phase--; }   /* turned, the run ends sooner */
    float nx = F.fx + hx * sp * dt, nz = F.fz + hz * sp * dt;
    int top;
    if (fish_depth(ffloor(nx), ffloor(nz), &top) && top == F.top) { F.fx = nx; F.fz = nz; }
    else if (F.run) F.head += 1.6f;                     /* the bank: it turns along it */
    ex = F.fx - P.x; ez = F.fz - P.z; d = sqrtf(ex * ex + ez * ez) + 1e-4f;
    float oc = (hx * ex + hz * ez) / d, pull = pow_ * ramp * (oc > 0 ? oc : 0), T = 0;
    if (F.reel) {
        F.line -= REEL * (1 - fminf(pull / 1.2f, 0.9f));
        if (F.line < 0.5f) F.line = 0.5f;
        if (d > F.line) T = pull + 0.35f;
    } else if (d > F.line) {
        if (pull > DRAG) { F.line = d; T = DRAG; if (!(F.t & 3)) sfx_pitch(SFX_REEL, -2); }
        else T = pull > 0.05f ? pull : 0.05f;
    }
    if (d > F.line) { F.fx = P.x + ex / d * F.line; F.fz = P.z + ez / d * F.line; }   /* held on the line, or towed in */
    if (F.lean) T *= 0.85f;
    F.ten = T;
    float E = 4 + 8 * cbrtf(kg);           /* seconds of runs in it */
    if (F.run) F.stam -= dt / E * (1 + T) * (F.lean ? 1.8f : 1);
    else F.stam += dt * (F.reel && T > 0 ? -0.2f / E : 0.01f);
    if (F.stam < 0) F.stam = 0;
    if (F.stam > 1) F.stam = 1;
    if (F.reel && T > 0 && !(F.t & 3)) sfx_pitch(SFX_REEL, (int)(T * 12) - 4);
    if (T >= 1) { if (++F.over >= 6) { lost(4); return; } } else F.over = 0;
    if (F.line > FISH_LINE) { lost(4); return; }
    if (d < F.line - 0.5f && T < 0.03f) { if (++F.slack > 40 && F.stam > 0.15f) { lost(5); return; } } else F.slack = 0;
    if (F.line <= 1.6f) {
        if (F.stam < 0.35f || kg < 0.25f) { landed(); return; }
        F.line = 2.5f; F.run = 1; F.t = 0; F.phase = (uint16_t)(45 + roll(8) % 45);   /* fresh at your feet: off again, away */
        F.head = atan2f(uz, ux);
    }
}

void fish_tick(uint32_t frame, bool rod)
{
    (void)frame;
    now++;
    for (int k = 0; k < 4; k++) if (spooked[k].t) spooked[k].t--;
    for (int i = 0; i < FISH_RINGS; i++) if (ring[i].t) ring[i].t--;
    if (now % 20 == 0) rises();
    scan((int)((now + SCAN_PASSES - 1) % SCAN_PASSES));      /* (the last pass comes when now % 8 == 0, as the whole scan did) */
    if (now % 3 == 0) scatter();
    if (F.st == FS_IDLE) return;
    if (!rod) { if (F.st == FS_HOOK) lost(5); else line_in(-1); return; }
    float ex = F.bx - P.x, ez = F.bz - P.z;
    switch (F.st) {
    case FS_FLY: {
        F.t++;
        float s = (float)F.t / F.n, tx = F.fx, tz = F.fz, ty = fsurf() + 0.04f;
        F.bx = F.ox + (tx - F.ox) * s; F.bz = F.oz + (tz - F.oz) * s;
        F.by = F.oy + (ty - F.oy) * s + 4 * s * (1 - s) * (float)F.n * 0.08f;
        if (F.t >= F.n) {
            F.bx = tx; F.by = ty; F.bz = tz; F.st = FS_WAIT; F.t = 0;
            add_ring(tx, tz, F.top, 0);
            sfx_at_pitch(SFX_PLIP, -5, tx, ty, tz);
        }
        break;
    }
    case FS_WAIT:
        if (ex * ex + ez * ez > (FISH_CAST + 6) * (FISH_CAST + 6)) { line_in(-1); break; }
        if (now % 30) break;
        {
            int r = fish_rate(ffloor(F.bx), ffloor(F.bz)) * (F.bait ? FISH_BAIT_K : 256) >> 8, top, d = fish_depth(ffloor(F.bx), ffloor(F.bz), &top);
            uint32_t h = roll(3);
            if ((float)(h & 65535) >= (float)r * (65536.0f / 256 / FISH_BASE_S)) break;
            int g = fish_gene(d, h >> 16);
            if (F.bait == 2 && !frog_fits(g)) break;
            if (F.bait == 3 && !prey_fits(g, CRAY_KG)) break;    /* too small a mouth for a frog: it noses it and goes */
            F.gene = (uint8_t)g;
            F.nib = (uint8_t)(roll(4) % 4); F.next = (uint16_t)(20 + roll(6) % 30);
            F.st = FS_NIB; F.take = F.dip = 0; F.bait = 0;   /* it has the bait, whatever comes of it */
            if (small_moths(ffloor(F.bx), ffloor(F.bz), MOTH_FALL)) trail(TK_BAT, 3);
        }
        break;
    case FS_NIB:
        if (F.dip) F.dip--;
        if (F.take) {
            if (--F.take == 0) {                         /* too late: it let go */
                fish_lost++;
                line_in(2); F.st = FS_WAIT;
                answer(2, "TOO LATE", "STRIKE AS IT GOES UNDER");   /* answer */
            }
            break;
        }
        if (--F.next) break;
        if (F.nib) {                                     /* a nibble: the bob dips */
            F.nib--; F.dip = 6; F.next = (uint16_t)(25 + roll(7) % 26);
            add_ring(F.bx, F.bz, F.top, 0);
            sfx_at_pitch(SFX_PLIP, 4, F.bx, F.by, F.bz);
        } else {                                         /* the take: under */
            F.take = F.dip = (uint8_t)(15 + F.gene / 16);
            add_ring(F.bx, F.bz, F.top, 1);
            sfx_at(SFX_PLUNK, F.bx, F.by, F.bz);
        }
        break;
    case FS_HOOK:
        fight();
        F.reel = 0;
        break;
    }
}
