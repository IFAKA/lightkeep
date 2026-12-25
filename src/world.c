/*
 * world.c - the endless world.
 *
 * Terrain is a pure function of (x, z) and the seed (value noise, caves, ores,
 * trees), so it never needs storing. Only a WIN x WIN window of
 * columns around the player is in RAM, stored as a ring: walking one block
 * generates one new row of WIN columns and overwrites the row left behind.
 * Player edits go to an edit table that is reapplied when a column is
 * generated again; that table (plus a small header) is the save file.
 *
 * Each cell is one byte (see lightkeep.h): a block code and torch light 0..7, or for
 * solid opaque blocks a paged block id. Torches and lamps are always
 * edits, so light sources are found by scanning the edit table; light is
 * flooded through non-opaque cells.
 */
/* The ground and the climate of a saved world must round as before: no -ffast-math here (pico/CMakeLists.txt). */
#if defined(__arm__) && !defined(__clang__)
#pragma GCC optimize ("no-fast-math")
#endif
#include "lightkeep.h"

uint8_t  vox[WIN * WIN * DL];
uint8_t  vup[LK_SLABS][WH - DL];           /* the pool of slabs: rows DL.. of the columns that have something there; slab 0 is the shared empty one (never written) */
uint16_t slab_of[WIN * WIN];               /* per slot: its slab (0: the shared empty one) */
uint16_t slab_used, slab_peak;
uint32_t slab_clipped;
uint32_t edits_unshown;                            /* changes a column load could not show: the slab pool was full (stats) */
static uint8_t  slab_map[(LK_SLABS + 7) / 8];   /* a bit a slab taken */
static uint16_t slab_hint = 1;

static int slab_take(void)                 /* a zeroed slab, 0 if the pool is full */
{
    if (slab_used >= LK_SLABS - 1) return 0;
    for (int k = 0; k < LK_SLABS - 1; k++) {
        int i = 1 + (slab_hint - 1 + k) % (LK_SLABS - 1);
        if (slab_map[i >> 3] & (1 << (i & 7))) continue;
        slab_map[i >> 3] |= (uint8_t)(1 << (i & 7));
        memset(vup[i], 0, WH - DL);
        slab_hint = (uint16_t)i;
        if (++slab_used > slab_peak) slab_peak = slab_used;
        return i;
    }
    return 0;
}
static void slab_give(int col)
{
    int i = slab_of[col];
    if (!i) return;
    slab_map[i >> 3] &= (uint8_t)~(1 << (i & 7));
    slab_used--;
    slab_of[col] = 0;
}
uint8_t *vox_wr(int col, int y)
{
    if (y < DL) return &vox[col * DL + y];
    if (!slab_of[col]) {
        int i = slab_take();
        if (!i) return NULL;
        slab_of[col] = (uint16_t)i;
    }
    return &vup[slab_of[col]][y - DL];
}
bool vox_set(int col, int y, uint8_t v)             /* false: no slab to be had (the pool is full) */
{
    if (y >= DL && !slab_of[col] && v == 0) return true;   /* (the shared empty slab already says it) */
    uint8_t *p = vox_wr(col, y);
    if (!p) return false;
    *p = v;
    return true;
}
void vox_get_col(int col, uint8_t *out)
{
    memcpy(out, &vox[col * DL], DL);
    memcpy(out + DL, vup[slab_of[col]], WH - DL);
}
void vox_put_col(int col, const uint8_t *in)
{
    memcpy(&vox[col * DL], in, DL);
    bool any = false;
    for (int y = DL; y < WH; y++) any |= in[y] != 0;
    if (!any) { slab_give(col); return; }
    if (!slab_of[col]) {
        int i = slab_take();
        if (!i) { slab_clipped++; return; }       /* the pool is full: what stands over DL is cut off (the land's top is flat there) */
        slab_of[col] = (uint16_t)i;
    }
    memcpy(vup[slab_of[col]], in + DL, WH - DL);
}
uint8_t  colh[WIN * WIN];                  /* per slot: highest opaque block + 1 */
uint8_t  cwet[WIN * WIN / 4], gen_wet;           /* per slot: how wet its ground is (0 dry .. 3 at a shore), 2 bits, four a byte */
uint8_t  clook[WIN * WIN / 2], gen_look;    /* per slot: its look (LOOK_*), two a byte; the column gen_column made last */
uint8_t  ctop[WIN * WIN];                  /* per slot: highest block that is not air (water counts) + 1: top is their largest */
uint32_t ctop_ver;                         /* counts each change of a column's blocks (render.c's sun map is built from them) */
uint8_t  ctop_bits[WIN * WIN / 8];
bool     ctop_any;
uint8_t  colhd[WIN * WIN][SKY_R];          /* lowest colh within 1..SKY_R columns (sky_at) */
int      ox, oz, rox, roz;                 /* window: first world column and its ring slot */
int      top;                              /* every y >= top is air in the window */
uint32_t wseed = 1, world_ver;
static bool world_flat;                    /* a BUILD world (set by world_reset) */
edit_t   edits[LK_EDIT_CAP];
uint8_t  wcol[(WIN * WIN + 7) / 8];        /* window columns that may hold flowing water */
int      nedits;
static uint32_t edit_gen;                   /* moves when an edit is forgotten (the edits' places change: the light job starts its tile again) */

#define WQ_N 256                           /* cells waiting for a water update */
typedef struct { int16_t x, z; uint8_t y, want; } wcell_t;   /* want: what a step's first pass found (W_...) */
static wcell_t wq[WQ_N];
static int     wq_head, wq_n, sweep_i;
#define WATER_HZ 4                         /* water steps a second: Minecraft moves water a block every 5 ticks */
static uint32_t wstep, whoosh_step;        /* water steps so far, and the last one with a whoosh */
uint32_t wanim;                            /* flowing water's texture: one texel on, 7.5 times a second */

#define EDIT_BUCKETS 1024
static uint16_t ebucket[EDIT_BUCKETS];     /* first edit + 1, 0 = none */
static uint8_t  edirty[(LK_EDIT_CAP + 7) / 8];   /* edits changed since the last save: the next one appends only these */

#define SO (F_SOLID | F_OPAQUE)
#define P4 SO, SO, SO, SO
const uint8_t bflag[NBLOCK] = {
    [GRASS] = SO, [DIRT] = SO, [STONE] = SO, [COBBLE] = SO, [PLANKS] = SO, [LOG] = SO, [LOG_X] = SO, [LOG_Z] = SO,
    [LEAVES] = SO, [SAND] = SO, [SNOW] = SO, [GRAVEL] = SO,
    [TORCH] = F_SUB | F_LIGHT, [CROP0] = F_SUB | F_CROSS, [CROP1] = F_SUB | F_CROSS,
    [CROP2] = F_SUB | F_CROSS, [SAPLING] = F_SUB | F_CROSS,
    [GLASS] = F_SOLID | F_GLASS, [LAMP] = F_SOLID | F_LIGHT,
    [FLOWER_R] = F_SUB | F_CROSS, [FLOWER_Y] = F_SUB | F_CROSS, [FLOWER_B] = F_SUB | F_CROSS,
    [FLOWER_W] = F_SUB | F_CROSS, [BLOOM] = F_SUB | F_CROSS | F_GLOW,
    [BEDROCK] = SO, [COAL_ORE] = SO, [IRON_ORE] = SO, [GEM_ORE] = SO, [TABLE] = SO, [FURNACE] = SO,
    [CHEST] = SO, [CHEST_OPEN] = SO, [MOSSY] = SO, [FARMLAND] = SO, [STONEBRICK] = SO, [BRICKS] = SO,
    [PAINT0] = P4, P4, P4, [GRAVE] = SO, [BED] = SO, [BED_NX] = SO, [BED_Z] = SO, [BED_NZ] = SO,      /* a bed is paged, so plain solid opaque for the cell; half a block high for rays and feet */
    [DOOR] = F_SUB,                        /* collides as its slab (box_blocked), not as a cell */
    [CRYSTAL] = SO | F_GLOW,
    [SANDSTONE] = SO, [ICE] = SO, [SUNSTONE] = SO | F_LIGHT,   /* paged: lights are opaque, a face takes the light in front */
    [RETIRED_BEACON] = SO, [RETIRED_LIGHT] = SO, [RETIRED_GOLDLIGHT] = SO, [RETIRED_LIT] = SO,   /* (never in a world: save.c reads them as air / stone) */
};

const uint8_t bmat[NBLOCK] = {
    [AIR] = MAT_AIR, [GRASS] = MAT_SOIL, [DIRT] = MAT_SOIL, [FARMLAND] = MAT_SOIL, [STONE] = MAT_STONE, [COBBLE] = MAT_STONE,
    [MOSSY] = MAT_STONE, [STONEBRICK] = MAT_STONE, [BRICKS] = MAT_STONE, [BEDROCK] = MAT_STONE, [COAL_ORE] = MAT_STONE,
    [IRON_ORE] = MAT_STONE, [GEM_ORE] = MAT_STONE, [FURNACE] = MAT_STONE, [GRAVE] = MAT_STONE, [SANDSTONE] = MAT_STONE,
    [RETIRED_BEACON] = MAT_STONE, [RETIRED_LIGHT] = MAT_STONE, [RETIRED_GOLDLIGHT] = MAT_STONE, [RETIRED_LIT] = MAT_STONE,
    [PLANKS] = MAT_WOOD, [LOG] = MAT_WOOD, [LOG_X] = MAT_WOOD, [LOG_Z] = MAT_WOOD, [TABLE] = MAT_WOOD, [CHEST] = MAT_WOOD,
    [CHEST_OPEN] = MAT_WOOD, [DOOR] = MAT_WOOD, [LEAVES] = MAT_LEAF, [SAND] = MAT_SAND, [GRAVEL] = MAT_GRAVEL,
    [WATER] = MAT_WATER, [SNOW] = MAT_SNOW, [ICE] = MAT_ICE, [GLASS] = MAT_GLASS, [CRYSTAL] = MAT_GLASS,
    [CROP0] = MAT_PLANT, [CROP1] = MAT_PLANT, [CROP2] = MAT_PLANT, [SAPLING] = MAT_PLANT, [BLOOM] = MAT_PLANT,
    [FLOWER_R] = MAT_PLANT, [FLOWER_Y] = MAT_PLANT, [FLOWER_B] = MAT_PLANT, [FLOWER_W] = MAT_PLANT,
    [TORCH] = MAT_LIGHT, [LAMP] = MAT_LIGHT, [SUNSTONE] = MAT_LIGHT, [GATE] = MAT_METAL,
    [BED] = MAT_CLOTH, [BED_NX] = MAT_CLOTH, [BED_Z] = MAT_CLOTH, [BED_NZ] = MAT_CLOTH,
#define PM(i) [PAINT0 + i] = MAT_WOOD
    PM(0), PM(1), PM(2), PM(3), PM(4), PM(5), PM(6), PM(7), PM(8), PM(9), PM(10),
#undef PM
};

/* burn, fuel, ash, melt/hot, freeze/cold, soak, shelter, conduct (real ignition: dry grass and leaves catch first, wood
   later, cloth between; wet soil holds the most water, sand little; leaves keep off some rain, a roof all) */
const mat_t mat[NMAT] = {
    [MAT_WATER]  = {0,   0,  0,     0, 0,             T_FREEZE - 16, ICE, 255, 0,   160},
    [MAT_ICE]    = {0,   0,  0,     T_FREEZE + 8, WATER, 0, 0,       0,   255, 40},
    [MAT_SNOW]   = {0,   0,  0,     T_FREEZE + 8, AIR,   0, 0,       120, 255, 0},
    [MAT_SOIL]   = {0,   0,  0,     0, 0,             0, 0,          200, 255, 0},
    [MAT_SAND]   = {0,   0,  0,     0, 0,             0, 0,          60,  255, 0},
    [MAT_GRAVEL] = {0,   0,  0,     0, 0,             0, 0,          40,  255, 0},
    [MAT_STONE]  = {0,   0,  0,     0, 0,             0, 0,          10,  255, 0},
    [MAT_WOOD]   = {150, 30, AIR,   0, 0,             0, 0,          60,  255, 0},
    [MAT_LEAF]   = {70,  2,  AIR,   0, 0,             0, 0,          40,  150, 0},
    [MAT_PLANT]  = {60,  1,  AIR,   0, 0,             0, 0,          30,  0,   0},
    [MAT_GLASS]  = {0,   0,  0,     0, 0,             0, 0,          0,   255, 0},
    [MAT_METAL]  = {0,   0,  0,     0, 0,             0, 0,          0,   255, 255},
    [MAT_LIGHT]  = {0,   0,  0,     0, 0,             0, 0,          0,   255, 0},
    [MAT_CLOTH]  = {110, 10, AIR,   0, 0,             0, 0,          180, 255, 0},
    [MAT_FLESH]  = {0,   0,  0,     0, 0,             0, 0,          120, 0,   120},
};

/* ---------- small math (no libm: the same file builds freestanding) ---------- */

float fsin(float x)
{
    while (x > PI_F) x -= 2 * PI_F;
    while (x < -PI_F) x += 2 * PI_F;
    if (x > PI_F / 2) x = PI_F - x;
    else if (x < -PI_F / 2) x = -PI_F - x;
    float x2 = x * x;
    return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42)));
}
float fcos(float x) { return fsin(x + PI_F / 2); }

unsigned long hash4_calls;               /* (build/gencost counts the noise) */
uint32_t hash4(int x, int y, int z, uint32_t salt)
{
    hash4_calls++;
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2246822519u +
                 (salt + wseed * 7919u) * 3266489917u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static int smooth8(int f) { return f * f * (768 - 2 * f) >> 16; }   /* smoothstep, 0..256 */
static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/* 2D value noise, lattice 2^sh blocks, result 0..255. */
LK_HOT int vnoise2(int x, int z, int sh, uint32_t salt)
{
    int gx = x >> sh, gz = z >> sh, m = (1 << sh) - 1;
    int fx = smooth8((x & m) << (8 - sh)), fz = smooth8((z & m) << (8 - sh));
    int a = (int)(hash4(gx, 0, gz, salt) & 255), b = (int)(hash4(gx + 1, 0, gz, salt) & 255);
    int c = (int)(hash4(gx, 0, gz + 1, salt) & 255), d = (int)(hash4(gx + 1, 0, gz + 1, salt) & 255);
    int ab = a * 256 + (b - a) * fx, cd = c * 256 + (d - c) * fx;
    return (ab * 256 + (cd - ab) * fz) >> 16;
}

/* ---------- terrain: a pure function of (x, z) ---------- */

/* Rivers: where a wide field (lattice 256) crosses its middle, the land is cut down to a bed under the sea's level (so
   water stands in it, still, as the sea), and its banks rise 3 blocks in 4 (a V valley: whatever walks gets in and
   out; through high land a wide valley, as real rivers cut) to the land as it was. The distance is the field's value
   over its slope (blocks, not field units, so a fast-changing field makes no cliff). As real rivers widen downstream,
   one widens toward the coast (the low continent field). Noise, not drainage: no flow, no tributaries, but a pure
   function of the column (Minecraft's rivers since 1.18 are made the same way); the field is domain-warped (Quilez)
   so its bends are not the lattice's. */
#define RIV_SLOPE_N 3                               /* banks rise 3 blocks in 4 */
#define RIV_SLOPE_D 4
#define RIV_REACH 64                                /* field units (of 128) past which no valley is looked for */
/* The lattice values round a point, kept by the caller: river_at asks the field at five points 2 blocks apart, which
 * sit in the same lattice cells nearly always, so the corners (hash4 calls) are made once for all five. */
typedef struct { int gx[8], gz[8]; uint32_t v[8]; } rf_t;      /* the cells of the two warps and the field (0-2), and of the land's four noises (3-6) */
static LK_HOT uint32_t rf_corners(rf_t *c, int i, int gx, int gz, uint32_t salt)   /* a, b, c, d in the bytes from the low one up */
{
    if (c->gx[i] != gx || c->gz[i] != gz) {
        c->gx[i] = gx; c->gz[i] = gz;
        c->v[i] = (hash4(gx, 0, gz, salt) & 255) | (hash4(gx + 1, 0, gz, salt) & 255) << 8 |
                  (hash4(gx, 0, gz + 1, salt) & 255) << 16 | (hash4(gx + 1, 0, gz + 1, salt) & 255) << 24;
    }
    return c->v[i];
}
static LK_HOT int vnoise2f(rf_t *rc, int i, int x, int z, int sh, uint32_t salt)   /* vnoise2 at 256x the precision */
{
    int gx = x >> sh, gz = z >> sh, m = (1 << sh) - 1;
    int fx = smooth8((x & m) << (8 - sh)), fz = smooth8((z & m) << (8 - sh));
    uint32_t l = rf_corners(rc, i, gx, gz, salt);
    int a = (int)(l & 255), b = (int)(l >> 8 & 255), c = (int)(l >> 16 & 255), d = (int)(l >> 24);
    int ab = a * 256 + (b - a) * fx, cd = c * 256 + (d - c) * fx;
    return (ab * 256 + (cd - ab) * fz) >> 8;
}
static LK_HOT int river_field(rf_t *rc, int x, int z)    /* -32768..32767, 0 a river's middle */
{
    int X = x * 256 + (vnoise2f(rc, 0, x, z, 6, 16) - 32768) / 3, Z = z * 256 + (vnoise2f(rc, 1, x, z, 6, 17) - 32768) / 3;   /* warped, in 1/256 blocks */
    int gx = X >> 16, gz = Z >> 16;                 /* lattice 256 blocks; smoothstep at full precision, so the field is smooth to a block's part */
    int64_t ux = X & 0xFFFF, uz = Z & 0xFFFF;
    int fx = (int)((ux * ux * (196608 - 2 * ux)) >> 32), fz = (int)((uz * uz * (196608 - 2 * uz)) >> 32);
    uint32_t l = rf_corners(rc, 2, gx, gz, 15);
    int a = (int)(l & 255), b = (int)(l >> 8 & 255), c = (int)(l >> 16 & 255), d = (int)(l >> 24);
    int ab = a * 65536 + (b - a) * fx, cd = c * 65536 + (d - c) * fx;
    return ((ab + (int)(((int64_t)(cd - ab) * fz) >> 16)) >> 8) - 32768;
}
/* The cells are kept from one column to the next (a column's neighbour is nearly always in the same cells: a warp's lattice is 64 blocks, the
 * field's 256, the land's 8 to 128), so a row of columns makes few corners: the corners are a pure function of the cell and the world's seed. */
static rf_t rfk;
static uint32_t rfk_seed;
static bool rfk_ok;
static rf_t *rf_kept(void)
{
    if (!rfk_ok || rfk_seed != wseed) {
        for (int i = 0; i < 8; i++) { rfk.gx[i] = 0x7fffffff; rfk.gz[i] = 0; rfk.v[i] = 0; }
        rfk_seed = wseed; rfk_ok = true;
    }
    return &rfk;
}
static int river_at_rc(rf_t *rc, int x, int z, int cont)   /* blocks from a river's water (0 in it), 255 none near */
{
    int r = river_field(rc, x, z), t = r < 0 ? -r : r;
    if (t >= RIV_REACH * 256) return 255;
    int gx = river_field(rc, x + 2, z) - river_field(rc, x - 2, z), gz = river_field(rc, x, z + 2) - river_field(rc, x, z - 2);
    gx = gx < 0 ? -gx : gx; gz = gz < 0 ? -gz : gz;
    int g = (gx > gz ? gx + gz / 2 : gz + gx / 2) / 4;        /* the slope a block (|grad|, near enough) */
    if (g < 16) g = 16;
    int d = t / g, w = 2 + (255 - cont) * 3 / 256;          /* half the water's width: 2-4 blocks, wider toward the coast */
    return d < w ? 0 : d - w > 254 ? 255 : d - w + 1;
}
static int land_at(rf_t *rc, int x, int z, int *cont)      /* the land before rivers (vnoise2 on the kept cells rc: the same values, 256x the precision shifted off) */
{
    *cont = vnoise2f(rc, 3, x, z, 7, 11) >> 8;
    int hills = vnoise2f(rc, 4, x, z, 5, 12) >> 8, det = vnoise2f(rc, 5, x, z, 3, 13) >> 8, mnt = (vnoise2f(rc, 6, x, z, 6, 14) >> 8) - 150;
    if (mnt < 0) mnt = 0;                                      /* 0..105: mountain ranges */
    int peak = mnt > 85 ? (mnt - 85) * (mnt - 85) / 11 : 0;   /* the crests of the highest ranges rise over row 64, into the sparse upper half (PLAN 19.9; 0..36, only where the range is over 85 of 105: a rare crest) */
    return 12 + *cont * 14 / 256 + hills * 9 / 256 + det * 3 / 256 + mnt * mnt / 400 + peak;
}

/* The ground at a column in one pass: the land before rivers, the river's distance (255 none near; not asked under the
 * sea's floor), and the height (the land cut down by a river, to the build limit). height_at, river_cut and river_bed
 * are cuts of it; the code that needs two of them (gen_column, coast_at) asks once. */
static int ground_at_rc(rf_t *rc, int x, int z, int *land, int *d)
{
    if (world_flat) { *land = FLAT_Y; *d = 255; return FLAT_Y; }
    int cont, h = land_at(rc, x, z, &cont);
    *land = h; *d = 255;
    if (h > SEA - 2) {
        *d = river_at_rc(rc, x, z, cont);
        int cap = SEA - 2 + *d * RIV_SLOPE_N / RIV_SLOPE_D;
        if (*d < 255 && h > cap) h = cap;
    }
    return h > BUILD_TOP - 8 ? BUILD_TOP - 8 : h;
}
#ifdef LK_JOB_TRAP
extern volatile int plan_phase;
static void job_trap(const char *what);
static void ground_trap(void);
#define GROUND_TRAP() ground_trap()
#else
#define GROUND_TRAP() ((void)0)
#endif
static int ground_at(int x, int z, int *land, int *d) { GROUND_TRAP(); return ground_at_rc(rf_kept(), x, z, land, d); }
static bool river_bed_of(int land, int d) { return land > SEA - 2 && d == 0; }
static bool river_cut_of(int land, int h) { return (land > BUILD_TOP - 8 ? BUILD_TOP - 8 : land) - h > 0; }
int river_bed(int x, int z) { int land, d; ground_at(x, z, &land, &d); return river_bed_of(land, d); }
int river_cut(int x, int z) { int land, d, h = ground_at(x, z, &land, &d); return (land > BUILD_TOP - 8 ? BUILD_TOP - 8 : land) - h; }

int height_at(int x, int z) { int land, d; return ground_at(x, z, &land, &d); }
/* The same, for the drawing: with cells of its own, so that it never touches the kept ones while the other core makes columns (game_job). */
int height_view(int x, int z)
{
    rf_t rc;
    for (int i = 0; i < 8; i++) { rc.gx[i] = 0x7fffffff; rc.gz[i] = 0; rc.v[i] = 0; }
    int land, d;
    return ground_at_rc(&rc, x, z, &land, &d);
}

#ifndef CAVE_TSH                           /* the caves' shape: measured with build/caves */
#define CAVE_TSH   4                       /* tunnels: lattice 16 across */
#define CAVE_TVS   4                       /* and 16 up: round, walkable */
#define CAVE_TT    20                      /* how near the middle both fields are: the tunnels' girth, deep down */
#define CAVE_TTS   10                      /* and at the land's top: a way in, not a sieve */
#define CAVE_TAPER 8                       /* blocks under the land the girth takes to grow */
#define CAVE_RSH   4                       /* caverns: lattice 16 across */
#define CAVE_RVS   3                       /* and 8 up */
#define CAVE_RT    70                      /* how high their field is: the caverns' share */
#define CAVE_RDEEP 8                       /* their roofs this far under the land at least */
#endif
/* One 3D noise field on a lattice 2^sh blocks across and 2^vs up, evaluated down a whole column:
 * lv[k] is the noise at y = k << vs, bilinear in x and z. */
static void cave_levels(int x, int z, uint32_t salt, int sh, int vs, int *lv)
{
    int gx = x >> sh, gz = z >> sh, m = (1 << sh) - 1;
    int fx = smooth8((x & m) << (8 - sh)), fz = smooth8((z & m) << (8 - sh));
    for (int k = 0; k <= WH >> vs; k++) {
        int a = (int)(hash4(gx, k, gz, salt) & 255), b = (int)(hash4(gx + 1, k, gz, salt) & 255);
        int c = (int)(hash4(gx, k, gz + 1, salt) & 255), d = (int)(hash4(gx + 1, k, gz + 1, salt) & 255);
        int ab = a * 256 + (b - a) * fx, cd = c * 256 + (d - c) * fx;
        lv[k] = (ab * 256 + (cd - ab) * fz) >> 16;
    }
}

static int lerp_level(const int *lv, int y, int vs)
{
    int k = y >> vs, f = smooth8((y & ((1 << vs) - 1)) << (8 - vs));
    return lv[k] + ((lv[k + 1] - lv[k]) * f >> 8);
}

/* Trees live and die (milestone 15): one per 6x6 cell at a time. A cell's tree lives L game days (24-48, the cell's
 * own), then stands dead, falls and rots, and the next one comes up at a new spot in the cell (gap dynamics, as a real
 * wood renews itself; a cell's start is its own, so a wood is of every age). A tree is a pure function of the cell
 * and the day: nothing saved, made when its column is. A trunk spot with a block the player put in it (a roof, a
 * wall) grows none, so a tree never comes up inside what was built; chopped wood stays chopped. */
#define TCELL 6
#define T_SAP   2                           /* game days a sapling */
#define T_YOUNG 6                           /* .. young (small), then grown, then old for the last fifth */
#define T_SNAG  2                           /* dead, standing */
#define T_FALL  3                           /* fallen, rotting into the ground; then the next */

static unsigned ebucket_of(int x, int z);
static bool built_ovf(int x, int z);
static bool built_col(int x, int z)          /* a block the player put in this column */
{
    if (built_ovf(x, z)) return true;
    for (int i = ebucket[ebucket_of(x, z)]; i; i = edits[i - 1].next)
        if (edit_x(&edits[i - 1]) == x && edit_z(&edits[i - 1]) == z && edits[i - 1].b != AIR) return true;
    return false;
}

/* The cell's tree's generation today: its dice, its life and age; *burnt the stage a fire left it in, -1 none. */
static int tree_gen(int cx, int cz, uint32_t *r, int *life, int *burnt, int day)   /* day: the game day to ask for, -1 today */
{
    uint32_t c0 = hash4(cx, 0, cz, 21);
    int lf = 24 + (int)(c0 % 25), per = lf + T_SNAG + T_FALL;
    int fs = fire_since(cx * TCELL + 3, cz * TCELL + 3);
    *burnt = -1;
    if (fs >= 4 * YEAR_D + (int)(hash4(cx, 1, cz, 22) % (2 * YEAR_D))) fs = -1;   /* the fire's wood mixes back into the wild's, a tree at a time, in its 5th-6th year */
    uint32_t d = (uint32_t)(day < 0 ? nature_day() : day) + (c0 >> 8) % (uint32_t)per, salt = 0;
    if (fs >= 2 * BURN_SNAG) { d = (uint32_t)(fs - 2 * BURN_SNAG); salt = (uint32_t)((day < 0 ? nature_day() : day) - fs) * 131u; }   /* after a fire: a new wood, all of an age */
    else if (fs >= 0) { d -= (uint32_t)fs; *burnt = fs < BURN_SNAG ? TS_SNAG : TS_FALLEN; }   /* the tree the fire found: dead */
    *r = hash4(cx, (int)(d / (uint32_t)per) + (int)salt, cz, 23);   /* this generation's: whether, where, how tall */
    *life = lf;
    return (int)(d % (uint32_t)per);
}
static int tree_stage(int age, int life, int burnt)          /* -1: none (a sapling a fire took) */
{
    if (burnt >= 0) return age < T_YOUNG || age >= life ? -1 : burnt;   /* a sapling, or wood already dead, burnt away */
    return age < T_SAP ? TS_SAPLING : age < T_YOUNG ? TS_YOUNG : age < life * 4 / 5 ? TS_GROWN : age < life ? TS_OLD
         : age < life + T_SNAG ? TS_SNAG : TS_FALLEN;
}

/* The cell's tree today: its trunk height (0 = none), spot, ground and stage (TS_*); *dir the way a fallen one lies.
   With near, none unless (nx, nz) is within TREE_REACH of its trunk (a column asking: the land's height not read). */
static int tree_in_cell(int cx, int cz, int *tx, int *tz, int *ground, int *stage, int *dir, bool near, int nx, int nz, int day)
{
    uint32_t r;
    int life, burnt, age = tree_gen(cx, cz, &r, &life, &burnt, day);
    if ((int)(r % 96) >= tree_share(cx * TCELL, cz * TCELL)) return 0;   /* by the rain and the cold (climate.c) */
    *tx = cx * TCELL + 1 + (int)((r >> 4) % 4);
    *tz = cz * TCELL + 1 + (int)((r >> 8) % 4);
    if (near && (nx - *tx > TREE_REACH || *tx - nx > TREE_REACH || nz - *tz > TREE_REACH || *tz - nz > TREE_REACH)) return 0;
    int st = tree_stage(age, life, burnt);
    if (st < 0) return 0;
    int h = height_at(*tx, *tz);
    if (h <= SEA + 1 || h > BUILD_TOP - 12 || built_col(*tx, *tz)) return 0;
    *ground = h; *stage = st;
    *dir = (int)(r >> 20) & 3;
    return 4 + (int)((r >> 12) % 2);
}

int tree_of_cell(int cx, int cz, int *tx, int *tz, int *stage) { int g, dir; return tree_in_cell(cx, cz, tx, tz, &g, stage, &dir, false, 0, 0, -1); }

/* A tree's shape, as the world shapes a real one (measured by build/trees):
   - its neighbours: alone, a wide crown low down (an open-grown tree's crown is about 25 times its trunk across, a
     wood's about 18, the lower half of a wood's trunk bare: the shade kills its low limbs); a broadleaf alone forks into
     limbs under its crown (decurrent, as an oak), in a wood it keeps one stem (excurrent);
   - its water: taller with more (a tree's height follows the water balance, about 19 m + 0.077 m a mm of rain over
     evaporation); dry land's acacia short, its crown a flat umbrella on two limbs;
   - the cold: a conifer's cone of whorls, down to the ground alone; a narrow spire where the cold is snowy (as subalpine
     fir); shorter toward the tree line (2 m a 100 m up), and at the line a low mat bent downwind (krummholz);
   - the wind: on a crest over the land upwind or by the sea's windward shore, a tree alone or at an edge grows its
     crown downwind only and a quarter shorter (a flag tree);
   - light: a crown leans a block into a gap beside it (9 in 10 trees at a gap's edge lean into it);
   - age: a big old broadleaf of a wet or plain wood a giant on a 2x2 trunk (a wet wood's with buttress fins), some old
     ones stag-headed (a dead top over a thinning crown).
   Its living neighbours are read from their cells' dice, climate and one height each (a cell under the sea or too high
   holds none). */
static bool tree_alive(int cx, int cz)
{
    uint32_t r;
    int life, burnt, age = tree_gen(cx, cz, &r, &life, &burnt, -1), st = tree_stage(age, life, burnt);
    if (st < TS_YOUNG || st > TS_OLD || (int)(r % 96) >= tree_share(cx * TCELL, cz * TCELL)) return false;
    int h = height_at(cx * TCELL + 1 + (int)((r >> 4) % 4), cz * TCELL + 1 + (int)((r >> 8) % 4));
    return h > SEA + 1 && h <= BUILD_TOP - 12;
}

static bool plan_tree(int cx, int cz, tree_t *t, bool near, int nx, int nz)
{
    int tx, tz, g, st, dir, n = tree_in_cell(cx, cz, &tx, &tz, &g, &st, &dir, near, nx, nz, -1);
    if (!n) return false;
    *t = (tree_t){0};
    t->tx = (int16_t)tx; t->tz = (int16_t)tz; t->g = (uint8_t)g; t->st = (uint8_t)st; t->dir = (uint8_t)dir;
    uint32_t v = t->v = hash4(tx, 1, tz, 25);                 /* this tree's own: no two alike */
    t->top = (uint8_t)(g + n);
    if (st == TS_SAPLING || st == TS_FALLEN) return true;
    if (st == TS_YOUNG) { t->top = (uint8_t)(g + 2); return true; }   /* small: a 3x3 crown on a short stem */
    tree_site_t s = tree_site(tx, tz);
    int f = t->form = s.form, wind = t->wind = (int8_t)climate_wind(tz), side[4] = {0};   /* -x +x -z +z */
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            if ((!i && !j) || !tree_alive(cx + i, cz + j)) continue;
            t->nb++;
            if (i) side[i > 0]++;
            if (j) side[2 + (j > 0)]++;
        }
    int hab = s.w < 4 ? TH_KRUMM : t->nb <= 2 ? TH_OPEN : t->nb >= 5 ? TH_FOREST : TH_EDGE;   /* the line: within 0.4 C of it (the cold's woods span 3 C here) */
    bool shore[2] = {coast_at(tx - 4, tz) < SEA, coast_at(tx + 4, tz) < SEA};   /* (the generator's shore: the same whichever column asks) */
    bool fed = shore[0] || shore[1] || coast_at(tx, tz + 4) < SEA || coast_at(tx, tz - 4) < SEA;
    int h = f == TF_DRY ? 2 + (int)(v % 2)                    /* savanna: short */
          : 3 + (s.m - 60) / 28 + fed + (int)(v % 3) - 1;     /* by its water, fed by the shore */
    if (hab == TH_FOREST && f != TF_DRY) h++;                  /* drawn up to the light */
    if (s.w < 14) h -= (14 - s.w) / 3;                         /* shorter toward the tree line */
    bool flag = hab == TH_KRUMM || (hab != TH_FOREST && (shore[wind < 0] || g >= height_at(tx - 8 * wind, tz) + 4));   /* the wind's side: its shore, or a crest over the land upwind */
    if (flag) { t->flags |= TR_FLAG; h = h * 3 / 4; }
    if (h > 10) h = 10;
    if (hab == TH_KRUMM) h = 1 + (int)(v >> 2 & 1);
    else if (h < 3 && f != TF_DRY) h = 3;
    bool broad = f == TF_PLAIN || f == TF_WET;
    if (broad && h >= 7 && hab != TH_FOREST && (v >> 12) % 3 == 0) { t->flags |= TR_GIANT; h++; }
    if (broad && st == TS_OLD && (v >> 14 & 1)) t->flags |= TR_STAG;
    if (f == TF_COLD && s.w < 16 && hab != TH_KRUMM) t->flags |= TR_SPIRE;   /* the snowy upper cold's */
    t->habit = (uint8_t)hab;
    t->top = (uint8_t)(g + h);
    if (st == TS_SNAG) return true;
    /* the crown: where it leans, how wide, how low */
    if (flag) t->sx = wind;
    else {
        int ax = side[0] - side[1], az = side[2] - side[3];     /* away from the crowded side */
        if (ax >= 2 || ax <= -2) { t->sx = ax > 0 ? 1 : -1; t->flags |= TR_LEAN; }
        if (az >= 2 || az <= -2) { t->sz = az > 0 ? 1 : -1; t->flags |= TR_LEAN; }
    }
    static const uint8_t r2_of[4][4] = {{6, 5, 4, 3}, {6, 6, 5, 3}, {5, 4, 3, 3}, {6, 5, 4, 3}};   /* [form][habit]: half blocks */
    int r2 = r2_of[f][hab];
    if (t->flags & TR_SPIRE) r2 = 3;
    if (t->flags & TR_GIANT) r2++;
    if ((t->sx || t->sz) && r2 > 5) r2 = 5;
    t->r2 = (uint8_t)r2;
    static const uint8_t bare[4] = {20, 40, 60, 0};            /* [habit]: the trunk's bare share under the crown, % */
    if (f == TF_DRY) t->base = (uint8_t)(g + h + 2);
    else t->base = (uint8_t)(g + 1 + (h + 1) * (f == TF_COLD && hab == TH_OPEN ? 0 : bare[hab]) / 100);   /* (a cone alone: down to the ground) */
    /* limbs: a broadleaf alone forks under its crown, a wood's keeps one stem; the acacia's two; never into the wind */
    int lm = 0;
    if (f == TF_DRY) lm = v >> 16 & 1 ? 3 : 12;
    else if (broad && (t->flags & TR_GIANT)) lm = 15;
    else if (broad && hab == TH_OPEN) lm = 15 & ~(1 << (v >> 16 & 3));
    else if (broad && hab == TH_EDGE) lm = v >> 16 & 1 ? 3 : 12;
    if (flag) lm &= ~(1 << (wind > 0 ? 0 : 1));
    t->limbs = (uint8_t)lm;
    t->fork = (uint8_t)(f == TF_DRY ? g + h : t->base - 2 > g ? t->base - 2 : g + 1);
    return true;
}

