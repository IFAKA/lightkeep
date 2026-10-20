/*
 * lightkeep.h - shared declarations of the block-world game (the files in games/lightkeep).
 * lightkeep.c has the overview of the game and of the files.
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
#ifndef LK_ADAPT
#define LK_ADAPT    2
#endif
#ifndef LK_DAY_LEN                         /* frames of one day + night: 12 minutes */
#define LK_DAY_LEN  (12 * 60 * TARGET_FPS)
#endif
#ifndef LK_START_TOD                       /* time of day a new world starts at */
#define LK_START_TOD (LK_DAY_LEN / 15)
#endif
#ifndef LK_AUTOSTART                       /* 1: skip the title, start survival (CPU estimate) */
#define LK_AUTOSTART 0
#endif
#ifndef LK_MOUSE_SENS                      /* look: radians per mouse pixel (~0.2 deg) */
#define LK_MOUSE_SENS 0.0035f
#endif
#ifndef LK_EDIT_CAP                        /* player edits kept (8 B each, in RAM); saves append the changed ones */
#define LK_EDIT_CAP 16384
#endif
_Static_assert(LK_EDIT_CAP < 65536, "edit indices are 16-bit (hash chains, the save's change records)");

#define RW     (LK_VIEW_W / LK_SCALE)      /* ray grid */
#define RH     (LK_VIEW_H / LK_SCALE)
#define VX     ((SCREEN_W - LK_VIEW_W) / 2)
#define VY     ((SCREEN_H - LK_VIEW_H) / 2)

#ifndef WIN                                /* columns kept in RAM per axis (the map tool keeps more) */
#define WIN    48
#endif
#define WH     64                          /* world height */
#define BUILD_TOP (WH - 6)                 /* highest placeable y + 1: the eye stays below WH */
#define SEA    21
#define BORDER_XZ 30000

#if LK_MAX_DIST + 4 > WIN / 2
#error "LK_MAX_DIST must stay inside the RAM window (WIN / 2 - 4)"
#endif

#define XS     WH                          /* storage: ring of columns, [slot z][slot x][y] */
#define ZS     (WIN * WH)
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
    TORCH, CROP0, CROP1, CROP2, SAPLING, BEACON, GLASS, LAMP, FLOWER_R, FLOWER_Y, FLOWER_B, FLOWER_W,
    BEDROCK, COAL_ORE, IRON_ORE, GEM_ORE, TABLE, FURNACE, CHEST, CHEST_OPEN,     /* solid opaque only */
    MOSSY, FARMLAND, STONEBRICK, BRICKS,
    PAINT0, PAINT11 = PAINT0 + 11,         /* painted blocks, 12 colours */
    DOOR,                                  /* light passes: cell code DCODE (see doors below) */
    LOG_X, LOG_Z,                          /* a log lying along x or z (placed against that face); a LOG stands */
    GRAVE,                                 /* what you carried when you died (see the grave below); never an item */
    BED,                                   /* sleep: your home (see getting home below) and the night skipped; its head (the pillow) is at +x */
    BED_NX, BED_Z, BED_NZ,                 /* the same bed with its head at -x, +z, -z (placed with the head away from you) */
    LIGHT, GOLDLIGHT,                      /* a wonder's old light, asleep (a golden one: richer); use it to light it */
    LIT,                                   /* an old light that was lit: shines, and stands in the sky as a pillar */
    CRYSTAL, SANDSTONE, ICE,               /* what the geodes, desert temples and frost shrines are made of */
    SUNSTONE,                              /* the desert's gift: shines, and no Gloom comes near it */
    BLOOM,                                 /* a woken land's flower (lands.c): glows; its look is its land's (faces 0..3) */
    NBLOCK
};
_Static_assert(NBLOCK <= 64, "blocks are items 0..63");
static inline bool is_bed(int b) { return b == BED || (b >= BED_NX && b <= BED_NZ); }
#define BEDPAGE (25 + ((BED - 24) >> 3))       /* the cell code of the beds' page (PAGE0, DIRECT below) */
_Static_assert((BED - 24) >> 3 == (BED_NZ - 24) >> 3, "the beds share a page");
#define BM     31
#define LSH    5
#define DIRECT 24                          /* first paged id */
#define DCODE  24                          /* the door's cell code */
#define PAGE0  25                          /* first page code */
#define NPAINT 12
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
static inline int cell_light(int c) { return (c & BM) <= DCODE ? c >> LSH : 0; }

#define F_SOLID  1                         /* collides */
#define F_OPAQUE 2                         /* stops light (and skylight: the height map) */
#define F_SUB    4                         /* drawn as a smaller box inside its cell */
#define F_LIGHT  8                         /* emits light 7 and is always fully lit */
#define F_GLASS  16                        /* rays see through all but the frame */
#define F_CROSS  32                        /* plants: two see-through pictures crossed in an X */
#define F_GLOW   64                        /* always drawn fully lit, but lights nothing (crystals, a sleeping light) */
extern const uint8_t bflag[NBLOCK];
extern uint8_t cflag[BM + 1];              /* a raw code's flags (world_reset fills it): paged codes plain solid blocks */
static const uint8_t cmap[BM + 1] = {      /* a raw code's id where the code alone says it (paged codes: themselves), for cflag */
    0, 1, 2, 3, BLOOM, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, DOOR, 25, 26, 27, 28, 29, 30, 31};
_Static_assert(COBBLE == 4 && DCODE == 24, "cmap's swapped and door codes");
static inline int code_flags(int c) { return cflag[c & BM]; }   /* of a raw cell */

/* ---------- items: blocks are items 0..63, the rest follow ---------- */
enum {
    I_STICK = 64, I_COAL, I_IRON, I_GEM, I_RAW_MEAT, I_COOKED_MEAT, I_APPLE, I_SEEDS, I_WHEAT,
    I_BREAD, I_PICK1, I_PICK2, I_PICK3, I_AXE1, I_AXE2, I_AXE3, I_SHOVEL1, I_SHOVEL2,
    I_SHOVEL3, I_SWORD1, I_SWORD2, I_SWORD3, I_HOE, I_BUCKET, I_WATER_BUCKET, NITEM
};
enum { K_NONE, K_BLOCK, K_MAT, K_FOOD, K_PICK, K_AXE, K_SHOVEL, K_SWORD, K_HOE };

typedef struct { const char *name; uint8_t kind, tier, food; } item_t;
extern const item_t items[NITEM];

typedef struct { uint8_t id, n; uint16_t dur; } slot_t;
#define INV_N  36                          /* 0..8: hotbar */

/* ---------- game state shared between files ---------- */
enum { MODE_SURVIVAL, MODE_CREATIVE, MODE_DAILY };

/* A tame creature. It lives in the save; while it is near, a mob stands for it. */
typedef struct {
    uint8_t type, hat, sit, bond;          /* type 0 = none; bond: time together, only grows (BOND_*) */
    char    name[8];                       /* not 0-terminated when 8 long */
    float   x, y, z;
} pet_t;
#define MAX_PETS 4                         /* three you tame, and room for the owl of a giant tree */

/* A photo a pet asks for (requests.c): open until a photo shows it, never lost. season and pose:
   the photo a "this view in another season" request means (its season, its camera x y z yaw pitch). */
typedef struct { uint8_t on, tpl, pet, season; float pose[5]; } request_t;

/* ---------- wonders: kinds, and the gift each one's light gives (wonders.c) ---------- */
enum { WK_ISLAND, WK_GEODE, WK_RUIN, WK_TREE, WK_TEMPLE, WK_SPIRE, WK_TOWER, NWK };
enum { GF_WINGS = WK_ISLAND, GF_BELL = WK_GEODE, GF_HELMET = WK_RUIN, GF_OWL = WK_TREE,
       GF_SUN = WK_TEMPLE, GF_BOOTS = WK_SPIRE, GF_CHART = WK_TOWER };

typedef struct {                           /* everything a save holds besides the edits */
    uint32_t seed, tod, day, goals, frames, last_today, mined, kills, daily_day;
    uint8_t  mode, season, pad[2];         /* season: 1 + the one this world was last played in (its welcome says a new one) */
    float    sx, sy, sz;                   /* spawn point */
    pet_t    pets[MAX_PETS];
    uint8_t  gifts, awake, seen, tgt_on;   /* gifts: bit per kind; awake: the lights show in the sky; seen: kinds come upon */
    int16_t  tgt_cx, tgt_cz;               /* the light the star chart chose (tgt_on), else the nearest is the next */
    uint16_t lit, golden;                  /* lights lit in this world, golden ones among them */
    uint8_t  fav[MAX_PETS];                /* each pet's favourite block (what you build near it): id | sureness << 6 */
    request_t req[MAX_PETS];               /* one open request per pet */
    uint16_t req_done, req_day;            /* requests done; the day the last one came (one new idea a morning) */
    uint8_t  plan, plan_pet, plan_y, plan_told;   /* the player's plan (plan.c): its kind (0 none), pet, spot; told: the hint was given */
    int16_t  plan_x, plan_z;
    char     plan_own[8];                  /* MY OWN WORDS, space padded */
    uint16_t plans_set, plans_done;
    uint8_t  star_on, star_made;           /* a fallen star waits to be found (sky.c); its crater is built */
    int16_t  star_x, star_z;
    uint16_t stars_found;
    uint16_t travels;                      /* trips by light (travel.c) */
} meta_t;
static inline bool has_gift(int g);

typedef struct {
    float x, y, z, vy, yaw, pitch, fall_top;
    float vx, vz, bob, bob_y;               /* walking velocity; step phase and the camera's dip from it */
    bool  on_ground, flying, hop;           /* hop: an auto-jump is under way */
    int   hp, food, air, sel;
    int   food_t, regen_t, starve_t, drown_t, hurt_t, swing_t, act_t, step_t, eat_t;
    slot_t inv[INV_N];
} player_t;

/* The allocator's arms (alloc.c): the drivers a visit can lead with. */
enum { AR_LIGHTS, AR_PETS, AR_GROW, AR_BUILD, AR_DEEP, AR_RACE, AR_STAR, NARM };

