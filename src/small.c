/*
 * small.c - small life seen (ALIVE.md step 3): what a walker sees most in a real place is not big animals but birds,
 * butterflies and, on a summer evening, fireflies. A few at once round the player, drawn from the place and not saved:
 *
 *   birds       the land's own (its chorus: as many as its songs at a usual hour, a quarter of a minute's), on the
 *               ground or on a tree's top, hopping and pecking; one flies up and away as you come within 10 blocks
 *               (5 on a town's land: birds near people let them closer, about 6 m against 10 in the wild, Moller
 *               2008, Garcia-Arroyo 2023), the others near it with it, with a whirr of wings; at dusk they go
 *   butterflies over a flower (not a mushroom) or a scrub bush by day from 13 C in the sun, 17 C under a cloud, never in rain
 *               (the UK butterfly count's rules)
 *   a crow      at a fox's kill its first day (signs.c), the scavenger first there
 *   fireflies   over the grass of a plain or wet land in the four hours after a summer sunset from 14 C, three a
 *               place, each a half-second flash every
 *               2 to 7 s (Photinus kinds), slower the colder the night (kinds.c glow_period)
 *
 * Four more slots hold the kinds of LIFE.md (step 3: their slots, motion and medium; where and when each comes are
 * steps 6-9): a frog (sits and hops, or its eyes in the water), a bat (a jinking loop up in the air), a dragonfly
 * (hovers, darts), a heron (stands, wades) and a mouse (runs in dashes, or peeks from its hole).
 *
 * They move on 4-frame steps (fireflies 8), so a still view redraws seldom.
 */
#include <math.h>
#include <string.h>
#include "lightkeep.h"

static int iab(int v) { return v < 0 ? -v : v; }   /* (the board links no libc abs) */

typedef struct { int16_t x, z; uint8_t y, kind, look, dir; uint16_t t; } sm_t;   /* t: the frame it flew up (low 16 bits, | 1), 0 still there */
static sm_t sm[SMALL_N];
static uint32_t now;
int small_flushes;

#define FLY_T  60                          /* frames a bird is seen flying off */
#define PASS_T 160                         /* frames a passing bird is seen crossing */
#define L_WORM 8                           /* look: a bird down for worms (signs.c), over the place's own number */
#define L_TRUNK 32                         /* look: on a trunk's side (dir: which), not on top */
#define L_BACK 64                          /* look: a bird that flew up comes down again farther on */
#define L_PASS 128                         /* look: a bird passing over, not one that flew up */

/* Frogs (LIFE.md step 6): on a bank by water (its top grass, dirt, sand or gravel, the water level with it or a block
   under), each bank by a hash in slots of FROG_SLOT, as often as frog_k: the land's wetness, the season, the warmth.
   A walker within 3 blocks and it plops in (a ring, a plip), a sneak gets to 1.2; at 2 a break press on its bank
   takes it. Its eyes show in the water a while; the bank stays its till the slot ends. */
