/* climate.c: the land's climate, made the way the real one is (milestone 14, HISTORY.md).
 *
 * Two numbers per column, temperature and moisture (about 0..255), and the zone they fall in (Whittaker:
 * hot and dry a desert, cold the cold, wet a forest, the rest plains). Both are fixed: a pure function of
 * the seed and the column, as geography is, from the causes of a real climate:
 *   latitude    the sun: warm at an equator, cold at a pole (bands along z, LAT_P blocks from equator to
 *               equator; a new world starts at a middle latitude)
 *   circulation rising air rains at an equator, sinking air dries the belt beside it (the Sahara's), the
 *               middle latitudes are wet again, the poles dry; the wind blows from +x in the tropics
 *               and near the poles, from -x between (trade winds, westerlies)
 *   altitude    colder higher up (peaks are cold land in any band)
 *   the sea     land near the sea (low continentalness) is wetter
 *   mountains   wind makes it rain on a range's near side; past it, the land is dry (rain shadow)
 *   aspect      a slope facing the equator is warmer than one facing away
 * plus slow noise for what the model leaves out. A zone moves only with the ages' long swing (below); what grows on it changes by the year. */
/* The ground and the climate of a saved world must round as before: no -ffast-math here (pico/CMakeLists.txt). */
#if defined(__arm__) && !defined(__clang__)
#pragma GCC optimize ("no-fast-math")
#endif
#include "lightkeep.h"

#ifndef LAT_P
#define LAT_P     2048                      /* blocks from an equator to the next (a pole half way) */
#endif
#define LAPSE     6                         /* temperature lost per block above the sea */
#define T_DESERT  145                       /* a desert: hotter than this, and drier than M_DESERT */
#define M_DESERT  110
#define T_COLD    T_FREEZE                  /* the cold: colder than this (lightkeep.h: water freezes) */
#define M_WET     160                       /* a forest: wetter than this */
#define T_GROW    100                       /* the growing season: warmer than this, flowers (about 5 C) */
#define T_TREES   40                        /* the tree line: colder than this, no tree grows */

/* moisture by latitude: wet equator, dry belt, wet middle, dry pole (0, 64, 128, 192, 255) */
static const int16_t lat_m[5] = {70, -60, 30, 10, -40};

/* z's place in the bands: 0 on an equator .. 255 at a pole; its hemisphere's parity in *side */
static int lat_of(int z, int *side)
{
    /* where z = 0 falls: a middle latitude (90..150 of 255) on a side set by the seed */
    uint32_t r = hash4(1, 0, 0, 23);
    int l0 = 90 + (int)(r % 61), d0 = l0 * (LAT_P / 2) / 255;
    if (r >> 16 & 1) d0 = LAT_P - d0;
    int q = z + d0, k = q >= 0 ? q / LAT_P : -((-q + LAT_P - 1) / LAT_P), d = q - k * LAT_P;
    if (side) *side = k & 1;                /* equator to equator holds one pole: the next span, the other */
    int l = d <= LAT_P / 2 ? d : LAT_P - d;   /* 0 at the equator .. LAT_P/2 at the pole */
    return l * 255 / (LAT_P / 2);
}

int climate_lat(int z) { return lat_of(z, NULL); }

/* toward the nearer equator along z: +1 or -1 */
static int to_equator(int z) { return climate_lat(z + 8) < climate_lat(z - 8) ? 1 : -1; }

int climate_wind(int z)
{
    int l = climate_lat(z);
    return l < 80 || l > 190 ? -1 : 1;     /* trades and polar easterlies blow toward -x, westerlies toward +x */
}

static int band_m(int lat)
{
    int i = lat >> 6, f = lat & 63;
    if (i >= 4) return lat_m[4];
    return lat_m[i] + (lat_m[i + 1] - lat_m[i]) * f / 64;
}

/* A small cache: tree cells and their neighbours ask about the same corners again and again. */
#define CC 256                             /* climates kept (a row's and its neighbours' lookups) */
#define CG 2                               /* the grid: 4 blocks */
static struct { int16_t x, z; clim_t c; } cache[CC];
static uint32_t cc_seed;

/* The two drawing cores share these caches, so one core writes them while the other may read (HISTORY.md, The torn
   climate): while both run (climate_overlap) only the column job's core writes the cache and hcache, and nobody
   writes ptile or fcache (climate_warm filled them in the serial phase); a core that misses works the answer out for
   itself. A reader checks an entry did not change under it (writer: key off, body, key on). */
static bool overlap;                       /* both cores are running (game_serial_rect to game_drawn) */
static uint8_t job_core;                   /* 1 + the core that is making columns, 0 when none */
#ifdef GAME_CORES
#define PUB_JOB (!overlap || job_core == CORE + 1)   /* may this core write the cache and hcache */
#define PUB_ALL (!overlap)                           /* may it write ptile and fcache */
#else
#define PUB_JOB 1
#define PUB_ALL 1
#endif
void climate_overlap(bool on) { overlap = on; }
void climate_job(bool on) { job_core = on ? (uint8_t)(CORE + 1) : 0; }

/* The heights a climate reads (the column, its slope, the land upwind): a row's columns share most of them (the
   upwind points 16-72 blocks away are the next columns' too), so a row made costs a few heights a column, not eight */
#define HC 512
static struct { int16_t x, z; } hcache[HC];      /* (the height in a byte array of its own: 5 B an entry, not 6 with a pad) */
static uint8_t hcache_h[HC];
static uint32_t hc_seed;
static int hgt(int x, int z)
{
    if (hc_seed != wseed) { memset(hcache, 0xff, sizeof hcache); memset(hcache_h, 0xff, sizeof hcache_h); hc_seed = wseed; }
    unsigned i = (unsigned)(x * 7 + z * 13) & (HC - 1);
    /* Both drawing cores use the cache: an entry is good when h reads the same, not 0xff, before and after its x and z
       (the writer clears h first and writes it last). */
    volatile struct { int16_t x, z; } *e = (void *)&hcache[i];
    volatile uint8_t *eh = &hcache_h[i];
    uint8_t h1 = *eh;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    bool same = e->x == (int16_t)x && e->z == (int16_t)z;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    if (same && h1 != 0xff && *eh == h1) return h1;
    uint8_t h = (uint8_t)height_at(x, z);
    if (!PUB_JOB) return h;
    *eh = 0xff;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    e->x = (int16_t)x; e->z = (int16_t)z;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    *eh = h;
    return h;
}

void climate_hgt_prime(int x, int z, int h)      /* the far view made this ground height already: the climates that read it (compute: the cell, the ground upwind) need not make it again */
{
    if (hc_seed != wseed) { memset(hcache, 0xff, sizeof hcache); memset(hcache_h, 0xff, sizeof hcache_h); hc_seed = wseed; }
    unsigned i = (unsigned)(x * 7 + z * 13) & (HC - 1);
    if (!PUB_JOB || h < 0 || h > 254) return;
    hcache_h[i] = 0xff;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    hcache[i].x = (int16_t)x; hcache[i].z = (int16_t)z;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    hcache_h[i] = (uint8_t)h;
}

static clim_t compute(int x, int z)
{
    int side, side0, h = hgt(x, z), hs = h > SEA ? h : SEA, lat = lat_of(z, &side);
    int t = 40 + (int)(190 * fcos((float)lat * (PI_F / 2) / 255)) + (vnoise2(x, z, 8, 17) - 128) / 2 - LAPSE * (hs - SEA);
    int dz = hgt(x, z + 3) - hgt(x, z - 3);
    int asp = dz * to_equator(z) * 3;
    t += asp < -15 ? -15 : asp > 15 ? 15 : asp;
    int cont = vnoise2(x, z, 7, 11);
    int m = 128 + band_m(lat) + (vnoise2(x, z, 8, 19) - 128) * 3 / 4 + (128 - cont) / 3;
    int w = -climate_wind(z), ridge = 0;      /* upwind: where the wind comes from */
    static const int8_t far[4] = {16, 32, 48, 72};
    for (int i = 0; i < 4; i++) { int u = hgt(x + w * far[i], z); if (u > ridge) ridge = u; }
    int shadow = ridge - hs - 3;
    if (shadow > 0) m -= shadow * 4 > 120 ? 120 : shadow * 4;
    int climb = h - hgt(x + w * 16, z);   /* the near side of a range: the rain falls here */
    if (climb > 0) m += climb * 2 > 40 ? 40 : climb * 2;
    /* the seasons' swing, Earth's: half the year's range of the zonal mean is about 1 C at an equator, 3.5 at 20
       degrees, 9 at 40, 15 at 60, 17 at 80 (10 + 170 sin^2 of the latitude); wider far from the sea (Dublin's +-5,
       inland Asia's +-18 at the same latitude); signed by hemisphere (the start's +) */
    float sl = fsin((float)lat * (PI_F / 2) / 255);
    int a = (int)((10 + 170 * sl * sl) * (96 + cont) / 224);
    lat_of(0, &side0);
    return (clim_t){(int16_t)t, (int16_t)m, (int16_t)(side == side0 ? a : -a)};
}

static clim_t base_at(int x, int z)          /* the land's own climate, as the world was made */
{
    unsigned i = (unsigned)(x * 31 + z * 17) & (CC - 1);
    if (cc_seed != wseed) { memset(cache, 0, sizeof cache); cache[0].x = 1; cc_seed = wseed; }   /* (none is 0,0 but slot 0's) */
    volatile int16_t *ex = &cache[i].x;
    if (*ex == (int16_t)x && cache[i].z == (int16_t)z) {
        clim_t c = cache[i].c;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (*ex == (int16_t)x && cache[i].z == (int16_t)z) return c;
    }
    clim_t c = compute(x, z);
    if (!PUB_JOB) return c;
    *ex = INT16_MIN;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    cache[i].z = (int16_t)z; cache[i].c = c;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    *ex = (int16_t)x;
    return c;
}

/* ---------- the ages: a long swing of warmth and rain ----------
 * Real climates swing over thousands of years (the ice ages; a green Sahara 11-5 thousand years ago, wet with the
 * monsoon; a Little Ice Age). Here one swing is AGE_D game days (80 world years, about 500 hours of play): warm and
 * wet first, then cold and dry, then back. The zones' edges, the snow and tree lines and the deserts' rims move with
 * it; ice caps spread on the cold heights and frost breaks steep high faces into scree (world.c). What the land was
 * made with (ruins' stone, a wonder's place, the start) keeps the made climate (climate_zone0). */
