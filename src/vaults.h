/*
 * vaults.h - what vaults.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_VAULTS_H
#define LK_VAULTS_H

/* ---------- vaults (world.c makes them, vaults.c runs them) ----------
 * A vault is 2-5 rooms in a chain, deep down: a dark refuge where the land's hunters den (LIFE.md 15). At each
 * door the HUD shows the room's hunters and the biggest, and its chest; a torch in the room holds back the ones
 * shier than DK_LIGHT_BOLD; they wake when the player steps in or touches the chest, and defend it. Kills are kept
 * in the save (and thin the cell above). A bag dropped in a room is guarded by the ones left alive there. */
typedef struct { uint8_t id, n; } loot_t;
#define DCELL      24                      /* one vault cell in three */
#define VROOMS     5
#define MAX_VAULTS 16                      /* vaults with kills kept in a save (the farthest forgotten first) */
typedef struct {
    int16_t cx, cz;                        /* its cell */
    int8_t  n;                             /* rooms */
    int     x0, z0, y0;                    /* the grid's corner; y0: the floor */
    int16_t rx[VROOMS], rz[VROOMS];        /* each room's corner (walls at +0 and +6) */
    int16_t dx[VROOMS], dz[VROOMS];        /* the door into each room (room 0: the way in) */
    int16_t kx[VROOMS], kz[VROOMS];        /* each room's chest, on the floor + 1 */
    uint32_t h;
} vault_t;
bool vault_in_cell(int cx, int cz, vault_t *v);
bool vault_at(int x, int z, vault_t *v);
int  vault_room_col(const vault_t *v, int x, int z, bool *wall, bool *door);   /* the room whose footprint holds it, -1 none */
int  vault_room_in(int x, int y, int z);  /* the room at a block (walls and doors too), -1: no vault room there */
int  den_pack_at(int x, int z);           /* the hunters that den together under a place: the land's usual pack */
void den_member(int x, int z, int j, int pack, int *gene, int *bold);   /* its j-th (0 the shyest): kind and boldness, the cell's */
int  vault_count(const vault_t *v, int k);                  /* hunters room k holds before any kill (the pack deepest first) */
int  vault_biggest(const vault_t *v, int k);                /* the kg of the biggest awake there now (0: none left) */
void vault_member(const vault_t *v, int k, int q, int *gene, int *bold);   /* room k's q-th (0 the shyest): its kind and boldness */
void vault_state(const vault_t *v, int k, int *left, int *calm, int *calm_max);   /* left to wake (after kills and the torch); calm_max: the shy a torch holds */
int  vault_loot(const vault_t *v, int k, loot_t *out, bool *rare);              /* what room k's chest holds */
bool vault_chest(int x, int y, int z, vault_t *v, int *k);  /* a vault's chest block: which */
bool vault_locked(int x, int y, int z);   /* a vault's chest with hunters left in its room (wakes it): not opened, not broken */
void vault_touch(int x, int y, int z);    /* the player hit or opened a block: a vault's chest wakes its room */
void vault_tick(uint32_t frame);          /* in play: rooms wake, the hunters out match what is left */
void vault_killed(int tag);               /* a vault's hunter died (its mob's tag) */
bool vault_hud(char l[3][48], int *col);  /* the door's lines when near one; col: 1 hunters wait, 0 clear */
uint32_t vault_sig(void);
void vaults_clear(void);
bool vaults_save(void);
size_t vaults_size(void);
void vaults_load(bool there);
size_t vaults_ram(void);
bool vault_kit_next(void);                /* DOWN at a door, before the day's kit is set: the next split; false: not at one */
bool vault_kit_take(int meal);            /* a torch (0) or a meal (1) used in a vault room: false, refused (the kit is spent) */
bool vaults_kit_save(void);
size_t vaults_kit_size(void);
void vaults_kit_load(bool there);
int  vault_kills(int cx, int cz, int k);  /* tests: kills kept for a room */

#endif /* LK_VAULTS_H */