#define FROG_SLOT (45 * 30)                /* frames a bank keeps its frog */
#define FROG_R    10                       /* blocks round you a frog is looked for (none nearer than 4: no pop-in) */
#define FROG_MAX  2                        /* at once (of the four LIFE.md slots) */
#define FROG_BASE 3300                     /* a bank's chance a slot, per 65536, at the best: a spring pond's 20 banks
                                              show about one (a game-scale knob; frog_k's factors carry the place) */
#define FROG_DIVE (3 * 30)                 /* frames under after a plop */
#define FROG_EYES (15 * 30)                /* then its eyes at the top, till this */
static struct { int16_t x, z, bx, bz; uint8_t k, bk; uint16_t i; } pond;   /* the chorus's water (small_pond); bx..bk: this sweep's */
int small_plops, small_frogs;

size_t small_ram(void) { return sizeof sm + sizeof now + sizeof small_flushes + sizeof pond + sizeof small_plops * 2; }
void small_clear(void) { memset(sm, 0, sizeof sm); memset(&pond, 0, sizeof pond); }

static int n_of(int k) { int n = 0; for (int i = 0; i < SMALL_N; i++) n += sm[i].kind == k; return n; }
static int n_worm(void) { int n = 0; for (int i = 0; i < SMALL_N; i++) n += sm[i].kind == SK_BIRD && (sm[i].look & L_WORM); return n; }
static int deg(int c) { return T_FREEZE + c * DEG; }

static bool fly_ok(int x, int z)           /* a butterfly's weather */
{
    int t = (int)M.tod, set = night_start(), L = LK_DAY_LEN;
    if (t < L / 24 || t >= set - L / 24 || climate_weather_at(x, z)) return false;
    return climate_temp_now(x, z) >= deg(cloud_at(x, z) >= CL_SEEN ? 17 : 13);
}
static bool glow_ok(int x, int z)          /* a firefly's evening */
{
    int t = (int)M.tod, set = night_start(), L = LK_DAY_LEN, zn = climate_zone(x, z);
    if (t < set + L / 48 || t >= set + L / 6 || climate_weather_at(x, z) || (zn != Z_PLAIN && zn != Z_WET)) return false;
    return season_at(x, z, -1) <= SUMMER && climate_temp_now(x, z) >= deg(14);
}

static int spot(int lo, int hi, int salt, int *x, int *z)   /* a column lo..hi blocks off: its height, -1 none */
{
    uint32_t h = hash4((int)now, salt, 0, 77);
    float a = (float)(h & 1023) * (6.2832f / 1024), d = (float)(lo + (int)(h >> 10) % (hi - lo + 1));
    *x = ffloor(P.x + fcos(a) * d); *z = ffloor(P.z + fsin(a) * d);
    int y = colh_at(*x, *z);
    return in_window(*x, *z) && y > 0 && y < WH - 12 ? y : -1;
}

static bool add_crow(sm_t *s)              /* a crow comes to a fox's kill its first day (signs.c), half the looks */
{
    int kx, kz;
    if (!signs_kill_at(&kx, &kz) || iab(kx - ffloor(P.x)) >= 26 || iab(kz - ffloor(P.z)) >= 26 || !(now >> 3 & 1)) return false;
    for (int i = 0; i < SMALL_N; i++) if (sm[i].kind == SK_BIRD && !sm[i].t && iab(sm[i].x - kx) <= 1 && iab(sm[i].z - kz) <= 1) return false;
    int ky = colh_at(kx, kz);
    if (!in_window(kx, kz) || ky <= 0 || ky >= WH - 12) return false;
    *s = (sm_t){(int16_t)(kx + (int)(now >> 4 & 1)), (int16_t)kz, (uint8_t)ky, SK_BIRD, SONG_CROAK, 0, 0};
    return true;
}

static bool add_worm_bird(sm_t *s)         /* a thrush, or a crow, down on worm ground (signs.c) by day, half the looks, leaving room for the passers */
{
    int x, y, z, free = 0, wb = 0;
    for (int i = 0; i < SMALL_OLD; i++) free += !sm[i].kind, wb += sm[i].kind == SK_BIRD && (sm[i].look & L_WORM);
    if (free < 3 || !(now >> 4 & 1) || wb >= 2 || !worms_near(10, 24, &x, &y, &z) || y <= 0 || y >= WH - 12) return false;
    for (int i = 0; i < SMALL_N; i++) if (sm[i].kind == SK_BIRD && !sm[i].t && iab(sm[i].x - x) <= 3 && iab(sm[i].z - z) <= 3) return false;
    int song = SONG_CROAK;                         /* the place's thrush if it has one (blackbirds and robins pull worms off lawns) */
    for (int i = 0; i < 3; i++) if (chorus_song(x, z, i) == SONG_WHISTLE) song = SONG_WHISTLE;
    *s = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, SK_BIRD, (uint8_t)(song | L_WORM), 0, 0};
    trail(TK_WORM, 4 | (worms_wet() == 2) << 3);
    return true;
}

static void add_bird(sm_t *s, bool town)
{
    int x, z, y = spot(town ? 6 : 12, 26, 1, &x, &z);
    if (y < 0) return;
    int top = get(x, y - 1, z), ty = top == LEAVES ? y : -1, side = -1;   /* on a tree's crown */
    if (ty >= 0 && hash4(x, z, (int)now, 41) & 1) {   /* or under it, on the trunk's side that faces you, where a walker in the wood sees it */
        int g = y - 1;
        while (g > 1 && get(x, g - 1, z) != LOG && (get(x, g - 1, z) == LEAVES || get(x, g - 1, z) == AIR)) g--;
        while (g > 1 && get(x, g - 1, z) == LOG) g--;      /* g: the trunk's foot */
        int k = g + 1 + (int)(hash4(x, z, 0, 43) & 1), dx = P.x < (float)x ? -1 : 1, dz = P.z < (float)z ? -1 : 1;
        bool xs = fabsf(P.x - (float)x) > fabsf(P.z - (float)z);
        if (get(x, k, z) == LOG && get(x + (xs ? dx : 0), k, z + (xs ? 0 : dz)) == AIR) ty = k, side = xs ? (dx > 0 ? 0 : 1) : (dz > 0 ? 2 : 3);
    }
    if (ty < 0 && top != GRASS && top != DIRT && top != SAND && top != SNOW && top != GRAVEL) return;   /* not on water, stone or a roof */
    uint32_t h = hash4(x, z, (int)now, 13);
    int song = chorus_song(x, z, (int)(h % 3));
    for (int i = 0; i < 3; i++) {                  /* in a tree its woodland bird, on the ground its open one, if it has one */
        int c = chorus_song(x, z, (int)(h + (uint32_t)i) % 3);
        if ((SONG_WOOD >> c & 1) == (ty >= 0)) { song = c; break; }
    }
    *s = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(ty >= 0 ? ty : y), SK_BIRD, (uint8_t)(song | (side >= 0) * L_TRUNK), (uint8_t)(side & 3), 0};
}