static int age_day = -1, age_v;             /* the age, worked out once a day */
static int age_on(int d) { return d ? (int)(256 * fsin((float)(d % AGE_D) * (2 * PI_F / AGE_D))) : 0; }

typedef struct { uint8_t kx, kz, c, vd, g; } ptile_t;   /* plant_class's tiles: c the class | warmth << 2, 0x80 once worked out; vd, g plant_shape's (g: plants | soil << 4) */
static ptile_t ptile[49];
static int pt_xs[NCORES] = {[0 ... NCORES - 1] = INT32_MIN}, pt_zs[NCORES];   /* the last tile asked for, a core's own (the two drawing cores share ptile) */
static const ptile_t *pt_ts[NCORES];
static ptile_t pt_mine[NCORES];                        /* a tile a core worked out for itself while both run */
#define pt_x pt_xs[CORE]
#define pt_z pt_zs[CORE]
#define pt_t pt_ts[CORE]
static void ptile_clear(void) { memset(ptile, 0, sizeof ptile); for (int i = 0; i < NCORES; i++) pt_xs[i] = INT32_MIN; }

int climate_age(void)
{
    int d = nature_day();
    if (d != age_day) { int v = age_on(d); age_day = d; if (v != age_v) ptile_clear(); age_v = v; }
    return age_v;
}

clim_t climate_at(int x, int z)
{
    clim_t c = base_at(x, z);
    int g = climate_age();
    c.t = (int16_t)(c.t + AGE_T * g / 256); c.m = (int16_t)(c.m + AGE_M * g / 256);
    return c;
}

static int zone_of(clim_t c)
{
    if (c.t > T_DESERT && c.m < M_DESERT) return Z_DESERT;
    if (c.t < T_COLD) return Z_COLD;
    return c.m > M_WET ? Z_WET : Z_PLAIN;
}
int climate_zone(int x, int z) { return zone_of(climate_at(x, z)); }
int climate_zone0(int x, int z) { return zone_of(base_at(x, z)); }

/* An ice cap's thickness here (0-3 blocks): where the year's mean, in this age, is colder than T_ICE. */
int ice_at(int x, int z)
{
    int g = climate_age(), t = climate_at(x, z).t - (g < 0 ? ICE_FEED * -g / 256 : 0);
    return t >= T_ICE ? 0 : t <= T_ICE - 3 * ICE_STEP ? 3 : 1 + (T_ICE - 1 - t) / ICE_STEP;
}

/* A zone's edge on the ground is not a line but a belt (the Sahel is hundreds of km of grass thinning into sand, a
   snow line is patches by hollow and shade): near an edge the warmth and rain are moved by patches 8 blocks across
   and a grain a column, up to EDGE_J, so the next zone's ground comes in patches, the more the further over the line. */
#define EDGE_J 24
static int edge_j(int x, int z) { return (vnoise2(x, z, 3, 91) - 128) / 8 + (int)(hash4(x, 0, z, 92) & 15) - 8; }   /* -24..22 */
bool desert_at(int x, int z)
{
    clim_t c = climate_at(x, z);
    int dt = c.t - T_DESERT, dm = M_DESERT - c.m;   /* > 0 both: desert by the climate alone */
    if ((dt > EDGE_J && dm > EDGE_J) || dt < -EDGE_J || dm < -EDGE_J) return dt > 0 && dm > 0;   /* far from the edge */
    int j = edge_j(x, z);
    return dt + j > 0 && dm + j > 0;
}
bool cold_at(int x, int z) { return climate_zone(x, z) == Z_COLD; }
bool wet_at(int x, int z) { return climate_zone(x, z) == Z_WET; }

/* Trees follow the rain (none below a moisture, about two in three cells in a wet forest) and stop at the
   tree line (cold); the cold keeps half. */
int tree_share(int x, int z)
{
    clim_t c = climate_at(x, z);
    if (c.t < T_TREES || (c.t > T_DESERT && c.m < M_DESERT)) return 0;
    int s = (c.m - 40) * 64 / 130;
    if (s <= 0) return 0;
    if (s > 80) s = 80;
    return c.t < T_COLD ? s / 2 : s;
}


/* ---------- the land in time: the real year on it ----------
 * The zone moves only with the ages; the cover moves too, by the real date (the game's seasons setting: the start's hemisphere
 * is the player's, the far side of an equator has the other season): the snow line comes down in winter and
 * goes up in summer, flowers come with the warmth and the rain, a desert blooms in a wet year (a slow cycle
 * like El Nino's). Cover is a pure function of the column and the day, applied when a column is made, never
 * where the player changed the ground. No clock or seasons off: the year's mean. */
#define ENSO      ENSO_D

static uint32_t made_sig, made_seed;        /* the cover the loaded columns were made with, and in which world */
static int      redo_z = -1, redo_x;
#define REDO_COLS 1                        /* columns a frame when the season's cover is made again (a pass is 2304 frames, 77 s: on the board the frame is bound by the screen link and has 2.5 ms of room, and a column costs 0.5 ms of update) */
static int      felt = -1;                  /* the zone, snow and season the player last walked in (the trail's) */                /* the window made again, a few rows a frame (-1: not) */

int climate_season(void)
{
    if (S.seasons == SEASONS_OFF || !in_world) return 0;
    return (int)(256 * fcos((world_year() - WARMEST) * (2 * PI_F / YEAR_D)));
}

static int wet_on(int d) { return (int)(256 * fsin((float)(((uint32_t)d + (wseed & 255)) % ENSO) * (2 * PI_F / ENSO))); }

int climate_wetyear(void) { return in_world ? wet_on(nature_day()) : 0; }

int nature_day(void) { return in_world ? (int)M.day + M.aged * YEAR_D : 0; }   /* whole years: the seasons stay where play left them */

/* The sea's edge by the year: over the lowest shore in a wet year's spring (the rains and the melt), off the shallowest
   floor in a dry year's summer and autumn. */
int climate_shore_year(void)
{
    int w = climate_wetyear(), s = season_now();
    if (!in_world || S.seasons == SEASONS_OFF) return 0;
    return w > SHORE_TH && s == SPRING ? 1 : w < -SHORE_TH && (s == SUMMER || s == AUTUMN) ? -1 : 0;
}

/* The tide (WORLD.md rule 13): the moon pulls the sea up twice a day, high when it stands over or under you (it
   crosses the sky at noon at new moon, an hour later each 1/30 of the month). A block is a metre and the real range
   1-3 m, so only the spring tides near new and full moon move the edge a block; a neap tide's half range does not. */
int climate_tide(void)
{
    if (!in_world) return 0;
    int f = moon_phase(), p = ((int)((uint64_t)M.tod * 1024 / LK_DAY_LEN) - 512 - f) * 2 & 1023;
    if (!(f < 128 || f > 896 || (f > 384 && f < 640))) return 0;
    return p < 171 || p > 853 ? 1 : p > 341 && p < 683 ? -1 : 0;
}

int climate_shore(void)
{
    int s = climate_shore_year() + climate_tide();
    return s > 1 ? 1 : s < -1 ? -1 : s;
}

/* A river by the past days' rain (rule 10): its reach (64 blocks) rises over its low banks after wet days and falls
   off its shallow bed in a dry spell, as real rivers' stage follows the rain of their catchment. */
int climate_river(int x, int z)
{
    int s = climate_soil(x & ~63, z & ~63);
    return s >= RIVER_HIGH ? 1 : s <= -RIVER_HIGH ? -1 : 0;
}

/* A spring (rule 12): ground water comes out where a hill's slope falls 2 or more beside it, on moist land (the
   year's mean), one place in 64 such; a dry year's ground water sinks under them. */
bool spring_at(int x, int z, int h, int wetyear)
{
    if (wetyear < -SHORE_TH || hash4(x, 2, z, 72) % 64 || climate_at(x, z).m < 110) return false;
    static const int8_t d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int k = 0; k < 4; k++) if (height_at(x + d[k][0], z + d[k][1]) <= h - 2) return true;
    return false;
}

int climate_temp_now(int x, int z) { clim_t c = climate_at(x, z); return c.t + c.a * climate_season() / 256; }
bool climate_warming(int x, int z)
{
    if (S.seasons == SEASONS_OFF || !in_world) return false;
    return climate_at(x, z).a * fsin((world_year() - WARMEST) * (2 * PI_F / YEAR_D)) < 0;   /* the swing's slope: -a sin */
}

/* The season a place shows (its grass and leaves): its own warmth now, not the calendar, by the thermal seasons weather
   services count (SMHI): winter under 0 C, summer from 10 C, and between them spring while the year warms the place and
   autumn while it cools it. So a warm land stays green through the calendar's autumn and winter, a cold or high one is
   in winter while the calendar says autumn, one whose summer never reaches 10 C goes from spring to autumn, and the far
   side of an equator has the other season (its swing's sign). It reads the land's warmth, not the column's: the
   temperature on a 64-block grid blended between its corners, so a knoll (0.6 C a block up) or a slope facing the
   pole (1.5 C) under your feet does not turn the whole view; the season moves only as you walk into a warmer or colder
   land (build/seasons: a walk never turns it and back within 32 blocks). The line is crossed only 1.5 C past it (no
   flicker on it). Seasons off: always summer. */
#define SG_SH   6                           /* the land's warmth: a grid of 64 blocks */
#define SG      (1 << SG_SH)
#define SG_HYST (DEG * 3 / 2)               /* the line crossed only a degree and a half past it */
/* A corner's warmth: its climate now, with its height the land's round it (the mean of 5 points 16 apart), not its own
   column's (a corner on a knoll or in a hollow would pull 32 blocks round it a few degrees). */
static int land_temp(int x, int z, int k, int *a)
{
    clim_t c = climate_at(x, z);
    int h0 = hgt(x, z), m = 0;
    static const int8_t o[5][2] = {{0, 0}, {32, 0}, {-32, 0}, {0, 32}, {0, -32}};
    for (int i = 0; i < 5; i++) { int h = hgt(x + o[i][0], z + o[i][1]); m += h > SEA ? h : SEA; }
    *a = c.a;
    return c.t + c.a * k / 256 + LAPSE * ((h0 > SEA ? h0 : SEA) - m / 5);
}
/* The land's warmth now and its year's swing, both blended between the corners (the swing's sign is its hemisphere's,
   so the season's direction is the blended warmth's own, even in a square across an equator). */
