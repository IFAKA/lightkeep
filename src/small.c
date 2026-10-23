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
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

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
static struct { int16_t x, z, bx, bz, rx, rz, rbx, rbz; uint8_t k, bk, rk, rbk; uint16_t i; } pond;   /* the chorus's water (small_pond); bx..bk: this sweep's;
                                              rx..rk: the bats' roost (small_roost), rbx..rbk this sweep's */
int small_plops, small_frogs;

/* Bats and moths (LIFE.md step 7). Moths come to a light open to the sky at night: the nearest MOTH_N placed ones (a
   sweep over the edits, 64 a frame) and the one in your hand, up to MOTH_PER each, as the warmth lets a small
   cold-blooded one out at night (life.h life_hour: none under 13 C, all from 18), none in rain, half under a bright
   full moon (light traps catch a half to a third as many then: Williams 1936, Yela & Holyoak 1997). Bats leave their
   roost 20-35 game minutes after sunset (R10, pipistrelles), none under 5 C or in rain: from the nearest cave mouth (a
   column open 3 blocks under the land's top) or old tree the night's sweep found, else in from farther off. Each feeds
   a minute or two at a spot, a jinking loop over it, then flies on: a light with moths first (pipistrelles hunt at
   street lamps: Rydell 1992), then water, a column of it six times one of open ground (bats were busiest over rivers
   and lakes: Vaughan, Jones & Harris 1997), a clearing in a wood twice; never over a wood's roof. Most in the first
   two hours; they go home half an hour before dawn. */
#define BAT_EARLY 20                       /* game minutes after sunset the first leave the roost (R10) */
#define BAT_LATE  35
#define BAT_COLD  5                        /* C: none under (R10) */
#define BAT_MAX   2                        /* at once (of the four LIFE.md slots, beside the frogs) */
#define BAT_GO    120                      /* frames a bat flies from one spot to the next (20 blocks at 5 m/s) */
#define BAT_FAR   8                        /* nibble steps of 3 blocks: where a bat with no roost near comes in from */
#define BL_ROOST  2                        /* look: it came from the roost */
#define BL_HOME   4                        /* look: going home */
#define BL_LIT    32                       /* look: its spot a light with moths */
#define BL_WATER  64                       /* look: its spot over water */
#define BL_WILD   128                      /* look: the place's own (not a test's) */
#define MOTH_N    3                        /* placed lights watched */
#define MOTH_R    16                       /* blocks round you */
static struct { int16_t x, z; uint8_t y, n; } lit[MOTH_N];   /* y 0: none; n: its moths now */
static uint16_t lit_i;                     /* the sweep's place in the edits */
static uint8_t moth_k, held_n;             /* the moths' chance at a light now, of 255; at the light in your hand */
int small_bats;

/* Heron and dragonflies (LIFE.md step 8). A grey heron stands in water 1-2 deep and goes where the take is: a cell's chance of a
   heron is in proportion to its fish_rate (the bites, which the fish you see follow) up to HERON_FULL, none under HERON_RATE
   (herons crowd where the intake is best and give a poor spot up; Gwiazda & Amirowicz 2006 found them at the reach whose fish
   were biggest, not the one with most fish, so what counts is the reward and not the fish count: here the rate, which the
   depth already makes bigger water better). A 4x4 cell of such water holds one in a slot of HERON_SLOT by a hash, as often as the hour has it
   (dawn and dusk most: it feeds when the fish rise); nothing stored. It strikes now and then (a window of 32 frames, one
   in HERON_STRIKE): the fish its mass takes (life.h window, 1.5 kg: 15 g to 1.5 kg of fish; Gwiazda & Amirowicz 2006: it
   picks the bigger ones), or a frog sitting on the bank within 4 blocks. A walker within HERON_FLEE (14 blocks, 8 creeping:
   wading birds flush at about 30 m from a person on foot, Rodgers & Smith 1997, here in the game's shorter sight) and it
   flies off slowly, for HERON_FLY frames, and that water is left alone for HERON_REST. A dragonfly hovers over water in
   the sun: none under 15 C, all by 20 C; under cloud 20 to 25 (May 1991, Anax junius); none in rain; it darts off from a
   walker within 3.5 blocks (2 creeping) to the water farther on, and drifts to another spot now and then. */
#define HERON_SLOT (180 * 30)              /* frames a cell keeps its heron */
#define HERON_BASE 3000                    /* a cell's chance a slot, per 65536, at a dawn (a pond's 60 cells show one now and then) */
#define HERON_RATE 40                      /* fish_rate (of 256) under which a spot is not worth the wait (it gives up: intake under the cost of standing) */
#define HERON_FULL 200                     /* fish_rate at which a spot is as good as it gets for a heron: a 2-deep open spot at the warmth's best */
#define HERON_MIN  12                      /* blocks off: none nearer come (no pop-in) */
#define HERON_R    22
#define HERON_FLEE 14.0f
#define HERON_CREEP 8.0f
#define HERON_FLY  240                     /* frames it is seen flying off */
#define HERON_REST (150 * 30)              /* frames the water it left is left alone */
#define HERON_STRIKE 14                    /* one window of 32 frames in this many holds a strike */
#define HL_WILD    32                      /* look: the place's own */
#define DART_MAX   2
#define DART_GO    30                      /* frames a dragonfly glides to its next spot */
#define DART_FLEE  3.5f
#define DART_CREEP 2.0f
static struct { int16_t x, z; uint16_t t; } hflush;   /* where a heron flew off from and when (t | 1; 0 none) */
int small_crickets, small_hops;
static struct { int16_t x, z; uint16_t t; } oflush;   /* where an otter fled from and when (t | 1; 0 none) */
int small_otters, small_odives, small_ocatch, small_ohaul, small_otook, small_oflee[2];
int small_mice, small_herons, small_darts, small_strikes, small_hflush[2];

size_t small_ram(void) { return sizeof sm + sizeof now + sizeof small_flushes + sizeof pond + sizeof small_plops * 3 + sizeof lit + sizeof lit_i + 2 + sizeof hflush + sizeof oflush; }
void small_clear(void) { memset(sm, 0, sizeof sm); memset(&pond, 0, sizeof pond); memset(lit, 0, sizeof lit); memset(&hflush, 0, sizeof hflush); memset(&oflush, 0, sizeof oflush); moth_k = held_n = 0; }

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
    if (pond.i == 0) {
        pond.x = pond.bx; pond.z = pond.bz; pond.k = pond.bk; pond.bk = 0;
        pond.rx = pond.rbx; pond.rz = pond.rbz; pond.rk = pond.rbk; pond.rbk = 0;
    }
    int gx = pond.i % 17 - 8, gz = pond.i / 17 - 8;
    pond.i = (uint16_t)((pond.i + 1) % (17 * 17));
    uint32_t h = hash4(gx, gz, (int)(now >> 9), 0xF209);
    int x = (ffloor(P.x) & ~3) + gx * 4 + (int)(h & 3), z = (ffloor(P.z) & ~3) + gz * 4 + (int)(h >> 2 & 3), top;
    float e = ((float)x - P.x) * ((float)x - P.x) + ((float)z - P.z) * ((float)z - P.z);
    int r = e < 24.0f * 24 ? small_roost_k(x, z) : 0;   /* the bats' roost: a cave mouth before an old tree, then the nearest */
    float rb = ((float)pond.rbx - P.x) * ((float)pond.rbx - P.x) + ((float)pond.rbz - P.z) * ((float)pond.rbz - P.z);
    if (r && (r > pond.rbk || (r == pond.rbk && e < rb))) { pond.rbx = (int16_t)x; pond.rbz = (int16_t)z; pond.rbk = (uint8_t)r; }
    int d = fish_depth(x, z, &top);
    if (d < 1 || d > 3 || !frog_k(x, z)) return;   /* the shallows */
    int k = river_bed(x, z) ? 1 : 2;
    float b = ((float)pond.bx - P.x) * ((float)pond.bx - P.x) + ((float)pond.bz - P.z) * ((float)pond.bz - P.z);
    if (k > pond.bk || (k == pond.bk && e < b)) { pond.bx = (int16_t)x; pond.bz = (int16_t)z; pond.bk = (uint8_t)k; }
}