static void add_fly(sm_t *s)
{
    int x, z, y = spot(3, 16, 2, &x, &z);
    if (y < 0) return;
    for (int dz = -4; dz <= 4; dz++) for (int dx = -4; dx <= 4; dx++) {   /* a flowering plant near there (world.h form_flowers: herbs stand in patches between the grass, it flies to one), or a bush of the scrub (bramble, hawthorn: nectar) */
        int fx = x + dx, fz = z + dz, fy = colh_at(fx, fz), b = fy < WH ? get(fx, fy, fz) : AIR;
        bool bush = fy > 0 && get(fx, fy - 1, fz) == LEAVES && (unsigned)(scrub_at(fx, fz, eco_plants(fx, fz)) - 1) < 2;
        if (((b < FLOWER_R || b > FLOWER_W || !form_flowers(plant_form(b, fx, fy, fz))) && !bush) || !fly_ok(fx, fz)) continue;
        *s = (sm_t){(int16_t)fx, (int16_t)fz, (uint8_t)fy, SK_FLY, (uint8_t)(hash4(fx, fz, 0, 17) & 3), 0, 0};
        return;
    }
}

static void add_glow(sm_t *s)
{
    int x, z, y = spot(3, 12, 3, &x, &z);
    if (y < 0 || get(x, y - 1, z) != GRASS || !glow_ok(x, z)) return;   /* (spot 3..12 blocks) */
    *s = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, SK_GLOW, 0, (uint8_t)(glow_period(x, z) / 2), 0};   /* dir: its period, in 2 frames */
}

static void add_pass(sm_t *s)              /* a bird crossing the sky near you, the place's own */
{
    int x, z, y = spot(20, 24, 4, &x, &z);
    if (y < 0) return;
    float a = (float)(hash4(x, z, (int)now, 23) % 1024) * (6.2832f / 1024), dx = P.x - (float)x, dz = P.z - (float)z;
    int d = 0; float best = -1e9f;
    for (int k = 0; k < 16; k++) {                 /* toward you, give or take 45 degrees */
        float dot = dx * fcos((float)k * (6.2832f / 16) - (a - 3.1416f) * 0.25f) + dz * fsin((float)k * (6.2832f / 16) - (a - 3.1416f) * 0.25f);
        if (dot > best) { best = dot; d = k; }
    }
    *s = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(y + 6 + (int)(hash4(x, z, 0, 29) % 6)), SK_BIRD,
                (uint8_t)(chorus_song(x, z, (int)(now % 3)) | L_PASS), (uint8_t)d, (uint16_t)(now | 1)};
}

static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
#define F_WILD 128                         /* dir: a frog of the bank (frogs()), not one a test put; its low bits the water's side */

int frog_k(int x, int z)                   /* a bank's chance of a frog a slot now, per 65536: wet land, spring, warmth */
{
    static const uint8_t zone[4] = {[Z_PLAIN] = 154, [Z_DESERT] = 26, [Z_COLD] = 102, [Z_WET] = 255},
        sea[4] = {[SPRING] = 255, [SUMMER] = 154, [AUTUMN] = 77, [WINTER] = 0};   /* out to breed in spring, gone under in winter */
    int t = climate_temp_now(x, z) - deg(5), sn = season_at(x, z, -1);
    if (t <= 0 || !sea[sn]) return 0;                  /* none under 5 C (common frogs spawn from about 5-8 C), full from 10 */
    return FROG_BASE * zone[climate_zone(x, z)] / 255 * sea[sn] / 255 * (t >= 5 * DEG ? 5 * DEG : t) / (5 * DEG);
}

