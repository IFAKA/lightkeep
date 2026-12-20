/*
 * dens.c - cave life and dens (LIFE.md step 10): a cave's zones, what feeds the life in it, the dens at its mouths and the
 * signs of both. Nothing is stored but a few dens found for the window (the grid's hash is the world's; the cache is only
 * not doing the same sweep twice).
 *
 *   zones   MOUTH: under a roof, open sky within 6 blocks sideways (sky_at). ROOST: dark, 4 clear above, a mouth within 14
 *           blocks along a clear line (bats hang from a high ceiling near their way out). DEEP: the rest.
 *   food    the cell above gives it (R12): plants x soil. A cave under bare ground feeds nothing, and a mouth takes the most of
 *           it (8 of 8), the roost 5, the deep 2: the animals of a cave's mouth are the outside's, those of its deep are
 *           what trickles in (Poulson & Culver 1969; Culver & Pipan 2009, the deep zone has few, small, slow species).
 *   dens    a hash over the cave mouths, 12-block squares: a mouth cut 3 under the land, a roofed floor beside it, a small
 *           opening (the 5x5 round it mostly closed), a wood near (leaves in the 17x17), a warm place, a big hunter
 *           in its cell now (8 kg up: the den is the place's, its hunter the cell's). Warmer mouths and smaller ones den more (Hayes 1996, Ciucci & Boitani 1999).
 *   signs   at the mouth: bones, prints, a musk stain, before any hunter. In the roost, guano; with beetles and springtails on it
 *           where the life is thick (Ferreira & Martins 1999); in the deep, a pale fungus on what drifts in.
 */
#include <math.h>
#include "lightkeep.h"

static int iab(int v) { return v < 0 ? -v : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

#define DEN_FLOOR  40                      /* a den gives the cave round it this much life where its cell has none */
#define MOUTH_R    14                      /* blocks a roost's mouth may be along a clear line */
#define PLAYER_KG  LIFE_PLAYER_KG

static uint32_t now;   /* the frame dens_tick last saw */
static struct { int16_t ox, oz; uint32_t ver, at; int8_t n; den_t d[DEN_N]; uint8_t fl[DEN_N]; } cache = {.n = -1};   /* fl: 1 its hunter put in, 2 found (trail) */
static struct { bool on; int16_t gz, gx0, gx1, gz1; int8_t n; den_t d[DEN_N]; } sw;   /* a sweep made over frames, a row of grid squares a frame (dens_list): the dens found so far */
int dens_seen, dens_hunters;

size_t dens_ram(void) { return sizeof cache + sizeof sw + sizeof now + sizeof dens_seen + sizeof dens_hunters; }
void dens_clear(void) { cache.n = -1; }

bool cave_under(void)
{
    int px = ffloor(P.x), pz = ffloor(P.z);
    return colh_at(px, pz) > ffloor(P.y) + 2 && sky_at(px, ffloor(P.y + 0.5f), pz) > 1;
}

/* ---------- zones and food ---------- */

static bool floor_at(int x, int y, int z)  /* standing room on a solid floor */
{
    return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID);
}

int cave_zone(int x, int y, int z)
{
    if (!in_window(x, z) || y < 1 || y >= WH - 1 || colh_at(x, z) <= y + 1) return CZ_OPEN;
    int s = sky_at(x, y, z);
    if (s <= SKY_R) return CZ_MOUTH;
    for (int k = 1; k <= 4; k++) if (get(x, y + k, z) != AIR) return CZ_DEEP;   /* no high ceiling: not a roost */
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int k = 0; k < 4; k++)
        for (int r = 1; r <= MOUTH_R; r++) {
            int nx = x + d4[k][0] * r, nz = z + d4[k][1] * r;
            if (!in_window(nx, nz) || get(nx, y + 1, nz) != AIR) break;     /* (a wall stops the line) */
            if (colh_at(nx, nz) > y + 1 && sky_at(nx, y, nz) <= SKY_R) return CZ_ROOST;
        }
    return CZ_DEEP;
}

/* cave_food is the cell's (x >> 5, z >> 5), so a sweep of a whole list of squares (signs_sweep, with nothing changing between) keeps the last 4 cells' */
static struct { int16_t cx, cz; uint8_t f; } cf[4];
static uint8_t cf_n, cf_on;
void dens_sweep(bool on) { cf_on = on; cf_n = 0; }
size_t dens_sweep_ram(void) { return sizeof cf + sizeof cf_n + sizeof cf_on; }

