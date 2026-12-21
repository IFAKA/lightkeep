/*
 * signs.c - signs of life (ALIVE.md step 5): a walker in a real place meets far more of what animals left than of
 * the animals: deer leave 13 to 34 dung piles a day each (Rogers 1987; the PELLET review, Camargo-Sanabria 2014)
 * that last weeks where it is wet and months where it is dry, so even a few deer leave one in every 50 square
 * metres; a rabbit keeps about 1.6 holes (Williams 1995), clustered in warrens. Here each 2x2 square round the
 * player holds at most one sign, from a hash and the living land (eco.c), nothing stored:
 *
 *   dung    the cell's grazers x how long it lasts (twice as long in the dry, half in the wet); a big kind's a heap,
 *           a small one's pellets
 *   scat    a fox's, from the cell's hunters, on a raised spot (foxes mark the conspicuous ones)
 *   prints  in snow on the ground, or in soaked dirt or sand: the grazers' line of steps
 *   holes   a warren's, where the small kind is, at the foot of a slope
 *   nests   under a crown, as many as a wood's breeding birds and their old nests (one a 1,200 square metres)
 *   a kill  where a fox caught one: its fur for two days, a crow at it the first
 */
#include <string.h>
#include "lightkeep.h"

static int16_t bx = INT16_MIN, bz;         /* the player's grid square at the last tick */
static uint8_t cave_on;                    /* the player is under a roof: the cave floors' signs (dens.c) */
static uint8_t wet;                        /* there: 1 snow on the ground, 2 soaked ground */
static int16_t kx, kz;                     /* the kill */
static uint16_t kt;                        /* when, in 64ths of a day (0 none) */
static uint8_t kboar;
static int16_t mx = INT16_MIN, mz;         /* the last square met (trail) */
#define WORM_K    16384                    /* per 65536: a quarter of the squares at the best */
#define WORM_SLOT 4                        /* 64ths of a day a worm keeps its square */
#define WORM_LIT  4                        /* a placed light this strong (5 or 6 blocks from a torch): none */
static uint8_t wwet;                       /* worms (below): where the player is, 0 none come up, 1 soaked, 2 rain */
static struct { int16_t gx, gz; uint16_t t; } took[4];   /* worm squares picked bare: when (now64, 0 none) */
static int16_t wmx = INT16_MIN, wmz;       /* the last worm square walked by (trail) */
static struct { int16_t cx, cz; uint8_t g, hu; } cc[4];
static uint8_t cc_n, cc_on;
/* The signs found, kept: a sign is a fact of its square (world, the land's counts, the hour), so the 169 squares are not worked out every frame (1.07 ms of the Pico's plan):
   each frame redoes the squares of one of 8 stripes (gx + 3 gz) & 7 (about 21), so a sign shows up to 8 frames late (0.27 s) and goes as late. 8 B a sign, SIGN_CACHE of them (the board image has no room for more). */
static struct { uint8_t gx, gz, kind, ld, ox, oz; int16_t y; } sc[SIGN_CACHE];   /* gx, gz: mod 256 (the disk is 13 wide); ld: look | dir << 2; ox, oz: 64ths of a block from the square's corner; y: 32nds */
static uint8_t sc_n, sc_ph, sc_cold = 1;
static uint16_t sc_h;                      /* what the kept ones are: signs_sig, so the view redraws when one shows up or goes */
static int sc_gx(int k) { return bx + (int8_t)(sc[k].gx - (uint8_t)bx); }
static int sc_gz(int k) { return bz + (int8_t)(sc[k].gz - (uint8_t)bz); }
static size_t worms_ram(void);
static size_t webs_ram(void);
static void webs_tick(uint32_t frame);
static uint32_t webs_sig(void);
static void webs_clear(void);

static struct { int16_t x, z; uint8_t y, dir; } raids[SIGN_RAIDS];
static uint8_t raids_n;
void signs_raid_clear(void) { raids_n = 0; }
void signs_raid(int x, int y, int z, int dir)
{
    if (raids_n >= SIGN_RAIDS) return;
    raids[raids_n].x = (int16_t)x; raids[raids_n].z = (int16_t)z; raids[raids_n].y = (uint8_t)y; raids[raids_n].dir = (uint8_t)(dir & 7); raids_n++;
}
size_t signs_ram(void) { return sizeof raids + sizeof raids_n + sizeof sc + 5 + dens_sweep_ram() + sizeof cc + sizeof cc_n + sizeof cc_on + sizeof bx + sizeof bz + sizeof wet + sizeof cave_on + sizeof kx + sizeof kz + sizeof kt + sizeof kboar + sizeof mx + sizeof mz + worms_ram() + webs_ram(); }
void signs_clear(void) { sc_n = 0; sc_cold = 1; bx = mx = wmx = INT16_MIN; kt = 0; wwet = 0; cave_on = 0; raids_n = 0; memset(took, 0, sizeof took); webs_clear(); }

static uint16_t now64(void) { return (uint16_t)(1 + (uint32_t)nature_day() * 64 + (uint32_t)((uint64_t)M.tod * 64 / LK_DAY_LEN)); }
static bool ground(int b) { return b == GRASS || b == DIRT || b == SAND || b == SNOW || b == GRAVEL; }

void signs_kill(float x, float z, bool boar) { kx = (int16_t)ffloor(x); kz = (int16_t)ffloor(z); kt = now64(); kboar = boar; }
static int kill_age(void) { return kt ? (uint16_t)(now64() - kt) : 1 << 20; }
bool signs_kill_at(int *x, int *z) { int a = kill_age(); if (a < 2 || a >= 64) return false;   /* after 45 game minutes (crows find a carcass in hours) */
    *x = kx; *z = kz; return true; }

