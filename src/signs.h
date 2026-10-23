/*
 * signs.h - what signs.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SIGNS_H
#define LK_SIGNS_H

/* ---------- signs of life (signs.c, ALIVE.md step 5) ----------
 * What lived and happened, on the ground round the player, drawn from the living land (eco.c) and not saved: the
 * grazers' dung (more where they are many and where it is dry, so it lasts), a fox's scat on a raised spot, prints in
 * snow or mud, a warren's holes at the foot of a slope, a nest under a crown, and where a fox caught something its
 * fur for two days (a crow comes to it). */
#define SIGN_G    2                        /* blocks a grid square: at most one sign each */
#define SIGN_R    6                        /* grid squares out from the player's (12 blocks) */
#define SIGN_GRID ((2 * SIGN_R + 1) * (2 * SIGN_R + 1))
#define SIGN_SEE  (SIGN_GRID + 1)          /* and the kill */
enum { SG_NONE, SG_DUNG, SG_SCAT, SG_PRINTS, SG_HOLE, SG_NEST, SG_KILL, SG_WORM, SG_BONES, SG_MUSK, SG_GUANO, SG_PALE };   /* BONES, MUSK: at a den's mouth (dens.c); GUANO, PALE: on a cave floor */
typedef struct { float x, y, z; uint8_t kind, look, dir; } sign_see_t;   /* look: DUNG a big one's, PRINTS in snow, KILL a boar's; dir: PRINTS 0..7 */
void   signs_clear(void);
void   signs_tick(uint32_t frame);
bool   signs_see(int i, sign_see_t *o);   /* i < SIGN_SEE: one there now */
bool   signs_square(int gx, int gz, sign_see_t *o);   /* the sign in a grid square (any place: tests) */
void   signs_kill(float x, float z, bool boar);   /* a fox caught one here */
bool   signs_kill_at(int *x, int *z);     /* a kill 45 game minutes to a day old: where (small.c's crow) */
uint32_t signs_sig(void);                  /* what is there: the view redraws */
size_t signs_ram(void);

/* ---------- worms (signs.c, LIFE.md step 5) ----------
 * Earthworms come up on wet ground: in rain and on soaked ground after it, most at night and dawn, more on rich soil
 * and under a crown's leaf fall, none on dry, frozen or snowed ground or by a torch. A field like the signs (a hash a
 * grid square and a time slot, nothing stored but the last few taken). The break press on one picks it up (I_WORM,
 * bait: fish.c); digging rich soil turns one up; thrushes and crows come down to worm ground (small.c). */
#define WORM_R    4                        /* grid squares out (8 blocks) they show in */
#define WORM_GRID ((2 * WORM_R + 1) * (2 * WORM_R + 1))
bool   worms_square(int gx, int gz, sign_see_t *o);   /* the worm in a grid square now (look: 1 all out, in rain) */
bool   worms_see(int i, sign_see_t *o);   /* i < WORM_GRID: one there now round the player */
void   worms_only(const sign_see_t *o);    /* (tests) only this worm shown (NULL: none), till worms_field() */
void   worms_field(void);
int    worms_soil(int x, int z);           /* how rich in worms the soil is: 0..255 */
int    worms_wet(void);                    /* where the player is: 0 none come up, 1 soaked ground, 2 rain */
bool   worm_take(int x, int y, int z);     /* the break press on block x, y, z: a worm on it picked up (the caller gives I_WORM) */
bool   worm_dig(int b, int x, int y, int z);   /* a dug ground block b at x, y, z turned up a worm (the caller gives it) */
bool   worms_near(int lo, int hi, int *x, int *y, int *z);   /* worm ground lo..hi blocks off the player: where one is, y the ground's top (small.c's birds) */

#endif /* LK_SIGNS_H */
