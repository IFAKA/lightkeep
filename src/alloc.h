/*
 * alloc.h - what alloc.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_ALLOC_H
#define LK_ALLOC_H

/* ---------- the allocator (alloc.c): which driver a visit leads with ---------- */
void  alloc_init(void);                    /* after settings_load */
void  alloc_reset(void);                   /* the priors */
int   alloc_pick(unsigned avail);          /* the arm to lead with among those available (a bit each), -1 none */
void  alloc_reward(int k, int r);          /* the arm led with paid (1) or not (0): every arm fades, that one learns */
float alloc_mean(int k);
void  alloc_tune(float c, int gamma256);   /* the backtest's grid; the game's own values are alloc.c's */
unsigned alloc_engaged(const diary_t *r);  /* what a visit took up, a bit per arm */
void  alloc_choose(int crops, int saplings);   /* the card opens: pick the lead among the arms with something to offer */
bool  alloc_lead(int *arm);                /* the lead, if any */
void  alloc_card_line(char *b, int n);     /* the card's gold line for it (40), "" none */
bool  alloc_welcome(void);                 /* the welcome's line for it; false: nothing to add */
void  alloc_settle(const diary_t *r);      /* a visit is over: settle the lead of the visit before */
void  alloc_why(int why);                  /* the card's answer: NOTHING NEW / TOO HARD / DIDN'T KNOW takes the reward back */
int   alloc_ask_dose(void);                /* pets that may get a new idea this morning */
const char *alloc_arm_name(int k);
size_t alloc_ram(void);

#endif /* LK_ALLOC_H */