static int land_now(int x, int z, int *swing)
{
    int gx = x >> SG_SH, gz = z >> SG_SH,   /* (an arithmetic shift: the floor) */
        fx = x - gx * SG, fz = z - gz * SG, k = climate_season(), v[4], a[4];
    for (int i = 0; i < 4; i++) v[i] = land_temp((gx + (i & 1)) * SG, (gz + (i >> 1)) * SG, k, &a[i]);
#define BLEND(q) (((q[0] * (SG - fx) + q[1] * fx) * (SG - fz) + (q[2] * (SG - fx) + q[3] * fx) * fz) / (SG * SG))
    *swing = BLEND(a);
    return BLEND(v);
#undef BLEND
}
int season_temp(int x, int z) { int a; return land_now(x, z, &a); }
static int thermal(int t, bool cool) { return t < T_FREEZE ? WINTER : t >= T_FREEZE + 10 * DEG ? SUMMER : cool ? AUTUMN : SPRING; }

int season_at(int x, int z, int was)
{
    if (S.seasons == SEASONS_OFF || !in_world) return season_now();
    int a, t = land_now(x, z, &a);
    bool cool = (float)a * fsin((world_year() - WARMEST) * (2 * PI_F / YEAR_D)) > 0;   /* (t's slope: -a sin) */
    int s = thermal(t, cool);
    return was >= 0 && s != was && (thermal(t - SG_HYST, cool) != s || thermal(t + SG_HYST, cool) != s) ? was : s;
}

bool snow_at(int x, int z)
{
    int d = T_COLD - climate_temp_now(x, z);
    return d > EDGE_J / 2 || (d >= -EDGE_J / 2 && d + edge_j(x, z) / 2 > 0);   /* its line in patches, as the desert's */
}

/* ---------- fire: dry land burns, and comes back ----------
 * One 64x64 patch, one chance a world year, late in its summer: by the land's fuel and dryness (the fire-return
 * intervals of real lands: a dry grassland every few years, a wet forest once in a century or more, the tundra seldom,
 * a desert never: nothing to burn), twice as likely in a dry year, half in a wet one; never on a town's land. A fire
 * burns a ragged round of 18-31 blocks: its trees stand dead and fall, the ground lies black (bare dirt) for 3 days,
 * then flowers come thick till the next summer's end (fireweed), and a new wood comes up all at once, of one age. */
#define FIRE_P    64                        /* a patch's side */
#define FIRE_BACK 7                         /* world years looked back: what burnt longer ago has grown over */
#define BURN_BARE 3                         /* days black */
#define BURN_BLOOM 40                       /* days of the flowers that follow */
typedef struct { int16_t cx, cz, r; uint16_t d; } burn_t;   /* a burn's middle, its radius, the nature day it burnt */
#define FC 4
static struct { int px, pz, day; uint32_t seed; uint8_t n; burn_t b[FIRE_BACK]; } fcache[FC];

/* of 1024, a patch's chance a world year (its middle's land), by the climate of that day: a fire once burnt stays
   burnt as the ages move the land's odds */
static int odds_on(int x, int z, int day)
{
    clim_t c = base_at(x, z);
    int g = age_on(day);
    c.t = (int16_t)(c.t + AGE_T * g / 256); c.m = (int16_t)(c.m + AGE_M * g / 256);
    if (height_at(x, z) <= SEA || c.t < T_TREES || (c.t > T_DESERT && c.m < M_DESERT)) return 0;
    if (c.t < T_COLD) return 12;                           /* boreal and alpine: about once in 80 years */
    if (c.m > M_WET) return 8;                             /* a wet forest: once in a century or more */
    int p = 420 - (c.m - M_DESERT) * 380 / (M_WET - M_DESERT);   /* a dry grassland every 2-3 years, a wet one every 10 */
    return p < 30 ? 30 : p > 420 ? 420 : p;
}
int fire_odds(int x, int z) { return odds_on(x, z, nature_day()); }

static int wday0(void) { int s0 = M.start ? M.start - 1 : M.season ? M.season - 1 : SUMMER; return s0 * SEASON_D - 1; }   /* the world's day number, less the nature day */

static int burns_of(int px, int pz, burn_t *b)
{
    int d = nature_day(), w = d + wday0(), y0 = w / YEAR_D, n = 0;
    int mx = px * FIRE_P + FIRE_P / 2, mz = pz * FIRE_P + FIRE_P / 2;
    for (int y = y0; y > y0 - FIRE_BACK && y >= 0; y--) {
        uint32_t r = hash4(px, y, pz, 71);
        int fd = y * YEAR_D + 12 + (int)((r >> 10) % 8) - wday0();   /* late summer: the dry end of it */
        if (fd > d || fd < 1) continue;
        int o = odds_on(mx, mz, fd), wy = wet_on(fd);
        if (wy < -128) o *= 2; else if (wy > 128) o /= 2;
        if ((int)(r % 1024) >= o) continue;
        b[n++] = (burn_t){(int16_t)(mx + (int)((r >> 13) % 13) - 6), (int16_t)(mz + (int)((r >> 17) % 13) - 6), (int16_t)(18 + (int)((r >> 21) % 14)), (uint16_t)fd};
    }
    return n;
}

int fire_since(int x, int z)
{
    if (!in_world) return -1;
    int px = x >> 6, pz = z >> 6, d = nature_day();          /* (FIRE_P 64: a floor)*/
    unsigned i = (unsigned)(px * 7 + pz * 3) & (FC - 1);
    burn_t mine[FIRE_BACK];                                /* (while both cores run the cache is read only: a miss is worked out here) */
    const burn_t *bs = fcache[i].b;
    int n = fcache[i].n;
    if (fcache[i].px != px || fcache[i].pz != pz || fcache[i].day != d || fcache[i].seed != wseed) {
        if (PUB_ALL) {
            fcache[i].px = px; fcache[i].pz = pz; fcache[i].day = d; fcache[i].seed = wseed;
            n = fcache[i].n = (uint8_t)burns_of(px, pz, fcache[i].b);
        } else { n = burns_of(px, pz, mine); bs = mine; }
    }
    for (int k = 0; k < n; k++) {                          /* the latest first */
        const burn_t *b = &bs[k];
        int dx = x - b->cx, dz = z - b->cz, r = b->r + (vnoise2(x, z, 3, 72) - 128) / 20;   /* a ragged edge */
        if (dx * dx + dz * dz <= r * r) return desert_at(x, z) ? -1 : d - b->d;   /* (nothing to burn on a desert)*/
    }
    return -1;
}

/* The forest floor's mushrooms: of 128 shaded columns, by the cell's fungus (eco.c: 8 times more in a warm wet wood
   than a cold dry one, and more where the dead have rotted), three times as many in autumn, twice after rain, none in a
   dry spell or on frozen ground; as real fungi fruit when the soil is wet and the nights cool (most kinds in autumn). */
int fungi_fruit(int x, int z)
{
    clim_t k = climate_at(x, z);
    int so = climate_soil(x, z), f = (eco_rot(x, z) - 120) / 8;
    if (k.t + k.a * climate_season() / 256 < T_FREEZE || so <= -10 || f <= 0) return 0;
    return f * (season_now() == AUTUMN ? 3 : 1) * (so >= 10 ? 2 : 1);
}

/* A mushroom's kind (the flower id whose second picture it is, render_tex.c) in patches: mostly its wood's own, as
   kinds follow their trees (fly agaric under the cold's conifers and birches, chanterelles in a wet wood, boletes in
   the rest), a quarter white (field mushrooms, ink caps: everywhere). */
static int mushroom(int x, int z, uint32_t r)
{
    static const uint8_t own[4] = {FLOWER_B, FLOWER_B, FLOWER_R, FLOWER_Y};   /* TF_PLAIN, TF_DRY, TF_COLD, TF_WET */
    return (r >> 8) % 4 == 0 ? FLOWER_W : own[tree_form(x, z)];
}

/* How many of 128 columns a wild form stands on where its place has it (world.h plant_form), at the cell's own plants:
   grass and reeds in beds (a meadow's tufts, a shore's reed belt), ferns thick on a wet wood's floor and thinner on a
   dry one's, cushions spaced on the cold ground, cacti far apart; a forb's (flowers) by the rain and the warmth below. */
/* The place's lasting class for its plants, as climate_look's without the weather (the year's rain, the past days')
   and without its grain: the zone's own, in tiles of 8x8 blocks; a high ridge's cold (world.c gen_column) by the block.
   A tile's is worked out once while it is in view: 49 of them, 7 by 7, cover any 48-block window. */
static uint32_t pt_seed;
int place_warm(clim_t k) { int w = (k.t - T_COLD) * 15 / 130; return w < 0 ? 0 : w > 15 ? 15 : w; }   /* the land's warmth, 0 the coldest .. 15 */
int place_dry(clim_t k) { int d = (M_WET + 10 - k.m) * 15 / 100; return d < 0 ? 0 : d > 15 ? 15 : d; }  /* its dryness, 0 wet .. 15 desert */
static const ptile_t *ptile_at(int x, int z)            /* the tile of (x, z), worked out once while in view */
{
    int tx = x >> 3, tz = z >> 3;
    if (pt_seed != wseed) { ptile_clear(); pt_seed = wseed; }
    if (tx == pt_x && tz == pt_z) return pt_t;             /* (a ray's pixels meet the same plant over and over) */
    int sx = (int)((unsigned)(tx + 7 * 65536) % 7), sz = (int)((unsigned)(tz + 7 * 65536) % 7);
    uint8_t kx = (uint8_t)((tx - sx) / 7), kz = (uint8_t)((tz - sz) / 7);
    ptile_t *t = &ptile[sz * 7 + sx];
    if (!(t->c & 0x80) || t->kx != kx || t->kz != kz) {
        if (!PUB_ALL) t = &pt_mine[CORE];
        int cx = tx * 8 + 4, cz = tz * 8 + 4;
        clim_t k = climate_at(cx, cz);
        t->c = 0;                                           /* (the other core may read this tile: not done until all of it is written) */
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        t->kx = kx; t->kz = kz;
        int m = (k.m - 60) * 15 / 140, w = place_warm(k), d = place_dry(k);
        m = m < 0 ? 0 : m > 15 ? 15 : m;
        t->vd = (uint8_t)((m * 3 + w * 2) / 5 | d << 4);    /* vigour: the rain first, then the warmth (Moles et al. 2009); dryness */
        int nu = (eco_soil(cx, cz) - 176) >> 2;             /* its soil: the world's cells span 176 .. 239 */
        t->g = (uint8_t)(eco_plants(cx, cz) >> 4 | (nu < 0 ? 0 : nu > 15 ? 15 : nu) << 4);   /* the cell's plants, 8 its own: grazed below; its soil */
        __atomic_thread_fence(__ATOMIC_RELEASE);
        t->c = (uint8_t)(0x80 | (k.t < T_COLD + 20 ? LOOK_COLD : k.m < M_DESERT + 30 ? LOOK_DRY : k.m > M_WET ? LOOK_LUSH : 0) | w << 2);   /* last: done */
    }
    pt_x = tx; pt_z = tz; pt_t = t;
    return t;
}

