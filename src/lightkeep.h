/*
 * lightkeep.h - shared declarations of the block-world game (the files in games/lightkeep).
 * lightkeep.c has the overview of the game and of the files. Each file X.c declares what it offers in X.h,
 * included at the end of this one.
 */
#ifndef LK_H
#define LK_H

#include <stdbool.h>
#include <string.h>
#include "game.h"
#include "gfx.h"
#include "services.h"

#define GAME_TITLE "LIGHTKEEP"             /* the product name (HISTORY.md, The name) */

/* Drawing on two cores (GAME_CORES, see game.h): what game_draw writes is kept once per core. */
#ifdef GAME_CORES
#define NCORES GAME_CORES
#define CORE   game_core()
#else
#define NCORES 1
#define CORE   0
#endif

/* ---------- build-time knobs ---------- */
#ifndef LK_VIEW_W
#define LK_VIEW_W   320
#endif
#ifndef LK_VIEW_H
#define LK_VIEW_H   240
#endif
#ifndef LK_SCALE
#define LK_SCALE    2
#endif
#ifndef LK_MAX_DIST
#define LK_MAX_DIST 20
#endif
#ifndef LK_FAR                             /* 1: a far view past the real blocks, a height grid (world.c far_*, render.c far_trace); 0: the world ends at LK_MAX_DIST as before */
#define LK_FAR      1
#endif
#define FAR_S       4                      /* the far grid: one sample per FAR_S x FAR_S blocks, */
#define FAR_JOB_MAX 6                      /* cells the job makes a frame at most (a cell is 60 k insns on the other core, counted in the governor's budget) */
#define FAR_PER_FRAME 3                    /* cells of the far grid made a frame when the ring moved (a cell is 66 k insns: 6 a frame was a 0.4 M spike that pushed frames past 33.3 ms; twice that when the ring is a row behind) */
#define FAR_C       28                     /* FAR_C x FAR_C of them around the player (a ring), so it reaches FAR_C / 2 * FAR_S = 56 blocks */
#ifndef LK_FAR2                            /* a second, coarser far grid past the first (a cell 4 times as wide), out to 224 blocks; 0: the land ends at 56 */
#define LK_FAR2     1
#endif
#define FAR_N       (FAR_C * FAR_C)
#define FAR2_S      16                     /* its cell, blocks; FAR_C x FAR_C of them too (784 B), kept after the first grid in far_g */
#ifndef LK_ADAPT
#define LK_ADAPT    2
#endif
#ifndef LK_DAY_LEN                         /* frames of one day + night: 12 minutes */
#define LK_DAY_LEN  (12 * 60 * TARGET_FPS)
#endif
#ifndef LK_START_TOD                       /* time of day a new world starts at */
#define LK_START_TOD (LK_DAY_LEN / 15)
#endif
#ifndef LK_AUTO_ENTROPY                    /* (tests) the world an autostart makes: its seed's entropy and its mode */
#define LK_AUTO_ENTROPY 1
#endif
#ifndef LK_AUTO_MODE
#define LK_AUTO_MODE MODE_SURVIVAL
#endif
#ifndef LK_AUTOSTART                       /* 1: skip the title, start survival (CPU estimate) */
#define LK_AUTOSTART 0
#endif
#ifndef LK_MOUSE_SENS                      /* look: radians per mouse pixel (~0.2 deg) */
#define LK_MOUSE_SENS 0.0035f
#endif
#ifndef LK_EDIT_CAP                        /* changes in RAM (6 B each): the regions the window touches and every change not saved yet; the rest is on flash (PLAN 19.9 step 12b) */
#define LK_EDIT_CAP 4096
#endif
_Static_assert(LK_EDIT_CAP < 65536, "edit indices are 16-bit (hash chains, the save's change records)");

#define RW     (LK_VIEW_W / LK_SCALE)      /* ray grid */
#define RH     (LK_VIEW_H / LK_SCALE)
#define VX     ((SCREEN_W - LK_VIEW_W) / 2)
#define VY     ((SCREEN_H - LK_VIEW_H) / 2)