int cave_food(int x, int z)
{
    int cx = x >> 5, cz = z >> 5;
    if (cf_on) for (int k = 0; k < cf_n; k++) if (cf[k].cx == cx && cf[k].cz == cz) return cf[k].f;
    int f = eco_plants(x, z) * (96 + eco_soil(x, z) / 2) / 256;     /* (the cell's plants against its own settled ones: a burnt or grazed cell gives less) */
    f = clampi(f * clampi(eco_count(x, z, EK_GRAZER), 0, 128) / 128, 0, 255);   /* x the place's own: a bare land's cells carry fewer */
    if (cf_on && cf_n < 4) { cf[cf_n].cx = (int16_t)cx; cf[cf_n].cz = (int16_t)cz; cf[cf_n].f = (uint8_t)f; cf_n++; }
    return f;
}

int dens_peek(const den_t **d)           /* the same list, read only: the drawing (either core) never sweeps; dens_tick does, in the update */
{
    *d = cache.d;
    return cache.n > 0 ? cache.n : 0;
}

static int den_near(int x, int z);          /* a den's reach: the life its mouth gives */

int cave_life(int x, int y, int z)
{
    static const uint8_t share[4] = {0, 8, 5, 2};
    int zn = cave_zone(x, y, z);
    if (!zn) return 0;
    int f = cave_food(x, z);
    if (f < DEN_FLOOR && den_near(x, z)) f = DEN_FLOOR;
    return f * share[zn] / 8;
}

/* ---------- dens ---------- */

bool dens_mouth(int x, int z, int *size)
{
    if (!in_window(x - 9, z - 9) || !in_window(x + 9, z + 9)) return false;   /* (the wood round it, 8 blocks, is whole in the window: a den is the same wherever the window lies) */
    int y = colh_at(x, z);
    if (y < SEA + 1 || y > WH - 6) return false;
    if (colh_at(x + 3, z) + colh_at(x - 3, z) + colh_at(x, z + 3) + colh_at(x, z - 3) < 4 * y - 2) return false;   /* (a hollow or a slope's foot, before the costly height) */
    if (get(x, y - 1, z) == WATER || get(x, y, z) == WATER || height_at(x, z) - y < 2) return false;
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    bool roofed = false;
    for (int k = 0; k < 4 && !roofed; k++)
        for (int r = 1; r <= 2 && !roofed; r++) {
            int nx = x + d4[k][0] * r, nz = z + d4[k][1] * r;
            roofed = colh_at(nx, nz) >= y + 2 && floor_at(nx, y, nz);
        }
    if (!roofed) return false;
    int n = 0;
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) n += colh_at(x + dx, z + dz) <= y + 1;
    if (size) *size = n;
    return true;
}

static int woods(int x, int z)             /* crowns in the 17x17 round: samples 2 apart whose top is leaves, 0..81 */
{
    int n = 0;
    for (int dz = -8; dz <= 8; dz += 2) for (int dx = -8; dx <= 8; dx += 2) {
        int nx = x + dx, nz = z + dz, h = colh_at(nx, nz);
        n += in_window(nx, nz) && h > 1 && h < WH && get(nx, h - 1, nz) == LEAVES;
    }
    return n;
}

int den_big_trait(int x, int z, uint32_t h)
{
    if (eco_count(x, z, EK_HUNTER) < 8) return 0;
    int best = 0;
    for (int k = 0; k < 6; k++) {
        int v = eco_trait(x, z, EK_HUNTER, hash4((int)h, k, 0, 0xB16));
        if ((v & 255) > best) best = v & 255;
    }
    return best;
}

int den_p(int trees, int warm, int size)   /* of 256: no den with under 2 trees; more trees, a warmer place, a smaller mouth: more */
{
    if (trees < 2) return 0;
    return 256 * (trees > 8 ? 8 : trees) / 8 * (warm + 6) / 21 * (30 - (size > 25 ? 25 : size)) / 29;
}