void climate_warm(int x, int z)                         /* the serial phase: the window's tiles and fire patches, so the two cores only read */
{
    (void)climate_at(x, z);
    for (int tx = (x - 24) >> 3; tx < ((x - 24) >> 3) + 7; tx++)
        for (int tz = (z - 24) >> 3; tz < ((z - 24) >> 3) + 7; tz++) (void)ptile_at(tx * 8, tz * 8);
    for (int dx = -24; dx <= 24; dx += 48)
        for (int dz = -24; dz <= 24; dz += 48) (void)fire_since(x + dx, z + dz);
}

int plant_class(int x, int y, int z)
{
    int c = ptile_at(x, z)->c & 3;
    return !c && y > SEA + 23 ? LOOK_COLD : c;
}

/* A wild plant's shape from its place (render_tex.c form_px draws it; world.h PS_*): its height, its spread, a form's
   own part, and its own dice. Height grows with the rain and the warmth (precipitation the best single predictor of
   plant height worldwide: Moles et al. 2009), less on the cold heights (Korner 2003: alpine plants stay short, in the
   ground's warmth), and less where grazed (short, prostrate plants win under grazing: Diaz et al. 2007); a little more
   by water. Leaves and fronds are bigger in the warm and the wet (Wright et al. 2017) and in the shade (thin, broad
   shade leaves: Poorter et al. 2009), small in the dry and the cold. Dry grass grows in bunches splayed from a narrow
   base, moist grass as an upright sward (bunchgrasses where it is droughty, sod grasses where moist); its seed heads
   stand from summer only where not grazed down (the grazers take the flowering stems). A cactus is thicker the drier
   its land and branches only where less dry (a lower surface to volume where drier: Felger and Lowe 1967 on the senita,
   Ezcurra et al. 2017 on the cardon); a cushion is a flat mat on the coldest ground. A herb's flower is bigger the
   bigger the herb (Corner's rules: bigger axes, bigger parts; Ackerly and Donoghue 1998). */
/* How cold a place is for its plants, 0 .. 15: by the land's warmth or its height, the colder (the bumblebees' and the
   flies' heights for the flowers, the red leaves'). */
static int place_cold(int w, int alt)
{
    int qw = (5 - w) * 3, qa = (alt - 14) * 15 / 24, q = qw > qa ? qw : qa;
    return q < 0 ? 0 : q > 15 ? 15 : q;
}

/* A wild plant's leaf colour (render_tex.c plant_tones: PT_*) from its place, each plant its own by its dice u, so a
   meadow is not one colour but its share of each shifts with the place, as real stands do:
   - in shade, a deeper bluer green: shade leaves hold more chlorophyll to carotenoid (5.0-5.7 against 4.4-4.7 in sun
     leaves) and more of chlorophyll b (Lichtenthaler et al. 2007, 2013), more of their nitrogen in it (Evans 1989);
   - in the cold and on the heights, red: anthocyanin comes with cold and bright light (Chalker-Scott 1999), most at
     snowmelt in spring and again with the autumn frosts (arctic evergreens), red leaves the more where it is colder
     and brighter (Renner and Zohner 2019 over 711 species);
   - in the dry, blue-grey: a waxy bloom that turns back the light where it is dry and sunny (Agrawal et al. 2009 on
     the milkweeds, glaucous lost again in the wetter and shadier places; Mohammadian et al. 2007), a cactus the most;
     a dry land's grass cured to straw in summer (summer dormancy: Volaire and Norton 2006);
   - on poor soil, yellow-green: leaves pale as their nitrogen falls (chlorosis: leaf chlorophyll follows leaf
     nitrogen, Evans 1989), the cell's nutrient (eco.c) low. */
int leaf_tone(int pf, int d, int w, int n, int sh, int alt, int u)
{
    if (pf == PF_MUSH) return PT_BASE;
    int s = season_now(), q = place_cold(w, alt);
    int p[4] = {sh ? 150 + 25 * (sh < 4 ? sh : 4) : 0,                                      /* PT_SHADE */
                n < 10 ? (10 - n) * 28 : 0,                                                  /* PT_POOR: the world's poorest fifth */
                q * 12 + (q > 4 && (s == SPRING || s == AUTUMN)) * 48,                       /* PT_COLD */
                d > 7 ? (d - 7) * 26 + (pf == PF_SUCC) * 40 : 0};                            /* PT_DRY */
    static const uint8_t tone[4] = {PT_SHADE, PT_POOR, PT_COLD, PT_DRY};
    int left = 256;
    for (int i = 0; i < 4; i++) {                          /* in turn: of what the ones before left */
        int a = left * (p[i] > 232 ? 232 : p[i]) >> 8;
        if (u < a) return tone[i];
        u -= a; left -= a;
    }
    return PT_BASE;
}

/* A land's flower colours, of 256 each (red and pink, yellow, blue and violet, white), by who pollinates there. Across
   the world's floras the shares change little: white 26%, yellow 31%, red 15%, blue to purple 19%, green 7% (Weevers
   1952 over 18,000 species), here green counted with white. Bumblebees, which choose blue and violet, lead the cool
   meadows and the mountains (the mountain floras the one exception with more blue: Weevers; blue-purple flowers follow
   the bumblebee species in the Arctic; the Alps' bumblebees visit blue: Frontiers 2021); higher still, on the coldest
   ground, flies lead and white and yellow with them, blue less (Arnold et al. 2009 in Norway; Japan's and New Zealand's
   alpine floras, Annals of Botany 2019; short-wavelength flowers fewer up the Rockies: Gray et al. 2018). Where it is
   dry the flowers are more chromatic, less white (Dalrymple et al. 2020 over 339 species; eucalypts the same), and the
   bees, most in the dry lands, take yellow and blue. In the warm and wet, white leads (two thirds of Amazon trees'
   flowers: moths, bats, generalists) and the birds' red a little more (bird flowers 3-5% of warm floras, none in
   Europe's: Current Biology 2022). */
void petal_shares(int w, int d, int alt, int s[4])
{
    int q = place_cold(w, alt), bb = q <= 8 ? q : 16 - q, fl = q > 8 ? q - 8 : 0;   /* the bumblebees' hump; the flies' cold */
    int dd = d > 9 ? (d - 9 > 6 ? 6 : d - 9) : 0, ww = w > 10 ? (w - 10 > 5 ? 5 : w - 10) * (d < 6 ? 6 - d : 0) / 6 : 0;
    int c[4] = {38 - fl * 3 + dd + ww * 3, 79 - bb * 2 + fl * 3 + dd * 4, 49 + bb * 4 - fl * 3 + dd * 3 - ww * 2, 90 - bb * 2 + fl * 5 - dd * 8 + ww * 8};
    int sum = c[0] + c[1] + c[2] + c[3];
    for (int i = 0; i < 4; i++) s[i] = c[i] * 256 / sum;
}

void place_petals(int x, int z, int alt, int s[4]) { clim_t k = climate_at(x, z); petal_shares(place_warm(k), place_dry(k), alt, s); }

/* The flower block (its petal colour) at (x, z) on ground h: in patches of one colour, a fifth of the plants each its
   own, both drawn from the land's shares. */
static int flower_colour(int x, int z, int h, clim_t k, uint32_t r)
{
    int s[4], nz = vnoise2(x, z, 4, 16);
    petal_shares(place_warm(k), place_dry(k), h + 1 - SEA, s);
    uint32_t u = (r >> 8) % 5 == 0 ? r >> 13 : hash4((x + (nz >> 5)) >> 2, 3, (z + (nz >> 2 & 7)) >> 2, 61);   /* a patch's, its edges wavy */
    int c = 0, a = (int)(u & 255);
    while (c < 3 && a >= s[c]) a -= s[c++];
    return FLOWER_R + c;
}

uint32_t plant_shape(int pf, int x, int y, int z)
{
    uint32_t r = hash4(x, y, z, 0x91a7);
    int v = 8, d = 6, g = 8, wet = 1, sh = 0, alt = y - SEA, w = 8, n = 8;
    if (in_window(x, z)) {
        const ptile_t *t = ptile_at(x, z);
        int c = col_of(x, z);
        v = t->vd & 15; d = t->vd >> 4; g = t->g & 15; w = t->c >> 2 & 15; n = t->g >> 4;
        wet = cwet[c >> 2] >> ((c & 3) << 1) & 3;
        sh = colh[c] > y ? colh[c] - y : 0;
    }
    int hs = 112 + v * 9 + (wet >= 2) * 16;                /* of 256 of the form's full height */
    if (alt > 12) hs -= (alt - 12) * 4;
    if (g < 8) hs = hs * (8 + g) / 16;                     /* half the plants: three quarters the height */
    else if (g > 10) hs += 16;
    hs += (int)(r & 31) - 16;                              /* each its own */
    if (hs < 96) hs = 96;                                  /* (a plant stays a plant on the crests of PLAN 19.9: 3 of 8 of its height at least; it was 64, which the old land's heights did not reach) */
    static const uint8_t full[PF_N] = {8, 8, 8, 8, 7, 4, 8};
    int H = (full[pf] * hs + 128) >> 8, W = 1, E = 0;
    switch (pf) {
    case PF_GRASS:
        W = v >= 10 ? 3 : v >= 5 ? 2 : 1;                   /* more blades where it grows well */
        E = (d >= 8) | (g >= 6 && H >= 4) << 1;             /* splayed in a bunch; seed heads */
        break;
    case PF_REED: if (H < 5) H = 5; W = v >= 9 ? 2 : 1; break;
    case PF_FERN:
        W = 1 + (v >= 9) + (sh >= 4) + (wet >= 2);         /* the fronds' reach */
        if (W > 3) W = 3;
        E = (int)(r >> 8 & 1);                             /* a frond up the middle */
        break;
    case PF_CUSHION: {                                     /* a dome grown out year by year: its age its size */
        int a = (int)(r >> 10 & 3);
        W = 1 + (a + 1) / 2; H = 2 + (a >= 2) + (v >= 6);
        if (alt > 32 || v < 2) { H = 2 - (a == 0); W = 3; } /* the windswept heights: flat mats */
        else if (alt > 20 && H > 2) H--;                    /* (lower domes up the slope) */
        E = (int)(r >> 8 & 3);
        break;
    }
    case PF_SUCC:
        W = d >= 13 ? 3 : d >= 10 ? 2 : 1;                  /* thicker where drier */
        if (W == 3 && H > 5) H = 5;                         /* a barrel */
        E = W == 1 && H >= 6 ? 1 + (int)(r >> 8 & 1) : 0;   /* arms where less dry */
        break;
    case PF_FORB:
        W = v >= 11 || (sh && v >= 6) ? 3 : v >= 5 ? 2 : 1; /* the leaves' length */
        E = H >= 7 ? 2 : H >= 5;                            /* the flower's size, by the herb's */
        break;
    }
    if (H < 1) H = 1;
    if (H > 8) H = 8;
    return (uint32_t)H | (uint32_t)W << PS_W | (uint32_t)E << PS_E | (r >> 12 & 0xFF) << PS_R | (uint32_t)leaf_tone(pf, d, w, n, sh, alt, (int)(r >> 24)) << PS_T;
}