bool tree_plan(int cx, int cz, tree_t *t) { return plan_tree(cx, cz, t, false, 0, 0); }

static void put_leaf(uint8_t *c, int y) { if (y < WH && c[y] == AIR) c[y] = LEAVES; }
static bool put_wood(uint8_t *c, int y, int cell)              /* wood where it is open (air, leaves); cell: a cell, not an id */
{
    if (y >= WH || (c[y] != AIR && c[y] != LEAVES)) return false;
    c[y] = (uint8_t)cell;
    return true;
}
static int col_ground(const uint8_t *c, int y)               /* the first ground at or under y (not leaves) */
{
    while (y > 0 && (c[y] == AIR || c[y] == LEAVES)) y--;
    return y;
}

static void dead_look(int x, int z)                        /* dead wood here: bleached, or charred by a fire */
{
    int fs = fire_since(x, z);
    gen_look |= LOOK_DEAD | (fs >= 0 && fs < 2 * BURN_SNAG ? LOOK_BURNT : 0);
}

bool tree_col(const tree_t *t, int x, int z, uint8_t *c)
{
    int dx = x - t->tx, dz = z - t->tz, g = t->g, st = t->st, top = t->top, f = t->form;
    if (dx < -TREE_REACH || dx > TREE_REACH || dz < -TREE_REACH || dz > TREE_REACH) return false;
    int adx = dx < 0 ? -dx : dx, adz = dz < 0 ? -dz : dz;
    bool wood = false, giant = t->flags & TR_GIANT, trunk = giant ? (dx == 0 || dx == 1) && (dz == 0 || dz == 1) : !dx && !dz;
    if (st == TS_SAPLING) { if (!dx && !dz && c[g + 1] == AIR) { c[g + 1] = SAPLING; return true; } return false; }
    if (st == TS_FALLEN) {                                         /* along the ground, 3 long, on a bed of soil */
        int along = t->dir & 1 ? dz : dx, across = t->dir & 1 ? dx : dz;
        if (t->dir & 2) along = -along;
        if (across == 0 && along >= 0 && along <= 2) {
            int y = along ? coast_at(x, z) + 1 : g + 1;
            if (y < WH && c[y] == AIR && c[y - 1] != AIR) { c[y] = cell_of(t->dir & 1 ? LOG_Z : LOG_X); dead_look(x, z); wood = true; }   /* lying: its rings at the ends */
            if (!along) c[g] = DIRT;
        }
        return wood;
    }
    if (st == TS_YOUNG) {
        if (adx <= 1 && adz <= 1) put_leaf(c, top);
        if (adx + adz <= 1) put_leaf(c, top + 1);
    } else if (st != TS_SNAG) {
        bool thin = st == TS_OLD;                                  /* old: the crown thins */
        int qx = 2 * (dx - t->sx) - giant, qz = 2 * (dz - t->sz) - giant, d2 = qx * qx + qz * qz, r2 = t->r2;   /* half blocks from the crown's middle */
        bool lee = !(t->flags & TR_FLAG) || dx * t->wind >= 0;     /* a flag tree: nothing upwind of its trunk */
#define LEAF(y) do { if (lee && (!thin || hash4(x, y, z, 24) % 3)) put_leaf(c, y); } while (0)
        if (t->habit == TH_KRUMM) {                                /* a mat on the ground, bent downwind */
            for (int y = g + 1; y <= g + 2; y++) if (d2 <= r2 * r2 + r2 - 4 * (y - g - 1)) LEAF(y);
        } else if (f == TF_COLD) {                                 /* a cone of whorls, wide and narrow by turns */
            int len = top + 2 - t->base;
            for (int y = t->base; y <= top + 1; y++) {
                int rr = 2 + (r2 - 2) * (top + 1 - y) / len - (y > t->base && ((top - y) & 1));   /* (2: the top's plus round the leader) */
                if (y == top + 1 ? !dx && !dz : rr >= 0 && d2 <= rr * rr + rr) LEAF(y);
            }
        } else if (f == TF_DRY) {                                  /* an umbrella: one wide flat layer, a low dome */
            int y = t->base;
            if (d2 <= r2 * r2 + r2) LEAF(y);
            if (d2 <= (r2 - 3) * (r2 - 3) + r2 - 3) LEAF(y + 1);
        } else {                                                   /* a dome of leaf over the limbs */
            int cap = top + 1 - ((t->flags & TR_STAG) != 0), yc = 2 * t->base + (cap - t->base) * 7 / 5;   /* (twice) widest above the middle: an egg */
            for (int y = t->base; y <= cap; y++) {
                int qy = 2 * y - yc, hv = qy < 0 ? yc - 2 * t->base + 1 : 2 * cap - yc + 1, j = (int)(hash4(x, y, z, 26) & 3);
                if ((d2 * hv * hv + qy * qy * r2 * r2) * 16 <= r2 * r2 * hv * hv * (15 + j)) LEAF(y);
            }
        }
#undef LEAF
    }
    if (trunk) {
        int y0 = !dx && !dz ? g + 1 : col_ground(c, g + 1) + 1;  /* a giant's other columns from their own ground */
        int y1 = st == TS_SNAG ? top - 1 : f == TF_DRY && st != TS_YOUNG ? top + 1 : (t->flags & TR_STAG) ? top + 2 : top;   /* a snag: broken off; a stag's dead top */
        /* thick to the fork, then thinner up to its tip as the wood it carries thins (Leonardo's rule: a trunk's
           cross-section is its branches' together); a young tree's a thin stem, a giant's whole, a stag's dead top a pole */
        int fk = st == TS_YOUNG ? g : t->fork;
        for (int y = y0; y <= y1 && y < WH; y++) {
            int r = giant || st == TS_SNAG || y <= fk ? 0 : y > top ? (f == TF_DRY ? 4 : 2) : st == TS_YOUNG ? 3 : 6 - 4 * (y - fk - 1) / (top - fk > 1 ? top - fk - 1 : 1);
            c[y] = BRANCH(r);
        }
        if (st == TS_SNAG) dead_look(x, z);
        if (!dx && !dz) c[g] = DIRT;
        return true;
    }
    if (st == TS_YOUNG || st == TS_SNAG) return false;
    if (giant && f == TF_WET) {                                    /* buttress fins at a wet giant's foot */
        static const int8_t fin[4][3] = {{-1, 0, LOG_X}, {2, 1, LOG_X}, {1, -1, LOG_Z}, {0, 2, LOG_Z}};   /* (whole lying logs) */
        for (int k = 0; k < 4; k++)
            if (dx == fin[k][0] && dz == fin[k][1]) { int y = col_ground(c, g + 1) + 1; if (y <= g + 2) wood |= put_wood(c, y, cell_of(fin[k][2])); }
    }
    for (int k = 0; k < 4; k++) {                                  /* limbs: rising out from the trunk a block a step, out then up, */
        if (!(t->limbs >> k & 1)) continue;                        /* each a pole joined to the last, thinner toward its tip */
        int ux = k == 0 ? -1 : k == 1 ? 1 : 0, uz = k == 2 ? -1 : k == 3 ? 1 : 0;
        int ox = giant && ux > 0, oz = giant && uz > 0, len = f == TF_DRY || t->habit == TH_EDGE ? 1 : 2, r0 = giant ? 5 : 4;
        for (int s = 1; s <= len; s++) {
            if (dx == ox + s * ux && dz == oz + s * uz) wood |= put_wood(c, t->fork + s, BRANCH(r0 + 1 - s - (s > 1)));
            if (s < len && dx == ox + (s + 1) * ux && dz == oz + (s + 1) * uz) wood |= put_wood(c, t->fork + s, BRANCH(r0 - s));   /* the step out to the next (not up: that would touch the trunk) */
        }
    }
    return wood;
}

/* The wild tree whose wood (or sapling) is in column (x, z) today: its stage, -1 none; *t its shape. */
int tree_at(int x, int z, tree_t *t)
{
    for (int cz = fdiv(z - TREE_REACH, TCELL); cz <= fdiv(z + TREE_REACH, TCELL); cz++)
        for (int cx = fdiv(x - TREE_REACH, TCELL); cx <= fdiv(x + TREE_REACH, TCELL); cx++) {
            if (!plan_tree(cx, cz, t, true, x, z)) continue;
            int dx = x - t->tx, dz = z - t->tz;
            if (t->st == TS_FALLEN) {
                int along = t->dir & 1 ? dz : dx, across = t->dir & 1 ? dx : dz;
                if (t->dir & 2) along = -along;
                if (across == 0 && along >= 0 && along <= 2) return t->st;
                continue;
            }
            uint8_t c[WH] = {0};
            for (int y = 0; y <= t->g; y++) c[y] = STONE;
            if (tree_col(t, x, z, c)) return t->st;
        }
    return -1;
}
int tree_stage_at(int x, int z) { tree_t t; return tree_at(x, z, &t); }

/* The leaves and wood that reach column (x, z) from trees up to TREE_REACH blocks away. */
static void add_trees(int x, int z, uint8_t *c)
{
    for (int cz = fdiv(z - TREE_REACH, TCELL); cz <= fdiv(z + TREE_REACH, TCELL); cz++)
        for (int cx = fdiv(x - TREE_REACH, TCELL); cx <= fdiv(x + TREE_REACH, TCELL); cx++) {
            tree_t t;
            if (plan_tree(cx, cz, &t, true, x, z)) tree_col(&t, x, z, c);
        }
}

/* Coal comes in clumps, as much as before (1 stone in 64): one 4x4x4 block in 6 holds a clump, its middle a
 * block in from the edge and most of its 6 neighbours, so a find is about 6 lumps (24 torches), not one. */
static bool coal_at(int x, int y, int z, uint32_t r)
{
    uint32_t h = hash4(x >> 2, y >> 2, z >> 2, 33);
    if (h % 6) return false;
    int dx = (x & 3) - 1 - (int)(h >> 8 & 1), dy = (y & 3) - 1 - (int)(h >> 9 & 1), dz = (z & 3) - 1 - (int)(h >> 10 & 1);
    int d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) + (dz < 0 ? -dz : dz);
    return d == 0 || (d == 1 && (r & 7) != 0);
}

#define COAST_D   160                       /* game days a coast's field takes to turn over */
#define COAST_STEP 36                       /* its noise this far off the middle: a block of land more or less */
#define SCREE_H   16                        /* scree only this far over the sea: the high land (the top 4%) */
#define SCREE_FROM 64                       /* the age colder than -this (of 256): frost breaks the faces, */
#define SCREE_MOST 160                      /* on up to this many of 256 of them at the coldest */
#define DUNE_D    2                         /* game days a dune takes to walk a block */
#define DUNE_TH   140                       /* the noise over this: sand on the land, */
#define DUNE_STEP 30                        /* a block more each this much over */
/* A desert's dunes: sand 0-3 blocks over its land, in ridges across the wind (8 blocks along it, 16 across) that walk
   downwind a block every DUNE_D game days: a small dune's own length in a world year, as a real one moves 10-30 m a
   year. None over a column the player built in. */
static int dune_rise(int x, int z)
{
    int n = vnoise2(x - climate_wind(z) * (nature_day() / DUNE_D), z >> 1, 3, 33) - DUNE_TH;
    return n <= 0 || built_col(x, z) ? 0 : n >= 3 * DUNE_STEP ? 3 : n / DUNE_STEP;
}
/* Scree: in the cold half of the ages, frost breaks a steep high face (a neighbour 2 or more below) into gravel, on
   more of them the colder it is (periglacial scree, as in the ice ages' mountains); it greens over in the warm half. */
static bool scree_at(int x, int z, int h)
{
    int g = -climate_age() - SCREE_FROM;
    if (g <= 0 || (int)(hash4(x, 0, z, 70) % 256) >= g * SCREE_MOST / (256 - SCREE_FROM)) return false;
    int lo = h;
    static const int8_t dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
    for (int i = 0; i < 4; i++) { int n = height_at(x + dx[i], z + dz[i]); if (n < lo) lo = n; }
    return h - lo >= 2;
}

int dune_at(int x, int z) { return climate_zone(x, z) == Z_DESERT && height_at(x, z) > SEA + 1 ? dune_rise(x, z) : 0; }

/* A coast wears back and builds out: the land within two blocks of the sea stands up to two higher or lower, by a field
   64 blocks across that turns over every COAST_D game days (a beach's swing, a soft shore's retreat: real ones move
   0.5-2 m a year, a few blocks a decade; here half a world decade). The land above it (trees, towns) is untouched. */
static int coast_of(int x, int z, int h, int land, int d)   /* coast_at, given the column's ground_at */
{
    int dn = nature_day(), k = dn / COAST_D, f = smooth8((dn % COAST_D) * 256 / COAST_D);
    if (h < SEA - 2 || h > SEA + 1 || built_col(x, z)) return h;
    if (river_cut_of(land, h) || river_bed_of(land, d))   /* a river's banks are not the sea's coast: they stay (no steps to trap) */
        return h < SEA && climate_shore_year() <= 0 && desert_at(x, z) ? SEA : h;   /* a desert's river: a dry wadi (it runs in a wet spring) */
    int a = vnoise2(x, z, 6, 60u + (uint32_t)k), b = vnoise2(x, z, 6, 61u + (uint32_t)k);
    int n = (a + ((b - a) * f >> 8)) - 128, s = n > 0 ? n / COAST_STEP : -(-n / COAST_STEP);
    h += s < -2 ? -2 : s > 2 ? 2 : s;
    return h < SEA - 2 ? SEA - 2 : h > SEA + 1 ? SEA + 1 : h;
}
int coast_at(int x, int z) { int land, d, h = ground_at(x, z, &land, &d); return coast_of(x, z, h, land, d); }

/* The lowest ground of the 4 columns beside (x, z), as gen_column makes the sea's edge: under SEA, water stands over it. */
static int side_water(int x, int z)
{
    static const int8_t d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int lo = SEA + 1, sh = climate_shore();
    for (int k = 0; k < 4; k++) {
        int n = coast_at(x + d[k][0], z + d[k][1]);
        if (sh > 0 && n == SEA + 1) n = SEA - 1;           /* a wet spring's: water at SEA */
        else if (sh < 0 && n == SEA - 1) n = SEA;          /* a dry year's: a sand flat */
        if (n + 1 < lo) lo = n + 1;
    }
    return lo - 1;
}

/* Is the land at (x, z) above SEA + 1? (then coast_at there is that height, and no water: the wet-ground probes of the
 * next columns skip it.) A column makes 12 probes, and a row of columns asks about the same few hundred places again
 * and again (each place is a probe of the columns 3, 4 and 6 blocks away on each side), so the answer is kept: one
 * bit a place in a 64 x 64 square that wraps, valid while the place's column and row tags are its own. Only
 * gen_column uses it (the update, one core). A place near the sea's level is not answered (the caller asks coast_at). */
static int16_t hi_tx[64], hi_tz[64];             /* (a world is not 65,000 blocks wide: two places that far apart do not meet) */
static uint64_t hi_known[64], hi_bit[64];                   /* a row of z (z & 63) a word, a bit per x & 63 */
static uint32_t hi_seed;
static bool land_high(int x, int z)
{
    int xi = x & 63, zi = z & 63;
    if (hi_seed != wseed) { hi_seed = wseed; for (int i = 0; i < 64; i++) hi_tx[i] = hi_tz[i] = INT16_MIN; }
    if (hi_tz[zi] != (int16_t)z) { hi_tz[zi] = (int16_t)z; hi_known[zi] = hi_bit[zi] = 0; }
    if (hi_tx[xi] != (int16_t)x) {
        hi_tx[xi] = (int16_t)x;
        for (int i = 0; i < 64; i++) { hi_known[i] &= ~(1ull << xi); hi_bit[i] &= ~(1ull << xi); }
    }
    if (!(hi_known[zi] >> xi & 1)) {
        hi_known[zi] |= 1ull << xi;
        if (height_at(x, z) > SEA + 1) hi_bit[zi] |= 1ull << xi;
    }
    return hi_bit[zi] >> xi & 1;
}

