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
enum { SG_NONE, SG_DUNG, SG_SCAT, SG_PRINTS, SG_HOLE, SG_NEST, SG_KILL };
typedef struct { float x, y, z; uint8_t kind, look, dir; } sign_see_t;   /* look: DUNG a big one's, PRINTS in snow, KILL a boar's; dir: PRINTS 0..7 */
void   signs_clear(void);
void   signs_tick(uint32_t frame);
bool   signs_see(int i, sign_see_t *o);   /* i < SIGN_SEE: one there now */
bool   signs_square(int gx, int gz, sign_see_t *o);   /* the sign in a grid square (any place: tests) */
void   signs_kill(float x, float z, bool boar);   /* a fox caught one here */
bool   signs_kill_at(int *x, int *z);     /* a kill 45 game minutes to a day old: where (small.c's crow) */
uint32_t signs_sig(void);                  /* what is there: the view redraws */
size_t signs_ram(void);

#endif /* LK_SIGNS_H */