int form_cover(int pf, int me, int look)
{
    switch (pf) {
    case PF_GRASS:   { int g = 24 + (me - 60) / 8; return g < 10 ? 10 : g > 48 ? 48 : g; }
    case PF_REED:    return 56;
    case PF_FERN:    return look == LOOK_LUSH ? 44 : 22;
    case PF_CUSHION: return 20;
    case PF_SUCC:    return 8;
    default:         return 0;
    }
}
bool forms_grow = true;                                    /* (a test's switch: false, only the flowers as before) */
/* The cell's plants (eco_plants: 16 codes a doubling, 0 half, 128 its own, 256 twice) as a share of 128: what a form's
   cover is multiplied by (half the plants, half the tufts) */
int plants_share(int p) { return p <= 128 ? 64 + p / 2 : p; }

/* gen_column's cover on its top (h): flowers, the wild forms (world.h plant_form), young trees, bare ground, a desert's
   bloom, the cell's plants (eco.c): grazed down, the open ground goes bare in patches and grows less; left to grow, more
   plants and young trees. A wild form is a flower block whose place draws it as its form: one rule, here and in render.c. */
void cover_column(int x, int z, int h, uint8_t *c)
{
    if (h <= SEA || h + 1 >= BUILD_TOP || c[h + 1] != AIR) return;
    int top = c[h];
    if (top != GRASS && top != SAND) return;
    const edit_t *e = edit_find(x, h, z);
    if (e || edits_touched_ovf(x, z)) return;            /* dug or built over: none (a big region's plain changes are on the flash only: the column's mark says it) */
    clim_t k = climate_at(x, z);
    int te = k.t + k.a * climate_season() / 256, me = k.m + 24 * climate_wetyear() / 256;
    uint32_t r = hash4(x, 1, z, 17);
    int colour = flower_colour(x, z, h, k, r);          /* the land's pollinators' colours, in patches */
    bool covered = false;                                /* anything over it (render.c: the column's top above it) */
    for (int y = h + 2; y < WH && !covered; y++) covered = (code_flags(c[y]) & F_OPAQUE) != 0;
    int cls = plant_class(x, h + 1, z), pf = plant_form_of(gen_look, cls, gen_wet, covered, top == SAND, x, z);
    if (top == SAND) {                                   /* a desert's cacti and its reeds by water; it blooms after a wet year's rain, in the warm */
        if (h <= SEA + 1) return;
        if (forms_grow && pf != PF_FORB) { if ((int)(r % 128) < form_cover(pf, me, cls)) c[h + 1] = (uint8_t)colour; return; }
        if (climate_wetyear() > 0 && me > M_DESERT - 12 && te > T_DESERT && (int)(r % 128) < (me - (M_DESERT - 12)) / 2) c[h + 1] = (uint8_t)colour;
        return;
    }
    int fs = fire_since(x, z);
    if (fs >= 0 && fs < BURN_BARE) gen_look |= LOOK_BURNT; /* black: ash */
    if (fs >= 0 && fs < BURN_BARE) { c[h] = DIRT; return; }   /* a fire's: black */
    int shade = 0, wood = 0;
    for (int y = h + 2; y < h + 12 && y < BUILD_TOP; y++) { shade += (c[y] & BM) == LEAVES; wood |= (c[y] & BM) != AIR && (c[y] & BM) != LEAVES; }   /* a crown overhead */
    int p = eco_plants(x, z);                            /* 128 its climate's own; 0 half the plants, 256 twice */
    if (shade) {                                         /* its shade: the grass thins (a quarter bare, half under a thick crown), no flowers, no young trees; mushrooms, ferns */
        if (!wood && (int)((r >> 24) % 128) < fungi_fruit(x, z)) { c[h + 1] = (uint8_t)mushroom(x, z, r); gen_look |= LOOK_DEAD; return; }   /* (a flower over a column marked dead: a mushroom, world.h) */
        if ((int)((r >> 20) % 4) < 1 + (shade > 2)) { c[h] = DIRT; return; }
        if (forms_grow && covered && pf != PF_MUSH && (int)(r % 128) < form_cover(pf, me, cls) * plants_share(p) / 128) c[h + 1] = (uint8_t)colour;
        return;
    }
    if (scrub_grows) {                                   /* thorn scrub: a bush, or a young tree inside one */
        int s = scrub_at(x, z, p);
        if (s == 3) { c[h + 1] = SAPLING; return; }
        if (s && h + 2 < BUILD_TOP) { c[h + 1] = LEAVES; if (s == 2) c[h + 2] = LEAVES; return; }
    }
    if (p < 96 && (int)((r >> 24) % 128) < (96 - p) / 3) { c[h] = DIRT; return; }   /* grazed bare: a quarter of the ground at half the plants */
    if (forms_grow && pf != PF_FORB && pf != PF_MUSH) {  /* a perennial form: there the year round (winter shows it dry) */
        if ((int)(r % 128) < form_cover(pf, me, cls) * plants_share(p) / 128) { c[h + 1] = (uint8_t)colour; return; }
    } else {
        if (te < T_GROW) return;                         /* too cold to grow (the cold months): no flowers */
        int f = (me - 60) / 12 + (te - T_GROW) / 16 + (fs >= 0 && fs < BURN_BLOOM) * 40 * (BURN_BLOOM - fs) / BURN_BLOOM;   /* of 128: by the rain and the warmth, thick after a fire, thinning as the land fills */
        if (forms_grow) f *= 2;                          /* the herbs fill the half of the open ground the grass leaves them: the land's flowers as many */
        if ((int)(r % 128) < f * p / 128) { c[h + 1] = (uint8_t)colour; return; }   /* and by the cell's plants */
    }
    if (te < T_GROW) return;
    if (me > M_WET && (int)((r >> 12) % 256) < 3 * p / 128) c[h + 1] = SAPLING;   /* young trees: the forest's edge */
}

/* Thorn scrub, as grazing makes it (ALIVE.md step 6): grazers keep the open ground a lawn, but thorny bushes they leave
   alone stand in islands, and young trees come up only inside them, safe from the grazers, until they shade the scrub
   out (the shifting mosaic of a grazed wood: Olff et al. 1999, Vera 2000). Left ungrazed the scrub spreads to cover half
   the open ground and more (40-80% after the herds leave, Berberis in high grasslands); grazing cuts its spread about 4
   times (3% a year against 12%). So an island of 2.5 to 4 blocks round, one an 8x8 square at most, is there on a share
   of the squares that grows with the cell's plants: 1 in 10 at half the plants (about 5% of the ground), 3 in 10 at its
   own (15%), every one at twice (half). A pure function of the place and the cell: the islands grow as the grazers go. */
bool scrub_grows = true;
int scrub_at(int x, int z, int p)
{
    int gx = x >> 3, gz = z >> 3;
    uint32_t h = hash4(gx, 0x5c, gz, 0x5c27);
    int q = p <= 128 ? 26 + 51 * (p < 0 ? 0 : p) / 128 : 77 + 179 * (p > 256 ? 128 : p - 128) / 128;   /* of 256 squares */
    if ((int)(h & 255) >= q) return 0;
    float r = 2.5f + (float)(h >> 8 & 3) * 0.5f, span = 8.0f - 2.0f * r;
    float cx = (float)(gx * 8) + r + span * (float)(h >> 10 & 15) / 15, cz = (float)(gz * 8) + r + span * (float)(h >> 14 & 15) / 15;
    float dx = (float)x + 0.5f - cx, dz = (float)z + 0.5f - cz, d2 = dx * dx + dz * dz;
    uint32_t e = hash4(x, 0x5d, z, 0x5d31);
    float rr = r - 0.45f + (float)(e & 3) * 0.3f;          /* a ragged edge */
    if (d2 > rr * rr) return 0;
    if (d2 < (r - 1.0f) * (r - 1.0f) && (e >> 2 & 7) == 0) return 3;
    return d2 < (r - 1.5f) * (r - 1.5f) ? 2 : 1;
}

/* How the land's grass and leaves look (LOOK_*), as a place's climate colours them: dry land's grass cures gold (more
   in a dry year, and after a dry spell), the cold's is dark and blue, a wet land's deep green (and after rain); a grain
   a column, so an edge is a belt. */
int climate_look(int x, int z, int grain)
{
    clim_t k = climate_at(x, z);
    int g = grain ? (int)(hash4(x, 2, z, 29) & 31) - 16 : 0, m = k.m + 24 * climate_wetyear() / 256 + g + climate_soil(x, z);   /* and the past days' rain */
    return k.t + g < T_COLD + 20 ? LOOK_COLD : m < M_DESERT + 30 ? LOOK_DRY : m > M_WET ? LOOK_LUSH : 0;
}

/* A wild tree's form, by its place's climate (not the year's: a tree keeps its shape): the cold's conifer, dry land's
   flat crown, wet land's tall one, as boreal spruce, savanna acacia and a wet wood's tall broadleaves (TF_*). */
int tree_form(int x, int z)
{
    clim_t k = climate_at(x, z);
    return k.t < T_COLD + 20 ? TF_COLD : k.m < M_DESERT + 12 ? TF_DRY : k.m > M_WET ? TF_WET : TF_PLAIN;
}