bool dens_square(int gx, int gz, den_t *d)
{
    uint32_t h = hash4(gx, 0xDE, gz, 0xDE17);
    int x0 = gx * DEN_G, z0 = gz * DEN_G;
    if (!in_window(x0 - 3, z0 - 3) || !in_window(x0 + DEN_G + 3, z0 + DEN_G + 3) ) return false;
    int mx = 0, mz = 0, size = 0;
    for (int dz = 0; dz < DEN_G && !size; dz += 2)
        for (int dx = 0; dx < DEN_G && !size; dx += 2)
            if (dens_mouth(x0 + dx, z0 + dz, &size)) { mx = x0 + dx; mz = z0 + dz; }
    if (!size) return false;
    int n = woods(mx, mz), trees = n / 2 > 12 ? 12 : n / 2;
    if (trees < 2) return false;                                              /* a den needs a wood near */
    int warm = place_warm(climate_at(mx, mz));
    int p = den_p(trees, warm, size);
    if ((int)(h & 255) >= p) return false;
    *d = (den_t){(int16_t)mx, (int16_t)mz, (uint8_t)colh_at(mx, mz), 0, (uint8_t)warm, (uint8_t)trees};
    return true;
}

static void sweep_slice(void)                /* one row of grid squares of the sweep under way; the last publishes the list */
{
    for (int gx = sw.gx0; gx <= sw.gx1 && sw.n < DEN_N; gx++)
        if (dens_square(gx, sw.gz, &sw.d[sw.n])) sw.n++;
    if (++sw.gz <= sw.gz1 && sw.n < DEN_N) return;
    sw.on = false;
    cache.n = sw.n;
    memcpy(cache.d, sw.d, sizeof cache.d);
    for (int i = 0; i < DEN_N; i++) cache.fl[i] = 0;
}

static void sweep_begin(void)               /* the same sweep as sweep(), a row a frame: a whole one is 0.75 ms of the update, in the frames that also stream a row */
{
    cache.ox = (int16_t)ox; cache.oz = (int16_t)oz; cache.ver = world_ver; cache.at = now;
    sw.on = true; sw.n = 0;
    sw.gz = (int16_t)(oz / DEN_G - 1); sw.gz1 = (int16_t)((oz + WIN) / DEN_G + 1);
    sw.gx0 = (int16_t)(ox / DEN_G - 1); sw.gx1 = (int16_t)((ox + WIN) / DEN_G + 1);
}

static void sweep(void)
{
    sw.on = false;
    cache.ox = (int16_t)ox; cache.oz = (int16_t)oz; cache.ver = world_ver; cache.at = now; cache.n = 0;
    for (int i = 0; i < DEN_N; i++) cache.fl[i] = 0;
    for (int gz = oz / DEN_G - 1; gz <= (oz + WIN) / DEN_G + 1 && cache.n < DEN_N; gz++)
        for (int gx = ox / DEN_G - 1; gx <= (ox + WIN) / DEN_G + 1 && cache.n < DEN_N; gx++)
            if (dens_square(gx, gz, &cache.d[cache.n])) cache.n++;
}

int dens_list(const den_t **d)
{
    /* A window that moved a block or two sweeps again at once only when the last sweep is 8 frames old (a flier moves a row every 3 to 7 frames, and a
       sweep is most of this file's cost: a spike of 0.7 M insns); in between the dens that left the window are dropped (a mouth needs the 9 blocks round
       it in the window), and the ones that came wait at the window's edge, 24 blocks off. An edit or a streamed row: once in 48 frames. */
    bool moved = cache.ox != ox || cache.oz != oz, far = iab(cache.ox - ox) > 6 || iab(cache.oz - oz) > 6;
    if (sw.on && (cache.n < 0 || far)) sw.on = false;       /* (a jump: the half-made sweep is of another place) */
    if (cache.n < 0 || far) sweep();
    else if (sw.on) sweep_slice();
    else if ((moved && now - cache.at >= 8) || (cache.ver != world_ver && now - cache.at >= 48)) { sweep_begin(); sweep_slice(); }
    if (cache.n >= 0 && moved) {
        for (int i = 0; i < cache.n;) {
            if (in_window(cache.d[i].x - 9, cache.d[i].z - 9) && in_window(cache.d[i].x + 9, cache.d[i].z + 9)) { i++; continue; }
            cache.n--;
            memmove(&cache.d[i], &cache.d[i + 1], (size_t)(cache.n - i) * sizeof cache.d[0]);
            memmove(&cache.fl[i], &cache.fl[i + 1], (size_t)(cache.n - i));
        }
    }
    *d = cache.d;
    return cache.n;
}

