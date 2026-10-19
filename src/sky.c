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
 * Drawing: once a frame (cam_setup) the moon and the stars in view are projected
 * into per-column tables; a ray that meets the sky asks sky_px (lightkeep.h) with two
 * compares. Nothing is drawn by day, under water or in the map view.
 */
#include "lightkeep.h"

#define SYNODIC      29.530588f
#define NEWMOON_2000 5.76f                 /* 2000-01-06 18:14 UTC, in days since 2000-01-01 */
#define MOON_R       0.034f                /* the disc's radius, as a direction (about 2 degrees) */
#ifndef NSTAR
#define NSTAR        120
#endif
#define FALL_T       40                    /* frames a falling star takes */
#ifndef FALL_ODDS
#define FALL_ODDS    10000                 /* a chance each frame out under the night sky (./balance models it) */
#endif
#define FIND_R       6                     /* this near the crater: found */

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
    if (!d) return 512;
    float f = ((float)d - NEWMOON_2000 + 0.5f) / SYNODIC;
    f -= (float)(int)f;
    if (f < 0) f += 1;
    return (int)(f * 1024) & 1023;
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

/* ---------- the falling star ---------- */

static void fall_start(uint32_t frame)
{
    uint32_t h = hash4((int)frame, (int)M.day, 3, 907);
    fall_seed = h;
    float az1 = (float)(h & 1023) * (2 * PI_F / 1024), az0 = az1 + 0.9f + (float)((h >> 10) & 255) * (0.8f / 256);
    float el0 = 0.9f + (float)((h >> 18) & 63) * (0.5f / 64), el1 = 0.12f;
    fall_d0[0] = fcos(el0) * fcos(az0); fall_d0[1] = fsin(el0); fall_d0[2] = fcos(el0) * fsin(az0);
    fall_d1[0] = fcos(el1) * fcos(az1); fall_d1[1] = fsin(el1); fall_d1[2] = fcos(el1) * fsin(az1);
    fall_t = FALL_T;
    /* where it lands: 40-90 blocks that way, on land */
    static const uint8_t tries[5] = {60, 45, 75, 90, 40};
    fall_x = 0x7FFF;
    for (int k = 0; k < 5; k++) {
        int x = ffloor(P.x + fcos(az1) * (float)tries[k]), z = ffloor(P.z + fsin(az1) * (float)tries[k]);
        if (x <= -BORDER_XZ + 8 || x >= BORDER_XZ - 8 || z <= -BORDER_XZ + 8 || z >= BORDER_XZ - 8) continue;
        if (height_at(x, z) <= SEA + 1) continue;
        fall_x = x; fall_z = z;
        break;
    }
    sfx(SFX_STAR);
}

static void fall_land(void)                                 /* the streak is over: say where it fell */
{
    char b[40];
    if (fall_x == 0x7FFF) { toast("A SHOOTING STAR!", "MAKE A WISH"); return; }
    M.star_on = 1; M.star_made = 0; M.star_x = (int16_t)fall_x; M.star_z = (int16_t)fall_z;
    float dx = (float)fall_x + 0.5f - P.x, dz = (float)fall_z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    ui_fmt(b, sizeof b, "%d BLOCKS %s", (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f), way_word(fall_x, fall_z));
    toast("A STAR FELL!", b);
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

void sky_star_text(char *b, int n)                          /* "FALLEN STAR: 60 BLOCKS AHEAD, LEFT" (40) */
{
    b[0] = 0;
    if (!M.star_on) return;
    float dx = (float)M.star_x + 0.5f - P.x, dz = (float)M.star_z + 0.5f - P.z, a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    ui_fmt(b, n, "%d BLOCKS %s", (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f), way_word(M.star_x, M.star_z));
}

/* Every frame of play (not creative). */
void sky_tick(uint32_t frame)
{
    if (fall_t) {
        if (--fall_t == 0) fall_land();
        return;
    }
    if (M.star_on) {
        if (!M.star_made && in_window(M.star_x, M.star_z)) crater();
        float dx = (float)M.star_x + 0.5f - P.x, dz = (float)M.star_z + 0.5f - P.z;
        if (M.star_made && dx * dx + dz * dz <= (float)(FIND_R * FIND_R)) {   /* found */
            M.star_on = 0; M.stars_found++; SES.star_found++;
            album_find(AL_PLACE, PL_STAR);
            sfx(SFX_WONDER);
            toast_now("THE FALLEN STAR!", "A GEM INSIDE: AN IRON PICKAXE MINES IT");
            int k, gx, gz;
            if (guide_on(&k, &gx, &gz) && k == SP_STAR) guide_off();
        }
        return;
    }
    if (!mood.night || M.mode != MODE_SURVIVAL) return;
    if (hash4((int)frame, (int)M.day, 5, 909) % FALL_ODDS) return;
    if (sky_at(ffloor(P.x), ffloor(P.y + 1.0f), ffloor(P.z)) != 0) return;   /* under a roof: no sky to see it in */
    fall_start(frame);
}

int  sky_falling(void) { return fall_t; }
void sky_fall_now(uint32_t frame) { if (!fall_t && !M.star_on) fall_start(frame); }
void sky_reset(void) { fall_t = 0; }

/* What the view depends on: the streak's frame, the moon's place (to the ray column), the dark. */
uint32_t sky_sig(void)
{
    uint32_t h = (uint32_t)fall_t;
    float f = night_f();
    if (sky_S <= 3 && f >= 0) h ^= ((uint32_t)(f * 4096) + 1u) * 7919u ^ (uint32_t)moon_phase() * 2654435761u;
    else if (sky_S > 3) h ^= ((uint32_t)day_q() + 1u) * 104729u;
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
    sky_ci[i] = 1;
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
        sky_ci[i] = 1;
        sky_on = true;
    }
}

