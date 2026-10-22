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
static uint8_t wet;                        /* there: 1 snow on the ground, 2 soaked ground */
static int16_t kx, kz;                     /* the kill */
static uint16_t kt;                        /* when, in 64ths of a day (0 none) */
static uint8_t kboar;
static int16_t mx = INT16_MIN, mz;         /* the last square met (trail) */

size_t signs_ram(void) { return sizeof bx + sizeof bz + sizeof wet + sizeof kx + sizeof kz + sizeof kt + sizeof kboar + sizeof mx + sizeof mz; }
void signs_clear(void) { bx = mx = INT16_MIN; kt = 0; }

static uint16_t now64(void) { return (uint16_t)(1 + (uint32_t)nature_day() * 64 + (uint32_t)((uint64_t)M.tod * 64 / LK_DAY_LEN)); }
static bool ground(int b) { return b == GRASS || b == DIRT || b == SAND || b == SNOW || b == GRAVEL; }

void signs_kill(float x, float z, bool boar) { kx = (int16_t)ffloor(x); kz = (int16_t)ffloor(z); kt = now64(); kboar = boar; }
static int kill_age(void) { return kt ? (uint16_t)(now64() - kt) : 1 << 20; }
bool signs_kill_at(int *x, int *z) { int a = kill_age(); if (a < 2 || a >= 64) return false;   /* after 45 game minutes (crows find a carcass in hours) */
    *x = kx; *z = kz; return true; }

bool signs_square(int gx, int gz, sign_see_t *o)
{
    uint32_t h = hash4(gx, 0x51, gz, 0x5160);
    int roll = (int)(h & 0xFFFF);                  /* of 65536 */
    if (roll >= 26000) return false;               /* more than any place's share: done without a look */
    int x = gx * SIGN_G + (int)(h >> 16 & 1), z = gz * SIGN_G + (int)(h >> 17 & 1);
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
    int g = eco_count(x, z, EK_GRAZER), hu = eco_count(x, z, EK_HUNTER), m = climate_at(x, z).m;
    if (m < 0) m = 0; else if (m > 255) m = 255;
    int last = 384 - m;                            /* how long dung lasts, in 256ths of the usual: 1.5 dry .. 0.5 wet */
    int p = 5243 * g / 128 * last / 256;           /* dung: 0.08 a square at the usual */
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
    }
    bx = (int16_t)gx; bz = (int16_t)gz;
    if (frame % 8) return;
    sign_see_t o;                                  /* a sign the player walks by: on the trail, once a square */
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        if (!signs_square(gx + dx, gz + dz, &o)) continue;
        float ex = o.x - P.x, ez = o.z - P.z;
        if (ex * ex + ez * ez > 2.0f * 2.0f || (gx + dx == mx && gz + dz == mz)) continue;
        mx = (int16_t)(gx + dx); mz = (int16_t)(gz + dz);
        trail(TK_SIGN, o.kind | o.look << 3);
    }
    if (kill_age() < 128 && (float)(kx - ffloor(P.x)) * (float)(kx - ffloor(P.x)) + (float)(kz - ffloor(P.z)) * (float)(kz - ffloor(P.z)) < 4.0f
        && (mx != kx || mz != kz)) { mx = kx; mz = kz; trail(TK_SIGN, SG_KILL | kboar << 3); }
}

uint32_t signs_sig(void)                   /* the squares' place, the wet, the kill, and the land's counts nearby */
{
    if (bx == INT16_MIN) return 0;
    uint32_t h = (uint32_t)(uint16_t)bx * 2654435761u ^ (uint32_t)(uint16_t)bz * 40503u ^ wet * 977u ^ (uint32_t)(kill_age() < 64) * 7u ^ (uint32_t)(kill_age() < 128) * 13u ^ kt * 31u;
    int x = bx * SIGN_G, z = bz * SIGN_G, r = SIGN_R * SIGN_G;
    for (int k = 0; k < 4; k++) {
        int cx = x + (k & 1 ? r : -r), cz = z + (k & 2 ? r : -r);
        h = (h ^ (uint32_t)eco_count(cx, cz, EK_GRAZER) ^ (uint32_t)eco_count(cx, cz, EK_HUNTER) << 8) * 16777619u;
    }
    return h;
}