int small_pond(int *x, int *z)             /* the water frogs call from now: 0 none, 1 a river, 2 still water */
{
    if (!pond.k || season_at(pond.x, pond.z, -1) > SUMMER || climate_temp_now(pond.x, pond.z) < deg(13)) return 0;   /* they call to breed, and not under 13 C */
    *x = pond.x; *z = pond.z;
    return pond.k;
}

int small_roost_k(int x, int z)             /* a bats' roost: 2 a cave mouth (a column open 3 under the land's top), 1 an old tree, 0 none */
{
    int top;
    if (!in_window(x, z)) return 0;
    if (!fish_depth(x, z, &top) && !river_bed(x, z) && height_at(x, z) - colh_at(x, z) >= 3) return 2;
    tree_t t;
    int st = tree_at(x, z, &t);
    return st == TS_OLD || st == TS_SNAG ? 1 : 0;
}
int small_roost(int *x, int *z) { *x = pond.rx; *z = pond.rz; return pond.rk; }

static int gmin(int m) { return m * (LK_DAY_LEN / 1440); }   /* frames in m game minutes */

static int moths_now(void)                 /* the moths' chance at a light now, of 255: night, warmth, rain, the moon */
{
    int px = ffloor(P.x), pz = ffloor(P.z), t = (int)M.tod, set = night_start(), c = climate_temp_now(px, pz);
    if (t < set + gmin(15) || t >= LK_DAY_LEN - gmin(10) || climate_wet() >= 48 || c < deg(13)) return 0;   /* (rain: as the worms read it) */
    int k = c >= deg(18) ? 255 : 64 + 191 * (c - deg(13)) / (deg(18) - deg(13));
    return moon_light() > 0 ? k / 2 : k;
}

static int moths_at(int x, int y, int z)   /* moths at a light there: open to the sky */
{
    if (!moth_k || colh_at(x, z) > y + 1) return 0;
    return (MOTH_PER * moth_k + (int)(hash4(x, y, z, 0xB07) & 255)) >> 8;
}

static void lights_step(void)              /* every frame: the lights watched still there; 64 edits of the sweep for nearer ones */
{
    int px = ffloor(P.x), pz = ffloor(P.z);
    for (int i = 0; i < MOTH_N; i++) {
        int x = lit[i].x, y = lit[i].y, z = lit[i].z, b;
        if (!y) continue;
        if (!in_window(x, z) || iab(x - px) > MOTH_R + 2 || iab(z - pz) > MOTH_R + 2 || (b = get(x, y, z)) >= NBLOCK || !(bflag[b] & F_LIGHT)) { lit[i].y = 0; lit[i].n = 0; continue; }
    }
    for (int k = 0; k < 64 && nedits > 0; k++) {
        if (lit_i >= nedits) lit_i = 0;
        const edit_t *e = &edits[lit_i++];
        int b = edit_block(e->b), x = edit_x(e), y = e->y, z = edit_z(e), d = (x - px) * (x - px) + (z - pz) * (z - pz), far = -1, fd = -1;
        if (b >= NBLOCK || !(bflag[b] & F_LIGHT) || d > MOTH_R * MOTH_R || !y || !in_window(x, z)) continue;
        bool in = false;
        for (int i = 0; i < MOTH_N; i++) {
            if (lit[i].y == y && lit[i].x == x && lit[i].z == z) in = true;
            int f = lit[i].y ? (lit[i].x - px) * (lit[i].x - px) + (lit[i].z - pz) * (lit[i].z - pz) : 1 << 30;
            if (f > fd) { fd = f; far = i; }
        }
        if (in || fd <= d) continue;
        lit[far].x = (int16_t)x; lit[far].z = (int16_t)z; lit[far].y = (uint8_t)y; lit[far].n = 0;
    }
}

static void moths(void)                    /* every 32 frames: how many at each light */
{
    moth_k = (uint8_t)moths_now();
    for (int i = 0; i < MOTH_N; i++) {
        if (!lit[i].y) continue;
        int n = moths_at(lit[i].x, lit[i].y, lit[i].z);
        if (n && !lit[i].n) trail(TK_BAT, 1 | n << 3);   /* moths came to a light */
        lit[i].n = (uint8_t)n;
    }
    held_n = (uint8_t)(hl_on ? moths_at(hl_x, hl_y, hl_z) : 0);
}

int small_moths(int x, int z, int r)       /* moths at the placed light nearest x, z within r blocks (0 none) */
{
    int n = 0, best = r * r + 1;
    for (int i = 0; i < MOTH_N; i++) {
        int d = (lit[i].x - x) * (lit[i].x - x) + (lit[i].z - z) * (lit[i].z - z);
        if (lit[i].y && d < best) { best = d; n = lit[i].n; }
    }
    return n;
}

static int bat_k(int x, int z)             /* the bats' chance now, of 256: out from their emergence till half an hour before dawn, warmth, rain */
{
    int t = (int)M.tod, set = night_start(), em = set + gmin(BAT_EARLY + (int)(hash4(x >> 5, (int)M.day, z >> 5, 0xBA7) % (BAT_LATE - BAT_EARLY + 1)));
    int c = climate_temp_now(x, z);
    if (t < em || t >= LK_DAY_LEN - gmin(30) || climate_wet() >= 48 || c < deg(BAT_COLD)) return 0;
    int k = c >= deg(12) ? 256 : 64 + 192 * (c - deg(BAT_COLD)) / (deg(12) - deg(BAT_COLD));
    return t < em + gmin(120) ? k : k / 2;     /* most in the first two hours, when the insects are */
}

static int bat_spot(uint32_t h, int *x, int *y, int *z)   /* where a bat feeds next: BL_LIT, BL_WATER or 0 (open ground); -1 none */
{
    int px = ffloor(P.x), pz = ffloor(P.z), w[MOTH_N + 8], cx[MOTH_N + 8], cy[MOTH_N + 8], cz[MOTH_N + 8], cl[MOTH_N + 8], n = 0, sum = 0;
    for (int i = 0; i < MOTH_N; i++)               /* a light with moths: a feast */
        if (lit[i].y && lit[i].n) { cx[n] = lit[i].x; cy[n] = lit[i].y; cz[n] = lit[i].z; cl[n] = BL_LIT; w[n] = 3 * lit[i].n; sum += w[n++]; }
    for (int k = 0; k < 8; k++) {                  /* 8 columns 5 to 14 blocks round */
        uint32_t g = hash4(px, k, pz, h);
        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(5 + (g >> 10) % 10);
        int bx = ffloor(P.x + fcos(a) * r), bz = ffloor(P.z + fsin(a) * r), top, wt;
        if (!in_window(bx, bz)) continue;
        if (fish_depth(bx, bz, &top)) { cy[n] = top + 1; cl[n] = BL_WATER; wt = 6; }   /* over water: the midges hatch there */
        else {
            int gy = colh_at(bx, bz), b = gy > 0 && gy < WH ? get(bx, gy - 1, bz) : AIR;
            if (b != GRASS && b != DIRT && b != SAND && b != SNOW && b != GRAVEL && b != FARMLAND) continue;   /* not over a wood's roof, stone or a building */
            cy[n] = gy; cl[n] = 0; wt = tree_share(bx, bz) ? 2 : 1;   /* a clearing in a wood: its edge */
        }
        cx[n] = bx; cz[n] = bz; w[n] = wt; sum += wt; n++;
    }
    if (!sum) return -1;
    int pick = (int)(hash4((int)h, px, pz, 0xBA8) % (uint32_t)sum), i = 0;
    while (pick >= w[i]) pick -= w[i++];
    *x = cx[i]; *y = cy[i]; *z = cz[i];
    return cl[i];
}

static void bat_from(sm_t *s, int fx, int fz)   /* it flies to its spot from fx, fz (nibbles of 3 blocks: 24 at most) */
{
    int dx = clampi((fx - s->x) / 3, -8, 7), dz = clampi((fz - s->z) / 3, -8, 7);
    s->dir = (uint8_t)((dx & 15) | (dz & 15) << 4);
    s->t = (uint16_t)(now | 1);
}
static int bat_dx(const sm_t *s) { return ((s->dir & 15) ^ 8) - 8; }
static int bat_dz(const sm_t *s) { return ((s->dir >> 4) ^ 8) - 8; }

