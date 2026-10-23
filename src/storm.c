/*
 * storm.c - lightning and thunder (milestone 16, WORLD.md rule 6), as the real thing: a bolt comes only out of a
 * cumulonimbus (the warm land's afternoon storm), at a distance from you from tens of metres to many kilometres
 * (a block is a metre); it strikes the tallest thing near its mark, a conductor (metal, water) as good as a
 * higher point, you too when you stand highest in the open. You see it at once (1 to 4 strokes a flicker apart,
 * dimmer with distance, through a roof a third, none in a cave) and hear it late, 3 s a kilometre, softer, deeper
 * and in a long roll when far. A strike in the world shocks you by the ground current (falling with the square of
 * the distance; through water, further), sets alight what burns (grass and leaves before wood, rain and a wet
 * year against it), the flame passing along what burns for as long as the material holds it, and fuses sand
 * to glass (a fulgurite). Fire is a lit block while it burns, then the material's ash. The bands: build/storm.
 */
#include "lightkeep.h"

#define GAME_MIN (LK_DAY_LEN / 1440 > 0 ? LK_DAY_LEN / 1440 : 1)   /* frames a game minute (a short test day: one) */
#define NTH   6                                            /* thunder on its way */
#define NFIRE 16                                           /* blocks burning at once */
#define NS    5                                            /* a bolt's mark: the tallest within this many blocks */
#define HEAR  16000                                        /* a flash further off is not seen, a thunder not heard */

static struct { uint16_t wait; uint8_t gain; int8_t semi; } th[NTH];
static struct { int32_t x, z; uint8_t y, b; uint16_t left; } fire[NFIRE];   /* b: what was there */
static uint8_t  flash_peak, flash_age, flash_n;
static uint16_t cnt[NST];

void storm_reset(void)
{
    memset(th, 0, sizeof th); memset(fire, 0, sizeof fire); memset(cnt, 0, sizeof cnt);
    flash_peak = 0; flash_age = 255; flash_n = 0;
}

int storm_count(int k) { return k >= 0 && k < NST ? cnt[k] : 0; }

static int isqrt(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }

int storm_thunder_wait(int dist) { return dist * TARGET_FPS / 340; }

/* ---------- the flash ---------- */

int storm_flash(void)
{
    static const uint8_t off[4] = {0, 3, 6, 10};            /* strokes a tenth of a second apart or so: the flicker */
    if (!in_world || !flash_peak || flash_age >= 30) return 0;
    int v = 0;
    for (int i = 0; i < flash_n; i++) {
        int a = flash_age - off[i];
        if (a < 0 || a >= 7) continue;
        int l = flash_peak * (7 - a) / 7 * (i ? 70 : 100) / 100;
        if (l > v) v = l;
    }
    int s = sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
    return s == 0 ? v : s <= SKY_R ? v / 3 : 0;               /* open sky; a roof or a window; a cave */
}

/* ---------- fire ---------- */

static int eff_wet(void)                                    /* the rain, and the year's drought against it */
{
    int w = climate_wet() + climate_wetyear() / 2;
    return w < 0 ? 0 : w > 255 ? 255 : w;
}

/* Grass cures in a drought (the soil as dry as wilts a crop): dry grass catches as readily as a plant, then the
   ground is bare earth; green grass does not burn. Other blocks by their material. */
static int burn_of(int b, int x, int z)
{
    if (b == GRASS) return climate_soil(x, z) <= -CROP_DRY ? mat[MAT_PLANT].burn : 0;
    return mat_of(b)->burn;
}

static bool ignite(int x, int y, int z)
{
    int b = get(x, y, z);
    const mat_t *m = mat_of(b);
    if (!burn_of(b, x, z) || b == LAMP) return false;
    for (int i = 0; i < NFIRE; i++) if (!fire[i].left) {
        if (!set_block(x, y, z, LAMP)) return false;
        fire[i].x = x; fire[i].z = z; fire[i].y = (uint8_t)y; fire[i].b = (uint8_t)b;
        fire[i].left = (uint16_t)((b == GRASS ? 2 : m->fuel) * GAME_MIN + GAME_MIN / 2);
        cnt[ST_FIRE]++;
        return true;
    }
    return false;
}