static int den_near(int x, int z)         /* a den within 12 blocks of this column (its cave) */
{
    const den_t *d;
    int n = dens_list(&d);
    for (int i = 0; i < n; i++) if (iab(d[i].x - x) <= 12 && iab(d[i].z - z) <= 12) return 1;
    return 0;
}

bool den_hunter(den_t *d)
{
    int t = den_big_trait(d->x, d->z, hash4(d->x, 0xDE, d->z, 0xB16));
    if (t == 0 || eco_mass_kg((float)t / 255.0f) < DEN_BIG_KG) return false;
    d->t = (uint8_t)t;
    return true;
}

int den_cache(int x, int z)
{
    int g = eco_usual(x, z, EK_GRAZER);                    /* (128 the usual: what its hunter had to eat in the cell, steady while you look) */
    return g < 16 ? 0 : (g * DEN_CACHE_MAX + 64) / 128 > 2 * DEN_CACHE_MAX ? 2 * DEN_CACHE_MAX : (g * DEN_CACHE_MAX + 64) / 128;
}

float den_kg(const den_t *d) { return eco_mass_kg((float)d->t / 255.0f); }

int den_state(const den_t *d)
{
    int s = season_at(d->x, d->z, -1);
    return s == WINTER ? DS_ASLEEP : s == SPRING ? DS_OUT : DS_AWAY;
}

bool den_harms(float kg)
{
    float lo, hi, f = log10f(PLAYER_KG);
    life_window(kg, LM_GROUND, 1, false, &lo, &hi);
    return f >= lo && f <= hi;
}

bool den_wanted(den_t *out)
{
    const den_t *d;
    int n = dens_list(&d);
    for (int i = 0; i < n; i++) {
        float dx = (float)d[i].x + 0.5f - P.x, dz = (float)d[i].z + 0.5f - P.z;
        if (cache.fl[i] & 1 || dx * dx + dz * dz > 14.0f * 14.0f || den_state(&d[i]) == DS_AWAY) continue;
        *out = d[i];
        if (den_hunter(out)) return true;
    }
    return false;
}

void den_filled(const den_t *d)
{
    for (int i = 0; i < cache.n; i++) if (cache.d[i].x == d->x && cache.d[i].z == d->z) cache.fl[i] |= 1;
    dens_hunters++;
}

bool den_bed(const den_t *d, float *x, float *y, float *z)   /* where its hunter lies: a few blocks into the roofed floor beside the mouth, else the mouth */
{
    for (int r = 4; r >= 1; r--)
        for (int dz = -r; dz <= r; dz++)
            for (int dx = -r; dx <= r; dx++) {
                if (iab(dx) != r && iab(dz) != r) continue;
                int nx = d->x + dx, nz = d->z + dz;
                if (colh_at(nx, nz) >= d->y + 2 && floor_at(nx, d->y, nz)) { *x = (float)nx + 0.5f; *y = (float)d->y; *z = (float)nz + 0.5f; return true; }
            }
    *x = (float)d->x + 0.5f; *y = (float)d->y; *z = (float)d->z + 0.5f;
    return false;
}

void dens_tick(uint32_t frame)
{
    now = frame;
    const den_t *d;
    int n = dens_list(&d);   /* every frame: a moved window is swept at once, in the update, so that the drawing only reads */
    if (frame % 16) return;
    for (int i = 0; i < n; i++) {
        float dx = (float)d[i].x + 0.5f - P.x, dz = (float)d[i].z + 0.5f - P.z;
        if (dx * dx + dz * dz > 7.0f * 7.0f || cache.fl[i] & 2) continue;
        cache.fl[i] |= 2; dens_seen++;
        trail(TK_CAVE, 0 | den_state(&d[i]) << 2);
    }
}

/* ---------- signs ---------- */

static bool ground(int b) { return b == GRASS || b == DIRT || b == SAND || b == SNOW || b == GRAVEL; }