/* The player profile (slot 0): shared by all worlds. */
#define ALBUM_WORDS 3
enum { NIGHTS_GENTLE, NIGHTS_NORMAL, NIGHTS_NONE };
typedef struct {
    uint8_t  music, sound, nights, hat;    /* hat: the player's own (wardrobe) */
    uint32_t best_day, best_frames;        /* today's race */
    uint32_t album[ALBUM_WORDS];           /* discovered album entries */
    uint16_t pin, limit_min;               /* parents: PIN (0 = none), daily minutes (0 = no limit) */
    uint32_t play_day, play_secs, bonus_secs;
    uint8_t  last_slot;                    /* the world played last: first in the list */
    uint8_t  keep_items;                   /* parents: 1 = keep all on death, 0 = a grave (was padding: older files read 0) */
    uint8_t  still_title;                  /* 1 = the title's picture holds still (was padding too) */
    char     wname[SVC_SLOTS][8];          /* each world's name, space padded (all 0: "WORLD n"); older files end before it */
    uint32_t hats;                         /* hats earned (a bit each: gifts, golden lights, photo requests) */
    uint16_t split[16];                    /* today's race: the best run's time at each goal, seconds + 1 (0: none) */
    uint8_t  seasons;                      /* SEASONS_NORTH, _SOUTH (the calendar's, turned half a year), _OFF (always summer) */
    uint8_t  lead, lead_on;                /* the allocator (alloc.c): the arm the last card led with, if any */
    uint16_t arm_a[NARM], arm_b[NARM];     /* each arm's discounted successes and failures, in 1/256 */
    uint16_t visits;                       /* visits settled */
    uint8_t  motion;                       /* VIEW MOTION: 0 full (the step's bob and sway), 1 calm (none: easier on some eyes) */
} settings_t;
enum { SEASONS_NORTH, SEASONS_SOUTH, SEASONS_OFF };
enum { SPRING, SUMMER, AUTUMN, WINTER };
int  season_now(void);                     /* from the real date (lightkeep.c) */
int  night_start(void);                    /* the frame of the day the sun goes down: earlier in winter */
extern const char *const season_name[4];

extern meta_t     M;
extern player_t   P;
extern settings_t S;
static inline bool has_gift(int g) { return (M.gifts >> g) & 1; }

/* What happened since the world was opened (RAM only): the card shown when you stop. */
typedef struct {
    uint16_t finds, goals, mined, placed, seeds, saplings, kills, photos, lit, asked;   /* asked: requests done */
    int8_t   tamed, dressed;               /* the newest pet tamed / given a hat this time, -1 none */
    uint16_t split[16];                    /* the race: this run's time at each goal, seconds + 1 */
    uint8_t  plans, plans_done;            /* plans made and finished this visit (plan.c) */
    uint8_t  star_found;                   /* a fallen star found this visit (sky.c) */
    uint8_t  gift_found;                   /* a present found this visit (sky.c) */
    uint8_t  travels;                      /* trips by light this visit (travel.c) */
    uint8_t  harvest, ores, went_light;    /* wheat harvested, ore mined, the arrow set to a light (the allocator's signals) */
    uint8_t  land;                         /* walked in a land in bloom (lands.c; the allocator's GROW) */
} session_t;
extern session_t SES;
extern int        sky_S;                   /* daylight 1 (night) .. 7 (day) */
/* One mood (milestone 8): what the picture and the sound both read. night: the moon is up (light 3 and under), set
 * with the sky; space: the echo's (0 open, 1 room, 2 cave); cave, tense: 0..16, eased in, for the fog. */
typedef struct { bool night; uint8_t space, cave, tense; } mood_t;
extern mood_t     mood;
void mood_tick(void);                      /* once a frame: the space and the tension, eased */
extern uint16_t   sky_col;
extern int        crack_stage;             /* 0 = not mining */
extern int        tgt_x, tgt_y, tgt_z;     /* aimed block (crack + outline), y < 0 = none */
extern bool       in_world;                /* false: the title world behind the title menus */
extern uint32_t   chosen_seed;             /* world code for the next new world, 0 = random */
extern float      view_widen;              /* the view a little wider while gliding (lightkeep.c) */
extern int        bell_dist;               /* the gem bell's last ring: blocks to the ore, -1 none */

/* ---------- world (world.c) ---------- */
/* An edit names its 16x16 chunk (edit_cx/cz[ch], the chunk's corner / 16) and its
 * column in it (xz: x's low 4 bits high, z's low); read x, z with edit_x, edit_z. */
typedef struct { uint16_t next; uint8_t b, xz; uint16_t y : 6, ch : 10; } edit_t;
_Static_assert(sizeof(edit_t) == 6 && WH <= 64, "an edit is 6 bytes: y in 6 bits");
#define EDIT_CHUNKS 1024                   /* chunks holding edits at once (ch's 10 bits) */
extern int16_t edit_cx[EDIT_CHUNKS], edit_cz[EDIT_CHUNKS];
static inline int edit_x(const edit_t *e) { return edit_cx[e->ch] * 16 + (e->xz >> 4); }
static inline int edit_z(const edit_t *e) { return edit_cz[e->ch] * 16 + (e->xz & 15); }
bool edit_pack(edit_t *e, int x, int y, int z, int b);   /* fills e (next 0) and holds its chunk; false = no chunk free */
void edit_chunks_free(void);               /* no edit holds a chunk: before reading a save's edits */
/* Flowing water is WATER in its cell; its level (1..7 from the source, 8 falling)
 * has no room there, so its edit holds WFLOW + level instead of a block id. */
#define WFLOW  0xF0
#define WTORCH 0xE0                        /* a torch edit on a wall holds WTORCH + 1..4 (see torch_wall) */
#define WDOOR  0xC0                        /* a door edit holds WDOOR + its state 0..15 (see doors) */
static inline bool door_edit(int b) { return (b & 0xF0) == WDOOR; }
static inline int edit_block(int b) { return b > WFLOW ? WATER : b > WTORCH && b <= WTORCH + 4 ? TORCH : door_edit(b) ? DOOR : b; }
edit_t *edit_find(int x, int y, int z);

extern uint8_t  vox[WIN * WIN * WH];
#define SKY_R  6                           /* skylight reaches this far sideways (blocks) */
extern uint8_t  colh[WIN * WIN], colhd[WIN * WIN][SKY_R];
extern int      ox, oz, rox, roz, top;
extern uint32_t wseed, world_ver;
extern edit_t   edits[LK_EDIT_CAP];
extern int      nedits;

static inline int slot_x(int x) { int s = x - ox + rox; return s >= WIN ? s - WIN : s; }
static inline int slot_z(int z) { int s = z - oz + roz; return s >= WIN ? s - WIN : s; }
static inline int col_of(int x, int z) { return slot_z(z) * WIN + slot_x(x); }
static inline bool in_window(int x, int z) { return (unsigned)(x - ox) < WIN && (unsigned)(z - oz) < WIN; }

static inline int get(int x, int y, int z)
{
    if (y < 0) return BEDROCK;
    if (y >= WH) return AIR;
    if (!in_window(x, z)) return BEDROCK;
    return cell_id(vox[col_of(x, z) * WH + y]);
}

/* What holds a torch up: 0 the block below, 1..4 the wall at +x, -x, +z, -z,
 * -1 nothing (it falls). A wall torch remembers its wall in its edit; older
 * ones are worked out from the neighbours. */
static inline int torch_wall(int x, int y, int z)
{
    static const int8_t d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const edit_t *e = edit_find(x, y, z);
    if (e && e->b > WTORCH && e->b <= WTORCH + 4) {
        int k = e->b - WTORCH - 1;
        return bflag[get(x + d[k][0], y, z + d[k][1])] & F_SOLID ? k + 1 : -1;
    }
    if (bflag[get(x, y - 1, z)] & F_SOLID) return 0;
    for (int k = 0; k < 4; k++) if (bflag[get(x + d[k][0], y, z + d[k][1])] & F_SOLID) return k + 1;
    return -1;
}

static inline int colh_at(int x, int z) { return in_window(x, z) ? colh[col_of(x, z)] : WH; }

/* Skylight of a cell: how many blocks away the open sky is, 0 (open sky
 * above) .. SKY_R, SKY_R + 1 = none (inside). colhd[c][r - 1] is the lowest
 * colh of the columns within r blocks (|dx| + |dz| <= r), so light fades one
 * level per block in every direction, corners included. The path may also go
 * up through open cells first (a tunnel floor is lit from the layer above it),
 * else light would jump from lit to black one block down. Rough (it ignores
 * walls sideways), but caves get dark and tunnel mouths, pits and the shade
 * under trees do not go black. */
static inline int sky_side(int c, int y)    /* sideways only */
{
    if (y >= colh[c]) return 0;
    const uint8_t *d = colhd[c];
    int r = 0;
    while (r < SKY_R && y < d[r]) r++;
    return r + 1;
}

static inline int sky_at(int x, int y, int z)
{
    if (!in_window(x, z)) return 0;
    int c = col_of(x, z), best = sky_side(c, y);
    const uint8_t *v = &vox[c * WH];
    for (int k = 1; k < best && y + k < WH && !(code_flags(v[y + k]) & F_OPAQUE); k++) {
        int s = sky_side(c, y + k) + k;
        if (s < best) best = s;
    }
    return best;
}

/* Light in the hand (a torch, lamp or beacon): a small flood from the player's
 * cell into its own grid, not the world's cells, redone when the player's cell,
 * the world or the held item changes. It goes around corners like a placed torch. */
#define HL_R 6                                     /* reach: a held light is at most HL_R + 1 (7, as placed) */
#define HL_N (2 * HL_R + 1)
extern uint8_t  hl[HL_N * HL_N * HL_N], hl_on;
extern int      hl_x, hl_y, hl_z;                  /* the grid's centre */
extern uint32_t hl_ver;                            /* changes when the grid does */
void held_light(int lvl, int x, int y, int z);     /* lvl 0: none */

static inline int held_at(int x, int y, int z)
{
    unsigned a = (unsigned)(x - hl_x + HL_R), b = (unsigned)(y - hl_y + HL_R), c = (unsigned)(z - hl_z + HL_R);
    return hl_on && a < HL_N && b < HL_N && c < HL_N ? hl[(a * HL_N + b) * HL_N + c] : 0;
}

/* Light level 0..7 of an air cell: the brighter of torches (placed or held) and the sky. */
static inline int light_at(int x, int y, int z)
{
    if (y < 0 || y >= WH || !in_window(x, z)) return 0;
    int s = sky_at(x, y, z), t = cell_light(vox[col_of(x, z) * WH + y]), l = s > SKY_R ? 0 : sky_S - s;
    int h = held_at(x, y, z);
    if (h > t) t = h;
    return t > l ? t : l < 0 ? 0 : l;
}

static inline int ffloor(float f) { int i = (int)f; return (f < (float)i) ? i - 1 : i; }

/* ---------- doors ----------
 * A door is two DOOR cells, one on the other, placed and removed together; the
 * lower one stands on a solid block, so which half a cell is comes from the
 * cell below it. Both edits hold the same WDOOR + state: bits 0-1 the side of
 * the cell the closed door stands on (+x, -x, +z, -z, as torch walls), bit 2
 * the hinge (0: the lower of the two sides across, 1: the higher), bit 3 open.
 * An open door stands on its hinge side. Either way it is a slab DOOR_T thick
 * along that side: what rays hit and what stops the player and mobs (a door is
 * not F_SOLID, so nothing stands, grows or hangs on it). */
