/*
 * plan.h - what plan.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_PLAN_H
#define LK_PLAN_H

/* ---------- the player's plan (plan.c): "next I want to...", one at a time, with its spot ---------- */
enum { PK_NONE, PK_BUILD, PK_DIG, PK_NIGHT, PK_FARM, PK_LIGHT, PK_PHOTO, PK_GEM, PK_HOME, PK_EXPLORE, PK_OWN, NPK };   /* the ideas, in the order offered */
bool plan_on(void);
void plan_text(char *b, int n);            /* "BUILD AT THE LAKE" (40) */
void plan_where(char *b, int n);           /* "120 BLOCKS AHEAD, LEFT", or how to do it (40) */
bool plan_spot(int *x, int *y, int *z);    /* where it is, if it has a spot */
void plan_own_words(const char *w8);       /* the letter entry's words (8, space padded) */
void plan_done(void);                      /* the player's word: hearts, a chime, no prize */
void plan_clear(void);
void plan_tab_open(void);                  /* the PLAN tab of the GOALS screen */
bool plan_tab_update(const input_t *in, int dy);   /* true: close the screen (the arrow was set) */
void plan_tab_draw(uint16_t *fb, rect_t r);
uint32_t plan_sig(void);
size_t plan_ram(void);
size_t requests_ram(void);

#endif /* LK_PLAN_H */