/* A game minute: the flames spread, the spent go to ash. A fire runs with the wind: to the block downwind at twice
   the odds, upwind at half (a grass fire's head runs with the wind, its back creeps against it); over grass up or
   down a step, as a fire runs over the lie of the land. */
static void burn_step(uint32_t frame)
{
    int w = eff_wet();
    uint32_t was = 0;                                          /* the blocks alight before this minute: what catches now spreads from the next */
    for (int i = 0; i < NFIRE; i++) if (fire[i].left) was |= 1u << i;
    for (int i = 0; i < NFIRE; i++) {
        if (!(was >> i & 1)) continue;
        int x = (int)fire[i].x, y = fire[i].y, z = (int)fire[i].z;
        uint32_t h = hash4(x + (int)frame, y, z, 0xF17E);
        if (fire[i].left > GAME_MIN) fire[i].left -= GAME_MIN; else fire[i].left = 1;
        if (w > 200 && (h & 7) == 0) fire[i].left = 1;       /* a downpour puts it out */
        if (fire[i].left > 1) {
            static const int8_t d[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, -1, 0}};
            int wind = climate_wind(z);
            for (int k = 0; k < 6; k++) {                    /* heat goes up best, down worst */
                int nx = x + d[k][0], ny = y + d[k][1], nz = z + d[k][2], burn = burn_of(get(nx, ny, nz), nx, nz);
                if (!burn && k < 4 && fire[i].b == GRASS)    /* a grass fire: the grass a step up or down */
                    for (int s = -1; s <= 1 && !burn; s += 2) if (get(nx, y + s, nz) == GRASS && get(nx, y + s + 1, nz) == AIR) { ny = y + s; burn = burn_of(GRASS, nx, nz); }
                if (!burn) continue;
                int p = (255 - burn) * (256 - w) / 256;
                if (k == 4) p *= 2; else if (k == 5) p /= 2;
                else if (k < 2) p = d[k][0] == wind ? p * 2 : p / 2;   /* with the wind, against it */
                if ((int)((h >> (4 + k * 3)) & 255) < p) ignite(nx, ny, nz);
            }
            continue;
        }
        fire[i].left = 0;
        const mat_t *m = &mat[bmat[fire[i].b]];
        set_block(x, y, z, fire[i].b == GRASS ? DIRT : m->ash);   /* burnt grass: bare earth, the grass comes back over it from its edge */
    }
}

int storm_burning(void) { int n = 0; for (int i = 0; i < NFIRE; i++) n += fire[i].left != 0; return n; }

bool storm_fire_near(float x, float z, int r, float *fx, float *fz)
{
    int best = r * r + 1;
    for (int i = 0; i < NFIRE; i++) {
        if (!fire[i].left) continue;
        int dx = (int)fire[i].x - ffloor(x), dz = (int)fire[i].z - ffloor(z), d = dx * dx + dz * dz;
        if (d < best) { best = d; *fx = (float)fire[i].x + 0.5f; *fz = (float)fire[i].z + 0.5f; }
    }
    return best <= r * r;
}

/* ---------- a bolt ---------- */

static int top_of(int x, int z)                             /* the highest cell that is not air */
{
    for (int y = WH - 1; y > 0; y--) if (get(x, y, z) != AIR) return y;
    return 0;
}

static int current(int r, bool wet)                         /* the ground current at r blocks: the square of the distance; through water, further */
{
    int d = 40 * 4 / (4 + r * r);
    if (wet) { int w = 40 * 3 / (3 + r); if (w > d) d = w; if (r > 20) d = 0; }
    return d;
}

