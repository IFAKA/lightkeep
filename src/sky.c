/*
 * sky.c - the night sky of the real date: the moon with tonight's phase, stars
 * fixed to the world's bearings, and now and then a star that falls and can be
 * found where it landed.
 *
 * Why: nights had one signal (fear); this is a second (beauty, and a find to
 * go to). Animal Crossing's meteor showers are its most loved time-bound
 * events, and a witnessed, world-changing event is what players retell.
 *
 * The moon: the synodic month (29.53 days) counted from the new moon of
 * 2000-01-06; it rises at sunset at +x, crosses the sky and sets at dawn at -x.
 * Without a clock it is always full. Stars: a fixed catalogue of directions,
 * shown when the sky is dark. A falling star: when the player is out under the
 * open sky at night and no star is waiting to be found, now and then one streaks
 * across the sky and lands 40-90 blocks away on land; the game says where, PLACES
 * lists it, and a small crater waits there (glowing crystal round a gem ore, a
 * find for the collection) for as long as it takes: nothing is lost by leaving
 * it, and the next star falls only once this one is found.
 *
 * A present by day (milestone 9; Animal Crossing's balloon presents): out under
 * the open sky by day, with no present waiting, now and then a lantern drifts
 * across the sky with a present and comes down 40-90 blocks away on land, as a
 * chest (chest_loot: a varied reward, 1 in 16 a jackpot). The same flight, slower
 * and warm; the game says where, PLACES lists it, the arrow points; found when
 * near, a find for the collection when opened. Its state is a save section of
 * its own, after the lands (older saves: none waiting).
 *
 * Drawing: once a frame (cam_setup) the moon and the stars in view are projected
 * into per-column tables; a ray that meets the sky asks sky_px (lightkeep.h) with two
 * compares. Nothing is drawn by day, under water or in the map view.
 */
#include "lightkeep.h"

#define SYNODIC      29.530588f
#define NEWMOON_2000 5.76f                 /* 2000-01-06 18:14 UTC, in days since 2000-01-01 */
#define MOON_R       0.034f                /* the disc's radius, as a direction (about 2 degrees) */
#define MOON_NEAR    122                   /* 3.5 days of the month, in 1/1024: a full or new moon's nights (a week of each) */
#define MOON_CLOUD   64                    /* climate_wet() from here: cloud hides the moon */
#define ECL_SPAN     64                    /* a sun's eclipse: day_q steps (of 512) from noon to its first touch (about 1.5 h) */
#define ECL_TOTAL    8                     /* and its totality's half (real: up to 3.7 min of a 3 h eclipse; longer, to be seen) */
#define AU_LAT       155                   /* the northern (or southern) lights from this latitude (of 255: about 55 degrees) */
#define AU_FULL      185                   /* and on a third of nights from here (about 65 degrees, the auroral oval) */
#define BOW_T        (45 * TARGET_FPS)     /* frames a rainbow stands after the rain stops by a low sun */
#define BOW_A        12                    /* its strength over the sky, of 32 */
#ifndef NSTAR
#define NSTAR        120
#endif
#define FALL_T       40                    /* frames a falling star takes */
#ifndef FALL_ODDS
#define FALL_ODDS    10000                 /* a chance each frame out under the night sky (build/balance models it) */
#endif
#define FIND_R       6                     /* this near the crater: found */
#define GIFT_T       240                   /* frames a present's lantern takes to come down */
#define GIFT_MAGIC   0x31544647u           /* "GFT1" */

static int8_t   star_q[NSTAR][3];          /* the catalogue: unit directions in 1/127 */
bool            sky_on;                    /* this frame: the tables below are in use */
uint8_t         sky_mj0[RW], sky_mj1[RW];  /* the moon's rows per ray column (j0 > j1: none) */
uint8_t         sky_mg0[RW], sky_mg1[RW];  /* the terminator's band inside them: dark, or lit when bit 7 of g0 is set (g0 > g1: no band) */
uint8_t         sky_sj[RW][3], sky_sn[RW]; /* stars per column: their rows (bit 7: bright) and how many; unused rows 255 */
uint8_t         sky_ci[RW];                /* the column holds the moon or a star: the per-pixel test starts with this byte */
uint16_t        sky_moon_c, sky_star_c[2];
static float    moon_ic, moon_jc, moon_rr; /* the disc on the ray grid */
static int      fall_t;                    /* frames of the falling star left */
static float    fall_d0[3], fall_d1[3];    /* where it starts and ends, as directions */
static int      fall_x, fall_z;            /* where it lands (fall_x == 0x7FFF: in the sea, nothing to find) */
static uint32_t fall_seed;
static bool     fall_gift;                 /* the flight is a present's lantern, not a star */
static uint32_t ecl_day;                   /* the date the eclipse below was worked out for */
static int8_t   ecl_kind;                  /* that date's eclipse: 0 none, ECL_MOON tonight's moon, ECL_SUN today's sun */
static uint8_t  ecl_was;                   /* the last frame's eclipse under way (the trail's once) */
uint8_t         sky_au_b;                  /* the lights' lower edge's row this frame (their top is sky_ci - 2 per column) */
uint8_t         sky_au_f[RW], sky_au_p[RW]; /* per column: the foot's row, the brightness (strength, patches, ray, pulse) */
static uint8_t  au_was;                    /* the last frame's lights seen (the trail's once) */
static uint16_t bow_t;                     /* frames of the rainbow left */
static bool     bow_rain;                  /* the last frame it rained where you are */
bool            sky_bow;                   /* this frame the rainbow is drawn: sky_sj[i][0..1] hold its rows (by day no stars) */
uint8_t         sky_bow_a;                 /* its strength, of 32 */
float           sky_bw[5];                 /* its ring on the ray grid: D.A = [0] + [1] i + [2] j, x = [3] (i - mid), y = [4] (j - mid) */
const uint16_t  sky_bow_c[6] = {RGB565(230, 60, 50), RGB565(245, 150, 40), RGB565(245, 230, 80), RGB565(80, 205, 90), RGB565(60, 120, 235), RGB565(140, 70, 210)};
static struct { uint32_t magic; uint8_t on, made, pad[2]; int16_t x, z, cx, cy, cz; uint16_t found; } PR;   /* the present (saved) */

