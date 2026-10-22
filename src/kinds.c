/*
 * kinds.c - a wild one's body and coat from its genes: the shape and colours the sprite is painted with.
 *
 * Every wild grazer is one of its cell's two kinds (eco.c): the smaller kind a hopper (the bunny's way), the bigger a
 * rooter on four legs (the boar's); its trait sets its size within its kind. A hunter is a fox: long legs, a brush of
 * a tail. What it looks like follows rules that animals follow where they live, so the land shows in it:
 *   - Bergmann: the trait already follows the cold (build/eco, build/life r 0.90), so the cold's are bigger.
 *   - Allen: ears and legs are shorter in the cold (an arctic hare's ears against a jackrabbit's, an arctic fox's
 *     against a fennec's).
 *   - Gloger: darker where it is wet, paler where it is dry.
 *   - Background matching: the coat is its ground's colour, sand to loam to forest floor, greyer in the cold; in a
 *     cold land's winter a hopper and a fox turn white (hares and arctic foxes moult by day length, Mills et al.
 *     2013). A fox is rufous where it is mild (a red fox), sand where dry (a fennec), grey in the cold.
 *   - A fox's tail is bushier in the cold (an arctic fox wraps it round its face to sleep).
 *   - Countershading (Thayer): the belly is lighter than the back.
 *   - Eyes: a grazer's on the side of its head, to see round it.
 *   - Domestication (Wilkins et al. 2014): a pet's coat is patched with white.
 * Its plan is one of its land's two kinds (kind_trait), and how far its trait sits into that plan sets its ears, legs,
 * neck and tail, so the bodies run on from one land to the next with no fixed set.
 * Its call follows its body and land the same way (kind_voice).
 * build/kinds checks each rule moves the look the way it says, and that each fails with its cause switched off.
 */
#include "lightkeep.h"
#include "eco_plans.h"
#include <math.h>

typedef struct { int plan, L, T, E, G, tail, head, hw, lift, fluff, horn, full, hard, coat, w, h; } shape_t;   /* body length and rows, ears, legs, tail, head; how far the head is held over the back; antler or horn rows (hard: no longer in velvet), the coat's marks */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

const char *const kind_plan_name[KP_N] = {"BUNNY", "MARMOT", "GAZELLE", "DEER", "BOAR", "FOX", "WILDCAT"};

bool kind_drawn(int type) { return type == MOB_BUNNY || type == MOB_BOAR || type == MOB_FOX; }

/* The plan from the land (home: cold << 4 | wet): what that land's wild ones evolved into, made by build/bodies
 * (hal/hal_bodies.c: trait histograms under selection, competition and migration from one ancestor) into
 * eco_plans.h. Open, dry ground favours the hopper, the runner and the pursuing hunter, a half-open wood the browser,
 * a wet wood the rooter, cover the stalker (McGowan & Collins 2018, hopping in open deserts; Polly 2010, ankle and
 * leg length with openness; Moore 2017, cats by habitat); a long winter the digger, which sleeps it out in a burrow
 * (marmots, ground squirrels, pikas). */
int kind_plan(int type, int home)
{
    int e = eco_plans[home & 255];
    if (type == MOB_BUNNY) return e & EP_DIG ? KP_DIGGER : KP_HOPPER;
    if (type == MOB_BOAR) return (e & EP_BIG) == EP_RUN ? KP_RUNNER : (e & EP_BIG) == EP_BROWSE ? KP_BROWSER : KP_ROOTER;
    return e & EP_STALK ? KP_STALKER : KP_PURSUER;
}

/* A land holds two kinds of each (the model's two strongest branches, eco_kinds): which one a wild one is comes from
 * its gene and land (the second's share of them), and it sits a little off its kind's mean, so no two lands' and no
 * two of a land's look quite alike. Its body trait: 0 dig..255 hop, 0 root..128 run..255 browse, 0 pursue..255 stalk. */
int kind_trait_in(int type, int gene, int home, int shift)
{
    home &= 255;
    const uint8_t *k = eco_kinds[home][type == MOB_BUNNY ? 0 : type == MOB_BOAR ? 1 : 2];
    uint32_t h = hash4(gene, home, type, 97);
    int s2 = k[2];
    if (shift && s2) {                                         /* the cell's share of the second, moved by what it lives through (eco.c) */
        float p = ((float)s2 + 0.5f) / 256.0f, l = logf(p / (1 - p)) + (float)shift * 0.25f;
        s2 = (int)(256.0f / (1 + expf(-l)));
    }
    int a = (int)(h & 255) < s2 ? k[1] : k[0];
    return clampi(a + (int)((h >> 8) % 17) - 8, 0, 255);
}

int kind_trait(int type, int gene, int home) { return home >> 8 ? (home >> 8) - 1 : kind_trait_in(type, gene, home, 0); }

