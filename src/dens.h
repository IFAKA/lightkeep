/*
 * dens.h - what dens.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_DENS_H
#define LK_DENS_H

/* ---------- cave life and dens (dens.c, LIFE.md step 10) ----------
 * A cave is zoned by what the sky gives it, computed and never stored: the MOUTH (open sky within 6 blocks sideways, under a roof),
 * the ROOST (a high dark chamber, 4 clear above, with a mouth within 14 blocks along a clear line), the DEEP (the rest).
 * Life in a cave is fed from outside (R12: Poulson & Culver 1969, cave crickets feed out at night and carry it in as eggs,
 * droppings and bodies; bats' guano feeds whole cave faunas, Ferreira & Martins 1999): its food is the cell above's plants and
 * soil, so a cell with none above it has no life under it, and the mouth has more than the roost, the roost than the deep.
 * Dens (R14: the big hunters of a wood den in caves with a small mouth and a warm one, Hayes 1996 on bears, Ciucci & Boitani 1999
 * on wolves) are a hash over the cave mouths, found only by a mouth in a wood: signs come first (bones, prints, a musk stain), and
 * in winter its hunter is in it asleep, in spring it is out hungry. Whether it can harm you is its mass window (life.h). */
enum { CZ_OPEN, CZ_MOUTH, CZ_ROOST, CZ_DEEP };
int  cave_zone(int x, int y, int z);       /* CZ_*: an air cell's zone (CZ_OPEN: not under a roof, or not in the window) */
int  cave_food(int x, int z);              /* what the cell above gives a cave under it: 0 nothing .. 255 (plants x soil) */
int  cave_life(int x, int y, int z);       /* the life a cave cell holds, 0..255: food x the zone's share (mouth 8, roost 5, deep 2 of 8); a den near gives a floor */
bool cave_under(void);                     /* the player is under a roof (a cave): the cave signs, crickets and blind fish are looked for */
#define DEN_G      12                      /* blocks a den's grid square: at most one den each */
#define DEN_N      3                       /* dens kept for the window */
enum { DS_AWAY, DS_ASLEEP, DS_OUT };       /* a den's season: its hunter is away (summer, autumn), asleep in it (winter), out hungry (spring) */
typedef struct { int16_t x, z; uint8_t y, t, warm, trees; } den_t;   /* its mouth's column and floor; its hunter's trait (den_hunter fills it; 0 before); the place's warmth 0..15; trees round 0..12 */
bool dens_square(int gx, int gz, den_t *d);   /* the den in a grid square (any place with the window round it: tests) */
bool dens_mouth(int x, int z, int *size);  /* a cave mouth at this column: cut open 3 or more under the land; *size: the columns of its 5x5 that are open */
int  den_p(int trees, int warm, int size);   /* the chance (of 256) a mouth with a big hunter in its cell is a den: wood, warmth, a small mouth (R14) */
#define DEN_BIG_KG 8.0f                    /* kg a hunter must be to hold a den, a cave's (a fox of 6 kg does not: R14 names the bears and wolves) */
int  den_big_trait(int x, int z, uint32_t h);   /* the cell's bigger hunter kind's trait (the biggest of 6 met: a den goes to the strongest), 0 none */
bool den_hunter(den_t *d);                 /* the big hunter (8 kg or more) the den's cell holds now: its trait into d->t (the den is the place's; its hunter the cell's, which changes by the day) */
int  den_cache(int x, int z);              /* the meat a den's hunter laid by (0..DEN_CACHE_MAX): the cell's usual grazers x DEN_CACHE_MAX, none from a poor cell; found when it falls */
#define DEN_CACHE_MAX 4                    /* pieces of raw meat in a den of a cell with the usual grazers (a boar gives 1-3): a hunter feeds on its cell, the cache is that feeding */
float den_kg(const den_t *d);              /* its hunter's mass */
int  den_state(const den_t *d);            /* DS_* by the place's season now */
bool den_harms(float kg);                  /* a hunter this heavy can hurt you: your mass (70 kg) is in its prey window (life.h) */
int  dens_peek(const den_t **d);           /* the same, read only (for the drawing: it never sweeps) */
int  dens_list(const den_t **d);           /* the dens in the window now (the last pass's); returns how many */
bool den_sign(int x, int z, uint32_t h, sign_see_t *o);   /* a den's sign at this column (bones, prints, a musk stain): signs.c asks for each square */
#define WEB_K_CAVE 12000                   /* of 65536: a cave square's chance of a web is this x life / (life + 60) (a mouth's best about 0.8 of it) */
#define WEB_K_SURF 6000                    /* the same outside, x prey / (prey + 60) */
int  web_prey(int x, int z);               /* outside: the insects a place holds, 0..255 (its plants x soil x warmth), none from a bare or cold one */
bool cave_web(int x, int z, uint32_t h, sign_see_t *o);   /* a cave floor's web round you: an orb at the mouth, a tangle in the roost and deep, by the life; h's low 16 bits the roll */
void dens_sweep(bool on);                /* on during one sweep of cave_food over many squares (signs_sweep): the cells' are kept */
size_t dens_sweep_ram(void);
bool cave_sign(int x, int z, uint32_t h, sign_see_t *o);  /* a cave floor's sign round you (guano, guano life, pale fungus): only when under */
bool den_bed(const den_t *d, float *x, float *y, float *z);   /* where its hunter lies: a few blocks into the roofed floor beside the mouth (true), else the mouth */
void dens_tick(uint32_t frame);
void dens_clear(void);
bool den_wanted(den_t *d);                 /* (mobs.c) a den within 14 blocks of you whose hunter is in it (winter) or out (spring) and not yet put in the world: it, else false */
void den_filled(const den_t *d);           /* (mobs.c) its hunter is in the world (not asked again till the window moves) */
extern int dens_seen, dens_hunters;        /* (tests) dens whose signs were looked at; den hunters put in the world */
size_t dens_ram(void);

#endif /* LK_DENS_H */
