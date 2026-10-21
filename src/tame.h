/*
 * tame.h - what tame.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TAME_H
#define LK_TAME_H

/* ---------- the dark's tame creatures (tame.c, milestone 13 stage 3) ---------- */
#define TAME_MAX   48                     /* in the world, kept in the cut requests' bytes of M (no save growth) */
#define TAME_TOWN  4                      /* a town's at most */
enum { TJ_MINE, TJ_CARRY, TJ_SCOUT, TJ_REST, TJ_GUARD, NTJ };   /* HULK, SWIMMER, SHADE's jobs; a GLOOM rests; any kind guards */
extern const char *const tame_job_name[NTJ];
void tame_fix(void);                      /* a world loaded or made: an old save's request bytes become no tame */
bool tame_add(int town, int kind);        /* a tame raider to a town (keep slot); false: the town has 4 */
int  tame_of(int town, int idx[TAME_TOWN]);   /* a town's tame creatures (indexes for the calls below; idx may be NULL) */
int  tame_kind(int i);
int  tame_job(int i);
int  tame_nest(int i);                    /* a scout's nest, a guard's mouth (a side) */
void tame_next_job(int i);                /* the next job its traits allow */
void tame_next_nest(int i);
int  tame_scouts(int town);               /* the nests its scouts read: a bit a side */
int  tame_carry(int town);                /* its carriers: a region's roads */
int  tame_guards(int town);               /* the mouths its guards stand at: a bit a side (15: the whole town) */
void tame_dawn(void);                     /* the miners' stone and ore into their towns' stores */
int  tame_total(void);

#endif /* LK_TAME_H */