static void bats(void)                     /* every 32 frames: a bat moves on, goes home, or comes out */
{
    int px = ffloor(P.x), pz = ffloor(P.z), k = bat_k(px, pz), nb = 0, rx, rz, rk = small_roost(&rx, &rz);
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_BAT || !(s->look & BL_WILD)) continue;
        int age = (uint16_t)(now - s->t);
        if (s->look & BL_HOME) { if (age >= BAT_GO) { s->kind = 0; f = s; } continue; }
        nb++;
        if (k && !(s->look & BL_HOME) && (hash4((int)now, i, s->x, 0xBA5) & 7) == 0)   /* about every 8 s a bat in the air ticks and flutters; more at its roost */
            sfx_bat((float)s->x + 0.5f, (float)s->y + 1, (float)s->z + 0.5f, rk && (rx - px) * (rx - px) + (rz - pz) * (rz - pz) <= 12 * 12);
        if (!k) {                                  /* dawn near, cold or rain: home, the way it came or to the roost */
            int hx = rk ? rx : s->x + bat_dx(s) * 3, hz = rk ? rz : s->z + bat_dz(s) * 3, dx = clampi((hx - s->x) / 3, -8, 7), dz = clampi((hz - s->z) / 3, -8, 7);
            s->dir = (uint8_t)((dx & 15) | (dz & 15) << 4); s->t = (uint16_t)(now | 1); s->look |= BL_HOME | (rk ? BL_ROOST : 0);
            continue;
        }
        if (age < 1800 + (int)(hash4(s->x, s->z, i, 0xBA9) % 1800)) continue;   /* a minute or two at a spot */
        int x, y, z, c = bat_spot(hash4((int)now, i, 0, 0xBAA), &x, &y, &z);
        if (c < 0) continue;
        int ox = s->x, oz = s->z;
        s->x = (int16_t)x; s->z = (int16_t)z; s->y = (uint8_t)y; s->look = (uint8_t)((s->look & 1) | LM_AIR << 3 | c | BL_WILD);
        bat_from(s, ox, oz);
        if (c == BL_LIT) trail(TK_BAT, 2);         /* a bat came to hunt at a light */
    }
    if (!k || !f || nb >= BAT_MAX || P.y < (float)colh_at(px, pz) - 3) return;
    if ((hash4((int)now, px, pz, 0xBAB) & 255) >= (uint32_t)k / 2) return;   /* about a minute apart at the best */
    int x, y, z, c = bat_spot(hash4((int)now, 0, 1, 0xBAA), &x, &y, &z);
    if (c < 0) return;
    *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, SK_BAT, (uint8_t)((now >> 5 & 1) | LM_AIR << 3 | c | BL_WILD), 0, 0};
    int fx, fz, d2 = (rx - px) * (rx - px) + (rz - pz) * (rz - pz);
    if (rk && d2 <= 24 * 24) { fx = rx; fz = rz; f->look |= BL_ROOST; }   /* out of the roost */
    else {                                         /* in from a roost farther off */
        float a = (float)(hash4(px >> 5, (int)M.day, pz >> 5, 0xBAC) & 1023) * (6.2832f / 1024);
        fx = x + (int)(fcos(a) * 3 * BAT_FAR); fz = z + (int)(fsin(a) * 3 * BAT_FAR);
    }
    bat_from(f, fx, fz);
    small_bats++;
    trail(TK_BAT, 0 | rk * (f->look & BL_ROOST ? 1 : 0) << 3 | (c == BL_LIT ? 2 : c == BL_WATER ? 1 : 0) << 5);   /* a bat came out: from a roost (1 a tree, 2 a mouth), its spot */
}

int heron_k(void)                          /* the heron's hour: the evening and dawn the fish rise, the day a third, the dark a sixth */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t < h * 3 / 2 || (t >= set - h * 3 / 2 && t < set + h * 3 / 2) || t >= LK_DAY_LEN - h * 3 / 2) return 256;
    return t < set ? 96 : 40;
}

uint32_t small_heron_chance(int x, int z, int k)   /* a cell's chance of a heron in a slot (of 65536) at this spot: in proportion to the take there */
{
    int r = fish_rate(x, z);
    if (r < HERON_RATE) return 0;
    if (r > HERON_FULL) r = HERON_FULL;
    return (uint32_t)(HERON_BASE * k >> 8) * (uint32_t)r / HERON_FULL;
}

static bool heron_holds(int x, int z, int k)   /* this 4x4 cell has its heron in this slot */
{
    uint32_t sl = (now + hash4(x >> 2, 0, z >> 2, 0x4E2) % HERON_SLOT) / HERON_SLOT;
    uint32_t g = hash4(x >> 2, (int)sl, z >> 2, 0x4E0) & 65535;
    return g < (uint32_t)(HERON_BASE * k >> 8) && g < small_heron_chance(x, z, k);   /* (the cheap test first) */
}

bool small_heron(int *x, int *z)
{
    for (int i = SMALL_OLD; i < SMALL_N; i++)
        if (sm[i].kind == SK_HERON && !sm[i].t) { *x = sm[i].x; *z = sm[i].z; return true; }
    return false;
}

static bool heron_spot(int x, int z, int *top, int *d)   /* shallows (1-2 deep) of a bite rate that holds fish */
{
    *d = fish_depth(x, z, top);
    return *d >= 1 && *d <= 2 && fish_rate(x, z) >= HERON_RATE;
}

static bool strike_now(const sm_t *s)      /* this window of 32 frames holds a strike */
{
    return hash4(s->x, s->z, (int)(now >> 5), 0x4E1) % HERON_STRIKE == 0;
}

static void herons(void)                   /* every 32 frames: a heron strikes, or leaves as its slot ends; a new one in a cell near */
{
    int px = ffloor(P.x), pz = ffloor(P.z), k = heron_k(), have = 0;
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_HERON || !(s->look & HL_WILD)) continue;
        have++;
        if (s->t) { if ((uint16_t)(now - s->t) >= HERON_FLY) { s->kind = 0; f = s; have--; } continue; }
        if (!heron_holds(s->x, s->z, k)) {         /* its slot over, or the hour: it goes, unhurried, away from you */
            s->t = (uint16_t)(now | 1);
            s->dir = (uint8_t)(((s->x - px) * 3 + (s->z - pz) > 0 ? 1 : 9));
            s->look = (uint8_t)((s->look & ~(3 << 3)) | LM_AIR << 3);
            continue;
        }
        if (k == 256 && (hash4((int)now, i, s->x, 0x4E20) & 127) == 0)   /* at dusk and dawn, now and then, about once in two minutes: a croak */
            sfx_heron((float)s->x + 0.5f, (float)s->y + 1, (float)s->z + 0.5f, false);
        if (!strike_now(s)) continue;
        int top, d = fish_depth(s->x, s->z, &top);
        bool frog = false;
        for (int j = SMALL_OLD; j < SMALL_N; j++) {   /* a frog on the bank near: the strike is at it */
            sm_t *g = &sm[j];
            if (g->kind == SK_FROG && !g->t && iab(g->x - s->x) <= 4 && iab(g->z - s->z) <= 4) { g->kind = 0; frog = true; break; }
        }
        if (!frog && d) {                          /* else a fish: the one the dice give, if the window holds it */
            float lo, hi, kg = fish_kg(fish_gene(d, hash4(s->x, s->z, (int)now, 0x4E3)));
            life_window(1.5f, LM_WATER, 1, false, &lo, &hi);
            frog = false;
            if (log10f(kg) < lo || log10f(kg) > hi || (hash4(s->x, (int)now, s->z, 0x4E4) & 3) == 0) { fish_ring_at((float)s->x + 0.5f, (float)s->z + 0.5f, 0); continue; }   /* (a miss now and then: a ring) */
        }
        small_strikes++;
        trail(TK_HERON, 3 | (frog ? 1 : 0) << 4);
    }
    if (!k || !f || have || P.y < (float)colh_at(px, pz) - 3) return;
    if (hflush.t && (uint16_t)(now - hflush.t) < HERON_REST) { if (iab(hflush.x - px) < 16 && iab(hflush.z - pz) < 16) return; }
    for (int n = 0; n < 8; n++) {                  /* eight columns a call, 12 to 22 blocks off */
        uint32_t g = hash4((int)now, n, px, 0x4E5 + pz);
        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(HERON_MIN + (g >> 10) % (HERON_R - HERON_MIN + 1));
        int x = ffloor(P.x + fcos(a) * r), z = ffloor(P.z + fsin(a) * r), top, d;
        if (!in_window(x, z) || !heron_spot(x, z, &top, &d) || !heron_holds(x, z, k)) continue;
        if (hflush.t && (uint16_t)(now - hflush.t) < HERON_REST && iab(hflush.x - x) < 16 && iab(hflush.z - z) < 16) continue;
        *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(top - d + 1), SK_HERON, (uint8_t)((hash4(x >> 2, z >> 2, 0, 0x4E6) & 1) | LM_WATER << 3 | HL_WILD), 0, 0};
        small_herons++;
        trail(TK_HERON, 0);
        return;
    }
}