#define DOOR_T  0.1875f
#define DOOR_OPEN 8
static inline int door_state(int x, int y, int z)
{
    const edit_t *e = edit_find(x, y, z);
    return e && door_edit(e->b) ? e->b & 15 : 0;
}
static inline int door_low(int x, int y, int z) { return get(x, y - 1, z) == DOOR ? y - 1 : y; }   /* the lower half's y */
static inline int door_side(int s) { return s & DOOR_OPEN ? ((s & 3) < 2 ? 2 : 0) + (s >> 2 & 1) : s & 3; }
static inline void door_box(int s, float b[4])            /* its slab in the cell: x0, x1, z0, z1 */
{
    int d = door_side(s);
    b[0] = b[2] = 0; b[1] = b[3] = 1;
    if (d == 0) b[0] = 1 - DOOR_T; else if (d == 1) b[1] = DOOR_T; else if (d == 2) b[2] = 1 - DOOR_T; else b[3] = DOOR_T;
}
/* Does the box x0..x1, z0..z1 (in the door cell's units) overlap the slab? Touching is not overlapping. */
static inline bool door_hits(int s, float x0, float z0, float x1, float z1)
{
    float b[4];
    door_box(s, b);
    return x0 < b[1] && x1 > b[0] && z0 < b[3] && z1 > b[2];
}

/* Would a body (feet at x, y, z; half width r, height h) be inside a solid block or a door? */
static inline bool box_blocked(float x, float y, float z, float r, float h)
{
    for (int yy = ffloor(y); yy <= ffloor(y + h); yy++)
        for (int c = 0; c < 4; c++) {
            int cx = ffloor(x + (c & 1 ? r : -r)), cz = ffloor(z + (c & 2 ? r : -r)), b = get(cx, yy, cz);
            if (is_bed(b)) {                                        /* half a block high */
                if (y < (float)yy + 0.5f) return true;
                continue;
            }
            if (bflag[b] & F_SOLID) return true;
            if (b == DOOR && door_hits(door_state(cx, yy, cz), x - r - (float)cx, z - r - (float)cz,
                                       x + r - (float)cx, z + r - (float)cz)) return true;
        }
    return false;
}

uint32_t hash4(int x, int y, int z, uint32_t salt);
bool desert_at(int x, int z);
float fsin(float x);
float fcos(float x);
int  height_at(int x, int z);
void world_reset(uint32_t seed);           /* new seed, no edits */
void gen_column(int x, int z, uint8_t *c);   /* a column as generated (cell codes: cell_id them), WH of them */
void world_spawn(float *x, float *y, float *z);
void world_load(float px, float pz);       /* fill the RAM window around a point */
void world_regen(int x0, int z0, int x1, int z1);   /* the window's columns in a box made again (plants only change) */
void world_stream(float px, float pz);     /* keep it centred, one row per block walked */
bool set_block(int x, int y, int z, int b);
bool set_wall_torch(int x, int y, int z, int wall);   /* a torch on the wall 1..4 (torch_wall) */
bool set_door(int x, int y, int z, int s);         /* both halves, lower at y; false: nothing changed */
void cell_clear(int x, int y, int z, bool keep_edit);   /* back to air, in the window or not; !keep_edit: its edit goes too */
void door_set_state(int x, int y, int z, int s);   /* a door's new state, both halves (y: either) */
void door_remove(int x, int y, int z);             /* both halves to air (y: either) */
edit_t *edit_find(int x, int y, int z);    /* the edit of a cell, 0 = none */
void edits_rebuild(void);                  /* after loading the edit array */
void edit_changed(const edit_t *e);        /* an edit was added or changed in place: the next save writes it */
bool edit_dirty(int i);                    /* changed since the last save */
void edits_saved(void);                    /* the save has every change */
void grow_tree(int x, int y, int z);
void world_tick(uint32_t frame);           /* crops, saplings and flowing water */
void water_flow(int x, int y, int z, float *fx, float *fz);   /* which way the water in a cell runs (unit, 0 = still) */
void world_grow_away(uint32_t days, int *crops, int *trees);   /* catch up after real days away */
void world_waiting(int *crops, int *saplings);   /* growing now: crops anywhere, saplings in the window */
size_t world_ram(void);

/* How high the water in a WATER cell stands, in 1/16: flowing water drops 2/16
 * a level (level 1 14/16 .. level 7 2/16), sources and falling water are full.
 * wcol marks the window columns that may hold flowing water, so the sea and
 * lakes (no edits) cost one bit test. */
extern uint8_t wcol[(WIN * WIN + 7) / 8];
static inline int water_h16_col(int col, int x, int y, int z)
{
    if (!(wcol[col >> 3] >> (col & 7) & 1)) return 16;
    const edit_t *e = edit_find(x, y, z);
    int l = e && e->b > WFLOW ? e->b - WFLOW : 0;
    return l && l < 8 ? 16 - 2 * l : 16;
}
static inline int water_h16(int x, int y, int z) { return in_window(x, z) ? water_h16_col(col_of(x, z), x, y, z) : 16; }
static inline int water_level(int x, int y, int z)   /* of a WATER cell: 0 source, 1..7, 8 falling */
{
    if (!in_window(x, z)) return 0;
    int col = col_of(x, z);
    if (!(wcol[col >> 3] >> (col & 7) & 1)) return 0;
    const edit_t *e = edit_find(x, y, z);
    return e && e->b > WFLOW ? e->b - WFLOW : 0;
}
extern uint32_t wanim;                     /* flowing water's texture offset, in texels (game time) */

/* ---------- rendering (render.c) ---------- */
typedef struct { int b, x, y, z, side, t, wh, flow; } hit_t;   /* wh: water height in 1/16 (16: full); flow: see render.c */
void render_init(void);
uint16_t render_sky_at(int y);             /* the sky's colour on screen row y, as drawn (a gradient by elevation) */
void render_fog_info(int *t0, uint16_t *c);   /* tests: where the view's fog starts (ray depth) and its colour */
void render_creature_tones(int type, uint8_t lit[3], uint8_t shade[3]);   /* tests: its body's colour in the light and in shadow */
void render_creature_info(int type, int *tw, int *th, float *bw, float *bh, int *frames);   /* tests: texels, blocks, frames */                    /* textures and sprites */
void cam_setup(void);
void render_rows(uint16_t *fb, int y0, int y1);   /* screen rows of the 3D view */
void render_frame(bool whole);             /* a frame starts drawing (whole: all of the view) */
void view_fade(uint16_t *fb, int y0, int y1, int k);   /* those rows toward black: k of 30 is how much is left (0 = black) */
void view_hurt(uint16_t *fb, int y0, int y1, int k);   /* a hit: those rows' edges toward red, k of 32 at the rim */
void pick(float reach, hit_t *h);                 /* the block under the crosshair */
void pick_wet(float reach, hit_t *h);             /* the same, but water counts as a block */
float ray_free(float x, float y, float z, float dx, float dy, float dz, float maxd);   /* blocks to the first solid */
size_t render_ram(void);
uint32_t render_water_sig(void);           /* moving water in view: changes as it moves, else 0 */
/* Block textures: a palette per block (AIR has none), its texels 1-byte indices into it.
 * Read with TEXC, write with tex_set. TEX_PAL: 1,946 colours at most over the seasons (measured), and room. */
#define TEX_PAL 2560
extern uint8_t  tex[NBLOCK - 1][4][8][8];
extern uint16_t tex_pal[TEX_PAL], tex_off[NBLOCK - 1];
#define TEXC(b, f, v, u) tex_pal[tex_off[(b) - 1] + tex[(b) - 1][f][v][u]]
void tex_set(int b, int f, int v, int u, uint16_t c);
uint16_t scale565(uint16_t c, int k);
void render_season(int s);                 /* grass and leaves as in that season (cheap; nothing if unchanged) */
void fx_break(int x, int y, int z, int b);  /* bits of a broken block fly out */
void fx_gift(float x, float y, float z, uint16_t c);   /* bits of a gift hop up and fly to the player (c: their colour) */
void fx_tick(void);                        /* every frame of play */
uint32_t fx_sig(void);                     /* bits in the air: the view redraws */

/* ---------- vaults (world.c makes them, vaults.c runs them) ----------
 * A vault is 2-5 rooms in a chain, deep down. At each door the HUD shows the room's Glooms and its
 * chest; each torch lit inside calms one (at most half the room); the Glooms wake when the player
 * steps in or touches the chest, and nothing respawns: kills are kept in the save. A bag dropped in a
 * room is guarded by the Glooms left alive there. Danger rises with depth and with distance from
 * spawn and the lights lit (the hubs). */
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
int  vault_count(const vault_t *v, int k);                  /* Glooms room k holds before any kill */
void vault_state(const vault_t *v, int k, int *left, int *calm, int *calm_max);   /* left to wake (after kills and calm) */
int  vault_loot(const vault_t *v, int k, loot_t *out, bool *rare);              /* what room k's chest holds */
bool vault_chest(int x, int y, int z, vault_t *v, int *k);  /* a vault's chest block: which */
void vault_touch(int x, int y, int z);    /* the player hit or opened a block: a vault's chest wakes its room */
void vault_tick(uint32_t frame);          /* in play: rooms wake, the Glooms out match what is left */
void vault_killed(int tag);               /* a vault Gloom died (its mob's tag) */
bool vault_hud(char l[3][48], int *col);  /* the door's lines when near one; col: 1 Glooms wait, 0 clear */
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

/* ---------- the storyteller (siege.c): a siege a night at a keep, its kind from a cycle of eight ---------- */
#define NSIEGE 8
typedef struct { const char *name; int hp, speed, dmg, mul, div; } siege_kind_t;   /* speed in tenths; count = mul x base / div */
extern const siege_kind_t siege_kinds[NSIEGE];
void siege_dawn(void);                    /* the last siege passes; tonight's is announced */
void siege_tick(uint32_t frame);          /* at the besieged keep at night: its Glooms come */
void siege_killed(void);                  /* the player killed one of them */
int  siege_left(void);                    /* still to beat (after kills and the torches' calm) */
int  siege_next(int k);                   /* the kind k after tonight's */
int  siege_left_in_round(void);
bool siege_on(int *keep, int *kind, int *n);   /* tonight's, not yet beaten */
bool siege_hud(char l[3][48], int *col);  /* near the besieged keep */
uint32_t siege_sig(void);
void siege_clear(void);
bool siege_save(void);
size_t siege_size(void);
void siege_load(bool there);
size_t siege_ram(void);

