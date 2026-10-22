/*
 * trail.h - what trail.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TRAIL_H
#define LK_TRAIL_H

/* ---------- the trail (trail.c): what a visit did, in order ----------
 * Every event of play as 4 bytes (second, kind, arg) in one ring on flash, a VISIT
 * mark (the diary's seq) first: what follows what, how long between. build/report --trail. */
enum { TK_NONE, TK_VISIT, TK_END, TK_MINE, TK_PLACE, TK_CRAFT, TK_CRAFT_NONE, TK_LOST, TK_EAT, TK_BROKE,
       TK_SCREEN, TK_BACK, TK_SEL, TK_IDLE, TK_HURT, TK_DIED, TK_KILL, TK_TAME, TK_GOAL, TK_FIND, TK_ASK,
       TK_LIT, TK_ARRIVE, TK_LAND, TK_TRAVEL, TK_PLAN, TK_PLAN_DONE, TK_SLEEP, TK_ARROW, TK_SETTING,
       TK_TRASH, TK_SORT, TK_BOND, TK_PET, TK_KEEP, TK_WORK, TK_CLAIM, TK_MASTER, TK_NIGHT, TK_SCOUT, TK_MOUTH, TK_TAKE, TK_RULES, TK_TRAP, TK_GUARD, TK_STUCK, TK_GATE, TK_EDGE, TK_ZONE, TK_WEATHER, TK_LIFE, TK_CROP, TK_SKY, TK_BODY, TK_WILD, TK_LEAF, TK_SMALL, TK_TREE, TK_SIGN, TK_HERD, TK_PLANT, TK_HUE, TK_FOOD, TK_FISH, TK_WORM, NTK };   /* WORM: worms (signs.c, fish.c, small.c), 0 walked by one up, 1 picked one up, 2 dug one up, 3 one on the hook at a cast, 4 a bird came down to worm ground | in rain (all out) << 3; FOOD: the food signs (lightkeep.c food_signs), 0 | the stomach << 3 they came on, or food got while they were on, FS_* (1 apple, 2 mushroom, 3 meat, 4 fish, 5 the signs went: food in the stomach or the bag) | the minutes since they came on (31 at most) << 3; PLANT: a wild plant picked, its form PF_* (world.h plant_form) | the season << 3 | its height in texels - 1 << 5 (climate.c plant_shape); FISH: fishing (fish.c), 0 cast, 1 struck at a nibble (it fled), 2 missed the take, 3 hooked, 4 the line snapped, 5 the hook thrown, 6 landed, 7 fish seen in the water scattered as you walked near | the fish's size class (gene >> 5) << 3; HUE: the same plant's colours, its leaves' tone PT_* (climate.c leaf_tone) | its petals FLOWER_R .. W - FLOWER_R << 3 (4: none shown); HERD: grazers came out together (kinds.c kind_herd), how many | its mass class (gene >> 5) << 3; BOND: arg pet | stage << 2; PET: arg pet | PA_* << 2; WORK: arg KW_* (8 | TJ_*: a tame creature's job; 16 | side: a scout's nest); CLAIM, MASTER, TAKE: arg the ring; RULES: a region night's march rule bits; TRAP: side | kind << 2; TAME: 128 | kind (64: climbed out) for a raider; GUARD: a guarded town's night off-screen, bites | held << 7; STUCK: a raider caught on the land, 0 skipped over it, 1 set on the ground, 2 walled in and gone; a Gloom chasing, 3 stepped aside, 4 searched a way, 5 found none; EDGE: crossed a region edge, arg the ring entered; GATE: an iron gate's mask held a raider, side | the defence that held it << 2 | kind << 4 (a mouth with a gate in play, PLAN.md 15); ZONE: walked into a climate zone (climate.c), zone | snow underfoot << 2 | the season (0 deep winter .. 8 high summer) << 3 | on wet ground << 7; WEATHER: the weather where the player is changed, 0 clear 1 rain 2 snow 3 a front's cloud overhead, dry | under a roof or in a cave << 2 | in a thick fog << 3; LIFE: nature's cycle met (milestone 15), LF_* | its stage << 3; CROP: a crop and its soil, 0 wilted in a drought, 1 a ripe one rotted in soaked ground, 2 | the soil's tiredness << 3 | by flowers << 5 | the bees' extra wheat << 6 harvested, 3 a bare field rested a step, 4 ash spread on a tired field, 5 frozen ground refused the hoe or a seed, 6 a crop drowned in a river's flood; SKY: the kind of cloud overhead changed, arg CK_* (climate.h), or SKY_BOW a rainbow stood, SKY_ECL_MOON / SKY_ECL_SUN an eclipse began, SKY_AURORA the northern lights came out; BODY: your body changed, BS_* | wet << 2 | under a roof << 3 | by a fire << 4 | in the wind << 5; WILD: the wild and the weather, WA_* | its kind << 3; LEAF: the season the land shows where you stand changed (its own warmth, climate.c season_at), the shown | the calendar's << 2 | 16 on coming into the world; SMALL: small life met (small.c), 1 a bird flew up as you came near, 2 more than one (a flock) | its song << 2 | on a town's land << 5, 3 a reaction | RC_* << 2 | a boar << 5 (mobs.h); TREE: the shape of the tree a log came from (world.c tree_plan), TH_* | giant << 2 | flagged by the wind << 3 | leaning to a gap << 4 | stag-headed << 5 | a spire << 6; SIGN: a sign of life walked by (signs.c), SG_* | a big kind's dung, prints in snow, a boar's kill << 3 */