void gen_column(int x, int z, uint8_t *c)
{
    if (world_flat) {                                   /* bare flat ground: no water, caves, ores, plants or structures */
        gen_look = gen_wet = 0;
        for (int y = 0; y < WH; y++) c[y] = cell_of(y == 0 ? BEDROCK : y < FLAT_Y - 3 ? STONE : y < FLAT_Y ? DIRT : y == FLAT_Y ? GRASS : AIR);
        return;
    }
    int land0, d0, h0 = ground_at(x, z, &land0, &d0), h = coast_of(x, z, h0, land0, d0);
    bool desert = desert_at(x, z), sandy = desert || h <= SEA + 1, cold = cold_at(x, z), snow = snow_at(x, z);
    gen_look = (uint8_t)climate_look(x, z, h >= SEA);   /* water's look has no grain: one water, one colour */
    gen_wet = 0;                                       /* how wet the ground is: water within 3 blocks 3, within 6 blocks 2, else a lush land 1 */
    if (h >= SEA) {
        static const int8_t sd[12][2] = {{3, 0}, {-3, 0}, {0, 3}, {0, -3}, {6, 0}, {-6, 0}, {0, 6}, {0, -6}, {4, 4}, {-4, 4}, {4, -4}, {-4, -4}};
        for (int k = 0; k < 12 && gen_wet < 3; k++)
            if (!land_high(x + sd[k][0], z + sd[k][1]) && coast_at(x + sd[k][0], z + sd[k][1]) < SEA) gen_wet = (uint8_t)(k < 4 ? 3 : 2);   /* (the diagonals too: wet ground spreads every way, not along the axes only) */
        if (!gen_wet && (gen_look & 3) == LOOK_LUSH) gen_wet = 1;
        if (!(gen_look & 3)) gen_look |= (uint8_t)(h > SEA + 22 ? LOOK_COLD : gen_wet >= 2 ? LOOK_LUSH : 0);   /* the spot, not only the region: a shore is lush, a high ridge cold */
    }
    int iron_m = sandy ? 159 : cold ? 95 : 127;   /* one in 160, 96 or 128 stone cells: the mean stays near one in 128 */
    c[0] = cell_of(BEDROCK);
    for (int y = 1; y < WH; y++) {
        uint8_t b;
        if (y > h) b = y <= SEA ? WATER : AIR;
        else if (y < h - 3) {
            uint32_t r = hash4(x, y, z, 31);
            b = STONE;
            if (y < 48 && coal_at(x, y, z, r)) b = cell_of(COAL_ORE);
            else if (y < 30 && (int)((r >> 7) % (unsigned)(iron_m + 1)) == 1) b = cell_of(IRON_ORE);
            else if (y < 14 && (r & 511) == 2) b = cell_of(GEM_ORE);
        } else if (y < h) b = sandy ? SAND : DIRT;
        else b = h < SEA ? (h < SEA - 4 ? GRAVEL : SAND) : sandy ? SAND : snow ? SNOW : GRASS;
        c[y] = b;
    }
    /* caves: tunnels where two noise fields are both near their middle, and deep down caverns where
       a third, wider and flatter, is high */
    int cave_top = h <= SEA + 1 ? h - 4 : h;
    if (cave_top > 2) {
        int l1[WH / 8 + 1], l2[WH / 8 + 1], l3[WH / 8 + 1];
        cave_levels(x, z, 51, CAVE_TSH, CAVE_TVS, l1);
        cave_levels(x, z, 52, CAVE_TSH, CAVE_TVS, l2);
        int room_top = cave_top - CAVE_RDEEP;
        if (room_top > 3) cave_levels(x, z, 53, CAVE_RSH, CAVE_RVS, l3);
        int wet_below = -1;                                /* the lowest water beside (side_water), when a cave nears the sea's level */
        for (int y = 2; y <= cave_top; y++) {
            int a = lerp_level(l1, y, CAVE_TVS) - 128, b = lerp_level(l2, y, CAVE_TVS) - 128;
            int tt = y < h - CAVE_TAPER ? CAVE_TT : CAVE_TTS + (CAVE_TT - CAVE_TTS) * (h - y) / CAVE_TAPER;   /* narrower near the land */
            bool hole = false;
            if (a > -tt && a < tt && b > -tt && b < tt) hole = true;
            else if (y >= 3 && y <= room_top && room_top > 3) {   /* (l3 is made only then: a room_top of 3 read it unmade, so a column's floor was whatever the stack held) */
                int edge = (y < 6 ? (6 - y) * 12 : 0) + (room_top - y < 4 ? (4 - (room_top - y)) * 12 : 0);   /* domed: a floor and a roof */
                hole = lerp_level(l3, y, CAVE_RVS) - 128 > CAVE_RT + edge;
            }
            if (hole && y <= SEA && y > SEA - 10) {         /* no cave beside a neighbour's water at its level: water as made is still */
                if (wet_below < 0) wet_below = side_water(x, z);
                hole = y <= wet_below;
            }
            if (hole) c[y] = AIR;
        }
    }
    /* the sea's edge (climate.c): a wet year's spring stands it over the lowest shore, a dry year's summer and autumn
       lay the shallowest sea floor bare: a sand flat at the water's level (an air cell there, beside the deeper sea's
       water, would be water that moves when a block wakes it) */
    int sh = climate_shore();
    if (sh > 0 && h == SEA + 1) { c[h] = AIR; c[SEA] = WATER; h = SEA; }
    else if (sh < 0 && h == SEA - 1) c[SEA] = c[h];
    else if (h > SEA + 1 && (c[h] == SAND || c[h] == GRASS) && climate_zone(x, z) == Z_DESERT && dune_rise(x, z) > 0) {
        for (int k = dune_rise(x, z); k >= 0; k--) c[h + k] = SAND;   /* dunes in the desert's climate: over its rim's grass too, which shows in their hollows */
    }
    else if (h > SEA + 1 && c[h] != AIR) {
        int g = cold ? ice_at(x, z) : 0;                   /* the ages (climate.c): an ice cap on the coldest land, */
        if (g && !built_col(x, z)) for (int k = 1; k <= g; k++) c[h + k] = cell_of(ICE);
        else if (h > SEA + SCREE_H && scree_at(x, z, h)) c[h] = GRAVEL;   /* frost-broken scree on steep high faces in a cold age */
    }
    bool river = river_cut_of(land0, h0) || river_bed_of(land0, d0);
    if (river && !desert && h == SEA + 1 && c[h] != AIR && c[h] != WATER) {   /* a river's water by the past days' rain (climate.c) */
        if (climate_river(x, z) > 0) { c[h] = AIR; c[SEA] = WATER; h = SEA; }   /* over its low banks */
    } else if (river && !desert && h == SEA - 1 && climate_river(x, z) < 0) c[SEA] = c[h];   /* off its shallow bed */
    if (h < SEA && c[SEA] == WATER) {                      /* still water freezes in a cold month: a river or a lake from -5 C, the sea from -10 C */
        int t = climate_temp_now(x, z);
        if ((cold && snow && river_bed(x, z)) || t < T_FREEZE - (river ? 5 : 10) * DEG) c[SEA] = cell_of(ICE);
    } else if (h > SEA + 3 && c[h] == GRASS && spring_at(x, z, h, climate_wetyear())) c[h] = WATER;   /* a spring on a hill's falling side */
    add_trees(x, z, c);                                    /* (on a desert's rim too: its last trees stand in the sand) */
    cover_column(x, z, h, c);                              /* flowers, young trees, bare ground: by season and towns (climate.c) */
}


#if LK_FAR
/* ---------- the far view's grid ----------
 * The ground past the real blocks (the window keeps only LK_MAX_DIST + 4 of them): one byte per FAR_S x FAR_S blocks, from the same land noise
 * gen_column uses (ground_at_rc, the coast, the climate's kind of surface) and no stored blocks: 784 B for 56 blocks around the player. A ring like the
 * window: a cell keeps its slot (cell mod FAR_C) and the ring moves one row of cells when the player crosses a cell's edge, the cells that came
 * (set to 0) made a few a frame by far_step; the draw (render.c far_trace) skips an empty cell. Written only in the update, with a cache of its own
 * (never the kept one the column job on the other core uses). */
uint8_t far_g[FAR_N * (1 + LK_FAR2)];
int far_cx0, far_cz0, far_top;
static bool far_made, far_busy, far_full;                  /* a grid exists; some cell may be empty; it has been whole since it was last made from nothing (the ring's moving row does not clear this) */
static uint16_t far_cur, far_age;                          /* the scan for empty cells; the cell the slow refresh (the season's snow, the coast) is at */
static uint32_t far_seed;

static uint8_t far_cell(rf_t *rc, int cx, int cz, int cs)     /* (cs: the cell's width, blocks) */
{
    int x = cx * cs + cs / 2, z = cz * cs + cs / 2, land, d, h0 = ground_at_rc(rc, x, z, &land, &d), h;
    climate_hgt_prime(x, z, h0);                          /* (the height the climate reads at this cell and, from the next cells, upwind of them) */
    h = coast_of(x, z, h0, land, d);
    if (h < SEA) return 1 << 3;                            /* water over it: the sea's level */
    int kind;
    if (world_flat) kind = FAR_GRASS;                     /* (as gen_column: one green to the end of the view) */
    else if (desert_at(x, z) || h <= SEA + 1) kind = FAR_SAND;
    else if (snow_at(x, z)) kind = FAR_SNOW;
    else {
        int lk = climate_look(x, z, 1) & 3;
        if (!lk && h > SEA + 22) lk = LOOK_COLD;           /* (a high ridge, as gen_column) */
        kind = lk == LOOK_DRY ? FAR_DRY : lk == LOOK_COLD ? FAR_COLD : lk == LOOK_LUSH ? FAR_LUSH : FAR_GRASS;
    }
    int v = h - 19;
    if (v > 31) v = 31;
    return (uint8_t)(v << 3 | kind);
}

uint32_t far_ver;                                         /* counts every change of the grid: the view is drawn again when it moves (lightkeep.c make_vsig) */
/* The cells are made by the job (core 1, during the draw), like the window's columns: far_step picks up to FAR_JOB_MAX slots (far_plan) and notes
 * their cell, world_job makes them into the staging area (far_job_make: it reads only that and the noise), and the next update's first step
 * (far_job_apply) puts them in the grid and the top. A host that does not call game_job gets the same cells made there, in the update. */
static struct { uint16_t slot; int16_t cx, cz; uint8_t g; } fj[FAR_JOB_MAX];
static uint8_t fj_n, fj_made;
int far_job_n(void) { return fj_n; }
static void far_rc(rf_t *rc);
static void far_job_make(void)
{
    rf_t rc;
    far_rc(&rc);
    for (int i = 0; i < fj_n; i++) fj[i].g = far_cell(&rc, fj[i].cx, fj[i].cz, fj[i].slot < FAR_N ? FAR_S : FAR2_S);
    fj_made = 1;
}
static void far_job_make_if(void) { if (fj_n && !fj_made) far_job_make(); }
static void far_plan(int slot)
{
    if (fj_n >= FAR_JOB_MAX) return;
    int sx = slot % FAR_C, sz = slot / FAR_C;
    fj[fj_n].cx = (int16_t)(far_cx0 + (((sx - far_cx0) % FAR_C) + FAR_C) % FAR_C);
    fj[fj_n].cz = (int16_t)(far_cz0 + (((sz - far_cz0) % FAR_C) + FAR_C) % FAR_C);
    fj[fj_n++].slot = (uint16_t)slot;
}
static void far_job_apply(bool inline_ok)
{
    if (!fj_n) return;
    if (!fj_made) { if (!inline_ok) return; far_job_make(); }
    for (int i = 0; i < fj_n; i++) {
        int h = (fj[i].g >> 3) + 19;
        if (fj[i].g != 1 << 3 && h + 1 > far_top) far_top = h + 1;
        if (far_g[fj[i].slot] != fj[i].g) { far_g[fj[i].slot] = fj[i].g; far_ver++; }
    }
    fj_n = 0; fj_made = 0;
}

static void far_rc(rf_t *rc) { for (int i = 0; i < 8; i++) { rc->gx[i] = 0x7fffffff; rc->gz[i] = 0; rc->v[i] = 0; } }

#if LK_FAR2
/* The second grid: the same ring, 4 times as coarse, so 4 times as far for the same bytes. It takes only the job's places the first leaves free. */
int far2_cx0, far2_cz0;
static bool far2_made, far2_busy, far2_full;
static uint16_t far2_cur;
int far2_ready(void) { return far2_full; }
static void far2_step(float px, float pz)
{
    const int nx0 = (ffloor(px) >> 4) - FAR_C / 2, nz0 = (ffloor(pz) >> 4) - FAR_C / 2;    /* (FAR2_S is 16) */
    uint8_t *G = far_g + FAR_N;
    if (!far2_made || nx0 - far2_cx0 >= FAR_C || far2_cx0 - nx0 >= FAR_C || nz0 - far2_cz0 >= FAR_C || far2_cz0 - nz0 >= FAR_C) {
        memset(G, 0, FAR_N);
        far2_cx0 = nx0; far2_cz0 = nz0; far2_made = far2_busy = true; far2_full = false; far_ver++;
    }
    while (far2_cx0 != nx0) {
        const int cx = far2_cx0 < nx0 ? far2_cx0 + FAR_C : far2_cx0 - 1;
        far2_cx0 += far2_cx0 < nx0 ? 1 : -1;
        for (int z = 0; z < FAR_C; z++) G[far_slot(cx, z)] = 0;
        far2_busy = true; far_ver++;
    }
    while (far2_cz0 != nz0) {
        const int cz = far2_cz0 < nz0 ? far2_cz0 + FAR_C : far2_cz0 - 1;
        far2_cz0 += far2_cz0 < nz0 ? 1 : -1;
        for (int x = 0; x < FAR_C; x++) G[far_slot(x, cz)] = 0;
        far2_busy = true; far_ver++;
    }
    if (!far2_busy) return;
    int seen = 0;
    while (fj_n < FAR_PER_FRAME && seen < FAR_N) {
        if (G[far2_cur] == 0) {
            const int sx = far2_cur % FAR_C, sz = far2_cur / FAR_C;
            fj[fj_n].cx = (int16_t)(far2_cx0 + (((sx - far2_cx0) % FAR_C) + FAR_C) % FAR_C);
            fj[fj_n].cz = (int16_t)(far2_cz0 + (((sz - far2_cz0) % FAR_C) + FAR_C) % FAR_C);
            fj[fj_n++].slot = (uint16_t)(FAR_N + far2_cur);
        }
        if (++far2_cur == FAR_N) far2_cur = 0;
        seen++;
    }
    if (seen == FAR_N) { far2_busy = false; far2_full = true; }
}
#endif

void far_reset(void) {
#if LK_FAR2
    far2_made = far2_busy = far2_full = false; far2_cur = 0;
#endif
    render_gov_forget(); fj_n = 0; fj_made = 0; far_ver++; memset(far_g, 0, sizeof far_g); far_made = far_busy = far_full = false; far_top = SEA + 1; far_cur = far_age = 0; }


int far_ready(void) { return far_full || (far_made && !far_busy); }
int far_empty(void) { int n = 0; for (int i = 0; i < FAR_C * FAR_C; i++) n += far_g[i] == 0; for (int i = 0; i < fj_n; i++) if (fj[i].slot < FAR_N) n -= far_g[fj[i].slot] == 0;
    return n; }   /* (the cells the job made and the next update puts in count as made) */

void far_step(float px, float pz, int on)
{
    static bool stale;                                     /* the far view was off: the grid did not follow the player */
    static uint8_t burst, lag;                           /* frames of a faster fill after it comes back on; rows the ring moved while the last was not made yet */
    far_job_apply(true);                                   /* (the cells the last frame's job made) */
    if (!on) { stale = true; fj_n = 0; fj_made = 0; return; }   /* (the governor dropped it: no update cost either) */
    int ncx = ffloor(px) >> 2, ncz = ffloor(pz) >> 2;      /* (FAR_S is 4) */
    int nx0 = ncx - FAR_C / 2, nz0 = ncz - FAR_C / 2;
    if (far_seed != wseed) { far_seed = wseed; far_reset(); }
    if (stale && far_made) {                               /* back on: the ring where the player is, empty, filled 12 cells a frame (66 frames: 48 at once was a 3 M insn frame) */
        stale = false; far_full = false; far_cx0 = nx0; far_cz0 = nz0;
        for (int i = 0; i < FAR_C * FAR_C; i++) far_g[i] = 0;
        far_ver++;
        far_busy = true; burst = 67; lag = 0;
    }
    stale = false;
    if (!far_made || nx0 - far_cx0 >= FAR_C || far_cx0 - nx0 >= FAR_C || nz0 - far_cz0 >= FAR_C || far_cz0 - nz0 >= FAR_C) {   /* a new world or a jump: the ring made again from nothing */
        far_reset();
        far_cx0 = nx0; far_cz0 = nz0; far_made = true;     /* (not all at once: 784 cells in one frame stalled the first frame after an arrival by 100 ms; filled 12 a frame, the fog opens when it is whole) */
        far_busy = true; burst = 67; lag = 0;
    }
    while (far_cx0 != nx0) {                               /* the ring moves a cell column: the slots of the column that came are empty */
        int cx = far_cx0 < nx0 ? far_cx0 + FAR_C : far_cx0 - 1;
        far_cx0 += far_cx0 < nx0 ? 1 : -1;
        for (int z = 0; z < FAR_C; z++) far_g[far_slot(cx, far_cz0 + z)] = 0;
        far_ver++;
        lag += far_busy; far_busy = true;
    }
    while (far_cz0 != nz0) {
        int cz = far_cz0 < nz0 ? far_cz0 + FAR_C : far_cz0 - 1;
        far_cz0 += far_cz0 < nz0 ? 1 : -1;
        for (int x = 0; x < FAR_C; x++) far_g[far_slot(far_cx0 + x, cz)] = 0;
        far_ver++;
        lag += far_busy; far_busy = true;
    }
    if (far_busy) {                                        /* a few cells a frame, nearest the player's row first is not needed: the far edge is fog */
        int n = 0, seen = 0;
        if (burst) burst--;
        while (n < (burst ? FAR_JOB_MAX : lag >= 2 ? 2 * FAR_PER_FRAME : FAR_PER_FRAME) && seen < FAR_C * FAR_C) {
            if (far_g[far_cur] == 0) { far_plan(far_cur); n++; }
            if (++far_cur == FAR_C * FAR_C) far_cur = 0;
            seen++;
        }
        if (seen == FAR_C * FAR_C) { far_busy = false; far_full = true; lag = 0; }       /* (a whole turn of the scan found fewer than the budget: none left) */
    } else {                                               /* nothing new: one cell in eight frames made again (far_age counts frames, 8 to a cell) */
        if ((far_age & 7) == 0) far_plan(far_age >> 3);
        if (++far_age == 8 * FAR_C * FAR_C) far_age = 0;
    }
#if LK_FAR2
    if (!far_busy) far2_step(px, pz);
#endif
}
#else
static void far_job_make_if(void) {}
int far_job_n(void) { return 0; }
#endif

/* Where a new world starts: the first grassy, tree-friendly land along +x (z = 0) with a grown tree's trunk within TREE_NEAR
 * blocks (PLAN 19.8: the first thing to do is to punch a tree, so one stands in view; the player is turned to face it).
 * The search can run in pieces (world_spawn_step: a budget of height_at calls a call), so the frames that make a world can
 * share it. A land with no such tree within SPAWN_TREE_SPAN of its first plain start takes the plain one (no tree asked). */
#define TREE_NEAR   6                                      /* the trunk's distance from the start, blocks (the nearest log is then within 8 of the eye) */
#define TREE_FAR_OK 4                                      /* not nearer than this: the trunk would fill the view (a wall of bark), PLAN 19.8 */
#define TREE_OFF    0.30f                                  /* the player faces this far (17 degrees) to one side of the trunk, the side by the seed: the tree stands on a third of the view, the horizon and sky show */
#define SPAWN_TREE_SPAN 2400                               /* candidates past the first plain one after which the tree is not asked */
#define SPAWN_TREE_COST 40                                 /* cells a candidate's look reads, counted in the budget */
/* Does a cave's tunnel break through the turf of the column (x, z)? gen_column carves tunnels up to the land's top (a way in), after height_at: a start
 * or a trunk over such a mouth stands on a shaft (a start 8 blocks over a pit: a fall, a climb out, no tree to reach). The tunnel test of gen_column at the top block
 * (the caverns lie 8 under the land and never reach it). */
static bool cave_mouth(int x, int z)
{
    int h = height_at(x, z), l1[WH / 8 + 1], l2[WH / 8 + 1];
    if (h <= SEA + 1 || h >= WH - 1) return false;          /* (no cave under the sea's shore: cave_top is h - 4 there) */
    cave_levels(x, z, 51, CAVE_TSH, CAVE_TVS, l1);
    cave_levels(x, z, 52, CAVE_TSH, CAVE_TVS, l2);
    for (int y = h - 1; y <= h; y++) {
        int a = lerp_level(l1, y, CAVE_TVS) - 128, b = lerp_level(l2, y, CAVE_TVS) - 128;
        int tt = CAVE_TTS + (CAVE_TT - CAVE_TTS) * (h - y) / CAVE_TAPER;
        if (a > -tt && a < tt && b > -tt && b < tt) return true;
    }
    return false;
}
static bool walk_clear(int sx, int tx, int tz)             /* the way from the start (sx, 0) to the trunk (tx, tz): its first 2 blocks level or down (no block in front of the feet), then no step over 1 up, none over 3 down */
{
    float dx = (float)(tx - sx), dz = (float)tz, len = sqrtf(dx * dx + dz * dz);
    int prev = height_at(sx, 0), n = (int)len;
    for (int k = 1; k < n; k++) {
        int h = height_at(sx + (int)floorf(0.5f + dx * (float)k / len), (int)floorf(0.5f + dz * (float)k / len));
        if (h - prev > (k <= 2 ? 0 : 1) || prev - h > 3) return false;
        prev = h;
    }
    return true;
}
static float spawn_off(void) { return (wseed & 1) ? TREE_OFF : -TREE_OFF; }
static bool flat_start(int sx)                             /* flat ground within 5 blocks (+-2): a slope or a dune round the start puts blocks in front of the feet and hides the horizon */
{
    int h0 = height_at(sx, 0);
    for (int k = 0; k < 12; k++) {                         /* flat ground: a slope or a dune round the start puts blocks in front of the feet and hides the horizon */
        float a = (float)k * 0.5235988f, r = k & 1 ? 5.0f : 3.0f;
        int h = height_at(sx + (int)floorf(0.5f + r * cosf(a)), (int)floorf(0.5f + r * sinf(a)));
        if (h - h0 > 2 || h0 - h > 2 || cave_mouth(sx + (int)floorf(0.5f + r * cosf(a)), (int)floorf(0.5f + r * sinf(a)))) return false;
    }
    return true;
}
bool world_spawn_tree(int sx, float *yaw)                  /* a grown tree stands 2-6 blocks from the start sx (z = 0) on ground within 3 of it: the way to face it */
{
    int h0 = height_at(sx, 0), bx = 0, bz = 0, bd = 1 << 20;
    for (int cz = fdiv(-TREE_NEAR, TCELL); cz <= fdiv(TREE_NEAR, TCELL); cz++)
        for (int cx = fdiv(sx - TREE_NEAR, TCELL); cx <= fdiv(sx + TREE_NEAR, TCELL); cx++) {
            int tx, tz, g, st, dir;
            if (!tree_in_cell(cx, cz, &tx, &tz, &g, &st, &dir, false, 0, 0, 1) || st == TS_SAPLING || st == TS_SNAG || st == TS_FALLEN) continue;
            tree_t pl;
            if (!tree_plan(cx, cz, &pl) || pl.base < h0 + 3) continue;       /* the crown starts above the eye: the trunk shows under it */
            int dx = tx - sx, d2 = dx * dx + tz * tz;
            if (d2 < TREE_FAR_OK * TREE_FAR_OK || d2 > TREE_NEAR * TREE_NEAR || g - h0 > 3 || h0 - g > 3 || d2 >= bd || !walk_clear(sx, tx, tz) || cave_mouth(tx, tz)) continue;
            bd = d2; bx = tx; bz = tz;
        }
    if (bd == 1 << 20) return false;
    if (yaw) *yaw = atan2f((float)bz, (float)bx - (float)sx) + spawn_off();
    return true;
}

bool spawn_no_wheat;
bool spawn_plain_only;                                     /* (checks) the start of before PLAN 19.8: no tree asked, none planted, no ore placed; set before start_world */

int spawn_land;
bool spawn_unfrozen;

/* The start's ground does not freeze even in its year's coldest week (a snowy land's does): a world made in December is
   then winter only where the player's own land is. Asked (spawn_unfrozen) only of a world begun in the real winter. */
static bool frozen_in_winter(int x)
{
    clim_t c = climate_at(x, 0);
    return c.t - (c.a < 0 ? -c.a : c.a) < T_FREEZE + 2 * DEG;
}
static bool green_near(int x)                              /* grass and trees within a short walk east of a desert's or a snowy start */
{
    for (int d = 8; d <= 96; d += 8) { int z = climate_zone0(x + d, 0); if (z == Z_PLAIN || z == Z_WET) return true; }
    return false;
}

static struct {
    uint32_t seed;                                         /* the world this search is for */
    int sx, d;                                             /* the candidate start, and how far its scan along +x has got (0: not started) */
    int first;                                             /* the first plain candidate (-1: none yet) */
    int relaxed;                                           /* how much of the strict search (flat, a tree near) was given up (0-2) */
    int fail[8];                                           /* per residue of x mod 8: a place the land was seen to end at on a scan along that lattice */
    int best_sx, best_d;                                   /* the start whose scan along +x found the most land before it ended (an archipelago: no start has 160 blocks of it) */
    int land, zone;
    bool unfrozen;                                        /* spawn_land the search is for, and the zone it takes now */
    bool any_ground;                                       /* no unfrozen ground of it in range: take a frozen one */
    bool on, have;                                         /* a search has begun for seed / it is done (sx is the start) */
} sp;

