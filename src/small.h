/*
 * small.h - what small.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SMALL_H
#define LK_SMALL_H

/* ---------- small life seen (small.c, ALIVE.md step 3) ----------
 * A few small lives at once round the player, drawn from the place and not saved: the land's birds (the chorus's
 * own, as many as its songs) on the ground or in a tree, flying up as you come; butterflies over flowers on a warm
 * day; fireflies over the grass on a warm summer evening. */
#define SMALL_N    13                      /* at most at once */
#define SMALL_OLD  6                       /* slots 0..5 the birds', butterflies' and fireflies'; 6..11 the kinds of LIFE.md
                                              step 3 on (frog, bat, dragonfly, heron, mouse, cricket), so they never crowd the birds */
#define SMALL_FLEE 10                      /* blocks: a bird flies up as you come this near (a town's land: half) */
#define SMALL_SCOLD 10.0f                  /* a bird scolds a fox this near, and flies */
#define SMALL_HEED  14.0f                  /* the grazers this near the scold heed it */
enum { SK_NONE, SK_BIRD, SK_FLY, SK_GLOW, SK_FROG, SK_BAT, SK_DART, SK_HERON, SK_MOUSE, SK_MOTH, SK_CRICKET, SK_OTTER, SK_N };
                                        /* a bird; a butterfly; a firefly; a frog; a bat; a dragonfly; a heron; a mouse; a moth (at a light, no slot); a cave cricket (dens.c's zones) */
#define SMALL_MED(look) ((look) >> 3 & 3)  /* a LIFE.md kind's medium (LM_*, kinds.h) in its look's bits 3-4; bits 0-2 which one */
typedef struct { float x, y, z; int16_t hx, hz; uint8_t kind, look, wing, who, trunk, medium; } small_see_t;   /* look: a bird's song, a butterfly's colour,
                                           the rest's variant; wing: 0 sitting, 1 up, 2 down; who: which one (kinds.c bird_body);
                                           hx, hz: its spot (its land); trunk: a bird upright on a trunk; medium: LM_* where it is now
                                           (a frog on the bank or in the water, a heron on the shore or wading, a mouse out or in its hole) */
void   small_clear(void);
void   small_tick(uint32_t frame);
void   small_scare(float x, float z);
void   small_put(int x, int z);           /* (tests) a bird sitting here */
void   small_put_as(int x, int z, int song, bool fly);   /* (tests) a bird of this song sitting here, or passing over */      /* something ran here: the birds sitting near fly up */
#define MOTH_PER  4                        /* moths at a light at most */
#define SMALL_SEE (SMALL_N * 3 + 4 * MOTH_PER)   /* what may show: a firefly's place holds three; then the moths at three placed lights and your own */
void   small_put_fly(int x, int z, int look);   /* (tests) a butterfly round here */
void   small_put_otter(int x, int y, int z, int state, int dir, int look);   /* (tests) an otter: state 0 swimming, 1 under, 2 on the bank */
void   small_put_kind(int x, int y, int z, int kind, int medium, int look);   /* (tests) one of a LIFE.md kind here (SK_FROG..) */
void   small_put_moths(int x, int y, int z, int n);   /* (tests) n moths at the light there */
bool   small_see(int i, small_see_t *s);   /* i < SMALL_SEE: one there and showing now */
uint32_t small_sig(void);                  /* where they are: the view redraws */
extern int small_flushes;                  /* birds that flew up (tests) */
/* Frogs (LIFE.md step 6): on banks by water, as many as frog_k gives (wet land, spring, warmth); a walker within 3
   blocks makes one plop in (a sneak 1.2); a break press on its bank within 2 takes it (I_FROG: bait for big fish).
   On a warm spring or summer night they call from the nearest water with frogs (audio.c, small_pond). */
int    frog_k(int x, int z);               /* a bank's chance of a frog a slot of 45 s, per 65536 */
bool   small_frog_at(int x, int z);        /* (tests) a frog sitting on this bank now */
bool   small_frog_take(int x, int y, int z);   /* the break press on block x, y, z: a frog there taken (the caller gives I_FROG) */
int    small_pond(int *x, int *z);         /* the water frogs call from now: 0 none, 1 a river, 2 still water */
extern int small_plops, small_frogs;       /* (tests) frogs that plopped in from you; frogs come on banks */
/* Bats and moths (LIFE.md step 7): moths at a light open to the sky on a warm night (13 C up, all from 18), none in
   rain, half under a bright moon; bats out of the nearest roost (a cave mouth, an old tree) 20-35 game minutes after
   sunset, 5 C up, no rain, feeding a minute or two at a light with moths, over water or over open ground. */
int    small_moths(int x, int z, int r);   /* moths at the placed light nearest x, z within r blocks (fish.c: they fall in) */
int    small_roost_k(int x, int z);        /* a roost there: 2 a cave mouth, 1 an old tree, 0 none */
int    small_roost(int *x, int *z);        /* the roost the night's sweep found (its kind, 0 none) */
extern int small_bats;                     /* (tests) bats that came out */
/* Heron and dragonflies (LIFE.md step 8): a heron stands in the shallows (1-2 deep) where fish_rate is high, most at dawn and
   dusk, strikes now and then (a fish its window holds, a frog on the bank near), flies off slowly as you walk within 14
   blocks (8 creeping); dragonflies hover over water in the sun from 15 C, none in rain or cloud, and dart off ahead of you. */
int    heron_k(void);                      /* a heron's hour now, of 256: dawn and dusk most, none in the dark; 0 for no water life */
uint32_t small_heron_chance(int x, int z, int k);   /* (tests) a cell's chance of a heron in a slot at this spot, of 65536, with the hour's k */
bool   small_heron(int *x, int *z);        /* (tests) the heron standing now: where */
#define OTTER_BASE  4500                   /* a cell's chance a slot, per 65536, at the best hour and a full take (a heron's 3000 and half again: one at a time, shy) */
#define OTTER_RATE  140                    /* fish_rate under which no otter comes: the heron's 40 x (8 kg / 1.5 kg)^0.75 (Kleiber, LIFE.md 6) */
#define OTTER_FULL  256                    /* fish_rate at which a spot is as good as it gets: a 3-deep spot, the most fish_rate gives */
uint32_t small_otter_chance(int x, int z, int k);   /* (tests) a cell's chance of an otter in a slot at this spot, of 65536, with the hour's k */
int    otter_k(void);                      /* (tests) an otter's hour, of 256 */
int    small_otter(int *x, int *z);        /* (tests) the otter now: 0 none, else 1 swimming, 2 under, 3 on the bank; where */
bool   small_otter_takes(int x, int z, float kg);   /* fish.c: a fish landed here; an otter near takes it */
extern int small_otters, small_odives, small_ocatch, small_ohaul, small_otook, small_oflee[2];   /* (tests) otters that came, dives, fish caught, haul-outs, landed fish taken, flees: walked / crept */
extern int small_mice, small_herons, small_darts, small_strikes, small_hflush[2];   /* (tests) mice that came to a store, herons that came, dragonflies that came, strikes that took a fish, flushes: walked / crept */
/* Cave crickets (LIFE.md step 10): under a roof, in the roost and the deep of a cave where its life (dens.c cave_life) is, one to three
   within 3-9 blocks of you on the floor; one hops away 2-3 blocks from your light as you come within 4.5 blocks (2 in the dark). Pale,
   long-legged, no eyes to show. None where the cell above has no food and no den is near. */
extern int small_crickets, small_hops;      /* (tests) crickets that came, that hopped from you */
size_t small_ram(void);

#endif /* LK_SMALL_H */
