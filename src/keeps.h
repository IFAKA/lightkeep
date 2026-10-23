/*
 * keeps.h - what keeps.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_KEEPS_H
#define LK_KEEPS_H

/* ---------- keeps (keeps.c: the hours layer, KEEPER): founded BEACONs, their lands and kinds ---------- */
enum { KR_WOOD, KR_STONE, KR_ORE, KR_CROP, NKR };
enum { KD_WATCH, KD_GRANARY, KD_MINE, KD_ROAD, NKD };
#define MAX_KEEPS 16
#define KEEP_LAND 24                       /* a keep's land: blocks around its beacon */
typedef struct keep_s { int16_t x, z; uint8_t y, kind, on, work; uint16_t site[NKR], store[NKR]; } keep_t;   /* site: its land's yield a day, no kind; work: KW_*; on: 1 + days till its land is grown (0: no keep) */
#define TEND_D SEASON_D                    /* a new town's land grows green (and its nests' land bare) over a season */
int  keep_grown(const keep_t *k);         /* days its land has grown, 0..TEND_D (TEND_D: all) */
#define UPKEEP  3                          /* wheat a town eats each dawn: DAY_MED wheat x (1 - the median winter's frozen share 0.312) = 2.75, to 3 (hal_keeps.c prints it with -v) */
enum { KW_GATHER, KW_TORCH, KW_LANTERN, NKW };
#define KEEPS_ALL (MAX_KEEPS + MARCH_KEEPS)   /* the home keeps, then the live marches' (keep_get's slots) */
extern const char *const keep_kind_name[NKD], *const keep_kind_does[NKD], *const keep_res_name[NKR];
extern const uint8_t keep_res_item[NKR];
int  keeps_n(void);
const keep_t *keep_get(int i);             /* NULL: no keep in slot i (0..MAX_KEEPS-1) */
int  keep_at(int x, int y, int z);         /* the keep founded at this beacon, or -1 */
void keep_hud_prep(void);                              /* the HUD's site worked out now (before the parts are drawn) */
void keep_site(int x, int z, uint16_t site[NKR], int *shared);   /* a site's yield a day; shared: % of its land other keeps hold */
void keep_yield(int kind, const uint16_t site[NKR], uint16_t out[NKR]);   /* with its kind's effect */
void keep_cost(int kind, int x, int z, uint16_t out[NKR]);       /* the next keep's, there (a march's: its own tier, paid from its store) */
int  keep_have(int r);                     /* in the bag, the home keeps' stores and the network's */
int  keep_have_at(int r, int x, int z);    /* what a keep founded there may pay with: in a march, the bag and its store */
bool keep_afford(int kind, int x, int z);
bool keep_found(int x, int y, int z, int kind);   /* pays: the bag first, then the stores */
void keep_take(int i);                     /* its store into the bag (a march keep: its march's store) */
void keep_set_work(int i, int work);       /* KW_*: gather, or make torches or lanterns at its land's rate */
int  keep_land_yield(int i, uint16_t out[NKR]);   /* what keep i's land gives a day as it gathers (a march's rules, its ring) */
bool keep_eat(int i, uint16_t *st);        /* town i's people eat their dawn's wheat from store st: false, short (hungry today) */
bool keep_hungry(int i);                   /* the town ate nothing at the last dawn: its other yields and its works stopped */
bool keep_fed_today(int i);                /* (the dawn's works ask) */
const keep_t *keep_smoke(int i);           /* town i's hearth smokes now (fed, and the cooking hours: morning, evening): its keep, else NULL (render.c's column) */
uint32_t keep_smoke_sig(void);             /* which hearths smoke: a change redraws the sky */
void keeps_dawn(void);                     /* each land yields into its keep */
int  keep_bite(int i, int n);              /* a raider takes n of its store's ore, else its fullest kind (siege.c); the kind, -1 none */
void keep_pay(int i, int days);            /* days of its yield into its store, any town (a held night) */
void keep_store_add(int i, int r, int n);
void keep_add_days(int i, int days);       /* days of keep i's yield into its store (a siege beaten) */
bool keep_land_at(int x, int z);           /* a founded town holds this land (within KEEP_LAND of its beacon) */
bool keep_hud(char l[3][48], int *col);    /* holding a BEACON: the site here */
uint32_t keep_sig(void);
void keeps_clear(void);
bool keeps_save(void);
size_t keeps_size(void);
void keeps_load(bool there);
size_t keeps_ram(void);

#endif /* LK_KEEPS_H */
