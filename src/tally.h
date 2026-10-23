/*
 * tally.h - what tally.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TALLY_H
#define LK_TALLY_H

/* ---------- the tally (tally.c): everything a visit did, counted ----------
 * Beside each diary record, one of these with the same seq: per item what was mined,
 * placed, crafted, got, lost to a full bag, used up and broken; per screen how often it
 * opened, its seconds and its presses; the buttons pressed in play, the hotbar, hurts and
 * deaths by cause, hunters and pets by kind, the walk. Read with build/report --tally. */
#define TY_ID  96                          /* item ids kept (NITEM fits) */
#define TY_SCR 32                          /* screens kept (SC_* fit) */
enum { HC_OTHER, HC_BITE, HC_FALL, HC_DROWN, HC_STARVE, NHC };   /* what hurt (BITE: a hunter's) */
#define HC_COLD NHC                        /* the cold (body.c): in the trail only, the tally's record is full */
enum { TE_CRAFT, TE_CRAFT_ALL, TE_CRAFT_NONE, TE_MOVE, TE_SORT, TE_TRASH, TE_UNTRASH, TE_FULL,
       TE_TOAST, TE_SEL, TE_JUMP, TE_TRAVEL, TE_PLAN, TE_SLEEP, NTE };   /* things done, counted */
enum { TR_SEEN, TR_WOKE, TR_CLEARED, TR_BY_ROOM, TR_BY_PIT, TR_BY_GATE, TR_FELL, TR_PAID, TR_TRAPPED, TR_DISARMED, TR_DIED, NTR };   /* in ruins: visits, rooms woken and cleared, the way to the chest, falls, gates paid, traps taken or disarmed, deaths */
enum { TS_SET, TS_CAME, TS_BEATEN, TS_PASSED, NTS };   /* the storyteller's sieges (before milestone 13): announced, met, beaten, passed */
enum { TD_NIGHT, TD_HELD, TD_BITES, TD_STOP_WALL, TD_STOP_WATER, TD_STOP_LIGHT, TD_KILL, TD_PUSH, TD_PUSH_STOP, NTD };   /* the dark (milestone 13): nights, held, bites, stops by defence, raiders killed, pushes, pushes met at the other mouth (mouths changed, nests scouted, walls broken: the trail's TK_MOUTH, TK_SCOUT) */
enum { TV_TRIP, TV_ROOM, TV_CLEAR, TV_TORCH, TV_MEAL, TV_DIED, NTV };   /* in vaults (milestone 11: the kit the player really brings) */
typedef struct {
    uint32_t seq;                          /* the diary record's: 0 = empty */
    uint8_t  ver, pad_[3];
    uint8_t  mined[TY_ID], placed[TY_ID], crafted[TY_ID], got[TY_ID], lost[TY_ID], spent[TY_ID], broke[TY_ID];
    uint8_t  scr_open[TY_SCR];             /* times each screen opened */
    uint16_t scr_secs[TY_SCR], scr_press[TY_SCR];   /* seconds on it, buttons pressed on it */
    uint16_t btn[16];                      /* buttons pressed in play, by bit */
    uint16_t hb_secs[9];                   /* seconds in play with each hotbar slot held */
    uint16_t ev[NTE];                      /* TE_* */
    uint8_t  hurt_by[NHC], died_by[NHC];
    uint16_t hp_by[NHC];                   /* health lost to each */
    uint8_t  kills[8], tamed[8];           /* by MOB_* */
    uint16_t walked;                       /* blocks walked (across the ground) */
    uint16_t deepest;                      /* most blocks under the surface */
    uint16_t wet;                          /* seconds under water */
    uint16_t first_craft;                  /* seconds in when the first thing was crafted, 0 none */
    uint16_t first_menu;                   /* seconds in when a screen first opened, 0 none */
    uint16_t first_lit;                    /* seconds in when the first light was lit, 0 none (the diary says 0 lights lit in an hour's play) */
    uint8_t  vault[NTV];                   /* TV_*: trips, rooms woken, cleared, torches lit and meals eaten inside, deaths inside */
    uint8_t  kit_t[8], kit_f[8];           /* at each trip's start, torches and food carried: 0 1 2 3 4 5-6 7-9 10+ */
    uint8_t  ruin[NTR];                    /* TR_* */
    uint8_t  dark[NTD];                    /* TD_* (version 2; version 1 had siege[NTS] and a pad here: build/report moves its tail) */
    uint16_t swings[3];                    /* attacks on a creature: at full charge, too soon; swings that missed (0 in older records) */
    uint8_t  food_s[8];                    /* each minute in play, the food stock (food_stock): 0-9 10-19 20-29 30-39 40-45 46-59 60-79 80+ */
    uint8_t  wild[2];                      /* boars killed that gave meat, that gave none (the stock was high) */
} tally_t;
_Static_assert(sizeof(tally_t) == 1024, "a tally record (full: a new counter needs a version 3)");
#define TALLY_N    128                     /* kept (128 KB of flash) */
#define TALLY_BLOB (4 * SVC_SLOTS + 1)     /* slot 0's second edit log (save.c's ELB(0, 1)): the profile has none */
void tally_begin(void);                    /* diary_begin */
void tally_frame(const input_t *in);       /* diary_input: every frame */
void tally_tick(void);                     /* diary_tick: once a second in a world */
void tally_put(uint32_t seq);              /* written with the diary's record */
void tally_mined(int id);
void tally_placed(int id);
void tally_crafted(int id);
void tally_got(int id, int n, int left);   /* inv_add: n offered, left did not fit */
void tally_spent(int id, int n);           /* used up: into a recipe, eaten */
void tally_broke(int id);
void tally_ev(int e);                      /* TE_* */
void tally_lit(void);
void tally_wild(bool meat);                /* a boar killed: it gave meat, or none (wild_food_k) */                      /* a light was lit (wonder_claim) */
void tally_hurt(int cause, int hp, bool died);
void tally_kill(int type);
void tally_swing(bool full);               /* an attack on a creature, at full charge or not */
void tally_miss(void);                     /* a swing at nothing */
void tally_tamed(int type);
void tally_vault(int e);                   /* TV_*; TV_TRIP also counts the kit carried */
void tally_ruin(int e);                    /* TR_* */
void tally_dark(int e);                    /* TD_* */
bool tally_get(uint32_t seq, tally_t *t);  /* the record kept beside diary record seq */
const tally_t *tally_now(void);            /* tests: this visit's record so far */
size_t tally_ram(void);

#endif /* LK_TALLY_H */