/* An otter's signs (LIFE.md 8b): its spraint, a small dark dropping with fish scales in it, left on a stone or a tuft by the water where it
   fishes, and its slide, a smooth wet groove down a soft bank to the water. A square by water with real fish (the take an otter needs,
   fish_rate: OTTER_RATE and over) rolls up to 12 in 100 (spraint) in proportion to the take, full from twice the otter's need; the slide needs a bank a block over the
   water, dirt, sand or grass, and is half the soft-bank ones. They show where an otter could be, so a walker learns to look. Cold: no storage. */
static __attribute__((noinline)) bool otter_sign(int x, int z, uint32_t h, sign_see_t *o)
{
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    uint32_t ro = hash4(x >> 1, 0x07, z >> 1, 0x0773) & 0xFFFF;
    if (ro >= 8192 || !in_window(x, z)) return false;
    int y = colh_at(x, z), top, wt = -1;
    if (y <= 1 || y >= WH - 2) return false;
    int b = get(x, y - 1, z);
    if (b != STONE && b != GRAVEL && b != GRASS && b != DIRT && b != SAND) return false;
    for (int k = 0; k < 4 && wt < 0; k++) {
        int wx = x + d4[k][0], wz = z + d4[k][1];
        if (get(wx, y - 1, wz) != WATER && get(wx, y - 2, wz) != WATER) continue;   /* (a cheap look first: most banks have none) */
        if (fish_depth(wx, wz, &top) >= 1 && top + 1 >= y - 1 && top + 1 <= y) wt = k;
    }
    if (wt < 0) return false;
    int r = fish_rate(x + d4[wt][0], z + d4[wt][1]);
    if (r < OTTER_RATE || (int)ro * 2 * OTTER_RATE >= 8192 * (r > 2 * OTTER_RATE ? 2 * OTTER_RATE : r)) return false;
    bool slide = (b == DIRT || b == SAND || b == GRASS) && ro % 2 == 0;
    *o = (sign_see_t){(float)x + 0.25f + (float)(h >> 18 & 7) * (0.5f / 8), (float)y + 0.04f, (float)z + 0.25f + (float)(h >> 21 & 7) * (0.5f / 8),
                      (uint8_t)(slide ? SG_SLIDE : SG_SPRAINT), (uint8_t)(b == STONE || b == GRAVEL), (uint8_t)wt};
    if (slide) { o->x = (float)x + 0.5f + (float)d4[wt][0] * 0.3f; o->z = (float)z + 0.5f + (float)d4[wt][1] * 0.3f; }
    return true;
}

/* The grazers and hunters of a 32 x 32 cell, for a sweep of the whole list (render.c add_signs: nothing changes between its squares, and the
   cell's counts are the same for up to 4 cells' worth of 169 squares: 338 eco_counts a frame, 0.5 ms on the Pico, 8 now). Off outside a sweep. */
void signs_sweep(bool on) { cc_on = on; cc_n = 0; dens_sweep(on); }
static void counts(int x, int z, int *g, int *hu)
{
    int cx = x >> 5, cz = z >> 5;
    if (cc_on) {
        for (int k = 0; k < cc_n; k++) if (cc[k].cx == cx && cc[k].cz == cz) { *g = cc[k].g; *hu = cc[k].hu; return; }
    }
    *g = eco_count(x, z, EK_GRAZER); *hu = eco_count(x, z, EK_HUNTER);
    if (cc_on && cc_n < 4) { cc[cc_n].cx = (int16_t)cx; cc[cc_n].cz = (int16_t)cz; cc[cc_n].g = (uint8_t)*g; cc[cc_n].hu = (uint8_t)*hu; cc_n++; }
}

