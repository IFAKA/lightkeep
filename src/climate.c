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
 * plus slow noise for what the model leaves out. A zone never moves; what grows on it changes (below). */
#include "lightkeep.h"

#ifndef LAT_P
#define LAT_P     2048                      /* blocks from an equator to the next (a pole half way) */
#endif
#define LAPSE     6                         /* temperature lost per block above the sea */
#define T_DESERT  145                       /* a desert: hotter than this, and drier than M_DESERT */
#define M_DESERT  110
#define T_COLD    48                        /* the cold: colder than this */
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
#define CC 8
static struct { int x, z; uint32_t seed; clim_t c; } cache[CC];

static clim_t compute(int x, int z)
{
    int side, side0, h = height_at(x, z), hs = h > SEA ? h : SEA, lat = lat_of(z, &side);
    int t = 40 + (int)(190 * fcos((float)lat * (PI_F / 2) / 255)) + (vnoise2(x, z, 8, 17) - 128) / 2 - LAPSE * (hs - SEA);
    int dz = height_at(x, z + 3) - height_at(x, z - 3);
    int asp = dz * to_equator(z) * 3;
    t += asp < -15 ? -15 : asp > 15 ? 15 : asp;
    int cont = vnoise2(x, z, 7, 11);
    int m = 128 + band_m(lat) + (vnoise2(x, z, 8, 19) - 128) * 3 / 4 + (128 - cont) / 3;
    int w = -climate_wind(z), ridge = 0;      /* upwind: where the wind comes from */
    static const int8_t far[4] = {16, 32, 48, 72};
    for (int i = 0; i < 4; i++) { int u = height_at(x + w * far[i], z); if (u > ridge) ridge = u; }
    int shadow = ridge - hs - 3;
    if (shadow > 0) m -= shadow * 4 > 120 ? 120 : shadow * 4;
    int climb = h - height_at(x + w * 16, z);   /* the near side of a range: the rain falls here */
    if (climb > 0) m += climb * 2 > 40 ? 40 : climb * 2;
    /* the seasons' swing: wider far from an equator and far from the sea; signed by hemisphere (the start's +) */
    int a = (12 + lat / 5) * (96 + cont) / 224;
    lat_of(0, &side0);
    return (clim_t){(int16_t)t, (int16_t)m, (int16_t)(side == side0 ? a : -a)};
}

clim_t climate_at(int x, int z)
{
    unsigned i = (unsigned)(x * 31 + z * 17) & (CC - 1);
    if (cache[i].x == x && cache[i].z == z && cache[i].seed == wseed) return cache[i].c;
    clim_t c = compute(x, z);
    cache[i].x = x; cache[i].z = z; cache[i].seed = wseed; cache[i].c = c;
    return c;
}

int climate_zone(int x, int z)
{
    clim_t c = climate_at(x, z);
    if (c.t > T_DESERT && c.m < M_DESERT) return Z_DESERT;
    if (c.t < T_COLD) return Z_COLD;
    return c.m > M_WET ? Z_WET : Z_PLAIN;
}

