/*
 * wonders.h - what wonders.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_WONDERS_H
#define LK_WONDERS_H

/* ---------- wonders: kinds, and the gift each one's light gives (wonders.c) ---------- */
enum { WK_ISLAND, WK_GEODE, WK_RUIN, WK_TREE, WK_TEMPLE, WK_SPIRE, WK_TOWER, NWK };
enum { GF_WINGS = WK_ISLAND, GF_BELL = WK_GEODE, GF_HELMET = WK_RUIN, GF_OWL = WK_TREE,
       GF_SUN = WK_TEMPLE, GF_BOOTS = WK_SPIRE, GF_CHART = WK_TOWER };

typedef struct {                           /* everything a save holds besides the edits */
    uint32_t seed, tod, day, goals, frames, last_today, mined, kills, daily_day;
    uint8_t  mode, season, start, aged;    /* season: 1 + the one last seen (a new one is said); start: 1 + the one the world began in (the real date's), 0 an older save;
                                              aged: world years nature ran on while the player was away (AWAY_YEAR_D a year) */
    float    sx, sy, sz;                   /* spawn point */
    pet_t    pets[MAX_PETS];
    uint8_t  gifts, awake, seen, tgt_on;   /* gifts: bit per kind; awake: the lights show in the sky; seen: kinds come upon */
    int16_t  tgt_cx, tgt_cz;               /* the light the star chart chose (tgt_on), else the nearest is the next */
    uint16_t lit, golden;                  /* lights lit in this world, golden ones among them */
    uint8_t  fav[MAX_PETS];                /* each pet's favourite block (what you build near it): id | sureness << 6 */
    uint32_t tame_magic;                   /* tame.c: the bytes the pets' photo requests had (cut in milestone 13) */
    uint8_t  tame[TAME_MAX][2];            /* a tame one: its town, on | way << 4 | job << 2 | kind */
    uint8_t  plan, plan_pet, plan_y, plan_told;   /* the player's plan (plan.c): its kind (0 none), pet, spot; told: the hint was given */
    int16_t  plan_x, plan_z;
    char     plan_own[8];                  /* MY OWN WORDS, space padded */
    uint16_t plans_set, plans_done;
    uint8_t  star_on, star_made;           /* a fallen star waits to be found (sky.c); its crater is built */
    int16_t  star_x, star_z;
    uint16_t stars_found;
    uint16_t travels;                      /* trips by light (travel.c) */
} meta_t;
static inline bool has_gift(int g);

typedef struct {
    float x, y, z, vy, yaw, pitch, fall_top;
    float vx, vz, bob, bob_y;               /* walking velocity; step phase and the camera's dip from it */
    bool  on_ground, flying, hop;           /* hop: an auto-jump is under way */
    int   hp, food, air, sel;
    int   food_t, regen_t, starve_t, drown_t, hurt_t, swing_t, act_t, step_t, eat_t;
    int   atk_t;                            /* frames since the last attack (its charge) */
    slot_t inv[INV_N];
} player_t;

/* The allocator's arms (alloc.c): the drivers a visit can lead with. */
enum { AR_LIGHTS, AR_PETS, AR_GROW, AR_BUILD, AR_DEEP, AR_RACE, AR_STAR, NARM };

/* The player profile (slot 0): shared by all worlds. */
#define ALBUM_WORDS 3                      /* the profile's first words of album bits (its middle: they cannot grow) */
#define ALBUM_MORE  1                      /* more words at the profile's end (older files end before them: all 0): finds 96 .. 127 */
enum { NIGHTS_GENTLE, NIGHTS_NORMAL, NIGHTS_NONE };
typedef struct {
    uint8_t  music, sound, nights, hat;    /* hat: the player's own (wardrobe) */
    uint32_t best_day, best_frames;        /* today's race */
    uint32_t album[ALBUM_WORDS];           /* discovered album entries */
    uint16_t pin, limit_min;               /* parents: PIN (0 = none), daily minutes (0 = no limit) */
    uint32_t play_day, play_secs, bonus_secs;
    uint8_t  last_slot;                    /* the world played last: first in the list */
    uint8_t  keep_items;                   /* parents: 1 = keep all on death, 0 = a grave (was padding: older files read 0) */
    uint8_t  still_title;                  /* 1 = the title's picture holds still (was padding too) */
    char     wname[SVC_SLOTS][8];          /* each world's name, space padded (all 0: "WORLD n"); older files end before it */
    uint32_t hats;                         /* hats earned (a bit each: gifts, golden lights, photo requests) */
    uint16_t split[16];                    /* today's race: the best run's time at each goal, seconds + 1 (0: none) */
    uint8_t  seasons;                      /* SEASONS_NORTH, _SOUTH (the calendar's, turned half a year), _OFF (always summer) */
    uint8_t  lead, lead_on;                /* the allocator (alloc.c): the arm the last card led with, if any */
    uint16_t arm_a[NARM], arm_b[NARM];     /* each arm's discounted successes and failures, in 1/256 */
    uint16_t visits;                       /* visits settled */
    uint8_t  motion;                       /* VIEW MOTION: 0 full (the step's bob and sway), 1 calm (none: easier on some eyes) */
    uint32_t album_more[ALBUM_MORE];       /* album entries 96 on (life seen, album.c) */
} settings_t;
enum { SEASONS_NORTH, SEASONS_SOUTH, SEASONS_OFF };
enum { SPRING, SUMMER, AUTUMN, WINTER };
#define YEAR_D   32                         /* game days in the world's year (about 6 hours of play) */
#define SEASON_D (YEAR_D / 4)
int  season_now(void);                     /* the world's own year: it begins in the real date's season, then runs on game days (lightkeep.c) */
int  season_shown(void);                   /* the season the land shows where you stand (climate.c season_at): grass, leaves, music */
int  season_of_date(void);                 /* the real date's season (the setting's half of the world) */
float world_year(void);                   /* the world's day of its year, 0 .. YEAR_D (the hour as a fraction) */
int  night_start(void);                    /* the frame of the day the sun goes down: earlier in winter */
extern const char *const season_name[4];