bool signs_square(int gx, int gz, sign_see_t *o)
{
    uint32_t h = hash4(gx, 0x51, gz, 0x5160);
    int roll = (int)(h & 0xFFFF);                  /* of 65536 */
    int x = gx * SIGN_G + (int)(h >> 16 & 1), z = gz * SIGN_G + (int)(h >> 17 & 1), sx, sy, sz;
    if (eco_store_near(&sx, &sy, &sz) && (x - sx) * (x - sx) <= 16 && (z - sz) * (z - sz) <= 16 && in_window(x, z)) {   /* mice at your food: their droppings round it (LIFE.md 9) */
        int m = eco_mice(sx, sz), y = colh_at(x, z);
        if (m > 0 && (int)(hash4(gx, 0x4D, gz, 0x4D1) & 31) < (m > 31 ? 31 : m) && y > 1 && y < WH - 2 && ground(get(x, y - 1, z))) {
            *o = (sign_see_t){(float)x + 0.25f + (float)(h >> 18 & 7) * (0.5f / 8), (float)y + 0.04f, (float)z + 0.25f + (float)(h >> 21 & 7) * (0.5f / 8), SG_DUNG, 0, 0};
            return true;
        }
    }
    if (cave_on && cave_sign(x, z, h, o)) return true;   /* under a roof: guano, its life, pale fungus on the floor (dens.c) */
    { const den_t *dn; if (dens_peek(&dn) && den_sign(x, z, h, o)) return true; }   /* at a den's mouth: bones, prints, a musk stain */
    if (otter_sign(x, z, h, o)) return true;       /* by fish water: an otter's spraint, or its slide down the bank */
    if (roll >= 26000) return false;               /* more than any place's share: done without a look */
    if (!in_window(x, z)) return false;
    int y = colh_at(x, z);
    if (y <= 1 || y >= WH - 2) return false;
    int top = get(x, y - 1, z);
    float fx = (float)x + 0.25f + (float)(h >> 18 & 7) * (0.5f / 8), fz = (float)z + 0.25f + (float)(h >> 21 & 7) * (0.5f / 8);
    *o = (sign_see_t){fx, (float)y + 0.04f, fz, SG_NONE, 0, (uint8_t)(h >> 24 & 7)};
    if (top == LEAVES) {                           /* a nest under the crown: 1 a 300 squares (5-10 pairs a hectare of wood, and old ones) */
        if (roll >= 65536 / 300) return false;
        int k = y - 1, n = 0;
        while (k > 2 && get(x, k - 1, z) == LEAVES && n++ < 8) k--;
        if (get(x, k - 1, z) != AIR) return false;
        o->y = (float)k - 0.14f; o->kind = SG_NEST;
        return true;
    }
    if (!ground(top)) return false;
    int g, hu;
    counts(x, z, &g, &hu);
    int p = 0;
    if (g > 0) {                                   /* (no grazers: no dung, and the moisture is not looked up) */
        int m = climate_at(x, z).m;
        if (m < 0) m = 0; else if (m > 255) m = 255;
        int last = 384 - m;                        /* how long dung lasts, in 256ths of the usual: 1.5 dry .. 0.5 wet */
        p = 5243 * g / 128 * last / 256;
    }                                              /* dung: 0.08 a square at the usual */
    if (p > 20000) p = 20000;
    if (roll < p) {
        o->kind = SG_DUNG; o->look = (uint8_t)(kind_type(eco_trait(x, z, EK_GRAZER, h) & 255) == MOB_BOAR);
        return true;
    }
    roll -= p;
    int s = 983 * hu / 128;                        /* a fox's scat: 0.015 a square, only on a raised spot */
    if (roll < s) {
        bool up = colh_at(x + 1, z) < y || colh_at(x - 1, z) < y || colh_at(x, z + 1) < y || colh_at(x, z - 1) < y;
        if (!up || top == SNOW) return false;
        o->kind = SG_SCAT;
        return true;
    }
    roll -= s;
    bool snow = top == SNOW || (wet == 1 && snow_at(x, z)), mud = wet == 2 && (top == DIRT || top == SAND);
    int t = snow || mud ? 6554 * g / 128 : 0;      /* prints: 0.1 a square in snow or mud */
    if (roll < t) { o->kind = SG_PRINTS; o->look = snow; return true; }
    roll -= t;
    if (roll < 3000 && top != SNOW && (hash4(gx >> 3, 0x52, gz >> 3, 0x5161) & 255) < 90 && g > 32
        && kind_type(eco_trait(x, z, EK_GRAZER, h) & 255) == MOB_BUNNY) {   /* a warren's hole at a slope's foot */
        static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
            int ux = x + d4[k][0], uz = z + d4[k][1], uy = colh_at(ux, uz);
            if (uy != y + 1 && uy != y + 2) continue;
            int ut = get(ux, uy - 1, uz);
            if (ut != GRASS && ut != DIRT && ut != SAND) continue;
            o->x = (float)x + 0.5f + (float)d4[k][0] * 0.46f; o->z = (float)z + 0.5f + (float)d4[k][1] * 0.46f;
            o->y = (float)y + 0.22f; o->kind = SG_HOLE;
            return true;
        }
    }
    return false;
}

static bool in_disk(int dx, int dz) { return dx * dx + dz * dz <= SIGN_R * SIGN_R + SIGN_R; }

#ifdef LK_SIGNS_VERIFY
long sc_checks, sc_bad, sc_max;
#include <stdio.h>
__attribute__((destructor)) static void sc_report(void) { fprintf(stderr, "signs cache verify: %ld still checks, %ld differ, most signs %ld\n", sc_checks, sc_bad, sc_max); }
static int16_t vx = INT16_MIN, vz; static uint32_t vver; static uint8_t vstill;
static void sc_verify(void)                /* a still camera for 9 frames: the kept list must be a fresh one */
{
    if (bx != vx || bz != vz || world_ver != vver) { vx = bx; vz = bz; vver = world_ver; vstill = 0; return; }
    if (++vstill < 9) return;
    sign_see_t o; int fresh = 0, bad = 0;
    for (int dz = -SIGN_R; dz <= SIGN_R; dz++) for (int dx = -SIGN_R; dx <= SIGN_R; dx++) {
        if (!in_disk(dx, dz) || !signs_square(bx + dx, bz + dz, &o)) continue;
        fresh++;
        int k = 0;
        while (k < sc_n && !(sc_gx(k) == bx + dx && sc_gz(k) == bz + dz)) k++;
        if (k == sc_n || sc[k].kind != o.kind || sc[k].ld != (o.look | o.dir << 2) || fabsf((float)sc[k].ox / 64 + (float)(bx + dx) * SIGN_G - o.x) > 0.02f
            || fabsf((float)sc[k].y / 32 - o.y) > 0.04f) bad++;
    }
    if (fresh > sc_max) sc_max = fresh;
    if (fresh > SIGN_CACHE) fresh = SIGN_CACHE;
    sc_checks++; if (bad || fresh != sc_n) sc_bad++;
}
#endif