/* ---------- the frontier (ruins.c): a ruin on the land, a fork to its chest (the room, the pit), a trap ---------- */
typedef struct {
    int16_t cx, cz;                        /* its cell (DCELL) */
    int     x0, z0, y0;                    /* the footprint's corner; y0: the floor */
    uint8_t rot, depth, prow, gap, trap, glooms, price;   /* trap: its damage, 0 none; price: the gate's iron */
    uint32_t h;
} ruin_t;
enum { RP_HALL, RP_WALL, RP_DOOR, RP_ROOM, RP_SMALL, RP_PIT, RP_PILLAR, RP_CHEST, RP_CORR, RP_GATE };
bool ruin_in_cell(int cx, int cz, ruin_t *r);
bool ruin_at(int x, int z, ruin_t *r);
void ruin_world(const ruin_t *r, int lx, int lz, int *x, int *z);   /* local to the world */
bool ruin_local(const ruin_t *r, int x, int z, int *lx, int *lz);  /* the world to local: in its footprint */
int  ruin_part(const ruin_t *r, int lx, int lz);                   /* an RP_ */
void ruin_column(int x, int z, uint8_t *c);                        /* world.c: built into a column */
int  ruin_in(int x, int y, int z);                                 /* the part at a block, -1: not in a ruin */
int  ruin_left(const ruin_t *r);                                   /* its room's Glooms still to beat */
bool ruin_sprung(const ruin_t *r);                                 /* its trap gone (or none) */
bool ruin_chest(int x, int y, int z, loot_t *out, int *n);         /* a ruin's chest: its loot */
void ruin_touch(int x, int y, int z, bool pick);   /* opened or hit: the trap goes off, or a pickaxe disarms it (the richer half breaks) */
void ruin_tick(uint32_t frame);
void ruin_killed(void);
bool ruin_holds(int x, int y, int z);      /* its shell: no digging (survival) */
bool ruin_no_place(int x, int y, int z);   /* the pit: no blocks (toasts why) */
bool ruin_gate_use(int x, int y, int z);   /* the gate used: paid and opened, or its price told */
bool ruin_hud(char l[3][48], int *col);
uint32_t ruin_sig(void);
void ruins_clear(void);
bool ruins_save(void);
size_t ruins_size(void);
void ruins_load(bool there);
size_t ruins_ram(void);

/* ---------- keeps (keeps.c: the hours layer, KEEPER): founded BEACONs, their lands and kinds ---------- */
enum { KR_WOOD, KR_STONE, KR_ORE, KR_CROP, NKR };
enum { KD_WATCH, KD_GRANARY, KD_MINE, KD_ROAD, NKD };
#define MAX_KEEPS 16
#define KEEP_LAND 24                       /* a keep's land: blocks around its beacon */
typedef struct { int16_t x, z; uint8_t y, kind, on, work; uint16_t site[NKR], store[NKR]; } keep_t;   /* site: its land's yield a day, no kind; work: KW_* */
enum { KW_GATHER, KW_TORCH, KW_LANTERN, NKW };
#define KEEPS_ALL (MAX_KEEPS + MARCH_KEEPS)   /* the home keeps, then the live marches' (keep_get's slots) */
extern const char *const keep_kind_name[NKD], *const keep_kind_does[NKD], *const keep_res_name[NKR];
extern const uint8_t keep_res_item[NKR];
int  keeps_n(void);
const keep_t *keep_get(int i);             /* NULL: no keep in slot i (0..MAX_KEEPS-1) */
int  keep_at(int x, int y, int z);         /* the keep founded at this beacon, or -1 */
void keep_site(int x, int z, uint16_t site[NKR], int *shared);   /* a site's yield a day; shared: % of its land other keeps hold */
void keep_yield(int kind, const uint16_t site[NKR], uint16_t out[NKR]);   /* with its kind's effect */
void keep_cost(int kind, int x, int z, uint16_t out[NKR]);       /* the next keep's, there (a march's: its own tier, paid from its store) */
int  keep_have(int r);                     /* in the bag, the home keeps' stores and the network's */
int  keep_have_at(int r, int x, int z);    /* what a keep founded there may pay with: in a march, the bag and its store */
bool keep_afford(int kind, int x, int z);
bool keep_found(int x, int y, int z, int kind);   /* pays: the bag first, then the stores */
void keep_take(int i);                     /* its store into the bag (a march keep: its march's store) */
void keep_set_work(int i, int work);       /* KW_*: gather, or make torches or lanterns at its land's rate */
int  keep_land_yield(int i, uint16_t out[NKR]);   /* what keep i's land gives a day as it gathers (a march's rules, its ring) */
void keeps_dawn(void);                     /* each land yields into its keep */
void keep_add_days(int i, int days);       /* days of keep i's yield into its store (a siege beaten) */
int  hub_dist(float x, float z);           /* blocks from spawn, a lit light or a keep (to 320) */
bool keep_watched(float x, float z);       /* within a WATCH's light: no Glooms */
int  keep_danger_add(float x, float z);    /* more Glooms a night may send, farther from a hub */
bool keep_hud(char l[3][48], int *col);    /* holding a BEACON: the site here */
uint32_t keep_sig(void);
void keeps_clear(void);
bool keeps_save(void);
size_t keeps_size(void);
void keeps_load(bool there);
size_t keeps_ram(void);

/* ---------- the forever layers (marches.c, milestone 12): works, marches, roads, charters, records ---------- */
enum { MR_ASH, MR_FEN, MR_DEEP, MR_BARE, MR_RICH, MR_WILD, MR_DARK, MR_FLOOD, NMRULE };
enum { NP_TORCH, NP_LANTERN, NPROD };
enum { MS_HOME, MS_LOCKED, MS_FRONT, MS_OPEN, MS_LIVE, MS_FULL, MS_SETTLED };   /* a place's march, as founding there sees it */
#define NLIVE       10                     /* marches whose keeps live: the claimed ones not yet mastered and the newest mastered */
#define MARCH_KEEPS (NLIVE * 4)
#define MARCH_FRONT 2                      /* claimed marches not yet mastered, at most */
extern const char *const march_rule_name[NMRULE], *const march_rule_does[NMRULE], *const prod_name[NPROD];
extern const uint16_t works_in[NPROD][NKR];   /* what one product takes */
int  march_at(int x, int z, int *ring, int *sector);   /* MS_*; ring 0: the home ring */
int  march_rules(int x, int z);            /* the rules' bits there (0: none dealt) */
void march_title(int set, char *out, int n);   /* "ASH + FEN" */
void march_land(int set, int ring, uint16_t mul[NKR]);   /* hundredths: the land's yield there, rules (as mastered) and ring */
int  march_claim_cost(int x, int z);       /* lanterns */
void march_charter_at(int x, int z, uint16_t raw[NKR], uint16_t prod[NPROD]);   /* what it will ask, once claimed */
int  march_night_open(int x, int z);       /* its nights without a WATCH */
void march_land_text(int set, int ring, char *t, int n);   /* "LAND: WOOD X1 STONE X0.5 ..." */
bool march_claim(int x, int y, int z);     /* pays the network's lanterns; its first keep, a ROAD, is the beacon */
bool march_found(int x, int y, int z, int kind);   /* a keep in a claimed march: its tier, paid from the bag then its store */
int  march_keep_cost_mul(int x, int z, int *tier);   /* hundredths (WILD 150); the march's tier */
keep_t *march_keep(int j);                 /* 0 .. MARCH_KEEPS-1: a live march's keep (on = 0: none) */
void march_keep_work(int j, int work);
int  march_keep_have(int r, int x, int z); /* its march's store there, -1: not in a live march */
void march_see(int x, int z);              /* dealt now, if its ring is open (a BEACON placed there) */
uint8_t *works_prog(int i);                /* keep i's works: hundredths of the next product */
int  keep_draw(int r, int n, bool bag);    /* up to n of raw r from the bag (if bag) and the home keeps' stores: what was taken */
int  keep_stores(int r);                   /* the home keeps' stores */
int  net_raw(int r);                       /* what the roads and settled marches brought, not yet used */
int  march_of_keep(int j);                 /* its live march */
uint16_t *march_store_of(int j);           /* its march's store: NKR raws then NPROD products */
bool march_settled_near(float x, float z, int *d);   /* a settled march's hall: a hub */
int  march_night_add(float x, float z);    /* more Glooms where a claimed march has no WATCH (DARK doubles) */
int  net_have(int r);                      /* r < NKR: a raw; NKR + NP_*: a product (the network's) */
bool net_pay(const uint16_t raw[NKR], const uint16_t prod[NPROD]);   /* the bag, the home stores, the network; all or nothing */
void net_add_raw(int r, int n);
int  works_rate(int i);                    /* keep i's works: hundredths of a product a day */
int  works_reserve(int r);                 /* what open charters ask: works leave it */
int  works_wait(char *what, int n);        /* days the next price waits on the works (what), -1: none set to make it, 0: met */
void marches_dawn(void);                   /* the works, the roads, the settled marches' gifts */
void marches_tick(uint32_t frame);         /* the march you walk into is dealt (if the frontier allows), its HUD */
bool march_hud(char l[3][48], int *col);
uint32_t march_sig(void);
/* the KEEPS tab's march rows: the open ones (claimed, not mastered), then the seen ones */
int  marches_rows(void);
bool march_row(int i, int *set, int *ring, int *sector, int *state, int *x, int *z);   /* state: MS_OPEN seen, MS_LIVE claimed */
void march_charter(int i, uint16_t raw[NKR], uint16_t prod[NPROD]);
bool march_deliver(int i);                 /* the charter paid: the march mastered, its rules once more */
int  march_record(int set);                /* your fewest days to master this kind of land, 0: none */
int  march_days(int i);                    /* days since row i's march was claimed */
int  march_mastered(int rule);
int  marches_claimed(void);
void marches_clear(void);
bool marches_save(void);
size_t marches_size(void);
void marches_load(bool there);
size_t marches_ram(void);