static int plan_at(int type, int a)
{
    if (type == MOB_BUNNY) return a >= 128 ? KP_HOPPER : KP_DIGGER;
    if (type == MOB_BOAR) return a < 85 ? KP_ROOTER : a < 170 ? KP_RUNNER : KP_BROWSER;
    return a >= 128 ? KP_STALKER : KP_PURSUER;
}

int kind_body(int type, int gene, int home) { return plan_at(type, kind_trait(type, gene, home)); }

/* How far into its plan a trait is: 0 at the edge of the next plan, 15 at its far end (a runner's at the middle). */
static int depth(int type, int a)
{
    if (type == MOB_BOAR) return a < 85 ? (85 - a) * 15 / 85 : a < 170 ? 15 - clampi((a < 128 ? 128 - a : a - 128) * 15 / 42, 0, 15) : (a - 170) * 15 / 85;
    return clampi((a < 128 ? 127 - a : a - 128) * 15 / 127, 0, 15);
}

int kind_typical(int type) { return type == MOB_BOAR ? 7 << 4 | 12 : type == MOB_FOX ? 7 << 4 | 6 : KIND_TYPICAL_HOME; }

int kind_home(int x, int z)
{
    clim_t k = climate_at(x, z);
    int c = clampi(((170 - k.t) * 15 + 70) / 140, 0, 15), w = clampi(((k.m - 60) * 15 + 70) / 140, 0, 15);
    return c << 4 | w;
}

/* The body's length: the plan's least and its spread over the gene (kind_voice's length too). */
static const uint8_t len0[KP_N] = {3, 3, 4, 4, 5, 4, 5}, lend[KP_N] = {3, 3, 3, 3, 4, 3, 3};

static void shape(int type, int gene, int home, shape_t *s)
{
    int c = (home >> 4) & 15;
    memset(s, 0, sizeof *s);
    int a = kind_trait(type, gene, home), d = depth(type, a);  /* the further into its plan, the more of its plan's build */
    s->plan = plan_at(type, a);
    s->L = len0[s->plan] + gene * lend[s->plan] / 256; s->tail = 1; s->head = 2; s->hw = 2; s->T = 2;
    switch (s->plan) {
    case KP_HOPPER:                                            /* long ears where it is warm and the more it hops, a scut, big hind feet */
        s->T = 3 + (gene >= 170); s->E = clampi(1 + (d >= 6) + (c < 5), 1, 3); s->G = 1; break;
    case KP_DIGGER:                                            /* a low round loaf, short legs, claws; one that digs less keeps an ear */
        s->T = 3; s->G = 1; s->E = d < 6; break;
    case KP_RUNNER:                                            /* stilts for legs, longer in snow (Telfer & Kelsall 1984) and the more it runs; horns; a long muzzle */
        s->G = clampi(2 + (d >= 6) + (c >= 10), 2, 4); s->E = 1 + (s->G <= 3); s->lift = 1; s->head = 3; break;
    case KP_BROWSER:                                           /* a neck up to the leaves, longer the more it browses; ears beside the head */
        s->G = 2; s->lift = 3 + (d >= 8); s->head = 3; break;
    case KP_ROOTER:                                            /* low head, snout, short ears; deeper-bodied the more it roots; shaggy in the cold */
        s->T = 3 + (gene >= 128 || d >= 8); s->E = 1; s->G = 2 - (c >= 10); s->head = 3; s->fluff = c >= 10 && gene >= 128; break;
    case KP_PURSUER:                                           /* long legs, the longer the more it runs down, big ears where it is warm, a brush */
        s->T = 2 + (gene >= 170); s->E = 1 + (c < 8); s->G = clampi(2 + (d >= 8) - (c >= 10), 1, 3); s->head = 3;
        s->tail = 2 + (c >= 8); s->fluff = c >= 8; s->lift = 1; break;
    default:                                                   /* a stalker: long and low, lower and longer-tailed the more it stalks */
        s->G = 1 + (d < 8); s->E = 1; s->tail = 2 + (d >= 10); break;
    }
    /* At the world's 8 texels a block (Milestone 8): a big one is as many texels long as it is (a 100 kg deer 1.6
       blocks, 13 texels), its depth, legs and neck kept in proportion to its plan's (so the land's rules on them
       hold); the small ones stay at their plan's least, which is more than 8 a block, or they would not read. */
    int L0 = s->L, more = (int)(8.0f * fmaxf(0.3f, 0.35f * cbrtf(kind_kg(gene))) + 0.5f) - (s->tail + s->L + s->head);
    if (more > 0 && s->plan >= KP_RUNNER) {
        s->L = clampi(s->L + more, 1, KIND_W - s->tail - s->head - (s->plan == KP_BROWSER || s->plan == KP_RUNNER || s->plan == KP_ROOTER));
        #define GROW(v) ((v) * s->L * 2 + L0) / (2 * L0)
        s->T = GROW(s->T); s->G = GROW(s->G); s->lift = GROW(s->lift);
        int hw = clampi(GROW(2), 2, 3);                        /* the head too, or a big one is a pin-headed block */
        if (s->L + s->tail + s->head + hw - 2 <= KIND_W) { s->head += hw - 2; s->hw = hw; }
        if (s->plan == KP_PURSUER || s->plan == KP_STALKER) s->tail = clampi(GROW(s->tail), 1, KIND_W - s->L - s->head);
        #undef GROW
    }
    if (s->plan == KP_RUNNER) s->horn = s->E + (s->L - L0) / 3;   /* horns: longer the bigger (as weapons scale with the body across bovids) */
    if (s->plan == KP_BROWSER && (gene & 1)) {                 /* a stag's antlers: bigger the bigger the deer (Grabowski & Hansen 2024), */
        int full = s->full = clampi((s->L * 3 + 5) / 10, 1, 4);          /* cast in March, grown in velvet through the summer, hard from August */
        float f = S.seasons == SEASONS_OFF ? 0.6f : world_year() / (float)YEAR_D;   /* (the year begins with spring: 0 is March) */
        s->hard = f >= 0.45f;
        s->horn = f < 1.0f / 12 ? 0 : s->hard ? full : clampi((int)ceilf((float)full * (f - 1.0f / 12) / (0.45f - 1.0f / 12)), 1, full);
    }
    /* a cat's coat by its cover (Allen et al. 2011: the cats of closed, dense land the most often patterned, and
       irregularly; the open's plain): the deeper its trait into stalking, the more cover it lives in */
    if (s->plan == KP_STALKER) s->coat = d < 5 ? 0 : s->T >= 3 ? 2 : 1;   /* plain, a tabby's stripes, a big cat's rosettes */
    s->w = s->tail + s->L + s->head;
    int top = s->plan == KP_STALKER ? 2 : s->plan == KP_RUNNER ? s->hw - 1 + s->horn : s->plan == KP_PURSUER ? s->E + s->hw - 2 : s->lift + s->E;   /* rows over the back: a fox's ears count its raised head */
    if (s->plan == KP_BROWSER) top += s->full;                /* room for a stag's full antlers all year: only they come and go */
    while (top + s->T + s->G > KIND_H && s->plan == KP_BROWSER && s->lift > 2) { s->lift--; top--; }   /* (the picture's most: a shorter neck, then legs) */
    while (top + s->T + s->G > KIND_H && s->G > 2) s->G--;
    if (top + s->T + s->G > KIND_H) { int cut = top + s->T + s->G - KIND_H; s->full -= cut; top -= cut; }
    if (s->plan == KP_BROWSER) { s->horn = s->horn < s->full ? s->horn : s->full; top -= s->full - s->horn; }
    s->h = top + s->T + s->G;
}