void signs_refresh(void)
{
    if (bx == INT16_MIN) { sc_n = 0; sc_cold = 1; sc_h = 0; return; }
    int ph = sc_ph = (sc_ph + 1) & 7, n = 0;
    for (int k = 0; k < sc_n; k++) {       /* (the stripe's are redone below, the ones out of the disk are gone) */
        int kx_ = sc_gx(k), kz_ = sc_gz(k);
        if (!in_disk(kx_ - bx, kz_ - bz) || (!sc_cold && ((kx_ + 3 * kz_) & 7) == ph)) continue;
        sc[n++] = sc[k];
    }
    signs_sweep(true);
    sign_see_t o;
    for (int dz = -SIGN_R; dz <= SIGN_R; dz++) for (int dx = -SIGN_R; dx <= SIGN_R; dx++) {
        int gx = bx + dx, gz = bz + dz;
        if (!in_disk(dx, dz) || (!sc_cold && ((gx + 3 * gz) & 7) != ph) || n >= SIGN_CACHE) continue;
        if (!signs_square(gx, gz, &o)) continue;
        sc[n].gx = (uint8_t)gx; sc[n].gz = (uint8_t)gz; sc[n].kind = o.kind; sc[n].ld = (uint8_t)(o.look | o.dir << 2);
        sc[n].ox = (uint8_t)((o.x - (float)(gx * SIGN_G)) * 64.0f + 0.5f); sc[n].oz = (uint8_t)((o.z - (float)(gz * SIGN_G)) * 64.0f + 0.5f);
        sc[n].y = (int16_t)(o.y * 32.0f + 0.5f);
        n++;
    }
    signs_sweep(false);
    sc_n = (uint8_t)n; sc_cold = 0;
    uint32_t h = 2166136261u;
    for (int k = 0; k < n * 8; k++) h = (h ^ ((const uint8_t *)sc)[k]) * 16777619u;
    sc_h = (uint16_t)(h ^ h >> 16 ^ n);
#ifdef LK_SIGNS_VERIFY
    sc_verify();
#endif
}

bool signs_cached(int i, sign_see_t *o)    /* i < SIGN_CACHE: the kept ones; SIGN_CACHE: the kill */
{
    if (i == SIGN_CACHE) return signs_see(SIGN_GRID, o);
    if (i > SIGN_CACHE) {
        int k = i - SIGN_CACHE - 1;
        if (k >= raids_n) return false;
        *o = (sign_see_t){(float)raids[k].x + 0.5f, (float)raids[k].y, (float)raids[k].z + 0.5f, SG_PRINTS, 3, raids[k].dir};
        return true;
    }
    if (i >= sc_n) return false;
    *o = (sign_see_t){(float)sc[i].ox * (1.0f / 64) + (float)(sc_gx(i) * SIGN_G), (float)sc[i].y * (1.0f / 32), (float)sc[i].oz * (1.0f / 64) + (float)(sc_gz(i) * SIGN_G),
                      sc[i].kind, (uint8_t)(sc[i].ld & 3), (uint8_t)(sc[i].ld >> 2)};
    return true;
}

bool signs_see(int i, sign_see_t *o)
{
    if (bx == INT16_MIN) return false;
    if (i == SIGN_GRID) {
        if (kill_age() >= 128) return false;
        int y = colh_at(kx, kz);
        *o = (sign_see_t){(float)kx + 0.5f, (float)y + 0.04f, (float)kz + 0.5f, SG_KILL, kboar, (uint8_t)(kill_age() >= 64)};
        return true;
    }
    int dx = i % (2 * SIGN_R + 1) - SIGN_R, dz = i / (2 * SIGN_R + 1) - SIGN_R;
    if (dx * dx + dz * dz > SIGN_R * SIGN_R + SIGN_R) return false;
    return signs_square(bx + dx, bz + dz, o);
}

void signs_tick(uint32_t frame)
{
    int gx = ffloor(P.x / SIGN_G), gz = ffloor(P.z / SIGN_G);
    if (gx != bx || gz != bz || frame % 64 == 0) {
        int px = ffloor(P.x), pz = ffloor(P.z);
        wet = snow_at(px, pz) ? 1 : climate_soil(px, pz) >= CROP_SOAK / 2 ? 2 : 0;
        wwet = wet == 1 || climate_snowing() || climate_temp_now(px, pz) < T_FREEZE + 3 * 10 ? 0
             : climate_wet() >= 48 ? 2 : wet == 2 || climate_ground_wet() > 96 ? 1 : 0;   /* worms: rain, or soaked ground */
    }
    bx = (int16_t)gx; bz = (int16_t)gz;
    if (frame % 4 == 0) cave_on = cave_under();
    signs_refresh();
    webs_tick(frame);
    if (frame % 8) return;
    sign_see_t o;                                  /* a sign the player walks by: on the trail, once a square */
    for (int k = 0; k < raids_n; k++) {
        float ex = (float)raids[k].x + 0.5f - P.x, ez = (float)raids[k].z + 0.5f - P.z;
        if (ex * ex + ez * ez > 2.0f * 2.0f || (raids[k].x == mx && raids[k].z == mz)) continue;
        mx = raids[k].x; mz = raids[k].z;
        trail(TK_SIGN, SG_PRINTS | 3 << 3);
    }
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        if (!signs_square(gx + dx, gz + dz, &o)) continue;
        float ex = o.x - P.x, ez = o.z - P.z;
        if (ex * ex + ez * ez > 2.0f * 2.0f || (gx + dx == mx && gz + dz == mz)) continue;
        mx = (int16_t)(gx + dx); mz = (int16_t)(gz + dz);
        trail(TK_SIGN, o.kind | o.look << 3);
    }
    if (kill_age() < 128 && (float)(kx - ffloor(P.x)) * (float)(kx - ffloor(P.x)) + (float)(kz - ffloor(P.z)) * (float)(kz - ffloor(P.z)) < 4.0f
        && (mx != kx || mz != kz)) { mx = kx; mz = kz; trail(TK_SIGN, SG_KILL | kboar << 3); }
    if (wwet) for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {   /* worms walked by: once a square */
        if (!worms_square(gx + dx, gz + dz, &o)) continue;
        if (gx + dx == wmx && gz + dz == wmz) continue;
        float ex = o.x - P.x, ez = o.z - P.z;
        if (ex * ex + ez * ez > 2.0f * 2.0f) continue;
        wmx = (int16_t)(gx + dx); wmz = (int16_t)(gz + dz);
        trail(TK_WORM, 0 | o.look << 3);
    }
}

