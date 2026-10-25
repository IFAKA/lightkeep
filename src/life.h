/*
 * life.h - one mass scale for all life and the rates and links that follow from it (LIFE.md sections 4 and 6).
 * Static inline, so the game (through kinds.h) and the offline web (checks/hal_eco.c) use the same rules.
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

/* ---------- the player's food and the ones that come to it (LIFE.md step 9; eco.c's cell, build/eco and build/life) ----------
 * A cell's food term F is your open food in food units (a ripe crop 4, a young one 1-2; chests hold nothing, so they are not food) plus a
 * sealed store's share LIFE_SEALED of its units (no store is built yet, so none is sealed now): shutting food away is the one lasting answer (R7: WCS 2020, Lewis 2015;
 * exclusion works, Beckmann 2004's scaring and moving do not). Store eaters (mice) come to F and breed to a share of it,
 * LIFE_MICE_PER_FOOD a unit, from LIFE_MICE_R a model day, a few arriving from round about; a cat or a pet that takes
 * mice (R9: house mice are 56% of a cat's prey, Floyd & Underhill-Day 2013) takes LIFE_CAT of them a day and leaves
 * them a fifth, not none (a cat moves the problem; the immigrants come back). A hunter's boldness is its inherited
 * gene (R6) plus what it learned of your food (R7: food-conditioned bears, Beckmann & Berger 2003) minus a fright from
 * light that wears off in under a month (Beckmann et al. 2004: little effect past about a month, 92% came back): a newly
 * placed light lowers boldness at first, less each week, and not at all after 28 game days. A model day is 4/15 of a game day. */
#define LIFE_SEALED        0.0625f          /* a sealed store's share of an open one's food (under the 10% R7 asks) */
#define LIFE_MICE_PER_FOOD 0.4f             /* mice a food unit feeds */
#define LIFE_MICE_R        0.04f            /* their growth a model day (about 5 game days to double) */
#define LIFE_MICE_IMM      0.001f           /* the share of the carrying number that comes in each model day */
#define LIFE_MICE_GONE     0.10f            /* with no food, the share that leave or starve each model day */
#define LIFE_CAT           0.036f           /* the share a cat takes each model day */
static inline float life_mice_day(float m, float food, float cats)   /* the store eaters after a model day */
{
    float K = LIFE_MICE_PER_FOOD * food;
    if (K <= 0) return m * (1 - LIFE_MICE_GONE);
    m += LIFE_MICE_R * m * (1 - m / K) + LIFE_MICE_IMM * K - LIFE_CAT * cats * m;
    return m < 0 ? 0 : m;
}
#define LIFE_FED_MAX   15.0f                /* learned boldness steps (each LIFE_FED_STEP of boldness) */
#define LIFE_FED_STEP  8.0f
#define LIFE_FED_HALF  8.0f                 /* food units that feed a hunter's learning half way */
#define LIFE_FED_UP    0.08f                /* learning a food a model day (fast) and forgetting it (slow) */
#define LIFE_FED_DOWN  0.015f
#define LIFE_AGE_MAX   15                   /* a light's fright wears off in this many steps ... */
#define LIFE_AGE_DAYS  7                    /* ... of this many model days: 105, 28 game days (under the 30 of Beckmann 2004) */
#define LIFE_FRIGHT    10.0f                /* boldness lost for each step of light not yet worn off */
#define LIFE_BOLD_UP   0.01f                /* the gene moves up with feeding, a model day, and back to its land's */
#define LIFE_BOLD_BACK 0.004f
/* How many of a pack come: the aggregative response (Holling type II; predators gather where food is dense): the share of the
 * pack whose boldness would bring it that food F makes, F / (F + LIFE_FED_HALF). A small field draws few, a rich one most. */
