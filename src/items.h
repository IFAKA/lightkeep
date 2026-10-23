/*
 * items.h - what items.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_ITEMS_H
#define LK_ITEMS_H

/* ---------- items and crafting (items.c) ---------- */
typedef struct { uint8_t out, n, station, in[3][2]; } recipe_t;
extern const recipe_t recipes[];
extern const int nrecipes;
enum { ST_HAND, ST_TABLE, ST_FURNACE };
int  inv_add(int id, int n);                      /* returns how many did not fit */
int  inv_put(slot_t *inv, slot_t *s);             /* a slot as it is (tools keep their wear) into inv; returns what stays in s */
int  inv_count(int id);
int  inv_room(int id);                           /* how many more of id fit */
void inv_take(int id, int n);
void inv_sort(void);                             /* the bag (not the hotbar): merged and in order */
void hotbar_tick(void);                          /* each play frame: a used-up hotbar slot refills from the bag */
void hotbar_forget(int i);                       /* hotbar slot i was emptied by hand: leave it empty */
bool recipe_known(int r);                  /* by possession: its result or an ingredient held or found (album.c) */
bool can_craft(int r);
void craft(int r);
int  tool_max(int id);
int  break_frames(int b, int held, bool *drops);
int  block_tool(int b);                           /* the tool kind that digs it fastest (K_PICK, K_AXE, K_SHOVEL, K_NONE) */
int  block_drop(int b, uint32_t r, int *n);
#define FOOD_TARGET 30                                /* wild_food_k: the stock it steers to (a day of hunger), */
#define FOOD_HALF   6                                 /* and the points over it that halve the odds */
int  food_stock(void);                                /* the stomach and the food carried, in points */
int  wild_food_k(int stock);                          /* wild food's odds, in 256ths (16 .. 1024) */
void apple_set(uint32_t hour);                        /* the ripe apples' share from the stock, once a game hour (and on a new hour key) */
bool leaf_apple(int x, int y, int z);                 /* this leaf holds a ripe apple: drawn on it, given when it breaks */
void apple_get(uint16_t *cut, uint8_t *salt);           /* the crop now, and held as a photo's (or live again) */
void apple_hold(bool on, uint16_t cut, uint8_t salt);
uint32_t apple_sig(void);                             /* changes when the apples shown change */
size_t food_ram(void);
int  wild_meat(uint32_t r);                           /* a boar's meat, r random */
typedef struct { uint8_t id, n; } loot_t;      /* one kind and how many a chest gave */
#define LOOT_N 10
int  chest_loot(int x, int y, int z, loot_t *out, int *hat, bool *jackpot);   /* what it gave: how many kinds */
int  weapon_damage(int held);                  /* at full charge */
int  weapon_charge(int held);                  /* frames to full charge */
int  hit_damage(int held, int since);          /* a swing since frames after the last */

#endif /* LK_ITEMS_H */
