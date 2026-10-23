/*
 * climate.h - what climate.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_CLIMATE_H
#define LK_CLIMATE_H

/* ---------- climate (climate.c) ---------- */
enum { Z_PLAIN, Z_DESERT, Z_COLD, Z_WET };   /* a land's zone, from its climate (moves with the ages) */
typedef struct { int16_t t, m, a; } clim_t; /* temperature, moisture (about 0..255, the year's mean: fixed); a: the
                                              seasons' swing, + in the start's hemisphere */

clim_t climate_at(int x, int z);            /* the climate now: the land's own, moved by the age (climate_age) */
int place_warm(clim_t k);                   /* a land's warmth for its plants, 0 the coldest .. 15 */
int place_dry(clim_t k);                    /* its dryness, 0 wet .. 15 desert */
int  climate_age(void);                    /* the long swing: 256 the warm, wet peak .. -256 the cold, dry one; 0 a new world */
int  climate_zone0(int x, int z);          /* the zone the land was made with (ruins, wonders, the start): never moves */
int  ice_at(int x, int z);                 /* an ice cap here now: 0-3 blocks */
#define AGE_D     2560                      /* game days of one swing of the ages (80 world years) */
#define AGE_T     14                        /* how far it moves the warmth (of about 256: a few degrees, an ice age's) */
#define AGE_M     40                        /* and the rain (warm wet, cold dry) */
#define T_ICE     22                        /* the year's mean colder than this: ice over the land, */
#define ICE_FEED  24                        /* ice that spreads feeds itself (it cools the air over it): this much more cold at the coldest age */
#define ICE_STEP  6                         /* a block thicker each this much colder */
int  climate_zone(int x, int z);
#define SOIL_MAX 30                         /* the soil's wetness against its usual, at most (climate_soil) */
int  climate_soil(int x, int z);           /* the past 3 days' rain against the place's usual: -SOIL_MAX dry .. SOIL_MAX soaked */
extern int soil_hold;                      /* (a test fixes the soil: SOIL_FREE to let it be) */
#define SOIL_FREE  (-128)
#define CROP_DRY   15                       /* a crop this short of water grows at half pace (world_tick) */
#define CROP_WILT  25                       /* ... and this short, a young one wilts back a stage now and then */
#define CROP_SOAK  25                       /* a crop this soaked grows at half pace, a ripe one rots back */
#define CROP_ROT   240                      /* a ripe crop in soaked ground rots back once in this many seconds */
#define THIN_ICE   8                        /* ice in air warmer than this many degrees under freezing is too thin to walk on */
#define ICE_GIVES  45                       /* frames on thin ice before it gives */
#define FLOOD_R    8                        /* a river over its banks floods low ground this many blocks from it */
#define FLOOD_ROT  400                      /* a flooded crop drowns once in this many seconds: real wheat dies in 3-5 days under water, a game day 11 days of the year */
int  climate_look(int x, int z, int grain); /* the look its climate gives a column's grass and leaves (LOOK_*); grain 0: a smooth edge (water) */
int  climate_lat(int z);                   /* 0 on an equator .. 255 at a pole */
bool climate_smoke(uint32_t frame);       /* a wildfire's smoke near the player (climate_tick's): whether a puff went up */
int  climate_wind(int z);                  /* the way the wind blows along x (+1 or -1) at this latitude */
bool desert_at(int x, int z);             /* hot and dry */
bool wet_at(int x, int z);                /* wet, not cold: forest */
bool cold_at(int x, int z);               /* cold (far from an equator, or high): snow, richer iron */
int  nature_day(void);                     /* the day nature's slow lives count by: the world's, 0 out of one (milestone 15) */
enum { TF_PLAIN, TF_DRY, TF_COLD, TF_WET };   /* a wild tree's form (tree_form) */
int  tree_form(int x, int z);             /* by the place's climate: TF_* */
typedef struct { uint8_t form, share; int16_t m, w; } tree_site_t;
tree_site_t tree_site(int x, int z);      /* a tree's place, one climate read: its form, tree_share, its water (moisture) and its warmth over the tree line */
#define CLM 32                              /* the cloud map: CLM x CLM cells of CLC blocks round the player, in the air's frame */
#define CLC 24
#define CL_RAIN 200                         /* a cloud this thick or more: a front's, rain falls from its middle */
#define CL_SEEN 96                          /* a cloud starts to show at this thickness */
#define CU_MAX  180                         /* fair weather's cumulus at its thickest: white, under a front's grey */
/* the kinds of cloud, as the real ones: high (cirrus, cirrocumulus, cirrostratus), middle (altocumulus, altostratus,
   nimbostratus), low (stratocumulus, stratus, cumulus) and the storm's cumulonimbus */