static int bank(int x, int z, int *y)      /* a frog's bank: the water's side 0..3 (-1 none); y where it sits */
{
    int h = colh_at(x, z);
    if (!in_window(x, z) || h <= 1 || h >= WH - 2) return -1;
    int top = get(x, h - 1, z);
    if (top != GRASS && top != DIRT && top != SAND && top != GRAVEL) return -1;
    for (int k = 0; k < 4; k++) {
        int wt, d = fish_depth(x + d4[k][0], z + d4[k][1], &wt);
        if (d >= 1 && (wt == h - 1 || wt == h - 2)) { *y = h; return k; }
    }
    return -1;
}
static uint32_t frog_slot(int x, int z) { return (now + hash4(x, 0, z, 0xF206) % FROG_SLOT) / FROG_SLOT; }
static bool frog_holds(int x, int z, uint32_t sl, int k)   /* the bank has a frog in slot sl (k: frog_k) */
{
    return (hash4(x, (int)sl, z, 0xF207) & 65535) < (uint32_t)k;
}
static void frog_bank(const sm_t *s, int *x, int *z)   /* the bank of a frog on it or in the water off it */
{
    bool in = SMALL_MED(s->look) == LM_WATER;
    *x = s->x - (in ? d4[s->dir & 3][0] : 0); *z = s->z - (in ? d4[s->dir & 3][1] : 0);
}

bool small_frog_at(int x, int z)          /* (tests) a frog sitting on this bank now */
{
    for (int i = SMALL_OLD; i < SMALL_N; i++) if (sm[i].kind == SK_FROG && !sm[i].t && sm[i].x == x && sm[i].z == z) return true;
    return false;
}

static void plop(sm_t *s, int why)         /* it hops into the water: why 0 its slot ended, 1 a walker near, 2 a slow one close */
{
    int wx = s->x + d4[s->dir & 3][0], wz = s->z + d4[s->dir & 3][1], top;
    if (!fish_depth(wx, wz, &top)) top = s->y - 1;
    s->x = (int16_t)wx; s->z = (int16_t)wz; s->y = (uint8_t)top;
    s->look = (uint8_t)((s->look & ~(3 << 3)) | LM_WATER << 3); s->t = (uint16_t)(now | 1);
    fish_ring_at((float)wx + 0.5f, (float)wz + 0.5f, 0);
    sfx_at_pitch(SFX_PLIP, -4, (float)wx + 0.5f, (float)top + 1, (float)wz + 0.5f);   /* a plip a little deeper than a rise's */
    if (why) { small_plops++; trail(TK_FROG, why - 1); }
}

static void frogs(void)                    /* every 32 frames: a frog's slot over, and a new one on a bank near */
{
    int px = ffloor(P.x), pz = ffloor(P.z), k = frog_k(px, pz), nf = 0;
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_FROG || !(s->dir & F_WILD)) continue;
        int bx, bz;
        frog_bank(s, &bx, &bz);
        uint32_t sl = frog_slot(bx, bz);
        bool same = (sl & 7) == (uint32_t)(s->look >> 5);
        if (s->t) {                                /* in the water or taken: gone once its eyes are, the bank free again when its slot ends */
            if ((uint16_t)(now - s->t) < FROG_EYES) nf++;
            else if (!same || !frog_holds(bx, bz, sl, k)) { s->kind = 0; f = s; }
            continue;
        }
        nf++;
        if (same) continue;
        if (frog_holds(bx, bz, sl, k)) s->look = (uint8_t)((s->look & 31) | (sl & 7) << 5);   /* it stays */
        else plop(s, 0);
    }
    if (!k || !f || nf >= FROG_MAX || P.y < (float)colh_at(px, pz) - 3) return;
    int best = FROG_R * FROG_R + 1, bx = 0, bz = 0, by = 0, bd = -1;
    for (int dz = -FROG_R; dz <= FROG_R; dz++)
        for (int dx = -FROG_R; dx <= FROG_R; dx++) {
            int e = dx * dx + dz * dz, x = px + dx, z = pz + dz, y, d;
            if (e >= best || e < 16) continue;
            uint32_t sl = frog_slot(x, z), h = hash4(x, (int)sl, z, 0xF207) & 65535;
            if (h >= (uint32_t)k || (d = bank(x, z, &y)) < 0) continue;
            if (river_bed(x + d4[d][0], z + d4[d][1]) && h >= (uint32_t)k / 2) continue;   /* by a river half as many: they spawn in still water */
            bool held = false;
            for (int i = SMALL_OLD; i < SMALL_N; i++) {
                int hx, hz;
                if (sm[i].kind != SK_FROG) continue;
                frog_bank(&sm[i], &hx, &hz);
                held |= hx == x && hz == z;
            }
            if (held) continue;
            best = e; bx = x; bz = z; by = y; bd = d;
        }
    if (bd < 0) return;
    *f = (sm_t){(int16_t)bx, (int16_t)bz, (uint8_t)by, SK_FROG, (uint8_t)((hash4(bx, bz, 0, 0xF208) & 7) | LM_GROUND << 3 | (frog_slot(bx, bz) & 7) << 5), (uint8_t)(bd | F_WILD), 0};
    small_frogs++;
}