/* ---------- mobs (mobs.c) ---------- */
enum { MOB_GLOOM = 1, MOB_BOAR, MOB_BUNNY, MOB_OWL, NMOB };   /* the owl: only as the giant tree's gift */
typedef struct {
    uint8_t type, hurt, flee, pet;         /* pet: 1..MAX_PETS = stands for M.pets[pet - 1] */
    uint8_t wett, shake, pad0, pad1;       /* pets: wet-fur timer (frames), shake-dry timer; pad0: a pet soaking, a Gloom on the trail */
    uint8_t fed, love, hat, dying;         /* treats given (taming; a pet: lying by its favourite block), hearts timer, hat (not pets: photos), death timer */
    uint8_t room, pad2, pad3, pad4;        /* a vault's Gloom: 1 + its room (vaults.c), 0 not; pad2: 1 + a siege kind; pad3: in tonight's siege; pad4: a ruin's room's */
    float   x, y, z, vy, mx, mz, kx, kz;   /* position, fall speed, walk and knockback per frame */
    int     hp, cd, think, stuck;
} mob_t;
#define MAX_MOBS 8
#define DIE_T    18                        /* frames from a kill to gone: a red squash, then a puff */
#define PUFF_T   6                         /* the last frames of those: the puff */
extern mob_t mobs[MAX_MOBS];
void mobs_clear(void);
void mobs_update(uint32_t frame);
int  mob_aimed(float reach, float *dist);         /* index or -1 */
void mob_hit(int i, int dmg, float dx, float dz);
void mob_use(int i, int held);                    /* feed, tame, sit / follow */
void pets_place_near_player(void);
bool pet_place_ahead(int p, int k);        /* pet p waits 6-8 blocks in front of you, the k-th at its own angle */
void pets_show(void);                      /* a mob for each pet near the player (the title: nothing moves) */
bool mobs_in_box(float x0, float y0, float z0, float x1, float y1, float z1);   /* a live mob's body overlaps it */
bool mobs_clear_door(float x0, float y0, float z0, float x1, float y1, float z1, float px, float pz);   /* pets step out of a closing door */
int  pet_adopt(int type, float x, float y, float z);   /* a new pet (the owl): its number, -1 no room */
/* The bond: grows with time together, a treat it loves, a photo it asked for, a find handed over;
   it never falls. Each stage shows in what the pet does, said once when it comes; no number is shown. */
enum { BOND_CLOSE = 5, BOND_TRICK = 15, BOND_GLOW = 30, BOND_REST = 60 };   /* minutes together, more or less */
enum { PA_TRICK, PA_REST, PA_DIG, PA_HEAR };      /* what a pet did on its own (TK_PET) */
void pet_bond(int p, int n);                      /* pet p grows closer by n */
void pets_saw_place(int id);                      /* a block was placed: pets near learn a favourite */
_Static_assert(MAX_PETS == 4, "meta_t: fav[] took a uint32_t's place");
bool sun_near(float x, float z, int r);           /* a sun stone within r blocks (sideways) */
void director_event(int what);                    /* the night's pacing: 0 a Gloom defeated, 1 hurt, 2 died */
int  director_cap(int most);                      /* Glooms that may be out now, of the setting's most */
int  director_tension(void);                      /* 0..10000 */
int  director_danger(int *out);                    /* Glooms the night may send now (0: none can), *out: out now */
void director_step(int rate);                     /* one frame of it (the backtest drives it too) */
const char *mob_name(int type);
void pet_name(const pet_t *p, char *out);         /* 0-terminated, up to 8 letters */
size_t mobs_ram(void);

/* ---------- hats (render.c draws them on pets and in the wardrobe) ---------- */
enum { HAT_NONE, HAT_CAP, HAT_FLOWERS, HAT_PARTY, HAT_BOW, HAT_TOP, HAT_CROWN,
       HAT_BUBBLE, HAT_FROST, HAT_GOLD,                   /* gifts of the lights: the sunken ruin, the frost shrine, a golden light */
       HAT_BEANIE, HAT_CHEF, HAT_PIRATE, HAT_SUNHAT, HAT_VIKING, HAT_LEAF, HAT_WIZARD, HAT_HALO,   /* photo requests, in this order */
       NHAT };
#define HAT_REQ0 HAT_BEANIE
extern const char *const hat_name[NHAT];
bool hat_unlocked(int h);
int  hat_need(int h);
void draw_creature(uint16_t *fb, int x, int y, int sc, int type, int hat, bool shadow);   /* type 0 = the player */

/* ---------- items and crafting (items.c) ---------- */
typedef struct { uint8_t out, n, station, in[3][2]; } recipe_t;
extern const recipe_t recipes[];
extern const int nrecipes;
enum { ST_HAND, ST_TABLE, ST_FURNACE };
int  inv_add(int id, int n);                      /* returns how many did not fit */
int  inv_put(slot_t *inv, slot_t *s);             /* a slot as it is (tools keep their wear) into inv; returns what stays in s */
int  inv_count(int id);
int  inv_room(int id);                           /* how many more of id fit */
void inv_take(int id, int n);
void inv_sort(void);                             /* the bag (not the hotbar): merged and in order */
void hotbar_tick(void);                          /* each play frame: a used-up hotbar slot refills from the bag */
void hotbar_forget(int i);                       /* hotbar slot i was emptied by hand: leave it empty */
bool recipe_known(int r);
bool can_craft(int r);
void craft(int r);
int  tool_max(int id);
int  break_frames(int b, int held, bool *drops);
int  block_tool(int b);                           /* the tool kind that digs it fastest (K_PICK, K_AXE, K_SHOVEL, K_NONE) */
int  block_drop(int b, uint32_t r, int *n);
#define LOOT_N 10
int  chest_loot(int x, int y, int z, loot_t *out, int *hat, bool *jackpot);   /* what it gave: how many kinds */
int  weapon_damage(int held);

/* ---------- interface (ui.c) ---------- */
void ui_init(void);
void ui_set_clip(rect_t r);
rect_t ui_get_clip(void);
bool ui_visible(int x, int y, int w, int h);              /* inside the clip at all? */
void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
void ui_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, int sc);
void ui_text_3d(uint16_t *fb, int x, int y, const char *s, int sc, uint16_t top, uint16_t face, uint16_t side);   /* block letters */
int  ui_text_w(const char *s, int sc);
void ui_arrow(uint16_t *fb, int x, int y, bool up, uint16_t c);
int  ui_fmt(char *b, int n, const char *f, ...);          /* snprintf for %s %d %u %02u */
void ui_item(uint16_t *fb, int x, int y, int id);         /* 16x16 icon */
uint16_t item_color(int id);                              /* the colour of its icon, for bits of it in the air */
void ui_item_shadow(uint16_t *fb, int x, int y, int id);  /* its dark outline: not found yet */
void ui_item_dim(uint16_t *fb, int x, int y, int id);     /* at half brightness: can't be made yet */
int  ui_wrap(uint16_t *fb, int x, int y, int w, const char *s, uint16_t c);   /* lines drawn (fb 0: count) */
void ui_slot(uint16_t *fb, int x, int y, const slot_t *s, bool hi);
void ui_slot_lift(uint16_t *fb, int x, int y, const slot_t *s, bool hi, int lift);

void ui_overlays(uint16_t *fb);                           /* crosshair, HUD, toast */
void toast(const char *a, const char *b);
void toast_now(const char *a, const char *b);            /* skips the queue: feedback on a tap */
void toast_tick(void);
void toast_clear(void);

void toast_hold(bool on);                  /* true: toasts wait (a screen that must stand alone) */
uint32_t toast_sig(void);
int      toast_dy(void);                   /* the toast's offset while it drops in or leaves (motion) */
void     ui_dim(uint16_t *fb, rect_t r, int k);   /* a rectangle at brightness k / 32 */
int      menu_fade(void);                  /* a panel's entrance: its brightness this frame, 0..32 (32: settled) */
bool toast_peek(int k, char *a, char *b);                 /* the toast showing (0) or the k-th waiting (40 chars each) */
void slot_gained(int i);                                  /* inventory slot i got more: flash it on the hotbar, pop it */
#define POP_F 6
int slot_pop(int i);                                      /* how far slot i's contents stand up this frame (0: still) */
void hearts_hit(int from);                                /* about to lose hearts from this hp: they blink */
uint32_t gain_sig(void);
uint32_t hand_sig(void);                   /* the hand's place and what it holds (the HUD redraws when it changes) */
size_t ui_ram(void);
#define HUD_TOP  (VY + LK_VIEW_H - 64)
#define TOAST_H  40
#define VAULT_Y  (HUD_TOP - 35)            /* a vault's door panel, above the hearts */
#define VAULT_H  32
#define LINE     18                        /* a text line in menus: 10 px letters + gap */

/* ---------- sound (audio.c) ---------- */
enum {
    SFX_DIG, SFX_BREAK, SFX_PLACE, SFX_STEP, SFX_HURT, SFX_MOB_HURT, SFX_GROWL, SFX_EAT,
    SFX_PICKUP, SFX_CRAFT, SFX_GOAL, SFX_CLICK, SFX_OK, SFX_SPLASH, SFX_TOOL_BREAK, SFX_DEATH,
    SFX_OINK, SFX_SWING, SFX_CHEST, SFX_ALBUM, SFX_LOVE, SFX_BOOP, SFX_SQUEAK, SFX_SHUTTER, SFX_WADE, SFX_GUSH, SFX_DOOR,
    SFX_WONDER, SFX_LIGHT, SFX_WIND, SFX_BELL, SFX_BELL_GEM, SFX_HOOT,
    SFX_DIG_STONE, SFX_DIG_WOOD, SFX_DIG_SOFT, SFX_DIG_LEAF, SFX_BREAK_STONE, SFX_BREAK_WOOD, SFX_BREAK_SOFT, SFX_BREAK_GLASS,
    SFX_ORE, SFX_ORE_GEM, SFX_STAR, SFX_TRAVEL,
    SFX_BIRD, SFX_CRICKET, SFX_LAP, SFX_WIND_FAR, SFX_MOOD,   /* the ambience (ambience_tick) */
    SFX_BACK, SFX_NO, SFX_STEP_STONE, SFX_STEP_WOOD, SFX_STEP_CRUNCH, SFX_STEP_LEAF, SFX_VANISH, SFX_DUSK, SFX_DAWN,
    NSFX
};
void sfx_block(int b, int what, uint32_t r);   /* a block's own sound: what 0 dig, 1 break, 2 place; r: a little variety */
void sfx(int id);
void sfx_pitch(int id, int semi);          /* the same sound, semi semitones higher (lower if < 0): unpitched sounds only */
void sfx_degree(int id, int steps);        /* a pitched sound, steps up the key's scale (runs, the bell's nearness) */
void sfx_at(int id, float x, float y, float z);   /* from a place: full within 2 blocks, silent from 16 */
void sfx_at_pitch(int id, int semi, float x, float y, float z);   /* from a place, semi semitones off */
void sfx_step(int b);                      /* a step on block b */
void audio_init(void);
void audio_space(int sp);                  /* the echo's space: 0 open, 1 room, 2 cave */
void audio_key(int *tonic, int *mode);     /* the key of the moment: MIDI tonic, mode (0 major, 1 mixolydian, 2 dorian, 3 minor) */
uint8_t audio_level_next(uint8_t s);       /* the settings' MUSIC / SOUND levels: OFF, LOW, MID, HIGH */
const char *audio_level_name(uint8_t s);
void music_tick(bool night, int season);   /* season: the one shown */
int  music_notes(int8_t *idx, uint8_t *dur, uint8_t *first, int max, int *tonic);   /* tests: the piece composed (first: a phrase starts) */
int  music_test_piece(bool night, bool tense, uint32_t seed);
bool music_playing(void);
void audio_test_tone(int wave, float duty, float hz, int ms, int vol);
extern void (*audio_spy)(int wave, float f0, float f1, int pitched);
const uint8_t *music_scale(int season, bool night);   /* the five steps of the moment's pentatonic */
void music_welcome(void);                  /* a world opened again: three rising notes */
enum { AMB_BIRD, AMB_CRICKET, AMB_LAP, AMB_WIND, AMB_MOOD, NAMB };
void ambience_tick(uint32_t frame);        /* the world's own sounds now and then: birds, crickets, water, wind, the cave's mood */
int  ambience_played(int kind);            /* how many times (tests) */
void ambience_reset(void);
int  ambience_mood(void);
void audio_test_chord(int vol);            /* six voices at once (tests) */
size_t audio_ram(void);

