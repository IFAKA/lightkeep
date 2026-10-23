/*
 * album.h - what album.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_ALBUM_H
#define LK_ALBUM_H

/* ---------- album and codes (album.c) ---------- */
enum { AL_ITEM, AL_MOB, AL_PLACE, AL_LIFE };
enum { LV_FROG, LV_BAT, LV_MOTH, LV_DRAGONFLY, LV_HERON, LV_MOUSE, LV_OTTER, LV_STRIDER, LV_CRAYFISH, LV_WORM, LV_CRICKET, LV_BLIND, LV_SPIDER,
       LV_FISH, LV_TADPOLE, NLV };                                            /* life seen (AL_LIFE ids), the album's last NLV entries in this order */
enum { PL_DUNGEON, PL_DEEP, PL_PEAK, PL_DESERT, PL_SEA, PL_PET, PL_BEACON, PL_SPRING, PL_SUMMER, PL_AUTUMN, PL_WINTER, PL_STAR,
       PL_ISLAND, PL_GEODE, PL_RUIN, PL_TREE, PL_TEMPLE, PL_SPIRE, PL_TOWER,   /* the wonders in WK_ order */
       PL_LAND0, PL_GIFT = PL_LAND0 + NWK, NPLACE };                         /* their lands in bloom, in WK_ order; a present */
typedef struct { uint8_t kind, id; } album_t;
extern const album_t album[];
extern const int nalbum;
int  album_count(void);
bool album_has(int k);
bool album_item(int id);                   /* item id found (an item not in the collection: false) */
bool life_known(int lv);                   /* this life already seen */
void life_seen(int lv, float x, float y, float z, float reach);   /* it is at x, y, z now: found if it is within reach, in front of you and in the clear (the update's, never a draw's) */
void album_find(int kind, int id);         /* discovered: toast, sound, hat unlocks */
const char *album_name(int k);
const char *album_hint(int k);
void album_icon(uint16_t *fb, int x, int y, int k, bool found);
void places_check(void);                   /* a few times a second while playing */
void code_text(uint32_t v, int nchar, char *out);   /* 5 bits per letter */
bool code_parse(const char *s, int nchar, uint32_t *v);
extern const char code_chars[33];
uint32_t race_code(uint32_t day, uint32_t secs);    /* 20-bit proof of a race time */
#define RACE_GRACE 2                                /* days after the race a friend's console still accepts its code */

#endif /* LK_ALBUM_H */