bool small_frog_take(int x, int y, int z)  /* the break press on block x, y, z: a frog sitting there taken (the caller gives I_FROG) */
{
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (s->kind != SK_FROG || !(s->dir & F_WILD) || s->t || s->x != x || s->z != z || (y != s->y - 1 && y != s->y)) continue;
        float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
        if (dx * dx + dz * dz > 2.0f * 2.0f) { plop(s, 2); return false; }   /* a reach from farther: it is off */
        s->look = (uint8_t)((s->look & ~(3 << 3)) | LM_AIR << 3); s->t = (uint16_t)(now | 1);   /* (held till its slot ends, unseen) */
        trail(TK_FROG, 2);
        return true;
    }
    return false;
}

static void pond_step(void)                /* at night one column of a sweep 4 apart round you: the nearest water with frogs */
{
    if (pond.i == 0) { pond.x = pond.bx; pond.z = pond.bz; pond.k = pond.bk; pond.bk = 0; }
    int gx = pond.i % 17 - 8, gz = pond.i / 17 - 8;
    pond.i = (uint16_t)((pond.i + 1) % (17 * 17));
    uint32_t h = hash4(gx, gz, (int)(now >> 9), 0xF209);
    int x = (ffloor(P.x) & ~3) + gx * 4 + (int)(h & 3), z = (ffloor(P.z) & ~3) + gz * 4 + (int)(h >> 2 & 3), top;
    int d = fish_depth(x, z, &top);
    if (d < 1 || d > 3 || !frog_k(x, z)) return;   /* the shallows */
    int k = river_bed(x, z) ? 1 : 2;
    float e = ((float)x - P.x) * ((float)x - P.x) + ((float)z - P.z) * ((float)z - P.z);
    float b = ((float)pond.bx - P.x) * ((float)pond.bx - P.x) + ((float)pond.bz - P.z) * ((float)pond.bz - P.z);
    if (k > pond.bk || (k == pond.bk && e < b)) { pond.bx = (int16_t)x; pond.bz = (int16_t)z; pond.bk = (uint8_t)k; }
}

int small_pond(int *x, int *z)             /* the water frogs call from now: 0 none, 1 a river, 2 still water */
{
    if (!pond.k || season_at(pond.x, pond.z, -1) > SUMMER || climate_temp_now(pond.x, pond.z) < deg(13)) return 0;   /* they call to breed, and not under 13 C */
    *x = pond.x; *z = pond.z;
    return pond.k;
}

static void fly_up(int i, bool town, bool quiet)   /* bird i and those sitting near it fly off, away from you */
{
    int n = 0;
    sm_t *a = &sm[i];
    for (int j = 0; j < SMALL_N; j++) {
        sm_t *s = &sm[j];
        if (s->kind != SK_BIRD || s->t || iab(s->x - a->x) > 6 || iab(s->z - a->z) > 6) continue;
        float dx = (float)s->x + 0.5f - P.x, dz = (float)s->z + 0.5f - P.z, best = -1e9f;
        for (int d = 0; d < 16; d++) {             /* the nearest of 16 ways to straight away */
            float dot = dx * fcos((float)d * (6.2832f / 16)) + dz * fsin((float)d * (6.2832f / 16));
            if (dot > best) { best = dot; s->dir = (uint8_t)d; }
        }
        s->dir = (uint8_t)((s->dir + (hash4(s->x, s->z, (int)now, 19) % 3) + 15) & 15);
        s->t = (uint16_t)(now | 1);
        if (hash4(s->x, s->z, (int)now, 31) & 1) s->look |= L_BACK;   /* half come down again farther on */
        n++;
    }
    if (quiet) return;
    small_flushes += n;
    mobs_heed((float)a->x + 0.5f, (float)a->z + 0.5f, WARY_SPREAD, false);   /* the grazers near look up */
    int song = a->look & 7;
    sfx_at_pitch(SFX_WINGS, song == SONG_COO || song == SONG_CROAK ? -5 : 2, (float)a->x + 0.5f, (float)a->y, (float)a->z + 0.5f);   /* a dove's or crow's wings are deeper */
    trail(TK_SMALL, (n > 1 ? 2 : 1) | song << 2 | town << 5);
}