void kind_size(int type, int gene, int home, float *bw, float *bh)
{
    shape_t s;
    shape(type, gene, home, &s);
    float l = 0.35f * cbrtf(kind_kg(gene));                    /* nose to tail ~ M^1/3 (a 1.5 kg hare 0.4 m, a 100 kg deer 1.6 m) */
    if (l < 0.3f) l = 0.3f;                                    /* (the least still seen at a few blocks) */
    *bw = l; *bh = l * (float)s.h / (float)s.w;                /* its texels stretched to it, the plan's shape kept */
}

static void mix(uint8_t *c, int r, int g, int b, int k)        /* c toward r, g, b by k / 16 */
{
    c[0] = (uint8_t)(c[0] + (r - c[0]) * k / 16); c[1] = (uint8_t)(c[1] + (g - c[1]) * k / 16); c[2] = (uint8_t)(c[2] + (b - c[2]) * k / 16);
}

void kind_look(int type, int gene, int home, int season, bool pied, kind_look_t *k)
{
    (void)pied;
    shape_t s;
    shape(type, gene, home, &s);
    k->w = (uint8_t)s.w; k->h = (uint8_t)s.h; k->legs = (uint8_t)s.G;
    k->hx = (int8_t)(s.tail + s.L - 2); k->hy = (int8_t)(s.E - 4);
    int c = (home >> 4) & 15, w = home & 15, p = s.plan;
    uint8_t *a = k->rgb[0];
    /* its ground: sand where dry, loam, then the dark floor of a wet forest (Gloger: the wetter, the darker) */
    if (p == KP_PURSUER) {                                     /* a fox: rufous, sand where dry, dark where wet, grey cold */
        a[0] = 196; a[1] = 100; a[2] = 44;
        if (w < 7) mix(a, 214, 176, 112, (7 - w) * 2); else mix(a, 112, 58, 36, (w - 7) * 2);
        mix(a, 150, 148, 146, c * 10 / 15);
    } else {
        if (w < 8) { a[0] = 206; a[1] = 178; a[2] = 128; mix(a, 132, 100, 64, w * 2); }
        else { a[0] = 132; a[1] = 100; a[2] = 64; mix(a, 84, 62, 42, (w - 8) * 2); }
        mix(a, 150, 148, 146, c * 9 / 15);                     /* the cold: greyer */
        if (p == KP_ROOTER) mix(a, 104, 78, 62, 5);            /* a rooter: duller, darker */
        if (p == KP_BROWSER) mix(a, 150, 92, 56, 5);           /* a deer: redder */
        if (p == KP_STALKER) mix(a, 128, 124, 112, 6);         /* a wildcat: grey-brown, its stripes dark */
    }
    int v = 15 + (gene & 7) - 4;                               /* one a little unlike the next */
    for (int i = 0; i < 3; i++) a[i] = (uint8_t)clampi(a[i] * v / 15, 0, 255);
    if ((p == KP_HOPPER || p == KP_PURSUER) && season == WINTER && c >= 10) { a[0] = 236; a[1] = 236; a[2] = 242; }   /* the winter coat */
    memcpy(k->rgb[1], a, 3); mix(k->rgb[1], 245, 238, 225, 9); /* the belly: light (countershading) */
    k->rgb[2][0] = 22; k->rgb[2][1] = 20; k->rgb[2][2] = 24;  /* the eye */
    if (p != KP_HOPPER) { k->rgb[3][0] = 44; k->rgb[3][1] = 32; k->rgb[3][2] = 30; }  /* snout and hooves; a fox's socks, ear tips */
    else { k->rgb[3][0] = 70; k->rgb[3][1] = 50; k->rgb[3][2] = 48; }                   /* the nose */
    for (int i = 0; i < 3; i++) k->rgb[4][i] = (uint8_t)(a[i] * 13 / 16);              /* legs: the body a shade down */
    k->rgb[5][0] = (uint8_t)(a[0] * 58 / 100); k->rgb[5][1] = (uint8_t)(a[1] * 62 / 100);   /* the shadow side: darker, cooler */
    k->rgb[5][2] = (uint8_t)clampi(a[2] * 72 / 100 + 18, 0, 255);
}

