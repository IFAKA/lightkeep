/*
 * lands.h - what lands.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_LANDS_H
#define LK_LANDS_H

/* ---------- the lands (lands.c) ----------
 * A lit light wakes the grass round it: blooms come up over 7 days, crops and saplings grow twice as
 * fast, bunnies and boars come. Stage: 0 lit today .. 7 full; -1 not a land. */
extern const char *const land_name[NWK];
int  land_stage(int x, int z);
int  land_kind(int x, int z);                      /* the kind of the wonder whose land this is; -1 none */
int  lands_look(int x, int z);                     /* the bloom's look here (its texture face, 0..3) */
void lands_column(const wonder_t *w, int x, int z, int h, uint8_t *c);
void lands_light(const wonder_t *w);               /* its light was just lit */
void lands_tick(uint32_t frame);                   /* every frame of play: a new day's blooms */
void lands_find(void);                             /* the album: walking in a land in bloom */
int  lands_growing(int *kind);                     /* lands with more blooms tomorrow; the nearest one's kind */
int  lands_bloomed(uint32_t since, int *kind, bool *full);   /* lands that bloomed more since that real day */
void lands_asof(bool on, uint32_t rday, uint32_t gday);   /* a photo's days (on), or now */
void lands_clear(void);
bool lands_save(void);
void lands_load(bool there);
size_t lands_size(void);
size_t lands_ram(void);

#endif /* LK_LANDS_H */