/* ---------- saves (save.c) ---------- */
bool save_world(int slot);
void save_erase(int slot);                 /* a world deleted: its slot and its edit logs */
void save_forget(void);                    /* a new world in RAM: no log yet */
bool load_world(int slot);
bool slot_info(int slot, meta_t *m);
void settings_load(void);
void settings_save(void);

/* ---------- screens (menus.c) ---------- */
enum { SC_PLAY, SC_TITLE, SC_SLOTS, SC_MODE, SC_DELETE, SC_SETTINGS, SC_PAUSE, SC_INV, SC_GOALS,
       SC_DEAD, SC_END, SC_DAILY, SC_RACE, SC_ALBUM, SC_WARDROBE, SC_ENTRY, SC_PARENT, SC_REST,
       SC_CAMERA, SC_PHOTOS, SC_BYE, SC_PLACES, SC_GALLERY, SC_NAMES, SC_GIFT, SC_TRAVEL, SC_KEEP };
enum { E_WORLD_CODE, E_PET_NAME, E_PIN_UNLOCK, E_PIN_NEW, E_CHECK, E_PIN_BONUS, E_MARK_NAME, E_WORLD_NAME, E_PLAN_NAME };
extern int scr;
void keep_spot(int x, int y, int z);       /* SC_KEEP: the beacon it founds */
extern bool ui_kbm;                        /* the keyboard / mouse was used last: hints name their keys */
#define HINT(pad, kb) (ui_kbm ? (kb) : (pad))
void menu_open(int s, int arg);            /* a new menu (forgets where it came from) */
void menu_push(int s, int arg);            /* a menu on top: B comes back */
void menu_pop(void);                       /* back to the screen below */
bool menu_shows_view(void);                /* camera and photos: the view is the screen */
void entry_open(int kind, int arg);        /* letter / digit entry (codes, names, PIN) */
void names_open(int kind, int arg);        /* a pet's (E_PET_NAME, the pet) or the new world's name: ideas, then TYPE A NAME */
void menu_update(const input_t *in);
void menu_render(uint16_t *fb);            /* the opaque panel of the current screen (or of one closing) */
rect_t menu_panel(void);                   /* where that panel is this frame: a closing one folds to its middle */
void menu_tick(void);                      /* once a frame: the motion of panels closing and tabs */
void menu_backdrop(uint16_t *fb);          /* title text over the view (title screens) */
bool menu_in_game(void);                   /* the HUD shows under this screen */
rect_t menu_rect(void);
uint32_t menu_sig(void);
const char *menu_info(int k);              /* a list screen's info line k, as last built (tests) */
size_t menus_ram(void);

/* ---------- names (words.c): ideas, and what the letter entry completes ---------- */
enum { WL_PET_IDEAS, WL_PETS, WL_PLACES, WL_WORLDS, NWL };
int  words_n(int list);
const char *words_at(int list, int i);     /* up to 8 letters, 0-terminated */
/* The alt-th word (by rank) longer than pre[0..n) that starts with it, for a name entry kind
   (E_PET_NAME, E_MARK_NAME, E_WORLD_NAME): copied to out (9), returns its length, 0 = none.
   *count (if given): how many there are. */
int  words_complete(int kind, const char *pre, int n, int alt, char *out, int *count);
int  words_rank(int kind, const char *pre, int n, const char *w);   /* w's alt among those, -1 = not one */
char words_next(char prev);                /* the likeliest letter after prev (anything else: the first letter) */

/* ---------- game flow and player (lightkeep.c) ---------- */
extern int cur_slot;                       /* world slot being played, -1 = not saved */
void start_world(int slot, int mode);      /* slot 1..3 (load or new), -1 = daily / unsaved */
void quit_to_title(void);
void title_photos(int slot, bool grid);               /* the title's PHOTOS: this world's photo wall, the world loaded behind it */
void title_back(void);                     /* ... and leaving it: the title's own world again */
void respawn(void);
void update_sky(void);                     /* sky colour and daylight from M.tod */
void player_hurt(int dmg, float kx, float kz, int cause);   /* cause: HC_* */
void craft_goals(int id);
void play_clock_tick(void);                /* parents' daily time limit */
bool play_time_up(void);
bool mob_blinks(const mob_t *m);          /* the idle: standing still, it blinks now */
uint32_t mobs_sig(void);
uint32_t name_sig(void);

/* ---------- graves (lightkeep.c) ----------
 * Dying in survival (unless the parents chose KEEP ITEMS) puts everything you
 * carry in a GRAVE block where you fell: the nearest free cell you can get to
 * through open space from there (drowned: from the top of the water; in the
 * air: from the ground), never the spawn point. Breaking or using it gives it
 * all back, each thing to the slot it was in when that slot is free, tools
 * with their wear; what does not fit stays until there is room. Up to
 * MAX_GRAVES at once, oldest first: one more moves the oldest one's things
 * into the new grave. Nothing is ever lost. A grave never keeps an edit: gone,
 * its cell is as before. They are saved after the edits (older saves have none). */
typedef struct { int16_t x, z; uint8_t y, on, edit, pad; slot_t inv[INV_N]; } grave_t;   /* edit: the cell had one before */
#define MAX_GRAVES 3
extern grave_t graves[MAX_GRAVES];         /* oldest first, the used ones packed at the front */
int  grave_count(void);
const char *death_line(int i);             /* the death screen's lines 0..2 ("" = none) */
bool grave_where(char *a, char *b, int n); /* the nearest grave: "YOUR GRAVE: 18 BLOCKS", "AHEAD, LEFT, 9 DOWN" */

/* ---------- wonders (wonders.c) ----------
 * One try per WCELL x WCELL cell of the world; kinds and the gifts their lights
 * give are listed with the world state above. ax, az: the middle of it; x, y, z
 * its old light (lx, ly, lz from the middle); kx, ky, kz its chest. lvl: the
 * level the kind is built from (the island's grass, the geode's middle, the
 * treehouse floor, the tower's top; the ground for the rest), base: the ground. */
typedef struct {
    int16_t  ax, az, x, z, cx, cz;
    uint8_t  y, kind, gold, base, lvl, nochest;
    int8_t   lx, lz, kx, kz;
    uint8_t  ly, ky;
    uint32_t r;
} wonder_t;
bool wonder_in_cell(int cx, int cz, wonder_t *w);  /* the cell's wonder, if it has one */
bool wonder_at(int x, int z, wonder_t *w);         /* the wonder of the cell this column is in */
int  wonder_cell(int v);                           /* the cell a world x or z is in */
int  wonder_cell_size(void);
void wonder_column(const wonder_t *w, int x, int z, int h, uint8_t *c);   /* gen_column's last steps, for the column's cell's wonder */
int  world_spawn_x(void);                          /* where world_spawn puts a new world's start, along x (z = 0) */
size_t wonders_ram(void);
/* The lights at play: the next one, the pillars in the sky, coming upon one, lighting it. */
enum { PIL_NEXT, PIL_LIT, PIL_GOLD, PIL_BEACON };
typedef struct { int16_t x, z; uint8_t kind; } pillar_t;
extern const char *const wonder_name[NWK], *const wonder_hint[NWK], *const gift_name[NWK], *const gift_how[NWK][2];
extern const uint8_t wonder_icon[NWK];
bool wonder_lit(const wonder_t *w);
int  wonder_dist(const wonder_t *w);               /* blocks from the player to its light */
int  wonders_near(wonder_t *out, int max);         /* unlit ones near, the next first */
void wonders_refresh(void);                        /* the next light and the pillars again */
void wonders_reset(void);                          /* a world was put in (new, loaded, the title's) */
void wonders_wake(void);                           /* the first morning: the lights show */
void wonders_tick(uint32_t frame);                 /* every frame of play */
int  wonder_claim(int x, int y, int z);            /* use on an old light: the gift (-1 none, -2 not a wonder's) */
void wonders_choose(const wonder_t *w);            /* the star chart: this one next */
bool wonders_next(wonder_t *w);
void wonders_next_text(char *b, int n);            /* "SKY ISLAND: 230 AHEAD, LEFT" */
int  wonders_pillars(const pillar_t **p);
int  wonders_rise(void);                           /* the next pillar rising: 32 not yet .. 0 up */
uint32_t wonders_sig(void);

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

/* ---------- goals (lightkeep.c) ---------- */
enum {
    G_LOG, G_TABLE, G_PICK1, G_STONE, G_PICK2, G_TORCH, G_NIGHT, G_FOOD, G_FURNACE, G_IRON,
    G_PICK3, G_FARM, G_KILL, G_CHEST, G_GEM, G_BEACON, NGOAL
};
extern const char *const goal_name[NGOAL];
extern const char *const goal_hint[NGOAL];
void goal(int g);
_Static_assert(NGOAL <= 16, "the race keeps a split per goal");
int  next_goal(void);

/* ---------- album and codes (album.c) ---------- */
enum { AL_ITEM, AL_MOB, AL_PLACE };
enum { PL_DUNGEON, PL_DEEP, PL_PEAK, PL_DESERT, PL_SEA, PL_PET, PL_BEACON, PL_SPRING, PL_SUMMER, PL_AUTUMN, PL_WINTER, PL_STAR,
       PL_ISLAND, PL_GEODE, PL_RUIN, PL_TREE, PL_TEMPLE, PL_SPIRE, PL_TOWER,   /* the wonders in WK_ order */
       PL_LAND0, PL_GIFT = PL_LAND0 + NWK, NPLACE };                         /* their lands in bloom, in WK_ order; a present */