/* Its call. A call's pitch falls with body mass, f ~ M^-0.4 (Fletcher 2004, over insects to elephants): mass goes as
 * the cube of its length, so -14.4 semitones an octave of length; a young one (YOUNG_K the length) calls higher.
 * Where it was born shapes it too (Morton 1975, the acoustic adaptation; Boncoraglio & Saino 2007 find it across
 * birds): in a wet, closed forest a call is lower and purer (leaves scatter the high and the buzzy), on dry open
 * ground higher and buzzier. */
int kind_voice(int type, int gene, int home, bool young, int *open)
{
    int p = kind_body(type, gene, home);
    float l0 = len0[p], dl = lend[p];
    float len = (l0 + dl * (float)gene / 256.0f) / (l0 + dl * 0.5f) * (young ? YOUNG_K : 1.0f);
    int w = home & 15;
    *open = 15 - w;
    return clampi((int)lroundf(-14.4f * log2f(len)) + (7 - w) * 3 / 7, -3, 12);   /* -3: a big call stays over the little speaker's 300 Hz */
}

/* ---------- its life from its mass ---------- */
#define KG_SMALL 3.5f                      /* the usual small grazer, big grazer and hunter: what the old numbers were */
#define KG_BIG   30.0f                     /* tuned at (a bunny 6 blocks wary, 60 frames running, a boar 10 blows) */
#define KG_HUNT  7.0f

float kind_kg(int gene) { return eco_mass_kg((float)gene / 255.0f); }
int kind_type(int gene) { return kind_kg(gene) < KIND_SMALL_KG ? MOB_BUNNY : MOB_BOAR; }
static float kg_usual(int type) { return type == MOB_FOX ? KG_HUNT : type == MOB_BOAR ? KG_BIG : KG_SMALL; }

/* Top running speed against mass over 474 species (Hirt et al. 2017): v = a M^b (1 - e^(-h M^i)), a rise with mass
   until the time to reach it runs out, then a fall (the biggest are not the fastest). */
static float hirt(float kg) { return 25.5f * powf(kg, 0.26f) * (1 - expf(-22.0f * powf(kg, -0.6f))); }
float kind_speed(int type, int gene) { return hirt(kind_kg(gene)) / hirt(kg_usual(type)); }

/* Flight initiation distance rises with body mass (Stankowich & Blumstein 2005, Stankowich 2008 across ungulates;
   Blumstein 2006 across birds): a big one is seen from further and needs longer to get going. */