tree_site_t tree_site(int x, int z)
{
    clim_t k = climate_at(x, z);
    return (tree_site_t){(uint8_t)tree_form(x, z), (uint8_t)tree_share(x, z), k.m, (int16_t)(k.t - T_TREES)};
}

/* ---------- weather: fronts that come and go on the wind ----------
 * Rain where a slow noise field (fronts about 128 blocks across) is high, more often where the land is wet, seldom
 * in a desert; the field drifts with the latitude's wind (a front crosses its own width in about an hour and a half of
 * a day), so weather is seen coming. Snow where it is cold now (by the season). The first day is always clear. */
#define FRONT_TH  180                       /* the field over this (less the land's wetness): rain */

static int drift_now(void) { return (int)M.day * 1024 + (int)((uint32_t)M.tod * 1024u / LK_DAY_LEN); }   /* blocks the fronts have moved */
static int front_raw(int ax, int az, int dm) { return vnoise2(ax, az, 7, 29) + (dm > 24 ? 24 : dm) - FRONT_TH; }   /* in the air's frame */

/* ---------- the soil's water: the past days' rain, against the place's own ----------
 * Real grass greens within days of rain and cures in a dry spell; a land's usual green is its climate's (climate_look),
 * so what moves it is the departure from its usual rain: the share of the past 3 days' hours it rained (8 a day) less
 * its usual share (48 times over 64 days). Rain is the fronts' own field at those times, so the soil follows the rain that
 * was seen fall; the first days (no fronts) count as usual. On a grid of SOIL_P blocks, blended between, worked out at
 * the day's start (the land's look is made again when the day turns). */
#define SOIL_P 32
#define SOIL_N 64
static struct { int16_t gx, gz; uint16_t day; int8_t v; } soil_c[SOIL_N];
static uint32_t soil_seed;
static int rain_share(int x, int z, int w, int dm, int d0, int step, int n, int *valid)   /* rained samples of n, back from d0 */
{
    int r = 0; *valid = 0;
    for (int k = 1; k <= n; k++) {
        int t = d0 - k * step;
        if (t < 2 * 1024) break;                            /* (the first day: clear) */
        (*valid)++;
        r += front_raw(x - w * t, z + t / 4, dm) * 8 > 96;
    }
    return r;
}
static int soil_node(int gx, int gz)
{
    unsigned i = (unsigned)(gx * 7 + gz * 13) & (SOIL_N - 1);
    if (soil_seed != wseed) { memset(soil_c, 0, sizeof soil_c); soil_c[0].gx = 1; soil_seed = wseed; }   /* (none is 0,0 at day 0 but slot 0's) */
    if (soil_c[i].gx != gx || soil_c[i].gz != gz || soil_c[i].day != M.day) {
        int x = gx * SOIL_P, z = gz * SOIL_P, w = climate_wind(z), dm = climate_at(x, z).m - 128, d0 = (int)M.day * 1024, vr, vn;
        int r = rain_share(x, z, w, dm, d0, 128, 24, &vr);                  /* 3 days, a sample every 3 hours */
        int u = rain_share(x, z, w, dm, 2 * 1024 + 49 * 1366, 1366, 48, &vn);  /* its usual: 48 times over 64 days (not a whole day apart), the same every day */
        int v = vr < 8 ? 0 : 2 * (r * 100 / vr - u * 100 / vn);           /* twice the points of rain's share above the usual: 15 points moves a look */
        soil_c[i].gx = (int16_t)gx; soil_c[i].gz = (int16_t)gz; soil_c[i].day = M.day;
        soil_c[i].v = (int8_t)(v < -SOIL_MAX ? -SOIL_MAX : v > SOIL_MAX ? SOIL_MAX : v);
    }
    return soil_c[i].v;
}
int soil_hold = SOIL_FREE;
int climate_soil(int x, int z)                              /* the soil's wetness against its usual: -SOIL_MAX dry .. SOIL_MAX soaked */
{
    if (soil_hold != SOIL_FREE) return soil_hold;
    if (!in_world || M.day < 3) return 0;
    int gx = x >= 0 ? x / SOIL_P : -((SOIL_P - 1 - x) / SOIL_P), gz = z >= 0 ? z / SOIL_P : -((SOIL_P - 1 - z) / SOIL_P);
    int fx = x - gx * SOIL_P, fz = z - gz * SOIL_P;
    int top = soil_node(gx, gz) * (SOIL_P - fx) + soil_node(gx + 1, gz) * fx, bot = soil_node(gx, gz + 1) * (SOIL_P - fx) + soil_node(gx + 1, gz + 1) * fx;
    return (top * (SOIL_P - fz) + bot * fz) / (SOIL_P * SOIL_P);
}

int climate_weather_at(int x, int z)
{
    if (M.day < 2 || !in_world) return 0;                 /* the first day: clear, for a first look round */
    int drift = drift_now();
    int dm = climate_at(x, z).m - 128;                     /* wet land: fronts form and hold; dry land: they break up */
    int raw = front_raw(x - climate_wind(z) * drift, z + drift / 4, dm);
    return raw <= 0 ? 0 : raw * 8 > 255 ? 255 : raw * 8;
}

static int16_t hold = -1, hold_snow = -1;         /* a test fixes the weather (-1: free) */

/* ---------- clouds: the weather's own field, seen ----------
 * Rain falls from a front's cloud, as real rain falls from nimbostratus: the cloud is the same field as the rain, there
 * wherever the field is within CL_EDGE of raining, so a front's cloud is wider than its rain, is seen coming over the
 * sky before the rain, and no rain falls from a clear sky (density CL_RAIN where it starts to rain, thicker inside).
 * Fair weather has cumulus, a finer field, more over wet land (evaporation feeds it), never as thick as a front's.
 * Kept as a map in the air's own frame (it drifts with the wind of the player's latitude), CLM x CLM cells of CLC
 * blocks round the player, made again when the player's air cell changes (a cell's drift: about 15 s). */
#define CL_EDGE 100
clouds_t clouds = {.ax0 = -(1 << 30)};
static int16_t cl_hold = -2;                               /* the weather a test held when the map was made */
static int8_t cl_hour = -1;                                /* and the half hour */

/* Its kind, as real skies have them, from the same fields, so they change as the weather and the day do:
 * a front's cloud comes as its rain does (a warm front's sequence): cirrus strands or cirrocumulus grains far ahead (a
 * day's drift), a cirrostratus veil (a halo round the sun or moon), an altostratus grey sheet, then nimbostratus over
 * the rain, or a cumulonimbus storm when the rain falls on warm land in the day's heat. Fair weather's cumulus grows
 * with the day's heat (thin at dawn, most mid-afternoon, few at night), flattens into stratocumulus at evening and in
 * the cold, and dawn over wet land has low stratus; altocumulus patches come and go on a field of their own. */
const ck_look_t ck_look[NCK] = {                           /* cover (d - d0) * ag / 64 up to amax; grey (d - e0) * mg / 64 in mlo..mhi */
    [CK_CLEAR] = {255, 0, 0, 0, 0, 0, 0},
    [CK_CI] = {0, 10, 12, 0, 0, 0, 0},   [CK_CC] = {0, 10, 14, 0, 0, 0, 0},   [CK_CS] = {0, 10, 12, 0, 0, 2, 2},
    [CK_AC] = {16, 18, 22, 0, 0, 5, 5},  [CK_AS] = {107, 18, 26, 100, 10, 6, 16}, [CK_NS] = {96, 16, 30, 80, 13, 14, 32},
    [CK_SC] = {50, 32, 26, 0, 0, 9, 9},  [CK_ST] = {30, 40, 27, 0, 0, 14, 14}, [CK_CU] = {96, 51, 30, 150, 12, 0, 10},
    [CK_CB] = {96, 16, 30, 60, 16, 18, 32},
};
#define CB_WARM (T_COLD + 70)                              /* a storm's rain: land this warm, in the day's heat */

int climate_day_heat(void)
{
    int t = (int)M.tod, set0 = night_start();
    if (t >= set0) return 0;
    int q = t * 256 / set0;
    return q < 166 ? q * 256 / 166 : (256 - q) * 256 / 90;
}

static uint8_t cloud_d(int ax, int az, int dm, int warm, uint8_t *kind)
{
    int raw = M.day < 2 ? -4 * CL_EDGE : front_raw(ax, az, dm), heat = climate_day_heat(), t = (int)M.tod, L = LK_DAY_LEN, set0 = night_start();
    int f = (raw + CL_EDGE) * CL_RAIN / CL_EDGE;
    int late = (int)(hash4(ax >> 5, 7, az >> 5, 83) % (L / 12));   /* (a patch's own hour: the sky turns over an hour, not at once) */
    bool dawn = t < L / 25 + L / 12 + late, dusk = t + L / 12 > set0 + late;
    int c = (vnoise2(ax, az, 5, 41) - 176 + dm / 2) * 6 + (heat - 160) / 2;   /* fair weather's: wet land feeds it, the day's heat lifts it */
    if (dawn && dm > 0) c += 60;                           /* dawn's low cloud over wet land */
    if (c > CU_MAX) c = CU_MAX;
    int a = (vnoise2(ax, az, 6, 53) - 196) * 5;            /* altocumulus: patches on a field of their own */
    if (a > 150) a = 150;
    int d, k;
    if (f > 0 && f >= c && f >= a) {
        d = f;
        k = raw > 0 ? (warm + late % 41 - 20 >= CB_WARM && heat >= 128 ? CK_CB : CK_NS) : raw > -CL_EDGE * 2 / 5 ? CK_AS : raw > -CL_EDGE * 7 / 10 ? CK_CS
          : vnoise2(ax, az, 3, 67) > 150 ? CK_CC : CK_CI;
    } else if (a > 0 && a > c) { d = a; k = CK_AC; }
    else if (c > 0) { d = c; k = dawn && dm > 0 ? CK_ST : warm < T_COLD + 30 || dusk || !heat ? CK_SC : CK_CU; }
    else { d = 0; k = CK_CLEAR; }
    *kind = (uint8_t)k;
    return (uint8_t)(d > 255 ? 255 : d);
}

int cloud_at(int x, int z)                                 /* the cloud over (x, z) now, exactly (0-255) */
{
    if (!in_world) return 0;
    if (hold >= 0) return hold ? 230 : 0;                  /* a test's weather: all overcast, or clear */
    int drift = drift_now();
    uint8_t k;
    clim_t c = climate_at(x, z);
    return cloud_d(x - climate_wind(z) * drift, z + drift / 4, c.m - 128, c.t, &k);
}