static void shock(int dmg, float fx, float fz)
{
    if (dmg < 1) return;
    cnt[ST_HURT]++;
    float dx = P.x - fx, dz = P.z - fz, n = (dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz);   /* thrown away from it, a step or two: not as far as it was (a throw of the distance away streamed the whole window in a frame) */
    float k = n > 2.0f ? 2.0f / n : 1.0f;
    player_hurt(dmg, dx * k, dz * k, HC_OTHER);
}

static void land(int cx, int cz, uint32_t h)                /* a bolt that came down inside the window */
{
    int bx = cx, bz = cz, by = 0, best = -1;
    bool me = false;
    for (int dz = -NS; dz <= NS; dz++) for (int dx = -NS; dx <= NS; dx++) {
        int x = cx + dx, z = cz + dz;
        if (dx * dx + dz * dz > NS * NS || !in_window(x, z)) continue;
        int y = top_of(x, z), sc = y * 8 + mat_of(get(x, y, z))->conduct / 16 + (int)(hash4(x, z, (int)h, 0x57) & 3);
        if (sc > best) { best = sc; bx = x; bz = z; by = y; me = false; }
    }
    int px = ffloor(P.x), pz = ffloor(P.z), py = ffloor(P.y);   /* you, the tallest in the open: a strike's choice too */
    if (px - cx <= NS && cx - px <= NS && pz - cz <= NS && cz - pz <= NS && sky_at(px, py + 1, pz) == 0) {
        int sc = (py + 2) * 8 + mat[MAT_FLESH].conduct / 16 + (int)(hash4(px, pz, (int)h, 0x58) & 3);
        if (sc > best) { best = sc; bx = px; bz = pz; by = py + 1; me = true; }
    }
    cnt[ST_NEAR]++;
    int tb = get(bx, by, bz);
    float fx = (float)bx + 0.5f, fz = (float)bz + 0.5f, dx = P.x - fx, dz = P.z - fz;
    int r = isqrt((int)(dx * dx + dz * dz));
    if (me) shock(((h >> 9) & 3) == 0 ? 20 : 16, fx, fz);   /* a direct hit: nearly all ten hearts, and one time in four the heart stops */
    else {
        int pb = get(px, py, pz), pb1 = get(px, py + 1, pz);
        shock(current(r, pb == WATER || pb1 == WATER), fx, fz);
    }
    for (int i = 0; i < MAX_MOBS; i++) {                       /* the animals stand on the same ground: a herd in a field dies of it */
        mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;
        float mx = m->x - fx, mz = m->z - fz;
        int mr = isqrt((int)(mx * mx + mz * mz)), d = current(mr, get(ffloor(m->x), ffloor(m->y), ffloor(m->z)) == WATER);
        if (d < 1) continue;
        cnt[ST_BEAST]++;
        mob_shock(i, d, mx, mz);
    }
    if (me) return;
    if (tb == SAND) {                                          /* a fulgurite: sand fused to glass, a tube down */
        set_block(bx, by, bz, GLASS);
        if (get(bx, by - 1, bz) == SAND) set_block(bx, by - 1, bz, GLASS);
        cnt[ST_FULG]++;
    } else if (tb == STONE || tb == COBBLE) {                  /* rock struck cracks: the water in it turns to steam and bursts it */
        set_block(bx, by, bz, tb == STONE ? COBBLE : GRAVEL);
        cnt[ST_SPLIT]++;
    } else if (tb == GRASS && !burn_of(GRASS, bx, bz)) {
        set_block(bx, by, bz, DIRT);                           /* green ground scorched bare (dry grass catches, below) */
    } else if (tb == LOG || tb == PLANKS) {                    /* wood struck splits: the sap boils and blasts the top off (a house's timber too) */
        set_block(bx, by, bz, AIR);
        if (tb == LOG && get(bx, by - 1, bz) == LOG && (h >> 11 & 1)) set_block(bx, by - 1, bz, AIR);
        cnt[ST_SPLIT]++;
        static const int8_t d6[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, -1, 0}};
        for (int k = 0; k < 6; k++) {                          /* the splinters and the heat light what is beside it */
            int nb = get(bx + d6[k][0], by + d6[k][1], bz + d6[k][2]), burn = mat_of(nb)->burn;
            if (burn && (int)((h >> (13 + k * 3)) & 255) < (255 - burn) * (256 - eff_wet()) / 256) ignite(bx + d6[k][0], by + d6[k][1], bz + d6[k][2]);
        }
        return;
    }
    int burn = burn_of(tb, bx, bz);
    if (burn) {                                /* what burns catches by its own heat, the rain and a wet year against it */
        int p = (255 - burn) * (256 - eff_wet()) / 256;
        if ((int)(h & 255) < p) ignite(bx, by, bz);
    }
}