static float fsqrt_(float v)
{
    if (v <= 0) return 0;
    float r = v > 1 ? v : 1;
    for (int i = 0; i < 10; i++) r = 0.5f * (r + v / r);
    return r;
}

void sky_init(void)
{
    for (int k = 0; k < NSTAR; k++) {                        /* spread over the sky, more low than high (as seen) */
        uint32_t h = (uint32_t)k * 2654435761u ^ 0x5A17u;
        h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
        float az = (float)(h & 1023) * (2 * PI_F / 1024);
        float s = 0.08f + (float)((h >> 10) & 1023) * (0.92f / 1024);   /* sin of the elevation, uniform: even on the sphere */
        float c = fsqrt_(1.0f - s * s);
        star_q[k][0] = (int8_t)(fcos(az) * c * 127);
        star_q[k][1] = (int8_t)(s * 127);
        star_q[k][2] = (int8_t)(fsin(az) * c * 127);
    }
}

/* ---------- the moon ---------- */

int moon_phase(void)                                        /* 0..1023 round the month: 0 new, 512 full */
{
    uint32_t d = svc_today();
#ifdef LK_DEV
    if (d) d += (uint32_t)dev_days;                         /* a developer moved the moon (dev.h) */
#endif
    if (!d) return 512;
    float f = ((float)d - NEWMOON_2000 + 0.5f) / SYNODIC;
    f -= (float)(int)f;
    if (f < 0) f += 1;
    return (int)(f * 1024) & 1023;
}

/* The moon's light on the land at night (WORLD.md rule 20): 1 a bright moon (within 3.5 days of full) in a clear sky,
   -1 a dark one (within 3.5 days of new), 0 between, under cloud, or with no date (the always-full moon is a picture). */
int moon_light(void)
{
    if (!svc_today()) return 0;
    if (sky_eclipse() == ECL_MOON && sky_eclipse_now() > 128) return 0;   /* the moon in the Earth's shadow */
    int p = moon_phase(), d = p > 512 ? p - 512 : 512 - p;   /* 0 at full, 512 at new */
    if (d >= 512 - MOON_NEAR) return -1;
    return d < MOON_NEAR && climate_wet() < MOON_CLOUD ? 1 : 0;
}

/* ---------- eclipses (WORLD.md rule 22): on their real dates ---------- */

static float deg(double a) { a -= 360.0 * (double)(long long)(a / 360.0); return (float)a * (PI_F / 180); }

/* Meeus, Astronomical Algorithms ch. 54: the eclipse at lunation k (whole: a new moon, + 0.5: a full one), from its
   gamma (the shadow's axis from the Earth's centre, in Earth radii) and u (the umbra's radius). Its day (since
   2000-01-01, UTC) comes from the mean phase, within a day of the real one (build/sky checks 16 known dates). */
static int ecl_at(double k, uint32_t *day)
{
    double T = k / 1236.85;
    float F = deg(160.7108 + 390.67050284 * k - 0.0016118 * T * T), M = deg(2.5534 + 29.10535670 * k),
          Mp = deg(201.5643 + 385.81693528 * k), Om = deg(124.7746 - 1.56375588 * k), E = 1.0f - 0.002516f * (float)T;
    *day = (uint32_t)(5.59766 + 29.530588861 * k);
    float sF = fsin(F);
    if (sF > 0.36f || sF < -0.36f) return 0;                 /* the moon too far from its node */
    float F1 = F - 0.02665f * (PI_F / 180) * fsin(Om);
    float P = 0.2070f * E * fsin(M) + 0.0024f * E * fsin(2 * M) - 0.0392f * fsin(Mp) + 0.0116f * fsin(2 * Mp) - 0.0073f * E * fsin(Mp + M) + 0.0067f * E * fsin(Mp - M) + 0.0118f * fsin(2 * F1);
    float Q = 5.2207f - 0.0048f * E * fcos(M) + 0.0020f * E * fcos(2 * M) - 0.3299f * fcos(Mp) - 0.0060f * E * fcos(Mp + M) + 0.0041f * E * fcos(Mp - M);
    float W = fcos(F1); if (W < 0) W = -W;
    float g = (P * fcos(F1) + Q * fsin(F1)) * (1.0f - 0.0048f * W), u = 0.0059f + 0.0046f * E * fcos(M) - 0.0182f * fcos(Mp) + 0.0004f * fcos(2 * Mp) - 0.0005f * fcos(M + Mp);
    if (g < 0) g = -g;
    bool full = k - (double)(long long)k != 0;
    if (full) return g < 0.4678f - u ? ECL_MOON : 0;          /* the whole moon in the Earth's umbra: a total lunar eclipse */
    if (g >= 0.9972f) return 0;                              /* the moon's shadow's axis misses the Earth */
    return u < 0.0047f ? ECL_SUN : ECL_RING;                /* its umbra reaches the ground (total; hybrid as total), or falls short: a ring */
}

int sky_eclipse(void)                                       /* today's eclipse: 0, ECL_MOON (tonight) or ECL_SUN (today) */
{
    uint32_t d = svc_today();
    if (!d) return 0;
    if (d != ecl_day) {
        ecl_day = d; ecl_kind = 0;
        double k0 = (double)(long long)(((double)d - 5.59766) / 29.530588861) - 1;
        for (int s = 0; s < 6; s++) { uint32_t dd; int e = ecl_at(k0 + 0.5 * s, &dd); if (e && dd == d) ecl_kind = (int8_t)e; }
    }
    return ecl_kind;
}

/* How far the eclipse is now, 0..256 (256: total), by the hour: the moon's round the middle of the night, the sun's
   round noon. */
static float night_f(void);
int sky_eclipse_now(void)
{
    int e = sky_eclipse(), t = (int)M.tod, set0 = night_start(), x;
    if (e >= ECL_SUN) {
        if (t >= set0) return 0;
        x = t * 512 / set0 - 256;
    } else if (e == ECL_MOON) {
        float f = night_f();
        if (f < 0) return 0;
        x = (int)((f - 0.5f) * 512);
    } else return 0;
    if (x < 0) x = -x;
    int top = e == ECL_RING ? 232 : 256;                     /* a ring: the moon too small to cover it all */
    if (x <= ECL_TOTAL) return top;
    return x >= ECL_SPAN ? 0 : top * (ECL_SPAN - x) / (ECL_SPAN - ECL_TOTAL);
}

