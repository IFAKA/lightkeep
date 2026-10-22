/*
 * kinds.h - what kinds.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_KINDS_H
#define LK_KINDS_H

/* ---------- a wild one's body, coat and voice from its genes (kinds.c) ----------
 * A wild grazer or hunter is drawn from its cell (eco.c): its trait (gene, 0 small .. 255 big) and its birthplace
 * (home: cold << 4 | wet, 0..15 each). Its looks follow the rules animals follow: bigger in the cold (Bergmann),
 * shorter ears and legs in the cold (Allen), darker where wet, pale where dry (Gloger), the coat of its ground and
 * white in a cold land's winter (moulting by day length), a light belly (countershading), eyes to the side on a
 * grazer, to the front on a hunter; a pet's coat is patched with white (domestication). */
#define KIND_W 16                          /* the most texels a wild one is, across and up (8 a block) */
#define KIND_H 16
#define KIND_TYPICAL_HOME (7 << 4 | 8)     /* a mild, middling land: the album's and a pet's */
typedef struct {
    uint8_t w, h, legs;                    /* texels; the bottom rows that are legs (a sitting pet tucks them under) */
    int8_t  hx, hy;                        /* where a hat goes (texels; hy < 0 above the top row) */
    uint8_t rgb[6][3];                     /* a body, b belly, c eye, d dark points, e legs, f the body's shadow side */
} kind_look_t;
/* One skeleton (body, neck, head, ears or horns, legs, tail) whose parts the land sets, so a body plan comes out of
   where a kind lives: a grazer's small kind hops, or digs where the land is cold and open; its big kind runs on long
   legs on dry open ground, browses with a long neck where it is middling, roots in a wet wood; a hunter pursues in
   the open and stalks in a wet wood. The plan is the land's, the size the gene's. */
enum { KP_HOPPER, KP_DIGGER, KP_RUNNER, KP_BROWSER, KP_ROOTER, KP_PURSUER, KP_STALKER, KP_N };
extern const char *const kind_plan_name[KP_N];   /* on screen: BUNNY, MARMOT, GAZELLE, DEER, BOAR, FOX, WILDCAT */
int  kind_plan(int type, int home);        /* a land's main plan (its most) */
int  kind_trait(int type, int gene, int home);   /* a wild one's body trait (one of its land's two kinds, a little off it);
                                              home | (1 + trait) << 8: the trait it was born with (mob_t body) */
int  kind_trait_in(int type, int gene, int home, int shift);   /* the same, the second kind's share shift quarter-logits
                                              off the land's (eco_body: the cell's) */
int  kind_body(int type, int gene, int home);    /* its own plan, from that trait */
int  kind_typical(int type);               /* the album's and a pet's home: a bunny's, a boar's, a fox's own plan */
bool kind_drawn(int type);                 /* a type whose looks come from here (the grazers, the hunter) */
int  kind_home(int x, int z);              /* the birthplace code of a block: cold << 4 | wet */
void kind_look(int type, int gene, int home, int season, bool pied, kind_look_t *k);
void kind_paint(int type, int gene, int home, bool pied, int frame, uint8_t *px);   /* frame 0 still, 1-2 a step, 3 the blink; k.w x k.h */
void kind_size(int type, int gene, int home, float *bw, float *bh);   /* in blocks */
int  pet_gene(const pet_t *p);             /* a pet's gene: from its name (the save has no room for one) */
/* Its call: semitones off its kind's own (lower the bigger, f ~ M^-0.4; higher the young), and *open, how open its
   land is (0 a wet forest: lower, purer .. 15 dry open ground: higher, buzzier; the acoustic adaptation). */
int  kind_voice(int type, int gene, int home, bool young, int *open);

/* ---------- a wild one's life from its mass (kinds.c) ----------
 * Its gene is its body mass on a log scale (eco.c: 0 is 0.1 kg, 255 is 500 kg), what its land's food, cold and
 * hunters made of it (build/eco). What it does follows from that mass by the rules animals follow (build/fauna):
 * a grazer under KIND_SMALL_KG is a small kind (hops or digs, eats seeds and flowers, runs silent, is too quick to
 * strike), over it a big one (runs, browses or roots, eats wheat and apples, snorts, gives meat); its speed is a
 * running animal's of that mass (Hirt 2017), it runs from you sooner the bigger it is (Stankowich 2008) and for
 * longer, it takes more blows (M^1/4), the big ones of open land keep together (Jarman 1974); a hunter takes prey
 * under half its mass while it is small and its own size past 21 kg (Carbone 1999), and is named for its size. */