static void fly_pos(const sm_t *s, int dt, float *x, float *y, float *z)   /* a flying bird dt frames on */
{
    float a = (float)s->dir * (6.2832f / 16), d = 0.27f * (float)dt, f = (float)dt / FLY_T;   /* 8 m/s */
    *x = (float)s->x + 0.5f + fcos(a) * d; *z = (float)s->z + 0.5f + fsin(a) * d; *y = (float)s->y;
    if (s->look & L_PASS) *y += 0.3f * fsin((float)dt * 0.2f);   /* a finch's bounding flight */
    else if (s->look & L_BACK) *y += 0.12f + 3.0f * fsin(3.1416f * f);   /* up and down again */
    else *y += 0.3f + (dt < 20 ? 0.15f * (float)dt : 3.0f + 0.04f * (float)(dt - 20));   /* up fast, then on away */
}

static void land(sm_t *s)                  /* the flight's end: down on the ground farther on, or gone */
{
    float x, y, z;
    fly_pos(s, FLY_T, &x, &y, &z);
    int bx = ffloor(x), bz = ffloor(z), by = colh_at(bx, bz), top = in_window(bx, bz) && by > 0 && by < WH ? get(bx, by - 1, bz) : AIR;
    s->kind = 0;
    if (!(s->look & L_BACK) || (s->look & L_PASS) || iab(by - s->y) > 2 || (top != GRASS && top != DIRT && top != SAND && top != SNOW && top != GRAVEL)) return;
    *s = (sm_t){(int16_t)bx, (int16_t)bz, (uint8_t)by, SK_BIRD, (uint8_t)(s->look & 7), 0, 0};
}

void small_put_as(int x, int z, int song, bool fly)   /* (tests) a bird of this song here, on the ground or passing over */
{
    for (int i = 0; i < SMALL_OLD; i++)
        if (!sm[i].kind) {
            sm[i] = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(colh_at(x, z) + (fly ? 2 : 0)), SK_BIRD, (uint8_t)(song | (fly ? L_PASS : 0)), 0, (uint16_t)(fly ? now | 1 : 0)};
            return;
        }
}
void small_put_fly(int x, int z, int look)
{
    for (int i = 0; i < SMALL_OLD; i++)
        if (!sm[i].kind) { sm[i] = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)colh_at(x, z), SK_FLY, (uint8_t)(look & 3), 0, 0}; return; }
}
void small_put_kind(int x, int y, int z, int kind, int medium, int look)
{
    for (int i = SMALL_OLD; i < SMALL_N; i++)
        if (!sm[i].kind) {
            sm[i] = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, (uint8_t)kind, (uint8_t)((look & 7) | (medium & 3) << 3), 0, 0};
            return;
        }
}
void small_put(int x, int z) { small_put_as(x, z, chorus_song(x, z, 0), false); }

void small_scare(float x, float z)         /* something ran here: the birds sitting near fly up */
{
    bool town = keep_land_at(ffloor(P.x), ffloor(P.z));
    for (int i = 0; i < SMALL_N; i++) {
        const sm_t *s = &sm[i];
        float dx = (float)s->x + 0.5f - x, dz = (float)s->z + 0.5f - z;
        if (s->kind == SK_BIRD && !s->t && dx * dx + dz * dz < 8.0f * 8.0f) fly_up(i, town, false);
    }
}