float kind_wary(int gene) { return WARY_BUNNY * powf(kind_kg(gene) / KG_SMALL, 0.13f); }
int kind_flee(int type, int gene) { return type == MOB_FOX ? 150 : (int)(60 * powf(kind_kg(gene) / KG_SMALL, 0.2f)); }
/* Times scale as M^1/4 (Brown et al. 2004): a bigger one takes longer to wear down */
int kind_hp(int type, int gene) { return clampi((int)lroundf((type == MOB_FOX ? 6 : 10) * powf(kind_kg(gene) / kg_usual(type), 0.25f)), 3, 16); }

/* Carbone et al. 1999: a hunter under 21 kg lives on prey under half its mass (it cannot meet its needs on big prey
   it cannot hold), one over 21 kg takes prey its own size and more. A young one is about a quarter of its mother's
   mass, and an old one as easy to hold (predators take the weak). */
bool kind_takes(int hunter, int prey, bool weak)
{
    float h = kind_kg(hunter), p = kind_kg(prey) * (weak ? 0.25f : 1.0f);
    return p <= (h < 21.0f ? 0.5f : 2.0f) * h;
}

/* Jarman 1974: the bigger a grazer and the more open its land, the bigger its group (a duiker alone in the forest, a
   wildebeest in herds on the plain): open where it is dry (home's wet low). */
int kind_herd(int gene, int home)
{
    float kg = kind_kg(gene), open = (float)(15 - (home & 15)) / 15.0f;
    if (kg < KIND_SMALL_KG) return 1;
    return clampi(1 + (int)(open * 2.0f * log10f(kg / KIND_SMALL_KG) * 2.0f), 1, 4);
}

/* ---------- one mass scale for all life ---------- */
#define LIFE_DEC 8.69897f                  /* log10(500 kg / 1 mg): the decades m spans */
float life_kg(int m) { return 1e-6f * powf(10, LIFE_DEC * (float)clampi(m, 0, 255) / 255.0f); }
int life_m(float kg) { return clampi((int)lroundf(255.0f * (log10f(kg) + 6) / LIFE_DEC), 0, 255); }

/* The metabolic theory of ecology (Brown et al. 2004): B = B0 M^3/4 e^(-E/kT), so times go as M^1/4 and rates as
   M^-1/4; a cold-blooded one's body is the place's warmth, so its rates follow e^(-E/kT) with E = 0.65 eV (a Q10 near
   2.5), taken against 20 C. A warm-blooded 1 kg one lasts about 8 years (a 20 g mouse 3, a 100 kg deer 25). */
static float boltz(float warm_c) { return expf(0.65f / 8.617e-5f * (1 / 293.15f - 1 / (273.15f + warm_c))); }
float life_years(float kg, float warm_c, bool cold) { return 8.0f * powf(kg, 0.25f) / (cold ? boltz(warm_c) : 1); }
float life_pace(float kg, float warm_c, bool cold) { return powf(kg, -0.25f) * (cold ? boltz(warm_c) : 1); }
/* Within one group density falls as M^-0.58 (Pedersen et al. 2017; Damuth's -0.75 is across groups): 100 a km^2 at
   1 kg, a 60 kg deer 9, a 20 g mouse 970 (10 a hectare). */
float life_density(float kg) { return 100.0f * powf(kg, -0.58f); }

/* When it is out. A cold-blooded one is not out under 13 C (frogs fall silent, R10) and needs the sun to be warm under
   18 C; warmer, the small ones come out at night (frogs, moths) and the big ones bask by day. A warm-blooded one under
   1 kg hides from its hunters by day; a middling one feeds at dusk and dawn; one past 100 kg must feed so long it is
   out by day too and has little to hide from (Owen-Smith 1988). */
int life_hour(float kg, float warm_c, bool cold)
{
    if (cold) return warm_c < 13 ? LH_REST : warm_c < 18 || kg >= 1 ? LH_DAY : LH_NIGHT;
    return kg < 1 ? LH_NIGHT : kg < 100 ? LH_DUSK : LH_DAY;
}

/* Who eats whom from one axis (Williams & Martinez 2000): a hunter eats one unbroken window of masses, centred some
   decades under its own, wider apart in water (Brose et al. 2006); a group takes bigger prey than one alone (Tsai et
   al. 2016), the window's top up by log10 of its size. A 6 kg fox: 0.02-1.9 kg; a pack of five 40 kg wolves to 60 kg. */
void life_window(float kg, int medium, int group, float *lo, float *hi)
{
    float c = log10f(kg) - (medium == LM_WATER ? LIFE_OFF_WATER : LIFE_OFF_LAND);
    *lo = c - LIFE_HALF;
    *hi = c + LIFE_HALF + log10f((float)(group < 1 ? 1 : group));
}

