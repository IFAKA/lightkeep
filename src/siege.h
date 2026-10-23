/*
 * siege.h - what siege.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_SIEGE_H
#define LK_SIEGE_H

/* ---------- the hunters at a town at night (siege.c, LIFE.md 14): the cell's own, by the darkest way ---------- */
#define DK_TOWN_R 10                      /* the town's border: blocks from its BEACON to each way's mouth */
#define DK_WAYS   8                       /* the ways in: N, NE, E, SE, S, SW, W, NW */
#define DK_RMAX   12                      /* hunters a night at most (life_pack's largest) */
#define DK_HELD   2                       /* bites or fewer: a held night (build/dark's band) */
enum { DKR_ON = 0x80, DKR_HELD = 0x40 };  /* mob pad3: DKR_ON | held in a trap | phase << 4; pad2: the raider's index + 1 */
enum { DKP_COME, DKP_ROUND, DKP_IN, DKP_GO };
enum { DKW_WALK, DKW_GONE, DKW_FREE };   /* FREE: no night now, a hunter as any */
extern const char *const dark_side_name[DK_WAYS];
const char *dark_def_word(int def);       /* a mouth's first answer, as a word (OPEN, WALL, IRON, WATER, LIGHT, DOG) */
void siege_dawn(void);                    /* the night's book and pay; the traps; the dogs' nights away */
void siege_founded(int t);                 /* a town was founded: the first one gets its old pit (a trap shown) */
void siege_tick(uint32_t frame);          /* at a town at night: its hunters come */
struct mob_s; struct keep_s;
int  siege_raider(struct mob_s *m, float *wx, float *wz, float *sp);   /* a raider's walk: DKW_* */
void siege_killed(struct mob_s *m);
void siege_lost(struct mob_s *m);
bool siege_hud(char l[3][48], int *col);  /* near a town */
uint32_t siege_sig(void);
void siege_clear(void);
bool siege_save(void);
size_t siege_size(void);
void siege_load(bool there);
size_t siege_ram(void);
size_t dark_size(void);                   /* a save's tail, kept for its place (the old nests'; unused now: 276 B free) */
bool dark_save(void);
void dark_load(bool there);
size_t guards_size(void);                 /* the towns a dog wards: their ways as last read, a save's tail */
bool guards_save(void);
void guards_load(bool there);
int  dark_guarded(int town, int *held);   /* 1 if a town with a dog has had a night while you were away; held: that night's */
typedef struct { uint8_t defs, flood; } dark_land_t;   /* defs: DEF_* a region's land lets count; flood: its lowest mouth fills at dusk */
void dark_land(int rules, dark_land_t *o);              /* a region's rules (march_rules bits) as the night's */
int  dark_land_at(int x, int z, dark_land_t *l);        /* a town's land; returns its ring (0 home) */
int  dark_land_card(int x, int z, const char *out[8]);  /* the land's rules as lines for the screen; how many */
void dark_mouth_xz(const struct keep_s *k, int way, int across, int out, int *x, int *z);   /* a block of a way: across -1..1, out past the border */
bool dark_camp_xz(int way, int across, int out, int *x, int *z);   /* the same for the camp the food would make now (false: none) */
int  dark_mouth(const struct keep_s *k, int way);       /* DEF_* mask read from the mouth's blocks */
int  dark_cover(const struct keep_s *k, int way);       /* the way's darkness: trees and leaves along it, less the light at its mouth */
int  dark_ways(const struct keep_s *k, uint8_t order[DK_WAYS]);   /* the ways darkest first; returns the darkest's cover */
int  dark_pack_at(int x, int z);          /* hunters that hunt together there (life_pack of the cell's count) */
int  dark_land_hunters(int x, int z, int *kg);   /* a place's nights, as its land makes them: the pack; kg: its bigger hunter's */
int  dark_tonight(const struct keep_s *k, int *pack, int *bold, float *hunger);   /* hunters that would come tonight; their food 0: none */
bool dark_night(int *keep, int *bites, int *left);
int  dark_trap(int way);                  /* tonight's catch in a way's trap: its kg + 1 (255 at most), 0 none */
void dark_book_sums(int *nights, int *held, float *luck, float *choices);
int  dark_town(void);                     /* the town the NIGHTS tab shows (a keep slot), -1: none */
int  dark_lines(char l[][48], int max);   /* the NIGHTS tab's lines (menus_goals.c draws them): the count */

/* ---------- the night's rules: pure, no world; the game and build/dark call the same code ----------
 * A mouth's answers, each a physical test: a WALL (2 high) holds what is under DK_BREAK_KG (a bigger one breaks
 * its top block) unless it is IRON; WATER holds what does not swim; LIGHT holds what is not bold enough to cross
 * it; a DOG holds all but the boldest. Every answer at a mouth counts. */
enum { DEF_OPEN = 0, DEF_WALL = 1, DEF_WATER = 2, DEF_LIGHT = 4, DEF_DOG = 8, DEF_IRON = 16 };
#define DK_BREAK_KG   40.0f               /* a hunter this heavy breaks a wall's top block (a bear, a big wolf on a fence) */
#define DK_SWIM_WET   10                  /* a hunter born where the land is this wet (kind_home's 0..15) swims */
#define DK_COME_BOLD  40                  /* boldness (with hunger) a hunter needs to come into a town at all */
#define DK_LIGHT_BOLD 112                 /* to cross a lit mouth (a GUARD town's lights: DK_DOG_BOLD) */
#define DK_DOG_BOLD   160                 /* to pass a dog */
#define DK_SPREAD     48                  /* a pack's boldness spread round the cell's */
#define DK_TRIES      3                   /* mouths a hunter tries before it goes home (and comes once more, later) */
typedef struct { float kg; uint8_t bold, swim; } dark_raider_t;
uint32_t dark_rand(uint32_t *s);                       /* xorshift32 */
float dark_unit(uint32_t *s);                          /* 0 <= x < 1 */
int  dark_bold(int cell_bold, float hunger, int i, int pack);   /* the pack's i-th hunter's boldness tonight */
bool dark_comes(int bold, int food);                   /* it comes in at all */
int  dark_stopper(const dark_raider_t *r, int def, int light_bold);   /* the first answer of a mask that holds it (OPEN: none) */
bool dark_pass(const dark_raider_t *r, int def, int light_bold);
int  dark_pick(int n, uint32_t *s);                    /* a rank: half the darkest way, a quarter the next, ... */
int  dark_try(const dark_raider_t *r, int rank, const uint8_t order[DK_WAYS], int defs[DK_WAYS], int light_bold);
                                                       /* from the way at that rank, round the darker ways it has not tried, up to
                                                          DK_TRIES: the way it gets in by, -1 held; a big one breaks a wall it passes */
float dark_expect(int cell_bold, float hunger, int pack, int food, float big, float swim, int def, int light_bold);   /* hunters expected through one answer at every way */
void dark_book(const dark_raider_t *r, int n, const int *defs, const float *expect, int ndefs, int bites, int light_bold, float *luck, float *choices);
                                                       /* against the one answer best for the cell (least expected), luck is what
                                                          tonight's draw cost it beyond expect, choices what your mouths cost beyond it */

#endif /* LK_SIEGE_H */