void sky_setup(const float f[3], const float r[3], const float u[3], float th, float tv, uint16_t skyc, bool map, bool under)
{
    sky_on = false;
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
            disc(ic, jc, rr, -1.0f);
            sky_moon_c = blend565_(skyc, blend565_(RGB565(255, 250, 225), RGB565(255, 165, 60), dl >= 7 ? 0 : (7 - dl) * 10), 28);
        }
        return;
    }
    /* the moon */
    if (moon_dir(d)) {
        project(d, f, r, u, th, tv, &ic, &jc, &zc);
        if (zc >= 0.05f) {
            float rr = MOON_R / zc * (RW * 0.5f) / th;
            if (rr < 1.5f) rr = 1.5f;
            moon_ic = ic; moon_jc = jc; moon_rr = rr;
            disc(ic, jc, rr, fcos((float)moon_phase() * (2 * PI_F / 1024)));   /* the terminator */
            int a = dl == 1 ? 32 : dl == 2 ? 22 : 10;         /* paler against a brighter sky */
            sky_moon_c = blend565_(skyc, RGB565(236, 236, 214), a);
        }
    }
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
    /* the falling star: a bright head and two fainter points of tail along its line */
    if (fall_t) {
        for (int k = 0; k < 3; k++) {
            float s = (float)(FALL_T - fall_t) - (float)k * 2.0f;
            if (s < 0) continue;
            s /= (float)FALL_T;
            d[0] = fall_d0[0] + (fall_d1[0] - fall_d0[0]) * s; d[1] = fall_d0[1] + (fall_d1[1] - fall_d0[1]) * s; d[2] = fall_d0[2] + (fall_d1[2] - fall_d0[2]) * s;
            project(d, f, r, u, th, tv, &ic, &jc, &zc);
            if (zc < 0.05f) continue;
            int i = (int)ic, j = (int)jc;
            if (i >= 0 && i < RW && j >= 0 && j < RH) {       /* the head goes first in its column: it wins */
                if (sky_sn[i] == 3) sky_sn[i] = 2;
                for (int m = sky_sn[i]; m > 0; m--) sky_sj[i][m] = sky_sj[i][m - 1];
                sky_sj[i][0] = (uint8_t)(j | (k == 0 ? 128 : 0));
                sky_sn[i]++;
                sky_ci[i] = 1;
                sky_on = true;
            }
        }
        if (dl > 2) { sky_star_c[0] = blend565_(skyc, RGB565(200, 210, 235), 18); sky_star_c[1] = RGB565(255, 255, 245); }
    }
}

size_t sky_ram(void)
{
    return sizeof star_q + sizeof sky_on + sizeof sky_mj0 + sizeof sky_mj1 + sizeof sky_mg0 + sizeof sky_mg1 + sizeof sky_sj + sizeof sky_sn + sizeof sky_ci +
           sizeof sky_moon_c + sizeof sky_star_c + 3 * sizeof moon_ic + sizeof fall_t + sizeof fall_d0 + sizeof fall_d1 +
           sizeof fall_x + sizeof fall_z + sizeof fall_seed;
}