int cloud_kind(int x, int z)
{
    if (!in_world) return CK_CLEAR;
    if (hold >= 0) return hold ? CK_NS : CK_CLEAR;
    int drift = drift_now();
    uint8_t k;
    clim_t c = climate_at(x, z);
    cloud_d(x - climate_wind(z) * drift, z + drift / 4, c.m - 128, c.t, &k);
    return k;
}

/* The cloud map is made over about ten frames in a staging copy (4 rows of the land's 8, then 4 of the cloud map's 32 rows, a
   frame): a whole map was 1.3-1.7 M insns on the board in one frame, each time the player crossed a cell or the half hour
   turned. The shown map stays till the new one is whole, then is replaced at once; a first map, or a jump of more than half
   the map, is made whole at once. */
static struct {
    int ax0, az0, step;
    bool live, any;
    int8_t dm[CLM / 4][CLM / 4];                           /* the land's wetness and warmth under each 4 x 4 cells (they change over hundreds of blocks) */
    uint8_t tw[CLM / 4][CLM / 4];
    uint8_t m[CLM][CLM], k[CLM][CLM / 2];
} cj;
#define CJ_ROWS 4
#define CJ_ROWS1 1                                         /* (a row of the land's grid is 75 k insns on the Pico model, four 300 k: two frames of a night over budget each time the map is made; the cloud rows are 67 k for four) */

static void clouds_work(void)                              /* one frame's share of the job */
{
    int w = clouds.wind, drift = clouds.drift;
    if (cj.step < CLM / 4) {
        for (int j = cj.step; j < cj.step + CJ_ROWS1 && j < CLM / 4; j++)
            for (int i = 0; i < CLM / 4; i++) {
                clim_t c = climate_at(cj.ax0 + (i * 4 + 2) * CLC + w * drift, cj.az0 + (j * 4 + 2) * CLC - drift / 4);
                int m = hold >= 0 ? 0 : c.m - 128;
                cj.dm[j][i] = (int8_t)(m < -127 ? -127 : m > 127 ? 127 : m); cj.tw[j][i] = (uint8_t)c.t;
            }
        cj.step += CJ_ROWS1;
        return;
    }
    int j0 = cj.step - CLM / 4;
    for (int j = j0; j < j0 + CJ_ROWS && j < CLM; j++)
        for (int i = 0; i < CLM; i += 2) {
            uint8_t d[2], k[2];
            for (int e = 0; e < 2; e++) {
                if (hold >= 0) { d[e] = hold ? 230 : 0; k[e] = hold ? CK_NS : CK_CLEAR; continue; }
                int gu = ((i + e) * 2 - 3) * 32, gv = (j * 2 - 3) * 32;   /* (the groups' values eased across the cell, as the exact field: no 4-cell steps) */
                int g0 = gu < 0 ? 0 : gu >> 8, h0 = gv < 0 ? 0 : gv >> 8;
                if (g0 > CLM / 4 - 2) g0 = CLM / 4 - 2;
                if (h0 > CLM / 4 - 2) h0 = CLM / 4 - 2;
                int fu = gu - g0 * 256, fv = gv - h0 * 256;
                fu = fu < 0 ? 0 : fu > 256 ? 256 : fu; fv = fv < 0 ? 0 : fv > 256 ? 256 : fv;
                int m = ((cj.dm[h0][g0] * (256 - fu) + cj.dm[h0][g0 + 1] * fu) * (256 - fv) + (cj.dm[h0 + 1][g0] * (256 - fu) + cj.dm[h0 + 1][g0 + 1] * fu) * fv) >> 16;
                int t = ((cj.tw[h0][g0] * (256 - fu) + cj.tw[h0][g0 + 1] * fu) * (256 - fv) + (cj.tw[h0 + 1][g0] * (256 - fu) + cj.tw[h0 + 1][g0 + 1] * fu) * fv) >> 16;
                d[e] = cloud_d(cj.ax0 + (i + e) * CLC + CLC / 2, cj.az0 + j * CLC + CLC / 2, m, t, &k[e]);
            }
            for (int e = 0; e < 2; e++) { cj.m[j][i + e] = d[e]; cj.any |= cloud_al(k[e], d[e]) > 0; }
            cj.k[j][i / 2] = (uint8_t)(k[0] | k[1] << 4);
        }
    cj.step += CJ_ROWS;
    if (cj.step - CLM / 4 >= CLM) {                        /* whole: shown */
        clouds.ax0 = cj.ax0; clouds.az0 = cj.az0; clouds.any = cj.any;
        memcpy(clouds.m, cj.m, sizeof clouds.m); memcpy(clouds.k, cj.k, sizeof clouds.k);
        clouds.ver++; cj.live = false;
    }
}

static void clouds_step(void);
void clouds_settle(void)                                   /* the clouds of the time now, whole (a photo's hour just set: its sky in its first frame) */
{
    clouds_step();
    while (cj.live) clouds_work();
}

static bool clouds_ran;                                    /* a cloud row was made this frame (the season's redo slice waits: 67 k + 75 k insns in one frame was the update's peak) */
static void clouds_step(void)
{
    int drift = drift_now(), w = climate_wind(ffloor(P.z));
    clouds.drift = drift; clouds.wind = w;
    if (cj.live && hold != cl_hold) cj.live = false;      /* (a weather held in a test or a photo while a map is half made: made again, whole, at once) */
    if (!cj.live) {
        int ax = ffloor(P.x) - w * drift, az = ffloor(P.z) + drift / 4;
        int ax0 = (ax >= 0 ? ax / CLC : -((CLC - 1 - ax) / CLC)) * CLC - CLM / 2 * CLC, az0 = (az >= 0 ? az / CLC : -((CLC - 1 - az) / CLC)) * CLC - CLM / 2 * CLC;
        int hour = (int)(M.tod * 48 / LK_DAY_LEN);         /* (the kinds turn with the day: the map is made again each half hour) */
        if (ax0 == clouds.ax0 && az0 == clouds.az0 && hold == cl_hold && (M.day < 2) == clouds.first && hour == cl_hour) return;
        bool whole = clouds.ax0 == -(1 << 30) || hold != cl_hold || (M.day < 2) != clouds.first || ax0 - clouds.ax0 > CLM / 2 * CLC || clouds.ax0 - ax0 > CLM / 2 * CLC || az0 - clouds.az0 > CLM / 2 * CLC || clouds.az0 - az0 > CLM / 2 * CLC;
        cl_hold = hold; clouds.first = M.day < 2; cl_hour = (int8_t)hour;
        cj.ax0 = ax0; cj.az0 = az0; cj.step = 0; cj.any = false; cj.live = true;
        if (whole) { while (cj.live) clouds_work(); return; }
    }
    if (!world_light_busy()) { clouds_work(); clouds_ran = true; }               /* (a frame that flooded light waits: the row is 67 k insns and the tile 0.2-0.47 M) */
}

uint32_t clouds_sig(void) { return clouds.any ? clouds.ver * 2654435761u ^ (uint32_t)clouds.drift * 40503u ^ (uint32_t)clouds.wind * 977u : 0; }   /* they move a block at a time */

static uint8_t wet_now, snow_now, ground_wet, fog_now, fog_aim;
static int8_t rained, in_burn, on_edge, sky_kind;                        /* the trail's last weather: 0 clear, 1 rain, 2 snow */           /* the weather where the player is, eased */

void climate_hold(int wet, int snow) { hold = (int16_t)wet; hold_snow = (int16_t)snow; if (wet >= 0) wet_now = (uint8_t)wet; if (snow >= 0) snow_now = (uint8_t)snow; }
int  climate_wet(void) { return wet_now; }
int  climate_ground_wet(void) { return ground_wet; }
bool climate_snowing(void) { return snow_now; }

/* Fog (TFC's rule, WORLD.md 16): on land not a desert, one morning in ten (three in ten after soaking days: wet ground
   breathes it out), from 4 o'clock to noon, thickest 6 to 10, in a valley or by low water (a real radiation fog pools
   where cold air drains); not while it rains. The day's clock: dawn (6) at 0, dusk (19) at night_start(). */
int climate_fog_at(int x, int z)
{
    if (!in_world) return 0;
    int L = LK_DAY_LEN, t = (int)M.tod, set0 = night_start(), d = nature_day(), k;
    if (t < set0) { int h = t * 13 * 16 / set0; k = h < 64 ? 256 : h < 96 ? (96 - h) * 8 : 0; }   /* 6-10 thick, thinning to noon */
    else { int b = (L - t) * 11 * 16 / (L - set0); k = b < 32 ? (32 - b) * 8 : 0; d++; }        /* 4-6: forming before tomorrow's dawn */
    if (!k || wet_now > 96) return 0;
    int r = (int)(hash4(d, 0, 0, 61) % 10);
    if (r && !(r < 3 && climate_soil(x, z) >= SOIL_MAX / 2)) return 0;
    if (climate_at(x, z).m < M_DESERT || desert_at(x, z)) return 0;
    int h = height_at(x, z), ring = 0;
    static const int8_t o[4][2] = {{24, 0}, {-24, 0}, {0, 24}, {0, -24}};
    for (int i = 0; i < 4; i++) ring += height_at(x + o[i][0], z + o[i][1]);
    int deep = ring / 4 - h + (h <= SEA + 2 ? 4 : 0);          /* below the land round it, or by the water */
    if (deep <= 0) return 0;
    return k * (deep > 6 ? 6 : deep) * 255 / (256 * 6);
}
int climate_fog(void) { return fog_now; }
void climate_feel(int *wet, int *snow, int *fog) { *wet = wet_now; *snow = snow_now; *fog = fog_now; }   /* (a photo takes the air with it) */
void climate_feel_set(int wet, int snow, int fog) { wet_now = (uint8_t)wet; snow_now = (uint8_t)snow; fog_now = fog_aim = (uint8_t)fog; }

uint32_t cover_sig(void)
{
    uint32_t h = 2166136261u;                /* the season (32 steps a year), the wet year, the day (trees' lives) */
    int v[4] = {climate_season() >> 4, climate_wetyear() >> 4, nature_day(), climate_shore()};   /* (and the tide) */
    for (int i = 0; i < 4; i++) h = (h ^ (uint32_t)v[i]) * 16777619u;
    return h;
}

