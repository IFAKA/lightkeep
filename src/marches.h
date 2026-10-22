/*
 * marches.h - what marches.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_MARCHES_H
#define LK_MARCHES_H

/* ---------- the forever layers (marches.c, milestone 12): works, marches, roads, charters, records ---------- */
enum { MR_ASH, MR_FEN, MR_DEEP, MR_BARE, MR_RICH, MR_WILD, MR_DARK, MR_FLOOD, NMRULE };
enum { NP_TORCH, NP_LANTERN, NPROD };
enum { MS_HOME, MS_LOCKED, MS_FRONT, MS_OPEN, MS_LIVE, MS_FULL, MS_SETTLED };   /* a place's march, as founding there sees it */
#define NLIVE       10                     /* marches whose keeps live: the claimed ones not yet mastered and the newest mastered */
#define MARCH_KEEPS (NLIVE * 4)
#define MARCH_FRONT 2                      /* claimed marches not yet mastered, at most */
extern const char *const march_rule_name[NMRULE], *const march_rule_does[NMRULE], *const prod_name[NPROD];
extern const uint16_t works_in[NPROD][NKR];   /* what one product takes */
typedef struct { float sx, sz, r0, r1, a0, a1; bool wedge; int state; } region_t;   /* the region under the player: rings r0..r1 round (sx, sz), angles a0..a1 (wedge), else the home disc; state: 0 not reachable, 1 open to take, 2 yours, 3 home */
uint32_t march_wall_sig(void);           /* what the seam shows besides the camera: its colour and breath */
int  march_wall_phase(void);             /* the seam's breath, 0..7 (render.c paints it) */
bool march_region(region_t *g);            /* false in creative */
int  march_at(int x, int z, int *ring, int *sector);   /* MS_*; ring 0: the home ring */
int  march_rules(int x, int z);            /* the rules' bits there (0: none dealt) */
void march_title(int set, char *out, int n);   /* "ASH + FEN" */
void march_land(int set, int ring, uint16_t mul[NKR]);   /* hundredths: the land's yield there, rules (as mastered) and ring */
int  march_claim_cost(int x, int z);       /* lanterns */
bool march_goal(int *x, int *z, int *town);   /* D-pad down: where to go to claim (town 0: the nearest open region; 1: the nearest town, to set its work, when short of lanterns in one) */
void march_charter_at(int x, int z, uint16_t raw[NKR], uint16_t prod[NPROD]);   /* what it will ask, once claimed */
int  march_night_open(int x, int z);       /* its nights without a WATCH */
int  march_held(int x, int z);             /* held nights at a live region's town (3: taken), -1 not live */
void march_night_held(int x, int z);       /* a held night there; the third takes it and opens the next circle */
void march_land_text(int set, int ring, char *t, int n);   /* "LAND: WOOD X1 STONE X0.5 ..." */
bool march_claim(int x, int y, int z);     /* pays the network's lanterns; its first keep, a ROAD, is the beacon */
bool march_found(int x, int y, int z, int kind);   /* a keep in a claimed march: its tier, paid from the bag then its store */
int  march_keep_cost_mul(int x, int z, int *tier);   /* hundredths (WILD 150); the march's tier */
keep_t *march_keep(int j);                 /* 0 .. MARCH_KEEPS-1: a live march's keep (on = 0: none) */
void march_keep_work(int j, int work);
int  march_keep_have(int r, int x, int z); /* its march's store there, -1: not in a live march */
void march_see(int x, int z);              /* dealt now, if its ring is open (a BEACON placed there) */
uint8_t *works_prog(int i);                /* keep i's works: hundredths of the next product */
int  keep_draw(int r, int n, bool bag);    /* up to n of raw r from the bag (if bag) and the home keeps' stores: what was taken */
int  keep_stores(int r);                   /* the home keeps' stores */
int  net_raw(int r);                       /* what the roads and settled marches brought, not yet used */
int  march_of_keep(int j);                 /* its live march */
uint16_t *march_store_of(int j);           /* its march's store: NKR raws then NPROD products */
bool march_settled_near(float x, float z, int *d);   /* a settled march's hall: a hub */
int  march_night_add(float x, float z);    /* more Glooms where a claimed march has no WATCH (DARK doubles) */
int  net_have(int r);                      /* r < NKR: a raw; NKR + NP_*: a product (the network's) */
bool net_pay(const uint16_t raw[NKR], const uint16_t prod[NPROD]);   /* the bag, the home stores, the network; all or nothing */
void net_add_raw(int r, int n);
int  works_rate(int i);                    /* keep i's works: hundredths of a product a day */
int  works_reserve(int r);                 /* what open charters ask: works leave it */
int  works_wait(char *what, int n);        /* days the next price waits on the works (what), -1: none set to make it, 0: met */
void marches_dawn(void);                   /* the works, the roads, the settled marches' gifts */
void marches_tick(uint32_t frame);         /* the march you walk into is dealt (if the frontier allows), its HUD */
bool march_hud(char l[3][48], int *col);
uint32_t march_sig(void);
/* the KEEPS tab's march rows: the open ones (claimed, not mastered), then the seen ones */
int  marches_rows(void);
bool march_row(int i, int *set, int *ring, int *sector, int *state, int *x, int *z);   /* state: MS_OPEN seen, MS_LIVE claimed */
void march_charter(int i, uint16_t raw[NKR], uint16_t prod[NPROD]);
bool march_deliver(int i);                 /* the charter paid: the march mastered, its rules once more */
int  march_record(int set);                /* your fewest days to master this kind of land, 0: none */
int  march_days(int i);                    /* days since row i's march was claimed */
int  march_mastered(int rule);
int  marches_claimed(void);
void marches_clear(void);
bool marches_save(void);
size_t marches_size(void);
void marches_load(bool there);
size_t marches_ram(void);

#endif /* LK_MARCHES_H */