const char *kind_called(int type, int gene, int home)
{
    int p = kind_body(type, gene, home);
    float kg = kind_kg(gene);
    if (type == MOB_FOX && kg >= 21.0f) return p == KP_STALKER ? "BIG CAT" : "WOLF";   /* takes prey its size */
    if (type == MOB_FOX && kg < 2.0f) return "WEASEL";
    return kind_plan_name[p];
}

int pet_gene(const pet_t *p)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 8 && p->name[i]; i++) h = (h ^ (uint8_t)p->name[i]) * 16777619u;
    return 32 + (int)(h % 192);
}

/* Texel values: 0 none, 1 body, 2 belly, 3 eye, 4 dark, 5 legs, 6 shadow side (kind_look's rgb + 1). */
enum { T_A = 1, T_B, T_C, T_D, T_E, T_F };

void kind_paint(int type, int gene, int home, bool pied, int frame, uint8_t *px)
{
    shape_t s;
    shape(type, gene, home, &s);
    int W = s.w, p = s.plan, y0 = s.h - s.T - s.G, yb = y0 + s.T - 1, yl = yb + 1, tx = s.tail, hx = tx + s.L, eye;
    memset(px, 0, (size_t)(W * s.h));
    #define PUT(x, y, v) do { int x_ = (x), y_ = (y); if (x_ >= 0 && x_ < W && y_ >= 0 && y_ < s.h) px[y_ * W + x_] = (uint8_t)(v); } while (0)
    for (int y = y0; y <= yb; y++)                             /* the body: back, then the belly row, lit under the middle */
        for (int x = tx; x < hx; x++) PUT(x, y, y < yb ? T_A : x > tx && x < hx - 1 ? T_B : T_F);
    PUT(tx, y0, 0);                                            /* a round rump */
    if (pied)                                                  /* a pet's white patches, two texels across */
        for (int y = y0; y < yb; y++) for (int x = tx; x < hx; x++)
            if (px[y * W + x] == T_A && hash4(x >> 1, y >> 1, gene, 71) % 2 == 0) px[y * W + x] = T_B;
    if (p == KP_HOPPER) {
        PUT(0, y0 + 1, T_B);                                   /* the scut */
        for (int y = y0; y <= y0 + 1; y++) for (int x = hx; x < hx + 2; x++) PUT(x, y, T_A);   /* the head, held up */
        PUT(hx + 1, y0 + 1, T_D);                              /* the nose */
        for (int y = 0; y < s.E; y++) { PUT(hx, y, T_A); if (y) PUT(hx - 1, y, T_F); }   /* the ears: the near one, the far one */
        eye = y0 * W + hx;                                     /* to the side of the head */
        int f0 = tx, f1 = hx - 1;                              /* the feet: a step stretches them, the next gathers them */
        if (frame == 1) { f1 = hx; } else if (frame == 2) { f0 = tx + 1; f1 = hx - 2; }
        PUT(f0, yl, T_E); PUT(f0 + 1, yl, T_E); PUT(f1, yl, T_E);
    } else {
        int lc[4] = {tx, tx + 2, hx - 3, hx - 1}, claw = T_E;
        if (s.L <= 4 || ((p == KP_RUNNER || p == KP_BROWSER) && s.L <= 6)) { lc[1] = tx; lc[2] = hx - 1; }   /* a leg at each end: a short body's, not a block of them; a runner's stilts */
        switch (p) {
        case KP_DIGGER:
            PUT(0, yb, T_D);                                   /* a short dark tail, low */
            PUT(hx - 1, y0, 0);                                /* a round back */
            for (int y = y0 + 1; y <= yb; y++) for (int x = hx; x < hx + 2; x++) PUT(x, y, T_A);   /* the head, low on the body */
            PUT(hx + 1, yb, T_D);                              /* the nose */
            eye = (y0 + 1) * W + hx;
            lc[0] = lc[1] = tx + 1; lc[2] = lc[3] = hx - 1; claw = T_D;   /* short legs, the fore ones clawed */
            break;
        case KP_RUNNER:
            PUT(0, y0, T_B);                                   /* the white rump, a flick of tail */
            for (int y = y0 - s.hw + 1; y <= y0; y++) for (int x = hx; x < hx + s.hw; x++) PUT(x, y, T_A);   /* the head up, */
            PUT(hx + s.hw, y0, T_D);                           /* a long muzzle */
            PUT(hx - 1, y0 - s.hw + 1, T_F);                   /* the ear, laid back */
            for (int i = 0; i < s.horn; i++) PUT(hx - i, y0 - s.hw - i, T_D);   /* the horns, swept back */
            eye = (y0 - s.hw + 1) * W + hx + s.hw - 1;
            break;
        case KP_BROWSER: {
            int a = s.horn;                                    /* the head's top row, under the antlers */
            PUT(0, y0, T_A);                                   /* a short tail */
            PUT(hx - 1, y0 - 1, T_A);                          /* the neck: from the shoulders up to the head */
            for (int y = a + s.hw; y < y0; y++) { PUT(hx, y, T_A); if (y >= y0 - (s.lift + 1) / 2) PUT(hx - 1, y, T_A); }
            for (int y = a; y < a + s.hw; y++) for (int x = hx; x < hx + s.hw; x++) PUT(x, y, T_A);   /* the head, up in the leaves */
            PUT(hx + s.hw, a + s.hw - 1, T_D);                 /* the muzzle */
            PUT(hx - 1, a, T_F);                               /* the ear, out to the side */
            for (int i = 0; i < a; i++) {                      /* the antlers: two beams spreading up from the crown of the head, */
                int y = a - 1 - i, v = s.hard ? T_B : T_A;     /* bone when hard, the coat's own in velvet */
                PUT(hx - (i + 1) / 2, y, v);                   /* the far one back, */
                if (i) PUT(hx + (i + 1) / 2, y, v);            /* the near one forward */
            }
            eye = a * W + hx + s.hw - 1;
            break;
        }
        case KP_PURSUER:
            for (int x = 0; x < tx; x++) { PUT(x, y0, x ? T_A : T_B); if (s.fluff) PUT(x, y0 + 1, x ? T_F : T_B); }   /* the brush, its white tip */
            for (int y = y0 - s.hw + 1; y <= y0; y++) for (int x = hx; x < hx + s.hw; x++) PUT(x, y, T_A);   /* the head, held up */
            PUT(hx + s.hw, y0, T_D); PUT(hx + s.hw - 1, y0, T_B);   /* the nose, the white muzzle */
            for (int y = 0; y < y0 - s.hw + 1; y++) { PUT(hx + s.hw - 1, y, y ? T_A : T_D); PUT(hx + s.hw - 2, y, T_F); }   /* the ears, black-tipped */
            if (y0 < s.hw) PUT(hx + s.hw - 1, 0, T_D);
            eye = (y0 - s.hw + 1) * W + hx + s.hw - 1;         /* forward, by the muzzle */
            break;
        case KP_STALKER:
            PUT(1, y0, T_A); PUT(0, y0 - 1, T_A); PUT(0, y0 - 2, T_D);   /* the long tail, held up, its dark tip */
            if (s.coat == 1) for (int x = tx + 1; x < hx - 1; x += 2) if (px[y0 * W + x] == T_A) PUT(x, y0, T_D);   /* the tabby's stripes */
            if (s.coat == 2) for (int y = y0; y < yb; y++) for (int x = tx + 1; x < hx - 1; x++)   /* rosettes: dark marks, broken, none touching */
                if (px[y * W + x] == T_A && hash4(x, y, gene, 83) % 3 == 0 && px[y * W + x - 1] != T_D && (y == y0 || px[(y - 1) * W + x] != T_D)) PUT(x, y, T_D);
            for (int y = y0; y < y0 + s.hw; y++) for (int x = hx; x < hx + s.hw; x++) PUT(x, y, T_A);   /* the head, level with the back */
            PUT(hx + s.hw - 1, y0 + s.hw - 1, T_B);            /* the muzzle */
            PUT(hx, y0 - 1, T_F); PUT(hx + s.hw - 1, y0 - 1, T_A);   /* the ears, pricked */
            eye = y0 * W + hx + s.hw - 1;                      /* forward */
            break;
        default:                                               /* the rooter */
            PUT(0, y0 + 1, T_D);                               /* the tail */
            PUT(hx, y0, T_A); PUT(hx - 1, y0 - 1, T_A);        /* the neck, the ear */
            PUT(hx - 3, y0 - 1, T_F); PUT(hx - 2, y0 - 1, T_F);  /* the bristled ridge over its shoulders */
            for (int y = y0 + (s.T > 2); y <= yb; y++) for (int x = hx; x < hx + s.hw; x++) PUT(x, y, T_A);   /* the head, hung low */
            PUT(hx + s.hw, yb, T_D);                           /* the snout */
            eye = (y0 + (s.T > 2)) * W + hx + s.hw - 1;
            break;
        }
        for (int y = yl; y < s.h; y++) for (int k = 0; k < 4; k++) PUT(lc[k], y, y == s.h - 1 && s.G > 1 ? T_D : y == s.h - 1 && k > 1 ? claw : T_E);
        if (frame == 1 || frame == 2) {                        /* a step: the bottom row's feet apart, then under it */
            for (int x = 0; x < W; x++) PUT(x, s.h - 1, 0);
            int v = s.G > 1 ? T_D : T_E;
            if (s.G > 1)                                       /* long legs: each foot out a texel, then in (a stride, a gather) */
                for (int k = 0; k < 4; k++) {                  /* the gather: the outer feet lifted, or a leg at each end drawn in */
                    if (frame == 1) PUT(lc[k] + (k == 0 ? -1 : k == 3 ? 1 : 0), s.h - 1, v);
                    else if (lc[0] == lc[1]) PUT(lc[k] + (k < 2 ? 1 : -1), s.h - 1, v);
                    else if (k == 1 || k == 2) PUT(lc[k], s.h - 1, v);
                }
            else if (frame == 1) { PUT(tx - 1, s.h - 1, v); PUT(tx + s.L / 2 - 1, s.h - 1, v); PUT(tx + s.L / 2, s.h - 1, v); PUT(hx, s.h - 1, v); }
            else { PUT(tx + 1, s.h - 1, v); PUT(hx - 2, s.h - 1, v); }
        }
        if (s.fluff && p == KP_ROOTER) for (int x = tx + 1; x < hx - 1; x += 2) if (!px[yl * W + x]) PUT(x, yl, T_F);   /* a shaggy coat hangs low */
    }
    if (frame != 3) px[eye] = T_C;                             /* the blink: shut */
    #undef PUT
}