#define SKY_BOW 16                         /* TK_SKY: a rainbow stood after the rain */
#define SKY_ECL_MOON 17                    /* TK_SKY: the moon's eclipse began */
#define SKY_ECL_SUN 18                     /* TK_SKY: the sun's eclipse began */
#define SKY_AURORA 19                      /* TK_SKY: the northern lights came out */
enum { WA_SHELTER, WA_DARK, WA_WAVE, WA_MOON, WA_FIELD, WA_ICE, WA_MET, WA_HUNT, NWA };   /* TK_WILD: a wild one went under cover from the rain (its kind; | 64: to rest, more out than the hour holds, mobs.c wild_hour); a rainy night let one more Gloom out; the grazers' wave where you are changed (0 few, 1 usual, 2 many); a night's moon (0 new: one more Gloom, 1 full: one fewer, grazers out); back after years away, young trees came up on your old field (how many, 31 at most); thin ice gave under you; a wild one came near, its gene >> 6 | its body plan (KP_*) << 2; a fox's hunt, 1 caught | a rooter it was after << 1*/
enum { LF_WOOD, LF_BURN, LF_YOUNG, LF_DIED, LF_LAND, LF_TENDED, LF_AWAY, LF_OLD, NLF };   /* TK_LIFE: wood taken from a wild tree (its stage TS_* << 3, its form TF_* << 6); walked into a fire's land (0 black, 1 in flower; 2 its smoke came in reach, 3 the day after's); a young one born near (its kind); a wild one died of its age (its kind); walked onto land that moved (0 a flooded shore, 1 a bare sea floor, 2 a dune, 3 a coast worn back or built out, 4 an ice cap, 5 scree, 6 a river's valley, 7 land green from the past days' rain, 8 cured by a dry spell, 9 a land grazed bare, 10 a wood in fruit, 11 a thicket beside you); a town's land grown green, a season from its founding; back after world years passed away (the years); a wild one near grew old (its kind) */
typedef struct { uint16_t t; uint8_t kind, arg; } trail_ev_t;   /* t: seconds into the visit (VISIT: the seq) */
typedef struct { uint32_t magic, next, cap, pad; } trail_hdr_t; /* next: events written ever */
#define TRAIL_CAP   32768                  /* events kept (128 KB of flash) */
#define TRAIL_BLOB  (2 * SVC_SLOTS)        /* slot 0's photos (photo.c's PHB(0)): the race takes none */
#define TRAIL_MAGIC 0x31525254u            /* "TRR1" */
void trail_init(void);                     /* at start: where the ring is */
void trail_begin(uint32_t seq, int mode);  /* a visit: its mark */
void trail_frame(const input_t *in);       /* every frame in a visit: screens, the hotbar, going idle */
void trail_tick(void);                     /* once a second */
void trail(int kind, int arg);             /* an event (TK_*) */
#define TW_UNDER 0x80                      /* HURT, DIED: the cause | where it happened */
#define TW_NIGHT 0x40
int  trail_where(void);                    /* TW_*: underground (as the diary counts it), after dark */
void trail_flush(void);                    /* to flash (with the diary's writes) */
void trail_end(int how);                   /* DE_* */
size_t trail_ram(void);

#endif /* LK_TRAIL_H */