#ifndef WIN                                /* columns kept in RAM per axis (the map tool keeps more) */
#define WIN    48
#endif
#define WH     128                        /* world height */
#define DL     64                         /* the rows kept in every column (the dense part); the rows DL..WH-1 live in a pool of slabs (world.c, PLAN 19.9) */
#define DLS    6                          /* log2 of DL */
_Static_assert(DL == 1 << DLS, "DL is 1 << DLS");
#ifndef LK_SLABS
#define LK_SLABS 512                      /* slabs in the pool, the shared empty one included: columns that have a block, or a light, at row DL or over take one */
#endif
#define BUILD_TOP (WH - 6)                 /* highest placeable y + 1: the eye stays below WH */
#define SEA    21
#define BORDER_XZ 30000

#if LK_MAX_DIST + 4 > WIN / 2
#error "LK_MAX_DIST must stay inside the RAM window (WIN / 2 - 4)"
#endif

#define XS     DL                          /* storage: ring of columns, [slot z][slot x][y], the dense rows y < DL */
#define ZS     (WIN * DL)
#define FX     16
#define ONE    (1 << FX)
#define TCAP   (1 << 24)
#define PI_F   3.14159265f

/* ---------- blocks ----------
 * A cell is one byte. Its low 5 bits are a code: codes 0..23 are block ids
 * 0..23 and code 24 (DCODE) is the door (id DOOR); their top 3 bits hold torch
 * light 0..7. Solid opaque blocks never need light (a face takes the light of
 * the cell in front of it), so codes 25..31 use the top 3 bits as a page:
 * id = 24 + (code - 25) * 8 + top bits (DOOR's own place in the pages is never
 * used). That gives up to 81 block ids in one byte. Only cells are coded, in
 * RAM: saves hold ids. Ids 25..31 must stay plain solid opaque blocks: raw code
 * lookups (code_flags) rely on it. */
enum {
    AIR, GRASS, DIRT, STONE, COBBLE, PLANKS, LOG, LEAVES, SAND, WATER, SNOW, GRAVEL,
    TORCH, CROP0, CROP1, CROP2, SAPLING, RETIRED_BEACON, GLASS, LAMP, FLOWER_R, FLOWER_Y, FLOWER_B, FLOWER_W,
    BEDROCK, COAL_ORE, IRON_ORE, GEM_ORE, TABLE, FURNACE, CHEST, CHEST_OPEN,     /* solid opaque only */
    MOSSY, FARMLAND, STONEBRICK, BRICKS,
    PAINT0, PAINT11 = PAINT0 + 11,         /* painted blocks, 11 colours + the last id is the iron gate (GATE) */
    DOOR,                                  /* light passes: cell code DCODE (see doors below) */
    LOG_X, LOG_Z,                          /* a log lying along x or z (placed against that face); a LOG stands */
    GRAVE,                                 /* what you carried when you died (see the grave below); never an item */
    BED,                                   /* sleep: your home (see getting home below) and the night skipped; its head (the pillow) is at +x */
    BED_NX, BED_Z, BED_NZ,                 /* the same bed with its head at -x, +z, -z (placed with the head away from you) */
    RETIRED_LIGHT, RETIRED_GOLDLIGHT, RETIRED_LIT,   /* the wonders' old lights (cut, PLAN 19.5): never made or placed; the ids stay so no other id moves (save.c maps one in an old save) */
    CRYSTAL, SANDSTONE, ICE,               /* what the geodes, desert temples and frost shrines are made of */
    SUNSTONE,                              /* the desert's gift: a light that keeps the shy hunters off */
    BLOOM,                                 /* a woken land's flower (lands.c): glows; its look is its land's (faces 0..3) */
    NBLOCK
};
_Static_assert(NBLOCK <= 64, "blocks are items 0..63");
static inline bool is_bed(int b) { return b == BED || (b >= BED_NX && b <= BED_NZ); }
static inline void bed_head(int b, int *x, int *z) { *x = b == BED ? 1 : b == BED_NX ? -1 : 0; *z = b == BED_Z ? 1 : b == BED_NZ ? -1 : 0; }   /* which way the pillow is */
#define BEDPAGE (25 + ((BED - 24) >> 3))       /* the cell code of the beds' page (PAGE0, DIRECT below) */
_Static_assert((BED - 24) >> 3 == (BED_NZ - 24) >> 3, "the beds share a page");
#define BM     31
#define LSH    5
#define DIRECT 24                          /* first paged id */
#define DCODE  24                          /* the door's cell code */
#define PAGE0  25                          /* first page code */
#define NPAINT 12
#define GATE PAINT11   /* iron bars (PLAN.md section 15): a mouth with one counts every defence built there */
_Static_assert(NBLOCK <= DIRECT + (BM + 1 - PAGE0) * 8, "block ids must fit the pages");

