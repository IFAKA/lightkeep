/*
 * life.h - one mass scale for all life and the rates and links that follow from it (LIFE.md sections 4 and 6).
 * Static inline, so the game (through kinds.h) and the offline web (hal/hal_eco.c) use the same rules.
 *
 * Plant, fungus, worm, frog, fish, bird or deer: a living thing's mass is one byte m, 1 mg (0) to 500 kg (255) on a
 * log scale, about 8% a step; kind_kg's gene stays its window from 0.1 kg (life_m(kind_kg(g)) carries it over). Its
 * rates come from that mass and the warmth (Brown et al. 2004): it lives as M^1/4 and goes about its life as M^-1/4,
 * and a cold-blooded one slows with the cold by the Boltzmann factor; its numbers fall as M^-0.58 within a group
 * (Pedersen et al. 2017); when it is out follows its mass and the warmth; it eats a window of masses below its own
 * (Williams & Martinez 2000, Brose et al. 2006) where it meets them. build/fauna checks the rates (R2, R3), build/eco
 * the web they make (R4, R5).
 */
#ifndef LK_LIFE_H
#define LK_LIFE_H
#include <math.h>
#include <stdbool.h>

enum { LM_SOIL, LM_GROUND, LM_WATER, LM_AIR };   /* medium: where it moves (a kind may live in more than one: a mask) */
enum { LH_DAY, LH_DUSK, LH_NIGHT, LH_REST };     /* hour: when it is out (rest: too cold to be out at all) */
#define LIFE_OFF_LAND  1.5f                /* a lone hunter's prey centre, decades under its own mass, on land */
#define LIFE_OFF_WATER 2.0f                /* and in water (bigger ratios in fresh water, Brose et al. 2006) */
#define LIFE_OFF_INV   0.5f                /* an invertebrate hunter: prey nearer its own size (a beetle on a worm, Brose et al. 2006) */
#define LIFE_HALF      1.0f                /* half the window's width, decades (2 in all) */
#define LIFE_DEC       8.69897f            /* log10(500 kg / 1 mg): the decades m spans */

static inline float life_kg(int m) { return 1e-6f * powf(10, LIFE_DEC * (float)(m < 0 ? 0 : m > 255 ? 255 : m) / 255.0f); }
static inline int life_m(float kg)                 /* the nearest m of a mass (clamped) */
{
    int m = (int)lroundf(255.0f * (log10f(kg) + 6) / LIFE_DEC);
    return m < 0 ? 0 : m > 255 ? 255 : m;
}

/* The metabolic theory of ecology (Brown et al. 2004): B = B0 M^3/4 e^(-E/kT), so times go as M^1/4 and rates as
   M^-1/4; a cold-blooded one's body is the place's warmth, so its rates follow e^(-E/kT) with E = 0.65 eV (a Q10 near
   2.5), taken against 20 C. A warm-blooded 1 kg one lasts about 8 years (a 20 g mouse 3, a 100 kg deer 25).
   warm_c: the place's warmth; cold: cold-blooded. Pace: how fast it lives (feeds, grows, breeds), 1 a 1 kg warm one. */
static inline float life_boltz(float warm_c) { return expf(0.65f / 8.617e-5f * (1 / 293.15f - 1 / (273.15f + warm_c))); }
static inline float life_years(float kg, float warm_c, bool cold) { return 8.0f * powf(kg, 0.25f) / (cold ? life_boltz(warm_c) : 1); }
static inline float life_pace(float kg, float warm_c, bool cold) { return powf(kg, -0.25f) * (cold ? life_boltz(warm_c) : 1); }
/* Within one group density falls as M^-0.58 (Pedersen et al. 2017; Damuth's -0.75 is across groups): 100 a km^2 at
   1 kg, a 60 kg deer 9, a 20 g mouse 970 (10 a hectare). */
static inline float life_density(float kg) { return 100.0f * powf(kg, -0.58f); }

/* When it is out. A cold-blooded one is not out under 13 C (frogs fall silent, R10) and needs the sun to be warm under
   18 C; warmer, the small ones come out at night (frogs, moths) and the big ones bask by day. A warm-blooded one under
   1 kg hides from its hunters by day; a middling one feeds at dusk and dawn; one past 100 kg must feed so long it is
   out by day too and has little to hide from (Owen-Smith 1988). (Birds, which flee by flying, are out by day: the web
   gives fliers their own hour.) */
static inline int life_hour(float kg, float warm_c, bool cold)
{
    if (cold) return warm_c < 13 ? LH_REST : warm_c < 18 || kg >= 1 ? LH_DAY : LH_NIGHT;
    return kg < 1 ? LH_NIGHT : kg < 100 ? LH_DUSK : LH_DAY;
}

/* Who eats whom from one axis (Williams & Martinez 2000): a hunter eats one unbroken window of masses, centred some
   decades under its own, wider apart in water and nearer for an invertebrate (Brose et al. 2006); a group takes bigger prey than one alone (Tsai et
   al. 2016), the window's top up by log10 of its size. A 6 kg fox: 0.02-1.9 kg; a pack of five 40 kg wolves to 60 kg.
   lo, hi: log10 kg. */
static inline void life_window(float kg, int medium, int group, bool inv, float *lo, float *hi)
{
    float c = log10f(kg) - (inv ? LIFE_OFF_INV : medium == LM_WATER ? LIFE_OFF_WATER : LIFE_OFF_LAND);
    *lo = c - LIFE_HALF;
    *hi = c + LIFE_HALF + log10f((float)(group < 1 ? 1 : group));
}

/* Where two meet (masks of 1 << LM_*): in a medium they share, a flier coming down to the ground, and one on the ground
   at what comes up from the soil (a worm after rain); in water if both are in it (the water's wider window). When two
   meet: the same hour, or either at dusk, where day and night overlap. */
static inline int life_meet(int hm, int pm)        /* -1 never, else the medium they meet in */
{
    int both = hm & pm;
    if (both & 1 << LM_WATER) return LM_WATER;
    if (both) return both & 1 << LM_GROUND ? LM_GROUND : both & 1 << LM_AIR ? LM_AIR : LM_SOIL;
    if (hm & 1 << LM_AIR && pm & 1 << LM_GROUND) return LM_GROUND;
    if (hm & 1 << LM_GROUND && pm & 1 << LM_SOIL) return LM_GROUND;
    return -1;
}
static inline bool life_same_hour(int a, int b) { return a != LH_REST && b != LH_REST && (a == b || a == LH_DUSK || b == LH_DUSK); }
static inline bool life_eats(float hkg, int hmedia, int hhour, int group, bool inv, float pkg, int pmedia, int phour)
{
    int w = life_meet(hmedia, pmedia);
    if (w < 0 || !life_same_hour(hhour, phour)) return false;
    float lo, hi, p = log10f(pkg);
    life_window(hkg, w, group, inv, &lo, &hi);
    return p >= lo && p <= hi;
}

#endif