/* How far the night has come, 0 (sunset) .. 1 (sunrise); -1 by day. */
static float night_f(void)
{
    int L = LK_DAY_LEN, rise = L / 25, set0 = night_start(), t = (int)M.tod;
    int span = L - set0 + rise, q;
    if (t >= set0) q = (t - set0) * 4096 / span;
    else if (t < rise) q = (L - set0 + t) * 4096 / span;
    else return -1;
    return (float)q * (1.0f / 4096);                         /* in steps: the view's signature and the tables agree to the pixel */
}

static void arc_dir(float f, float d[3])                   /* the sky's one arc, f 0 (rising at +x) .. 1 (setting at -x) */
{
    float a = PI_F * f, el = (PI_F / 3.2f) * fsin(a), ce = fcos(el);   /* up to 56 degrees: seen looking up, not craning */
    d[0] = ce * fcos(a); d[1] = fsin(el); d[2] = ce * fsin(a);
}

static int day_q(void);            /* the day's quarter, later in the file */
float sun_L[3];                    /* the sun's direction now (sky_S over 3: day), sky.h */
int sun_on, sun_warm;              /* sun_warm: the sun under 30 over the horizon (the day's gold hours) */
void sun_refresh(void)             /* called when the sky's mood changes (lightkeep.c update_sky): the march and the gold in render.c read it */
{
    int f = day_q();
    sun_on = sky_S > 3 && f > 0;       /* f is -1 in the dark (night_start), 0..512 in the day: the sun only over 0 */
    sun_warm = 0;
    if (sun_on) {
        arc_dir((float)f * (1.0f / 512), sun_L);
        sun_warm = sun_L[1] < 0.5f;    /* under 30 degrees: the beam's colour is what a photograph sees at golden hour */
    }
}
static bool moon_dir(float d[3])
{
    float f = night_f();
    if (f < 0) return false;
    arc_dir(f, d);
    return true;
}

/* The sun: how far the day has come, in 1/512 steps (the view's signature and the disc agree), -1 at night. */
static int day_q(void)
{
    int t = (int)M.tod, set0 = night_start();
    if (sky_S <= 3) return -1;
    return t >= set0 ? 512 : t * 512 / set0;
}

/* The sun low enough for a rainbow to stand above the land (its arc tops 42 degrees over the point opposite it). */
static bool sun_low(void)
{
    int q = day_q();
    return q >= 0 && fsin(PI_F * (float)q * (1.0f / 512)) * (PI_F / 3.2f) < 0.733f;
}

static int bow_a(void)                                      /* the rainbow's strength now: in over 3 s, out over its last third */
{
    if (!bow_t || !sun_low() || mood.space) return 0;
    int in = (int)(BOW_T - bow_t), a = bow_t < BOW_T / 3 ? BOW_A * (int)bow_t * 3 / BOW_T : BOW_A;
    return in < 3 * TARGET_FPS ? a * in / (3 * TARGET_FPS) : a;
}

int sky_bow_left(void) { return bow_t; }
void sky_bow_now(void) { bow_t = BOW_T; }

/* ---------- the falling star ---------- */

static void fall_start(uint32_t frame, bool gift)
{
    uint32_t h = hash4((int)frame, (int)M.day, gift ? 4 : 3, 907);
    float az1 = (float)(h & 1023) * (2 * PI_F / 1024), az0 = az1 + 0.9f + (float)((h >> 10) & 255) * (0.8f / 256);
    float el0 = 0.9f + (float)((h >> 18) & 63) * (0.5f / 64), el1 = 0.12f;
    /* where it lands: 40-90 blocks that way, on land */
    static const uint8_t tries[5] = {60, 45, 75, 90, 40};
    int lx = 0x7FFF, lz = 0;
    for (int j = 0; j < 8 && lx == 0x7FFF; j++) {           /* that way, or round by eighths: the first with land */
        float a = az1 + (float)j * (PI_F / 4);
        for (int k = 0; k < 5; k++) {
            int x = ffloor(P.x + fcos(a) * (float)tries[k]), z = ffloor(P.z + fsin(a) * (float)tries[k]);
            if (x <= -BORDER_XZ + 8 || x >= BORDER_XZ - 8 || z <= -BORDER_XZ + 8 || z >= BORDER_XZ - 8) continue;
            if (height_at(x, z) <= SEA + 1) continue;
            lx = x; lz = z; az1 = a; az0 = a + 0.9f + (float)((h >> 10) & 255) * (0.8f / 256);
            break;
        }
        if (!gift) break;                                  /* a shooting star may fall in the sea */
    }
    if (gift && lx == 0x7FFF) return;                      /* a present only comes down on land */
    fall_seed = h; fall_gift = gift; fall_x = lx; fall_z = lz;
    fall_d0[0] = fcos(el0) * fcos(az0); fall_d0[1] = fsin(el0); fall_d0[2] = fcos(el0) * fsin(az0);
    fall_d1[0] = fcos(el1) * fcos(az1); fall_d1[1] = fsin(el1); fall_d1[2] = fcos(el1) * fsin(az1);
    fall_t = gift ? GIFT_T : FALL_T;
    sfx(SFX_STAR);
}

static int fall_len(void) { return fall_gift ? GIFT_T : FALL_T; }

static void fall_land(void)                                 /* the streak is over: say where it fell */
{
    char b[40];
    if (fall_x == 0x7FFF) { toast("A SHOOTING STAR!", "MAKE A WISH"); return; }
    M.star_on = 1; M.star_made = 0; M.star_x = (int16_t)fall_x; M.star_z = (int16_t)fall_z;
    float dx = (float)fall_x + 0.5f - P.x, dz = (float)fall_z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    ui_fmt(b, sizeof b, "%d BLOCKS %s", (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f), way_word(fall_x, fall_z));
    toast("A STAR FELL!", b);
}

static void gift_land(void)                                 /* the lantern is down: say where */
{
    char b[40];
    PR.on = 1; PR.made = 0; PR.x = (int16_t)fall_x; PR.z = (int16_t)fall_z;
    sky_gift_text(b, sizeof b);
    toast("A PRESENT CAME DOWN!", b);
}

