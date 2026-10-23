/*
 * ruins.h - what ruins.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_RUINS_H
#define LK_RUINS_H

/* ---------- the frontier (ruins.c): a ruin on the land, a fork to its chest (the room, the pit), a trap ---------- */
#define RUIN_SPACING 8                     /* cells (DCELL) a side of a ruin's region: one try a region */
#define RUIN_SEP     3                     /* cells at least between two ruins' cells */
typedef struct {
    int16_t cx, cz;                        /* its cell (DCELL) */
    int     x0, z0, y0;                    /* the footprint's corner; y0: the floor */
    uint8_t rot, depth, prow, gap, trap, den, price, open, flip;   /* trap: its damage, 0 none; price: the gate's iron */
    uint32_t h;
} ruin_t;
enum { RW_ROOM = 1, RW_PIT = 2, RW_GATE = 4 };   /* the ways standing (ruin_t.open); the rest fell in */
enum { RP_HALL, RP_WALL, RP_DOOR, RP_ROOM, RP_SMALL, RP_PIT, RP_PILLAR, RP_CHEST, RP_CORR, RP_GATE };
bool ruin_in_cell(int cx, int cz, ruin_t *r);
bool ruin_at(int x, int z, ruin_t *r);
void ruin_world(const ruin_t *r, int lx, int lz, int *x, int *z);   /* local to the world */
bool ruin_local(const ruin_t *r, int x, int z, int *lx, int *lz);  /* the world to local: in its footprint */
int  ruin_part(const ruin_t *r, int lx, int lz);                   /* an RP_ */
void ruin_column(int x, int z, uint8_t *c);                        /* world.c: built into a column */
int  ruin_in(int x, int y, int z);                                 /* the part at a block, -1: not in a ruin */
int  ruin_left(const ruin_t *r);                                   /* its room's hunters still to beat (den: the land's pack there) */
bool ruin_sprung(const ruin_t *r);                                 /* its trap gone (or none) */
bool ruin_chest(int x, int y, int z, loot_t *out, int *n);         /* a ruin's chest: its loot */
void ruin_touch(int x, int y, int z, bool pick);   /* opened or hit: the trap goes off, or a pickaxe disarms it (the richer half breaks) */
void ruin_tick(uint32_t frame);
void ruin_killed(void);
bool ruin_holds(int x, int y, int z);      /* its shell: no digging (survival) */
bool ruin_no_place(int x, int y, int z);   /* the pit: no blocks (toasts why) */
bool ruin_gate_use(int x, int y, int z);   /* the gate used: paid and opened, or its price told */
bool ruin_hud(char l[3][48], int *col);
uint32_t ruin_sig(void);
void ruins_clear(void);
bool ruins_save(void);
size_t ruins_size(void);
void ruins_load(bool there);
size_t ruins_ram(void);

#endif /* LK_RUINS_H */