/* Every direct code was taken, so BLOOM (see-through: it needs light bits) has COBBLE's
 * and COBBLE (solid opaque: it needs none) has BLOOM's place in the pages. COBBLE because
 * a paged block costs the ray march more and cobble is the solid block least seen in the
 * world as generated (dungeons only; gravel, the first choice, lines every sea floor:
 * +0.5% a frame). Saves hold ids: the swap is only in RAM. Raw readers of a code
 * (code_flags, the ray march) map it too. */
#define XSWAP(id) ((id) == COBBLE ? BLOOM : (id) == BLOOM ? COBBLE : (id))
static inline int cell_id(int c)
{
    int k = c & BM;
    if (k < DCODE) return k == COBBLE ? BLOOM : k;         /* one compare on each path */
    if (k == DCODE) return DOOR;
    int id = DIRECT + ((k - PAGE0) << 3 | c >> LSH);
    return id == BLOOM ? COBBLE : id;
}
static inline uint8_t cell_of(int id)
{
    id = XSWAP(id);
    return (uint8_t)(id < DIRECT ? id : id == DOOR ? DCODE : (PAGE0 + ((id - DIRECT) >> 3)) | ((id - DIRECT) & 7) << LSH);
}
/* A LOG cell is solid and opaque, so it needs no light bits: they hold a wild tree's branch, a pole thinner than the
   block, 2 x the bits sixteenths across (0: the whole block, a trunk). Saves hold ids, so it is the generator's alone:
   a log the player puts is whole. */
#define BRANCH(r) ((uint8_t)(LOG | (r) << LSH))
static inline int branch_r(int c) { return (c & BM) == LOG ? c >> LSH : 0; }
static inline int cell_light(int c) { return (c & BM) <= DCODE && (c & BM) != LOG ? c >> LSH : 0; }

#define F_SOLID  1                         /* collides */
#define F_OPAQUE 2                         /* stops light (and skylight: the height map) */
#define F_SUB    4                         /* drawn as a smaller box inside its cell */
#define F_LIGHT  8                         /* emits light 7 and is always fully lit */
#define F_GLASS  16                        /* rays see through all but the frame */
#define F_CROSS  32                        /* plants: two see-through pictures crossed in an X */
#define F_GLOW   64                        /* always drawn fully lit, but lights nothing (crystals, a sleeping light) */
extern const uint8_t bflag[NBLOCK];
/* What a block is made of (WORLD.md section 3): every rule of heat, water, wind, cold and lightning reads the
   material, not the block, so a new block gets them all by naming its material. Heats are on the climate's scale
   (climate_temp_now: T_FREEZE about 0 C); a flame's heat is 255. */
enum { MAT_AIR, MAT_WATER, MAT_ICE, MAT_SNOW, MAT_SOIL, MAT_SAND, MAT_GRAVEL, MAT_STONE, MAT_WOOD, MAT_LEAF,
       MAT_PLANT, MAT_GLASS, MAT_METAL, MAT_LIGHT, MAT_CLOTH, MAT_FLESH, NMAT };
typedef struct {
    uint8_t burn;                          /* the heat that sets it alight (0: never burns); a drought lowers it */
    uint8_t fuel;                          /* how long it burns, in game minutes */
    uint8_t ash;                           /* the block it leaves when burnt (AIR: gone) */
    uint8_t melt, hot;                     /* warmer than melt it turns into hot (0: never) */
    uint8_t freeze, cold;                  /* colder than freeze it turns into cold (0: never) */
    uint8_t soak;                          /* how much water it holds (0 none .. 255 a sponge) */
    uint8_t shelter;                       /* over you, how much rain, wind and sky it keeps off (255: all) */
    uint8_t conduct;                       /* lightning goes to it and along it (0 .. 255) */
} mat_t;
#define DEG        10                      /* the climate's heat unit: T_FREEZE (48) is 0 C, about DEG a degree */
#define T_FREEZE 48                        /* water freezes, snow lies: the climate's cold line (climate.c T_COLD) */
extern const uint8_t bmat[NBLOCK];
extern const mat_t mat[NMAT];
static inline const mat_t *mat_of(int b) { return &mat[bmat[b]]; }
extern uint8_t cflag[BM + 1];              /* a raw code's flags (world_reset fills it): paged codes plain solid blocks */
static const uint8_t cmap[BM + 1] = {      /* a raw code's id where the code alone says it (paged codes: themselves), for cflag */
    0, 1, 2, 3, BLOOM, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, DOOR, 25, 26, 27, 28, 29, 30, 31};