/* Otter (LIFE.md step 8b). A Eurasian otter (8 kg) lives on water with real fish and goes where the take is, as the heron does, but a
   hunter of 8 kg needs more: a need goes as M^0.75 (Kleiber), so the take at which a spot is worth its time, and the take at which
   it is as good as it gets, are the heron's times (8 / 1.5)^0.75 = 3.5 (OTTER_RATE, OTTER_FULL; hal_otter checks the ratio). A cell's
   chance of one in a slot is in proportion to fish_stock (the bites with no scared spot counted: its own taking must not drive it off).
   Shy and mostly out at dusk and in the night (otter_k; day a tenth). It swims with head and back out, then dives (rings, bubbles) and
   comes up 3-6 blocks on; with a fish (the window of 8 kg holds it) and a bank within 3 blocks of where it comes up, it hauls out to
   eat and slides back in. A walker within OTTER_FLEE (12 blocks, 6 creeping) and it dives away and is gone. Where it fishes the
   bites drop to a quarter for 40 s after its last dive (fish.c fish_otter_at: the fish are scared by the same rule as a strike too
   soon), so a player learns that an otter means fish here, but being taken now. A fish a player lands at its water may be taken (half
   the time, if the window holds it). Never a danger. Nothing stored: the state is the slot's look bits and its frame. */
#define OTTER_KG    8.0f
#define OTTER_SLOT  (150 * 30)             /* frames a cell keeps its otter */
#define OTTER_MIN   10                     /* blocks off: none nearer come (no pop-in) */
#define OTTER_R     22
#define OTTER_FLEE  12.0f
#define OTTER_CREEP 6.0f
#define OTTER_REST  (120 * 30)             /* frames the water it left is left alone */
#define OTTER_DIVE  120                    /* frames under: bubbles, 3-6 blocks on */
#define OTTER_STEAL 6                      /* blocks: a landed fish this near its water may be taken */
#define OS_SWIM 0
#define OS_DIVE 1
#define OS_HAUL 2                          /* look bits 6-7: its state; bit 2: leaving (fled); bits 3-4 medium; 5 the place's own */
#define OL_FLED 4

int otter_k(void)                          /* an otter's hour, of 256: dusk most, then night and dawn, the day a tenth */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t >= set - h * 3 / 2 && t < set + h * 3 / 2) return 256;
    if (t >= set) return t >= LK_DAY_LEN - h * 3 / 2 ? 110 : 160;
    return t < h * 3 / 2 ? 110 : 24;
}

uint32_t small_otter_chance(int x, int z, int k)   /* a cell's chance of an otter in a slot (of 65536) at this spot, in proportion to the take there */
{
    int r = fish_stock(x, z);
    if (r < OTTER_RATE) return 0;
    if (r > OTTER_FULL) r = OTTER_FULL;
    return (uint32_t)(OTTER_BASE * k >> 8) * (uint32_t)r / OTTER_FULL;
}

static bool otter_holds(int x, int z, int k)
{
    uint32_t sl = (now + hash4(x >> 2, 0, z >> 2, 0x07E2) % OTTER_SLOT) / OTTER_SLOT;
    uint32_t g = hash4(x >> 2, (int)sl, z >> 2, 0x07E0) & 65535;
    return g < (uint32_t)(OTTER_BASE * k >> 8) && g < small_otter_chance(x, z, k);
}

static bool otter_stays(const sm_t *o, int k)     /* an otter already here goes when the take drops, or by chance (about 150 s, sooner by day) */
{
    uint32_t g = hash4(o->x >> 3, (int)(now >> 5), o->z >> 3, 0x07EC);
    return fish_stock(o->x, o->z) >= OTTER_RATE && g % 140 != 0 && (g >> 8 & 255) * 20 >= (uint32_t)(256 - k);
}

static sm_t *otter_now(void)
{
    for (int i = SMALL_OLD; i < SMALL_N; i++) if (sm[i].kind == SK_OTTER) return &sm[i];
    return NULL;
}
int small_otter(int *x, int *z)            /* (tests) the otter now: 0 none, else its state + 1 (1 swimming, 2 under, 3 on the bank) */
{
    const sm_t *s = otter_now();
    if (!s) return 0;
    *x = s->x; *z = s->z;
    return (s->look & HL_WILD) ? (s->look >> 6) + 1 : 1;
}

static bool otter_water(int x, int z, int need, int *top) { int d = fish_depth(x, z, top); return d >= need; }

static void otter_swim(sm_t *s)            /* a new swim: a heading of eight and as far as the water goes (5 at most), in dir */
{
    uint32_t g = hash4(s->x, s->z, (int)now, 0x07E5);
    int dx = (int)(g % 3) - 1, dz = (int)(g / 3 % 3) - 1, n = 0, top;
    if (!dx && !dz) dx = 1;
    while (n < 5 && otter_water(s->x + dx * (n + 1), s->z + dz * (n + 1), 1, &top)) n++;
    s->dir = (uint8_t)((dx + 1) | (dz + 1) << 2 | n << 4);
    s->t = (uint16_t)(now | 1);
    s->look = (uint8_t)((s->look & 7 & ~OL_FLED) | (s->look & OL_FLED) | HL_WILD | LM_WATER << 3 | OS_SWIM << 6);
}
static int swim_dur(const sm_t *s) { return (s->look & OL_FLED) ? 60 : 150 + (int)(hash4(s->x, s->z, s->t, 0x07E6) % 240); }

static void otter_dive(sm_t *s, bool fled)   /* under: rings where it went, bubbles on the way, up 3-6 blocks on (7 fleeing, away from you) */
{
    int ox = s->x, oz = s->z, top, nx = ox, nz = oz;
    uint32_t g = hash4(ox, oz, (int)now, 0x07E7);
    float base = fled ? atan2f((float)oz + 0.5f - P.z, (float)ox + 0.5f - P.x) : (float)(g & 1023) * (6.2832f / 1024);
    for (int n = 0; n < 8; n++) {
        float a = base + (fled ? ((float)(n % 4) - 1.5f) * 0.5f : (float)n * 0.785f), r = fled ? 7.0f : (float)(3 + (g >> 10) % 4);
        int x = ox + (int)(fcos(a) * r + (fcos(a) < 0 ? -0.5f : 0.5f)), z = oz + (int)(fsin(a) * r + (fsin(a) < 0 ? -0.5f : 0.5f));
        if (in_window(x, z) && otter_water(x, z, fled ? 1 : 2, &top) && iab(x - ox) <= 7 && iab(z - oz) <= 7) { nx = x; nz = z; break; }
    }
    fish_ring_at((float)ox + 0.5f, (float)oz + 0.5f, 0);
    fish_otter_at(ox, oz);
    sfx_at_pitch(SFX_PLIP, -7, (float)ox + 0.5f, (float)s->y, (float)oz + 0.5f);
    s->x = (int16_t)nx; s->z = (int16_t)nz;
    s->dir = (uint8_t)(((ox - nx) & 15) | ((oz - nz) & 15) << 4);
    s->t = (uint16_t)(now | 1);
    s->look = (uint8_t)((s->look & 7) | (fled ? OL_FLED : 0) | HL_WILD | LM_WATER << 3 | OS_DIVE << 6);
    small_odives++;
    trail(TK_HERON, 11);
}

