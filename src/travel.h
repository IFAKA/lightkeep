/*
 * travel.h - what travel.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_TRAVEL_H
#define LK_TRAVEL_H

/* ---------- travel by light (travel.c): between the lights the player lit and their beacons ---------- */
#define TRAVEL_FRAMES 60                   /* the fade: 1 s to black, 1 s back (as sleeping) */
void travel_open(int x, int y, int z);     /* use on a lit light or a beacon: the list, or why none yet */
int  travel_keep(void);                    /* the keep slot of the beacon it was opened at, -1 none */
int  travel_hubs(void);                    /* hubs listed */
void travel_hub_text(int k, char *name, char *where, int n);   /* "GIANT TREE", "420 AHEAD, LEFT" */
void travel_go(int k);                     /* the one chosen: the fade begins */
void travel_tick(void);                    /* a frame of the fade; lands the player at its black */
int  travel_fade(void);                    /* frames of the fade left, 0 none */
size_t travel_ram(void);

#endif /* LK_TRAVEL_H */