bool desert_at(int x, int z) { return climate_zone(x, z) == Z_DESERT; }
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
 * The zone never moves; the cover does, by the real date (the game's seasons setting: the start's hemisphere
 * is the player's, the far side of an equator has the other season): the snow line comes down in winter and
 * goes up in summer, flowers come with the warmth and the rain, a desert blooms in a wet year (a slow cycle
 * like El Nino's). And by the player: a town's land is tended (more flowers, young trees), a nest's land is
 * bare. Cover is a pure function of the column, the day and the towns, applied when a column is made, never
 * where the player changed the ground (as lands.c's blooms). No clock or seasons off: the year's mean. */
#define WARMEST   200                       /* day of the year a northern summer peaks (20 July: the sea's lag) */
#define ENSO      ENSO_D
#define TOWN_R    20                        /* a town's tended land */
#define NEST_R    5                         /* a nest's bare land */

static uint32_t made_sig, made_seed;        /* the cover the loaded columns were made with, and in which world */
static int      redo_z = -1;
static int      felt = -1;                  /* the zone, snow and season the player last walked in (the trail's) */                /* the window made again, a few rows a frame (-1: not) */

int climate_season(void)
{
    uint32_t d = svc_today();
    if (!d || S.seasons == SEASONS_OFF) return 0;
    float doy = (float)d - 365.2425f * (float)(int)((float)d / 365.2425f);
    int k = (int)(256 * fcos((doy - WARMEST) * (2 * PI_F / 365.2425f)));
    return S.seasons == SEASONS_SOUTH ? -k : k;
}

int climate_wetyear(void)
{
    uint32_t d = svc_today();
    return d ? (int)(256 * fsin((float)(d % ENSO) * (2 * PI_F / ENSO))) : 0;
}

int climate_temp_now(int x, int z) { clim_t c = climate_at(x, z); return c.t + c.a * climate_season() / 256; }

bool snow_at(int x, int z) { return climate_temp_now(x, z) < T_COLD; }

/* +1 a town's land (tended), -1 a nest's (bare), 0 neither */
static int tended(int x, int z)
{
    int t = 0;
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (!k) continue;
        int dx = x - k->x, dz = z - k->z;
        if (dx > DK_TOWN_R + NEST_R + 64 || dx < -(DK_TOWN_R + NEST_R + 64) || dz > DK_TOWN_R + NEST_R + 64 || dz < -(DK_TOWN_R + NEST_R + 64)) continue;
        for (int s = 0; s < 4; s++) {
            int nx, nz;
            dark_nest_xz(k, s, &nx, &nz);
            if ((x - nx) * (x - nx) + (z - nz) * (z - nz) <= NEST_R * NEST_R) return -1;
        }
        if (dx * dx + dz * dz <= TOWN_R * TOWN_R) t = 1;
    }
    return t;
}

/* gen_column's cover on its top (h): flowers, young trees, bare ground, a desert's bloom */
void cover_column(int x, int z, int h, uint8_t *c)
{
    if (h <= SEA || h + 1 >= BUILD_TOP || c[h + 1] != AIR) return;
    int top = c[h];
    if (top != GRASS && top != SAND) return;
    const edit_t *e = edit_find(x, h, z);
    if (e) return;                                       /* dug or built over: none */
    clim_t k = climate_at(x, z);
    int te = k.t + k.a * climate_season() / 256, me = k.m + 24 * climate_wetyear() / 256;
    uint32_t r = hash4(x, 1, z, 17);
    int colour = FLOWER_R + ((vnoise2(x, z, 4, 16) >> 6) + ((r >> 8) % 5 == 0)) % 4;   /* patches of one colour */
    if (top == SAND) {                                   /* a desert blooms after a wet year's rain, in the warm */
        if (h > SEA + 1 && me > M_DESERT - 12 && te > T_DESERT && (int)(r % 128) < (me - (M_DESERT - 12)) / 2) c[h + 1] = (uint8_t)colour;
        return;
    }
    int t = tended(x, z);
    if (t < 0) { c[h] = DIRT; return; }                   /* the dark's nest: the land round it dies */
    if (te < T_GROW) return;                              /* too cold to grow (the cold months): no flowers */
    int f = (me - 60) / 12 + (te - T_GROW) / 16 + t * 8;   /* of 128: by the rain and the warmth, more where tended */
    if ((int)(r % 128) < f) { c[h + 1] = (uint8_t)colour; return; }
    if ((t > 0 || me > M_WET) && (int)((r >> 12) % 256) < 3 + t * 6) c[h + 1] = SAPLING;   /* young trees: the forest's edge, a town's */
}

/* ---------- weather: fronts that come and go on the wind ----------
 * Rain where a slow noise field (fronts about 128 blocks across) is high, more often where the land is wet, seldom
 * in a desert; the field drifts with the latitude's wind (a front crosses its own width in about an hour and a half of
 * a day), so weather is seen coming. Snow where it is cold now (by the season). The first day is always clear. */
#define FRONT_TH  180                       /* the field over this (less the land's wetness): rain */

int climate_weather_at(int x, int z)
{
    if (M.day < 2 || !in_world) return 0;                 /* the first day: clear, for a first look round */
    int drift = (int)M.day * 1024 + (int)((uint32_t)M.tod * 1024u / LK_DAY_LEN);   /* blocks the fronts have moved */
    int n = vnoise2(x - climate_wind(z) * drift, z + drift / 4, 7, 29);
    int dm = climate_at(x, z).m - 128;                     /* wet land: fronts form and hold; dry land: they break up */
    int raw = n + (dm > 24 ? 24 : dm) - FRONT_TH;
    return raw <= 0 ? 0 : raw * 8 > 255 ? 255 : raw * 8;
}

static uint8_t wet_now, snow_now;
static int8_t rained;                        /* the trail's last weather: 0 clear, 1 rain, 2 snow */           /* the weather where the player is, eased */

static int16_t hold = -1, hold_snow = -1;         /* a test fixes the weather (-1: free) */
void climate_hold(int wet, int snow) { hold = (int16_t)wet; hold_snow = (int16_t)snow; if (wet >= 0) wet_now = (uint8_t)wet; if (snow >= 0) snow_now = (uint8_t)snow; }
int  climate_wet(void) { return wet_now; }
bool climate_snowing(void) { return snow_now; }

uint32_t cover_sig(void)
{
    uint32_t h = 2166136261u;                /* the season (32 steps a year), the wet year, where the towns stand */
    int v[2] = {climate_season() >> 4, climate_wetyear() >> 4};
    for (int i = 0; i < 2; i++) h = (h ^ (uint32_t)v[i]) * 16777619u;
    for (int i = 0; i < KEEPS_ALL; i++) {
        const keep_t *k = keep_get(i);
        if (k) h = (h ^ (uint32_t)(k->x * 4099 + k->z)) * 16777619u;
    }
    return h;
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
    if (wet_now < aim) wet_now++;                          /* it comes on and clears over a few seconds */
    else if (wet_now > aim) wet_now--;
    if (redo_z >= 0) {
        world_regen(ox, oz + redo_z, ox + WIN - 1, oz + redo_z);   /* one row a frame: a scroll's cost */
        redo_z = redo_z + 1 >= WIN ? -1 : redo_z + 1;
        return;
    }
    if (frame % TARGET_FPS) return;
    int px = ffloor(P.x), pz = ffloor(P.z);
    int f = climate_zone(px, pz) | snow_at(px, pz) << 2 | ((climate_season() + 256) >> 6) << 3;
    if (f != felt) { if (felt >= 0) trail(TK_ZONE, f); felt = f; }   /* measured: which lands, and seasons, are walked in */
    int w = wet_now > 96 ? 1 + snow_now : 0;
    if (w != rained) { trail(TK_WEATHER, w | (mood.space != 0) << 2); rained = (int8_t)w; }   /* and the weather met, and where */
    uint32_t s = cover_sig();
    if (made_seed != wseed) { made_sig = s; made_seed = wseed; return; }   /* a world just put in: made with this cover */
    if (s == made_sig) return;
    made_sig = s;
    redo_z = 0;
}

size_t climate_ram(void) { return sizeof cache + sizeof made_sig + sizeof made_seed + sizeof redo_z + sizeof felt + sizeof wet_now + sizeof snow_now + sizeof hold + sizeof hold_snow + sizeof rained + 1; }