static bool otter_bank(int x, int z, int *bx, int *bz, int *dir)   /* a bank within 3 blocks of this water on an axis: ground level with the water or a block over, water beside it */
{
    int top;
    if (!fish_depth(x, z, &top)) return false;
    for (int k = 0; k < 4; k++)
        for (int n = 1; n <= 3; n++) {
            int lx = x + d4[k][0] * n, lz = z + d4[k][1] * n;
            if (!in_window(lx, lz)) break;
            int ly = colh_at(lx, lz), b = ly > 1 ? get(lx, ly - 1, lz) : AIR;
            if (b == WATER) continue;
            if (ly >= top + 1 && ly <= top + 2 && (b == GRASS || b == DIRT || b == SAND || b == GRAVEL || b == STONE)) {
                int wx = lx - d4[k][0], wz = lz - d4[k][1], wt;
                if (fish_depth(wx, wz, &wt)) { *bx = lx; *bz = lz; *dir = k ^ 1; return true; }
            }
            break;
        }
    return false;
}

static void otter_up(sm_t *s)              /* the dive's end: a ring where it comes up; a fish if it took one, and then the bank if there is one */
{
    int top, bx, bz, bd;
    fish_ring_at((float)s->x + 0.5f, (float)s->z + 0.5f, 0);
    if (s->look & OL_FLED) { otter_swim(s); s->look |= OL_FLED; return; }
    bool fish = false;
    if (fish_depth(s->x, s->z, &top)) {            /* a fish the dice give, if the window holds it, in a third of the dives (the take makes the rest a miss) */
        int d = fish_depth(s->x, s->z, &top);
        float lo, hi, kg = fish_kg(fish_gene(d, hash4(s->x, s->z, (int)now, 0x07E8)));
        life_window(OTTER_KG, LM_WATER, 1, false, &lo, &hi);
        fish = log10f(kg) >= lo && log10f(kg) <= hi && hash4(s->x, (int)now, s->z, 0x07E9) % 3 == 0;
    }
    if (fish) {
        small_ocatch++;
        trail(TK_HERON, 12);
        if (otter_bank(s->x, s->z, &bx, &bz, &bd)) {   /* to the bank to eat it */
            s->x = (int16_t)bx; s->z = (int16_t)bz; s->y = (uint8_t)colh_at(bx, bz); s->dir = (uint8_t)bd;
            s->t = (uint16_t)(now | 1);
            s->look = (uint8_t)((s->look & 7) | HL_WILD | LM_GROUND << 3 | OS_HAUL << 6);
            small_ohaul++;
            trail(TK_HERON, 14);
            return;
        }
    }
    otter_swim(s);
}

static void otter_flee(sm_t *s, bool walk)
{
    if ((s->look >> 6) == OS_HAUL) { s->x = (int16_t)(s->x + d4[s->dir & 3][0]); s->z = (int16_t)(s->z + d4[s->dir & 3][1]); }   /* slides in */
    int top;
    if (fish_depth(s->x, s->z, &top)) s->y = (uint8_t)(top + 1);
    oflush.x = s->x; oflush.z = s->z; oflush.t = (uint16_t)(now | 1);
    small_oflee[walk ? 0 : 1]++;
    trail(TK_HERON, 13);
    otter_dive(s, true);
}

bool small_otter_takes(int x, int z, float kg)   /* a fish landed at x, z: an otter within OTTER_STEAL blocks takes it, half the time, if its window holds it */
{
    const sm_t *s = otter_now();
    if (!s || (s->look & OL_FLED)) return false;
    float lo, hi;
    life_window(OTTER_KG, LM_WATER, 1, false, &lo, &hi);
    if (log10f(kg) < lo || log10f(kg) > hi || iab(s->x - x) > OTTER_STEAL || iab(s->z - z) > OTTER_STEAL) return false;
    if (hash4(x, z, (int)now, 0x07EA) & 1) return false;
    small_otook++;
    trail(TK_HERON, 15);
    return true;
}

static void otters(void)                   /* every 32 frames: the state moves on; fish scared where it swims; a new one in a cell near */
{
    int px = ffloor(P.x), pz = ffloor(P.z), k = otter_k();
    sm_t *f = NULL, *o = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind == SK_OTTER && (s->look & HL_WILD)) o = s;
    }
    if (o) {
        int st = o->look >> 6, age = (int)(uint16_t)(now - o->t);
        if (st != OS_DIVE && !(o->look & OL_FLED) && !otter_stays(o, k)) {   /* its slot over, or the hour: it goes, unhurried */
            if (st == OS_HAUL) { o->x = (int16_t)(o->x + d4[o->dir & 3][0]); o->z = (int16_t)(o->z + d4[o->dir & 3][1]); }
            int top;
            if (fish_depth(o->x, o->z, &top)) { o->y = (uint8_t)(top + 1); otter_dive(o, true); }
            else o->kind = 0;
            return;
        }
        if (st == OS_SWIM) {
            if (!(o->look & OL_FLED)) fish_otter_at(o->x, o->z);   /* where it fishes, the bites drop */
            if (age >= swim_dur(o)) {
                if (o->look & OL_FLED) { o->kind = 0; return; }   /* surfaced a moment, and gone */
                int dx = (int)(o->dir & 3) - 1, dz = (int)(o->dir >> 2 & 3) - 1, n = o->dir >> 4;
                o->x = (int16_t)(o->x + dx * n); o->z = (int16_t)(o->z + dz * n);
                otter_dive(o, false);
            }
        } else if (st == OS_DIVE) { if (age >= OTTER_DIVE) otter_up(o); }
        else if (age >= 300 + (int)(hash4(o->x, o->z, o->t, 0x07EB) % 200)) {   /* done eating: slides back in */
            o->x = (int16_t)(o->x + d4[o->dir & 3][0]); o->z = (int16_t)(o->z + d4[o->dir & 3][1]);
            int top;
            if (fish_depth(o->x, o->z, &top)) { o->y = (uint8_t)(top + 1); fish_ring_at((float)o->x + 0.5f, (float)o->z + 0.5f, 0); otter_swim(o); }
            else o->kind = 0;
        }
        return;
    }
    if (!k || !f || P.y < (float)colh_at(px, pz) - 3) return;
    if (oflush.t && (uint16_t)(now - oflush.t) < OTTER_REST && iab(oflush.x - px) < 16 && iab(oflush.z - pz) < 16) return;
    for (int n = 0; n < 8; n++) {                  /* eight columns a call, 10 to 22 blocks off */
        uint32_t g = hash4((int)now, n, px, 0x07E4 + pz);
        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(OTTER_MIN + (g >> 10) % (OTTER_R - OTTER_MIN + 1));
        int x = ffloor(P.x + fcos(a) * r), z = ffloor(P.z + fsin(a) * r), top;
        if (!in_window(x, z) || !otter_water(x, z, 2, &top) || fish_stock(x, z) < OTTER_RATE || !otter_holds(x, z, k)) continue;
        if (oflush.t && (uint16_t)(now - oflush.t) < OTTER_REST && iab(oflush.x - x) < 16 && iab(oflush.z - z) < 16) continue;
        *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(top + 1), SK_OTTER, (uint8_t)(hash4(x >> 2, z >> 2, 0, 0x07E6) & 1), 0, 0};
        otter_swim(f);
        small_otters++;
        trail(TK_HERON, 10);
        return;
    }
}