/* The present's chest, put down once its land is in the window: on the nearest open ground (not a treetop). */
static void gift_chest(void)
{
    int bx = PR.x, bz = PR.z, by = -1;
    for (int r = 0; r <= 3 && by < 0; r++)
        for (int dz = -r; dz <= r && by < 0; dz++)
            for (int dx = -r; dx <= r && by < 0; dx++) {
                if ((dx > -r && dx < r && dz > -r && dz < r)) continue;   /* this ring only */
                int x = PR.x + dx, z = PR.z + dz, y = colh_at(x, z), t = get(x, y - 1, z);
                if (y < 2 || y >= BUILD_TOP - 1 || !(bflag[t] & F_SOLID) || t == LEAVES || get(x, y, z) != AIR) continue;
                bx = x; by = y; bz = z;
            }
    if (by < 0) { bx = PR.x; bz = PR.z; by = colh_at(bx, bz); }
    if (by >= 1 && by < BUILD_TOP - 1) set_block(bx, by, bz, CHEST);
    PR.cx = (int16_t)bx; PR.cy = (int16_t)by; PR.cz = (int16_t)bz; PR.made = 1;
}

/* The crater, built once the land it fell on is in the window: a gem ore, glowing crystal at the corners. */
static void crater(void)
{
    int x = M.star_x, z = M.star_z, y = colh_at(x, z) - 1;
    if (y < 1 || y >= BUILD_TOP - 1) { M.star_made = 1; return; }
    set_block(x, y, z, GEM_ORE);
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            if (!dx && !dz) continue;
            int yy = colh_at(x + dx, z + dz) - 1;
            if (yy < 1) continue;
            set_block(x + dx, yy, z + dz, dx && dz ? CRYSTAL : COBBLE);
        }
    M.star_made = 1;
}

bool sky_star_where(int *x, int *y, int *z)                /* a fallen star waiting to be found */
{
    if (!M.star_on) return false;
    *x = M.star_x; *z = M.star_z; *y = in_window(M.star_x, M.star_z) ? colh_at(M.star_x, M.star_z) : height_at(M.star_x, M.star_z);
    return true;
}

bool sky_gift_where(int *x, int *y, int *z)                /* a present waiting to be found */
{
    if (!PR.on) return false;
    *x = PR.made ? PR.cx : PR.x; *z = PR.made ? PR.cz : PR.z;
    *y = PR.made ? PR.cy : in_window(*x, *z) ? colh_at(*x, *z) : height_at(*x, *z);
    return true;
}

void sky_gift_text(char *b, int n)                          /* "60 BLOCKS AHEAD, LEFT" (40) */
{
    int x, y, z;
    b[0] = 0;
    if (!sky_gift_where(&x, &y, &z)) return;
    float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    ui_fmt(b, n, "%d BLOCKS %s", (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f), way_word(x, z));
}

bool sky_gift_chest(int x, int y, int z) { return PR.found && x == PR.cx && y == PR.cy && z == PR.cz; }   /* the last present's chest */
int  sky_gifts_found(void) { return PR.found; }

void sky_star_text(char *b, int n)                          /* "FALLEN STAR: 60 BLOCKS AHEAD, LEFT" (40) */
{
    b[0] = 0;
    if (!M.star_on) return;
    float dx = (float)M.star_x + 0.5f - P.x, dz = (float)M.star_z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    ui_fmt(b, n, "%d BLOCKS %s", (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f), way_word(M.star_x, M.star_z));
}

/* Every frame of play. */
void sky_tick(uint32_t frame)
{
    bool rain = climate_wet() >= SHELTER_RAIN && !climate_snowing();   /* the rainbow (WORLD.md rule 21): the rain stops while the sun is low */
    if (climate_wet() >= SHELTER_RAIN) bow_t = 0;
    else if (bow_rain && sky_S > 3 && sun_low()) { bow_t = BOW_T; trail(TK_SKY, SKY_BOW); }
    else if (bow_t) bow_t--;
    bow_rain = rain;
    int en = sky_eclipse_now() > 0;
    if (en && !ecl_was && !mood.space) trail(TK_SKY, sky_eclipse() >= ECL_SUN ? SKY_ECL_SUN : SKY_ECL_MOON);
    ecl_was = (uint8_t)en;
    int au = sky_aurora() > 0;
    if (au && !au_was) trail(TK_SKY, SKY_AURORA);
    au_was = (uint8_t)au;
    if (fall_t) {
        if (--fall_t == 0) { if (fall_gift) gift_land(); else fall_land(); }
        return;
    }
    if (PR.on) {
        if (!PR.made && in_window(PR.x, PR.z)) gift_chest();
        float dx = (float)PR.cx + 0.5f - P.x, dz = (float)PR.cz + 0.5f - P.z;
        if (PR.made && dx * dx + dz * dz <= (float)(FIND_R * FIND_R)) {   /* found */
            PR.on = 0; PR.found++; SES.gift_found++;
            sfx(SFX_WONDER);
            toast_now("A PRESENT!", NULL);
            int k, gx, gz;
            if (guide_on(&k, &gx, &gz) && k == SP_GIFT) guide_off();
        }
    }
    if (M.star_on) {
        if (!M.star_made && in_window(M.star_x, M.star_z)) crater();
        float dx = (float)M.star_x + 0.5f - P.x, dz = (float)M.star_z + 0.5f - P.z;
        if (M.star_made && dx * dx + dz * dz <= (float)(FIND_R * FIND_R)) {   /* found */
            M.star_on = 0; M.stars_found++; SES.star_found++;
            album_find(AL_PLACE, PL_STAR);
            sfx(SFX_WONDER);
            toast_now("THE FALLEN STAR!", "A GEM INSIDE");
            int k, gx, gz;
            if (guide_on(&k, &gx, &gz) && k == SP_STAR) guide_off();
        }
    }
    if (M.mode != MODE_SURVIVAL) return;
    if (!mood.night || M.star_on || hash4((int)frame, (int)M.day, 5, 909) % FALL_ODDS) return;   /* (KEEPER: no present by day, a daily reward) */
    if (sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z)) != 0) return;   /* under a roof: no sky to see it in */
    fall_start(frame, false);
}