extern meta_t     M;
extern player_t   P;
extern settings_t S;
static inline bool has_gift(int g) { return (M.gifts >> g) & 1; }

/* What happened since the world was opened (RAM only): the card shown when you stop. */
typedef struct {
    uint16_t finds, goals, mined, placed, seeds, saplings, kills, photos, lit, asked;   /* asked: requests done */
    int8_t   tamed, dressed;               /* the newest pet tamed / given a hat this time, -1 none */
    uint16_t split[16];                    /* the race: this run's time at each goal, seconds + 1 */
    uint8_t  plans, plans_done;            /* plans made and finished this visit (plan.c) */
    uint8_t  star_found;                   /* a fallen star found this visit (sky.c) */
    uint8_t  gift_found;                   /* a present found this visit (sky.c) */
    uint8_t  travels;                      /* trips by light this visit (travel.c) */
    uint8_t  harvest, ores, went_light;    /* wheat harvested, ore mined, the arrow set to a light (the allocator's signals) */
    uint8_t  land;                         /* walked in a land in bloom (lands.c; the allocator's GROW) */
    uint32_t goal_f;                       /* M.frames at the last goal reached, or when the visit began: stuck is 10 minutes past it */
} session_t;
extern session_t SES;
extern int        sky_S;                   /* daylight 1 (night) .. 7 (day) */
/* One mood (milestone 8): what the picture and the sound both read. night: the moon is up (light 3 and under), set
 * with the sky; space: the echo's (0 open, 1 room, 2 cave); cave, tense: 0..16, eased in, for the fog. */
typedef struct { bool night; uint8_t space, cave, tense; } mood_t;
extern mood_t     mood;
void mood_tick(void);                      /* once a frame: the space and the tension, eased */
extern uint16_t   sky_col;
extern int        crack_stage;             /* 0 = not mining */
extern int        tgt_x, tgt_y, tgt_z;     /* aimed block (crack + outline), y < 0 = none */
extern bool       in_world;                /* false: the title world behind the title menus */
extern uint32_t   chosen_seed;             /* world code for the next new world, 0 = random */
extern float      view_widen;              /* the view a little wider while gliding (lightkeep.c) */
extern int        bell_dist;               /* the gem bell's last ring: blocks to the ore, -1 none */

/* ---------- wonders (wonders.c) ----------
 * One try per WCELL x WCELL cell of the world; kinds and the gifts their lights
 * give are listed with the world state above. ax, az: the middle of it; x, y, z
 * its old light (lx, ly, lz from the middle); kx, ky, kz its chest. lvl: the
 * level the kind is built from (the island's grass, the geode's middle, the
 * treehouse floor, the tower's top; the ground for the rest), base: the ground. */
typedef struct {
    int16_t  ax, az, x, z, cx, cz;
    uint8_t  y, kind, gold, base, lvl, nochest;
    int8_t   lx, lz, kx, kz;
    uint8_t  ly, ky;
    uint32_t r;
} wonder_t;
bool wonder_in_cell(int cx, int cz, wonder_t *w);  /* the cell's wonder, if it has one */
bool wonder_at(int x, int z, wonder_t *w);         /* the wonder of the cell this column is in */
int  wonder_cell(int v);                           /* the cell a world x or z is in */
int  wonder_cell_size(void);
void wonder_column(const wonder_t *w, int x, int z, int h, uint8_t *c);   /* gen_column's last steps, for the column's cell's wonder */
int  world_spawn_x(void);                          /* where world_spawn puts a new world's start, along x (z = 0) */
bool world_spawn_step(int budget);                 /* the same search in pieces: up to budget height_at calls; true when the start is found (world_spawn_x then answers at once) */
size_t wonders_ram(void);
/* The lights at play: the next one, the pillars in the sky, coming upon one, lighting it. */
enum { PIL_NEXT, PIL_LIT, PIL_GOLD, PIL_BEACON };
typedef struct { int16_t x, z, y; uint8_t kind; } pillar_t;   /* y: the block it stands on, -1 = the ground there */
extern const char *const wonder_name[NWK], *const wonder_hint[NWK], *const gift_name[NWK], *const gift_how[NWK][2];
extern const uint8_t wonder_icon[NWK];
bool wonder_lit(const wonder_t *w);
int  wonder_dist(const wonder_t *w);               /* blocks from the player to its light */
int  wonders_near(wonder_t *out, int max);         /* unlit ones near, the next first */
void wonders_refresh(void);                        /* the next light and the pillars again */
void wonders_reset(void);                          /* a world was put in (new, loaded, the title's) */
void wonders_wake(void);                           /* the first morning: the lights show */
#define ARRIVE_STUCK (3u * 60 * TARGET_FPS)   /* at a wonder that long without lighting it: the arrow to its light */
void wonders_tick(uint32_t frame);                 /* every frame of play */
int  wonder_claim(int x, int y, int z);            /* use on an old light: the gift (-1 none, -2 not a wonder's) */
void wonders_choose(const wonder_t *w);            /* the star chart: this one next */
bool wonders_next(wonder_t *w);
void wonders_next_text(char *b, int n);            /* "SKY ISLAND: 230 AHEAD, LEFT" */
int  wonders_pillars(const pillar_t **p);
int  wonders_rise(void);                           /* the next pillar rising: 32 not yet .. 0 up */
uint32_t wonders_sig(void);

#endif /* LK_WONDERS_H */