_Static_assert(COBBLE == 4 && DCODE == 24, "cmap's swapped and door codes");
static inline int code_flags(int c) { return cflag[c & BM]; }   /* of a raw cell */

/* ---------- items: blocks are items 0..63, the rest follow ---------- */
enum {
    I_STICK = 64, I_COAL, I_IRON, I_GEM, I_RAW_MEAT, I_COOKED_MEAT, I_APPLE, I_SEEDS, I_WHEAT,
    I_BREAD, I_PICK1, I_PICK2, I_PICK3, I_AXE1, I_AXE2, I_AXE3, I_SHOVEL1, I_SHOVEL2,
    I_SHOVEL3, I_SWORD1, I_SWORD2, I_SWORD3, I_HOE, I_BUCKET, I_WATER_BUCKET, I_MUSHROOM, I_ROD, I_RAW_FISH, I_COOKED_FISH, I_WORM, I_FROG, I_CRAYFISH,
    I_HIDE, I_COAT1, I_COAT2, I_COAT3, I_PICK4, I_AXE4, I_SHOVEL4, I_SWORD4, I_RAFT, NITEM   /* (appended: ids never move; PLAN 13: the coats are tiers 1-3, the sky-gem tools tier 4) */
};
enum { K_NONE, K_BLOCK, K_MAT, K_FOOD, K_PICK, K_AXE, K_SHOVEL, K_SWORD, K_HOE, K_ROD, K_COAT };

typedef struct { const char *name; uint8_t kind, tier, food; } item_t;
extern const item_t items[NITEM];

typedef struct { uint8_t id, n; uint16_t dur; } slot_t;
#define INV_N  36                          /* 0..8: hotbar */

/* ---------- game state shared between files ---------- */
enum { MODE_SURVIVAL, MODE_CREATIVE, MODE_DAILY, MODE_BUILD };   /* (the numbers are in saves) */
/* BUILD is the builder's world: flat land, flight, no harm, free blocks, no night hunters. It has creative's powers.
   MODE_CREATIVE (the same powers on normal land) is a developer capability: only a build with -DLK_DEV has it.
   LK_DEV_MENU adds its row to the new-world screen (make sdl-lk DEV=1). */
#ifdef LK_DEV
#define IS_CREATIVE(m) ((m) == MODE_BUILD || (m) == MODE_CREATIVE)
#else
#define IS_CREATIVE(m) ((m) == MODE_BUILD)
#endif
#define CREATIVE() IS_CREATIVE(M.mode)
#define FLAT_Y (SEA + 4)                   /* a BUILD world's grass: over the shore's sand, no water */

/* A tame creature. It lives in the save; while it is near, a mob stands for it. */
typedef struct {
    uint8_t type, hat, sit, bond;          /* type 0 = none; bond: time together, only grows (BOND_*) */
    char    name[8];                       /* not 0-terminated when 8 long */
    float   x, y, z;
} pet_t;
#define MAX_PETS 4                         /* three you tame, and room for the owl of a giant tree */


/* LK_HOT marks the functions a frame spends its time in (the view's ray march and shading): the Pico build (-DLK_HOT_SRAM)
   puts them in SRAM, where the SDK's start-up copies them from flash (section .time_critical.*), because the 16 KB flash
   cache holds only a part of that code (PICO.md). Elsewhere it is nothing. */
#ifdef LK_HOT_SRAM
#define LK_HOT __attribute__((section(".time_critical.lk_hot")))
#ifndef LK_SPLIT
#define LK_SPLIT                           /* (render.c: the view's code in pieces small enough for SRAM) */
#endif
#else
#define LK_HOT
#endif