void small_tick(uint32_t frame)
{
    now = frame;
    int px = ffloor(P.x), pz = ffloor(P.z);
    bool town = keep_land_at(px, pz), day = M.tod < (uint32_t)night_start();
    float flee = (float)(town ? SMALL_FLEE / 2 : SMALL_FLEE);
    for (int i = 0; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) continue;
        if (s->t && s->kind != SK_FROG) { if ((uint16_t)(frame - s->t) >= (s->look & L_PASS ? PASS_T : FLY_T)) land(s); continue; }
        float dx = (float)s->x + 0.5f - P.x, dy = (float)s->y - P.y, dz = (float)s->z + 0.5f - P.z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > 34.0f * 34.0f || !in_window(s->x, s->z)) s->kind = 0;
        else if (s->kind == SK_FROG && (s->dir & F_WILD)) {   /* a walker within 3 blocks: it plops in; a sneak or a still one at 1.2 */
            bool walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
            if (!s->t && dy * dy < 9 && dx * dx + dz * dz < (walk ? 9.0f : 1.44f)) plop(s, walk ? 1 : 2);
        }
        else if (s->kind == SK_BIRD && (d2 < flee * flee || !day)) fly_up(i, town, !day);   /* at dusk they go to roost */
        else if (s->kind == SK_BIRD && frame % 8 == (uint32_t)i && mobs_hunter_near((float)s->x + 0.5f, (float)s->z + 0.5f, SMALL_SCOLD)) {
            sfx_at(SFX_SCOLD, (float)s->x + 0.5f, (float)s->y + 0.5f, (float)s->z + 0.5f);   /* a hunter near: it scolds and is off, and the grazers heed it */
            trail(TK_SMALL, 3 | RC_SCOLD << 2);
            fly_up(i, town, false);
            mobs_heed((float)s->x + 0.5f, (float)s->z + 0.5f, SMALL_HEED, true);
        }
    }
    if (M.tod >= (uint32_t)night_start()) pond_step(); else pond.k = pond.bk = 0;
    if (frame % 32 == 16) frogs();
    if (frame % 8) return;
    sm_t *o = &sm[frame / 8 % SMALL_OLD];              /* one a step: gone if its weather went */
    if ((o->kind == SK_FLY && !fly_ok(o->x, o->z)) || (o->kind == SK_GLOW && !glow_ok(o->x, o->z))) o->kind = 0;
    sm_t *f = NULL;
    for (int i = 0; i < SMALL_OLD; i++) if (!sm[i].kind) f = &sm[i];   /* (the LIFE.md kinds' slots are theirs) */
    if (!f || P.y < (float)colh_at(px, pz) - 3) return;   /* full, or under the ground */
    switch (frame / 8 % 3) {
    case 0: {                                      /* the place's birds: a quarter of its songs a minute sitting near, half passing over a minute */
        if (day && add_crow(f)) break;
        float n = day ? chorus_place(px, pz) : 0;
        if ((float)(hash4((int)frame, 0, 0, 37) % 1000) < n * (1000.0f / 150)) add_pass(f);
        else if (n_of(SK_BIRD) - n_worm() < (int)(n > 12 ? 3 : n / 4 + 0.5f)) add_bird(f, town);
        else if (day) add_worm_bird(f);            /* and more come down where there are worms */
        break;
    }
    case 1: if (n_of(SK_FLY) < 3) add_fly(f); break;
    default: add_glow(f); break;                   /* (at dusk the birds are gone: every place theirs) */
    }
}