bool world_spawn_step(int budget)
{
    int land = spawn_plain_only ? Z_PLAIN : spawn_land;
    if (sp.have && sp.seed == wseed && sp.land == land && sp.unfrozen == spawn_unfrozen) return true;
    if (!sp.on || sp.seed != wseed || sp.land != land || sp.unfrozen != spawn_unfrozen) {
        sp.unfrozen = spawn_unfrozen;
        sp.land = sp.zone = land; sp.any_ground = false;
        sp.on = true; sp.have = false; sp.seed = wseed; sp.sx = 0; sp.d = 0; sp.first = -1; sp.relaxed = land == Z_DESERT || land == Z_COLD; sp.best_sx = -1; sp.best_d = 0;
        for (int r = 0; r < 8; r++) sp.fail[r] = -1;
    }
    while (budget > 0) {
        if (!sp.d) {
            if (sp.sx >= 4000) {
                if (!spawn_plain_only && sp.first < 0 && (sp.zone != Z_PLAIN || !sp.any_ground)) {   /* none of it: the green fields, then frozen ones */
                    if (sp.zone != Z_PLAIN) sp.zone = Z_PLAIN; else sp.any_ground = true;
                    sp.relaxed = 0; sp.sx = 0; for (int r = 0; r < 8; r++) sp.fail[r] = -1; continue;
                }
                if (spawn_plain_only || sp.relaxed >= 2 || sp.first < 0) break;
                sp.relaxed++; sp.sx = sp.first; for (int r = 0; r < 8; r++) sp.fail[r] = -1; continue;     /* the strict search ran to the end of the range: ease it */
            }
            budget--;
            int h = height_at(sp.sx, 0);
            if (h <= SEA + 2 || h > (sp.zone == Z_COLD ? 44 : 36) || climate_zone0(sp.sx, 0) != sp.zone || sp.fail[sp.sx & 7] >= sp.sx + 8 || (!spawn_plain_only && ((sp.zone != Z_COLD && !sp.any_ground && spawn_unfrozen && frozen_in_winter(sp.sx)) || cave_mouth(sp.sx, 0)))) { sp.sx++; continue; }   /* plains: temperate, open; (an earlier start's scan met the land's end past the points this one would pass: it ends there too) */
            if (sp.zone == Z_DESERT || sp.zone == Z_COLD) { budget -= 12; if (!green_near(sp.sx)) { sp.sx++; continue; } }
            if (sp.first < 0) sp.first = sp.sx;
            if (!spawn_plain_only && sp.relaxed < 2) {      /* 0: flat with a tree near; 1: flat (a tree is planted); 2: any plain one, as before PLAN 19.8 */
                if (sp.sx - sp.first > (sp.relaxed ? 2 * SPAWN_TREE_SPAN : SPAWN_TREE_SPAN)) { sp.relaxed++; sp.sx = sp.first; sp.d = 0; for (int r = 0; r < 8; r++) sp.fail[r] = -1; continue; }
                budget -= SPAWN_TREE_COST;
                if (!flat_start(sp.sx) || (!sp.relaxed && !world_spawn_tree(sp.sx, NULL))) { sp.sx++; continue; }
            }
            sp.d = 8;
        }
        if (sp.d > 160) break;                             /* land for 160 blocks on: a start on a continent */
        budget--;
        if (height_at(sp.sx + sp.d, 0) > SEA + 1 && (sp.zone == Z_DESERT || climate_zone0(sp.sx + sp.d, 0) != Z_DESERT)) { sp.d += 8; continue; }
        if (sp.d > sp.best_d) { sp.best_d = sp.d; sp.best_sx = sp.sx; }
        sp.fail[sp.sx & 7] = sp.sx + sp.d;
        sp.sx++; sp.d = 0;
    }
    if (budget > 0 || sp.d > 160 || sp.sx >= 4000) {
        sp.have = true;
        if (sp.sx >= 4000 && !spawn_plain_only && sp.best_sx >= 0) sp.sx = sp.best_sx;   /* no start has land to the east for 160 blocks (islands): the one with the most, never the open sea at 4000 */
    }
    return sp.have;
}

int world_spawn_x(void)
{
    world_spawn_step(INT32_MAX);
    return sp.sx;
}

void world_spawn(float *x, float *y, float *z)
{
    int sx = world_spawn_x();
    *x = (float)sx + 0.5f; *z = 0.5f; *y = (float)(height_at(sx, 0) + 1);
}

/* A land with no tree near its start (a plain too dry for one, SPAWN_TREE_SPAN candidates searched) gets one planted by the window's arrival:
 * 4 logs and a small crown (3x3 under a plus), up to 2 more leaves where the crown holds an apple (items.c leaf_apple), on the first of a few
 * spots 3-5 blocks off that is grass within 2 of the player's feet. A block-diff: 4 + 8 + 5 + up to 2 edits of 6 B (the save holds them).
 * Returns the edits made (0: none needed, or no good spot); *yaw the way to face. Call after the window holds the start (world_arrive). */
static bool free_b(int b) { return b == AIR || b == SAPLING || b == TORCH || (b >= FLOWER_R && b <= FLOWER_W); }   /* passes sight and the walker */

/* The floor a walker stands on in the column (x, z), looked for from 2 above y0 down to 4 below: the first block with 2 free ones over it (-1: none, or water). */
static int floor_of(int x, int z, int y0)
{
    for (int y = y0 + 2; y >= y0 - 4 && y >= 1; y--) {
        int b = get(x, y, z);
        if (free_b(b)) continue;
        return b != WATER && free_b(get(x, y + 1, z)) && free_b(get(x, y + 2, z)) ? y : -1;
    }
    return -1;
}

/* The way from the player to (tx, tz) over the cells: the first 2 blocks level or down (no block in front of the feet), then no step over 1 up or 3 down, a body's height free. */
static bool path_ok(float px, float pz, int tx, int tz)
{
    int sx = ffloor(px), sz = ffloor(pz), f0 = floor_of(sx, sz, height_at(sx, sz)), prev = f0;
    float dx = (float)tx + 0.5f - px, dz = (float)tz + 0.5f - pz, len = sqrtf(dx * dx + dz * dz);
    if (f0 < 0) return false;
    for (int k = 1; (float)k < len - 0.9f; k++) {
        int f = floor_of(ffloor(px + dx * (float)k / len), ffloor(pz + dz * (float)k / len), prev);
        if (f < 0 || f - prev > (k <= 2 ? 0 : 1) || prev - f > 3) return false;
        prev = f;
    }
    return true;
}

/* Does the eye's ray to the middle of (tx, ty, tz) meet that block first? */
static bool ray_to(float px, float pz, int tx, int ty, int tz)
{
    float ex = px, ey = (float)height_at(ffloor(px), ffloor(pz)) + 2.6f, ez = pz;
    float fx = (float)tx + 0.5f - ex, fy = (float)ty + 0.5f - ey, fz = (float)tz + 0.5f - ez;
    int n = (int)(sqrtf(fx * fx + fy * fy + fz * fz) / 0.08f) + 1;
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n;
        int rx = ffloor(ex + fx * t), ry = ffloor(ey + fy * t), rz = ffloor(ez + fz * t);
        if (rx == tx && ry == ty && rz == tz) return true;
        if (!free_b(get(rx, ry, rz)) && get(rx, ry, rz) != WATER) return false;
    }
    return true;
}

/* A log 3-7 blocks off, seen by the eye, with a clear way to it: the one nearest 5 blocks (*at: its bearing). false: none. */
bool spawn_tree_ok; int spawn_tree_x, spawn_tree_z;        /* the trunk the start faces (checks read it): set by world_spawn_plant */
static bool find_tree(float px, float pz, float *at)
{
    int sx = ffloor(px), sz = ffloor(pz), g = height_at(sx, sz), bx = 0, bz = 0;
    float bd = 1e9f;
    for (int dz = -7; dz <= 7; dz++) for (int dx = -7; dx <= 7; dx++) {
        float fx = (float)(sx + dx) + 0.5f - px, fz = (float)(sz + dz) + 0.5f - pz, dh = sqrtf(fx * fx + fz * fz), sc = fabsf(dh - 5.0f);
        if (dh < 3.0f || dh > 7.0f || sc >= bd) continue;
        for (int y = g - 1; y < g + 4; y++) {
            int b = get(sx + dx, y, sz + dz);
            if (b != LOG || !ray_to(px, pz, sx + dx, y, sz + dz) || !path_ok(px, pz, sx + dx, sz + dz)) continue;
            bd = sc; bx = sx + dx; bz = sz + dz;
            break;
        }
    }
    if (bd > 1e8f) return false;
    *at = atan2f((float)bz + 0.5f - pz, (float)bx + 0.5f - px);
    spawn_tree_ok = true; spawn_tree_x = bx; spawn_tree_z = bz;
    return true;
}

int world_spawn_plant(float px, float pz, float *yaw)
{
    int sx = ffloor(px), sz = ffloor(pz), n = 0;
    float at = 0;
    spawn_tree_ok = false;
    if (find_tree(px, pz, &at)) { if (yaw) *yaw = at + spawn_off(); return 0; }
    for (int k = 0; k < 36; k++) {                         /* 12 bearings at 4.5, 5.5 and 4 blocks (the trunk is then 4-6 off) */
        static const float rr[3] = {4.5f, 5.5f, 4.0f};
        float ang = (float)(k % 12) * 0.5235988f;
        int x = sx + (int)floorf(0.5f + rr[k / 12] * cosf(ang)), z = sz + (int)floorf(0.5f + rr[k / 12] * sinf(ang)), g = floor_of(x, z, height_at(sx, sz));
        if (g < 2 || g + 8 >= WH || !path_ok(px, pz, x, z)) continue;
        int gb = get(x, g, z);
        if (gb != GRASS && gb != DIRT && gb != SAND && gb != SNOW) continue;
        g++;                                               /* the first free cell over it */
        bool free_ = true;
        for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) for (int y = g; y < g + 6; y++) free_ = free_ && (free_b(get(x + dx, y, z + dz)) || get(x + dx, y, z + dz) == LEAVES);
        if (!free_ || !ray_to(px, pz, x, g, z)) continue;
        for (int y = g; y < g + 4; y++) n += set_block(x, y, z, LOG);
        for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) if (dx || dz) n += set_block(x + dx, g + 3, z + dz, LEAVES);
        n += set_block(x, g + 4, z, LEAVES) + set_block(x + 1, g + 4, z, LEAVES) + set_block(x - 1, g + 4, z, LEAVES) + set_block(x, g + 4, z + 1, LEAVES) + set_block(x, g + 4, z - 1, LEAVES);
        if (yaw) *yaw = atan2f((float)z + 0.5f - pz, (float)x + 0.5f - px) + spawn_off();
        spawn_tree_ok = true; spawn_tree_x = x; spawn_tree_z = z;
        return n;
    }
    /* no room for a new tree: cut a sight line through the leaves to the nearest log within 8 (an edit per leaf, 6 B each in the save) */
    int bx = 0, by = 0, bz = 0; float bd = 1e9f, ey = (float)height_at(sx, sz) + 2.6f;
    for (int dz = -8; dz <= 8; dz++) for (int dx = -8; dx <= 8; dx++)
        for (int y = height_at(sx, sz) - 4; y < height_at(sx, sz) + 10 && y < WH; y++) {
            if (get(sx + dx, y, sz + dz) != LOG) continue;
            float fx = (float)(sx + dx) + 0.5f - px, fy = (float)y + 0.5f - ey, fz = (float)(sz + dz) + 0.5f - pz, d = sqrtf(fx * fx + fy * fy + fz * fz);
            if (d < bd && d <= 8.0f) { bd = d; bx = sx + dx; by = y; bz = sz + dz; }
        }
    if (bd < 1e8f) {
        float fx = (float)bx + 0.5f - px, fy = (float)by + 0.5f - ey, fz = (float)bz + 0.5f - pz;
        int steps = (int)(bd / 0.08f) + 1, cut = 0;
        for (int i = 1; i <= steps; i++) {
            float t = (float)i / (float)steps;
            int rx = ffloor(px + fx * t), ry = ffloor(ey + fy * t), rz = ffloor(pz + fz * t), rb = get(rx, ry, rz);
            if (rx == bx && ry == by && rz == bz) break;
            if (rb == LEAVES) { cut += set_block(rx, ry, rz, AIR); }
            else if (!free_b(rb) && rb != WATER) return n + cut;   /* a wall: leave it */
        }
        if (yaw) *yaw = atan2f(fz, fx) + spawn_off();
        spawn_tree_ok = true; spawn_tree_x = bx; spawn_tree_z = bz;
        n += cut;
    }
    return n;
}

/* Stone and coal a walker can reach in the open (PLAN 19.8): a face with an air neighbour that has the sky above it (no cave pocket) and sits within 3
 * blocks up or down of the start's feet (fy). The start guarantees a stone outcrop of 6-16 blocks with coal in it: if the land has none sky-open, a small
 * bank breaks through the turf (8 edits, 6 B each in the save). Returns the edits made. Call after the window holds the start. */
bool world_sky_face(int x, int y, int z, int fy)
{
    static const int8_t n[5][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,0,1},{0,0,-1}};
    for (int i = 0; i < 5; i++) {
        int nx = x + n[i][0], ny = y + n[i][1], nz = z + n[i][2];
        if (get(nx, ny, nz) == AIR && ny >= colh_at(nx, nz) && ny >= fy - 3 && ny <= fy + 3) return true;
    }
    return false;
}
static int outcrop(float px, float pz, float yaw, int gy)             /* a bank of stone with two coal ores, 8-14 blocks off, in the start view, on turf within 3 of the feet; its edits, 0 if no room */
{
    int sx = ffloor(px), sz = ffloor(pz);
    static const float off[13] = {0.0f, 0.1f, -0.1f, 0.2f, -0.2f, 0.3f, -0.3f, 0.4f, -0.4f, 0.15f, -0.15f, 0.25f, -0.25f};
    for (int pass = 0; pass < 2; pass++) for (int r = pass ? 6 : 8; r <= (pass ? 16 : 15); r++) for (int k = 0; k < (pass ? 24 : 13); k++) {   /* in the view first, else any way round */
        float ang = pass ? (float)k * 0.2617994f + 0.1f : yaw + off[k];
        int x = sx + (int)floorf(0.5f + (float)r * cosf(ang)), z = sz + (int)floorf(0.5f + (float)r * sinf(ang));
        if (!in_window(x - 1, z - 1) || !in_window(x + 1, z + 1)) continue;
        int g = floor_of(x, z, height_at(x, z));
        if (g < 2 || g + 6 >= WH || g < gy - 3 || g > gy + 3) continue;
        int gb = get(x, g, z);
        if (gb != GRASS && gb != DIRT && gb != SAND && gb != SNOW) continue;
        bool ok = true; int nl = 0;                        /* the sky must reach the bank: a few leaves over it may go (an edit each), a trunk may not */
        for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
            int yy = floor_of(x + dx, z + dz, height_at(x + dx, z + dz));
            ok = ok && yy >= g - 1 && yy <= g + 1;
            for (int y = g + 1; y < WH; y++) { int b = get(x + dx, y, z + dz); if (b == LEAVES) nl++; else ok = ok && free_b(b); }
        }
        if (!ok || nl > 6) continue;
        if (nl == 0 && !ray_to(px, pz, x, g + 2, z)) continue;
        int n = 0;
        for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) for (int y = g + 1; y < WH; y++) if (get(x + dx, y, z + dz) == LEAVES) n += set_block(x + dx, y, z + dz, AIR);
        n += set_block(x, g + 1, z, STONE) + set_block(x, g + 2, z, COAL_ORE);                     /* the middle: stone with coal on top */
        n += set_block(x + 1, g + 1, z, STONE) + set_block(x - 1, g + 1, z, STONE);
        n += set_block(x + 1, g + 2, z, STONE) + set_block(x - 1, g + 2, z, STONE);
        n += set_block(x, g + 1, z - 1, STONE) + set_block(x, g + 1, z + 1, COAL_ORE);
        return n;
    }
    return 0;
}
static float wrapa(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
int world_spawn_coal(float px, float pz, float yaw)
{
    int sx = ffloor(px), sz = ffloor(pz), gy = height_at(sx, sz), bx = 0, by = 0, bz = 0, fy = gy + 1;
    float ey = (float)gy + 2.6f, bd = 1e9f;
    bool coal = false, stone = false;
    for (int dz = -24; dz <= 24; dz++) for (int dx = -24; dx <= 24; dx++) {
        int x = sx + dx, z = sz + dz;
        if (!in_window(x, z)) continue;
        for (int y = gy - 16 > 1 ? gy - 16 : 1; y < gy + 16 && y < WH; y++) {
            int b = get(x, y, z);
            if (b != COAL_ORE && b != STONE) continue;
            float fx = (float)x + 0.5f - px, fy2 = (float)y + 0.5f - ey, fz = (float)z + 0.5f - pz, d = sqrtf(fx * fx + fy2 * fy2 + fz * fz);
            if (d > 24.0f || !world_sky_face(x, y, z, fy) || (dx * dx + dz * dz > 2 && fabsf(wrapa(atan2f(fz, fx) - yaw)) > 0.6f) || !ray_to(px, pz, x, y, z)) continue;   /* in the view's middle */
            if (b == COAL_ORE) { coal = true; continue; }
            if (d >= 6.0f && d <= 16.0f) stone = true;
            if (d >= 6.0f && d <= 22.0f && d < bd) { bd = d; bx = x; by = y; bz = z; }
            }
    }
    int n = 0;
    if (!stone) n += outcrop(px, pz, yaw, gy);                    /* no stone in the open at 6-16: raise a bank (its coal counts below) */
    if (n) return n;
    if (!coal && bd < 1e8f) n += set_block(bx, by, bz, COAL_ORE);   /* stone but no coal in the open: the nearest stone face is ore */
    return n;
}

float world_spawn_yaw(void)                                /* where a new world's player looks: at the tree (else along +x) */
{
    float yaw = 0;
    return !spawn_plain_only && world_spawn_tree(world_spawn_x(), &yaw) ? yaw : 0;
}

/* ---------- edits (what a save file holds) ---------- */

static unsigned ebucket_of(int x, int z) { return hash4(x, 0, z, 41) & (EDIT_BUCKETS - 1); }

/* The chunks edits are in: open addressing by the chunk's place; a chunk no edit holds
 * (ecn 0) keeps its place for the probes after it and is taken again by the next new one. */
#define CH_NEVER INT16_MIN                 /* edit_cx of a slot never used: a probe stops here */
int16_t edit_cx[EDIT_CHUNKS], edit_cz[EDIT_CHUNKS];
static uint16_t ecn[EDIT_CHUNKS];          /* edits in each chunk */
static bool ech_ready;

void edit_chunks_free(void)
{
    if (!ech_ready) { for (int i = 0; i < EDIT_CHUNKS; i++) edit_cx[i] = CH_NEVER; ech_ready = true; }
    memset(ecn, 0, sizeof ecn);
}

bool edit_pack(edit_t *e, int x, int y, int z, int b)
{
    if (!ech_ready) edit_chunks_free();
    int cx = (x - (x & 15)) / 16, cz = (z - (z & 15)) / 16, free_ = -1;
    unsigned h = hash4(cx, 0, cz, 43);
    for (int n = 0; n < EDIT_CHUNKS; n++) {
        int i = (int)((h + (unsigned)n) % (EDIT_CHUNKS));
        if (edit_cx[i] == cx && edit_cz[i] == cz) { free_ = i; break; }
        if (edit_cx[i] == CH_NEVER) { if (free_ < 0) free_ = i; break; }
        if (!ecn[i] && free_ < 0) free_ = i;
    }
    if (free_ < 0) return false;
    edit_cx[free_] = (int16_t)cx; edit_cz[free_] = (int16_t)cz; ecn[free_]++;
    *e = (edit_t){0, (uint8_t)b, (uint8_t)((x & 15) << 4 | (z & 15)), (uint16_t)y, (uint16_t)free_};
    return true;
}

static int  nwater;                        /* edits holding water: flowing, or a source */
static bool wet_edit(int b) { return b == WATER || b > WFLOW; }

/* ---- The changes of the world live on flash, a region (32 x 32 columns) at a time (PLAN 19.9 step 12b). The table below is a cache of
 * the regions the window touches, plus every change not saved yet. A change in the table is "dirty" (edirty: the flash lacks it or holds
 * another value) or clean (the flash holds exactly it: it may be forgotten any time). esaved: the flash holds a change for this cell.
 * A change forgotten from the table is never lost: it is on flash, and its region is read again when a column of it is made. */
static uint8_t  esaved[(LK_EDIT_CAP + 7) / 8];
static inline bool bit_get(const uint8_t *a, int i) { return a[i >> 3] >> (i & 7) & 1; }
static inline void bit_put(uint8_t *a, int i, bool v) { if (v) a[i >> 3] |= (uint8_t)(1u << (i & 7)); else a[i >> 3] &= (uint8_t)~(1u << (i & 7)); }

#define DIRTY_MAX (LK_EDIT_CAP / 4)       /* unsaved changes at most: a region save needs its changes, the flash's list and the merge in what is free (2 x (dirty + flash's) <= free), so over a quarter of the table dirty could not be written */
#define PLAIN_MAX (LK_EDIT_CAP - DIRTY_MAX - 128)
/* A change the table must hold while its region is loaded: the game reads its edit (a door's state, a torch's wall, flowing water, a tired field, a grave) or scans for it
 * (lights, crops, saplings, water). A plain block of a wall or a floor is not: the voxel window holds it, and the flash. */
bool edit_keep(int b)
{
    return b > WFARM || (b < NBLOCK && ((bflag[b] & F_LIGHT) || b == WATER || b == CROP0 || b == CROP1 || b == CROP2 || b == SAPLING || b == GRAVE || b == DOOR));
}

static int ew;                             /* the slot whose regions on flash are this world's (0: none yet: a new world's first save binds it) */
#define RL_N 16
static struct { int16_t rx, rz; bool ovf; uint8_t built[256]; } rload[RL_N];   /* regions whose changes are in the table (or were read: what the flash holds is there); ovf: the table holds only some of its plain ones, the columns read the rest from flash as they are made (a city: PLAN 19.9 step 12d) */
static int nrload;
#define LK_TOMBS 128
static struct { int32_t x, z; uint8_t y; } tomb[LK_TOMBS];   /* a change forgotten whose cell the flash still holds: the region's next save removes it */
static int ntomb;
uint32_t region_saves;                     /* regions written since start (a trail kind, TK_REGION, and the checks count them) */
bool edits_nostore;                        /* the last region save was refused (flash full): changes stay in the table */

/* Every change to an edit goes through here or edit_changed: the next save writes what changed. */
uint32_t edits_changes;                                /* every change to the table since start: the autosave sees the world move (lightkeep.c autosave_tick) */
void edit_changed(const edit_t *e)
{
    int i = (int)(e - edits); bit_put(edirty, i, true); edits_changes++;
#ifdef LK_COOP
    if (coop_mode() == COOP_GUEST) bit_put(edirty, i, false);   /* the host holds it: this copy may be forgotten and asked for again */
    coop_change(edit_x(e), e->y, edit_z(e), e->b);
#endif
}
bool edit_dirty(int i) { return bit_get(edirty, i); }

#define RS_CHUNK 64
static int shed_plain(void);
static void stream_end(void);
static bool tombed(int x, int y, int z);
static bool edit_new(int x, int y, int z, int b, bool dirty, bool onflash)
{
    if (nedits >= LK_EDIT_CAP || !edit_pack(&edits[nedits], x, y, z, b)) return false;
    nwater += wet_edit(b);
    edits[nedits].next = ebucket[ebucket_of(x, z)];
    bit_put(edirty, nedits, false);
    bit_put(esaved, nedits, onflash);
    if (dirty) edit_changed(&edits[nedits]);
    ebucket[ebucket_of(x, z)] = (uint16_t)++nedits;
    return true;
}

/* Forget edit i (the last edit moves into its place, with its flags). */
static void edit_unlink(int i)
{
    edit_t *e = &edits[i];
    int last = nedits - 1;
    edit_gen++;
    nwater -= wet_edit(e->b);
    ecn[e->ch]--;
    uint16_t *p = &ebucket[ebucket_of(edit_x(e), edit_z(e))];
    while (*p != i + 1) p = &edits[*p - 1].next;
    *p = e->next;
    if (i != last) {
        edits[i] = edits[last];
        bit_put(edirty, i, bit_get(edirty, last));
        bit_put(esaved, i, bit_get(esaved, last));
        p = &ebucket[ebucket_of(edit_x(&edits[i]), edit_z(&edits[i]))];
        while (*p != last + 1) p = &edits[*p - 1].next;
        *p = (uint16_t)(i + 1);
    }
    bit_put(edirty, last, false);
    bit_put(esaved, last, false);
    nedits = last;
}

static bool region_loaded(int rx, int rz)
{
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return true;
    return false;
}
bool edits_region_loaded(int rx, int rz) { return region_loaded(rx, rz); }
static bool built_ovf(int x, int z)         /* an ovf region's plain blocks are not in the table: one bit a column says one was built there (the terrain's rules read it) */
{
    int rx = x >> 5, rz = z >> 5, bit = (z & 31) * 32 + (x & 31);
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return rload[i].ovf && (rload[i].built[bit >> 3] >> (bit & 7) & 1);
    return false;
}
static bool region_ovf(int rx, int rz)
{
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return rload[i].ovf;
    return false;
}
static void built_mark(int x, int z, int b)   /* a plain change of the column is on the flash only: any (touched), a non-air one (built) */
{
    int rx = x >> 5, rz = z >> 5, bit = (z & 31) * 32 + (x & 31);
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) {
        rload[i].built[128 + (bit >> 3)] |= (uint8_t)(1u << (bit & 7));
        if (b != AIR) rload[i].built[bit >> 3] |= (uint8_t)(1u << (bit & 7));
    }
}
bool edits_touched_ovf(int x, int z)      /* (cover_column) a plain change of the column is held on the flash only */
{
    int rx = x >> 5, rz = z >> 5, bit = (z & 31) * 32 + (x & 31);
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return rload[i].ovf && (rload[i].built[128 + (bit >> 3)] >> (bit & 7) & 1);
    return false;
}
static bool region_near_window(int rx, int rz)        /* touches the window, grown by a column */
{
    return rx * 32 < ox + WIN + 1 && rx * 32 + 32 > ox - 1 && rz * 32 < oz + WIN + 1 && rz * 32 + 32 > oz - 1;
}

/* Memory back from the table: the regions away from the window are unloaded and their clean changes forgotten (all = every clean one, window's too: the
 * caller reads the window's regions again). Returns how many were forgotten. */
static int evict_clean(int keep_rx, int keep_rz, bool all)
{
    int w = 0, freed = 0;
    for (int i = 0; i < nrload; i++)
        if (!all && ((rload[i].rx == keep_rx && rload[i].rz == keep_rz) || region_near_window(rload[i].rx, rload[i].rz))) rload[w++] = rload[i];
    nrload = w;
    for (int i = nedits - 1; i >= 0; i--) {
        if (edit_dirty(i) || region_loaded(edit_x(&edits[i]) >> 5, edit_z(&edits[i]) >> 5)) continue;
        edit_unlink(i);
        freed++;
    }
    return freed;
}

bool edits_dirty_any(void)
{
    if (ntomb) return true;
    for (size_t i = 0; i < sizeof edirty; i++) if (edirty[i]) return true;
    return false;
}
int edits_dirty_regions(int cap)           /* regions with changes the flash lacks (each one is one autosave second), counted up to cap */
{
    int rs[32], n = 0;
    if (cap > 32) cap = 32;
    for (int i = 0; i < nedits + ntomb && n < cap; i++) {
        int r;
        if (i < nedits) { if (!edit_dirty(i)) continue; r = ((edit_x(&edits[i]) >> 5) & 0xffff) << 16 | ((edit_z(&edits[i]) >> 5) & 0xffff); }
        else r = ((tomb[i - nedits].x >> 5) & 0xffff) << 16 | ((tomb[i - nedits].z >> 5) & 0xffff);
        int k = 0;
        while (k < n && rs[k] != r) k++;
        if (k == n) rs[n++] = r;
    }
    return n;
}
int edits_unsaved(void)                    /* changes (and forgotten cells) the flash lacks */
{
    int n = ntomb;
    for (size_t i = 0; i < sizeof edirty; i++) n += __builtin_popcount(edirty[i]);
    return n;
}
/* Room for more: a bound world sends a region to flash; a world never saved yet (it owns no slot's regions) is saved whole once, which binds it. -1: the flash refused. */
static int dirty_max(void) { return ew || cur_slot > 0 ? DIRTY_MAX : LK_EDIT_CAP; }   /* (a world with no slot, the daily one, cannot save: its changes stay in the table) */
static int edits_room(int max)
{
    if (!ew) return cur_slot > 0 && save_world(cur_slot) && ew ? 0 : -1;
    return edits_flush(max);
}
bool edits_pressure(void) { return edits_unsaved() >= DIRTY_MAX / 2; }   /* the buffer is half of its dirty limit: save sooner */

