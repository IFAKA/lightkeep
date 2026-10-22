/* storm.h - lightning and thunder (storm.c) */
#ifndef LK_STORM_H
#define LK_STORM_H

enum { ST_STRIKE, ST_NEAR, ST_THUNDER, ST_FIRE, ST_HURT, ST_FULG, ST_SPLIT, ST_BEAST, NST };   /* the counts: a bolt, one that landed in the window, a thunder heard, a block set alight, a shock, sand fused, wood split or rock cracked, an animal shocked */

void storm_tick(uint32_t frame);           /* every frame of play: thunder on its way, fires, now and then a bolt under a cumulonimbus */
void storm_reset(void);                    /* a world started or loaded: a clear sky, nothing burning */
int  storm_flash(void);                    /* the light of the bolt now at the player's eyes, 0 .. 255 */
void storm_strike(int x, int z, int dist, uint32_t h);   /* a bolt comes down at (x, z), dist blocks from the player (tests) */
int  storm_thunder_wait(int dist);         /* frames from the flash to the sound: sound goes 340 m/s, a block is a metre */
int  storm_count(int k);                   /* ST_* so far (tests) */
int  storm_burning(void);                  /* blocks burning now (tests) */
bool storm_fire_near(float x, float z, int r, float *fx, float *fz);   /* the nearest block burning within r blocks: animals flee it */
size_t storm_ram(void);

#endif