bool small_see(int i, small_see_t *o)
{
    int j = i % 3;                                     /* a firefly's place holds three; the others one */
    const sm_t *s = &sm[i /= 3];
    if (!s->kind || (j && s->kind != SK_GLOW)) return false;
    uint32_t q = now & ~3u;                            /* moves on 4-frame steps */
    float ph = (float)((i * 37 + j * 91 + s->x * 7 + s->z) & 255) * 0.1f, x = (float)s->x + 0.5f, y = (float)s->y, z = (float)s->z + 0.5f;
    o->kind = s->kind; o->look = s->look & 7; o->wing = 0; o->who = (uint8_t)i; o->hx = s->x; o->hz = s->z; o->trunk = s->kind == SK_BIRD && !s->t && (s->look & L_TRUNK);
    o->medium = s->kind >= SK_FROG ? SMALL_MED(s->look) : s->kind == SK_BIRD && !s->t ? LM_GROUND : LM_AIR;
    if (s->kind == SK_BIRD && s->t) {                  /* flying */
        int dt = (int16_t)(uint16_t)(now - s->t);     /* (t is the frame | 1: on an even frame it is the next one) */
        fly_pos(s, dt < 0 ? 0 : dt, &x, &y, &z);
        o->wing = 1 + (now >> 1 & 1);
    } else if (s->kind == SK_BIRD) {                   /* a hop every 2 s, pecking */
        uint32_t h = hash4(s->x, s->z, (int)(now >> 6), 11);
        if (s->look & L_TRUNK) {                       /* on the trunk: creeping up and down its side */
            x += s->dir == 0 ? 0.6f : s->dir == 1 ? -0.6f : 0; z += s->dir == 2 ? 0.6f : s->dir == 3 ? -0.6f : 0;
            y += 0.2f + (float)(h & 7) * 0.08f;
        } else {
            x += ((float)(h & 7) - 3.5f) * 0.1f; z += ((float)(h >> 3 & 7) - 3.5f) * 0.1f;
            y += (h >> 6 & 1) && (now >> 3 & 1) ? 0.07f : 0.12f;
        }
    } else if (s->kind == SK_FLY) {                    /* fluttering round its flower */
        float b = fsin((float)q * 0.11f + ph);
        x += 0.7f * fsin((float)q * 0.05f + ph); z += 0.7f * fsin((float)q * 0.037f + ph * 2); y += 0.45f + 0.3f * (b < 0 ? -b : b);
        o->wing = 1 + (now >> 2 & 1);
    } else if (s->kind == SK_FROG) {                   /* sitting, a hop every few seconds; in the water its eyes at the top */
        uint32_t h = hash4(s->x, s->z, (int)(now >> 6), 71);
        int wild = s->dir & F_WILD, age = (uint16_t)(now - s->t);
        if (wild && s->t) {                           /* plopped: under a while, then its eyes, then gone (or taken) */
            if (o->medium != LM_WATER || age < FROG_DIVE || age >= FROG_EYES) return false;
            x -= (float)d4[s->dir & 3][0] * 0.2f - ((float)(h & 3) - 1.5f) * 0.1f; z -= (float)d4[s->dir & 3][1] * 0.2f - ((float)(h >> 2 & 3) - 1.5f) * 0.1f;
            y += 0.88f;                                /* the water's top */
        } else if (o->medium != LM_WATER) {
            if (wild) { x += (float)d4[s->dir & 3][0] * 0.3f; z += (float)d4[s->dir & 3][1] * 0.3f; }   /* at the bank's edge, facing the water */
            if (!(h & 3) && (now & 63) < 8) { y += 0.15f; x += ((float)(h >> 2 & 3) - 1.5f) * 0.05f * (float)(now & 7); o->wing = 1; }
        }
    } else if (s->kind == SK_BAT) {                    /* a jinking loop round its spot, 2-4 blocks up, wings fast */
        float a = (float)q * 0.09f + ph;
        x += 2.5f * fsin(a) + 0.6f * fsin(a * 3.7f); z += 2.5f * fcos(a * 1.3f) + 0.6f * fcos(a * 4.1f); y += 2.8f + 0.8f * fsin(a * 2.3f);
        o->wing = 1 + (now >> 1 & 1);
    } else if (s->kind == SK_DART) {                   /* hovers a second, darts to the next spot in four frames */
        uint32_t k = now >> 5, a = hash4(s->x, s->z, (int)k, 73), b = hash4(s->x, s->z, (int)k - 1, 73);
        float f = (now & 31) < 4 ? (float)(q & 31) * 0.25f : 1, ax = ((float)(a & 15) - 7.5f) * 0.12f, az = ((float)(a >> 4 & 15) - 7.5f) * 0.12f;
        float bx = ((float)(b & 15) - 7.5f) * 0.12f, bz = ((float)(b >> 4 & 15) - 7.5f) * 0.12f;
        x += bx + (ax - bx) * f; z += bz + (az - bz) * f; y += 0.7f + (float)(a >> 8 & 3) * 0.1f;
        o->wing = 1 + (now >> 1 & 1);
    } else if (s->kind == SK_HERON) {                  /* stands still, a slow step now and then */
        uint32_t h = hash4(s->x, s->z, (int)(now >> 7), 79);
        x += ((float)(h & 3) - 1.5f) * 0.15f; z += ((float)(h >> 2 & 3) - 1.5f) * 0.15f;
    } else if (s->kind == SK_MOUSE) {                  /* out: short dashes and stops; in its hole: the head at the mouth */
        if (o->medium != LM_SOIL) {
            uint32_t k = now >> 4, a = hash4(s->x, s->z, (int)k, 83), b = hash4(s->x, s->z, (int)k - 1, 83);
            float f = (now & 15) < 8 ? (float)(q & 15) * 0.125f : 1;
            float ax = ((float)(a & 7) - 3.5f) * 0.1f, az = ((float)(a >> 3 & 7) - 3.5f) * 0.1f, bx = ((float)(b & 7) - 3.5f) * 0.1f, bz = ((float)(b >> 3 & 7) - 3.5f) * 0.1f;
            x += bx + (ax - bx) * f; z += bz + (az - bz) * f;
            o->wing = f < 1;                               /* running */
        }
    } else {                                           /* a firefly: drifting low, lit a half second each period */
        if ((now + (uint32_t)(i * 3 + j) * 53) % (2u * s->dir) >= 15) return false;
        q = now & ~7u;
        x += 1.2f * fsin((float)q * 0.01f + ph) + (float)(j * 2 - 2); z += 1.2f * fsin((float)q * 0.013f + ph) + (float)(j % 2 * 3 - 1); y += 0.6f + 0.4f * fsin((float)q * 0.02f + ph);
    }
    o->x = x; o->y = y; o->z = z;
    return true;
}

uint32_t small_sig(void)
{
    uint32_t h = 0;
    small_see_t o;
    for (int i = 0; i < SMALL_SEE; i++)
        if (small_see(i, &o)) {                 /* the exact bits: a far one moved a hair still shades its pixels anew */
            uint32_t b[3];
            memcpy(b, &o.x, 4); memcpy(b + 1, &o.y, 4); memcpy(b + 2, &o.z, 4);
            h = (h ^ b[0]) * 16777619u; h = (h ^ b[1]) * 16777619u; h = (h ^ b[2]) * 16777619u;
            h = (h ^ (uint32_t)(i << 8 | o.wing)) * 16777619u;
        }
    return h;
}
