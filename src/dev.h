/*
 * dev.h - developer tooling for the loop (PLAN 17): start a world at a night, with food in your cell, at a place, and
 * (stage 2) a readout of the numbers behind the night. Compiled ONLY into LK_DEV builds (tests; make sdl-lk DEV=1):
 * a shipping build contains none of it. Everything is real survival, creative is not touched. Read by lightkeep.h.
 *
 * Environment, read when a NEW world starts (a loaded slot is left alone):
 *   LK_DEV_START=1      (at launch) skip the title: start an unsaved survival world at once (./dev.sh play)
 *   LK_DEV_SEED=n       the world's seed (a number)
 *   LK_DEV_NIGHT=n      the clock at dusk of night n (day n)
 *   LK_DEV_MOON=new|full  the moon's phase for that night (the calendar's moon is moved by the days it takes; sky.c moon_phase)
 *   LK_DEV_FOOD=rich|lean food in the player's cell the way build/loop's camp has it: 8 ripe crops, or 2, and a torch
 *                       (the player moves to the house spot of its cell so the plot lies in one cell; the plot is 8 blocks east)
 *   LK_DEV_AT=dx,y,dz   start there, from the spawn point
 *   LK_DEV_HEAL=1       health and hunger stay full
 *   LK_DEV_PANEL=1      the readout is on from the start (key F3 toggles it in the window): night, moon, the cell's food, hunger, boldness,
 *                       hunters, hunters near, bites and crops eaten with how long ago
 */
#ifndef LK_DEV_H
#define LK_DEV_H

#ifdef LK_DEV
extern int dev_days;                       /* days the moon is moved on (sky.c moon_phase) */
bool dev_autostart(void);                  /* LK_DEV_START=1: the window skips the title and starts an unsaved survival world */
uint32_t dev_seed(void);                   /* LK_DEV_SEED, or 0 */
void dev_at(void);                         /* a new world: LK_DEV_AT moves the player from the spawn (before the world is shown) */
void dev_start(void);                      /* the world is shown: the clock, the moon, the food, heal */
void dev_frame(void);                      /* every game frame: heal */
void dev_crops(int bx, int hz, int gy, int n);   /* n ripe crops on farmland in a plot round bx, hz, ground at gy (shared with build/loop) */
void dev_hint(int kind, int arg);          /* trail hook: bites and eaten crops, for the readout */
void dev_toggle(void);                     /* the readout on or off */
uint32_t dev_sig(void);                    /* 0 when the readout is off, else a hash of what it shows (the frame redraws it when it changes) */
rect_t dev_rect(void);                     /* where it is */
void dev_hud(uint16_t *fb);                /* draw it (through the kit) */
size_t dev_ram(void);
#else
static inline size_t dev_ram(void) { return 0; }
#endif

#endif /* LK_DEV_H */