typedef struct { uint8_t kind, id; } album_t;
extern const album_t album[];
extern const int nalbum;
int  album_count(void);
bool album_has(int k);
void album_find(int kind, int id);         /* discovered: toast, sound, hat unlocks */
const char *album_name(int k);
const char *album_hint(int k);
void album_icon(uint16_t *fb, int x, int y, int k, bool found);
void places_check(void);                   /* a few times a second while playing */
void code_text(uint32_t v, int nchar, char *out);   /* 5 bits per letter */
bool code_parse(const char *s, int nchar, uint32_t *v);
extern const char code_chars[33];
uint32_t race_code(uint32_t day, uint32_t secs);    /* 20-bit proof of a race time */
#define RACE_GRACE 2                                /* days after the race a friend's console still accepts its code */

/* ---------- the camera and the photo wall (photo.c) ---------- */
typedef struct {
    float   x, y, z, yaw, pitch;           /* the eye */
    bool    me;                            /* the player is in the picture: */
    float   mx, my, mz, myaw;              /* standing here, facing this way */
    uint8_t hat;                           /* wearing this */
    float   th;                            /* the lens: tan of half the view's width (the map: half its width in blocks) */
    bool    map;                           /* the map view: all rays one way (isometric), only the cells in box */
    int16_t box[6];                        /* x0, y0, z0, x1, y1, z1 (x1, y1, z1 left out) */
} eye_t;
#ifndef MAX_PHOTOS                         /* per world, on flash (140 B each); the oldest goes when it is full */
#define MAX_PHOTOS 999
#endif
void view_eye(eye_t *e);                   /* the player's eyes, the camera, or a photo's */
void map_eye(eye_t *e, float cx, float cz, int half, float yaw, float el);   /* the map view of the cells around cx, cz */
extern const eye_t *eye_over;              /* set (the map tool): the view instead of view_eye's */
void camera_open(void);                    /* the camera: selfie, eyes or map (pause menu) */
void photos_open(void);                    /* the album: a grid of its photos (pause menu) */
void photos_open_newest(void);             /* the photo wall, on the newest */
void photo_update(const input_t *in, int dx, int dy);
void photo_render(uint16_t *fb);
bool photo_grab_begin(void);               /* a frame starts: grab its view for a photo's small pictures? (it redraws all of it) */
void photo_grab_rows(const uint16_t *fb, int y0, int y1);   /* view rows y0..y1 are drawn (top to bottom) */
void photo_grab_end(void);                 /* the frame is out: the pictures are complete */
rect_t photo_rect(void);
uint32_t photo_sig(void);
int  photos_count(void);
int  photo_season(void);                   /* the season of the photo on screen, -1 none */
bool photo_pose(int k, float pose[5], int *season);   /* the k-th photo's camera and season (false: none, or a map) */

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

/* ---------- the picture behind the title menus (title.c) ---------- */
void title_begin(bool saved);              /* the title world is in (saved: the last one played): plan its shots */
void title_tick(void);                     /* every frame while the title is up */
bool title_eye(eye_t *e);                  /* the title's camera; false: not on the title */
void title_dim(uint16_t *fb, int y0, int y1);   /* the fade through black between shots */
size_t title_ram(void);

/* ---------- getting home (guide.c) ----------
 * Places: the start, a base for every bed slept in, marks the player saves
 * (with a photo when the world is saved), the graves. One arrow at the top
 * right points to the one chosen and counts the blocks; there it clears.
 * The way back: a trail of points 16 blocks apart (loops cut out) that the
 * arrow follows back to where it began. Saved after the graves. */
enum { SP_BASE, SP_MARK, SP_START, SP_GRAVE, SP_TRAIL, SP_PHOTO, SP_LIGHT, SP_PLAN, SP_STAR, SP_GIFT, NSP };
const char *guide_look(int x, int y, int z);   /* what a spot looks like: "THE LAKE", "THE HOUSE", "MY SPOT" */
int  guide_bed(int x, int y, int z);       /* a bed slept in: its base (new if need be) is home; its number, 0 = no room */
void guide_bed_gone(int x, int y, int z);  /* a bed broken: its base goes */
bool guide_home(int *x, int *y, int *z);   /* the home bed, if any */
void guide_home_lost(void);                /* the home bed was not there: its base goes */
bool guide_to(int kind, int num, int x, int y, int z);   /* the arrow points there; false: already there */
void guide_off(void);                      /* no arrow */
void guide_next(void);                     /* D-pad down: the arrow to the next thing (plan, star, light, home, start), or off */
const char *way_word(int x, int z);        /* which way it is from where the player faces: "AHEAD, LEFT" ("" = right here) */
void guide_respawned(void);                /* a new trail starts here */
void guide_clear(void);                    /* a new world: only the start */
void guide_tick(void);                     /* a few times a second while playing */
void guide_hud(uint16_t *fb);              /* the arrow (in the band below the toasts) */
uint32_t guide_sig(void);
#define GUIDE_Y  (VY + TOAST_H + 4)        /* the arrow's band */
#define GUIDE_H  26
bool guide_save(void);                     /* inside save_world's open file */
void guide_load(bool there);               /* inside load_world's; older saves: false */
size_t guide_size(void);
void places_open(void);                    /* the PLACES screen (pause menu) */
void places_update(const input_t *in, int dx, int dy);
void places_render(uint16_t *fb);
rect_t places_rect(void);
uint32_t places_sig(void);
int  places_count(int kind);               /* bases or marks kept */
void places_name(int kind, int num, char *b, int n);   /* as listed: BASE 2, CAVE, CAVE 2 (marks by num) */
void guide_mark_named(const char *nm8);    /* the letter entry's name for the pending mark (8, space padded) */
bool guide_on(int *kind, int *x, int *z);  /* what the arrow points to */
int  guide_trail(void);                    /* points on the way back */
bool guide_way_back(void);                 /* far enough out: PLACES lists BACK THE WAY I CAME */
size_t guide_ram(void);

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

/* ---------- the night sky (sky.c): the real date's moon, stars, a star that falls and can be found ---------- */
void sky_init(void);
int  moon_phase(void);                     /* 0..1023 round the month: 0 new, 512 full */
void sky_tick(uint32_t frame);             /* every frame of play */
void sky_reset(void);                      /* a world was put in: no streak under way */
int  sky_falling(void);                    /* frames of a falling star left, 0 none */
bool sky_fall_dir(float d[3]);             /* where the streak's head is now, as a direction (tests) */
void sky_fall_now(uint32_t frame);         /* a star falls now (tests) */
bool sky_star_where(int *x, int *y, int *z);   /* a fallen star waiting to be found */
void sky_star_text(char *b, int n);        /* "60 BLOCKS AHEAD, LEFT" (40) */
#ifndef GIFT_ODDS
#define GIFT_ODDS 54000                    /* a present's chance each frame out under the sky by day: one in about 30 minutes (build/balance) */
#endif
void sky_gift_now(uint32_t frame);         /* a present comes down now (tests) */
bool sky_gift_where(int *x, int *y, int *z);   /* a present waiting to be found (its chest, once put down) */
void sky_gift_text(char *b, int n);        /* "60 BLOCKS AHEAD, LEFT" (40) */
bool sky_gift_chest(int x, int y, int z);  /* the last found present's chest */
int  sky_gifts_found(void);
void sky_clear(void);                      /* a new world: no present */
bool sky_save(void);                       /* the present: a section after the lands */
void sky_load(bool there);
size_t sky_size(void);
uint32_t sky_sig(void);                    /* what the view depends on */
void sky_setup(const float f[3], const float r[3], const float u[3], float th, float tv, uint16_t skyc, bool map, bool under);
size_t sky_ram(void);
uint16_t blend565_(uint16_t c, uint16_t sc, int f);   /* c toward sc by f of 32 (render.c) */
extern bool     sky_on;
extern uint8_t  sky_mj0[RW], sky_mj1[RW], sky_mg0[RW], sky_mg1[RW], sky_sj[RW][3], sky_sn[RW], sky_ci[RW];   /* sky_ci: the column holds the moon or a star */
extern uint16_t sky_moon_c, sky_star_c[2];
static inline uint16_t sky_px(int i, int j, uint16_t col)   /* a ray that met the sky at (i, j): compares only, no call in the hot loop */
{
    if (!sky_ci[i]) return col;                            /* most columns: one byte */
    if (j >= sky_mj0[i] && j <= sky_mj1[i]) {              /* the disc: lit outside its band, or inside it when the band is the lit part */
        int g0 = sky_mg0[i];
        bool in_band = j >= (g0 & 127) && j <= sky_mg1[i];
        if (in_band == (g0 >> 7)) return sky_moon_c;
    }
    const uint8_t *sj = sky_sj[i];                         /* unused rows are 255: no loop */
    if ((sj[0] & 127) == j) return sky_star_c[sj[0] >> 7];
    if ((sj[1] & 127) == j) return sky_star_c[sj[1] >> 7];
    if ((sj[2] & 127) == j) return sky_star_c[sj[2] >> 7];
    return col;
}

/* ---------- travel by light (travel.c): between the lights the player lit and their beacons ---------- */
#define TRAVEL_FRAMES 60                   /* the fade: 1 s to black, 1 s back (as sleeping) */
void travel_open(int x, int y, int z);     /* use on a lit light or a beacon: the list, or why none yet */
int  travel_hubs(void);                    /* hubs listed */
void travel_hub_text(int k, char *name, char *where, int n);   /* "GIANT TREE", "420 AHEAD, LEFT" */
void travel_go(int k);                     /* the one chosen: the fade begins */
void travel_tick(void);                    /* a frame of the fade; lands the player at its black */
int  travel_fade(void);                    /* frames of the fade left, 0 none */
size_t travel_ram(void);

/* ---------- the trail (trail.c): what a visit did, in order ----------
 * Every event of play as 4 bytes (second, kind, arg) in one ring on flash, a VISIT
 * mark (the diary's seq) first: what follows what, how long between. build/report --trail. */
enum { TK_NONE, TK_VISIT, TK_END, TK_MINE, TK_PLACE, TK_CRAFT, TK_CRAFT_NONE, TK_LOST, TK_EAT, TK_BROKE,
       TK_SCREEN, TK_BACK, TK_SEL, TK_IDLE, TK_HURT, TK_DIED, TK_KILL, TK_TAME, TK_GOAL, TK_FIND, TK_ASK,
       TK_LIT, TK_ARRIVE, TK_LAND, TK_TRAVEL, TK_PLAN, TK_PLAN_DONE, TK_SLEEP, TK_ARROW, TK_SETTING,
       TK_TRASH, TK_SORT, TK_BOND, TK_PET, TK_KEEP, TK_WORK, TK_CLAIM, TK_MASTER, NTK };   /* BOND: arg pet | stage << 2; PET: arg pet | PA_* << 2; WORK: arg KW_*; CLAIM, MASTER: arg the ring */