static bool edit_set(int x, int y, int z, int b)
{
    unsigned k = ebucket_of(x, z);
    for (int i = ebucket[k]; i; i = edits[i - 1].next) {
        edit_t *e = &edits[i - 1];
        if (edit_x(e) == x && edit_z(e) == z && e->y == y) {
            nwater += wet_edit(b) - wet_edit(e->b);
            if (e->b != b) { e->b = (uint8_t)b; edit_changed(e); }
            return true;
        }
    }
    if (edits_unsaved() >= dirty_max() && edits_room(1) < 0) return false;   /* (too many unsaved: one region goes to flash now, a slow frame; if the flash refuses, the change is not made) */
    bool fl = region_ovf(x >> 5, z >> 5);           /* (an ovf region's flash may hold this cell: a later forget must tomb it) */
    if (!edit_new(x, y, z, b, true, fl)) {      /* the buffer is full: the clean changes go first; else the flash must take the dirty ones */
        if ((!evict_clean(x >> 5, z >> 5, false) || !edit_new(x, y, z, b, true, fl)) && (!shed_plain() || !edit_new(x, y, z, b, true, true))) return false;
    }
    return true;
}

bool edits_have(int x, int y, int z)       /* the cell has a change: in the table, or (a region the table holds in part) on the flash */
{
    if (edit_find(x, y, z)) return true;
    int target = (z & 31) * 32 + (x & 31);
    if (!ew || !region_ovf(x >> 5, z >> 5) || !svc_region_open_at(ew, x >> 5, z >> 5, target)) return false;
    MNOTE(MN_FLASH, 1);
    stream_end();
    svc_change_t c[RS_CHUNK];
    for (int n; (n = svc_region_next(c, RS_CHUNK)) > 0;)
        for (int j = 0; j < n; j++) {
            if (c[j].xz == target && c[j].y == y) return !tombed(x, y, z);
            if (c[j].xz > target) return false;
        }
    return false;
}

edit_t *edit_find(int x, int y, int z)
{
    for (int i = ebucket[ebucket_of(x, z)]; i; i = edits[i - 1].next)
        if (edit_x(&edits[i - 1]) == x && edit_z(&edits[i - 1]) == z && edits[i - 1].y == y) return &edits[i - 1];
    return 0;
}

/* Forget an edit (the cell is as generated again): if the flash holds it, the region's next save removes it. */
static void edit_drop(edit_t *e)
{
    int i = (int)(e - edits);
    if (bit_get(esaved, i)) {
        if (ntomb == LK_TOMBS) { memmove(tomb, tomb + 1, sizeof tomb - sizeof tomb[0]); ntomb--; }   /* (full: the oldest is let go) */
        tomb[ntomb].x = edit_x(e); tomb[ntomb].z = edit_z(e); tomb[ntomb].y = e->y; ntomb++;
    }
    edits_changes++;
    edit_unlink(i);
}

static bool tombed(int x, int y, int z)
{
    for (int i = 0; i < ntomb; i++) if (tomb[i].x == x && tomb[i].z == z && tomb[i].y == y) return true;
    return false;
}

/* The columns of a region the table does not hold whole (ovf) read the flash as they are made: a cursor on the region's list, forward only (a batch of
 * columns comes in order of xz, so one pass serves it; an earlier column or another region opens the list again). Dropped at every update's start and
 * wherever the flash's reader or a region's chain changes. */
static int blk_kept(int b) { return b == RETIRED_LIGHT || b == RETIRED_GOLDLIGHT || b == RETIRED_LIT ? STONE : b == RETIRED_BEACON ? AIR : b; }
static struct { bool on; int16_t rx, rz; int pass, bi, bn; bool eof; svc_change_t b[RS_CHUNK]; } sc;
static void stream_end(void) { sc.on = false; }
static bool stream_apply(int rx, int rz, int x, int z, int col)   /* the flash's changes of one column into the window; true: one is flowing water */
{
    int target = (z & 31) * 32 + (x & 31);
    bool flow = false;
    if (!sc.on || sc.rx != rx || sc.rz != rz || target <= sc.pass) {   /* (the same column again: its changes were passed) */
        MNOTE(MN_FLASH, 1);
        sc.on = svc_region_open_at(ew, rx, rz, target); sc.rx = (int16_t)rx; sc.rz = (int16_t)rz; sc.bi = sc.bn = 0; sc.pass = -1; sc.eof = !sc.on;
        if (!sc.on) return false;
    }
    sc.pass = target;
    for (;;) {
        if (sc.bi >= sc.bn) {
            if (sc.eof) break;
            sc.bn = svc_region_next(sc.b, RS_CHUNK); sc.bi = 0;
            if (sc.bn <= 0) { sc.bn = 0; sc.eof = true; break; }
        }
        const svc_change_t *c = &sc.b[sc.bi];
        if (c->xz > target) break;
        sc.bi++;
        if (c->xz < target || c->y >= WH || tombed(x, c->y, z)) continue;
        int b = blk_kept(c->block);
        if (!vox_set(col, c->y, cell_of(edit_block(b)))) edits_unshown++;   /* (a full slab pool: not shown) */
        flow |= b > WFLOW;
    }
    return flow;
}

/* The table is full of clean changes and a change needs room: every clean plain block of the loaded regions goes (they read the flash from now on). */
static int shed_plain(void)
{
    int freed = 0;
    for (int i = 0; i < nrload; i++) rload[i].ovf = true;
    for (int i = nedits - 1; i >= 0; i--) {
        if (edit_dirty(i) || edit_keep(edits[i].b) || !region_loaded(edit_x(&edits[i]) >> 5, edit_z(&edits[i]) >> 5)) continue;
        built_mark(edit_x(&edits[i]), edit_z(&edits[i]), edits[i].b);
        edit_unlink(i);
        freed++;
    }
    return freed;
}

/* A region's changes come off the flash a chunk at a time and go into the table as clean edits: the region may hold more than the table has room
 * for (then the clean ones of regions away from the window go first; if it is still too much, the rest stay on flash: edits_short). */
uint32_t edits_short;                      /* changes on flash that did not fit the table (the world shows fewer than it has: PLAN 19.9, LIMIT in DESIGN.md) */

static void region_load(int rx, int rz)
{
    MNOTE(MN_RGN, 1);
    stream_end();
    if (nrload == RL_N) { memmove(rload, rload + 1, sizeof rload - sizeof rload[0]); nrload--; }
    rload[nrload].rx = (int16_t)rx; rload[nrload].rz = (int16_t)rz; rload[nrload].ovf = false; memset(rload[nrload].built, 0, sizeof rload[nrload].built); nrload++;
#ifdef LK_COOP
    coop_want_region(rx, rz);
#endif
    if (!ew || !svc_region_open(ew, rx, rz)) return;
    svc_change_t s[RS_CHUNK];
    bool ovf = false;
    uint32_t short0 = edits_short;
    for (int n; (n = svc_region_next(s, RS_CHUNK)) > 0;)
        for (int j = 0; j < n; j++) {
            int x = rx * 32 + (s[j].xz & 31), z = rz * 32 + (s[j].xz >> 5), b = blk_kept(s[j].block);
            if (!edit_keep(b) && nedits >= PLAIN_MAX) { ovf = true; built_mark(x, z, b); continue; }       /* (a plain block past the table's share: its column reads it from the flash) */
            if (edit_find(x, s[j].y, z) || tombed(x, s[j].y, z)) continue;     /* (the table's is newer) */
            if (!edit_new(x, s[j].y, z, b, false, true) &&
                ((!evict_clean(rx, rz, false) || !edit_new(x, s[j].y, z, b, false, true)) &&
                 (!shed_plain() || !edit_new(x, s[j].y, z, b, false, true)))) edits_short++;
        }
    if (ovf || edits_short != short0) for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) rload[i].ovf = true;
}

static bool region_need(int x, int z)          /* the region of a column is loaded; true: its columns also read the flash (ovf) */
{
    int rx = x >> 5, rz = z >> 5;
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return rload[i].ovf;
    region_load(rx, rz);
    for (int i = 0; i < nrload; i++) if (rload[i].rx == rx && rload[i].rz == rz) return rload[i].ovf;
    return false;
}

/* The board's C library has no qsort: a shell sort (in place, no recursion, no memory) with the same comparator. */
static void sort_in_place(void *base, size_t n, size_t w, int (*cmp)(const void *, const void *))
{
    uint8_t *b = base, tmp[16];
    for (size_t gap = n / 2; gap; gap = gap == 2 ? 1 : gap * 5 / 11)
        for (size_t i = gap; i < n; i++) {
            memcpy(tmp, b + i * w, w);
            size_t j = i;
            for (; j >= gap && cmp(b + (j - gap) * w, tmp) > 0; j -= gap) memcpy(b + j * w, b + (j - gap) * w, w);
            memcpy(b + j * w, tmp, w);
        }
}

static int chg_cmp(const void *a, const void *b)
{
    const svc_change_t *p = a, *q = b;
    uint32_t kp = (uint32_t)p->xz << 8 | p->y, kq = (uint32_t)q->xz << 8 | q->y;
    return kp < kq ? -1 : kp > kq;
}

/* Save one step of a region: ONE part, one flash sector, for the columns lo..hw-1 (a piece of the region the store holds: svc_region_span; a small
 * neighbour or a gap beside it is taken too, up to RS_ABSORB bytes). What the flash holds there, with the table's dirty changes over it, minus the
 * forgotten cells, is merged a column at a time into the part (the room in RAM is the dirty changes of the range, a chunk and one column, whatever
 * the region's size). A column that does not fit ends the part (hw = its column): the dirty changes from there on stay dirty, the next step takes
 * them. Whatever the region's size, a step writes one sector, so a save never costs a frame more than one sector write. 0 = written, -1 = not. */
#define RS_ABSORB 2400                     /* bytes of stored changes: a part is joined with a neighbour while both are under this (a sector holds 3,840) */
#define RS_COL 128                         /* the most changes of one column (WH) */
static bool in_region_cols(int x, int z, int rx, int rz, int lo, int hi)
{
    int xz = (z & 31) * 32 + (x & 31);
    return x >> 5 == rx && z >> 5 == rz && xz >= lo && xz < hi;
}
static int region_save(int rx, int rz)
{
    stream_end();
    for (int attempt = 0; attempt < 3; attempt++) {
        int x0 = 1024;                                                   /* the first column with something to save */
        for (int i = 0; i < nedits; i++)
            if (edit_dirty(i) && edit_x(&edits[i]) >> 5 == rx && edit_z(&edits[i]) >> 5 == rz) {
                int xz = (edit_z(&edits[i]) & 31) * 32 + (edit_x(&edits[i]) & 31);
                if (xz < x0) x0 = xz;
            }
        for (int i = 0; i < ntomb; i++)
            if (tomb[i].x >> 5 == rx && tomb[i].z >> 5 == rz) {
                int xz = (tomb[i].z & 31) * 32 + (tomb[i].x & 31);
                if (xz < x0) x0 = xz;
            }
        if (x0 == 1024) return 0;
        int lo = 0, hi = 1024, by = 0;
        if (!svc_region_span(ew, rx, rz, x0, &lo, &hi, &by)) { edits_nostore = true; return -1; }
        while (hi < 1024 && by < RS_ABSORB) {
            int l2, h2, b2;
            if (!svc_region_span(ew, rx, rz, hi, &l2, &h2, &b2) || l2 != hi || by + b2 > RS_ABSORB) break;
            hi = h2; by += b2;
        }
        int nd = 0, nt = 0;
        for (int i = 0; i < nedits; i++) nd += edit_dirty(i) && in_region_cols(edit_x(&edits[i]), edit_z(&edits[i]), rx, rz, lo, hi);
        for (int i = 0; i < ntomb; i++) nt += in_region_cols(tomb[i].x, tomb[i].z, rx, rz, lo, hi);
        if ((LK_EDIT_CAP - nedits) * (int)sizeof(edit_t) < (nd + RS_CHUNK + RS_COL) * (int)sizeof(svc_change_t)) {
            if (!evict_clean(rx, rz, attempt >= 1) && attempt >= 1) return -1;   /* (1st: the far regions; then every clean change, the window's too: the caller reads them back) */
            continue;
        }
        svc_change_t *D = (svc_change_t *)&edits[nedits], *Ob = D + nd, *W = Ob + RS_CHUNK;
        int k = 0;
        for (int i = 0; i < nedits; i++) {
            const edit_t *e = &edits[i];
            if (edit_dirty(i) && in_region_cols(edit_x(e), edit_z(e), rx, rz, lo, hi))
                D[k++] = (svc_change_t){(uint16_t)((edit_z(e) & 31) * 32 + (edit_x(e) & 31)), e->y, e->b};
        }
        sort_in_place(D, (size_t)nd, sizeof *D, chg_cmp);
        bool have = svc_region_open_at(ew, rx, rz, lo);
        if (!svc_region_part_begin(ew, rx, rz, lo)) { edits_nostore = true; return -1; }
        int no = 0, oi = 0, j = 0, nc = 0, cx = 0, nm = 0, hw = hi;
        for (;;) {
            while (have && oi >= no) { no = svc_region_next(Ob, RS_CHUNK); oi = 0; if (no <= 0) { have = false; no = 0; } }
            if (have && Ob[oi].xz < lo) { oi++; continue; }              /* (a store that reads whole pieces) */
            if (have && Ob[oi].xz >= hi) { have = false; no = 0; }       /* (the next piece's columns) */
            if (have && nt && tombed(rx * 32 + (Ob[oi].xz & 31), Ob[oi].y, rz * 32 + (Ob[oi].xz >> 5))) { oi++; continue; }
            if (!have && j >= nd) break;
            svc_change_t t;
            if (!have) t = D[j++];
            else if (j >= nd) t = Ob[oi++];
            else {
                int c = chg_cmp(&Ob[oi], &D[j]);
                if (c < 0) t = Ob[oi++];
                else { if (c == 0) oi++; t = D[j++]; }
            }
            nm++;
            if (nc && t.xz != cx) {                                      /* a column is whole: the store takes it or it ends the part */
                int r = svc_region_part_put(W, nc);
                if (r < 0) { edits_nostore = true; return -1; }
                nc = 0;
                if (r == 0) { hw = cx; break; }
            }
            W[nc++] = t; cx = t.xz;
        }
        if (nc && hw == hi) {
            int r = svc_region_part_put(W, nc);
            if (r < 0) { edits_nostore = true; return -1; }
            if (r == 0) hw = cx;
        }
        if (hw <= lo) { svc_region_abort(); edits_nostore = true; return -1; }
        if (!svc_region_part_commit(hw)) { edits_nostore = true; return -1; }
        edits_nostore = false;
        for (int q = 0; q < nedits; q++)
            if (edit_dirty(q) && in_region_cols(edit_x(&edits[q]), edit_z(&edits[q]), rx, rz, lo, hw)) { bit_put(edirty, q, false); bit_put(esaved, q, true); }
        int w = 0;
        for (int q = 0; q < ntomb; q++) if (!in_region_cols(tomb[q].x, tomb[q].z, rx, rz, lo, hw)) tomb[w++] = tomb[q];
        ntomb = w;
        region_saves++;
        trail(TK_REGION, nm > 255 ? 255 : nm);
        return 0;
    }
    return -1;
}

#ifdef LK_COOP
/* The changes of a region as they are now (flash, with the table over it), for the friend: entries [from, from + max) into out; returns how many there are. */
int world_coop_region(int rx, int rz, int from, svc_change_t *out, int max)
{
    int k = 0;
    stream_end();
    if (ew && svc_region_open(ew, rx, rz)) {
        svc_change_t s[RS_CHUNK];
        for (int n; (n = svc_region_next(s, RS_CHUNK)) > 0;)
            for (int j = 0; j < n; j++) {
                int x = rx * 32 + (s[j].xz & 31), z = rz * 32 + (s[j].xz >> 5);
                if (edit_find(x, s[j].y, z) || tombed(x, s[j].y, z)) continue;
                if (k >= from && k < from + max) out[k - from] = s[j];
                k++;
            }
    }
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (edit_x(e) >> 5 != rx || edit_z(e) >> 5 != rz) continue;
        if (k >= from && k < from + max) out[k - from] = (svc_change_t){(uint16_t)((edit_z(e) & 31) * 32 + (edit_x(e) & 31)), e->y, e->b};
        k++;
    }
    return k;
}

/* The friend's change: shown if its column is in the window, else only kept in the table. */
void world_coop_set(int x, int y, int z, int b)
{
    if (y < 0 || y >= WH) return;
    if (in_window(x, z) && set_block(x, y, z, edit_block(b))) {
        edit_t *e = edit_find(x, y, z);                      /* (a door's state, a wall torch: the code itself) */
        if (e && e->b != b) { e->b = (uint8_t)b; edit_changed(e); }
    } else edit_set(x, y, z, blk_kept(b));
}
#endif

static void window_regions_read(void)      /* after every clean change was forgotten for room: the window's regions again */
{
    for (int rz = oz >> 5; rz <= (oz + WIN - 1) >> 5; rz++)
        for (int rx = ox >> 5; rx <= (ox + WIN - 1) >> 5; rx++)
            if (!region_loaded(rx, rz)) region_load(rx, rz);
}

/* Save up to `max` regions that have unsaved changes (0: all). Returns -1: the flash refused, else 1 if regions are left, 0 if none. */
int edits_flush(int max)
{
    if (!ew) return -1;
    for (int n = 0; max == 0 || n < max; n++) {
        int rx, rz, i;
        for (i = 0; i < nedits && !edit_dirty(i); i++) ;
        if (i < nedits) { rx = edit_x(&edits[i]) >> 5; rz = edit_z(&edits[i]) >> 5; }
        else if (ntomb) { rx = tomb[0].x >> 5; rz = tomb[0].z >> 5; }
        else return 0;
        int was = nrload;
        if (region_save(rx, rz) < 0) return -1;
        if (nrload < was) window_regions_read();
    }
    return edits_dirty_any();
}

bool edits_bound(int slot) { return ew == slot; }
/* Bind the table to a slot's regions. A world whose changes were never saved (or saved in another slot) owns the slot's regions from here: every change is
 * written again, the old regions of the slot are erased. */
void edits_bind(int slot)
{
    if (ew == slot) return;
    stream_end();
    svc_region_erase(slot);
    ew = slot;
    ntomb = 0;
    for (int i = 0; i < nedits; i++) { bit_put(edirty, i, true); bit_put(esaved, i, false); }
    edits_changes++;
}
/* A world just loaded from this slot: its regions are the flash's. */
void edits_world(int slot) { ew = slot; }

/* Changes of a world of an older save (the whole log), written into the slot's regions. T holds them. false: the flash refused. */
static int imp_cmp(const void *a, const void *b)
{
    const edit_t *p = a, *q = b;
    int px = edit_x(p), pz = edit_z(p), qx = edit_x(q), qz = edit_z(q);
    if ((pz >> 5) != (qz >> 5)) return (pz >> 5) < (qz >> 5) ? -1 : 1;
    if ((px >> 5) != (qx >> 5)) return (px >> 5) < (qx >> 5) ? -1 : 1;
    int kp = ((pz & 31) * 32 + (px & 31)) << 8 | p->y, kq = ((qz & 31) * 32 + (qx & 31)) << 8 | q->y;
    if (kp != kq) return kp < kq ? -1 : 1;
    return p->next < q->next ? -1 : p->next > q->next;       /* (the same cell twice: the later index last, it won) */
}

bool edits_import(int slot, edit_t *t, int n)
{
    stream_end();
    svc_region_erase(slot);
    for (int i = 0; i < n; i++) t[i].next = (uint16_t)i;
    sort_in_place(t, (size_t)n, sizeof *t, imp_cmp);
    svc_change_t *c = (svc_change_t *)edits;
    for (int i = 0; i < n;) {
        int rx = edit_x(&t[i]) >> 5, rz = edit_z(&t[i]) >> 5;
        if (!svc_region_begin(slot, rx, rz)) return false;
        int k = 0;
        for (; i < n && edit_x(&t[i]) >> 5 == rx && edit_z(&t[i]) >> 5 == rz; i++) {
            if (i + 1 < n && imp_cmp(&t[i], &t[i + 1]) < 0 && edit_x(&t[i + 1]) == edit_x(&t[i]) && edit_z(&t[i + 1]) == edit_z(&t[i]) && t[i + 1].y == t[i].y) continue;
            c[k++] = (svc_change_t){(uint16_t)((edit_z(&t[i]) & 31) * 32 + (edit_x(&t[i]) & 31)), t[i].y, t[i].b};
            if (k == 256) { if (!svc_region_put(c, k)) return false; k = 0; }
        }
        if ((k && !svc_region_put(c, k)) || !svc_region_commit()) { svc_region_abort(); return false; }
    }
    return true;
}

static void wcol_set(int col, bool on) { if (on) wcol[col >> 3] |= (uint8_t)(1 << (col & 7)); else wcol[col >> 3] &= (uint8_t)~(1 << (col & 7)); }

static void edits_apply(int x, int z, int col)
{
    bool flow = false;
    if (region_need(x, z) && ew) flow = stream_apply(x >> 5, z >> 5, x, z, col);
    for (int i = ebucket[ebucket_of(x, z)]; i; i = edits[i - 1].next)
        if (edit_x(&edits[i - 1]) == x && edit_z(&edits[i - 1]) == z) {
            if (!vox_set(col, edits[i - 1].y, cell_of(edit_block(edits[i - 1].b)))) edits_unshown++;   /* (a full pool: the change is not shown) */
            flow |= edits[i - 1].b > WFLOW;
        }
    wcol_set(col, flow);
}

uint8_t cflag[BM + 1];

static void light_forget(void);

void world_reset(uint32_t seed)
{
    for (int k = 0; k <= BM; k++) cflag[k] = bflag[cmap[k]];
    wseed = seed;
    world_flat = M.mode == MODE_BUILD;
#if LK_FAR
    far_reset();
#endif
    nedits = nwater = 0;
    memset(ebucket, 0, sizeof ebucket);
    edit_chunks_free();
    memset(edirty, 0, sizeof edirty); memset(esaved, 0, sizeof esaved);
    ew = nrload = ntomb = 0; edits_nostore = false; stream_end();
    save_forget();
    wq_n = 0;
    light_forget();
    edit_gen++;
    world_ver++;
}

/* ---------- torch light ---------- */

static bool light_near(int x0, int z0, int x1, int z1)    /* any source within LIGHT_R of the box */
{
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if ((bflag[edit_block(e->b)] & F_LIGHT) && edit_x(e) >= x0 - LIGHT_R && edit_x(e) <= x1 + LIGHT_R && edit_z(e) >= z0 - LIGHT_R && edit_z(e) <= z1 + LIGHT_R)
            return true;
    }
    return false;
}

/* The light as a job (see "light as a job" below): a tile of columns whose light is being made, its levels kept apart
 * (4 bits a cell) till it is whole, then written into the cells in one go. */
#define LT_S 4                              /* a tile is LT_S x LT_S columns, aligned to the world */
static uint8_t lt_buf[LT_S * LT_S * WH / 2];
static int     lt_x0, lt_z0;                /* its first column */

/* A light fades a level every two steps (Minecraft's torch, 14 a step, reaches as far); the queue holds a
 * cell's offset in the box, 5 bits an axis, and goes ring by ring, so a cell's steps are the ring's. */
static uint16_t lq[3304];                  /* cells within LIGHT_R steps: at most 3303 */
static uint8_t  lvis[(LIGHT_N * LIGHT_N * LIGHT_N + 7) / 8];
static inline int light_fade(int d) { return 7 - d / 2; }
#define HL_FADE(d) light_fade(d)
#define LQ(x, y, z) ((uint16_t)((x) << 10 | (y) << 5 | (z)))

/* Breadth-first flood from one source; writes only inside the box. The cube's columns and rows are looked up once
 * (a column's place in the ring, how far from the box), and a cell too far from the box to reach it in the steps left
 * is not queued: a cell's light is the best of its sources', so what is left out never changes a cell of the box.
 * Returns the cells taken from the queue (the work). */
static int flood(int sx, int sy, int sz, int x0, int y0, int z0, int x1, int y1, int z1, bool tile)
{
    enum { N = LIGHT_N, DX = N * N, DY = N, DZ = 1 };      /* (the cube's cells numbered (x * N + y) * N + z) */
    int32_t xw[N], zw[N];                                  /* the ring's cell of the column, times DL; -1 outside the window */
    int8_t  xd[N], zd[N], yd[N];                           /* steps to the box: 0 inside */
    bool    prune = false;
    for (int i = 0; i < N; i++) {
        int x = sx + i - LIGHT_R, z = sz + i - LIGHT_R, y = sy + i - LIGHT_R;
        xw[i] = in_window(x, oz) ? slot_x(x) * DL : -1;
        zw[i] = in_window(ox, z) ? slot_z(z) * WIN * DL : -1;
        xd[i] = (int8_t)(x < x0 ? x0 - x : x > x1 ? x - x1 : 0);
        zd[i] = (int8_t)(z < z0 ? z0 - z : z > z1 ? z - z1 : 0);
        yd[i] = (int8_t)(y < y0 ? y0 - y : y > y1 ? y - y1 : 0);
        prune |= (xd[i] | zd[i] | yd[i]) != 0;
    }
    const int aymin = sy < LIGHT_R ? LIGHT_R - sy : 0, aymax = WH - 1 - sy + LIGHT_R < N - 1 ? WH - 1 - sy + LIGHT_R : N - 1;   /* the cube's rows inside the world */
    memset(lvis, 0, sizeof lvis);
    int n = 0, h = 0, ring = 1, d = 0, v0 = (LIGHT_R * N + LIGHT_R) * N + LIGHT_R;
    lvis[v0 >> 3] |= (uint8_t)(1 << (v0 & 7));
    lq[n++] = LQ(LIGHT_R, LIGHT_R, LIGHT_R);
#define VIS(v) (lvis[(v) >> 3] & (1 << ((v) & 7)))
#define SEEN(v) (lvis[(v) >> 3] |= (uint8_t)(1 << ((v) & 7)))
    while (h < n) {
        if (h == ring) { d++; ring = n; }
        unsigned q = lq[h++];
        int ax = (int)(q >> 10), ay = (int)(q >> 5) & 31, az = (int)q & 31, l = light_fade(d);
        int col = xw[ax] + zw[az], y = sy + ay - LIGHT_R;
        if (!(xd[ax] | zd[az] | yd[ay])) {
            if (tile) {
                int i = ((sz + az - LIGHT_R - lt_z0) * LT_S + (sx + ax - LIGHT_R - lt_x0)) * WH + y, sh = (i & 1) * 4;
                if ((lt_buf[i >> 1] >> sh & 15) < l) lt_buf[i >> 1] = (uint8_t)((lt_buf[i >> 1] & ~(15 << sh)) | l << sh);
            } else {
                uint8_t *c = vox_lit(col >> DLS, y);                  /* (over DL a column with no slab keeps no light) */
                if (c && (*c & BM) <= DCODE && (*c >> LSH) < l) *c = (uint8_t)((*c & BM) | l << LSH);   /* (a paged light's own cell keeps its page) */
            }
        }
        if (d >= LIGHT_R) continue;
        const int left = LIGHT_R - d - 1, vi = (ax * N + ay) * N + az;   /* steps a neighbour has left */
#define NB(bx, by, bz, dv, cexpr, y2) do { int v2 = vi + (dv); \
            if (!VIS(v2)) { int c2 = (cexpr); \
                if (c2 >= 0 && (!prune || xd[bx] + zd[bz] + yd[by] <= left)) { \
                    SEEN(v2); \
                    if (!(cflag[*vox_rd((c2) >> DLS, (y2)) & BM] & F_OPAQUE)) lq[n++] = LQ(bx, by, bz); } } } while (0)
        NB(ax + 1, ay, az, DX, xw[ax + 1] < 0 || zw[az] < 0 ? -1 : xw[ax + 1] + zw[az], y);
        NB(ax - 1, ay, az, -DX, xw[ax - 1] < 0 || zw[az] < 0 ? -1 : xw[ax - 1] + zw[az], y);
        NB(ax, ay, az + 1, DZ, xw[ax] < 0 || zw[az + 1] < 0 ? -1 : xw[ax] + zw[az + 1], y);
        NB(ax, ay, az - 1, -DZ, xw[ax] < 0 || zw[az - 1] < 0 ? -1 : xw[ax] + zw[az - 1], y);
        if (ay + 1 <= aymax) NB(ax, ay + 1, az, DY, col, y + 1);
        if (ay - 1 >= aymin) NB(ax, ay - 1, az, -DY, col, y - 1);
    }