/* What a hunter takes from a store through a night: its food by its mass. Field metabolic rate goes as M^0.75 (Kleiber 1932;
 * Nagy 1987, Nagy et al. 1999 for the wild: 0.73 in mammals), so a night's food is LIFE_INTAKE_FOX units for a 5 kg fox (the
 * 2 a raider took before) times (kg/5)^0.75: a 40 kg wolf 10, a 300 kg bear 43. Hunger scales it up to double (a starved pack
 * eats what it can carry off). Whole units, 1 to LIFE_INTAKE_MAX. */
#define LIFE_INTAKE_FOX 2.0f
#define LIFE_INTAKE_FOX_KG 5.0f
#define LIFE_INTAKE_MAX 60
static inline int life_intake(float kg, float hunger)
{
    float u = LIFE_INTAKE_FOX * powf((kg < 0.1f ? 0.1f : kg) / LIFE_INTAKE_FOX_KG, 0.75f) * (1 + (hunger < 0 ? 0 : hunger > 1 ? 1 : hunger));
    int n = (int)(u + 0.5f);
    return n < 1 ? 1 : n > LIFE_INTAKE_MAX ? LIFE_INTAKE_MAX : n;
}
static inline float life_raid_share(float F) { return F <= 0 ? 0 : F / (F + LIFE_FED_HALF); }
static inline void life_bold_day(float *fed, float *gene, float food, float base)
{
    float tgt = LIFE_FED_MAX * food / (food + LIFE_FED_HALF);
    *fed += (tgt > *fed ? LIFE_FED_UP : LIFE_FED_DOWN) * (tgt - *fed);
    *gene += LIFE_BOLD_UP * (*fed / LIFE_FED_MAX) * (255 - *gene) - LIFE_BOLD_BACK * (*gene - base);
}
static inline int life_age_day(int age, int day, bool newer)   /* the days since the newest light: 0 when a light is new, up a step each LIFE_AGE_DAYS */
{
    if (newer) return 0;
    return age < LIFE_AGE_MAX && day % LIFE_AGE_DAYS == 0 ? age + 1 : age;
}
static inline float life_bold(float fed, int age, float gene, float light)   /* 0 shy .. 255 bold; light: a placed light 4, up to 15 */
{
    float fright = light * (float)(LIFE_AGE_MAX - age) / LIFE_AGE_MAX, b = gene + LIFE_FED_STEP * fed - LIFE_FRIGHT * fright;
    return b < 0 ? 0 : b > 255 ? 255 : b;
}

/* ---------- harm: when a hunter may take you (LIFE.md step 12; mobs.c fox_mind, build/harm) ----------
 * A hunter harms you only if the prey window it has tonight holds your 70 kg. The window is the lone hunter's (life_window), widened by
 * three causes. PACK: hunters that hunt together take prey several times one hunter's mass, wolves of 30-50 kg taking elk and moose of
 * 200-500 kg (Mech & Peterson 2003, Wolf-prey relations; the benefit of more hunters levels off at 4 wolves on elk and 12 on bison,
 * MacNulty et al. 2012 and 2014), so the pack is the cell's hunters over LIFE_PACK_USUAL for the usual count, to LIFE_PACK_MAX (Isle Royale
 * packs run 3 to 8, 10-12 in deep snow). HUNGER: a hunter just out of its winter sleep or in a cell with thin prey takes bigger, riskier
 * prey, and lions are hungriest in the week after a full moon, after bright nights of poor hunting (Packer et al. 2011); no source gives how
 * much a window widens, so LIFE_HUNGER_DEC is a model choice, small enough that a lone hunter of 30-50 kg never reaches 70 kg. BOLDNESS: attacks
 * on people come mostly from rabid, food-conditioned or habituated animals (Linnell et al. 2002), so a hunter that can take you still
 * keeps off, watching or following, unless its boldness (eco_bold) plus its hunger reaches LIFE_ATTACK_BOLD. THE MOON: the moon rises about
 * 50 minutes later each night, so in the days after full the first hours after dusk are dark while people are still out; attacks come
 * 2-4 times as often then (Packer et al. 2011, R8), and a hunter whose hour is lit by the moon comes a seventh as often. */