uint32_t signs_sig(void)                   /* the squares' place, the wet, the kill, and the land's counts nearby */
{
    if (bx == INT16_MIN) return 0;
    uint32_t h = (uint32_t)(uint16_t)bx * 2654435761u ^ (uint32_t)(uint16_t)bz * 40503u ^ wet * 977u ^ (uint32_t)(kill_age() < 64) * 7u ^ (uint32_t)(kill_age() < 128) * 13u ^ kt * 31u
               ^ (cave_on ? 0x2545F491u * (uint32_t)(ffloor(P.y) + 1) : 0u);   /* (under a roof the floor's signs go with your height) */
    if (wwet) h ^= (wwet * 0x9E3779B1u ^ (uint32_t)(now64() / WORM_SLOT) * 2246822519u ^ took[0].t ^ took[1].t * 3u ^ took[2].t * 5u ^ took[3].t * 7u);
    h ^= webs_sig() ^ (uint32_t)sc_h * 40503u ^ raids_n * 0x85EBCA6Bu;
    int x = bx * SIGN_G, z = bz * SIGN_G, r = SIGN_R * SIGN_G, sx, sy, sz;
    if (eco_store_near(&sx, &sy, &sz)) h = (h ^ (uint32_t)(sx * 31 + sz) ^ (uint32_t)eco_mice(sx, sz) << 16) * 16777619u;   /* (the droppings round your food) */
    for (int k = 0; k < 4; k++) {
        int cx = x + (k & 1 ? r : -r), cz = z + (k & 2 ? r : -r);
        h = (h ^ (uint32_t)eco_count(cx, cz, EK_GRAZER) ^ (uint32_t)eco_count(cx, cz, EK_HUNTER) << 8) * 16777619u;
    }
    return h;
}

/* ---------- worms (LIFE.md step 5) ----------
 * Worms are a look and a pick: in rain and on soaked ground after it, pink worms lie out on open grass and dirt (a visible
 * sign, picked with a break press). A shovel on grass or dirt also turns one up 1 time in 4, rain or not (worm_dig). Here a
 * grid square's chance of one up now, of WORM_K at the best (rain, night, the richest soil):
 *
 *   wet     rain 1, soaked ground after it 0.6, otherwise none (nor on frozen or snowed ground, under about 3 C)
 *   hour    night and dawn 1; by day 0.4 in rain (driven out), 0.15 on soaked ground
 *   soil    a quarter on the poorest .. 1 on the richest: the soil's food (eco.c's rot) x the place's wetness (climate
 *           is what most sets how many worms a soil holds the world over: Phillips et al. 2019)
 *   litter  under a crown 1.5
 *   light   none where a placed light is 4 or more (5 or 6 blocks from a torch)
 *
 * A worm keeps its square for a slot of a sixteenth of a day; one taken leaves its square bare for the day. */

static const sign_see_t *only;             /* (tests) worms_only: the one worm shown, or &no_worm none */
static const sign_see_t no_worm;
static size_t worms_ram(void) { return sizeof wwet + sizeof took + sizeof wmx + sizeof wmz + sizeof only; }
void worms_only(const sign_see_t *o) { only = o ? o : &no_worm; }
void worms_field(void) { only = NULL; }
int worms_wet(void) { return bx == INT16_MIN ? 0 : wwet; }

int worms_soil(int x, int z)               /* how rich in worms the soil is: its food x the place's wetness, 0..255 */
{
    int m = climate_at(x, z).m;
    if (m < 0) m = 0; else if (m > 255) m = 255;
    return eco_soil(x, z) * m / 255;
}

static int worm_hour(void)                 /* night and dawn the whole, by day the wet's own share */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t >= set || t < 2 * h) return 256;
    return wwet == 2 ? 102 : 38;
}

bool worms_square(int gx, int gz, sign_see_t *o)
{
    if (!wwet || bx == INT16_MIN) return false;
    uint16_t t = now64();
    uint32_t h = hash4(gx, 0x77, gz, 0x3017u + (uint32_t)(t / WORM_SLOT));
    int roll = (int)(h & 0xFFFF);
    if (roll >= WORM_K * 3 / 2) return false;      /* more than any square's: done without a look */
    for (int k = 0; k < 4; k++) if (took[k].t && took[k].gx == gx && took[k].gz == gz && (uint16_t)(t - took[k].t) < 64) return false;
    int x = gx * SIGN_G + (int)(h >> 16 & 1), z = gz * SIGN_G + (int)(h >> 17 & 1);
    if (!in_window(x, z)) return false;
    int y = colh_at(x, z), crown = 0;
    if (y <= 2 || y >= WH - 2) return false;
    int top = get(x, y - 1, z);
    if (top == LEAVES) {                           /* under a crown: down through it to the ground */
        int k = y - 1;
        while (k > 2 && y - k < 12 && (get(x, k, z) == LEAVES || get(x, k, z) == LOG || get(x, k, z) == AIR)) k--;
        if (get(x, k + 1, z) != AIR) return false;   /* (the trunk's own column) */
        y = k + 1; top = get(x, k, z); crown = 1;
    }
    if (top != GRASS && top != DIRT) return false;
    if (cell_light(vox_at(col_of(x, z), y)) >= WORM_LIT) return false;
    int p = WORM_K * worm_hour() >> 8;
    if (wwet == 1) p = p * 154 >> 8;
    p = p * (64 + worms_soil(x, z) * 3 / 4) >> 8;
    if (crown) p = p * 3 / 2;
    if (roll >= p) return false;
    float fx = (float)x + 0.2f + (float)(h >> 18 & 7) * (0.6f / 8), fz = (float)z + 0.2f + (float)(h >> 21 & 7) * (0.6f / 8);
    *o = (sign_see_t){fx, (float)y + 0.02f, fz, SG_WORM, (uint8_t)(wwet == 2), (uint8_t)(h >> 24 & 7)};
    return true;
}