/* ---------- small life's bodies ---------- */
/* each way of life (its song): a usual mass (grams), colour, hand-wing index and tail where the land is middling:
   a ground feeder of the wood (a robin's), a thrush, a wren, a dove, a woodpecker, a lark, a crow, a tit */
static const struct { uint16_t g; uint8_t r, gr, b, wing, tail; } way[NSONG] = {
    [SONG_SWEEP] = {18, 150, 90, 60, 5, 1},  [SONG_WHISTLE] = {100, 34, 30, 30, 4, 2}, [SONG_TRILL] = {10, 120, 90, 60, 2, 0},
    [SONG_COO] = {150, 160, 150, 150, 8, 2}, [SONG_DRUM] = {80, 60, 50, 50, 4, 1},     [SONG_LARK] = {40, 150, 125, 90, 8, 1},
    [SONG_CROAK] = {450, 24, 24, 30, 7, 2},  [SONG_FEEBEE] = {12, 100, 105, 110, 4, 1},
};

void bird_body(int song, int x, int z, unsigned who, bird_t *b)
{
    int home = kind_home(x, z), c = home >> 4, w = home & 15;
    float cold = (float)c / 15, wet = (float)w / 15, wood = (float)tree_share(x, z) / 32;
    uint32_t h = hash4((int)who, song, home, 59);
    if (wood > 1) wood = 1;
    song = (unsigned)song < NSONG ? song : 0;
    b->kg = (float)way[song].g * 0.001f * expf(0.6f * (cold - 0.5f)) * (0.9f + 0.2f * (float)(h & 255) / 255);   /* +-25% over the cold */
    b->len = 0.5f * cbrtf(b->kg);                          /* a robin 0.13 blocks, a crow 0.38 */
    b->wing = (uint8_t)clampi(way[song].wing + (int)lroundf(4 * (1 - wood) + 3 * cold - 2.5f) + (int)(h >> 8 & 3) - 1, 0, 15);
    b->tail = way[song].tail;
    float L = 1 - 0.4f * wet + 0.15f * (1 - cold) + (cold > 0.75f ? (cold - 0.75f) * 1.2f : 0);   /* Gloger, Bogert, the bitter cold */
    const float tint[3] = {wood > 0.5f ? 90.0f : 170.0f, wood > 0.5f ? 100.0f : 150.0f, wood > 0.5f ? 60.0f : 110.0f};
    float base[3] = {(float)way[song].r, (float)way[song].gr, (float)way[song].b};
    uint8_t *o = &b->r;
    for (int i = 0; i < 3; i++) o[i] = (uint8_t)clampi((int)((0.85f * base[i] + 0.15f * tint[i]) * L), 0, 255);
}

void fly_rgb(int look, int x, int z, uint8_t *rgb)
{
    static const uint8_t hue[4][3] = {{240, 240, 228}, {240, 210, 70}, {230, 120, 40}, {110, 150, 235}};   /* white, yellow, orange, blue */
    int home = kind_home(x, z), k = (int)(hash4(home, 0, 0, 61) + (uint32_t)(look & 1) * (1 + (hash4(home, 0, 0, 67) % 3))) & 3;
    float L = 1 - 0.45f * (float)(home >> 4) / 15;            /* darker the colder (Zeuss et al. 2014) */
    for (int i = 0; i < 3; i++) rgb[i] = (uint8_t)((float)hue[k][i] * L);
}

int glow_period(int x, int z)
{
    float t = (float)(climate_temp_now(x, z) - T_FREEZE) / DEG;   /* C: the flash a chemical step, about twice as fast each 10 C */
    int f = (int)(90.0f * exp2f((15.0f - t) * 0.1f));     /* 3 s on a mild 15 C evening */
    return clampi(f, 60, 210);                               /* 2 to 7 s (Photinus kinds) */
}