#define LIFE_PLAYER_KG    70.0f             /* your mass: dens.c, mobs.c */
#define LIFE_PACK_USUAL   5                 /* hunters together where the cell's count is the usual (128) */
#define LIFE_PACK_MAX     12                /* the largest pack (MacNulty 2014: bison hunting levels off at 12) */
#define LIFE_HUNGER_DEC   0.15f             /* decades a full hunger raises the window's top (x1.4) */
#define LIFE_HUNGER_SPRING 0.6f             /* just out of its winter sleep */
#define LIFE_HUNGER_THIN  0.4f              /* a cell with no grazers at all */
#define LIFE_HUNGER_MOON  0.5f              /* at the peak, 3 days after full (lions: Packer 2011) */
#define LIFE_ATTACK_BOLD  64                /* boldness (with hunger) a hunter needs to close in on you */
#define LIFE_HUNGER_BOLD  32.0f             /* what a full hunger adds to its boldness */
#define LIFE_LIGHT_OFF    4                 /* your cell's light (0..7) that keeps a hunter back */
#define LIFE_LIT_SHARE    0.15f             /* the share of hours it comes when the moon is up or it is not yet dusk-dark, /1 (dark hours: 1) */
#define LIFE_MOONRISE_H   0.84f             /* the moon rises this many hours later each night (50 minutes) */
#define LIFE_SYNODIC      29.530588f
static inline int life_pack(int count)      /* hunters together from the cell's count of its hunters (128 the usual) */
{
    int n = (count * LIFE_PACK_USUAL + 64) / 128;
    return n < 1 ? 1 : n > LIFE_PACK_MAX ? LIFE_PACK_MAX : n;
}
static inline float life_moon_age(int phase)    /* days since full, 0 at full .. 29.5 */
{
    return (float)((phase - 512) & 1023) * (LIFE_SYNODIC / 1024.0f);
}
static inline float life_moon_hunger(int phase) /* 0 .. LIFE_HUNGER_MOON: a rise from 1 day after full to 3 days, down to nothing at 7 */
{
    float d = life_moon_age(phase);
    return d < 1 || d > 7 ? 0 : LIFE_HUNGER_MOON * (d < 3 ? (d - 1) * 0.5f : (7 - d) * 0.25f);
}
static inline float life_hunger(bool spring, int grazers, int phase)   /* 0 fed .. 1 starving */
{
    float h = (spring ? LIFE_HUNGER_SPRING : 0) + LIFE_HUNGER_THIN * (grazers >= 128 ? 0 : 1 - (float)grazers / 128) + life_moon_hunger(phase);
    return h > 1 ? 1 : h;
}
static inline bool life_takes(float kg, float prey_kg, int group, float hunger)   /* its window tonight holds prey_kg (LM_GROUND) */
{
    float lo, hi, p = log10f(prey_kg);
    life_window(kg, LM_GROUND, group, false, &lo, &hi);
    return p >= lo && p <= hi + LIFE_HUNGER_DEC * hunger;
}
static inline bool life_drive(int bold, float hunger) { return (float)bold + LIFE_HUNGER_BOLD * hunger >= (float)LIFE_ATTACK_BOLD; }
static inline float life_dark_hours(int phase)  /* hours after dusk before the moon is up: 0 from a waxing moon and at full, 0.84 a day after full, at most 8 */
{
    float d = life_moon_age(phase), h = d * LIFE_MOONRISE_H;
    return d > 14.77f ? 0 : h > 8 ? 8 : h;
}
static inline bool life_comes(int phase, float hours_since_dusk, int roll)   /* this hour it comes (roll 0..255): always in the dark hours, a share of the lit ones */
{
    return hours_since_dusk < life_dark_hours(phase) || (float)roll < LIFE_LIT_SHARE * 256.0f;
}

#endif