/* ---------- each system's declarations: one header per file, named after it (keeps.c: keeps.h) ---------- */
#include "state.h"
#include "world.h"
#include "climate.h"
#include "storm.h"
#include "render.h"
#include "mobs.h"
#include "eco.h"
#include "small.h"
#include "signs.h"
#include "dens.h"
#include "fish.h"
#include "raft.h"
#include "kinds.h"
#include "items.h"
#include "ui.h"
#include "audio.h"
#include "save.h"
#include "menus.h"
#include "words.h"
#include "title.h"
#include "marker.h"
#include "guide.h"
#include "sky.h"
#include "trail.h"
#include "diary.h"
#include "tally.h"
#include "dev.h"
#include "measure.h"
const uint8_t *hood_rgb(int k);          /* render.c: a hood color's red, green, blue */
#ifdef LK_COOP                      /* coop.c: two players on one Wi-Fi */
enum { COOP_OFF, COOP_HOST, COOP_SEEK, COOP_WAIT, COOP_GUEST };
typedef struct { uint16_t has; int16_t hp, food; slot_t inv[INV_N]; } bag_t;   /* what the friend carries in this world */
#define NFRIEND 8
typedef struct { uint32_t who; char name[8]; bag_t bag; } friend_t;
extern friend_t coop_friends[NFRIEND];   /* (host) who has played this world, newest first, with their items; save.c keeps them */
int  coop_mode(void);
void coop_open(void);                /* this world is open to a friend */
void coop_seek(void);                /* look for open worlds */
void coop_stop(void);
int  coop_found(void);
const char *coop_found_name(int i);
void coop_ask(int i);
bool coop_asked(void);               /* someone waits for the host's yes */
const char *coop_asker_name(void);   /* their name; "NEW: SAM" when someone else of that name has played here */
const char *coop_peer_name(void);    /* the other one's name ("": none here) */
int  coop_peer_hood(void);
void name_text(char out[9], const char in[8]);   /* a padded name as a string */
void coop_answer(bool yes);
void coop_start(const meta_t *m, float x, float y, float z);   /* lightkeep.c: the friend's copy of the host's world */
void coop_change(int x, int y, int z, int b);                  /* world.c: every block change */
void coop_want_region(int rx, int rz);
int  world_coop_region(int rx, int rz, int from, svc_change_t *out, int max);
void world_coop_set(int x, int y, int z, int b);
bool coop_far(void);                 /* a relay is set (LK_RELAY): friends on other networks can join by code */
const char *coop_code(void);         /* "" when this game is not on the relay */
void coop_join_code(const char *c);  /* (looking) meet the host with this code on the relay */
bool coop_relay_lost(void);
void coop_tick(void);
bool coop_peer(float *x, float *y, float *z, float *yaw);
typedef struct { int id, swing; bool push, hurt, raft, eat, line, sleep; float lx, ly, lz; } coop_act_t;   /* what the other one is doing */
bool coop_peer_act(coop_act_t *a);
void item_sprite(int id, uint8_t px[64], uint8_t rgb[6][3]);   /* ui.c: an item's icon as sprite art */
uint32_t coop_sig(void);
uint32_t coop_menu_sig(void);
int coop_ping(void);
void coop_fight_toggle(void);
int coop_fight(void);
uint16_t coop_press(uint16_t pressed, uint16_t held, float dx, float dy, float dz, float wall);
int coop_me(void);                   /* 1 (host) or 2, for the players screen */
void coop_bot(int toggles);          /* the stress demo: walk, place and break */
#endif

/* ---------- game flow and player (lightkeep.c) ---------- */
extern int cur_slot;                       /* world slot being played, -1 = not saved */
extern int aim_use;                        /* the cross rests on a block that does something when used: the use mark */
void start_world_fade(int slot, int mode); /* the same from a menu: fades the title out first, then start_world */
void start_world(int slot, int mode);      /* slot 1..3 (load or new), -1 = daily / unsaved */
void tool_wear(int n);                     /* the tool in hand wears n uses (breaks at none left) */
void autosave_loaded(void);                /* a world was just read from its slot: the autosave has nothing to add (save.c load_world) */
extern uint32_t save_count;                /* saves of the world made since start (the power check counts them) */
bool save_now(bool say);                   /* save the world (slot > 0): false and a toast if refused (say: even if the last one was too); counted in the trail */
extern bool save_bad;                      /* the last save was refused */
void quit_to_title(void);
void quit_to_title_fade(void);             /* the same from a menu: fades out first */
void title_back(void);                     /* ... and leaving it: the title's own world again */
void respawn(void);
void update_sky(void);                     /* sky colour and daylight from M.tod */
void player_unbury(void);                   /* the land made again rose into you: stand on it */
void player_hurt(int dmg, float kx, float kz, int cause);   /* cause: HC_* */
void craft_goals(int id);
void play_clock_tick(void);                /* parents' daily time limit */
bool play_time_up(void);
bool mob_blinks(const mob_t *m);          /* the idle: standing still, it blinks now */
uint32_t mobs_sig(void);
uint32_t name_sig(void);

