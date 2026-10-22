/*
 * small.h - what small.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SMALL_H
#define LK_SMALL_H

/* ---------- small life seen (small.c, ALIVE.md step 3) ----------
 * A few small lives at once round the player, drawn from the place and not saved: the land's birds (the chorus's
 * own, as many as its songs) on the ground or in a tree, flying up as you come; butterflies over flowers on a warm
 * day; fireflies over the grass on a warm summer evening. */
#define SMALL_N    10                      /* at most at once */
#define SMALL_OLD  6                       /* slots 0..5 the birds', butterflies' and fireflies'; 6..9 the kinds of LIFE.md
                                              step 3 on (frog, bat, dragonfly, heron, mouse), so they never crowd the birds */
#define SMALL_FLEE 10                      /* blocks: a bird flies up as you come this near (a town's land: half) */
#define SMALL_SCOLD 10.0f                  /* a bird scolds a fox this near, and flies */
#define SMALL_HEED  14.0f                  /* the grazers this near the scold heed it */
enum { SK_NONE, SK_BIRD, SK_FLY, SK_GLOW, SK_FROG, SK_BAT, SK_DART, SK_HERON, SK_MOUSE, SK_N };
                                        /* a bird; a butterfly; a firefly; a frog; a bat; a dragonfly; a heron; a mouse */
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
#define SMALL_SEE (SMALL_N * 3)            /* what may show: a firefly's place holds three */
void   small_put_fly(int x, int z, int look);   /* (tests) a butterfly round here */
void   small_put_kind(int x, int y, int z, int kind, int medium, int look);   /* (tests) one of a LIFE.md kind here (SK_FROG..) */
bool   small_see(int i, small_see_t *s);   /* i < SMALL_SEE: one there and showing now */
uint32_t small_sig(void);                  /* where they are: the view redraws */
extern int small_flushes;                  /* birds that flew up (tests) */
size_t small_ram(void);

#endif /* LK_SMALL_H */