#undef NB
#undef VIS
#undef SEEN
    return n;
}

uint8_t  hl[(HL_N * HL_N * HL_N + 1) / 2], hl_on;
int      hl_x, hl_y, hl_z;
uint32_t hl_ver;

/* The held light's flood: like flood() but into hl, around the player.
   (a lamp is a source; where two reach, the brighter wins). With no friend it is the one lamp, byte for byte. */
void held_lights(int on, int x, int y, int z, int nrem, const int16_t (*rem)[3])
{
    static const int8_t nb[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static int kl, kx, ky, kz, kn;
    static int16_t kr[3][3];
    static uint32_t kv;
    on = on != 0;
    if (nrem > 3) nrem = 3;
    if (!on) nrem = 0;
    bool same = nrem == kn;
    for (int r = 0; same && r < nrem; r++) same = rem[r][0] == kr[r][0] && rem[r][1] == kr[r][1] && rem[r][2] == kr[r][2];
    if (on == kl && same && (!on || (x == kx && y == ky && z == kz && world_ver == kv))) return;   /* nothing changed */
    kl = on; kx = x; ky = y; kz = z; kv = world_ver; kn = nrem;
    for (int r = 0; r < nrem; r++) for (int c = 0; c < 3; c++) kr[r][c] = rem[r][c];
    hl_ver++;
    hl_on = 0;
    if (!on || y < 0 || y >= WH || !in_window(x, z) || (bflag[get(x, y, z)] & F_OPAQUE)) return;
    memset(hl, 0, sizeof hl);
    hl_on = 1; hl_x = x; hl_y = y; hl_z = z;
    for (int src = -1; src < nrem; src++) {
        int sx = HL_R, sy = HL_R, sz = HL_R;
        if (src >= 0) {
            sx = HL_R + rem[src][0] - x; sy = HL_R + rem[src][1] - y; sz = HL_R + rem[src][2] - z;
            int wx = rem[src][0], wy = rem[src][1], wz = rem[src][2];
            if (sx < 0 || sx >= HL_N || sy < 0 || sy >= HL_N || sz < 0 || sz >= HL_N || wy < 0 || wy >= WH || !in_window(wx, wz) || (bflag[get(wx, wy, wz)] & F_OPAQUE)) continue;
        }
        int n = 0, h = 0, ring = 1, d = 0, i0 = (sx * HL_N + sy) * HL_N + sz;
        hl[i0 >> 1] |= (uint8_t)(7 << (i0 & 1) * 4);
        lq[n++] = LQ(sx, sy, sz);
        while (h < n) {
            if (h == ring) { d++; ring = n; }
            unsigned q = lq[h++];
            int ax = (int)(q >> 10), ay = (int)(q >> 5) & 31, az = (int)q & 31;
            if (d >= HL_R) continue;
            for (int k = 0; k < 6; k++) {
                int bx = ax + nb[k][0], by = ay + nb[k][1], bz = az + nb[k][2];
                if (src >= 0 && (bx < 0 || bx >= HL_N || by < 0 || by >= HL_N || bz < 0 || bz >= HL_N)) continue;
                int wx = x + bx - HL_R, wy = y + by - HL_R, wz = z + bz - HL_R, i = (bx * HL_N + by) * HL_N + bz;
                int have = hl[i >> 1] >> (i & 1) * 4 & 15;
                if (src < 0 ? have != 0 : have >= HL_FADE(d + 1)) continue;
                if (wy < 0 || wy >= WH || !in_window(wx, wz) || (bflag[get(wx, wy, wz)] & F_OPAQUE)) continue;
                hl[i >> 1] = (uint8_t)((hl[i >> 1] & ~(15 << (i & 1) * 4)) | HL_FADE(d + 1) << (i & 1) * 4);
                lq[n++] = LQ(bx, by, bz);
            }
        }
    }
}
void held_light(int on, int x, int y, int z) { held_lights(on, x, y, z, 0, 0); }

/* Recompute torch light inside a box (world coords, inclusive). */
static void relight(int x0, int y0, int z0, int x1, int y1, int z1)
{
    if (x0 < ox) x0 = ox;
    if (z0 < oz) z0 = oz;
    if (x1 > ox + WIN - 1) x1 = ox + WIN - 1;
    if (z1 > oz + WIN - 1) z1 = oz + WIN - 1;
    if (y0 < 0) y0 = 0;
    if (y1 > WH - 1) y1 = WH - 1;
    for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
            int col = col_of(x, z);
            for (int y = y0; y <= y1; y++) { uint8_t *c = vox_lit(col, y); if (c && (*c & BM) <= DCODE && (*c & BM) != LOG) *c &= BM; }   /* paged: no light bits; a log's are its branch */
        }
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (!(bflag[edit_block(e->b)] & F_LIGHT) || !in_window(edit_x(e), edit_z(e))) continue;
        if (edit_x(e) < x0 - LIGHT_R || edit_x(e) > x1 + LIGHT_R || edit_z(e) < z0 - LIGHT_R || edit_z(e) > z1 + LIGHT_R ||
            e->y < y0 - LIGHT_R || e->y > y1 + LIGHT_R) continue;
        flood(edit_x(e), e->y, edit_z(e), x0, y0, z0, x1, y1, z1, false);
    }
    world_ver++;
}

/* ---------- light as a job ----------
 * A change that may move light over many columns (a land made again, a row come, a block with several lights near)
 * marks the 4 x 4-column tiles it can reach; a frame makes tiles as far as its budget goes (the nearest the player first),
 * each by its own levels, and writes a tile into the cells only when every source near it has been flooded in:
 * so the light a frame shows is the old one or the new one, never half. A mark on a tile being made starts it again.
 * The marks are a grid of 16 x 16 tiles by the world's tile number (the window is 13 across). Once all are made the
 * cells are as relight() of the whole window would leave them (build/light). */
#define LT_G      16
#define LW_BUDGET 120                      /* cells flooded a frame (measured on the model: a frame of 400 was 0.45 M, of 200 0.25 M; 120 + the cheap tile write: night update p99 0.299 -> 0.286 M) */
static uint16_t ld_bits[LT_G];              /* a row of tiles a word */
static int      ld_n;                       /* tiles marked */
static bool     lt_on;                      /* a tile is being made */
static int      lt_tx, lt_tz, lt_i;         /* its tile number; the next edit to flood */
static uint32_t lt_gen;
static int      lw_used;                    /* cells flooded this frame */
static bool     lw_jobbed;

static void ld_mark(int x0, int z0, int x1, int z1)   /* world coords, inclusive */
{
    if (x0 < ox) x0 = ox;
    if (z0 < oz) z0 = oz;
    if (x1 > ox + WIN - 1) x1 = ox + WIN - 1;
    if (z1 > oz + WIN - 1) z1 = oz + WIN - 1;
    for (int tz = z0 >> 2; tz <= z1 >> 2; tz++)
        for (int tx = x0 >> 2; tx <= x1 >> 2; tx++) {
            uint16_t b = (uint16_t)(1 << (tx & 15));
            if (!(ld_bits[tz & 15] & b)) { ld_bits[tz & 15] |= b; ld_n++; }
            if (lt_on && tx == lt_tx && tz == lt_tz) lt_on = false;
        }
}

static bool ld_pick(void)
{
    int bx0 = ox >> 2, bx1 = (ox + WIN - 1) >> 2, bz0 = oz >> 2, bz1 = (oz + WIN - 1) >> 2, best = 1 << 30;
    int ptx = ffloor(P.x) >> 2, ptz = ffloor(P.z) >> 2;
    for (int tz = bz0; tz <= bz1; tz++)
        for (int tx = bx0; tx <= bx1; tx++) {
            if (!(ld_bits[tz & 15] & (1 << (tx & 15)))) continue;
            int d = (tx > ptx ? tx - ptx : ptx - tx) + (tz > ptz ? tz - ptz : ptz - tz);
            if (d < best) { best = d; lt_tx = tx; lt_tz = tz; }
        }
    if (best == 1 << 30) { memset(ld_bits, 0, sizeof ld_bits); ld_n = 0; return false; }   /* (only tiles the window has left) */
    lt_on = true; lt_i = 0; lt_gen = edit_gen;
    lt_x0 = lt_tx * LT_S > ox ? lt_tx * LT_S : ox;
    lt_z0 = lt_tz * LT_S > oz ? lt_tz * LT_S : oz;
    memset(lt_buf, 0, sizeof lt_buf);
    return true;
}

static void ld_step(void)
{
    int cx0 = lt_tx * LT_S > ox ? lt_tx * LT_S : ox, cz0 = lt_tz * LT_S > oz ? lt_tz * LT_S : oz;
    int x1 = lt_tx * LT_S + LT_S - 1 < ox + WIN - 1 ? lt_tx * LT_S + LT_S - 1 : ox + WIN - 1;
    int z1 = lt_tz * LT_S + LT_S - 1 < oz + WIN - 1 ? lt_tz * LT_S + LT_S - 1 : oz + WIN - 1;
    if (cx0 != lt_x0 || cz0 != lt_z0 || lt_gen != edit_gen) { lt_x0 = cx0; lt_z0 = cz0; lt_gen = edit_gen; lt_i = 0; memset(lt_buf, 0, sizeof lt_buf); }   /* (the window moved or an edit was forgotten: again) */
    if (x1 < lt_x0 || z1 < lt_z0) x1 = lt_x0 - 1;           /* (the tile has left the window: nothing to make) */
    for (; lt_i < nedits && x1 >= lt_x0 && z1 >= lt_z0; lt_i++) {
        const edit_t *e = &edits[lt_i];
        if (!(bflag[edit_block(e->b)] & F_LIGHT) || !in_window(edit_x(e), edit_z(e))) continue;
        if (edit_x(e) < lt_x0 - LIGHT_R || edit_x(e) > x1 + LIGHT_R || edit_z(e) < lt_z0 - LIGHT_R || edit_z(e) > z1 + LIGHT_R) continue;
        if (lw_used >= LW_BUDGET) return;
        lw_used += 8 + flood(edit_x(e), e->y, edit_z(e), lt_x0, 0, lt_z0, x1, WH - 1, z1, true);
    }
    for (int z = lt_z0; z <= z1; z++)
        for (int x = lt_x0; x <= x1; x++) {
            int col = col_of(x, z);
            const uint8_t *lv = &lt_buf[(((z - lt_z0) * LT_S + (x - lt_x0)) * WH) >> 1];   /* (a column's levels start on a byte: WH is even; two cells a byte) */
            for (int y = 0; y < DL; y += 2) {                   /* the dense rows by pointer (vox_lit's test per cell was 57 insns, 117 k a tile at WH 128) */
                uint8_t *c = &vox[col * DL + y], v = lv[y >> 1];
                if ((c[0] & BM) <= DCODE && (c[0] & BM) != LOG) c[0] = (uint8_t)((c[0] & BM) | (v & 15) << LSH);
                if ((c[1] & BM) <= DCODE && (c[1] & BM) != LOG) c[1] = (uint8_t)((c[1] & BM) | (v >> 4) << LSH);
            }
            if (slab_of[col]) {                                     /* (over DL a column with no slab keeps no light) */
                uint8_t *u = vup[slab_of[col]];
                for (int y = DL; y < WH; y += 2) {
                    uint8_t *c = &u[y - DL], v = lv[y >> 1];
                    if ((c[0] & BM) <= DCODE && (c[0] & BM) != LOG) c[0] = (uint8_t)((c[0] & BM) | (v & 15) << LSH);
                    if ((c[1] & BM) <= DCODE && (c[1] & BM) != LOG) c[1] = (uint8_t)((c[1] & BM) | (v >> 4) << LSH);
                }
            }
        }
    ld_bits[lt_tz & 15] &= (uint16_t)~(1 << (lt_tx & 15));
    ld_n--;
    lt_on = false;
    lw_used += 64;
    world_ver++;
}

/* Lights lit while the frame's budget was spent: each floods its own light into the cells later (a light added only adds). */
#define PA_N 24
static struct { int16_t x, y, z; } pa[PA_N];
static int pa_n;

static void light_run(void)                                /* the waiting lights, then tiles, till the frame's budget is spent */
{
    while (pa_n > 0 && lw_used < LW_BUDGET) {
        int x = pa[0].x, y = pa[0].y, z = pa[0].z;
        memmove(&pa[0], &pa[1], (size_t)(--pa_n) * sizeof pa[0]);
        if (in_window(x, z) && (bflag[get(x, y, z)] & F_LIGHT))
            lw_used += flood(x, y, z, x - LIGHT_R, y - LIGHT_R, z - LIGHT_R, x + LIGHT_R, y + LIGHT_R, z + LIGHT_R, false), world_ver++;
    }
    while (lw_used < LW_BUDGET && (lt_on || ld_n > 0)) {
        if (!lt_on && !ld_pick()) break;
        ld_step();
    }
}

static void light_flush(void) { int b = lw_used; lw_used = -(1 << 30); light_run(); lw_used = b > 0 ? b : 0; }

static void light_forget(void) { memset(ld_bits, 0, sizeof ld_bits); ld_n = 0; lt_on = false; pa_n = 0; }

/* The check's reference (hal_light.c): the whole window's light made from nothing, and a hash of every cell,
 * so a faster way to keep the light must leave the hash as this leaves it. */
void world_relight_all(void) { light_forget(); relight(ox, 0, oz, ox + WIN - 1, WH - 1, oz + WIN - 1); }
uint32_t world_cells_hash(void)
{
    uint32_t h = 2166136261u;
    for (int col = 0; col < WIN * WIN; col++)
        for (int y = 0; y < WH; y++) h = (h ^ *vox_rd(col, y)) * 16777619u;
    return h;
}

/* ---------- the RAM window (ring of columns) ---------- */

static void update_colh(int col)
{
    int y = slab_of[col] ? WH - 1 : DL - 1;                /* (no slab: nothing stands at DL or over) */
    while (y >= 0 && (vox_at(col, y) & BM) == AIR) y--;    /* (the highest block of any kind first, then the highest opaque one) */
    ctop[col] = (uint8_t)(y + 1);
    ctop_mark(col);                                        /* (a column was made or a block in it changed: render.c's sun map) */
    while (y >= 0 && !(code_flags(vox_at(col, y)) & F_OPAQUE)) y--;
    colh[col] = (uint8_t)(y + 1);
}

/* The columns in a box (world coords, inclusive, may lie outside the window)
 * changed height or left the window: update colhd within SKY_R of them. The
 * columns within r of a column are it and those within r - 1 of its four
 * neighbours, so each level is built from the one before. (A neighbour outside the window
 * counts as covered, WH, which never lowers the minimum: it is skipped, and the slots are
 * walked, not found by col_of for each of the five reads: a third of the work of a frame that streams.) */
static void update_near(int x0, int z0, int x1, int z1)
{
    for (int r = 1; r <= SKY_R; r++) {
        const uint8_t *lv = r > 1 ? &colhd[0][r - 2] : colh;       /* the level below, by column */
        const int st = r > 1 ? SKY_R : 1;
        int a0 = x0 - r < ox ? ox : x0 - r, a1 = x1 + r > ox + WIN - 1 ? ox + WIN - 1 : x1 + r;
        int b0 = z0 - r < oz ? oz : z0 - r, b1 = z1 + r > oz + WIN - 1 ? oz + WIN - 1 : z1 + r;
        for (int z = b0; z <= b1; z++) {
            const int sz = slot_z(z) * WIN;
            const int sn = z + 1 < oz + WIN ? slot_z(z + 1) * WIN : -1, ss = z > oz ? slot_z(z - 1) * WIN : -1;
            int sx = slot_x(a0);
            for (int x = a0; x <= a1; x++) {
                int m = lv[(sz + sx) * st], v;
                if (x + 1 < ox + WIN && (v = lv[(sz + (sx + 1 == WIN ? 0 : sx + 1)) * st]) < m) m = v;
                if (x > ox && (v = lv[(sz + (sx ? sx - 1 : WIN - 1)) * st]) < m) m = v;
                if (sn >= 0 && (v = lv[(sn + sx) * st]) < m) m = v;
                if (ss >= 0 && (v = lv[(ss + sx) * st]) < m) m = v;
                colhd[sz + sx][r - 1] = (uint8_t)m;
                if (++sx == WIN) sx = 0;
            }
        }
    }
}

static void set_look(int col)
{
    int s = (col & 1) << 2, old = clook[col >> 1] >> s & 15;
    int ws = (col & 3) << 1, ow = cwet[col >> 2] >> ws & 3;
    if (ow != gen_wet) { world_ver++; cwet[col >> 2] = (uint8_t)((cwet[col >> 2] & ~(3 << ws)) | gen_wet << ws); }
    if (old != gen_look) world_ver++;                      /* (grass and leaves blend the looks round them: the view redraws) */
    clook[col >> 1] = (uint8_t)((clook[col >> 1] & ~(15 << s)) | gen_look << s);
}

static void water_spring_wake(int x, int y, int z);

static void gen_put(int x, int z, int col)                 /* a column as generated, into the ring's slot (the job's too: it takes a slab, so the pool is only ever touched while the update is not) */
{
    uint8_t c[WH];
    gen_column(x, z, c);
    vox_put_col(col, c);
}

uint32_t world_work;                       /* what the streaming has cost since render.c's governor last read it, in thousands of instructions (a column made: 30; a row came: 300) */
static void column_tail(int x, int z, int col)             /* what a made column needs on core 0 (the update): its look, edits, height, a spring */
{
    set_look(col);
    edits_apply(x, z, col);
    update_colh(col);
    for (int y = ctop[col] - 1; y > SEA + 3 && y > ctop[col] - 12; y--)   /* (a tree may stand over it) */
        if (cell_id(vox_at(col, y)) == WATER) { water_spring_wake(x, y, z); break; }   /* a generated spring has no edit to wake it */
}
static void load_column(int x, int z, int sx, int sz)
{
    world_work += 30;
    MNOTE(MN_COLS, 1);
    int col = sz * WIN + sx;
    gen_put(x, z, col);
    column_tail(x, z, col);
}

/* The columns of the rows that came are made by a job (game_job) while the frame is drawn, on the board's idle core: the update only picks
 * them (job_plan, the end of world_stream), the job makes them into the window's slots (the window's edge, where nothing is drawn: a draw
 * never reads a pending row's columns), and the next update finishes them (job_apply: look, edits, heights, rows done). A host that
 * does not call game_job gets the same world: job_apply makes them then, in the update. */
#define JOB_MAX 16
static struct { int x, z; uint8_t look, wet; } job[JOB_MAX];
static int job_n;                                          /* columns picked */
static bool job_made;                                      /* ... and made */
int world_job_n(void) { return job_n; }

/* A window made over frames (a photo's, or the live one coming back): world_load_begin sets where it is, then LD_B columns a frame are made by
 * the job (on core 1, while core 0 draws) and finished by the next update (world_job_apply), the same split as the streaming rows; when the
 * last is in, the skylight and the light follow. Till then the window holds the old world's cells, which nothing may draw (world_loading). */
#define LD_B 40
static struct { bool on, made; int k, done, nb; uint16_t slot[LD_B]; uint8_t lw[LD_B]; } ld;   /* lw: the look (4 bits) and the wet (2) of a made column */   /* k: the next column to pick (raster); done: made; slot: the batch picked (the window's slots), nb of them */
static void ld_apply(void);
static void fog_open(void);
static void ld_make(void)
{
    for (int i = 0; i < ld.nb; i++) {
        int k = ld.slot[i];
        gen_put(ox + k % WIN, oz + k / WIN, k);
        ld.lw[i] = (uint8_t)(gen_look | gen_wet << 4);
    }
    ld.made = true;
}

void ctop_pending(void)                                    /* the columns a job may be making now are changed as far as the sun map is concerned (their blocks are written before the update marks them) */
{
    for (int i = 0; i < job_n; i++)
        if (in_window(job[i].x, job[i].z)) { int c = col_of(job[i].x, job[i].z); ctop_bits[c >> 3] |= (uint8_t)(1 << (c & 7)); ctop_any = true; }
    for (int i = 0; i < ld.nb; i++) { int c = ld.slot[i]; ctop_bits[c >> 3] |= (uint8_t)(1 << (c & 7)); ctop_any = true; }
}

/* The sun map's placeholder for a column a job may be making now: its top as the update left it (ctop), not its blocks. The job writes the
 * blocks while core 0 plans (game.h), so the plan reads none of them; the next update finishes the column and marks it, and the map is made
 * again there. M: the map's scratch by window place, 0xFF where a column's top is still to be read; a pending place gets ctop here. */
bool ctop_pending_fill(uint8_t *M)
{
    bool any = job_n > 0 || ld.nb > 0;
    for (int i = 0; i < job_n; i++)
        if (in_window(job[i].x, job[i].z)) {
            int c = col_of(job[i].x, job[i].z), u = (c % WIN - rox + WIN) % WIN, v = (c / WIN - roz + WIN) % WIN;
            M[v * WIN + u] = ctop[c];
        }
    for (int i = 0; i < ld.nb; i++) {
        int c = ld.slot[i], u = (c % WIN - rox + WIN) % WIN, v = (c / WIN - roz + WIN) % WIN;
        M[v * WIN + u] = ctop[c];
    }
    return any;
}

#include <stdio.h>
#ifdef LK_JOB_TRAP
#include <stdio.h>
#include <stdlib.h>
#include <execinfo.h>
volatile int plan_phase;
static void ground_trap(void) { if (plan_phase && game_core() == 0) job_trap("ground_at (the terrain's shared cells)"); }
static void job_trap(const char *what)
{
    fprintf(stderr, "JOB TRAP: core 0 read %s while the job may run (plan)\n", what);
    void *bt[16];
    backtrace_symbols_fd(bt, backtrace(bt, 16), 2);
    abort();
}
const uint8_t *job_trap_vox(int col, int y)
{
    if (plan_phase && game_core() == 0) {
        for (int i = 0; i < job_n; i++) if (in_window(job[i].x, job[i].z) && col_of(job[i].x, job[i].z) == col) job_trap("a job column's blocks");
        for (int i = 0; i < ld.nb; i++) if (ld.slot[i] == col) job_trap("a load column's blocks");
    }
    return vox_rd(col, y);
}
#endif

void world_job(void)
{
    for (int i = 0; i < job_n; i++) {
        gen_put(job[i].x, job[i].z, col_of(job[i].x, job[i].z));
        job[i].look = gen_look; job[i].wet = gen_wet;
    }
    job_made = true;
#if LK_FAR
    far_job_make_if();
#endif
    if (ld.on && !ld.made && ld.nb) ld_make();     /* (a window being made: its batch) */
}

static void recompute_top(void)
{
    int t = 0;
    for (int i = 0; i < WIN * WIN; i++) if (ctop[i] > t) t = ctop[i];   /* (a scan of every cell took a third of a frame that streams) */
    top = t;
}

/* A new row of columns at x (or z): light from torches near it. */
static void relight_x(int x) { if (light_near(x, oz, x, oz + WIN - 1)) ld_mark(x - LIGHT_R, oz, x + LIGHT_R, oz + WIN - 1); }
static void relight_z(int z) { if (light_near(ox, z, ox + WIN - 1, z)) ld_mark(ox, z - LIGHT_R, ox + WIN - 1, z + LIGHT_R); }

/* The skylight distances beside a row that came or left are for columns at the window's edge, 24 blocks
 * away, where nothing is drawn or lit: they wait their turn, one rectangle a frame, so the frame that
 * streams a row does not also do all of them (a third of its cost). */
#define NEAR_Q 8
static struct { int x0, z0, x1, z1; } near_q[NEAR_Q];
static int near_n;

static void near_run(int n)
{
    while (n-- > 0 && near_n > 0) {
        update_near(near_q[0].x0, near_q[0].z0, near_q[0].x1, near_q[0].z1);
        memmove(&near_q[0], &near_q[1], (size_t)(--near_n) * sizeof near_q[0]);
        world_ver++;                           /* skylight within SKY_R of it may have changed: what shows it redraws */
    }
}

static void near_later(int x0, int z0, int x1, int z1)
{
    if (near_n == NEAR_Q) near_run(NEAR_Q);               /* (a fast fall or a teleport: all at once) */
    near_q[near_n].x0 = x0; near_q[near_n].z0 = z0; near_q[near_n].x1 = x1; near_q[near_n].z1 = z1;
    near_n++;
}

/* A row that came is made over the next frames, ROW_SLICE columns a frame (time-slicing, as games spread chunk
 * making over ticks): it is at the window's edge, past LK_MAX_DIST, where nothing is drawn and wild creatures are
 * gone, and till its columns are made each holds a copy of its inward neighbour (a plausible land for an edge
 * raider's feet). Its light and sky distances follow when it is done. A jump of more than two rows (a teleport)
 * makes them all at once. */
