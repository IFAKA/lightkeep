/*
 * eco.h - what eco.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_ECO_H
#define LK_ECO_H

/* ---------- the living land (eco.c, ECOLOGY.md) ----------
 * The land is cells of ECO_C x ECO_C blocks, each with plants, litter, nutrient, fungus and two kinds each of grazers
 * and hunters (a count and a trait: 0 small and quick .. 255 big and furry). The 3x3 cells round the player live by
 * the model's rules day by day; a far one is its climate's settled year (eco_year.h) and the time since its last
 * fire, and a cell the player left fades back to that over the days. What spawns is drawn from the cell. */
#define ECO_C     32                       /* blocks a cell */
#define ECO_MEM   8                        /* cells the player left kept as they were left (not saved) */
#define ECO_FADE  17                       /* game days a left cell takes to come back two-thirds of the way */
enum { EK_GRAZER, EK_HUNTER };
void eco_clear(void);                      /* a new world or one loaded: every cell its climate's */
void eco_tick(void);                       /* the live cells: a model day each 4 game days / 15 */
int  eco_count(int x, int z, int kind);    /* the cell's grazers or hunters: 128 the land's usual (over every climate) */
int  eco_trait(int x, int z, int kind, uint32_t r);   /* a trait drawn from the cell's kinds by their heads (r: random); | 256: the bigger kind */
float eco_mass_kg(float t);                /* a trait (0..1) as a body mass: 0.1 kg to 500 kg on a log scale */
int  eco_plants(int x, int z);             /* its plants against its climate's settled ones today: 128 the same */
int  eco_soil(int x, int z);               /* its soil's nutrient (what the rot gives back): 0 none .. 255 rich */
int  eco_rot(int x, int z);                /* its fungus: 0 none .. 255 thick */
void eco_poke(int x, int z, int dp, int rot);   /* a test: a live cell's plants dp codes off its settled (INT16_MIN: as
                                           they are) and its fungus code (-1: as it is) */
void eco_killed(int x, int z, int kind, int trait);   /* the player took one: the cell has one fewer of the nearest kind */
int  eco_body(int x, int z, int role);     /* how far the cell's share of its land's second body kind has moved (quarter
                                              logits, 0 the land's; role 0 small grazer, 1 big, 2 hunter): kinds.c kind_trait_in */
size_t eco_ram(void);

#endif /* LK_ECO_H */
