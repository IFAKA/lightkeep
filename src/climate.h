/*
 * climate.h - what climate.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_CLIMATE_H
#define LK_CLIMATE_H

/* ---------- climate (climate.c) ---------- */
enum { Z_PLAIN, Z_DESERT, Z_COLD, Z_WET };   /* a land's zone: fixed, from its climate */
typedef struct { int16_t t, m, a; } clim_t; /* temperature, moisture (about 0..255, the year's mean: fixed); a: the
                                              seasons' swing, + in the start's hemisphere */

clim_t climate_at(int x, int z);
int  climate_zone(int x, int z);
int  climate_lat(int z);                   /* 0 on an equator .. 255 at a pole */
int  climate_wind(int z);                  /* the way the wind blows along x (+1 or -1) at this latitude */
bool desert_at(int x, int z);             /* hot and dry */
bool wet_at(int x, int z);                /* wet, not cold: forest */
bool cold_at(int x, int z);               /* cold (far from an equator, or high): snow, richer iron */
int  nature_day(void);                     /* the day nature's slow lives count by: the world's, 0 out of one (milestone 15) */
int  tree_share(int x, int z);            /* of 96 tree cells, how many hold a tree here (0: none) */
int  climate_season(void);                /* -256 deep winter .. 256 high summer in the start's hemisphere; 0: no clock */
#define ENSO_D 160                          /* game days of a wet and dry year: 5 of the world's years (El Nino: 3 to 7) */
int  climate_shore(void);                 /* the sea's edge now: 1 over the lowest shore (a wet spring), -1 off the shallowest floor (a dry summer, autumn), 0 */
int  climate_wetyear(void);               /* -256 a dry year .. 256 a wet one (a 5-year cycle) */
int  climate_temp_now(int x, int z);       /* the temperature with the season */
bool snow_at(int x, int z);               /* snow on the ground now */
int  fire_odds(int x, int z);              /* of 1024: a 64-block patch's chance of a fire a world year */
int  fire_since(int x, int z);             /* game days since a fire burnt here (in the last 7 world years), -1 none */
#define SHORE_TH  96                        /* the wet year past this (of 256): the sea's edge moves */
#define BURN_SNAG 3                         /* days a burnt wood stands dead, then lies fallen as long, then grows again */
void cover_column(int x, int z, int h, uint8_t *c);   /* gen_column: flowers, young trees, bare ground, by season and towns */
uint32_t cover_sig(void);
int  climate_weather_at(int x, int z);    /* rain or snow there now: 0 none .. 255 heavy (fronts on the wind) */
int  climate_wet(void);                     /* where the player is, eased: 0 clear .. 255 */
void climate_hold(int wet, int snow);       /* a test fixes the weather where the player is, and snow or rain (-1: free again) */
bool climate_snowing(void);               /* and it falls as snow */
void climate_tick(uint32_t frame);         /* the season moved on: the window made again, row by row */
size_t climate_ram(void);

#endif