#define ROW_SLICE 12
#ifndef ROW_MIN
#define ROW_MIN   2
#endif
#ifndef ROW_DIV
#define ROW_DIV   8
#endif
#define PEND_Q    12
static struct { int8_t z, d; int16_t k; int c, lo; } pend[PEND_Q];   /* z: a row of z; d: the inward step; k: columns made */
static int pend_n;
static struct { bool on; int8_t r, nr, k, i; } ar;             /* the arrival's window (world_arrive): the square of r columns each side of the centre is made; ring nr is being made, scan at row k, column i */
bool ar_walls;                                             /* the unmade ring is a wall for get() (world.h) */
static bool ar_catch;                                      /* an arrival ended: the window follows the player a row at a time */
#define AR_B 24                                            /* columns a frame while it grows (a photo's window: LD_B): the frames stay near the budget */
int8_t win_cut[4];                                         /* rows still being made at the window's low x, high x, low z, high z side: a ray ends before them (render.c march) */
static void cut_count(void)
{
    win_cut[0] = win_cut[1] = win_cut[2] = win_cut[3] = 0;
    for (int i = 0; i < pend_n; i++) win_cut[(pend[i].z ? 2 : 0) + (pend[i].d < 0)]++;
}

static void row_done(int i)
{
    if (pend[i].z) relight_z(pend[i].c); else relight_x(pend[i].c);
    if (pend[i].z) near_later(ox, pend[i].c, ox + WIN - 1, pend[i].c); else near_later(pend[i].c, oz, pend[i].c, oz + WIN - 1);
    memmove(&pend[i], &pend[i + 1], (size_t)(--pend_n - i) * sizeof pend[0]);
    cut_count();
    world_ver++;
}

static int row_run(int i, int n)                           /* up to n of row i's columns made; the columns left */
{
    while (n > 0 && pend[i].k < WIN) {
        int k = pend[i].k++, x = pend[i].z ? pend[i].lo + k : pend[i].c, z = pend[i].z ? pend[i].c : pend[i].lo + k;
        if (!in_window(x, z)) continue;                    /* (gone again, or made by a later row) */
        load_column(x, z, slot_x(x), slot_z(z));
        n--;
        world_ver++;                                       /* (the map shows the window's edge) */
    }
    if (pend[i].k == WIN) { row_done(i); recompute_top(); }
    return n;
}

static void job_plan(int n)                                 /* up to n columns of the oldest rows picked for the job */
{
    for (int i = 0; i < pend_n && n > 0 && job_n < JOB_MAX; i++)
        while (n > 0 && pend[i].k < WIN && job_n < JOB_MAX) {
            int k = pend[i].k++, x = pend[i].z ? pend[i].lo + k : pend[i].c, z = pend[i].z ? pend[i].c : pend[i].lo + k;
            if (!in_window(x, z)) continue;                    /* (gone again, or made by a later row) */
            job[job_n].x = x; job[job_n].z = z; job_n++; n--;
        }
}

static void job_apply(bool inline_ok)
{
    if (!job_n) return;
    if (!job_made) { if (!inline_ok) return; world_job(); }
    MNOTE(MN_COLS, (uint32_t)job_n);
    for (int i = 0; i < job_n; i++) {
        int x = job[i].x, z = job[i].z;
        if (!in_window(x, z)) continue;
        world_work += 12;
        gen_look = job[i].look; gen_wet = job[i].wet;
        column_tail(x, z, col_of(x, z));
        world_ver++;                                       /* (the map shows the window's edge) */
    }
    job_n = 0; job_made = false;
    for (int i = 0; i < pend_n;) if (pend[i].k == WIN) row_done(i); else i++;
    recompute_top();
}

/* The first thing of an update: the job of the last frame is applied (made here, in line, on a host that never calls game_job). */
static int ar_sx0, ar_sz0, ar_sx1, ar_sz1;                 /* the ring last made: the strips of sky distance still to do (ar_strip of 4) */
static uint8_t ar_strip;
static void ar_strip_step(void);
void world_job_apply(void)
{
    stream_end(); MLAP(ML_STREAM);
    lw_used = 0; lw_jobbed = true;
    job_apply(true); MLAP(ML_JAPPLY);
    ar_strip_step(); MLAP(ML_AR);
    ld_apply(); MLAP(ML_LIGHT);
    fog_open(); MLAP(ML_FOG);
}

static void row_came(int zrow, int c, int d)               /* the row at c came (d: towards the window's inside) */
{
    world_work += 300;
    if (pend_n == PEND_Q) row_run(0, WIN);
    int lo = zrow ? ox : oz;
    for (int k = 0; k < WIN; k++) {
        int x = zrow ? lo + k : c, z = zrow ? c : lo + k, col = col_of(x, z), from = zrow ? col_of(x, c + d) : col_of(c + d, z);
        { uint8_t tmp[WH]; vox_get_col(from, tmp); vox_put_col(col, tmp); }
        gen_look = (uint8_t)col_look(zrow ? x : c + d, zrow ? c + d : z); gen_wet = (uint8_t)col_wet(zrow ? x : c + d, zrow ? c + d : z); set_look(col);
        update_colh(col);
    }
    pend[pend_n].z = (int8_t)zrow; pend[pend_n].d = (int8_t)d; pend[pend_n].k = 0; pend[pend_n].c = c; pend[pend_n].lo = lo;
    pend_n++;
    cut_count();
}

/* Keep the window centred on the player: one row of WIN columns per block walked. */
void world_stream(float px, float pz)
{
    if (ar.on) { ar_catch = true; return; }    /* (the window is still being made round the player) */
    job_apply(false);              /* (a second call in one update: the job planned by the first is not made yet, and waits) */
    int wx = ffloor(px) - WIN / 2, wz = ffloor(pz) - WIN / 2, rows = 0;
    if (ar_catch) {                            /* the window is whole but you walked while it was made: it follows a row at a time, not as a teleport */
        if (pend_n) wx = ox, wz = oz;              /* (the row came is made first, below: returning here left it unmade for good, a wall) */
        else {
            int tx = wx, tz = wz;
            wx = tx > ox + 1 ? ox + 1 : tx < ox - 1 ? ox - 1 : tx; wz = tz > oz + 1 ? oz + 1 : tz < oz - 1 ? oz - 1 : tz;
            if (wx == tx && wz == tz) ar_catch = false;
        }
    }
    while (ox < wx) {                          /* drop column x = ox, load x = ox + WIN */
        ox++; rox = (rox + 1) % WIN; rows++;
        row_came(0, ox + WIN - 1, -1);
        near_later(ox - 1, oz, ox - 1, oz + WIN - 1);               /* the row that left */
    }
    while (ox > wx) {
        ox--; rox = (rox + WIN - 1) % WIN; rows++;
        row_came(0, ox, 1);
        near_later(ox + WIN, oz, ox + WIN, oz + WIN - 1);
    }
    while (oz < wz) {
        oz++; roz = (roz + 1) % WIN; rows++;
        row_came(1, oz + WIN - 1, -1);
        near_later(ox, oz - 1, ox + WIN - 1, oz - 1);
    }
    while (oz > wz) {
        oz--; roz = (roz + WIN - 1) % WIN; rows++;
        row_came(1, oz, 1);
        near_later(ox, oz + WIN, ox + WIN - 1, oz + WIN);
    }
    if (rows > 2) { job_apply(true); while (pend_n) row_run(0, WIN); }   /* a teleport: all at once (its light follows by the budget) */
    else {
        /* The work is paced by the backlog, so that a fast walker or a flier (a row every 2 to 3 frames, a row being 4 frames of ROW_SLICE) gets a steady
           0.5 to 1 M a frame and never the 2 to 5 M of a full queue flushed at once (a row made whole, 8 skylight rectangles at once): more columns while
           rows wait, and a skylight rectangle a frame (two when many wait) even on a frame that makes columns. */
        int left = 0;
        for (int i = 0; i < pend_n; i++) left += WIN - pend[i].k;
        int n = ROW_MIN + left / ROW_DIV;                       /* (a row at once: ROW_MIN + WIN / ROW_DIV columns, fewer as it comes) */
        if (ar_catch) n = JOB_MAX;                              /* (behind after an arrival: as fast as a walker, 3 frames a row, not 8) */
        job_plan(n);
        near_run(near_n > NEAR_Q / 2 ? 2 : 1);
    }
    if (rows) { recompute_top(); world_ver++; }
    if (!lw_jobbed) { lw_used = 0; fog_open(); }                           /* (a host that never calls world_job_apply: a frame is a call of this) */
    lw_jobbed = false;
    light_run();
#if LK_FAR
    far_step(px, pz, gov_far);
#endif
}

bool world_streaming(void) { return pend_n > 0; }
bool world_light_busy(void) { return lw_used >= 64; }
#ifdef LK_PROBE
/* Test only (build/chunk): how many columns inside r blocks (a square) of (px, pz) are not made: in a row that came whose columns are not picked
 * (*unpicked) or picked and not yet made by the job (*picked). */
void world_unmade(float px, float pz, int r, int *unpicked, int *picked)
{
    int ix = ffloor(px), iz = ffloor(pz);
    *unpicked = *picked = 0;
    for (int i = 0; i < pend_n; i++)
        for (int k = pend[i].k; k < WIN; k++) {
            int x = pend[i].z ? pend[i].lo + k : pend[i].c, z = pend[i].z ? pend[i].c : pend[i].lo + k;
            if (in_window(x, z) && x >= ix - r && x <= ix + r && z >= iz - r && z <= iz + r) (*unpicked)++;
        }
    for (int i = 0; i < job_n; i++)
        if (!job_made && in_window(job[i].x, job[i].z) && job[i].x >= ix - r && job[i].x <= ix + r && job[i].z >= iz - r && job[i].z <= iz + r) (*picked)++;
}
#endif
void world_stream_flush(void) { job_apply(true); while (pend_n) row_run(0, WIN); light_flush(); }

/* A column made again where the same cells stop light and none gains or loses a place for light's bits: the light in it
 * is what it was (the sources and the paths between them are the same), so the old bits go back in and no light is
 * made again. False if any cell differs in that: then the light of its box is made again. */
static bool light_kept(const uint8_t *was, int col)
{
    bool same = true;
    for (int y = 0; y < WH; y++) {
        int a = was[y], b = vox_at(col, y);
        bool pa = (a & BM) <= DCODE && (a & BM) != LOG, pb = (b & BM) <= DCODE && (b & BM) != LOG;
        if (((code_flags(a) ^ code_flags(b)) & F_OPAQUE) || pa != pb) same = false;
        if (pa && pb) { uint8_t *p = vox_lit(col, y); if (p) *p = (uint8_t)((b & BM) | (a & ~BM)); }   /* (what is shown till the light is made again) */
    }
    return same;
}

/* The window's columns in a box (world coords, inclusive) made again (a land's new day). Plants only:
 * no column's opaque top changes, so the sky distances stand. */
void world_regen(int x0, int z0, int x1, int z1)
{
    if (x0 < ox) x0 = ox;
    if (z0 < oz) z0 = oz;
    if (x1 > ox + WIN - 1) x1 = ox + WIN - 1;
    if (z1 > oz + WIN - 1) z1 = oz + WIN - 1;
    if (x0 > x1 || z0 > z1) return;
    bool lit = light_near(x0, z0, x1, z1);
    int bx0 = x1 + 1, bz0 = z1 + 1, bx1 = x0 - 1, bz1 = z0 - 1;     /* the columns whose light is not as it was */
    for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
            int col = col_of(x, z);
            uint8_t was[WH];
            if (lit) vox_get_col(col, was);
            gen_put(x, z, col);
            set_look(col);
            edits_apply(x, z, col);
            update_colh(col);
            if (lit && !light_kept(was, col)) {
                if (x < bx0) bx0 = x;
                if (x > bx1) bx1 = x;
                if (z < bz0) bz0 = z;
                if (z > bz1) bz1 = z;
            }
        }
    recompute_top();
    if (bx0 <= bx1) ld_mark(bx0 - LIGHT_R, bz0 - LIGHT_R, bx1 + LIGHT_R, bz1 + LIGHT_R);   /* (the rest of the light stands) */
    world_ver++;
}

void world_load(float px, float pz)
{
    ld.on = ar.on = ar_walls = ar_catch = false; world_fog = 0;
    ox = ffloor(px) - WIN / 2; oz = ffloor(pz) - WIN / 2; rox = roz = 0; memset(ctop_bits, 0xFF, sizeof ctop_bits); ctop_any = true; pend_n = 0; cut_count(); job_n = 0; job_made = false;
    climate_plumes_clear();
    for (int k = 0; k < WIN; k++)
        for (int i = 0; i < WIN; i++) load_column(ox + i, oz + k, i, k);
    update_near(ox, oz, ox + WIN - 1, oz + WIN - 1);
    near_n = 0;                                            /* (all of it is done) */
   
    recompute_top();
    light_forget();
    if (light_near(ox, oz, ox + WIN - 1, oz + WIN - 1)) relight(ox, 0, oz, ox + WIN - 1, WH - 1, oz + WIN - 1);
    world_ver++;
}

static void ar_plan(void);
static void ld_plan(void)
{
    ld.nb = 0; ld.made = false;
    if (ar.on) { ar_plan(); return; }
    for (; ld.nb < LD_B && ld.k < WIN * WIN; ld.k++) ld.slot[ld.nb++] = (uint16_t)ld.k;
}

void world_load_begin(float px, float pz)
{
    ox = ffloor(px) - WIN / 2; oz = ffloor(pz) - WIN / 2; rox = roz = 0; memset(ctop_bits, 0xFF, sizeof ctop_bits); ctop_any = true; pend_n = 0; cut_count(); job_n = 0; job_made = false;
    climate_plumes_clear();
    ar.on = ar_walls = ar_catch = false; ar_strip = 0;
    ld.on = true; ld.k = 0; ld.done = 0; ld_plan();
    world_ver++;
}

bool world_loading(void) { return ld.on && !ar.on; }       /* (an arrival is drawn: its unmade ring is far fog) */
void world_load_cancel(void) { ar_strip = 0; ld.on = ar.on = ar_walls = ar_catch = false; world_fog = 0; ld.nb = 0; pend_n = 0; job_n = 0; job_made = false; cut_count(); }   /* (a shell photo fills the window) */
int world_loading_done(void) { return ld.on ? ld.done * 100 / (WIN * WIN) : 100; }

/* Arrival, the eyes adjusting: a new world's window is made small first (a square of AR_R0 columns each side of the player, in the key's
 * frame), then grown ring by ring, LD_B columns a frame by the same job as a photo's window, while the screen fades in (lightkeep.c
 * arrive_t). The renderer already ends a ray where the made window ends (win_cut: the rows still to make at each side), so the unmade
 * ring is far fog, as at the view's edge; get() reads the unmade ring as bedrock, a wall that walks away as the square grows; nothing
 * streams till it is whole. */
bool world_progressive;                                    /* the playing hosts set it; a test's world is whole at once */
#define AR_R0 5
int16_t world_fog;                                         /* an arrival's fog end in quarter blocks (0: the normal fog): the made square's edge, then opening to the far view (render.c) */
#define FOG_OPEN 60                                        /* (blocks) */
static int16_t fog_to;                                     /* where world_fog is going while the square grows (quarter blocks) */
static void ar_cut(void) { win_cut[0] = win_cut[1] = win_cut[2] = win_cut[3] = (int8_t)(ar.on ? WIN / 2 - ar.r : 0); fog_to = (int16_t)((ar.on ? ar.r : WIN / 2) * 4); if (!world_fog) world_fog = fog_to; world_ver++; }
static void fog_open(void)                                 /* every frame, a quarter block at a time: it follows the made edge and then opens, never in steps */
{
    if (!world_fog) return;
    if (ar.on) { if (world_fog < fog_to) world_fog = (int16_t)(world_fog + 3 > fog_to ? fog_to : world_fog + 3); }
    else if ((world_fog += 4) >= FOG_OPEN * 4) world_fog = 0;
    world_ver++;
}
static void ar_strip_step(void)                            /* one strip of the new ring (a ring's four at once were a 0.5 M instruction update every 8 frames, in a frame that also makes columns) */
{
    if (!ar_strip) return;
    switch (ar_strip--) {
    case 4: update_near(ar_sx0, ar_sz0, ar_sx1, ar_sz0); break;
    case 3: update_near(ar_sx0, ar_sz1, ar_sx1, ar_sz1); break;
    case 2: update_near(ar_sx0, ar_sz0 + 1, ar_sx0, ar_sz1 - 1); break;
    default: update_near(ar_sx1, ar_sz0 + 1, ar_sx1, ar_sz1 - 1); break;
    }
    world_ver++;
}
static void ar_strips_done(void) { while (ar_strip) ar_strip_step(); }
static void ar_done_box(void)                              /* the square ar.r is made: its sky distances, top, light */
{
    int x0 = ox + WIN / 2 - ar.r, z0 = oz + WIN / 2 - ar.r, x1 = ox + WIN / 2 + ar.r - 1, z1 = oz + WIN / 2 + ar.r - 1;
    ar_strips_done();                                      /* (the last ring's, if any are left) */
    if (ar.r == AR_R0) update_near(x0, z0, x1, z1);
    else { ar_sx0 = x0; ar_sz0 = z0; ar_sx1 = x1; ar_sz1 = z1; ar_strip = 4; }   /* (the new ring only: its four strips, one a frame: ar_strip_step) */
    near_n = 0;
    recompute_top();
    if (ar.r == WIN / 2) ar.on = ar_walls = false;
    if ((ar.r == AR_R0 || !ar.on) && light_near(x0, z0, x1, z1)) relight(x0, 0, z0, x1, WH - 1, z1);
    ar_cut();
    world_ver++;
}
static bool ar_pick(uint16_t *slot)                        /* the next column of ring nr, in rows */
{
    int lo = WIN / 2 - ar.nr, hi = WIN / 2 + ar.nr, in0 = WIN / 2 - ar.r, in1 = WIN / 2 + ar.r;
    for (; ar.k < hi; ar.k++, ar.i = lo)
        for (; ar.i < hi; ar.i++)
            if (ar.k < in0 || ar.k >= in1 || ar.i < in0 || ar.i >= in1) { *slot = (uint16_t)(ar.k * WIN + ar.i++); return true; }
    return false;
}
#define AR_MIN 8                                           /* columns a frame at the fewest: a fast flight in a cave leaves the frame little room, and the ring still grows (a slower arrival, never a coarser picture) */
int world_ld_min(void) { return ar.on ? AR_MIN : 0; }
__attribute__((weak)) int render_gov_cols(int lo, int hi) { (void)lo; return hi; }   /* (a host without the renderer) */
static void ar_plan(void)
{
    uint16_t sl;
    const int n = render_gov_cols(AR_MIN, AR_B);          /* (what the frame has room for: the governor's slack) */
    while (ld.nb < n && ar_pick(&sl)) ld.slot[ld.nb++] = sl;
}

void world_arrive(float px, float pz)
{
    if (!world_progressive) { world_load(px, pz); return; }
    ld.on = false; ar_strip = 0;
    ox = ffloor(px) - WIN / 2; oz = ffloor(pz) - WIN / 2; rox = roz = 0; memset(ctop_bits, 0xFF, sizeof ctop_bits); ctop_any = true; pend_n = 0; job_n = 0; job_made = false;
    climate_plumes_clear();
    light_forget();
    for (int k = WIN / 2 - AR_R0; k < WIN / 2 + AR_R0; k++)
        for (int i = WIN / 2 - AR_R0; i < WIN / 2 + AR_R0; i++) load_column(ox + i, oz + k, i, k);
    ar.on = ar_walls = true; ar.r = AR_R0; ar.nr = AR_R0 + 1; ar.k = WIN / 2 - ar.nr; ar.i = ar.k;
    ld.on = true; ld.k = 0; ld.done = 0; ld.nb = 0; ld.made = false;
    ar_done_box();
    ld_plan();
}
bool world_arriving(void) { return ar.on; }
bool world_load_active(void) { return ld.on; }             /* (the whole window is not made yet, drawn or not) */

static void ld_apply(void)                                 /* the batch the job made is finished; the next is picked */
{
    if (!ld.on) return;
    if (ld.nb) {
        if (!ld.made) ld_make();                           /* (a host that never calls game_job) */
        for (int i = 0; i < ld.nb; i++) {
            int k = ld.slot[i];
            world_work += 30;
            gen_look = ld.lw[i] & 15; gen_wet = ld.lw[i] >> 4;
            column_tail(ox + k % WIN, oz + k / WIN, k);
        }
        ld.done += ld.nb; ld.nb = 0;
    }
    if (ar.on) {
        uint16_t sl = 0;
        int k0 = ar.k, i0 = ar.i;
        if (!ar_pick(&sl)) {                               /* the ring is all in: the square is one ring larger */
            ar.r = ar.nr++;
            ar_done_box();
            if (!ar.on) { ld.on = false; return; }
            ar.k = WIN / 2 - ar.nr; ar.i = ar.k;
        } else { ar.k = k0; ar.i = i0; }
        ld_plan();
        return;
    }
    if (ld.k < WIN * WIN) { ld_plan(); return; }
    ld.on = false;
    update_near(ox, oz, ox + WIN - 1, oz + WIN - 1);
    near_n = 0;
    recompute_top();
    if (light_near(ox, oz, ox + WIN - 1, oz + WIN - 1)) relight(ox, 0, oz, ox + WIN - 1, WH - 1, oz + WIN - 1);
    world_ver++;
}

void world_load_finish(void) { while (ld.on) ld_apply(); }


static void water_wake(int x, int y, int z, int old, int b);

bool set_block(int x, int y, int z, int b)
{
    if (y < 0 || y >= WH || !in_window(x, z)) return false;
    int col = col_of(x, z);
    if (y >= DL && cell_of(b) != AIR && !vox_wr(col, y)) return false;   /* (the cell's slab, taken before anything is written: a full pool refuses the block, the caller's "can't place" answer) */
    if (!edit_set(x, y, z, b)) return false;
    int old = cell_id(vox_at(col, y)), was_cell = vox_at(col, y);
    vox_set(col, y, cell_of(b));
    int h = colh[col];
    update_colh(col);
   
    if (colh[col] != h) update_near(x, z, x, z);
    if (b != AIR && y + 1 > top) top = y + 1;              /* keeps the sky early-out exact */
    if (((bflag[old] | bflag[b]) & F_LIGHT) || light_near(x, z, x, z)) {   /* the write cleared its light */
        if (!(bflag[old] & F_LIGHT) && (bflag[b] & F_LIGHT) && !((code_flags(was_cell) ^ code_flags(vox_at(col, y))) & F_OPAQUE) && (lw_used < LW_BUDGET || pa_n < PA_N)) {
            /* a light lit where the light passed as it does now: it adds its own and takes nothing from the others' */
            if (lw_used < LW_BUDGET) lw_used += flood(x, y, z, x - LIGHT_R, y - LIGHT_R, z - LIGHT_R, x + LIGHT_R, y + LIGHT_R, z + LIGHT_R, false);
            else { pa[pa_n].x = (int16_t)x; pa[pa_n].y = (int16_t)y; pa[pa_n].z = (int16_t)z; pa_n++; }
        } else {
            ld_mark(x - LIGHT_R, z - LIGHT_R, x + LIGHT_R, z + LIGHT_R);                  /* tile by tile as the frames' budgets allow */
            light_run();
        }
    }
    world_ver++;
    water_wake(x, y, z, old, b);
    return true;
}

bool set_wall_torch(int x, int y, int z, int wall)
{
    if (!set_block(x, y, z, TORCH)) return false;
    edit_t *e = edit_find(x, y, z);
    if (e) { e->b = (uint8_t)(WTORCH + wall); edit_changed(e); }
    return true;
}

/* Both halves or none: the room for both edits is checked first, so a full
 * edit table cannot leave half a door. */
bool set_door(int x, int y, int z, int s)
{
    if (y < 1 || y + 1 >= WH || !in_window(x, z)) return false;
    int need = !edit_find(x, y, z) + !edit_find(x, y + 1, z);
    if (need && (edits_unsaved() + need > dirty_max() || nedits + need > LK_EDIT_CAP) && edits_room(0) < 0) return false;   /* both halves or none: the room for both first (one region goes to flash if need be) */
    if (need && nedits + need > LK_EDIT_CAP) {             /* the table is full of saved changes: forget them (the flash has them), read the window's back */
        evict_clean(0, 0, true);
        window_regions_read();
        if (nedits + need > LK_EDIT_CAP) shed_plain();     /* (a big region's plain blocks stay on the flash: room for the door) */
        if (nedits + need > LK_EDIT_CAP) return false;
    }
    for (int k = 0; k < 2; k++) {
        set_block(x, y + k, z, DOOR);
        edit_t *d = edit_find(x, y + k, z);
        d->b = (uint8_t)(WDOOR + s);
        edit_changed(d);
    }
    return true;
}

/* A cell back to air, even outside the window (a grave far away). Without
 * keep_edit the cell was generated air, so its edit goes too: nothing stays. */
void cell_clear(int x, int y, int z, bool keep_edit)
{
    edit_t *e;
    if (in_window(x, z)) set_block(x, y, z, AIR);
    else if ((e = edit_find(x, y, z))) { e->b = AIR; edit_changed(e); }
    if (!keep_edit && (e = edit_find(x, y, z))) edit_drop(e);
}

/* Open, closed: only the edits change (the cell stays DOOR, light and height map stay). */
void door_set_state(int x, int y, int z, int s)
{
    y = door_low(x, y, z);
    for (int k = 0; k < 2; k++) {
        edit_t *e = get(x, y + k, z) == DOOR ? edit_find(x, y + k, z) : 0;
        if (!e || e->b == WDOOR + s) continue;
        e->b = (uint8_t)(WDOOR + s);
        edit_changed(e);
    }
    world_ver++;
}

void door_remove(int x, int y, int z)
{
    y = door_low(x, y, z);
    for (int k = 1; k >= 0; k--)
        if (get(x, y + k, z) == DOOR) set_block(x, y + k, z, AIR);   /* the cell has an edit: this cannot fail */
}

/* ---------- things that grow ---------- */

static void put(int x, int y, int z, int b) { if (y < BUILD_TOP && get(x, y, z) == AIR) set_block(x, y, z, b); }

static int tree_top(int x, int y, int z) { return y + 3 + (int)(hash4(x, y, z, 72) % 2); }

static bool tree_room(int x, int y, int z)
{
    int t = tree_top(x, y, z);
    if (t + 2 >= BUILD_TOP) return false;
    for (int yy = y + 1; yy <= t + 2; yy++) if (get(x, yy, z) != AIR) return false;
    return true;
}

void grow_tree(int x, int y, int z)
{
    int t = tree_top(x, y, z);
    if (!tree_room(x, y, z)) return;
    for (int dz = -2; dz <= 2; dz++)
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx, adz = dz < 0 ? -dz : dz;
            if (adx < 2 || adz < 2) { put(x + dx, t - 1, z + dz, LEAVES); put(x + dx, t, z + dz, LEAVES); }
            if (adx <= 1 && adz <= 1) put(x + dx, t + 1, z + dz, LEAVES);
            if (adx + adz <= 1) put(x + dx, t + 2, z + dz, LEAVES);
        }
    for (int yy = y; yy <= t; yy++) set_block(x, yy, z, LOG);
}