void storm_strike(int x, int z, int dist, uint32_t h)
{
    cnt[ST_STRIKE]++;
    flash_peak = dist <= 500 ? 255 : dist > HEAR ? 0 : (uint8_t)(255 * 500 / dist < 12 ? 12 : 255 * 500 / dist);
    flash_age = 0; flash_n = (uint8_t)(1 + (h >> 8) % 4);
    if (dist <= HEAR) {                                        /* the sound comes late, softer, lower, then in a roll */
        int w = storm_thunder_wait(dist), g = 255 * 1000 / (1000 + dist), semi = dist < 300 ? 0 : dist < 1500 ? -2 : dist < 4000 ? -4 : -6;
        if (g < 20) g = 20;
        int s = sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z));
        if (s > SKY_R) g = g * 15 / 100; else if (s > 0) g /= 2;   /* a cave hears little; a roof dulls it */
        for (int n = 0; n < 2; n++) {                          /* the channel is long: its far end comes after the near */
            if (n && dist < 1000) break;
            for (int i = 0; i < NTH; i++) if (!th[i].wait) {
                th[i].wait = (uint16_t)(w + n * dist / 220 + 1); th[i].gain = (uint8_t)(n ? g / 2 : g); th[i].semi = (int8_t)(semi - n * 2);
                break;
            }
        }
    }
    if (in_window(x, z)) land(x, z, h);
}

void storm_tick(uint32_t frame)
{
    if (flash_age < 255) flash_age++;
    for (int i = 0; i < NTH; i++) if (th[i].wait && --th[i].wait == 0) {
        cnt[ST_THUNDER]++;
        sfx_thunder((float)th[i].gain / 255.0f, th[i].semi);
    }
    if (frame % GAME_MIN == 0) burn_step(frame);
    if (frame % 3 == 0) {                                      /* smoke off what burns, leaning downwind: a block in turn */
        int i = (int)(frame / 3 % NFIRE);
        if (fire[i].left) fx_smoke((int)fire[i].x, fire[i].y + 1, (int)fire[i].z, climate_wind((int)fire[i].z));
    }
    if (frame % 15 != 3 || !in_world) return;
    uint32_t h = hash4((int)frame, (int)M.day, 5, 0x57A4);     /* twice a second a place in the sky is tried */
    int dist = (40 << (h % 8)) * (8 + (int)((h >> 4) & 7)) / 8;   /* 40 m .. 9 km, as many a decade */
    float a = (float)((h >> 8) & 1023) * (6.2832f / 1024.0f);
    int x = ffloor(P.x + (float)dist * fcos(a)), z = ffloor(P.z + (float)dist * fsin(a));
    if (cloud_kind(x, z) != CK_CB) return;
    if ((int)((h >> 20) % 12) != 0) return;                    /* a cell flashes about every 10 s */
    storm_strike(x, z, dist, h >> 3);
}

size_t storm_ram(void) { return sizeof th + sizeof fire + sizeof flash_peak + sizeof flash_age + sizeof flash_n + sizeof cnt; }
