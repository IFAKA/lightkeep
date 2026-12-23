/*
 * raft.h - the raft (raft.c): one a world, a few boards afloat on deep water that you sit in. In it you glide on the
 * surface at twice the walk (RAFT_K), turn with the stick and cannot leave the water; the use key gets out and it
 * stays where it floats, the use key aimed at it gets in again, the break key aimed at it takes it back into the bag.
 * No hunter's bite lands on a rider (raft_safe). Included by lightkeep.h.
 */
#ifndef LK_RAFT_H
#define LK_RAFT_H

enum { RAFT_NONE, RAFT_AFLOAT, RAFT_RIDING };
typedef struct { uint8_t on, pad[3]; float x, y, z, yaw; } raft_t;   /* 20 B, saved as is; y: the water's face under it */
extern raft_t raft;
#ifndef RAFT_K
#define RAFT_K 2.0f                        /* its speed against a walk's (3.0 put 8% of a turning ride over 33.3 ms on the Pico model: raftscene.sh) */
#endif

void   raft_clear(void);                   /* a new world or a load: none */
bool   raft_fits(float x, float z, int wy);/* the cells 1.3 blocks round x, z are all water two deep with air over it at row wy: no land within 1.3 blocks */
bool   raft_place(int cx, int cz, int y0); /* lay it on the water at cell cx, cz (the top of the water near row y0); false: no deep water there */
void   raft_use(void);                     /* the use key with the raft item held: lay it where the cross rests */
bool   raft_press(bool use, bool brk, float dx, float dy, float dz);   /* the use / break press, the look along dx, dy, dz: get in, get out, take it up (true: it was the raft's) */
void   raft_ride(float tx, float tz);      /* a frame of riding: tx, tz the stick's push; moves the player (P) on the water */
void   raft_leave(void);                   /* get out where it floats */
float  raft_stroke(void);                  /* blocks ridden this trip: the oars' stroke */
bool   raft_safe(void);                    /* a rider: no bite lands */
uint32_t raft_sig(void);                   /* changes as it moves or turns: the view is redrawn */
size_t raft_ram(void);
size_t raft_size(void);                    /* its record in a save */
bool   raft_save(void);
void   raft_load(bool there);              /* the record, or none if the save ends before it */
void   raft_loaded(bool dead);             /* after the player is read: a rider is where it floats (dead: out of it) */
#endif