/* ---------- flowing water ----------
 * Minecraft's rules: a source (level 0: the sea, or a source made here) feeds
 * level 1 beside it, each step sideways adds one, level 7 is the last; water
 * with an open cell under it falls (level 8) instead of spreading, and lands
 * as if it were a source. A cell between two sources with something under it
 * becomes a source. Water moves one step every 5 ticks (4 cells a second).
 * Only cells near a change are looked at: a queue of cells to update, filled
 * by set_block, plus a sweep through the flowing cells (a slice each frame,
 * all of them in about 2 s) that finishes what a full queue dropped, the
 * window cut or a load stopped. */
#define WATER_SPARE 512                    /* edits water leaves for the player */
#ifndef LK_WATER_EDITS                     /* at most this many edits hold water: a flood stops there */
#define LK_WATER_EDITS 1024
#endif

static void wq_push(int x, int y, int z)
{
    if (wq_n == WQ_N) return;              /* dropped: the sweep catches it */
    wq[(wq_head + wq_n++) % WQ_N] = (wcell_t){(int16_t)x, (int16_t)z, (uint8_t)y, 0};
}

static const int8_t wside[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

/* A spring made with its column: look at the air round it, once, so it runs down its hill as a poured source does. */
static void water_spring_wake(int x, int y, int z)
{                                          /* (its neighbours may not be loaded yet: they are looked at, not tested, here) */
    wq_push(x, y - 1, z);
    for (int k = 0; k < 4; k++) wq_push(x + wside[k][0], y, z + wside[k][1]);
}

static int wlevel(int x, int y, int z)     /* of a WATER cell: 0 source, 1..7, 8 falling */
{
    const edit_t *e = edit_find(x, y, z);
    return e && e->b > WFLOW ? e->b - WFLOW : 0;
}

static bool wet(int x, int y, int z) { int b = get(x, y, z); return b == AIR || b == WATER; }

/* Which way the water in a cell runs, one of 8 ways as a unit vector (0, 0 when still): toward lower
 * water or open cells beside it, as Minecraft's flow. The current that carries the player. */
void water_flow(int x, int y, int z, float *fx, float *fz)
{
    int h = water_h16(x, y, z), vx = 0, vz = 0;
    for (int k = 0; k < 4; k++) {
        int nx = x + wside[k][0], nz = z + wside[k][1], b = get(nx, y, nz);
        if (b != WATER && b != AIR) continue;
        int d = h - (b == WATER ? water_h16(nx, y, nz) : 0);
        vx += d * wside[k][0]; vz += d * wside[k][1];
    }
    float r = vx && vz ? 0.7071f : 1.0f;      /* one of 8 ways (no libm here) */
    *fx = (float)((vx > 0) - (vx < 0)) * r; *fz = (float)((vz > 0) - (vz < 0)) * r;
}

/* Water that cannot fall spreads sideways: something under it, or a source. */
static bool water_rests(int x, int y, int z)
{
    int b = get(x, y - 1, z);
    return b != AIR && (b != WATER || wlevel(x, y - 1, z) == 0);
}

/* Which ways (bits by wside) water spreading from a cell goes, as Minecraft's:
 * toward the nearest place it can fall (open below), along open cells up to
 * WSEEK blocks away; all ways when there is none that near. Only new water
 * follows it: water already there stays, as in Minecraft. Remembered for the
 * step, as the cells around ask again. */
#define WSEEK 5                            /* the cell beside, then up to 4 more */
#define WSPAN (2 * WSEEK + 1)
#define WSEEKS 32                          /* searches a step at most: the rest wait a step (a big flood's frame stays short) */
static int wseeks;
static struct { int16_t x, z; uint8_t y, dirs; uint16_t step; } wmemo[64];   /* this step's answers */
static uint16_t wseen[WSPAN * WSPAN], wwhen[WSPAN * WSPAN], wstamp;   /* dist << 4 | first ways; this search's when wwhen is wstamp */
static bool wopen(int x, int y, int z) { int b = get(x, y, z); return b == AIR || (b == WATER && wlevel(x, y, z)); }
static bool wdrop(int x, int y, int z) { int b = get(x, y, z); return (b == AIR || b == WATER) && !water_rests(x, y, z); }
/* Any place to fall that near? Most water has none: a quick look before the search. */
static bool drop_near(int x, int y, int z)
{
    for (int dx = -WSEEK; dx <= WSEEK; dx++) {
        int r = WSEEK - (dx < 0 ? -dx : dx);
        for (int dz = -r; dz <= r; dz++)
            if ((dx || dz) && wdrop(x + dx, y, z + dz)) return true;
    }
    return false;
}

/* The search: open cells out from the cell, one distance at a time; the first with a drop wins. */
static int seek_drop(int x, int y, int z)
{
    uint8_t q[WSPAN * WSPAN];
    int n = 0, dirs = 15;
    if (++wstamp == 0) { memset(wwhen, 0, sizeof wwhen); wstamp = 1; }
    wwhen[WSEEK * WSPAN + WSEEK] = wstamp; wseen[WSEEK * WSPAN + WSEEK] = 0;   /* not back through itself */
    for (int k = 0; k < 4; k++) {
        int i = (WSEEK + wside[k][0]) * WSPAN + WSEEK + wside[k][1];
        if (!wopen(x + wside[k][0], y, z + wside[k][1])) continue;
        wwhen[i] = wstamp; wseen[i] = (uint16_t)(1 << 4 | 1 << k); q[n++] = (uint8_t)i;
    }
    for (int lo = 0, d = 1; lo < n; d++) {
        int hi = n, fall = 0;
        for (int j = lo; j < hi; j++) {
            int i = q[j];
            if (wdrop(x + i / WSPAN - WSEEK, y, z + i % WSPAN - WSEEK)) fall |= wseen[i] & 15;
        }
        if (fall) { dirs = fall; break; }
        if (d == WSEEK) break;
        for (int j = lo; j < hi; j++) {
            int i = q[j], dx = i / WSPAN - WSEEK, dz = i % WSPAN - WSEEK;
            for (int k = 0; k < 4; k++) {
                int ex = dx + wside[k][0], ez = dz + wside[k][1];
                if ((ex < 0 ? -ex : ex) + (ez < 0 ? -ez : ez) > WSEEK) continue;
                int e = (ex + WSEEK) * WSPAN + ez + WSEEK;
                if (wwhen[e] == wstamp) { if (wseen[e] >> 4 == d + 1) wseen[e] |= wseen[i] & 15; continue; }   /* ties: both ways */
                if (!wopen(x + ex, y, z + ez)) continue;
                wwhen[e] = wstamp; wseen[e] = (uint16_t)((d + 1) << 4 | (wseen[i] & 15)); q[n++] = (uint8_t)e;
            }
        }
        lo = hi;
    }
    return dirs;
}

/* -1: no searches left this step (ask again next step). */
static int water_dirs(int x, int y, int z)
{
    unsigned m = ((unsigned)x * 7u + (unsigned)z * 13u + (unsigned)y * 3u) & 63;
    uint16_t st = (uint16_t)(wstep << 1 | 1);  /* never 0: an answer never set */
    if (wmemo[m].step == st && wmemo[m].x == x && wmemo[m].z == z && wmemo[m].y == y) return wmemo[m].dirs;
    if (wseeks >= WSEEKS) return -1;
    wseeks++;
    int dirs = drop_near(x, y, z) ? seek_drop(x, y, z) : 15;
    wmemo[m].x = (int16_t)x; wmemo[m].z = (int16_t)z; wmemo[m].y = (uint8_t)y; wmemo[m].dirs = (uint8_t)dirs; wmemo[m].step = st;
    return dirs;
}

/* set_block for water coming or going in an open cell (b AIR or WATER, eb what
 * its edit holds). Light passes water as it passes air, so the cell keeps its
 * light and nothing is relit, and the height map does not change. When the
 * cell is as generated again (dried up, or a source where the sea was) its
 * edit is dropped, so water does not use up the edit table for good. */
static void water_set(int x, int y, int z, int b, int eb)
{
    if (y >= DL && b != AIR && !vox_wr(col_of(x, z), y)) return;   /* (the pool is full: the water stays where it was) */
    edit_t *e = edit_find(x, y, z);
    bool generated = false;
    if (eb == AIR || eb == WATER) {
        uint8_t c[WH];
        gen_column(x, z, c);
        generated = cell_id(c[y]) == eb;
    }
    if (generated) { if (e) edit_drop(e); }
    else if (b == WATER && !(e && wet_edit(e->b)) && nwater >= LK_WATER_EDITS) return;
    else if (e) { nwater += wet_edit(eb) - wet_edit(e->b); e->b = (uint8_t)eb; edit_changed(e); }
    else if (nedits >= LK_EDIT_CAP - WATER_SPARE || !edit_set(x, y, z, eb)) return;
    if (eb > WFLOW) wcol_set(col_of(x, z), true);
    uint8_t none = 0, *v = y >= DL && !slab_of[col_of(x, z)] ? &none : vox_wr(col_of(x, z), y);   /* (no slab and no block: nothing to write) */
    int old = cell_id(*v);
    if (old != b) ctop_mark(col_of(x, z));   /* (the sun map: a block of any kind came or went) */
    *v = (uint8_t)((*v & ~BM) | b);
    if (b != AIR && y + 1 > top) top = y + 1;
    if (old != b) {                                        /* water came or went: the column's highest block */
        int col = col_of(x, z);
        if (b != AIR) { if (y + 1 > ctop[col]) { ctop[col] = (uint8_t)(y + 1); ctop_mark(col); } }
        else if (y + 1 == ctop[col]) update_colh(col);
       
    }
    world_ver++;
    water_wake(x, y, z, old, b);
}

#define W_DRY   0xFF                       /* wcell_t.want: dry up (-1) */
#define W_KEEP  0xFE                       /* stays as it is */
#define W_LATER 0xFD                       /* no searches left this step: the next one */

/* What a cell becomes: -1 dry, 0 source, 1..7, 8 falling, or W_KEEP / W_LATER.
 * Changes nothing: a step works out all its cells first, from the world as the
 * step found it, then changes them, so water moves one block a step, as in
 * Minecraft (a cell changed earlier in the step does not feed the next). */
static int water_want(int x, int y, int z)
{
    if (y < 1 || y >= BUILD_TOP || !in_window(x - 1, z - 1) || !in_window(x + 1, z + 1)) return W_KEEP;   /* edge: its feed may be outside */
    int b = get(x, y, z);
    if (b != AIR && b != WATER) return W_KEEP;
    int cur = b == AIR ? -1 : wlevel(x, y, z), want = -1;
    if (cur == 0) return W_KEEP;           /* sources stay */
    if (get(x, y + 1, z) == WATER) want = 8;
    else {
        int best = 8, src = 0;
        for (int k = 0; k < 4; k++) {
            int nx = x + wside[k][0], nz = z + wside[k][1];
            if (get(nx, y, nz) != WATER) continue;
            int l = wlevel(nx, y, nz);
            src += l == 0;
            if (!water_rests(nx, y, nz)) continue;
            int give = l == 0 || l == 8 ? 1 : l + 1;
            if (give >= best) continue;
            if (b == AIR) {
                int dirs = water_dirs(nx, y, nz);
                if (dirs < 0) return W_LATER;
                if (!(dirs & 1 << (k ^ 1))) continue;  /* it runs another way, toward a drop */
            }
            best = give;
        }
        if (src >= 2 && water_rests(x, y, z)) want = 0;
        else if (best < 8) want = best;
    }
    return want == cur ? W_KEEP : want;
}

static void water_apply(int x, int y, int z, int want)
{
    int b = get(x, y, z);
    if (b != AIR && b != WATER) return;
    int cur = b == AIR ? -1 : wlevel(x, y, z);
    if (cur == 0 || want == cur) return;   /* sources stay; or done already (it was queued twice) */
    if (b == AIR && (want == 1 || (want == 8 && wlevel(x, y + 1, z) == 0)) && wstep - whoosh_step > 6) {
        float px = (float)x + 0.5f - P.x, py = (float)y - P.y, pz = (float)z + 0.5f - P.z;
        if (px * px + py * py + pz * pz < 100) { sfx_at(SFX_GUSH, (float)x + 0.5f, (float)y, (float)z + 0.5f); ping_at(PING_GUSH, (float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f); whoosh_step = wstep; }   /* a sea or a source breaks through */
    }
    int eb = want < 0 ? AIR : want ? WFLOW + want : WATER;
    if (b == WATER && want > 0) {          /* only the level changes: the cell stays WATER */
        edit_t *w = edit_find(x, y, z);
        w->b = (uint8_t)eb;
        edit_changed(w);
        world_ver++;                       /* it looks lower or higher */
        wq_push(x, y - 1, z);
        for (int k = 0; k < 4; k++) wq_push(x + wside[k][0], y, z + wside[k][1]);
        return;
    }
    water_set(x, y, z, want < 0 ? AIR : WATER, eb);
}

/* A block changed: if water is involved, the cell and its open neighbours need a look. */
static void water_wake(int x, int y, int z, int old, int b)
{
    static const int8_t nb[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    bool near = old == WATER || b == WATER;
    for (int k = 0; k < 6 && !near; k++) near = get(x + nb[k][0], y + nb[k][1], z + nb[k][2]) == WATER;
    if (!near) return;
    wq_push(x, y, z);
    for (int k = 0; k < 6; k++)
        if (wet(x + nb[k][0], y + nb[k][1], z + nb[k][2])) wq_push(x + nb[k][0], y + nb[k][1], z + nb[k][2]);
    if (get(x, y + 1, z) == WATER)         /* the water above may rest on it now, or fall */
        for (int k = 0; k < 4; k++) if (wet(x + wside[k][0], y + 1, z + wside[k][1])) wq_push(x + wside[k][0], y + 1, z + wside[k][1]);
}

static void water_tick(uint32_t frame)
{
    wanim = frame >> 2;
    if (frame * WATER_HZ % TARGET_FPS < WATER_HZ) {   /* one step: what was queued before it */
        wstep++;
        wseeks = 0;
        int n = wq_n;
        for (int i = 0; i < n; i++) {
            wcell_t *c = &wq[(wq_head + i) % WQ_N];
            int w = water_want(c->x, c->y, c->z);
            c->want = (uint8_t)(w < 0 ? W_DRY : w);
        }
        for (; n > 0; n--) {                   /* then the changes (new cells to look at go after these) */
            wcell_t c = wq[wq_head];
            wq_head = (wq_head + 1) % WQ_N; wq_n--;
            if (c.want == W_LATER) wq_push(c.x, c.y, c.z);
            else if (c.want != W_KEEP) water_apply(c.x, c.y, c.z, c.want == W_DRY ? -1 : c.want);
        }
    }
    /* the sweep: 64 edits a frame (the whole table in about 2 s), into the queue's free half */
    for (int k = 0; k < 64 && nedits && wq_n <= WQ_N / 2; k++) {
        if (sweep_i >= nedits) sweep_i = 0;
        const edit_t *e = &edits[sweep_i++];
        if (e->b <= WFLOW || !in_window(edit_x(e), edit_z(e))) continue;
        int x = edit_x(e), y = e->y, z = edit_z(e);
        wq_push(x, y, z);
        if (get(x, y - 1, z) == AIR) wq_push(x, y - 1, z);
        for (int d = 0; d < 4; d++)
            if (get(x + wside[d][0], y, z + wside[d][1]) == AIR) wq_push(x + wside[d][0], y, z + wside[d][1]);
    }
}

/* Bare dirt on top of a column turns to grass when grass is in the 3x3 columns around it,
 * from 3 blocks below to 1 above (as in Minecraft). Samples 8 columns a second: a burn's 400 blocks are green
 * again in about a game day (two weeks of the year), as a prairie greens two to three weeks after its fire. */
static bool grass_open(int x, int y, int z)    /* air, a flower or a plant above: not water */
{
    int b = get(x, y, z);
    return b != WATER && !(bflag[b] & F_OPAQUE);
}

static void grass_tick(uint32_t frame)
{
    for (int i = 0; i < 8; i++) {
        uint32_t r = hash4((int)frame, i, 0, 73);
        int x = ox + (int)(r % WIN), z = oz + (int)((r >> 8) % WIN);
        int y = colh_at(x, z) - 1;
        if (y < 1 || get(x, y, z) != DIRT || !grass_open(x, y + 1, z)) continue;
        for (int k = 0; k < 9; k++) {
            int nx = x + k % 3 - 1, nz = z + k / 3 - 1;
            if (k == 4 || !in_window(nx, nz)) continue;
            int ny = colh_at(nx, nz) - 1;
            if (ny >= y - 3 && ny <= y + 1 && get(nx, ny, nz) == GRASS && grass_open(nx, ny + 1, nz)) {
                set_block(x, y, z, GRASS);
                break;
            }
        }
    }
}

/* Irrigated farmland (as Minecraft's): water within 4 blocks of the field, level with it or the ground under it.
   A wet field is what the look shows (render.c farm_look) and what ripens in 60 s instead of 120. */
bool farm_wet(int x, int y, int z)
{
    for (int dz = -4; dz <= 4; dz++)
        for (int dx = -4; dx <= 4; dx++) if (get(x + dx, y, z + dz) == WATER || get(x + dx, y + 1, z + dz) == WATER) return true;
    return false;
}

/* Once a second: a crop on wet farmland grows a stage on its own beat every 40 s, on dry farmland every 80 s (each crop's
   beat starts at its own second, so a wet one ripens in 40-80 s, 60 on average, a dry one in 80-160, 120 on average;
   an edit has no spare byte for a planting time). A sapling grows in two minutes. Nothing wilts, rots or drowns, and a
   ripe crop stays ripe. */
#define CROP_BEAT 40
static uint8_t crop_ripe;                                  /* crops that ripened since the last world_crops_take */
void world_crops_take(int *ripe) { *ripe = crop_ripe; crop_ripe = 0; }
/* The first raid needs a field before the player owns one (PLAN 20): five ripe wheat in a row, 5 to 12 blocks off,
   ahead of the start if the ground there is flat and bare, else to a side. No such ground: no wheat. */
void world_wild_wheat(float px, float pz, float yaw)
{
    for (int t = 0; !spawn_no_wheat && t < 2 * 8 * 8; t++) {
        int len = t < 8 * 8 ? 5 : 3;                  /* rough ground: a shorter row */
        float a = yaw + (float)((t % 64 / 8 + 1) / 2) * (t / 8 & 1 ? 0.6f : -0.6f), d = 7.0f + (float)(t % 8);
        float fx = fcos(a), fz = fsin(a);
        int x[5], z[5], y = 0, k = 0;
        for (; k < len; k++) {
            x[k] = ffloor(px + fx * d - fz * (float)(k - len / 2)); z[k] = ffloor(pz + fz * d + fx * (float)(k - len / 2));
            int h = colh_at(x[k], z[k]);
            if (!k) y = h;
            if (h - colh_at(ffloor(px), ffloor(pz)) > 2 || colh_at(ffloor(px), ffloor(pz)) - h > 2 || h != y || !in_window(x[k], z[k]) || (get(x[k], h - 1, z[k]) != GRASS && get(x[k], h - 1, z[k]) != DIRT) || get(x[k], h, z[k]) != AIR) break;
        }
        if (k < len) continue;
        for (k = 0; k < len; k++) set_block(x[k], y, z[k], CROP2);
        return;
    }
}

void world_lantern(float px, float pz, float yaw)
{
    for (int t = 0; t < 32; t++) {
        float a = yaw + (t & 1 ? -1.0f : 1.0f) * (0.35f + 0.08f * (float)(t / 2)), d = 4.0f + (float)(t % 4);
        int x = ffloor(px + fcos(a) * d), z = ffloor(pz + fsin(a) * d), y = colh_at(x, z);
        if (!in_window(x, z) || get(x, y - 1, z) == WATER || get(x, y, z) != AIR || get(x, y + 1, z) != AIR) continue;
        set_block(x, y, z, LOG); set_block(x, y + 1, z, TORCH);
        return;
    }
}

int world_ripe_near(int x, int y, int z, int r, int *cx, int *cz)
{
    int n = 0, best = 2 * r * r + 1;
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (e->b != CROP2 || (int)e->y != y) continue;
        int dx = edit_x(e) - x, dz = edit_z(e) - z;
        if (dx < -r || dx > r || dz < -r || dz > r) continue;
        n++;
        if (dx * dx + dz * dz < best) { best = dx * dx + dz * dz; *cx = x + dx; *cz = z + dz; }
    }
    return n;
}

void world_tick(uint32_t frame)
{
    water_tick(frame);
    if (frame % TARGET_FPS) return;
    grass_tick(frame / TARGET_FPS);
    uint32_t sec = frame / TARGET_FPS;
    int n = nedits;
    for (int i = 0; i < n; i++) {
        edit_t *e = &edits[i];
        if (e->b != CROP0 && e->b != CROP1 && e->b != SAPLING) continue;
        if (!in_window(edit_x(e), edit_z(e))) continue;
        int x = edit_x(e), z = edit_z(e);
        uint32_t ph = hash4(x, e->y, z, 71) % (2 * CROP_BEAT);   /* this crop's own beat */
        if (e->b == SAPLING) { if (hash4(x, e->y + (int)frame, z, 71) % 120 == 0) grow_tree(x, e->y, z); continue; }
        if ((sec + ph) % CROP_BEAT) continue;
        if ((sec + ph) % (2 * CROP_BEAT) && !farm_wet(x, e->y - 1, z)) continue;   /* a dry field takes every second beat */
        if (e->b == CROP1) { if (crop_ripe < 255) crop_ripe++; }
        set_block(x, e->y, z, e->b + 1);
    }
}

/* Real days passed since the last save: crops ripen, saplings near the player grow. */
void world_grow_away(uint32_t days, int *crops, int *trees)
{
    *crops = *trees = 0;
    if (!days) return;
    int n = nedits;
    for (int i = 0; i < n; i++) {
        edit_t *e = &edits[i];
        if (e->b == CROP0 || e->b == CROP1) {
            if (in_window(edit_x(e), edit_z(e))) set_block(edit_x(e), e->y, edit_z(e), CROP2);
            else { e->b = CROP2; edit_changed(e); }
            ++*crops;
        } else if (e->b == SAPLING && in_window(edit_x(e), edit_z(e))) {
            grow_tree(edit_x(e), e->y, edit_z(e));
            *trees += get(edit_x(e), e->y, edit_z(e)) != SAPLING;
        }
    }
}

int world_away_years(uint32_t days) { return days / AWAY_YEAR_D > AWAY_MAX ? AWAY_MAX : (int)(days / AWAY_YEAR_D); }

/* World years passed while the player was away: the wild comes back over what they made, as over an old field (bare
   soil grassed over in its first year, moss on stone over a few, as damp as the land is), and the field goes on to a
   wood (WORLD.md rule 24): in the years after its grass, young trees come up on it from the seeds blown and carried
   in, soonest in a forest's climate. Shown, not told: the returning player finds their walls green and saplings in
   their field. Backwards: a block now as the land made it drops its edit, and the last edit, already seen, moves into
   its place. Returns the young trees. */
int world_overgrow(int years, int *grass, int *moss)
{
    int young = 0;
    *grass = *moss = 0;
    for (int i = nedits - 1; i >= 0 && years > 0; i--) {
        edit_t *e = &edits[i];
        int x = edit_x(e), z = edit_z(e), y = e->y, to, q;   /* q: of 1000, the chance a year */
        if (e->b == DIRT || edit_block(e->b) == FARMLAND) {
            const edit_t *u = edit_find(x, y + 1, z);
            if ((in_window(x, z) ? get(x, y + 1, z) : u ? u->b : AIR) != AIR) continue;   /* grass needs the light */
            to = GRASS; q = 800;
        } else if (e->b == COBBLE) {
            static const int16_t mq[4] = {250, 0, 150, 400};  /* by zone: plains, desert, cold, forest */
            to = MOSSY; q = mq[climate_zone(x, z)];
        } else continue;
        int keep = 1000;
        for (int k = 0; k < years; k++) keep = keep * (1000 - q) / 1000;
        if ((int)(hash4(x, y, z, 83 + M.aged) % 1000) < keep) continue;   /* a new roll each return */
        if (to == GRASS) ++*grass; else ++*moss;
        if (!in_window(x, z)) { e->b = (uint8_t)to; edit_changed(e); continue; }
        set_block(x, y, z, to);
        if (to != GRASS || years < 2 || hash4(x, 0, z, 95) % 6) continue;   /* a young tree's room: one cell in 6 */
        static const int16_t tq[4] = {15, 0, 10, 40};       /* of 1000 a year after the grass, by zone (old fields: woody in 5-20 years where it is wet) */
        int bare = 1000;
        for (int k = 1; k < years; k++) bare = bare * (1000 - tq[climate_zone(x, z)]) / 1000;
        if ((int)(hash4(x, y, z, 96 + M.aged) % 1000) >= bare && tree_room(x, y + 1, z)) { set_block(x, y + 1, z, SAPLING); young++; }
    }
    return young;
}

/* What world_grow_away would grow if the player came back another day (only what it surely will). */
void world_waiting(int *crops, int *saplings)
{
    *crops = *saplings = 0;
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (e->b == CROP0 || e->b == CROP1) ++*crops;
        else if (e->b == SAPLING && in_window(edit_x(e), edit_z(e)) && tree_room(edit_x(e), e->y, edit_z(e))) ++*saplings;
    }
}


size_t world_ram(void) { return sizeof crop_ripe + sizeof vox + sizeof vup + sizeof slab_of + sizeof slab_map + sizeof colh + sizeof clook + sizeof cwet + sizeof pend + sizeof pend_n + sizeof job + sizeof job_n + sizeof job_made + sizeof ctop + sizeof ctop_bits + sizeof ctop_any + sizeof near_q + sizeof colhd + sizeof edits + sizeof ebucket + sizeof edit_cx + sizeof edit_cz + sizeof ecn + sizeof edirty + sizeof esaved + sizeof rload + sizeof tomb + sizeof lq + sizeof lvis + sizeof lt_buf + sizeof ld_bits + sizeof pa + sizeof pa_n + sizeof hl + sizeof wq + sizeof wcol +
                              sizeof wmemo + sizeof wseen + sizeof wwhen + sizeof hi_tx + sizeof hi_tz + sizeof hi_known + sizeof hi_bit + sizeof hi_seed + sizeof ld + sizeof ar + sizeof ar_walls + sizeof ar_catch + sizeof ar_strip + 4 * sizeof ar_sx0 + sizeof world_fog + sizeof world_progressive
#if LK_FAR
    + sizeof fj + sizeof fj_n + sizeof fj_made + sizeof far_g + sizeof far_cx0 + sizeof far_cz0 + LK_FAR2 * (2 * sizeof(int) + 3 * sizeof(bool) + sizeof(uint16_t)) + sizeof far_top + sizeof far_made + sizeof far_busy + sizeof far_cur + sizeof far_age + sizeof far_seed + 2 /* far_step: stale, burst, lag */
#endif
    ; }