int  sky_falling(void) { return fall_t; }
bool sky_fall_dir(float d[3])                               /* where the streak's head is now, as a direction (tests) */
{
    if (!fall_t) return false;
    float s = (float)(fall_len() - fall_t) / (float)fall_len();
    for (int k = 0; k < 3; k++) d[k] = fall_d0[k] + (fall_d1[k] - fall_d0[k]) * s;
    return true;
}
void sky_fall_now(uint32_t frame) { if (!fall_t && !M.star_on) fall_start(frame, false); }
void sky_gift_now(uint32_t frame) { if (!fall_t && !PR.on) fall_start(frame, true); }
void sky_reset(void) { fall_t = 0; bow_t = 0; bow_rain = false; }

void sky_clear(void) { memset(&PR, 0, sizeof PR); }
bool sky_save(void) { PR.magic = GIFT_MAGIC; return svc_save_write(&PR, sizeof PR); }
size_t sky_size(void) { return sizeof PR; }
void sky_load(bool there) { if (!there || !svc_load_read(&PR, sizeof PR) || PR.magic != GIFT_MAGIC) memset(&PR, 0, sizeof PR); }

/* What the view depends on: the streak's frame, the moon's place (to the ray column), the dark, the cloud. */
uint32_t sky_sig(void)
{
    uint32_t h = (uint32_t)fall_t;
    float f = night_f();
    if (sky_S <= 3 && f >= 0) h ^= ((uint32_t)(f * 4096) + 1u) * 7919u ^ (uint32_t)moon_phase() * 2654435761u;
    else if (sky_S > 3) h ^= ((uint32_t)day_q() + 1u) * 104729u;
    h ^= (uint32_t)(climate_wet() >> 3) * 40503u;          /* the overcast, in eighths of 256 */
    h ^= (uint32_t)(climate_fog() >> 5) * 2246822519u;    /* a fog, in eighths */
    h ^= clouds_sig();                                     /* the clouds, as they move */
    h ^= (uint32_t)bow_a() * 0x27d4eb2fu;                  /* a rainbow, as it comes and goes */
    h ^= (uint32_t)sky_eclipse_now() * 0x9e3779b1u;        /* an eclipse, as it goes */
    if (sky_aurora()) h ^= (M.tod >> 3) * 0x85ebca6bu;     /* the northern lights shimmer every 8 frames */
    return h;
}

/* ---------- projecting into the frame's tables (render.c calls it from cam_setup) ---------- */

static void project(const float d[3], const float f[3], const float r[3], const float u[3], float th, float tv, float *ic, float *jc, float *zc)
{
    *zc = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (*zc < 0.05f) return;
    *ic = ((d[0] * r[0] + d[2] * r[2]) / *zc / th + 1.0f) * (RW * 0.5f);
    *jc = (1.0f - (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / *zc / tv) * (RH * 0.5f);
}

static void add_star(int i, int j, bool bright)
{
    if (i < 0 || i >= RW || j < 0 || j >= RH || sky_sn[i] >= 3) return;
    sky_sj[i][sky_sn[i]++] = (uint8_t)(j | (bright ? 128 : 0));
    if (sky_ci[i] < 2) sky_ci[i] = 1;
}

/* A disc of radius rr round (ic, jc) on the ray grid, into the per-column tables: lit where u > c sqrt(1 - v^2)
 * (the moon's terminator; c = -1: a full disc, the sun). */
static void disc(float ic, float jc, float rr, float c)
{
    int i0 = (int)(ic - rr), i1 = (int)(ic + rr) + 1;
    for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < RW; i++) {
        float uu = ((float)i + 0.5f - ic) / rr;
        if (uu < -1 || uu > 1) continue;
        float hh = fsqrt_(1.0f - uu * uu) * rr;
        int j0 = (int)(jc - hh + 0.5f), j1 = (int)(jc + hh - 0.5f);
        if (j1 < j0) j1 = j0;
        if (j1 < 0 || j0 >= RH) continue;
        /* lit where u > c sqrt(1 - v^2): per column that is all, none, or a band round the middle
           (|v| < vlim) that is dark (a crescent: c > 0) or lit (a gibbous moon: c < 0); bit 7 of g0 says lit */
        int g0 = 1, g1 = 0, band_lit = 0;                  /* no band */
        bool all_dark = c > 0 ? uu <= 0 : c < 0 ? false : uu <= 0, all_lit = c > 0 ? false : c < 0 ? uu >= 0 : uu > 0;
        if (!all_dark && !all_lit) {
            float ratio = uu / c;                          /* both signs alike: > 0 here */
            if (ratio >= 1.0f) { if (c > 0) all_lit = true; else all_dark = true; }
            else {
                float vlim = fsqrt_(1.0f - ratio * ratio) * rr;
                g0 = (int)(jc - vlim + 0.5f); g1 = (int)(jc + vlim - 0.5f);
                band_lit = c < 0;
                if (g1 < g0) { g0 = 1; g1 = 0; if (c < 0) all_dark = true; }
            }
        }
        if (all_dark) { g0 = 0; g1 = RH - 1; band_lit = 0; }
        if (all_lit) { g0 = 1; g1 = 0; band_lit = 0; }
        sky_mj0[i] = (uint8_t)(j0 < 0 ? 0 : j0); sky_mj1[i] = (uint8_t)(j1 >= RH ? RH - 1 : j1);
        sky_mg0[i] = (uint8_t)((g0 < 0 ? 0 : g0 > 127 ? 127 : g0) | (band_lit ? 128 : 0)); sky_mg1[i] = (uint8_t)(g1 < 0 ? 0 : g1 > 127 ? 127 : g1);
        if (sky_ci[i] < 2) sky_ci[i] = 1;
        sky_on = true;
    }
}

/* The rainbow: the ring 40-43 degrees round the point A opposite the sun (sunlight turned back by the drops). A ray
   D = f + x r + y u meets a ring of cos^2 k where (D.A)^2 = k |D|^2 with D.A > 0 (|D|^2 = 1 + x^2 + y^2), a quadratic in
   y per ray column: its upper arc and, where the ring turns back down, its legs. ring_y gives a column's crossings. */
