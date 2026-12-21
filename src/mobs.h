/*
 * mobs.h - what mobs.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_MOBS_H
#define LK_MOBS_H

/* ---------- mobs (mobs.c) ---------- */
enum { MOB_BOAR = 2, MOB_BUNNY, MOB_OWL, MOB_FOX, NMOB };   /* (1 was the Gloom: the ids are kept, saves hold them) the owl: only as the giant tree's gift; the fox: the land's hunter */
typedef struct mob_s {
    uint8_t type, hurt, flee, pet;         /* pet: 1..MAX_PETS = stands for M.pets[pet - 1] */
    uint8_t wett, shake, pad0, pad1;       /* pets: wet-fur timer (frames), shake-dry timer; pad0: a pet soaking; a raider: its leg and (pad1) the nearest it came, for stuck */
    uint8_t fed, love, hat, dying;         /* treats given (taming; a pet: lying by its favourite block), hearts timer, hat (not pets: photos), death timer */
    uint8_t pad2, pad3, pad4;              /* pad2: 1 + a raider's kind (trait bits); pad3: a raider's walk (DKR_ON | ..., siege.h); pad4: a young (1) or old (2) bunny or boar */
    float   x, y, z, vy, mx, mz, kx, kz;   /* position, fall speed, walk and knockback per frame */
    int16_t hp, cd, think, stuck;          /* stuck: frames without getting on (a raider, a fox's dash, a pet) */
    uint8_t gene, home, body;              /* a wild one's: its mass (eco.c, log 0.1..500 kg), its birthplace's cold << 4 | wet (0..15 each),
                                              1 + its body trait as born (kinds.c kind_trait; 0 none: its land's) */
    float   best;                          /* a wild one: 1 gone under cover from the rain; a hunter: the game hour it last decided whether it comes (hunter_mind) */
} mob_t;
#define MAX_MOBS 8
#define YOUNG_K  0.6f                      /* a wild one's young: its size beside a grown one */
#define DIE_WINTER 30                       /* a grown wild one grows old: one minute in this in winter, */
#define DIE_YEAR 200                        /* one in this the rest of the year */
#define OLD_DIE  4                          /* an old one dies of its age: one minute in this (in winter, OLD_DIE / 2) */
#define SHELTER_RAIN 96                    /* rain this heavy (climate_wet): wild ones go under cover, one fewer comes out */
#define FOX_RATE 12                        /* a fox's chance on a spawn's try, /1024 where hunters are the usual (3x at dusk) */
#define WILD_LAMBDA 531                    /* groups of grazers out near you at dawn where they are the usual, /256: 2.1, so the model's 0.69 in sight (P = 1 - e^-0.69 = 50%, an open grassland's dawn) with a third of those out in the open line of sight (build/walk) */
#define WILD_NOON  32                       /* grazers out at midday, per 256 of dawn's (an eighth: the model's midday 0.14 against dawn's 0.69, and the third in sight more at dawn) */
#define WARY_BUNNY 6.0f                    /* a wild bunny runs as you walk this near (blocks; creeping, standing: less) */
#define WARY_BOAR  8.0f                    /* a wild boar */
#define WARY_K     2.0f                    /* it looks up at you from this times as far */
#define WARY_SPREAD 10.0f                  /* one running starts the others this near */
#define WARY_LOOK  45                      /* frames it stands looking */
#define WARY_CALLED 128                    /* pad2: it heard the birds scold a hunter */
#define WARY_CALL_K 2.5f                   /* then it runs from a fox this times as far */
enum { RC_LOOK, RC_YOU, RC_SPREAD, RC_BIRDS, RC_CALL, RC_SCOLD };   /* TK_SMALL 3 | cause << 2 | boar << 5: looked up at you; ran from you; ran as another ran; looked up at the birds' flight; heard their scold; birds scolded a fox */
void mobs_heed(float x, float z, float r, bool called);   /* a bird flew up here: the grazers near it look up (called: run from a fox sooner) */
bool mobs_hunter_near(float x, float z, float r);
#define FOX_SHY  7.0f                      /* a fox keeps this far from you (blocks) */
#define FOX_SEE  12.0f                     /* it stalks a grazer within this, */
#define FOX_DASH 3.0f                      /* dashes within this, */
#define FOX_DASH_T (4 * TARGET_FPS)        /* and gives up a dash after this (frames) */
#define CAT_DASH 2.0f                      /* a stalker (a wet wood's hunter) creeps nearer, */
#define CAT_DASH_T (50 * TARGET_FPS / 60)  /* and its rush is short (an ambush: Moore 2017); build/hunt: 45-55 takes the young, not the grown */
#define CAT_SEEN 1.5f                      /* and a grazer sees it only this near, inside its rush (cover) */
#define FOX_FEAR 2.5f                      /* a grazer runs from a fox this near */
#define FOX_BARK 12                        /* a fox about its ground at night barks on one rethink in this (a third of it in winter) */
bool night_wake(void);                     /* a sleep's morning: shows the dawn card (mobs.c dawn_card) and says true; false: creative, nights off or dead, no card */
void mobs_noise(void);                     /* you made a noise (a dig, a place, a swing, a hurt: audio.c; a pace faster than a slow walk: mobs_update): a delver hears it */
extern int mobs_delver_force;              /* (tests) 1: tonight is a delver night, 0: it is not, -1: by the seed and the day */
extern bool night_hunt;                    /* a night's hunter stalks you every survival night (PLAN 19.7); tests of the cells' own life: false */
extern int mobs_calls;                     /* calls made by the wild ones and the owls (tests) */
extern int wave_hold;                      /* (a test fixes the grazers and hunters: -1 to let them be) */
int wild_grazers(int x, int z);            /* the grazers there today (eco.c): 0 none .. 128 the usual .. 255 many */
int wild_hunters(int x, int z);            /* the hunters' (owls') */
bool wild_burnt(int x, int z);             /* the ground round a tree there burnt bare: its owl has no prey and is silent */
int wild_cap(int season, int grazers, bool land, bool rain, int hour, int dice);   /* how many groups of wild grazers may be out near you (hour: wild_hour; dice 0-255 rounds) */
int wild_hour(void);                       /* grazers out by the hour, per 256: 256 at dawn and dusk, WILD_NOON at midday */
#define DIE_OLD_T 90                        /* frames of an old one's end: it lies down, slowly, then the puff */
#define DIE_T    18                        /* frames from a kill to gone: a red squash, then a puff */
#define PUFF_T   6                         /* the last frames of those: the puff */
extern mob_t mobs[MAX_MOBS];
/* The 8 slots go by need (LIFE.md 4.1), lowest first to go: a grazer sent to cover, one out of your sight, one in it, a pet, a hunter, then a
   a march's raiders, which are never taken. mob_slot(n) is a free slot, or the lowest need below n made free: a mob out of
   sight is taken at once; a grazer in sight is sent to cover (it walks off, taken once out of sight) and -1 is returned until it has gone. */
