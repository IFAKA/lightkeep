/*
 * siege.h - what siege.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SIEGE_H
#define LK_SIEGE_H

/* ---------- the dark at night (siege.c): nests, trails, mouths, raiders, the book ---------- */
#define DK_TOWN_R 10                      /* the town's border: blocks from its BEACON to each mouth */
#define DK_RMAX   10                      /* raiders a trail at most */
#define DK_SLOTS  4                       /* towns whose nests are kept (the last raided) */
enum { DKR_ON = 0x80, DKR_HELD = 0x40 };  /* mob pad3: DKR_ON | held in a trap | side | home << 2 | phase << 4 */
enum { DKP_COME, DKP_ROUND, DKP_IN, DKP_GO };
enum { DKW_WALK, DKW_GONE, DKW_DIE, DKW_FREE };
typedef struct { int16_t x, z; uint16_t day; float nest[4][8], seen[4][8]; uint8_t dusk[4]; } dark_slot_t;   /* dusk: last dusk's DEF_* + 1 (RAM) */
extern const char *const dark_side_name[4], *const dark_def_name[8], *const dark_kind_name[8];
void siege_dawn(void);                    /* the night's book, pay and breeding */
void siege_founded(int t);                 /* a town was founded: the first one gets its old pit (a trap shown) */
void siege_tick(uint32_t frame);          /* at a town at night: its raiders come */
struct mob_s; struct keep_s;
int  siege_raider(struct mob_s *m, float *wx, float *wz, float *sp);   /* a raider's walk: DKW_* */
void siege_killed(struct mob_s *m);
void siege_lost(struct mob_s *m);
bool siege_hud(char l[3][48], int *col);  /* near a town or at a nest */
uint32_t siege_sig(void);
void siege_clear(void);
bool siege_save(void);
size_t siege_size(void);
void siege_load(bool there);
size_t siege_ram(void);
size_t dark_size(void);                   /* the nests: a save's tail */
bool dark_save(void);
void dark_load(bool there);
size_t guards_size(void);                 /* the guarded towns: a save's tail after the nests */
bool guards_save(void);
void guards_load(bool there);
int dark_guarded(int town, int *held, int *mouths);   /* 1 if a whole-guarded town has had a night off-screen; held last, mouths 4 bits a side */
int  dark_rung(int x, int z);             /* a town's rung: blocks from THE START / 128 */
typedef struct { uint8_t defs, lean, push10, sight, flood, deep, rich, base4; } dark_land_t;   /* defs: DEF_* bits allowed; lean: the trait its nests start without; base4: raiders a night over the 4 trails (R x 4 + the trails with one more; 0: home) */
void dark_land(int rules, dark_land_t *o);              /* a region's rules (march_rules bits) as the dark's */
int  dark_r(int x, int z);                /* raiders a night there, the four trails' sum */
int  dark_r_side(int x, int z, int s);    /* raiders down trail s: 3 + rung at home; a region's land and ring */
int  dark_land_at(int x, int z, dark_land_t *l);   /* a town's land; returns its ring (0 home) */
int  dark_land_card(int x, int z, const char *out[8]);   /* the land's rules as lines for the screen; how many */
int  dark_mouth(const struct keep_s *k, int side);   /* DEF_* mask: the mouth's defence(s), read from its blocks */
void dark_nest_xz(const struct keep_s *k, int side, int *x, int *z);
int  dark_tonight(const struct keep_s *k, int side, uint8_t *out);   /* tonight's raiders from that nest: the count */
bool dark_ripe(void);                     /* the last third of the day: ripe eggs show */
bool dark_night(int *keep, int *bites, int *left);
int  dark_trap(int s);                    /* tonight's catch in trail s's trap: kind + 1, 0 none */
const dark_slot_t *dark_slot(int keep);   /* the town's nests, if kept */
void dark_book_sums(int *nights, int *held, float *luck, float *choices);
int  dark_edge(void);                     /* the rung the last 10 nights held about half at, -1 none yet */
int  dark_town(void);                    /* the town the NIGHTS tab shows (a keep slot), -1: none */
int  dark_lines(char l[][48], int max);   /* the NIGHTS tab's lines (menus_goals.c draws them): the count */

/* ---------- the dark's rules (milestone 13): pure, no world; the game and build/dark call the same code ---------- */
enum { TR_HULK = 1, TR_SWIM = 2, TR_SHADE = 4, DK_KINDS = 8 };       /* a kind is its trait bits */
enum { DEF_OPEN = 0, DEF_WALL = 1, DEF_WATER = 2, DEF_LIGHT = 4 };   /* a defence is the trait that gets past it */
uint32_t dark_rand(uint32_t *s);                       /* xorshift32 */
float dark_unit(uint32_t *s);                          /* 0 <= x < 1 */
int  dark_weak(int def);                               /* the trait beaten by a defence (none at OPEN) */
int  dark_stopper(int kind, int def);                  /* the first defence of a mask that holds the kind (OPEN: none) */
bool dark_pass(int kind, int def);                     /* the trait that gets past, and none weak to it */
int  dark_eggs(int kind);                              /* laid if it reached a store: 4, 3, 2, 1 by traits */
float dark_leak(const float mix[DK_KINDS], int def);   /* the share of a mix that passes */
int  dark_draw(const float nest[DK_KINDS], uint32_t *s); /* one raider from a nest, by its mix */
void dark_lay(int kind, float born[DK_KINDS], uint32_t *s); /* its eggs; each flips a trait 1 in 16 */
void dark_breed(float nest[DK_KINDS], const float born[DK_KINDS], float cap); /* grow a quarter, add, scale to cap */
void dark_drift(float nests[4][DK_KINDS]);             /* 5% of each nest to the next round the town */
void dark_book(const float seen[4][DK_KINDS], const uint8_t *draw, const uint8_t *trail, int n,
               const int *defs, int ndefs, int bites, float *luck, float *choices);

#endif /* LK_SIEGE_H */