enum { CK_CLEAR, CK_CI, CK_CC, CK_CS, CK_AC, CK_AS, CK_NS, CK_SC, CK_ST, CK_CU, CK_CB, NCK };
typedef struct { int ax0, az0, wind, drift; uint32_t ver; bool any, first; uint8_t m[CLM][CLM], k[CLM][CLM / 2]; } clouds_t;   /* [z][x]; air = world - wind * drift in x, + drift / 4 in z; k: the kinds, two cells a byte (the even one low) */
extern clouds_t clouds;
int  cloud_at(int x, int z);              /* the cloud over (x, z) now, exactly: 0 clear .. 255 */
int  cloud_kind(int x, int z);            /* its kind (CK_*) */
/* how a kind looks at a thickness d: its cover (0-30 of 32) and its grey (0 white .. 32 a rain cloud's underside) */
typedef struct { uint8_t d0, ag, amax, e0, mg, mlo, mhi; } ck_look_t;
extern const ck_look_t ck_look[NCK];
static inline int cloud_al(int k, int d) { const ck_look_t *l = &ck_look[k]; int a = (d - l->d0) * l->ag >> 6; return a < 0 ? 0 : a > l->amax ? l->amax : a; }
static inline int cloud_mx(int k, int d) { const ck_look_t *l = &ck_look[k]; int m = (d - l->e0) * l->mg >> 6; return m < l->mlo ? l->mlo : m > l->mhi ? l->mhi : m; }
#define CL_SHADOW 18                        /* a cloud this covering shades the ground (not a thin high one) */
void clouds_settle(void);                 /* finish the cloud map for the time now (a photo's hour) */
uint32_t clouds_sig(void);                /* changes when the clouds seen move */
int  tree_share(int x, int z);            /* of 96 tree cells, how many hold a tree here (0: none) */
#define WARMEST 13                          /* the world day of its year summer peaks: late in summer (8..16), the sea's lag */
int  climate_season(void);                /* -256 deep winter .. 256 high summer in the start's hemisphere; 0: no clock */
#define ENSO_D 160                          /* game days of a wet and dry year: 5 of the world's years (El Nino: 3 to 7) */
int  climate_shore(void);                 /* the sea's edge now: 1 over the lowest shore (a wet spring), -1 off the shallowest floor (a dry summer, autumn), 0 */
int  climate_shore_year(void);            /* the same by the year alone (a desert's wadi runs by it) */
int  climate_tide(void);                  /* the tide now: 1 high, -1 low, 0 (spring tides only, near new and full moon) */
#define RIVER_HIGH 15                       /* the soil this wet (of SOIL_MAX) for a river's high water, as dry for its low */
int  climate_river(int x, int z);          /* a river's water there by the past days' rain: 1 over its low banks, -1 off its shallows, 0 */
bool spring_at(int x, int z, int h, int wetyear);   /* a spring comes out of this column's top (gen_column) */
int  climate_wetyear(void);               /* -256 a dry year .. 256 a wet one (a 5-year cycle) */
int  climate_temp_now(int x, int z);       /* the temperature with the season */
bool climate_warming(int x, int z);       /* the year still warming the place toward its summer peak (either hemisphere) */
int  season_temp(int x, int z);           /* the land's warmth now that season_at reads: blended over 64 blocks, not the column's */
int  season_at(int x, int z, int was);     /* the season the place shows by its own warmth now (was: the one shown, -1 none) */
int  climate_day_heat(void);               /* the day's heat: 0 at night, rising to 256 mid-afternoon, 0 at dusk */
bool snow_at(int x, int z);               /* snow on the ground now */
int  fire_odds(int x, int z);              /* of 1024: a 64-block patch's chance of a fire a world year */
void climate_overlap(bool on);              /* both cores are drawing (game_serial_rect .. game_drawn): the shared caches are read only but the job's */
void climate_job(bool on);                  /* this core is making columns (game_job) */
void climate_warm(int x, int z);            /* fill the caches a window around (x, z) reads, before the cores start */
int  fire_since(int x, int z);             /* game days since a fire burnt here (in the last 7 world years), -1 none */
#define SHORE_TH  96                        /* the wet year past this (of 256): the sea's edge moves */
#define BURN_SNAG 3                         /* days a burnt wood stands dead, then lies fallen as long, then grows again */
int  fungi_fruit(int x, int z);             /* of 128 shaded columns, those with a mushroom now (cover_column) */
void cover_column(int x, int z, int h, uint8_t *c);   /* gen_column: flowers, young trees, bare ground, scrub, by season and towns */
int  scrub_at(int x, int z, int p);         /* thorn scrub on open ground at plants p (eco_plants): 0 none, 1-2 a bush's height, 3 a young tree in it */
int  plants_share(int p);                  /* the cell's plants (eco_plants) as a share of 128: 64 at half, 256 at twice */
int  form_cover(int pf, int me, int cls);   /* of 128 columns, those a wild form (world.h PF_*) stands on at the cell's own plants, me the rain, cls plant_class */
extern bool forms_grow;                      /* tests: false leaves the wild forms out (only the flowers, as before) */
extern bool scrub_grows;                     /* tests: false leaves the scrub out (a tree's own shape, build/climate) */
uint32_t cover_sig(void);
int  climate_weather_at(int x, int z);    /* rain or snow there now: 0 none .. 255 heavy (fronts on the wind) */
typedef struct { int16_t x, z, y; int8_t wind; uint8_t thin; } plume_t;   /* a burn's middle and ground, the wind along x, 1: the day after */
#define PLUME_MAX 4
int  climate_plumes(const plume_t **p);     /* the smoke columns of fires burning within 3 patches (192 blocks): seen from afar */
uint32_t climate_plume_sig(void);
void climate_plumes_clear(void);            /* (a world loaded, a test) */
int  climate_ground_wet(void);              /* the open ground there: wets in rain over seconds, dries over a minute */
int  climate_fog_at(int x, int z);         /* the fog it is coming to there now: 0 none .. 255 thick (TFC's rule) */
void climate_feel(int *wet, int *snow, int *fog);      /* the eased weather and fog where the player is, and put back (a photo shows the air it was taken in) */
void climate_feel_set(int wet, int snow, int fog);
void climate_hgt_prime(int x, int z, int h);   /* world.c far_cell: the ground height it made, into the height cache the climates read */
int  climate_fog(void);                     /* where the player is, eased over a minute */
int  climate_wet(void);                     /* where the player is, eased: 0 clear .. 255 */
void climate_hold(int wet, int snow);       /* a test fixes the weather where the player is, and snow or rain (-1: free again) */
bool climate_snowing(void);               /* and it falls as snow */
void climate_tick(uint32_t frame);         /* the season moved on: the window made again, row by row */
size_t climate_ram(void);

#endif