static int ring_y(float c0, float b, float x, float k, float y[2])
{
    float qa = b * b - k, qb = 2 * c0 * b, qc = c0 * c0 - k * (1 + x * x), dd = qb * qb - 4 * qa * qc;
    if (dd < 0 || (qa > -1e-6f && qa < 1e-6f)) return 0;
    float s = fsqrt_(dd), r0 = (-qb + s) / (2 * qa), r1 = (-qb - s) / (2 * qa);
    int n = 0;
    if (c0 + r0 * b > 0) y[n++] = r0;
    if (c0 + r1 * b > 0) y[n++] = r1;
    return n;
}

static bool bow_y(float c0, float b, float x, float k, float *y)   /* the ring's upper crossing */
{
    float r[2];
    int n = ring_y(c0, b, x, k, r);
    if (!n) return false;
    *y = n == 2 && r[1] > r[0] ? r[1] : r[0];
    return true;
}

/* Per ray column the rows between the ring's highest and lowest crossing (both arcs, both legs, red edge and violet);
   sky_px tests each ray there against the ring itself, so the legs run down until the land hides them and the
   colours run outward on the steep legs as on the top. */
static void bow(const float sun[3], const float f[3], const float r[3], const float u[3], float th, float tv)
{
    float A[3] = {-sun[0], -sun[1], -sun[2]};
    float af = A[0] * f[0] + A[1] * f[1] + A[2] * f[2], ar = A[0] * r[0] + A[2] * r[2], b = A[0] * u[0] + A[1] * u[1] + A[2] * u[2];
    float xa = 2 * th / RW, ya = -2 * tv / RH, ic = (RW - 1) * 0.5f, jc = (RH - 1) * 0.5f;
    sky_bw[3] = xa; sky_bw[4] = ya;                            /* x = xa (i - ic), y = ya (j - jc) */
    sky_bw[1] = ar * xa; sky_bw[2] = b * ya; sky_bw[0] = af - sky_bw[1] * ic - sky_bw[2] * jc;
    bool up = b * b > BOW_K0 && b > 0, down = b * b > BOW_K0 && b < 0;   /* the view's top or foot inside the ring's cone */
    for (int i = 0; i < RW; i++) {
        float x = xa * ((float)i - ic), c0 = af + x * ar, y[4];
        int n = ring_y(c0, b, x, BOW_K0, y);
        n += ring_y(c0, b, x, BOW_K1, y + n);
        if (!n && !up && !down) continue;
        float lo = 1e9f, hi = -1e9f;
        for (int k = 0; k < n; k++) { if (y[k] < lo) lo = y[k]; if (y[k] > hi) hi = y[k]; }
        int j0 = up ? 0 : (int)((hi / ya) + jc), j1 = down ? RH - 1 : (int)((lo / ya) + jc + 1.0f);
        if (n == 0) { j0 = 0; j1 = RH - 1; }
        if (j0 < 0) j0 = 0;
        if (j1 >= RH) j1 = RH - 1;
        if (j1 < j0) continue;
        sky_sj[i][0] = (uint8_t)j0; sky_sj[i][1] = (uint8_t)j1;
        if (sky_ci[i] < 2) sky_ci[i] = 1;
        sky_on = sky_bow = true;
    }
}

/* The sun at an eclipse's height: the moon's black disc in a ring, the corona's pale light (total) or the sun's own
   rim round a moon too small to cover it (a ring of fire), as twelve bright points. */
static void eclipsed(float ic, float jc, float rr, bool ring)
{
    disc(ic, jc, rr, -1.0f);
    sky_moon_c = RGB565(4, 4, 10);
    for (int k = 0; k < 12; k++) { float a = (float)k * (PI_F / 6); add_star((int)(ic + (rr + 1.2f) * fcos(a)), (int)(jc + (rr + 1.2f) * fsin(a)), true); }
    sky_star_c[1] = ring ? RGB565(255, 200, 90) : RGB565(225, 230, 255);
}

/* The northern lights (WORLD.md rule 22): near a pole on a clear dark night, a game night in three at the auroral
   oval (fewer toward the middle latitudes), curtains over the poleward sky. How strong tonight, 0 none .. 256. */
int sky_aurora(void)
{
    if (!in_world || mood.space || sky_S > 2 || climate_wet() >= MOON_CLOUD) return 0;
    int lat = climate_lat(ffloor(P.z));
    if (lat < AU_LAT) return 0;
    int act = (int)(hash4((int)M.day, 0, 0, 91) & 255);       /* tonight's storm in the solar wind */
    int need = lat >= AU_FULL ? 170 : 245 - (lat - AU_LAT) * 75 / (AU_FULL - AU_LAT);   /* a third of nights at the oval, 1 in 25 at its edge */
    return act < need ? 0 : 64 + (act - need) * 192 / (256 - need);
}

/* Value noise on a hash lattice, 0..1, smooth: the aurora's folds come from it as real ones do from a rippled, drifting
   footprint of the curtain (an fBm of three octaves, never repeating). */
static float au_n(float x, uint32_t salt)
{
    int i = ffloor(x);
    float t = x - (float)i, a = (float)(hash4(i, 0, 0, salt) & 255), b = (float)(hash4(i + 1, 0, 0, salt) & 255);
    t = t * t * (3.0f - 2.0f * t);
    return (a + (b - a) * t) * (1.0f / 255.0f);
}
static float au_fbm(float x, uint32_t salt) { return (au_n(x, salt) + 0.5f * au_n(2.1f * x + 7.0f, salt) + 0.25f * au_n(4.3f * x + 13.0f, salt)) * (1.0f / 1.75f); }

/* Per ray column toward the pole: the curtain's top row (in sky_ci, + 2) between 8 degrees up and a wavy top; the
   rows from an elevation solved as the rainbow's ring is, round the zenith. Its folds shimmer every 8 frames. */