#define KIND_SMALL_KG 7.0f
float kind_kg(int gene);
int  kind_type(int gene);                  /* a grazer of this gene: MOB_BUNNY (a small kind) or MOB_BOAR (a big one) */
float kind_speed(int type, int gene);      /* its running speed against its kind's usual (1 at KIND_*_KG) */
float kind_wary(int gene);                 /* how near a grazer lets you walk before it runs (blocks) */
int  kind_flee(int type, int gene);        /* how long it runs (frames) */
int  kind_hp(int type, int gene);
bool kind_takes(int hunter, int prey, bool weak);   /* a hunter of gene hunter goes after one of gene prey (weak: young or old) */
int  kind_herd(int gene, int home);        /* how many keep together (1 alone) */
const char *kind_called(int type, int gene, int home);   /* on screen: its plan's, a hunter's by its size */

/* ---------- one mass scale for all life (kinds.c, LIFE.md section 4) ----------
 * Plant, fungus, worm, frog, fish, bird or deer: a living thing's mass is one byte m, 1 mg (0) to 500 kg (255) on a
 * log scale, about 8% a step; kind_kg's gene stays its window from 0.1 kg (life_m(kind_kg(g)) carries it over). Its
 * rates come from that mass and the warmth (Brown et al. 2004): it lives as M^1/4 and goes about its life as M^-1/4,
 * and a cold-blooded one slows with the cold by the Boltzmann factor; its numbers fall as M^-0.58 within a group
 * (Pedersen et al. 2017); when it is out follows its mass and the warmth; it eats a window of masses below its own
 * (Williams & Martinez 2000, Brose et al. 2006). build/fauna checks the exponents (R2, R3) and the windows. */
enum { LM_SOIL, LM_GROUND, LM_WATER, LM_AIR };   /* medium: where it moves */
enum { LH_DAY, LH_DUSK, LH_NIGHT, LH_REST };     /* hour: when it is out (rest: too cold to be out at all) */
#define LIFE_OFF_LAND  1.5f                /* a lone hunter's prey centre, decades under its own mass, on land */
#define LIFE_OFF_WATER 2.0f                /* and in water (bigger ratios in fresh water, Brose et al. 2006) */
#define LIFE_HALF      1.0f                /* half the window's width, decades (2 in all) */
float life_kg(int m);                      /* m 0..255 as kg: 1 mg .. 500 kg */
int   life_m(float kg);                    /* the nearest m of a mass (clamped) */
float life_years(float kg, float warm_c, bool cold);   /* how long one lasts (warm_c: the place's warmth, cold: cold-blooded) */
float life_pace(float kg, float warm_c, bool cold);    /* how fast it lives (feeds, grows, breeds) against a 1 kg warm-blooded one's */
float life_density(float kg);              /* how many to a km^2 within a group of like ones */
int   life_hour(float kg, float warm_c, bool cold);    /* LH_* */
void  life_window(float kg, int medium, int group, float *lo, float *hi);   /* its prey, log10 kg */

/* ---------- small life's bodies (kinds.c) ----------
 * No fixed bird species: a bird's song is its way of life (a ground feeder's sweep, a woodpecker's drum, a crow's
 * caw), and its body comes from that way and its land (build/fauna): heavier in the cold (Bergmann, within a way of
 * life), more pointed wings in open and cold, seasonal land and rounder in a warm wood (the hand-wing index, Sheard
 * et al. 2020), darker where wet and lighter where warm, lighter again in the bitter cold (Delhey et al. 2019), a
 * little the colour of its ground (olive in a wood, buff in the open). A butterfly is darker the colder its land
 * (Zeuss et al. 2014); a firefly flashes slower the colder the night. */
typedef struct { float kg, len; uint8_t r, g, b, wing, tail; } bird_t;   /* len: blocks, beak to tail; wing: 0 round ..
                                                                            15 pointed; tail: 0 short .. 2 long */
void bird_body(int song, int x, int z, unsigned who, bird_t *b);   /* who: which one (a little off its land's) */
void fly_rgb(int look, int x, int z, uint8_t *rgb);   /* a butterfly's wings: look 0..3 one of its land's two hues */
int  glow_period(int x, int z);            /* frames from one flash of a firefly there now to the next */

#endif /* LK_KINDS_H */
