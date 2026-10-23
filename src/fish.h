/*
 * fish.h - what fish.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_FISH_H
#define LK_FISH_H

/* ---------- fish and fishing (fish.c, ALIVE.md step 10) ----------
 * Fish live in the water from its own conditions (depth, cover, warmth, the hour), no fixed kinds: a fish is a size,
 * bigger in deeper water. They show as rings where they rise, most at dusk. A rod casts a bob where you aim; a fish
 * nibbles, then takes (the bob goes under): strike then. Hooked, it runs against the line's tension: reel while it
 * rests, let it run, turn your view away from its run to tire it. Not saved but the best fish and the count. */
#define FISH_CAST   16                     /* blocks a cast reaches */
#define FISH_LINE   40                     /* blocks of line: a fish that takes it all breaks it */
#define FISH_RINGS  4                      /* rises seen at once */
#define FISH_BASE_S 90                     /* seconds a bite takes at a usual spot (deep, open, the warmth's best, by day) */
enum { FS_IDLE, FS_FLY, FS_WAIT, FS_NIB, FS_HOOK };   /* the line: in, flying, out, a fish at it, a fish on */
enum { FV_RING, FV_BOB, FV_FISH, FV_SHADOW, FV_SWIM, FV_SCHOOL, FV_TADS, FV_STRIDER, FV_CRAY, FV_BLIND };   /* what shows (fish_see); SWIM, SCHOOL: fish seen in clear water; TADS: tadpoles; STRIDER: a water strider; CRAY: a crayfish on the bed; BLIND: a blind white fish in a cave's deep water (dens.c, LIFE.md 10) */
typedef struct { float x, y, z, s; uint8_t kind, look, dir, seed; } fish_see_t;   /* s: size in blocks; look: a ring's age (of
                                           48), the bob 0 floating 1 dipped 2 under, a fish 1 running; SWIM, SCHOOL: the depth
                                           | how many << 4; dir: its heading (256ths of a turn); seed: a school's shape */
typedef struct {                       /* what a player reads (tests) */
    int st, gene, take, dip, run, nib;
    float fx, fz, line, ten, stam, vx, vz;
} fish_info_t;

void   fish_clear(void);
void   fish_tick(uint32_t frame, bool rod);     /* every frame of play; rod: a rod in hand (else the line comes in) */
bool   fish_use(bool pressed, bool held, bool usable);   /* the use button with a rod: cast, strike, reel; false: not fishing
                                           (usable: the aim is on something use does) */
bool   fish_hooked(void);                  /* a fish on: the use button reels */
bool   fish_waiting(void);                 /* the bob on the water */
bool   fish_baited(void);                  /* bait on the hook */
int    fish_bait(void);                    /* what is on the hook: 0 none, 1 a worm, 2 a frog, 3 a crayfish */
void   fish_pin(int x, int z, int pad);   /* (tests) a strider (2) or crayfish (3) kept in view at this water (0: none) */
bool   blind_square(int gx, int gz, int py, int *x, int *z, int *top);   /* (tests) the blind fish in a grid square of a cave's deep water now, for a player at level py: its column and surface y */
bool   crayfish_take(int x, int y, int z); /* the break press on block x, y, z: a crayfish in that column's shallows taken (the caller gives I_CRAYFISH) */
#define FISH_BAIT_K 512                    /* a worm on the hook: bites per 256 of a bare one's (fish.c) */
int    fish_depth(int x, int z, int *top); /* water blocks under the surface (0: none, ice on it), the surface's y */
int    fish_rate(int x, int z);            /* bites there now, per 256 of a usual spot's */
int    fish_stock(int x, int z);           /* the same with no scared spot counted (an otter's or heron's own taking does not drive them off) */
void   fish_otter_at(int x, int z);        /* an otter fishing there: the bites within 4 blocks drop to a quarter for SPOOK_T (40 s) after the last dive */
int    fish_rise_k(void);                  /* rises by the hour, per 256 of the day's */
float  fish_kg(int gene);                  /* a fish's mass by its size (gene 0..255: 20 g .. 10 kg) */
bool   fish_see(int i, fish_see_t *o);     /* i < FISH_SEE */
#define FISH_SHOW 10                       /* fish seen in the water at once: the nearest */
#define FISH_SEE (FISH_RINGS + 2 + FISH_SHOW)
bool   fish_line(float *x, float *y, float *z, float *ten, float *slack);   /* the line's end, its tension 0..1, its slack in blocks */
void   fish_info(fish_info_t *o);
uint32_t fish_sig(void);                   /* what shows: the view redraws */
extern int fish_caught, fish_lost;         /* (tests) */
extern uint16_t fish_best_g, fish_count;   /* the best fish in grams and how many landed: saved */
size_t fish_ram(void);
size_t fish_size(void);
bool   fish_save(void);
void   fish_load(bool there);
void   fish_ring_at(float x, float z, int big);   /* (tests) a rise there */
int    fish_keep(int gene, uint32_t r);   /* raw fish kept from a landed one (the wild food rule) */
int    fish_gene(int d, uint32_t h);   /* a fish's size at depth d, by the dice h */
void   fish_hook_at(float x, float z, int gene);   /* (tests) a fish of that size on the line there */
bool   fish_square(int gx, int gz, int slot, int *x, int *z, int *gene);   /* (tests) the fish seen in a 2x2 grid square, its
                                           block and size, in a slot of 30 s (-1: now) */

#endif /* LK_FISH_H */