enum { MN_COVER, MN_FAR, MN_SEEN, MN_PET, MN_HUNTER, MN_GUARD };
int  mob_need(const mob_t *m);
bool mob_unseen(const mob_t *o);                 /* out of your sight: far, off to the side or behind, or you in a cave (mobs.c) */
int  mob_slot(int need);
extern bool wild_rest;                     /* more grazers out than the hour holds: one goes to rest (mobs.c); tests that place their own: false */
void mobs_clear(void);
int mobs_raid_held(void);                          /* did a wall hold a raider yet (PLAN 20): kept in the save */
void mobs_raid_set(int held, const uint8_t *days);
int mobs_raid_day(int k);                /* the day step k of the farm's story was won (0 rabbits, 1 boars, 2 owl), 0: not yet */
void mobs_update(uint32_t frame);
bool mob_old(const mob_t *m);                     /* a wild bunny or boar grown old (pad4 2): grey, slow, resting */
bool mob_young(const mob_t *m);                   /* a wild bunny or boar born this spring (pad4) */
int  mob_aimed(float reach, float *dist);         /* index or -1 */
void mob_hit(int i, int dmg, float dx, float dz);
void mob_shock(int i, int dmg, float dx, float dz);   /* lightning's ground current: it drops; a pet is stunned, a wild one may die of it */
void mob_use(int i, int held);                    /* feed, tame, sit / follow */
void pets_place_near_player(void);
void pets_show(void);                      /* a mob for each pet near the player (the title: nothing moves) */
bool mobs_in_box(float x0, float y0, float z0, float x1, float y1, float z1);   /* a live mob's body overlaps it */
bool mobs_clear_door(float x0, float y0, float z0, float x1, float y1, float z1, float px, float pz);   /* pets step out of a closing door */
int  pet_adopt(int type, float x, float y, float z);   /* a new pet (the owl): its number, -1 no room */
/* The bond: grows with time together, a treat it loves, a photo it asked for, a find handed over;
   it never falls. Each stage shows in what the pet does, said once when it comes; no number is shown. */
enum { BOND_CLOSE = 5, BOND_TRICK = 15, BOND_GLOW = 30, BOND_REST = 60 };   /* minutes together, more or less */
enum { PA_TRICK, PA_REST, PA_DIG, PA_HEAR };      /* what a pet did on its own (TK_PET) */
void pet_bond(int p, int n);                      /* pet p grows closer by n */
void pets_saw_place(int id);                      /* a block was placed: pets near learn a favourite */
_Static_assert(MAX_PETS == 4, "meta_t: fav[] took a uint32_t's place");
int  director_tension(void);                      /* 0..10000: how near the nearest hungry hunter is (none: easing to 0) */
void director_set(int t);                         /* (the checks set it; it eases off from there) */
void director_hunted(int on);                    /* tests: hunters on you (director_danger), until the next frame's look */
int  director_danger(int *out);                    /* *out: hungry hunters on you now; returns their pack (0: none) */
const char *mob_name(int type);
void pet_name(const pet_t *p, char *out);         /* 0-terminated, up to 8 letters */
size_t mobs_ram(void);

#endif /* LK_MOBS_H */