bool worms_see(int i, sign_see_t *o)
{
    if (only) { if (i || only == &no_worm) return false; *o = *only; return true; }
    int dx = i % (2 * WORM_R + 1) - WORM_R, dz = i / (2 * WORM_R + 1) - WORM_R;
    if (dx * dx + dz * dz > WORM_R * WORM_R + WORM_R) return false;
    return worms_square(bx + dx, bz + dz, o);
}

bool worm_take(int x, int y, int z)
{
    sign_see_t o;
    int gx = ffloor((float)x / SIGN_G), gz = ffloor((float)z / SIGN_G);
    if (!worms_square(gx, gz, &o) || ffloor(o.x) != x || ffloor(o.z) != z || ffloor(o.y) != y + 1) return false;
    int k = 0;
    for (int i = 1; i < 4; i++) if (took[i].t < took[k].t || !took[i].t) k = i;
    took[k].gx = (int16_t)gx; took[k].gz = (int16_t)gz; took[k].t = now64();
    trail(TK_WORM, 1 | o.look << 3);
    return true;
}

bool worm_dig(int b, int x, int y, int z)   /* a spade of grass or dirt turns up a worm 1 time in 4, rain or not */
{
    int h = P.inv[P.sel].n ? P.inv[P.sel].id : 0;
    if ((b != GRASS && b != DIRT) || h < I_SHOVEL1 || h > I_SHOVEL3) return false;
    if (hash4(x, y, z, 0x3018u + (uint32_t)M.mined) & 3) return false;
    trail(TK_WORM, 2);
    return true;
}

bool worms_near(int lo, int hi, int *x, int *y, int *z)   /* a worm square lo..hi blocks off, from a hash of the slot */
{
    if (!wwet || bx == INT16_MIN) return false;
    sign_see_t o;
    uint32_t h = hash4(bx, 0x78, bz, now64() / WORM_SLOT);
    for (int k = 0; k < 24; k++) {                 /* a few squares round a ring lo..hi out */
        uint32_t q = hash4((int)h, k, 0, 0x3019);
        float a = (float)(q & 1023) * (6.2832f / 1024), d = (float)(lo + (int)(q >> 10) % (hi - lo + 1));
        int gx = ffloor((P.x + fcos(a) * d) / SIGN_G), gz = ffloor((P.z + fsin(a) * d) / SIGN_G);
        if (worms_square(gx, gz, &o)) { *x = ffloor(o.x); *y = ffloor(o.y); *z = ffloor(o.z); return true; }
    }
    return false;
}

/* ---------- webs (LIFE.md 5.1 and step 10) ----------
 * Orb-weavers hang their wheels where flying insects cross: a cave's mouth (moths, flies, midges come in at dusk), a wood's
 * edge between a leaf and a branch, low in grass; cave spiders (Meta, Nesticus) hang sheets and tangles in the roost and the
 * deep, on the flies and springtails that guano and drift feed (Culver & Pipan 2009; Ferreira & Martins 1999). Both are the
 * insects' sign: a square's chance is the prey there (cave_life under a roof, web_prey outside), none where there is none;
 * no orb in the deep. A spider sits at the hub of some (3 in 8), an old moth is caught in some. Dew beads an outside web
 * from dawn to about nine, if it has not rained. It breaks as you walk through it and the spider drops on its thread and runs;
 * the square is bare for a day and a bit (64 to 95 64ths of a day, by its hash), the last four broken kept. Webs never block. */
static uint8_t web_on, web_dew, web_nite;  /* where the player is: 0 none, 1 outside (warm enough, no rain), 2 in a cave; dew; night */
static struct { int16_t gx, gz; uint16_t t; } wbrk[4];   /* squares broken: when (now64, 0 none) */
static struct { float x, y, z, y0, gy, vx, vz; uint8_t age, on; } wrun;   /* a startled spider: where it is, where it hung, the floor, its way, frames, on */
static sign_see_t wlist[WEB_KEEP];         /* the webs found round the player (webs_refresh) */
static uint8_t wn, wage, wkon, wkgen;      /* how many; frames since; what they were found for */
static int16_t wkx, wkz;
static int16_t wsx = INT16_MIN, wsz;       /* the last web walked by (trail) */
static uint8_t wgen;                       /* changes whenever one breaks: the view redraws */
int webs_seen, webs_broken, webs_nospider, webs_prey_force = -1;   /* (tests) webs_nospider: no spider at any hub; webs_prey_force: the prey outside, 0..255 (-1: the place's own) */
static size_t webs_ram(void) { return sizeof web_on + sizeof web_dew + sizeof web_nite + sizeof wbrk + sizeof wrun + sizeof wsx + sizeof wsz + sizeof wgen + sizeof wlist + sizeof wn + sizeof wage + sizeof wkon + sizeof wkgen + sizeof wkx + sizeof wkz + sizeof webs_seen + sizeof webs_broken + sizeof webs_nospider + sizeof webs_prey_force; }
static void webs_clear(void) { web_on = web_dew = web_nite = 0; memset(wbrk, 0, sizeof wbrk); wrun.on = 0; wsx = INT16_MIN; wgen = 0; wn = 0; wage = 255; }
bool webs_dewy(void) { return web_dew; }
bool webs_night(void) { return web_nite; }
int webs_on(void) { return bx == INT16_MIN ? 0 : web_on; }

