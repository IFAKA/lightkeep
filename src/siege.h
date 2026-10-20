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

#endif /* LK_SIEGE_H */