/* A fire's smoke column, seen from afar (a real wildfire's plume shows from tens of kilometres, long before its
   flames): the patches within PL_R of the player's are looked at one a frame, and a burn of today (or, thinner, of
   yesterday) gives a plume that render.c draws over the sky. */
#define PL_R 3
#define PL_N PLUME_MAX
static plume_t plumes[PL_N];
static int16_t plume_px[PL_N], plume_pz[PL_N];
static uint8_t plume_n, plume_scan;
static uint32_t plume_v;
int  climate_plumes(const plume_t **p) { *p = plumes; return plume_n; }
uint32_t climate_plume_sig(void) { return plume_v; }
void climate_plumes_clear(void) { plume_n = 0; plume_v++; }

static void plume_drop(int k) { plume_n--; memmove(&plumes[k], &plumes[k + 1], (size_t)(plume_n - k) * sizeof plumes[0]); memmove(&plume_px[k], &plume_px[k + 1], (size_t)(plume_n - k) * 2); memmove(&plume_pz[k], &plume_pz[k + 1], (size_t)(plume_n - k) * 2); plume_v++; }

static void plume_step(void)
{
    int cx = ffloor(P.x) >> 6, cz = ffloor(P.z) >> 6, w = 2 * PL_R + 1, d = nature_day();
    for (int k = plume_n - 1; k >= 0; k--)                  /* gone out of reach */
        if ((unsigned)(plume_px[k] - cx + PL_R) > 2 * PL_R || (unsigned)(plume_pz[k] - cz + PL_R) > 2 * PL_R) plume_drop(k);
    plume_scan = (uint8_t)((plume_scan + 1) % (w * w));
    int px = cx + plume_scan % w - PL_R, pz = cz + plume_scan / w - PL_R, k = 0;
    while (k < plume_n && (plume_px[k] != px || plume_pz[k] != pz)) k++;
    burn_t b[FIRE_BACK];
    int n = burns_of(px, pz, b), age = n ? d - b[0].d : 99;
    if (age > 1 || desert_at(b[0].cx, b[0].cz)) { if (k < plume_n) plume_drop(k); return; }
    plume_t q = {b[0].cx, b[0].cz, (int16_t)height_at(b[0].cx, b[0].cz), (int8_t)climate_wind(b[0].cz), (uint8_t)age};
    if (k < plume_n && !memcmp(&plumes[k], &q, sizeof q)) return;
    if (k == plume_n) { if (plume_n == PL_N) return; plume_n++; trail(TK_LIFE, LF_BURN | (2 + age) << 3); }   /* measured: a smoke came in sight's reach */
    plumes[k] = q; plume_px[k] = (int16_t)px; plume_pz[k] = (int16_t)pz; plume_v++;
}

/* A wildfire's smoke, seen before its land is walked: every 6 frames one spot within 40 blocks is tried; land burning
   today sends up a puff (a dead mob's greys) leaning downwind, the day after only one in three. */
bool climate_smoke(uint32_t frame)
{
    if (frame % 6 || !in_world) return false;
    uint32_t r = hash4((int)frame, 5, (int)M.day, 19);
    int x = ffloor(P.x) + (int)(r % 81) - 40, z = ffloor(P.z) + (int)(r >> 8 & 127) % 81 - 40, fs = fire_since(x, z);
    if (!(fs == 0 || (fs == 1 && (r >> 16) % 3 == 0))) return false;
    fx_smoke(x, coast_at(x, z) + 1, z, climate_wind(z));
    return true;
}

/* Once a second: the season moved on (or a town changed): the loaded columns made again, a row a frame. */
void climate_tick(uint32_t frame)
{
    static uint8_t aim;
    if (frame % 8 == 0) {
        int px = ffloor(P.x), pz = ffloor(P.z);
        aim = (uint8_t)(hold >= 0 ? hold : climate_weather_at(px, pz));
        snow_now = hold_snow >= 0 ? (uint8_t)hold_snow : climate_temp_now(px, pz) < T_COLD + 8;
    }
    climate_smoke(frame);
    clouds_ran = false;
    if (in_world) { plume_step(); clouds_step(); }
    MLAP(ML_CLIM);
    if (wet_now < aim) wet_now++;                          /* it comes on and clears over a few seconds */
    else if (wet_now > aim) wet_now--;
    if (wet_now > 96 && !snow_now) { if (ground_wet < wet_now) ground_wet++; }   /* rain soaks the ground in seconds; it dries over a minute */
    else if (ground_wet && frame % 8 == 0) ground_wet--;
    if (frame % 8 == 0 && fog_now != fog_aim) fog_now += fog_now < fog_aim ? 1 : -1;   /* fog comes in and lifts over a minute */
    if (made_seed != wseed) redo_z = -1;                   /* (a world just put in: a pass of the old one stops) */
    bool redoing = redo_z >= 0;
    if (redoing && !world_streaming() && !world_light_busy() && !clouds_ran) {                   /* a row in REDO_COLS-column slices, one a frame: the update stays light (a slice is 0.3 M insns on the board; a whole row 1.2-1.9 M, which put a night's 48 frames over budget); a row being streamed in goes first */
        int n = WIN - redo_x < REDO_COLS ? WIN - redo_x : REDO_COLS;
        world_regen(ox + redo_x, oz + redo_z, ox + redo_x + n - 1, oz + redo_z);
        if (oz + redo_z >= ffloor(P.z) - 1 && oz + redo_z <= ffloor(P.z) + 1) player_unbury();   /* the land rose where you stand: on top of it */
        redo_x += n;
        if (redo_x >= WIN) { redo_x = 0; redo_z = redo_z + 1 >= WIN ? -1 : redo_z + 1; }
    }
    MLAP(ML_REDO);
    if (frame % TARGET_FPS) return;
    int px = ffloor(P.x), pz = ffloor(P.z);
    int f = climate_zone(px, pz) | snow_at(px, pz) << 2 | ((climate_season() + 256) >> 6) << 3 | (in_window(px, pz) && col_wet(px, pz) >= 2) << 7;   /* bit 7: on wet ground */
    if (f != felt) { if (felt >= 0) trail(TK_ZONE, f); felt = f; }   /* measured: which lands, and seasons, are walked in */
    fog_aim = (uint8_t)climate_fog_at(px, pz);
#ifdef LK_AUTO_FOG
    fog_now = fog_aim = LK_AUTO_FOG;                        /* (tests, scenes.sh) a fog fixed */
#endif
    int w = wet_now > 96 ? 1 + snow_now : cloud_at(px, pz) >= CL_RAIN ? 3 : 0;   /* (3: under a front's cloud, the rain not yet come) */
    w |= (fog_now >= 128) << 3;                                                     /* (8: in a thick fog) */
    if (w != rained) { trail(TK_WEATHER, (w & 3) | (mood.space != 0) << 2 | (w & 8)); rained = (int8_t)w; }   /* and the weather met, and where */
    int ck = cloud_kind(px, pz);
    if (ck != sky_kind) { trail(TK_SKY, ck); sky_kind = (int8_t)ck; }   /* and the kind of cloud overhead */
    int fs = fire_since(px, pz), burn = fs >= 0 && fs < BURN_BLOOM ? 1 + (fs >= BURN_BARE) : 0;
    if (burn != in_burn) { if (burn) trail(TK_LIFE, LF_BURN | (burn - 1) << 3); in_burn = (int8_t)burn; }   /* and a fire's land met */
    int h = coast_at(px, pz), sh = climate_shore();
    int edge = (sh > 0 && h == SEA + 1) || (sh < 0 && h == SEA - 1) ? 1 + (sh < 0) : dune_at(px, pz) ? 3 : h != height_at(px, pz) ? 4 : 0;
    int under = get(px, ffloor(P.y - 0.05f), pz);
    if (!edge && under == ICE && ice_at(px, pz)) edge = 5; else if (!edge && under == GRAVEL && h > SEA + 1) edge = 6;   /* the ages: an ice cap, scree */
    if (!edge && river_cut(px, pz) > 0) edge = 7;   /* a river's valley */
    if (!edge) { int so = climate_soil(px, pz); edge = so >= 15 ? 8 : so <= -15 ? 9 : 0; }   /* the soil: green from the past days' rain, cured by a dry spell */
    if (!edge) edge = eco_plants(px, pz) < 96 ? 10 : fungi_fruit(px, pz) >= 12 ? 11 : 0;   /* the cells: a land grazed bare, a wood in fruit */
    for (int k = 0; k < 4 && !edge; k++) {                 /* by a thicket: a bush of the scrub beside you */
        int bx = px + (k == 0) - (k == 1), bz = pz + (k == 2) - (k == 3);
        if ((unsigned)(scrub_at(bx, bz, eco_plants(bx, bz)) - 1) < 2 && get(bx, ffloor(P.y), bz) == LEAVES) edge = 12;
    }
    if (edge != on_edge) { if (edge) trail(TK_LIFE, LF_LAND | (edge - 1) << 3); on_edge = (int8_t)edge; }   /* and the moving land: a flood, a bare floor, a dune, a coast moved, ice, scree; a river; the soil's water; the cells; a thicket */
    if (redoing) return;                                   /* (the season's pass is not judged anew till it is done) */
    uint32_t s = cover_sig();
    if (made_seed != wseed) { made_sig = s; made_seed = wseed; return; }   /* a world just put in: made with this cover */
    if (s == made_sig) return;
    made_sig = s;
    redo_z = 0; redo_x = 0;
}

size_t climate_ram(void) { return sizeof clouds_ran + sizeof cache + sizeof cc_seed + sizeof hcache + sizeof hcache_h + sizeof hc_seed + sizeof fcache + sizeof made_sig + sizeof made_seed + sizeof redo_z + sizeof redo_x + sizeof felt + sizeof wet_now + sizeof snow_now + sizeof ground_wet + sizeof fog_now + sizeof fog_aim + sizeof plumes + sizeof plume_px + sizeof plume_pz + sizeof plume_n + sizeof plume_scan + sizeof plume_v + sizeof hold + sizeof hold_snow + sizeof rained + sizeof in_burn + sizeof on_edge + sizeof age_day + sizeof age_v + sizeof clouds + sizeof cj + sizeof cl_hold + sizeof cl_hour + sizeof sky_kind + sizeof soil_c + sizeof soil_seed + sizeof soil_hold + sizeof scrub_grows + sizeof ptile + sizeof pt_seed + sizeof pt_xs + sizeof pt_zs + sizeof pt_ts + sizeof pt_mine + sizeof overlap + sizeof job_core + 1; }