static uint32_t webs_sig(void)             /* the web state the picture follows */
{
    uint32_t h = (uint32_t)web_on * 7u ^ (uint32_t)web_dew * 13u ^ (uint32_t)web_nite * 29u ^ (uint32_t)wgen * 61u;
    for (int k = 0; k < 4; k++) if (wbrk[k].t && (uint16_t)(now64() - wbrk[k].t) < WEB_REBUILD + 32) { h ^= (uint32_t)(now64() >> 1) * 2654435761u; break; }   /* (a broken one is back some half a slot) */
    if (wrun.on) h ^= (uint32_t)wrun.age * 40503u + 977u;
    return h;
}

static bool web_surface(int x, int z, uint32_t h, int roll, sign_see_t *o)   /* outside: between leaf and branch, under a crown's edge, low in grass */
{
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int prey = webs_prey_force >= 0 ? webs_prey_force : web_prey(x, z);
    if (roll >= WEB_K_SURF * prey / (prey + 60)) return false;
    int y = colh_at(x, z);
    if (y <= 2 || y >= WH - 4) return false;
    int top = get(x, y - 1, z);
    float cx = (float)x + 0.5f, cz = (float)z + 0.5f, cy;
    int look = WEB_SURF | ((h >> 18 & 7) < 3 ? WEB_SPIDER : 0) | ((h >> 21 & 7) == 0 && web_nite ? WEB_MOTH : 0);
    if (top == LEAVES) {                           /* hung under the crown's lowest leaf, a person's height or less above the ground */
        int k = y - 1, n = 0;
        while (k > 2 && get(x, k - 1, z) == LEAVES && n++ < 8) k--;
        int j = k - 1;
        while (j > 2 && get(x, j, z) == AIR) j--;
        if (get(x, k - 1, z) != AIR || k - 1 - j < 1 || k - 1 - j > 4 || !ground(get(x, j, z))) return false;
        cy = (float)k - 0.5f;
    } else if (top == GRASS || top == DIRT) {
        if (get(x, y, z) != AIR || get(x, y + 1, z) != AIR) return false;
        int a = -1, ak = 0;
        for (int k = 0; k < 4 && a < 0; k++)
            for (int q = 1; q <= 2; q++) {
                int b = get(x + d4[k][0], y + q, z + d4[k][1]);
                if (b == LEAVES || b == LOG) { a = k; ak = q; break; }
            }
        if (a >= 0) { cx += 0.42f * (float)d4[a][0]; cz += 0.42f * (float)d4[a][1]; cy = (float)(y + ak) + 0.5f; }
        else if (top == GRASS && (h >> 29 & 1) && prey >= 64) { cy = (float)y + 0.3f; look |= WEB_LOW; }   /* in the grass: low, small */
        else return false;
    } else return false;
    *o = (sign_see_t){cx, cy, cz, SG_WEB, (uint8_t)look, (uint8_t)(h >> 26 & 7)};
    return true;
}

static bool webs_raw(int gx, int gz, sign_see_t *o)
{
    if (!web_on || bx == INT16_MIN) return false;
    uint32_t h = hash4(gx, 0x57, gz, 0x5750);
    int roll = (int)(h & 0xFFFF);
    if (roll >= (web_on == 2 ? WEB_K_CAVE : WEB_K_SURF)) return false;   /* more than any square's: done without a look */
    int x = gx * SIGN_G + (int)(h >> 16 & 1), z = gz * SIGN_G + (int)(h >> 17 & 1);
    if (!in_window(x, z)) return false;
    if (!(web_on == 2 ? cave_web(x, z, h, o) : web_surface(x, z, h, roll, o))) return false;
    uint16_t t = now64();
    for (int k = 0; k < 4; k++)
        if (wbrk[k].t && wbrk[k].gx == gx && wbrk[k].gz == gz && (uint16_t)(t - wbrk[k].t) < WEB_REBUILD + (h >> 29 & 7) * 4) return false;
    return true;
}

bool webs_square(int gx, int gz, sign_see_t *o)
{
    if (!webs_raw(gx, gz, o)) return false;
    if (webs_nospider) o->look &= (uint8_t)~WEB_SPIDER;
    return true;
}

/* The webs round the player, found once in a while (a sweep of the window costs a hash and a prey look a square: a draw
   and a tick each did it a frame). Found again after 16 frames, a step to another square, a web broken, or a change of
   place (outside or in a cave): a web broken or built is seen within half a second. */
static void webs_refresh(void)
{
    sign_see_t o;
    wn = 0; wage = 0; wkx = (int16_t)bx; wkz = (int16_t)bz; wkon = web_on; wkgen = wgen;
    for (int i = 0; i < WEB_GRID && wn < WEB_KEEP; i++) {
        int dx = i % (2 * WEB_R + 1) - WEB_R, dz = i / (2 * WEB_R + 1) - WEB_R;
        if (dx * dx + dz * dz > WEB_R * WEB_R + WEB_R) continue;
        if (webs_raw(bx + dx, bz + dz, &o)) wlist[wn++] = o;
    }
}

