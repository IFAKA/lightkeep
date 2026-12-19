/*
 * state.h - the game state every file shares: the world's meta, the player, the settings. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_STATE_H
#define LK_STATE_H

typedef struct {                           /* everything a save holds besides the edits */
    uint32_t seed, tod, day, goals, frames, last_today, mined, kills, daily_day;
    uint8_t  mode, season, start, aged;    /* season: 1 + the one last seen (a new one is said); start: 1 + the one the world began in (the real date's), 0 an older save;
                                              aged: world years nature ran on while the player was away (AWAY_YEAR_D a year) */
    float    sx, sy, sz;                   /* spawn point */
    pet_t    pets[MAX_PETS];
    uint8_t  cut_wonders[4];               /* (the wonders' gifts, sight and chart: cut, PLAN 19; the bytes stay, older saves hold them) */
    int16_t  cut_tgt[2];
    uint16_t cut_lit[2];
    uint8_t  fav[MAX_PETS];                /* each pet's favourite block (what you build near it): id | sureness << 6 */
    uint32_t cut_tame_magic;               /* (a town's tame hunters: cut, PLAN 19; the bytes stay) */
    uint8_t  cut_tame[48][2];
    uint8_t  plan, plan_pet, plan_y, plan_told;   /* the player's plan (plan.c): its kind (0 none), pet, spot; told: the hint was given */
    int16_t  plan_x, plan_z;
    char     plan_own[8];                  /* MY OWN WORDS, space padded */
    uint16_t plans_set, plans_done;
    uint8_t  star_on, star_made;           /* a fallen star waits to be found (sky.c); its crater is built */
    int16_t  star_x, star_z;
    uint16_t stars_found;
    uint16_t cut_travels;                  /* (trips by light: cut) */
} meta_t;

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

/* What happened since the world was opened (RAM only): the card shown when you stop. */
typedef struct {
    uint16_t finds, goals, mined, placed, seeds, saplings, kills, photos, lit, asked;   /* asked: requests done */
    int8_t   tamed, dressed;               /* the newest pet tamed / given a hat this time, -1 none */
    uint16_t split[16];                    /* the race: this run's time at each goal, seconds + 1 */
    uint8_t  plans, plans_done;            /* plans made and finished this visit (plan.c) */
    uint8_t  star_found;                   /* a fallen star found this visit (sky.c) */
    uint8_t  gift_found;                   /* a present found this visit (sky.c) */
    uint8_t  harvest, ores;                /* wheat harvested, ore mined (the allocator's signals) */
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

#endif /* LK_STATE_H */