#define MOUSE_R   3                        /* a mouse lives within 3 blocks of the store */
static void mice(void)                     /* every 32 frames: the mice at your nearest open store: as many as the cell holds (3 at most), out at night, at their hole by day */
{
    int sx, sy, sz, want = 0, have = 0;
    bool store = eco_store_near(&sx, &sy, &sz);
    if (store) { want = eco_mice(sx, sz); if (want > 3) want = 3; }
    bool night = M.tod >= (uint32_t)night_start();
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_MOUSE || !(s->look & HL_WILD)) continue;
        if (!store || have >= want || iab(s->x - sx) > MOUSE_R + 1 || iab(s->z - sz) > MOUSE_R + 1) { s->kind = 0; f = s; continue; }
        have++;
        s->look = (uint8_t)((s->look & ~(3 << 3)) | (night ? LM_GROUND : LM_SOIL) << 3);   /* (a day mouse is at its hole) */
    }
    if (!store || !f || have >= want) return;
    for (int n = 0; n < 4; n++) {
        uint32_t g = hash4(sx, sz, have * 4 + n, 0x4D0);
        int x = sx + (int)(g % (2 * MOUSE_R + 1)) - MOUSE_R, z = sz + (int)(g >> 8) % (2 * MOUSE_R + 1) - MOUSE_R, top = colh_at(x, z);
        if (!in_window(x, z) || top <= 1 || top >= WH - 2 || (x == sx && z == sz) || get(x, top - 1, z) == WATER) continue;
        *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)top, SK_MOUSE, (uint8_t)((g >> 20 & 1) | (night ? LM_GROUND : LM_SOIL) << 3 | HL_WILD), 0, 0};
        small_mice++;
        trail(TK_STORE, (want < 15 ? want : 15) << 2 | (eco_mousers(sx >> 5, sz >> 5) > 0) << 6);
        return;
    }
}

#define CRICKET_HOP 14                     /* frames a hop takes */
static bool cave_floor(int x, int z, int py, int *y)   /* a floor within 3 under to 2 over py in this column */
{
    static const int8_t order[6] = {0, 1, -1, 2, -2, -3};
    if (!in_window(x, z)) return false;
    for (int k = 0; k < 6; k++) {
        int yy = py + order[k];
        if (get(x, yy, z) == AIR && get(x, yy + 1, z) == AIR && (bflag[get(x, yy - 1, z)] & F_SOLID)) { *y = yy; return true; }
    }
    return false;
}
static void crickets(void)                 /* every 32 frames, under a roof: cave crickets where the cave's life is, 1 to 3, none otherwise */
{
    bool under = cave_under();
    int have = 0, py = ffloor(P.y + 0.5f), px = ffloor(P.x), pz = ffloor(P.z);
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_CRICKET) continue;
        if (!under || iab(s->x - px) > 12 || iab(s->z - pz) > 12) { s->kind = 0; f = s; continue; }
        have++;
    }
    if (!under || !f) return;
    int life = cave_life(px, py, pz), want = life < 6 ? 0 : 1 + life / 40;
    if (!want) return;
    if (want > 3) want = 3;
    if (have >= want) return;
    for (int n = 0; n < 4; n++) {
        uint32_t g = hash4(px, pz, (int)(now >> 5) * 4 + n, 0xC41C);
        int x = px + (int)(g % 13) - 6, z = pz + (int)(g >> 8) % 13 - 6, y, d2 = (x - px) * (x - px) + (z - pz) * (z - pz);
        if (d2 < 9 || !cave_floor(x, z, py, &y)) continue;
        int zz = cave_zone(x, y, z);
        if (zz < CZ_ROOST || cave_life(x, y, z) < 6) continue;
        *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, SK_CRICKET, (uint8_t)((g >> 20 & 3) | LM_GROUND << 3 | HL_WILD), 0x88, 0};
        small_crickets++;
        trail(TK_CAVE, 2 | 0 << 2 | zz << 4);
        return;
    }
}

static void cricket_hop(sm_t *s, int py)   /* it hops 2-3 blocks away from you, to a floor */
{
    float dx = (float)s->x + 0.5f - P.x, dz = (float)s->z + 0.5f - P.z, inv = 1.0f / sqrtf(dx * dx + dz * dz + 0.01f);
    for (int n = 0; n < 5; n++) {
        static const int8_t sw[5] = {0, 1, -1, 2, -2};
        float a = 0.5f * (float)sw[n], c = fcos(a), sn = fsin(a), ux = (dx * c - dz * sn) * inv, uz = (dx * sn + dz * c) * inv;
        for (int r = 3; r >= 1; r--) {
            int x = s->x + (int)(ux * (float)r + (ux < 0 ? -0.5f : 0.5f)), z = s->z + (int)(uz * (float)r + (uz < 0 ? -0.5f : 0.5f)), y;
            if ((x == s->x && z == s->z) || !cave_floor(x, z, s->y, &y) || iab(y - py) > 2) continue;
            int ox_ = s->x - x, oz_ = s->z - z;
            s->dir = (uint8_t)((clampi(ox_, -8, 7) + 8) | (clampi(oz_, -8, 7) + 8) << 4);
            s->x = (int16_t)x; s->z = (int16_t)z; s->y = (uint8_t)y; s->t = (uint16_t)(now | 1);
            small_hops++;
            return;
        }
    }
}

static void heron_flush(sm_t *s, bool walk)    /* it lifts off, away from you, slowly */
{
    float dx = (float)s->x + 0.5f - P.x, dz = (float)s->z + 0.5f - P.z, best = -1e9f;
    for (int d = 0; d < 16; d++) {
        float dot = dx * fcos((float)d * (6.2832f / 16)) + dz * fsin((float)d * (6.2832f / 16));
        if (dot > best) { best = dot; s->dir = (uint8_t)d; }
    }
    s->t = (uint16_t)(now | 1);
    s->look = (uint8_t)((s->look & ~(3 << 3)) | LM_AIR << 3);
    hflush.x = s->x; hflush.z = s->z; hflush.t = (uint16_t)(now | 1);
    sfx_at_pitch(SFX_WINGS, -9, (float)s->x + 0.5f, (float)s->y + 1, (float)s->z + 0.5f);
    sfx_heron((float)s->x + 0.5f, (float)s->y + 1, (float)s->z + 0.5f, true);   /* and it croaks, once */
    small_hflush[walk ? 0 : 1]++;
    trail(TK_HERON, walk ? 1 : 2);
}

static bool dart_weather(int x, int z)     /* the sun, the warmth: a dragonfly's hour, of 256 */
{
    int t = (int)M.tod, set = night_start(), L = LK_DAY_LEN;
    if (t < L / 24 || t >= set - L / 24 || climate_weather_at(x, z) || climate_wet() >= 48) return false;
    int c = climate_temp_now(x, z), lo = cloud_at(x, z) >= CL_SEEN ? 20 : 15;
    return c >= deg(lo + 5) || (c > deg(lo) && (int)(hash4(x >> 3, (int)(now >> 8), z >> 3, 0xDA7) & 255) < 256 * (c - deg(lo)) / (5 * DEG));
}

static void dart_spot(sm_t *s, int x, int z, int top)   /* a hover over this water; glides there from where it was */
{
    int ox = s->x, oz = s->z, dx = clampi((ox - x) / 3, -8, 7), dz = clampi((oz - z) / 3, -8, 7);
    s->x = (int16_t)x; s->z = (int16_t)z; s->y = (uint8_t)(top + 1);
    s->dir = (uint8_t)((dx & 15) | (dz & 15) << 4);
    s->t = (uint16_t)(now | 1);
}

static void darts(void)                    /* every 32 frames: a dragonfly stays while the sun is, moves on now and then; a new one over water near */
{
    int px = ffloor(P.x), pz = ffloor(P.z), nd = 0;
    sm_t *f = NULL;
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) { f = s; continue; }
        if (s->kind != SK_DART || !(s->look & HL_WILD)) continue;
        if (!dart_weather(s->x, s->z)) { s->kind = 0; f = s; continue; }
        nd++;
        if ((uint16_t)(now - s->t) < 600 + hash4(s->x, s->z, i, 0xDA8) % 900) continue;   /* 20 to 50 s at a spot */
        uint32_t g = hash4((int)now, i, 0, 0xDA9);
        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(3 + (g >> 10) % 6);
        int x = ffloor((float)s->x + fcos(a) * r), z = ffloor((float)s->z + fsin(a) * r), top;
        if (in_window(x, z) && fish_depth(x, z, &top)) dart_spot(s, x, z, top);
    }
    if (!f || nd >= DART_MAX || P.y < (float)colh_at(px, pz) - 3 || !dart_weather(px, pz)) return;
    for (int n = 0; n < 4; n++) {
        uint32_t g = hash4((int)now, n, px, 0xDAA + pz);
        if ((g >> 20 & 255) >= 40) continue;       /* about one a quarter minute, where there is water to be found */
        float a = (float)(g & 1023) * (6.2832f / 1024), r = (float)(5 + (g >> 10) % 12);
        int x = ffloor(P.x + fcos(a) * r), z = ffloor(P.z + fsin(a) * r), top;
        if (!in_window(x, z) || !fish_depth(x, z, &top)) continue;
        *f = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)(top + 1), SK_DART, (uint8_t)((g >> 21 & 1) | LM_AIR << 3 | HL_WILD), 0, 0};
        small_darts++;
        trail(TK_HERON, 8);
        return;
    }
}

