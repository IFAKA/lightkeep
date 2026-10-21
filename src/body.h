/*
 * body.h - what body.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_BODY_H
#define LK_BODY_H

/* ---------- your body's heat and wetness (body.c, WORLD.md 5.1) ----------
 * Heats are the climate's numbers: T_FREEZE (48) is 0 C, about DEG a degree. */
#define DEG        10
#define BODY_COMFY (T_FREEZE + 10 * DEG)   /* the felt air (clothed, still) at which the body holds its heat */
#define BODY_CHILL (-10 * DEG)              /* the body this far under (dry and still in the open at 3 C): shivers, no healing */
#define BODY_COLD  (-20 * DEG)              /* ... and this far (dry and still in the open at -10 C): the cold wears health */
#define BODY_HURT  16                       /* a heart lost each this many game minutes while cold */
#define BODY_HALF  30                       /* game minutes for the body to go half way to what it feels */
#define WET_COLD   (15 * DEG)              /* soaked clothes lose half their warmth: as 15 C colder */
#define WET_DRIP   96                       /* wetter than this: drips */
#define BODY_FREE  (-1000)                  /* body_air_hold: the real air */
enum { BS_WELL, BS_CHILL, BS_COLD };       /* the body's state (trail TK_BODY) */

typedef struct { int air, wind, wet, fire, sun, roof, moving; } feel_t;   /* what the body feels, each in heat */
int  body_target(const feel_t *f);         /* the heat it drifts to: 0 well .. under 0 cold (no harm from heat yet) */
int  body_step(int heat16, int target);    /* a game minute's drift, heats x16 */
int  body_dry(int wet, int rain, int soak, int warm);   /* a game minute's wetting (rain 0..255, soak 1 wading, 2 deep) and drying by warmth */

extern int16_t body_heat16;                /* the body's heat x16 (0 well, under 0 cold) */
extern uint8_t body_wet;                   /* 0 dry .. 255 soaked */
extern int     body_air_hold;              /* a test fixes the open air's heat (BODY_FREE: the climate's) */
static inline int body_heat(void) { return body_heat16 / 16; }
static inline int body_state(void) { int h = body_heat(); return h < BODY_COLD ? BS_COLD : h < BODY_CHILL ? BS_CHILL : BS_WELL; }
int  body_air(int x, int y, int z);        /* the air's heat there now: the climate, the hour, under ground the year's mean */
void body_tick(bool moving, int soak);     /* each frame in play; soak: 0 dry, 1 wading, 2 in to the waist */
void body_reset(void);                     /* a world started or loaded: warm and dry */
size_t body_ram(void);

#endif