enum { FS_APPLE = 1, FS_MUSH, FS_MEAT, FS_FISH, FS_GONE };   /* food got while the food signs were on (TK_FOOD) */
bool food_signs(void);                     /* hungry with nothing to eat: food in view shows a warm glint */
bool food_sign_at(int x, int y, int z);    /* a glint on food at the cell if the signs are on (for food not found by the signs' own look: a fish) */
void food_got(int fs);                     /* food was got: the trail notes it if the signs were on */
int  food_at(int x, int y, int z, int *gx, int *gy, int *gz); /* food the signs show in this cell (FS_APPLE, FS_MUSH, 0); g: the open cell its glint shows in */
void stuck_tick(void);                     /* the "if stuck" signs of the first 10 minutes (stuck.c) */
void stuck_reset(void);                    /* a new world or a load: their clocks start again */
void stuck_craft(void);                    /* something was crafted: the wood sign's 60 s start again */
int  stuck_amber(void);                    /* 0..5: the sky's early amber for a player with no torch at dusk (sky.c) */
size_t stuck_ram(void);
#ifdef LK_DEV
extern bool stuck_off;                     /* tests: no sign is made */
int stuck_shown(int h);                    /* times sign h (0 wood, 1 craft, 2 stone, 3 dusk) has shown this world */
uint32_t stuck_held(int h);                /* frames the player has been stuck at h */
#endif
bool food_seen(int x, int y, int z);     /* an open cell in the eye's sight (no solid block between) */
int  food_sign_pick(uint32_t frame, int *x, int *y, int *z);   /* where this frame's sign would go (FS_*, 0 none) */
int  food_sign_period(void);               /* frames between the signs' looks: fewer the hungrier */
size_t food_signs_ram(void);
void drop_unheld(int x, int y, int z);     /* a torch, plant or door with nothing under it falls as an item */

/* ---------- graves (graves.c) ----------
 * Dying in survival (unless the parents chose KEEP ITEMS) puts everything you
 * carry in a GRAVE block where you fell: the nearest free cell you can get to
 * through open space from there (drowned: from the top of the water; in the
 * air: from the ground), never the spawn point. Breaking or using it gives it
 * all back, each thing to the slot it was in when that slot is free, tools
 * with their wear; what does not fit stays until there is room. Up to
 * MAX_GRAVES at once, oldest first, each keeping what it holds (PLAN 14g): with
 * that many, a death makes no new grave and you keep it all. Nothing is ever lost. A grave never keeps an edit: gone,
 * its cell is as before. They are saved after the edits (older saves have none). */
typedef struct { int16_t x, z; uint8_t y, on, edit, pad; slot_t inv[INV_N]; } grave_t;   /* edit: the cell had one before */
#define MAX_GRAVES 3
extern grave_t graves[MAX_GRAVES];         /* oldest first, the used ones packed at the front */
int  grave_count(void);
const char *death_line(int i);             /* the death screen's lines 0..2 ("" = none) */
void grave_make(void);                     /* the player died: a grave with what they carried */
bool grave_new(int *x, int *y, int *z);    /* the grave this death made (the newest one) */
void grave_open(int x, int y, int z);      /* take back what the grave there holds */
bool grave_where(char *a, char *b, int n); /* the nearest grave: "YOUR GRAVE: 18 BLOCKS", "AHEAD, LEFT, 9 DOWN" */

bool sleeping_at(int *x, int *y, int *z); /* in bed: which one */
int sleep_fade(void);                     /* the light left by the sleep fade, view_fade's k (lightkeep.c) */

/* ---------- goals (lightkeep.c) ---------- */
enum {
    G_LOG, G_TABLE, G_PICK1, G_STONE, G_PICK2, G_TORCH, G_NIGHT, G_FOOD, G_FURNACE, G_IRON,
    G_PICK3, G_FARM, G_KILL, G_CHEST, G_GEM, NGOAL
};
extern const char *const goal_name[NGOAL];
void goal(int g);
_Static_assert(NGOAL <= 16, "the race keeps a split per goal");

#endif /* LK_H */