int webs_near(sign_see_t *out)
{
    if (!web_on || bx == INT16_MIN) return 0;
    if (wage >= 16 || wkx != bx || wkz != bz || wkon != web_on || wkgen != wgen) webs_refresh();
    for (int i = 0; i < wn; i++) { out[i] = wlist[i]; if (webs_nospider) out[i].look &= (uint8_t)~WEB_SPIDER; }
    return wn;
}

bool webs_see(int i, sign_see_t *o)
{
    int dx = i % (2 * WEB_R + 1) - WEB_R, dz = i / (2 * WEB_R + 1) - WEB_R;
    if (!web_on || dx * dx + dz * dz > WEB_R * WEB_R + WEB_R) return false;
    return webs_square(bx + dx, bz + dz, o);
}

bool webs_run(sign_see_t *o, float *top)
{
    if (!wrun.on) return false;
    *o = (sign_see_t){wrun.x, wrun.y, wrun.z, SG_WEB, wrun.age > 24, (uint8_t)(wrun.age >> 2 & 1)};
    *top = wrun.y0;
    return true;
}

void webs_break(int gx, int gz)
{
    sign_see_t o;
    if (!webs_square(gx, gz, &o)) return;
    int k = 0;
    for (int i = 1; i < 4; i++) if (wbrk[i].t < wbrk[k].t || !wbrk[i].t) k = i;
    wbrk[k].gx = (int16_t)gx; wbrk[k].gz = (int16_t)gz; wbrk[k].t = now64();
    wgen++; webs_broken++;
    if (o.look & WEB_SPIDER) {                     /* it drops on its thread and runs from you */
        float ex = o.x - P.x, ez = o.z - P.z, d = sqrtf(ex * ex + ez * ez + 0.0001f);
        int fx = ffloor(o.x), fz = ffloor(o.z), gy = ffloor(o.y);
        while (gy > 1 && !(bflag[get(fx, gy - 1, fz)] & F_SOLID)) gy--;
        wrun.x = o.x; wrun.y = wrun.y0 = o.y; wrun.z = o.z; wrun.gy = (float)gy + 0.05f;
        wrun.vx = ex / d * 0.05f; wrun.vz = ez / d * 0.05f;
        wrun.age = 0; wrun.on = 1;
    }
    trail(TK_WEB, 1 | (o.look & WEB_SPIDER ? 1 : 0) << 2 | (o.look & WEB_SURF ? 1 : 0) << 3 | (o.look & WEB_TANGLE ? 1 : 0) << 4);
}

#define WRUN_DROP 24                           /* frames it takes to drop on its thread */
#define WRUN_END  110                          /* frames till it is under cover and gone */
static void webs_tick(uint32_t frame)
{
    if (frame % 4 == 0) {                      /* where webs are: in a cave; outside if warm enough and not raining */
        int px = ffloor(P.x), pz = ffloor(P.z);
        bool rain = climate_wet() >= 48 || climate_snowing();
        web_on = bx == INT16_MIN ? 0 : cave_on ? 2 : rain || snow_at(px, pz) || climate_temp_now(px, pz) < T_FREEZE + 6 * 10 ? 0 : 1;
        int t = (int)M.tod, h = night_start() / 13;
        web_dew = web_on == 1 && t < 3 * h && climate_temp_now(px, pz) > T_FREEZE + 2 * 10;
        web_nite = t >= night_start() || t < h;
    }
    if (wrun.on) {                             /* a spider startled: down its thread, then off over the floor till it is gone */
        if (++wrun.age >= WRUN_END) wrun.on = 0;
        else if (wrun.age <= WRUN_DROP) wrun.y = wrun.y0 + (wrun.gy - wrun.y0) * (float)wrun.age / WRUN_DROP;
        else {
            float nx = wrun.x + wrun.vx, nz = wrun.z + wrun.vz;
            if (get(ffloor(nx), ffloor(wrun.gy + 0.2f), ffloor(nz)) == AIR && (bflag[get(ffloor(nx), ffloor(wrun.gy - 0.2f), ffloor(nz))] & F_SOLID)) { wrun.x = nx; wrun.z = nz; }
        }
    }
    if (wage < 255) wage++;
    if (!web_on || frame % 2) return;
    sign_see_t l[WEB_KEEP];
    int n = webs_near(l);
    for (int k = 0; k < n; k++) {
        const sign_see_t *o = &l[k];
        float ex = o->x - P.x, ez = o->z - P.z;
        int gx = ffloor(o->x / SIGN_G), gz = ffloor(o->z / SIGN_G);
        if (ex * ex + ez * ez < 0.55f * 0.55f && o->y + 0.4f > P.y && o->y - 0.4f < P.y + 1.7f) { webs_break(gx, gz); continue; }   /* walked through */
        if (frame % 8 == 0 && ex * ex + ez * ez < 2.5f * 2.5f && (gx != wsx || gz != wsz)) {   /* walked by: once a square */
            wsx = (int16_t)gx; wsz = (int16_t)gz; webs_seen++;
            trail(TK_WEB, 0 | (o->look & WEB_SPIDER ? 1 : 0) << 2 | (o->look & WEB_SURF ? 1 : 0) << 3 | (o->look & WEB_TANGLE ? 1 : 0) << 4 | (web_dew && o->look & WEB_SURF ? 1 : 0) << 5);
        }
    }
}
