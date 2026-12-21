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
enum { SG_NONE, SG_DUNG, SG_SCAT, SG_PRINTS, SG_HOLE, SG_NEST, SG_KILL, SG_WORM, SG_BONES, SG_MUSK, SG_GUANO, SG_PALE, SG_WEB, SG_SPRAINT, SG_SLIDE };   /* SPRAINT, SLIDE: an otter's, on a bank by fish water; BONES, MUSK: at a den's mouth (dens.c); GUANO, PALE: on a cave floor; WEB: a spider's (webs, below) */
typedef struct { float x, y, z; uint8_t kind, look, dir; } sign_see_t;   /* look: DUNG a big one's, PRINTS in snow, KILL a boar's; dir: PRINTS 0..7 */
void   signs_clear(void);
void   signs_tick(uint32_t frame);
#define SIGN_CACHE 16                      /* the signs kept (signs_refresh; most seen in 3 worlds of 3000 frames: 12) */
void   signs_refresh(void);               /* once a frame (signs_tick): redo one eighth of the squares */
#define SIGN_RAIDS 3                       /* bites whose marks stay (mobs.c raid makes no more a night) */
void   signs_raid(int x, int y, int z, int dir);   /* a crop bitten here: its marks stay until the next dusk */
void   signs_raid_clear(void);
bool   signs_cached(int i, sign_see_t *o);   /* i <= SIGN_CACHE + SIGN_RAIDS: the kept ones, the kill, the bites (PRINTS, look 3) */
void   signs_sweep(bool on);              /* on while one caller asks signs_see for every i, nothing changing between: cell counts are kept */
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

/* ---------- webs (signs.c, dens.c; LIFE.md 5.1, step 10) ----------
 * A web is a sign of the insects a place holds: orb webs where the air is full of them (a cave's mouth; a wood's edge, between leaf
 * and branch; low in grass), sheet and tangle webs in a cave's roost and deep. The density follows the prey: the food of the cell above
 * (cave_life under a roof, web_prey outside) is its share of the squares, none where there is none. A field like the worms: a hash of a
 * grid square, nothing stored but the last few broken. Walking through one breaks it (the spider drops on its thread and runs off); it
 * is back after a day and a bit (64ths of a day, a hash of the square on top). Never solid, never harmful. look: WEB_* bits; dir: its size. */
#define WEB_R      4                       /* grid squares out (8 blocks) they show in */
#define WEB_KEEP   16                      /* the most webs kept in view at once (a few: about 1 square in 80 has one outside, 1 in 60 in a cave) */
#define WEB_GRID   ((2 * WEB_R + 1) * (2 * WEB_R + 1))
#define WEB_TANGLE 1                       /* look: a sheet/tangle web (the deep's), else an orb */
#define WEB_SPIDER 2                       /* its spider sits at the hub */
#define WEB_MOTH   4                       /* a moth caught in it */
#define WEB_SURF   8                       /* outside (dew can wet it) */
#define WEB_LOW    16                      /* low in grass: small */
#define WEB_REBUILD 64                     /* 64ths of a day a broken web stays gone (and up to 31 more, by its square's hash) */
bool   webs_square(int gx, int gz, sign_see_t *o);   /* the web in a grid square now (any place with webs on: tests) */
bool   webs_see(int i, sign_see_t *o);    /* i < WEB_GRID: one there now round the player */
int    webs_near(sign_see_t *out);        /* the webs round the player (up to WEB_KEEP, found a few times a second): the draw's and the tick's */
bool   webs_run(sign_see_t *o, float *top);   /* a startled spider: look 0 on its thread (top: where the thread hangs from), 1 running; dir its legs' step */
bool   webs_dewy(void);                    /* the outside webs are wet: dawn, no rain */
bool   webs_night(void);                   /* a moth stays caught outside only at night */
int    webs_on(void);                      /* where the player is: 0 none (too cold, rain), 1 outside, 2 in a cave */
void   webs_break(int gx, int gz);         /* (tests) the web there broken now, as walking through it */
extern int webs_seen, webs_broken, webs_nospider, webs_prey_force;   /* (tests) webs walked by; webs walked through; 1: no spider at any hub; the prey outside, 0..255, -1 the place's own */

#endif /* LK_SIGNS_H */