static void aurora(int s, const float f[3], const float r[3], const float u[3], float th, float tv)
{
    float pz = climate_lat(ffloor(P.z) + 8) > climate_lat(ffloor(P.z) - 8) ? 1.0f : -1.0f, y, yb;
    float x0 = th * ((2.0f * (RW / 2) + 1.0f) / RW - 1.0f);
    if (!bow_y(f[1], u[1], x0, 0.0193f, &yb)) return;        /* sin^2 of 8 degrees: the lower edge */
    int jb = (int)(((1.0f - yb / tv) * RH - 1.0f) * 0.5f + 0.5f);
    if (jb < 1) return;
    sky_au_b = (uint8_t)(jb >= RH ? RH - 1 : jb);
    uint32_t fr = (uint32_t)(M.tod >> 3);
    float night = (float)(hash4((int)M.day, 1, 0, 93) & 1023), ft = (float)fr;   /* each night its own folds; they drift along the arc */
    for (int i = 0; i < RW; i++) {
        float x = th * ((2.0f * (float)i + 1.0f) / RW - 1.0f);
        float dz = f[2] + x * r[2];                            /* the ray's way along z: toward the pole or not */
        float dx = f[0] + x * r[0], hl = fsqrt_(dx * dx + dz * dz + 1e-6f), hz = dz * pz / hl, az = dx / hl;   /* az: across, -1..1 */
        if (hz < -0.1f) continue;
        float fade = hz >= 0.5f ? 1.0f : (hz + 0.1f) * (1.0f / 0.6f); fade = fade * fade * (3.0f - 2.0f * fade);   /* the curtain's ends taper out, not cut: shorter rays toward its flanks */
        float top = 0.28f + 0.30f * au_fbm(az * 3.0f + night + ft * 0.02f, 94);   /* 16-34 degrees, in folds */
        float amp = (float)s * (1.0f / 256.0f) * (10.0f + 70.0f * au_fbm(az * 5.0f + night - ft * 0.03f, 95)) * (0.6f + 0.7f * au_n(az * 70.0f + night, 96))
                  * (0.75f + 0.25f * fsin(ft * 0.17f + az * 7.0f));                    /* patches, rays, and a pulse of about 10 s */
        float fo = au_fbm(az * 7.0f + night + ft * 0.05f, 97) - 0.5f;                  /* the foot: a kinked line, the kinks travelling */
        int ff = sky_au_b + (int)(fo * 15.0f + (fo < 0 ? -0.5f : 0.5f));
        float st = fsin(top);
        if (!bow_y(f[1], u[1], x, st * st, &y)) continue;
        int jt = (int)(((1.0f - y / tv) * RH - 1.0f) * 0.5f + 0.5f);
        if (jt < 0) jt = 0;
        if (jt >= sky_au_b) continue;
        jt = sky_au_b - (int)((float)(sky_au_b - jt) * fade);
        if (jt >= sky_au_b) continue;
        sky_ci[i] = (uint8_t)(2 + jt);
        sky_au_f[i] = (uint8_t)(ff < 0 ? 0 : ff >= RH ? RH - 1 : ff);
        amp *= fade * fade;                                    /* and its light dies out toward the flanks */
        sky_au_p[i] = (uint8_t)(amp > 80.0f ? 80 : (int)amp);
        sky_on = true;
    }
}

/* A present's lantern: a warm 2 x 2 with the present, dimmer, under it (it has the columns to itself: by day no stars). */
static void lantern(const float f[3], const float r[3], const float u[3], float th, float tv)
{
    float d[3], ic, jc, zc;
    float s = (float)(GIFT_T - fall_t) / (float)GIFT_T;
    d[0] = fall_d0[0] + (fall_d1[0] - fall_d0[0]) * s; d[1] = fall_d0[1] + (fall_d1[1] - fall_d0[1]) * s; d[2] = fall_d0[2] + (fall_d1[2] - fall_d0[2]) * s;
    project(d, f, r, u, th, tv, &ic, &jc, &zc);
    int i = (int)ic, j = (int)jc;
    if (zc >= 0.05f && i >= 0 && i + 1 < RW && j >= 0 && j + 2 < RH)
        for (int c = 0; c < 2; c++) {
            sky_sj[i + c][0] = (uint8_t)(j | 128); sky_sj[i + c][1] = (uint8_t)((j + 1) | 128);
            sky_sj[i + c][2] = c ? 255 : (uint8_t)(j + 2);
            sky_sn[i + c] = (uint8_t)(c ? 2 : 3);
            if (sky_ci[i + c] < 2) sky_ci[i + c] = 1;
            sky_on = true;
        }
    sky_star_c[0] = RGB565(200, 60, 50); sky_star_c[1] = RGB565(255, 196, 96);   /* the present red, the lantern warm */
}

/* The 22-degree halo round the sun or moon a cirrostratus veil makes (its ice prisms bend the light by 22 degrees): its
   centre and radius on the ray grid (render.c brightens the veil along it). */
bool  sky_halo;
float sky_hi, sky_hj, sky_hr;
static void halo(float ic, float jc, float zc, float th)
{
    if (zc < 0.3f) return;
    sky_halo = true; sky_hi = ic; sky_hj = jc; sky_hr = 0.404f / zc * (RW * 0.5f) / th;
}