typedef struct { uint16_t t; uint8_t kind, arg; } trail_ev_t;   /* t: seconds into the visit (VISIT: the seq) */
typedef struct { uint32_t magic, next, cap, pad; } trail_hdr_t; /* next: events written ever */
#define TRAIL_CAP   32768                  /* events kept (128 KB of flash) */
#define TRAIL_BLOB  (2 * SVC_SLOTS)        /* slot 0's photos (photo.c's PHB(0)): the race takes none */
#define TRAIL_MAGIC 0x31525254u            /* "TRR1" */
void trail_init(void);                     /* at start: where the ring is */
void trail_begin(uint32_t seq, int mode);  /* a visit: its mark */
void trail_frame(const input_t *in);       /* every frame in a visit: screens, the hotbar, going idle */
void trail_tick(void);                     /* once a second */
void trail(int kind, int arg);             /* an event (TK_*) */
#define TW_UNDER 0x80                      /* HURT, DIED: the cause | where it happened */
#define TW_NIGHT 0x40
int  trail_where(void);                    /* TW_*: underground (as the diary counts it), after dark */
void trail_flush(void);                    /* to flash (with the diary's writes) */
void trail_end(int how);                   /* DE_* */
size_t trail_ram(void);

/* ---------- the play diary (diary.c) ----------
 * One record per visit to a world: when, how long, the seconds spent on each
 * kind of play, what got done, how it ended and (asked on the goodbye card) why.
 * The newest DIARY_N stay on flash, in the blob slot 0's edits would use (the
 * profile has none). Read with build/report; what the game learns from it is for later. */
enum { DA_MOVE, DA_DIG, DA_BUILD, DA_FIGHT, DA_PHOTO, DA_MENU, DA_STILL, DA_IDLE, NDA };   /* a second of play */
enum { DE_OPEN, DE_QUIT, DE_REST, DE_TITLE, DE_CLOSED };   /* how it ended (OPEN on flash: the power went) */
enum { DW_NONE, DW_LATE, DW_DONE, DW_BORED, DW_HARD, NDW };   /* why, by the player: none, late, did what I wanted, nothing new, too hard */
enum { DV_NONE, DV_MINED, DV_PLACED, DV_KILL, DV_PHOTO, DV_FIND, DV_GOAL, DV_TAMED, DV_ASKED, DV_LIT, DV_HURT, DV_DIED, NDV };
typedef struct {
    uint32_t seq;                          /* 1, 2, ...: the newest is the highest; 0 = empty */
    uint32_t start;                        /* svc_minutes() when it began (0: no clock) */
    uint16_t secs;                         /* seconds in the world */
    uint16_t act[NDA];                     /* seconds of each kind */
    uint16_t night, under;                 /* seconds after dark, underground (of secs) */
    uint16_t mined, placed, lit_all;       /* lit_all: the world's lights lit by the end */
    uint16_t wday;                         /* the world's day when it began */
    uint16_t last_ago;                     /* seconds from the last thing that happened (last) to the end */
    uint8_t  finds, goals, kills, photos, lit, asked, tamed, hurts, deaths;
    uint8_t  slot, mode, season, end, why, last, gifts, album, pets;
    uint8_t  idle_end;                     /* seconds untouched at the end (255: more) */
    uint8_t  ver;
    uint8_t  lead;                         /* the driver the goodbye card led with last time (alloc.c), 0 none */
    uint8_t  plans, plans_done;            /* plans made and finished this visit */
    uint8_t  flags;                        /* DF_*: what the counters cannot say */
} diary_t;
enum { DF_WENT_LIGHT = 1, DF_HARVEST = 2, DF_ORES = 4, DF_STAR = 8, DF_PLANTED = 16, DF_LAND = 32,
       DF_MINE = 64, DF_UNFAIR = 128 };   /* the second goodbye question: struggled because of my choices / unfair or random */
enum { DS_NONE, DS_MINE, DS_UNFAIR };     /* its rows */
_Static_assert(sizeof(diary_t) == 64, "a diary record");
#define DIARY_N    256                     /* records kept (16 KB of flash) */
#define DIARY_BLOB (4 * SVC_SLOTS)         /* slot 0's first edit log (save.c's ELB(0, 0)) */
void   diary_init(void);                   /* at start: find the newest record */
void   diary_begin(void);                  /* a world was opened: a new visit */
void   diary_input(const input_t *in);     /* every frame: was anything touched */
void   diary_tick(void);                   /* once a second in a world */
void   diary_end(int how);                 /* the visit is over (DE_*): written */
void   diary_why(int why);                 /* the goodbye card's answer (DW_*), after diary_end */
bool   diary_struggled(void);              /* the visit just over had a hit, a death or TOO HARD: ask whose fault */
void   diary_struggle(int ds);             /* the second answer (DS_*) */
void   diary_resume(void);                 /* the parents gave more time: the visit goes on */
int    diary_count(void);                  /* records on flash */
bool   diary_get(int back, diary_t *r);    /* 0: the newest (the open one too), 1: the one before... */
uint32_t diary_seq(void);                 /* the open visit's seq (or the next one's) */
bool   diary_last(diary_t *r);             /* the newest visit that is over (not the one open now) */
void   diary_lead(int lead);               /* the card led with this (1 + the arm): kept with the visit just over */
size_t diary_ram(void);

/* ---------- the tally (tally.c): everything a visit did, counted ----------
 * Beside each diary record, one of these with the same seq: per item what was mined,
 * placed, crafted, got, lost to a full bag, used up and broken; per screen how often it
 * opened, its seconds and its presses; the buttons pressed in play, the hotbar, hurts and
 * deaths by cause, Gloom and pets by kind, the walk. Read with build/report --tally. */
#define TY_ID  96                          /* item ids kept (NITEM fits) */
#define TY_SCR 32                          /* screens kept (SC_* fit) */
enum { HC_OTHER, HC_GLOOM, HC_FALL, HC_DROWN, HC_STARVE, NHC };   /* what hurt */
enum { TE_CRAFT, TE_CRAFT_ALL, TE_CRAFT_NONE, TE_MOVE, TE_SORT, TE_TRASH, TE_UNTRASH, TE_FULL,
       TE_TOAST, TE_SEL, TE_JUMP, TE_TRAVEL, TE_PLAN, TE_SLEEP, NTE };   /* things done, counted */
enum { TR_SEEN, TR_WOKE, TR_CLEARED, TR_BY_ROOM, TR_BY_PIT, TR_BY_GATE, TR_FELL, TR_PAID, TR_TRAPPED, TR_DISARMED, TR_DIED, NTR };   /* in ruins: visits, rooms woken and cleared, the way to the chest, falls, gates paid, traps taken or disarmed, deaths */
enum { TS_SET, TS_CAME, TS_BEATEN, TS_PASSED, NTS };   /* sieges: announced, met at the keep, beaten, passed */
enum { TV_TRIP, TV_ROOM, TV_CLEAR, TV_TORCH, TV_MEAL, TV_DIED, NTV };   /* in vaults (milestone 11: the kit the player really brings) */
typedef struct {
    uint32_t seq;                          /* the diary record's: 0 = empty */
    uint8_t  ver, pad_[3];
    uint8_t  mined[TY_ID], placed[TY_ID], crafted[TY_ID], got[TY_ID], lost[TY_ID], spent[TY_ID], broke[TY_ID];
    uint8_t  scr_open[TY_SCR];             /* times each screen opened */
    uint16_t scr_secs[TY_SCR], scr_press[TY_SCR];   /* seconds on it, buttons pressed on it */
    uint16_t btn[16];                      /* buttons pressed in play, by bit */
    uint16_t hb_secs[9];                   /* seconds in play with each hotbar slot held */
    uint16_t ev[NTE];                      /* TE_* */
    uint8_t  hurt_by[NHC], died_by[NHC];
    uint16_t hp_by[NHC];                   /* health lost to each */
    uint8_t  kills[8], tamed[8];           /* by MOB_* */
    uint16_t walked;                       /* blocks walked (across the ground) */
    uint16_t deepest;                      /* most blocks under the surface */
    uint16_t wet;                          /* seconds under water */
    uint16_t first_craft;                  /* seconds in when the first thing was crafted, 0 none */
    uint16_t first_menu;                   /* seconds in when a screen first opened, 0 none */
    uint16_t first_lit;                    /* seconds in when the first light was lit, 0 none (the diary says 0 lights lit in an hour's play) */
    uint8_t  vault[NTV];                   /* TV_*: trips, rooms woken, cleared, torches lit and meals eaten inside, deaths inside */
    uint8_t  kit_t[8], kit_f[8];           /* at each trip's start, torches and food carried: 0 1 2 3 4 5-6 7-9 10+ */
    uint8_t  ruin[NTR];                    /* TR_* */
    uint8_t  siege[NTS];                   /* TS_* */
    uint8_t  spare[1024 - 4 - 4 - 7 * TY_ID - 5 * TY_SCR - 32 - 18 - 2 * NTE - 4 * NHC - 16 - 12 - NTV - 16 - NTR - NTS];
} tally_t;
_Static_assert(sizeof(tally_t) == 1024, "a tally record");
#define TALLY_N    128                     /* kept (128 KB of flash) */
#define TALLY_BLOB (4 * SVC_SLOTS + 1)     /* slot 0's second edit log (save.c's ELB(0, 1)): the profile has none */
void tally_begin(void);                    /* diary_begin */
void tally_frame(const input_t *in);       /* diary_input: every frame */
void tally_tick(void);                     /* diary_tick: once a second in a world */
void tally_put(uint32_t seq);              /* written with the diary's record */
void tally_mined(int id);
void tally_placed(int id);
void tally_crafted(int id);
void tally_got(int id, int n, int left);   /* inv_add: n offered, left did not fit */
void tally_spent(int id, int n);           /* used up: into a recipe, eaten */
void tally_broke(int id);
void tally_ev(int e);                      /* TE_* */
void tally_lit(void);                      /* a light was lit (wonder_claim) */
void tally_hurt(int cause, int hp, bool died);
void tally_kill(int type);
void tally_tamed(int type);
void tally_vault(int e);                   /* TV_*; TV_TRIP also counts the kit carried */
void tally_ruin(int e);                    /* TR_* */
void tally_siege(int e);                   /* TS_* */
bool tally_get(uint32_t seq, tally_t *t);  /* the record kept beside diary record seq */
const tally_t *tally_now(void);            /* tests: this visit's record so far */
size_t tally_ram(void);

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
void  alloc_why(int why);                  /* the card's answer: NOTHING NEW / TOO HARD takes the reward back */
int   alloc_ask_dose(void);                /* pets that may get a new idea this morning */
const char *alloc_arm_name(int k);
size_t alloc_ram(void);

#endif /* LK_H */