static void dart_flee(sm_t *s, bool walk)  /* a walker near: it darts to water farther on, or is gone */
{
    float dx = (float)s->x + 0.5f - P.x, dz = (float)s->z + 0.5f - P.z, e = sqrtf(dx * dx + dz * dz) + 1e-3f;
    for (int n = 0; n < 5; n++) {
        float r = 7 + (float)n * 2;
        int x = ffloor(P.x + dx / e * r + (float)(n % 3 - 1) * 2), z = ffloor(P.z + dz / e * r + (float)(n / 2 - 1) * 2), top;
        if (in_window(x, z) && fish_depth(x, z, &top)) { dart_spot(s, x, z, top); (void)walk; return; }
    }
    s->kind = 0;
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
void small_put_otter(int x, int y, int z, int state, int dir, int look)   /* (tests) an otter here: state 0 swimming, 1 under, 2 on the bank; dir as the code keeps it (swim: dx+1 | dz+1 << 2; bank: the way to the water) */
{
    for (int i = SMALL_OLD; i < SMALL_N; i++)
        if (!sm[i].kind) {
            sm[i] = (sm_t){(int16_t)x, (int16_t)z, (uint8_t)y, SK_OTTER, (uint8_t)((look & 1) | (state == OS_HAUL ? LM_GROUND : LM_WATER) << 3 | HL_WILD | state << 6), (uint8_t)dir, (uint16_t)(now | 1)};
            return;
        }
}
void small_put_moths(int x, int y, int z, int n)   /* (tests) n moths at the light there */
{
    lit[0].x = (int16_t)x; lit[0].y = (uint8_t)y; lit[0].z = (int16_t)z; lit[0].n = (uint8_t)(n < MOTH_PER ? n : MOTH_PER);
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

static void album_seen(void);

void small_tick(uint32_t frame)
{
    now = frame;
    int px = ffloor(P.x), pz = ffloor(P.z);
    bool town = keep_land_at(px, pz), day = M.tod < (uint32_t)night_start();
    float flee = (float)(town ? SMALL_FLEE / 2 : SMALL_FLEE);
    for (int i = 0; i < SMALL_N; i++) {
        sm_t *s = &sm[i];
        if (!s->kind) continue;
        if (s->t && s->kind == SK_BIRD) { if ((uint16_t)(frame - s->t) >= (s->look & L_PASS ? PASS_T : FLY_T)) land(s); continue; }
        float dx = (float)s->x + 0.5f - P.x, dy = (float)s->y - P.y, dz = (float)s->z + 0.5f - P.z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > 34.0f * 34.0f || !in_window(s->x, s->z)) s->kind = 0;
        else if (s->kind == SK_FROG && (s->dir & F_WILD)) {   /* a walker within 3 blocks: it plops in; a sneak or a still one at 1.2 */
            bool walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
            if (!s->t && dy * dy < 9 && dx * dx + dz * dz < (walk ? 9.0f : 1.44f)) plop(s, walk ? 1 : 2);
        }
        else if (s->kind == SK_HERON && (s->look & HL_WILD) && !s->t) {   /* a walker near: it flies off, slowly (a creeping one gets closer) */
            bool walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
            float fr = walk ? HERON_FLEE : HERON_CREEP;
            if (dx * dx + dz * dz < fr * fr && dy * dy < 100) heron_flush(s, walk);
        }
        else if (s->kind == SK_OTTER && (s->look & HL_WILD) && (s->look >> 6) != OS_DIVE && !(s->look & OL_FLED)) {   /* a walker near: it dives away (a creeping one gets closer) */
            bool walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
            float fr = walk ? OTTER_FLEE : OTTER_CREEP;
            if (dx * dx + dz * dz < fr * fr && dy * dy < 100) otter_flee(s, walk);
        }
        else if (s->kind == SK_CRICKET) {              /* your light: it hops off 2-3 blocks, then keeps still a second */
            float r = hl_on ? 4.5f : 2.0f;
            if ((uint16_t)(frame - s->t) > 2 * CRICKET_HOP && dx * dx + dz * dz < r * r && dy * dy < 9) cricket_hop(s, ffloor(P.y + 0.5f));
        }
        else if (s->kind == SK_DART && (s->look & HL_WILD)) {
            bool walk = P.vx * P.vx + P.vz * P.vz >= 0.08f * 0.08f;
            float fr = walk ? DART_FLEE : DART_CREEP;
            if (dx * dx + dz * dz < fr * fr && dy * dy < 16) dart_flee(s, walk);
        }
        else if (s->kind == SK_BIRD && (d2 < flee * flee || !day)) fly_up(i, town, !day);   /* at dusk they go to roost */
        else if (s->kind == SK_BIRD && frame % 8 == (uint32_t)i && mobs_hunter_near((float)s->x + 0.5f, (float)s->z + 0.5f, SMALL_SCOLD)) {
            sfx_at(SFX_SCOLD, (float)s->x + 0.5f, (float)s->y + 0.5f, (float)s->z + 0.5f);   /* a hunter near: it scolds and is off, and the grazers heed it */
            trail(TK_SMALL, 3 | RC_SCOLD << 2);
            fly_up(i, town, false);
            mobs_heed((float)s->x + 0.5f, (float)s->z + 0.5f, SMALL_HEED, true);
        }
    }
    if (M.tod >= (uint32_t)night_start()) pond_step(), lights_step(); else pond.k = pond.bk = pond.rk = pond.rbk = 0;
    if (frame % 32 == 16) frogs();
    if (frame % 32 == 24) herons();
    if (frame % 32 == 28) otters();
    if (frame % 32 == 4) mice();
    if (frame % 32 == 12) darts();
    if (frame % 32 == 20) crickets();
    if (frame % 32 == 0) bats();
    if (frame % 32 == 8) moths();
    if (frame % 8 == 5) album_seen();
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

static void album_seen(void)               /* every 8 frames: the album's life in view (its find rule is album.c life_seen) */
{
    static const struct { uint8_t kind, lv, reach; } of[] = {   /* the kinds of LIFE.md that the album holds, and how close each must be */
        {SK_FROG, LV_FROG, 8}, {SK_BAT, LV_BAT, 12}, {SK_DART, LV_DRAGONFLY, 10}, {SK_HERON, LV_HERON, 18}, {SK_MOUSE, LV_MOUSE, 8},
        {SK_OTTER, LV_OTTER, 16}, {SK_CRICKET, LV_CRICKET, 7}
    };
    small_see_t o;
    for (int i = SMALL_N * 3; i < SMALL_SEE; i++)       /* the moths at the lights (a slot of the others is read once, not a firefly's three) */
        if (!life_known(LV_MOTH) && small_see(i, &o)) life_seen(LV_MOTH, o.x, o.y, o.z, 8);
    for (int i = SMALL_OLD; i < SMALL_N; i++) {
        if (!sm[i].kind || !small_see(i * 3, &o)) continue;
        for (unsigned k = 0; k < sizeof of / sizeof of[0]; k++)
            if (of[k].kind == o.kind) { life_seen(of[k].lv, o.x, o.y, o.z, of[k].reach); break; }
    }
}

static bool moth_see(int i, small_see_t *o)       /* moth i of a light's MOTH_PER: dancing round it, a wing beat in two steps */
{
    int l = i / MOTH_PER, m = i % MOTH_PER, n;
    float cx, cy, cz;
    if (l < MOTH_N) { if (!lit[l].y || m >= (n = lit[l].n)) return false; cx = (float)lit[l].x + 0.5f; cy = (float)lit[l].y + 0.6f; cz = (float)lit[l].z + 0.5f; }
    else { if (m >= held_n) return false; cx = P.x; cy = P.y + 1.9f; cz = P.z; }   /* round the light in your hand, about your head */
    uint32_t q = now & ~3u;
    float ph = (float)(m * 53 + l * 29) * 0.37f, a = (float)q * (0.16f + 0.03f * (float)m) + ph, r = 0.35f + 0.3f * fsin((float)q * 0.043f + ph) * fsin((float)q * 0.043f + ph);
    if (l == MOTH_N) r += 0.45f;
    o->x = cx + r * fcos(a) + 0.08f * fsin(a * 5.3f); o->z = cz + r * fsin(a) + 0.08f * fcos(a * 4.7f); o->y = cy + 0.15f + 0.35f * fsin(a * 0.61f + ph);
    o->kind = SK_MOTH; o->look = (uint8_t)m; o->wing = (uint8_t)(1 + (q >> 2 & 1)); o->who = (uint8_t)(SMALL_N + i); o->trunk = 0; o->medium = LM_AIR;
    o->hx = (int16_t)ffloor(cx); o->hz = (int16_t)ffloor(cz);
    return true;
}

bool small_see(int i, small_see_t *o)
{
    if (i >= SMALL_N * 3) return moth_see(i - SMALL_N * 3, o);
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
    } else if (s->kind == SK_BAT) {                    /* a jinking loop round its spot, 2-4 blocks up (round a light, tighter and at its height), wings fast */
        float a = (float)q * 0.09f + ph, R = s->look & BL_LIT ? 1.2f : 2.5f;
        x += R * fsin(a) + 0.6f * fsin(a * 3.7f); z += R * fcos(a * 1.3f) + 0.6f * fcos(a * 4.1f); y += (s->look & BL_LIT ? 0.8f : 2.8f) + 0.8f * fsin(a * 2.3f);
        int age = (int16_t)(uint16_t)(now - s->t);    /* (t is the frame | 1: on an even frame it is the next one) */
        if (age < 0) age = 0;
        if (s->t && (s->look & BL_WILD) && age < BAT_GO) {   /* on its way: from where it was (or to it, going home) */
            float f = (float)age / BAT_GO, fx = (float)(s->x + bat_dx(s) * 3) + 0.5f, fz = (float)(s->z + bat_dz(s) * 3) + 0.5f;
            if ((s->look & BL_ROOST) && pond.rk) { fx = (float)pond.rx + 0.5f; fz = (float)pond.rz + 0.5f; }   /* out of (or into) the roost itself */
            float fy = (float)colh_at(ffloor(fx), ffloor(fz)) + 1.5f;
            if (s->look & BL_HOME) f = 1 - f;
            if (fy > (float)WH) fy = y;
            x = fx + (x - fx) * f; z = fz + (z - fz) * f; y = fy + (y - fy) * f + 1.5f * fsin(3.1416f * f);
        } else if (s->look & BL_HOME) return false;
        o->wing = 1 + (now >> 1 & 1);
    } else if (s->kind == SK_DART) {                   /* hovers a second, darts to the next spot in four frames */
        uint32_t k = now >> 5, a = hash4(s->x, s->z, (int)k, 73), b = hash4(s->x, s->z, (int)k - 1, 73);
        float f = (now & 31) < 4 ? (float)(q & 31) * 0.25f : 1, ax = ((float)(a & 15) - 7.5f) * 0.12f, az = ((float)(a >> 4 & 15) - 7.5f) * 0.12f;
        float bx = ((float)(b & 15) - 7.5f) * 0.12f, bz = ((float)(b >> 4 & 15) - 7.5f) * 0.12f;
        x += bx + (ax - bx) * f; z += bz + (az - bz) * f; y += 0.7f + (float)(a >> 8 & 3) * 0.1f;
        int age = (int16_t)(uint16_t)(now - s->t);
        if (age < 0) age = 0;
        if (s->t && (s->look & HL_WILD) && age < DART_GO) {   /* gliding from where it was (or fled from) to its spot */
            float g = (float)age / DART_GO;
            x = (float)(s->x + bat_dx(s) * 3) + 0.5f + (x - (float)(s->x + bat_dx(s) * 3) - 0.5f) * g; z = (float)(s->z + bat_dz(s) * 3) + 0.5f + (z - (float)(s->z + bat_dz(s) * 3) - 0.5f) * g;
        }
        o->wing = 1 + (now >> 1 & 1);
    } else if (s->kind == SK_HERON) {                  /* stands still, a slow step now and then */
        uint32_t h = hash4(s->x, s->z, (int)(now >> 7), 79);
        x += ((float)(h & 3) - 1.5f) * 0.15f; z += ((float)(h >> 2 & 3) - 1.5f) * 0.15f;
        if (o->medium == LM_WATER) { int top; if (fish_depth(s->x, s->z, &top)) y = (float)top + 0.8f; }   /* wading: its feet a hand under the water's top (at top + 1), the water hides the foot of its legs */
        if (s->t && (s->look & HL_WILD)) {             /* lifting off: slowly away, up a little, wings slow */
            int age = (int16_t)(uint16_t)(now - s->t);
            if (age < 0) age = 0;
            float a = (float)(s->dir & 15) * (6.2832f / 16), dd = 0.1f * (float)age;
            x = (float)s->x + 0.5f + fcos(a) * dd; z = (float)s->z + 0.5f + fsin(a) * dd; y += 0.4f + 0.035f * (float)age;
            o->wing = 1 + (now >> 3 & 1);
        } else if (s->look & HL_WILD) {
            x = (float)s->x + 0.5f + ((float)(h & 3) - 1.5f) * 0.1f; z = (float)s->z + 0.5f + ((float)(h >> 2 & 3) - 1.5f) * 0.1f;
            if (strike_now(s) && (now & 31) < 10) o->wing = 3;   /* the strike: the neck out and down */
        }
    } else if (s->kind == SK_OTTER) {                  /* swimming: head and back out, drifting along its heading; under: nothing to see; on the bank: lying low */
        int st = s->look >> 6, age = (int)(uint16_t)(now - s->t);
        o->look = s->look & 1; o->medium = st == OS_HAUL ? LM_GROUND : LM_WATER;
        if (st == OS_DIVE) return false;
        if (st == OS_SWIM) {
            int dx = (int)(s->dir & 3) - 1, dz = (int)(s->dir >> 2 & 3) - 1, n = s->dir >> 4, dur = swim_dur(s);
            float f = age >= dur ? 1.0f : (float)age / (float)dur, bob = 0.04f * fsin((float)q * 0.2f);
            if (s->look & OL_FLED) { dx = dz = 0; n = 0; }
            x += (float)(dx * n) * f; z += (float)(dz * n) * f;
            { int top; y = fish_depth(s->x, s->z, &top) ? (float)top + 0.88f + bob : y; }   /* its back at the water's top */
            o->wing = (uint8_t)(1 + (now >> 3 & 1));
        } else {                                       /* on the bank, facing the water; the head lifts now and then (eating) */
            x += (float)d4[s->dir & 3][0] * 0.1f; z += (float)d4[s->dir & 3][1] * 0.1f;
            o->wing = (uint8_t)(1 + ((now >> 4 & 3) == 0));
        }
        o->look |= (uint8_t)((s->dir & 15) << 4);   /* its heading (swim: dx+1 | dz+1 << 2; bank: the way to the water, d4) */
    } else if (s->kind == SK_CRICKET) {                /* still, a feeler's twitch; a hop is an arc from where it was */
        int age = (int16_t)(uint16_t)(now - s->t);
        if (s->t && age >= 0 && age < CRICKET_HOP) {
            float f = (float)age / CRICKET_HOP;
            x += (float)((s->dir & 15) - 8) * (1 - f); z += (float)((s->dir >> 4) - 8) * (1 - f); y += 0.7f * 4 * f * (1 - f);
            o->wing = 1;
        } else o->wing = 0;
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
