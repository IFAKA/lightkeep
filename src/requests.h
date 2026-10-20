/*
 * requests.h - what requests.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_REQUESTS_H
#define LK_REQUESTS_H

/* ---------- what the pets ask for, and bring (requests.c) ---------- */
enum { T_SELFIE, T_HAT, T_SUNSET, T_NIGHT, T_FLOWERS, T_SWIM, T_HIGH, T_SNOW, T_DESERT, T_CAVE, T_WONDER,
       T_FRIENDS, T_WILD, T_GLOOM, T_HOME, T_PILLAR, T_MAP, T_SKY, T_SEASON, NT };   /* the ideas, easy ones first */
void requests_dawn(void);                  /* a new day: a new idea for each pet without one */
void requests_new_pet(int p);              /* a pet just came: its first idea (a photo together) */
void requests_photo(void);                 /* a photo was just taken: did it show what a pet asked for? */
void requests_away(uint32_t days);         /* back after days away: what the pets found meanwhile, to hand over */
void finds_step(uint16_t pressed);         /* a frame of play: the next pet runs in and hands over its find */
void finds_flush(void);                    /* every find still to come into the inventory now (an action, a save) */
void finds_forget(void);                   /* a world opens: none waiting */
int  finds_left(void);
bool pet_waits(int p);                     /* pet p has finds to come and it is not its turn: it waits in sight */
int  requests_open(void);                  /* how many are open */
void request_text(int i, char *b, int n);  /* "BISCUIT: ME AT SUNSET" (request i of M.req) */
const char *request_help(int i);           /* how to take it */
bool request_spot(int i, int *x, int *y, int *z);   /* a "same view" request: where its photo was taken */
bool photo_thumb(int slot, uint16_t *fb, int x, int y);   /* draw a world's newest photo, 86 x 70; false = none */
void photos_leave(void);                   /* close the photo wall (the title's: its world again) */
bool photo_has_thumb(int slot);
int  photos_in(int slot);                  /* a saved world's photos, read from flash (none loaded) */
void photo_note(int x, int y, int z, int old);      /* a block is about to change */
void photos_live(void);                    /* the live world back, if a photo is showing */
void photos_clear(void);                   /* forget the album in RAM (not on flash) */
void photos_erase(int slot);               /* the world in this slot is gone: so are its photos */
bool photos_write(void);                   /* before a save commits: the album's newest journal entries */
void photos_read(void);                    /* a world was loaded: open its album */
size_t photos_ram(void);
bool photo_title(int k, eye_t *e, uint32_t *tod);   /* the k-th newest photo but maps (album loaded): its eye and time */

#endif /* LK_REQUESTS_H */