void sky_setup(const float f[3], const float r[3], const float u[3], float th, float tv, uint16_t skyc, bool map, bool under)
{
    sky_on = false; sky_halo = false; sky_bow = false;
    if (map || under || !in_world) return;
    float d[3], ic, jc, zc;
    int dl = sky_S;                                            /* 1 dark .. 3 dusk; 4.. day: the sun */
    memset(sky_sn, 0, sizeof sky_sn);
    memset(sky_sj, 255, sizeof sky_sj);
    memset(sky_ci, 0, sizeof sky_ci);
    for (int i = 0; i < RW; i++) { sky_mj0[i] = 1; sky_mj1[i] = 0; }
    if (dl > 3) {                                              /* the sun: the moon's arc, a full disc, pale; orange low at dawn and dusk */
        arc_dir((float)day_q() * (1.0f / 512), d);
        project(d, f, r, u, th, tv, &ic, &jc, &zc);
        if (zc >= 0.05f) {
            float rr = MOON_R / zc * (RW * 0.5f) / th;
            if (rr < 1.5f) rr = 1.5f;
            int ec = sky_eclipse() >= ECL_SUN ? sky_eclipse_now() : 0;
            if (ec >= 232) eclipsed(ic, jc, rr, sky_eclipse() == ECL_RING);
            else disc(ic, jc, rr, -1.0f + (float)ec * (2.0f / 256));   /* the moon comes over it from one side */
            halo(ic, jc, zc, th);
            sky_moon_c = blend565_(skyc, blend565_(RGB565(255, 250, 225), RGB565(255, 165, 60), dl >= 7 ? 0 : (7 - dl) * 10), 28);
            if (ec >= 232) sky_moon_c = RGB565(4, 4, 10);   /* the moon's black disc */
        }
        sky_bow_a = (uint8_t)bow_a();
        if (sky_bow_a) bow(d, f, r, u, th, tv);
        if (fall_t && fall_gift) lantern(f, r, u, th, tv);
        return;
    }
    int ec = sky_eclipse_now();
    if (sky_eclipse() >= ECL_SUN && ec) {                      /* the sun's eclipse has made it dark: the sun where it is */
        arc_dir((float)((int)M.tod * 512 / night_start()) * (1.0f / 512), d);   /* (day_q is -1 in this dark) */
        project(d, f, r, u, th, tv, &ic, &jc, &zc);
        if (zc >= 0.05f) {
            float rr = MOON_R / zc * (RW * 0.5f) / th;
            if (rr < 1.5f) rr = 1.5f;
            if (ec >= 232) eclipsed(ic, jc, rr, sky_eclipse() == ECL_RING);
            else { disc(ic, jc, rr, -1.0f + (float)ec * (2.0f / 256)); sky_moon_c = RGB565(255, 250, 225); }
        }
    }
    /* the moon */
    if (moon_dir(d)) {
        project(d, f, r, u, th, tv, &ic, &jc, &zc);
        if (zc >= 0.05f) {
            float rr = MOON_R / zc * (RW * 0.5f) / th;
            if (rr < 1.5f) rr = 1.5f;
            moon_ic = ic; moon_jc = jc; moon_rr = rr;
            if (moon_phase() > 256 && moon_phase() < 768) halo(ic, jc, zc, th);   /* (a moon past its quarters is bright enough) */
            disc(ic, jc, rr, fcos((float)moon_phase() * (2 * PI_F / 1024)));   /* the terminator */
            int a = dl == 1 ? 32 : dl == 2 ? 22 : 10;         /* paler against a brighter sky */
            sky_moon_c = blend565_(skyc, RGB565(236, 236, 214), a);
            if (sky_eclipse() == ECL_MOON && ec)               /* in the Earth's shadow: copper, the sunsets round the Earth on it */
                sky_moon_c = blend565_(sky_moon_c, blend565_(skyc, RGB565(150, 58, 30), 26), ec >> 3);
        }
    }
    int au = sky_aurora();                                     /* the northern lights, toward the pole */
    if (au) aurora(au, f, r, u, th, tv);
    /* the stars, when it is dark */
    if (dl <= 2) {
        for (int k = 0; k < NSTAR; k++) {
            if (dl == 2 && (k & 3)) continue;                  /* dusk: only the bright ones */
            d[0] = (float)star_q[k][0] * (1.0f / 127); d[1] = (float)star_q[k][1] * (1.0f / 127); d[2] = (float)star_q[k][2] * (1.0f / 127);
            project(d, f, r, u, th, tv, &ic, &jc, &zc);
            if (zc < 0.3f) continue;
            add_star((int)ic, (int)jc, (k & 3) == 0);
            sky_on = true;
        }
        sky_star_c[0] = blend565_(skyc, RGB565(200, 210, 235), dl == 1 ? 18 : 10);
        sky_star_c[1] = blend565_(skyc, RGB565(255, 255, 245), dl == 1 ? 30 : 16);
    }
    /* the falling star: a bright head and two fainter points of tail along its line (or a present's lantern) */
    if (fall_t && fall_gift) lantern(f, r, u, th, tv);
    else if (fall_t) {
        for (int k = 0; k < 3; k++) {
            float s = (float)(fall_len() - fall_t) - (float)k * 2.0f;
            if (s < 0) continue;
            s /= (float)fall_len();
            d[0] = fall_d0[0] + (fall_d1[0] - fall_d0[0]) * s; d[1] = fall_d0[1] + (fall_d1[1] - fall_d0[1]) * s; d[2] = fall_d0[2] + (fall_d1[2] - fall_d0[2]) * s;
            project(d, f, r, u, th, tv, &ic, &jc, &zc);
            if (zc < 0.05f) continue;
            int i = (int)ic, j = (int)jc;
            if (i >= 0 && i < RW && j >= 0 && j < RH) {       /* the head goes first in its column: it wins */
                if (sky_sn[i] == 3) sky_sn[i] = 2;
                for (int m = sky_sn[i]; m > 0; m--) sky_sj[i][m] = sky_sj[i][m - 1];
                sky_sj[i][0] = (uint8_t)(j | (k == 0 ? 128 : 0));
                sky_sn[i]++;
                if (sky_ci[i] < 2) sky_ci[i] = 1;
                sky_on = true;
            }
        }
        if (dl > 2) { sky_star_c[0] = blend565_(skyc, RGB565(200, 210, 235), 18); sky_star_c[1] = RGB565(255, 255, 245); }
    }
}

size_t sky_ram(void)
{
    return sizeof star_q + sizeof sky_on + sizeof sky_halo + sizeof sky_hi + sizeof sky_hj + sizeof sky_hr + sizeof sky_mj0 + sizeof sky_mj1 + sizeof sky_mg0 + sizeof sky_mg1 + sizeof sky_sj + sizeof sky_sn + sizeof sky_ci +
           sizeof sky_moon_c + sizeof sky_star_c + sizeof bow_t + sizeof bow_rain + sizeof ecl_day + sizeof ecl_kind + sizeof ecl_was + sizeof sky_au_b + sizeof sky_au_f + sizeof sky_au_p + sizeof au_was + sizeof sky_bow + sizeof sky_bow_a + sizeof sky_bw + 3 * sizeof moon_ic + sizeof fall_t + sizeof fall_d0 + sizeof fall_d1 +
           sizeof fall_x + sizeof fall_z + sizeof fall_seed + sizeof fall_gift + sizeof PR;
}
