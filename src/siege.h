/*
 * siege.h - what siege.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SIEGE_H
#define LK_SIEGE_H

/* ---------- the storyteller (siege.c): a siege a night at a keep, its kind from a cycle of eight ---------- */
#define NSIEGE 8
typedef struct { const char *name; int hp, speed, dmg, mul, div; } siege_kind_t;   /* speed in tenths; count = mul x base / div */
extern const siege_kind_t siege_kinds[NSIEGE];
void siege_dawn(void);                    /* the last siege passes; tonight's is announced */
void siege_tick(uint32_t frame);          /* at the besieged keep at night: its Glooms come */
void siege_killed(void);                  /* the player killed one of them */
int  siege_left(void);                    /* still to beat (after kills and the torches' calm) */
int  siege_next(int k);                   /* the kind k after tonight's */
int  siege_left_in_round(void);
bool siege_on(int *keep, int *kind, int *n);   /* tonight's, not yet beaten */
bool siege_hud(char l[3][48], int *col);  /* near the besieged keep */
uint32_t siege_sig(void);
void siege_clear(void);
bool siege_save(void);
size_t siege_size(void);
void siege_load(bool there);
size_t siege_ram(void);

/* ---------- the dark's rules (milestone 13): pure, no world; the game and build/dark call the same code ---------- */
enum { TR_HULK = 1, TR_SWIM = 2, TR_SHADE = 4, DK_KINDS = 8 };       /* a kind is its trait bits */
enum { DEF_OPEN = 0, DEF_WALL = 1, DEF_WATER = 2, DEF_LIGHT = 4 };   /* a defence is the trait that gets past it */
uint32_t dark_rand(uint32_t *s);                       /* xorshift32 */
float dark_unit(uint32_t *s);                          /* 0 <= x < 1 */
int  dark_weak(int def);                               /* the trait beaten by a defence (none at OPEN) */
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
