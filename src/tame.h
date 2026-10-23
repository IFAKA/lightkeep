/*
 * tame.h - what tame.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TAME_H
#define LK_TAME_H

/* ---------- a town's tame hunters (tame.c, LIFE.md 14): a cat from the mice, a dog from the night ---------- */
#define TAME_MAX   48                     /* in the world, kept in the cut requests' bytes of M (no save growth) */
#define TAME_TOWN  4                      /* a town's at most */
enum { TA_CAT, TA_DOG, NTA };             /* a trapped hunter under 8 kg is a cat; 8 to 60 kg a dog (siege.c) */
enum { TJ_MOUSE, TJ_WARD, TJ_CARRY, TJ_REST, NTJ };   /* a cat takes the mice at its town's store; a dog wards a way or carries a region's road */
extern const char *const tame_job_name[NTJ];
extern const char *const tame_kind_name[NTA];
void tame_fix(void);                      /* a world loaded or made: an older save's bytes become no tame */
bool tame_add(int town, int kind);        /* a tame hunter to a town (keep slot); false: the town has 4 */
int  tame_of(int town, int idx[TAME_TOWN]);   /* a town's tame (indexes for the calls below; idx may be NULL) */
int  tame_kind(int i);
int  tame_job(int i);
int  tame_way(int i);                     /* a warding dog's way (0..7, N clockwise) */
void tame_next_job(int i);                /* the next job its kind does */
void tame_next_way(int i);                /* a warding dog: the next way */
int  tame_wards(int town);                /* the ways its dogs ward: a bit a way */
int  tame_carry(int town);                /* its carrying dogs: a region's roads */
int  tame_cats(int cx, int cz);           /* mousing cats at the towns in the eco cell cx, cz (block >> 5) */
void tame_dawn(void);                     /* a tame whose town is gone goes to one with room */
int  tame_total(void);

#endif /* LK_TAME_H */