bool den_sign(int x, int z, uint32_t h, sign_see_t *o)
{
    const den_t *d;
    int n = dens_peek(&d);
    for (int i = 0; i < n; i++) {
        int ex = x - d[i].x, ez = z - d[i].z;
        if (ex * ex + ez * ez > 36 || (ex == 0 && ez == 0)) continue;
        int roll = (int)(h & 0xFFFF), y = colh_at(x, z);
        if (!in_window(x, z) || y <= 1 || y >= WH - 2 || !ground(get(x, y - 1, z))) return false;
        int kind = roll < 9000 ? SG_BONES : roll < 16000 ? SG_MUSK : roll < 24000 ? SG_PRINTS : SG_NONE;
        if (kind == SG_NONE) return false;
        *o = (sign_see_t){(float)x + 0.25f + (float)(h >> 18 & 7) * (0.5f / 8), (float)y + 0.04f, (float)z + 0.25f + (float)(h >> 21 & 7) * (0.5f / 8),
                          (uint8_t)kind, (uint8_t)(kind == SG_PRINTS ? 2 : h >> 24 & 3), (uint8_t)(h >> 26 & 7)};
        return true;
    }
    return false;
}

static int cave_floor(int x, int z)        /* the floor of the cave at this column nearest the player's height (a few steps down), else -1 */
{
    static const int8_t order[6] = {0, 1, -1, 2, -2, -3};
    int py = ffloor(P.y + 0.5f);
    if (!in_window(x, z)) return -1;
    for (int k = 0; k < 6; k++) if (floor_at(x, py + order[k], z)) return py + order[k];
    return -1;
}

bool cave_sign(int x, int z, uint32_t h, sign_see_t *o)
{
    int y = cave_floor(x, z);
    if (y < 0) return false;
    int zn = cave_zone(x, y, z), life = zn ? cave_life(x, y, z) : 0, roll = (int)(h & 0xFFFF);
    if (life < 12) return false;
    int kind = SG_NONE, look = 0;
    if (zn == CZ_ROOST && roll < 22000) { kind = SG_GUANO; look = life >= 60 && (h >> 16 & 3) == 0; }   /* guano under the roost; beetles and springtails on the thick of it */
    else if (zn != CZ_MOUTH && roll < 4000 + 40 * life) { kind = SG_PALE; look = (int)(h >> 16 & 3); }   /* pale fungus on what drifts in */
    if (kind == SG_NONE) return false;
    *o = (sign_see_t){(float)x + 0.25f + (float)(h >> 18 & 7) * (0.5f / 8), (float)y + 0.04f, (float)z + 0.25f + (float)(h >> 21 & 7) * (0.5f / 8), (uint8_t)kind, (uint8_t)look, (uint8_t)(h >> 24 & 7)};
    return true;
}

/* ---------- webs ---------- */

int web_prey(int x, int z)                 /* what flies and crawls there: the cell's plants x soil (cave_food's), more where it is warm (insects, R12) */
{
    int f = clampi(eco_plants(x, z) * (96 + eco_soil(x, z) / 2) / 256, 0, 255);
    return f * (4 + place_warm(climate_at(x, z))) / 19;
}

bool cave_web(int x, int z, uint32_t h, sign_see_t *o)   /* roll: h's low 16 bits against the life (a cave's own share); the rest of h: its looks */
{
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int y = cave_floor(x, z);
    if (y < 0) return false;
    int zn = cave_zone(x, y, z);
    if (!zn) return false;
    int life = cave_life(x, y, z);
    if (life < 12 || (int)(h & 0xFFFF) >= WEB_K_CAVE * life / (life + 60)) return false;
    int a = -1;
    for (int k = 0; k < 4 && a < 0; k++) {                      /* it hangs on a wall: a solid beside it at the height of the web */
        int q = (int)(h >> 18 & 3);
        if (bflag[get(x + d4[(k + q) & 3][0], y + 1, z + d4[(k + q) & 3][1])] & F_SOLID) a = (k + q) & 3;
    }
    if (a < 0) return false;
    bool tangle = zn != CZ_MOUTH;                               /* an orb at the mouth (moths and flies fly in), a sheet in the roost and the deep */
    uint8_t look = (uint8_t)((tangle ? WEB_TANGLE : 0) | ((h >> 20 & 7) < 3 ? WEB_SPIDER : 0) | (zn != CZ_DEEP && (h >> 23 & 7) == 0 ? WEB_MOTH : 0));
    *o = (sign_see_t){(float)x + 0.5f + 0.42f * (float)d4[a][0], (float)y + (tangle ? 0.62f : 0.92f), (float)z + 0.5f + 0.42f * (float)d4[a][1], SG_WEB, look, (uint8_t)(h >> 26 & 7)};
    return true;
}
