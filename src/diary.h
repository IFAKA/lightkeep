/*
 * diary.h - what diary.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_DIARY_H
#define LK_DIARY_H

/* ---------- the play diary (diary.c) ----------
 * One record per visit to a world: when, how long, the seconds spent on each
 * kind of play, what got done, how it ended and (asked on the goodbye card) why.
 * The newest DIARY_N stay on flash, in the blob slot 0's edits would use (the
 * profile has none). Read with build/report; what the game learns from it is for later. */
enum { DA_MOVE, DA_DIG, DA_BUILD, DA_FIGHT, DA_PHOTO, DA_MENU, DA_STILL, DA_IDLE, NDA };   /* a second of play */
enum { DE_OPEN, DE_QUIT, DE_REST, DE_TITLE, DE_CLOSED };   /* how it ended (OPEN on flash: the power went) */
enum { DW_NONE, DW_LATE, DW_DONE, DW_BORED, DW_HARD, DW_LOST, NDW };   /* why, by the player: none, late, did what I wanted, nothing new, too hard, did not know what to do */
enum { DV_NONE, DV_MINED, DV_PLACED, DV_KILL, DV_PHOTO, DV_FIND, DV_GOAL, DV_TAMED, DV_ASKED, DV_LIT, DV_HURT, DV_DIED, NDV };
typedef struct {
    uint32_t seq;                          /* 1, 2, ...: the newest is the highest; 0 = empty */
    uint32_t start;                        /* svc_minutes() when it began (0: no clock) */
    uint16_t secs;                         /* seconds in the world */
    uint16_t act[NDA];                     /* seconds of each kind */
    uint16_t night, under;                 /* seconds after dark, underground (of secs) */
    uint16_t mined, placed, lit_all;       /* lit_all: the world's lights lit by the end */
    uint16_t wday;                         /* the world's day when it began */
    uint16_t last_ago;                     /* seconds from the last thing that happened (last) to the end */
    uint8_t  finds, goals, kills, photos, lit, asked, tamed, hurts, deaths;
    uint8_t  slot, mode, season, end, why, last, gifts, album, pets;
    uint8_t  idle_end;                     /* seconds untouched at the end (255: more) */
    uint8_t  ver;
    uint8_t  lead;                         /* the driver the goodbye card led with last time (cut), 0 none */
    uint8_t  plans, plans_done;            /* plans made and finished this visit */
    uint8_t  flags;                        /* DF_*: what the counters cannot say */
} diary_t;
enum { DF_WENT_LIGHT = 1, DF_HARVEST = 2, DF_ORES = 4, DF_STAR = 8, DF_PLANTED = 16, DF_LAND = 32,
       DF_MINE = 64, DF_UNFAIR = 128 };   /* the second goodbye question: struggled because of my choices / unfair or random */
enum { DS_NONE, DS_MINE, DS_UNFAIR };     /* its rows */
_Static_assert(sizeof(diary_t) == 64, "a diary record");
#define DIARY_N    256                     /* records kept (16 KB of flash) */
#define DIARY_BLOB (4 * SVC_SLOTS)         /* slot 0's first edit log (save.c's ELB(0, 0)) */
void   diary_init(void);                   /* at start: find the newest record */
void   diary_begin(void);                  /* a world was opened: a new visit */
void   diary_input(const input_t *in);     /* every frame: was anything touched */
void   diary_flush(bool all);             /* every frame: the next store of a periodic record, one a frame; all: the rest now */
void   diary_tick(void);                   /* once a second in a world */
void   diary_end(int how);                 /* the visit is over (DE_*): written */
void   diary_why(int why);                 /* the goodbye card's answer (DW_*), after diary_end */
bool   diary_struggled(void);              /* the visit just over had a hit, a death or TOO HARD: ask whose fault */
void   diary_struggle(int ds);             /* the second answer (DS_*) */
void   diary_resume(void);                 /* the parents gave more time: the visit goes on */
int    diary_count(void);                  /* records on flash */
bool   diary_get(int back, diary_t *r);    /* 0: the newest (the open one too), 1: the one before... */
uint32_t diary_seq(void);                 /* the open visit's seq (or the next one's) */
bool   diary_last(diary_t *r);             /* the newest visit that is over (not the one open now) */
size_t diary_ram(void);

#endif /* LK_DIARY_H */
