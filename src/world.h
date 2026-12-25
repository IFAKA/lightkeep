/*
 * world.h - what world.c offers the other files. Included by lightkeep.h: include that, not this.
 */
#ifndef LK_WORLD_H
#define LK_WORLD_H

/* ---------- world (world.c) ---------- */
/* An edit names its 16x16 chunk (edit_cx/cz[ch], the chunk's corner / 16) and its
 * column in it (xz: x's low 4 bits high, z's low); read x, z with edit_x, edit_z. */
typedef struct { uint16_t next; uint8_t b, xz; uint16_t y : 7, ch : 9; } edit_t;
_Static_assert(sizeof(edit_t) == 6 && WH <= 128, "an edit is 6 bytes: y in 7 bits");
#define EDIT_CHUNKS 512                    /* chunks holding edits at once (ch's 9 bits) */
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
#define WFARM  0xB0                        /* (old saves: a farmland tired by its crops held WFARM + 1..SOIL_SPENT; it reads as plain farmland now) */
#define SOIL_SPENT 3
static inline int edit_block(int b) { return b > WFLOW ? WATER : b > WTORCH && b <= WTORCH + 4 ? TORCH : door_edit(b) ? DOOR : b > WFARM && b <= WFARM + SOIL_SPENT ? FARMLAND : b; }
edit_t *edit_find(int x, int y, int z);

/* The cells (PLAN 19.9). Rows 0..DL-1 of every column are dense (vox); rows DL..WH-1 are a slab of the pool (vup), a column's own, or slab 0:
 * the shared empty one (all AIR, read only) that a column has when nothing of it, block or light, is at row DL or over: most of them.
 * vox_at reads a cell; vox_wr gives a cell to write (a slab taken for the column if it has none; NULL when the pool is full: the write is
 * refused); vox_lit gives a cell for its light's bits only (NULL where the column has no slab: no light is kept there). */
extern uint8_t  vox[WIN * WIN * DL];
extern uint8_t  vup[LK_SLABS][WH - DL];
extern uint16_t slab_of[WIN * WIN];
extern uint16_t slab_used, slab_peak;              /* slabs in use now / most ever (stats) */
extern uint32_t edits_unshown;                     /* changes a column load could not show (the pool was full) */
extern uint32_t slab_clipped;                      /* columns made with their rows over DL cut off because the pool was full */
static inline const uint8_t *vox_rd(int col, int y) { return y < DL ? &vox[col * DL + y] : &vup[slab_of[col]][y - DL]; }
uint8_t *vox_wr(int col, int y);
static inline uint8_t *vox_lit(int col, int y) { return y < DL ? &vox[col * DL + y] : slab_of[col] ? &vup[slab_of[col]][y - DL] : (uint8_t *)0; }
void vox_get_col(int col, uint8_t *out);           /* the whole column, WH cells */
void vox_put_col(int col, const uint8_t *in);      /* a column made: its slab given back and taken again as it needs (clipped at DL when the pool is full) */
#ifdef LK_JOB_TRAP                                 /* a test build (build/cores): a read of a column the job may be making, while core 0 plans, stops the run */
extern volatile int plan_phase;                    /* 1 from the end of game_update to the end of game_plan */
const uint8_t *job_trap_vox(int col, int y);
#define vox_at(col, y) (*job_trap_vox((col), (y)))
#else
#define vox_at(col, y) (*vox_rd((col), (y)))
#endif
static inline uint8_t *vox_col(int col) { return &vox[col * DL]; }   /* the dense rows only (y < DL) */
#define SKY_R  6                           /* skylight reaches this far sideways (blocks) */
extern uint8_t  colh[WIN * WIN], colhd[WIN * WIN][SKY_R], ctop[WIN * WIN];   /* ctop: highest block of any kind + 1 */
extern uint32_t ctop_ver;
extern uint8_t  ctop_bits[WIN * WIN / 8];  /* the columns (ring slots) changed since the sun map last looked, a bit each: it makes only their share again */
extern bool     ctop_any;
bool ctop_pending_fill(uint8_t *M);        /* render.c sm_highest: the placeholder tops of the columns a job may be making (world.c) */
void ctop_pending(void);                  /* any bit set */
static inline void ctop_mark(int col)
{
    ctop_ver++;
    ctop_bits[col >> 3] |= (uint8_t)(1 << (col & 7));
    ctop_any = true;
}
extern int      ox, oz, rox, roz, top;
extern bool     ar_walls;                  /* an arrival's unmade ring: get() reads it as bedrock (world_arrive) */
extern int8_t   win_cut[4];                /* rows being made at the window's low x, high x, low z, high z side (rays end before them) */
extern uint32_t wseed, world_ver;
extern edit_t   edits[LK_EDIT_CAP];
extern int      nedits;
/* THE RULE for anything that walks edits[]: a big region's plain blocks are on the flash only, so a walk sees just the KEPT kinds (edit_keep: lights, crops, water,
 * saplings, graves, doors, every state edit). A walk that needs another kind asks edits_have() per cell, or says `scan: partial` and lives with the gap. src/lint-scan.sh
 * refuses an unmarked walk outside world.c; build/bigbuild proves the kinds the marked ones read are kept. */
bool edit_keep(int b);
bool edits_have(int x, int y, int z);              /* a change of the cell is in the table or on the flash (a big region's plain ones are only on the flash) */
extern uint32_t edits_short;                       /* changes read from flash that the table had no room for */

static inline int slot_x(int x) { int s = x - ox + rox; return s >= WIN ? s - WIN : s; }
static inline int slot_z(int z) { int s = z - oz + roz; return s >= WIN ? s - WIN : s; }
static inline int col_of(int x, int z) { return slot_z(z) * WIN + slot_x(x); }
static inline bool in_window(int x, int z) { return (unsigned)(x - ox) < WIN && (unsigned)(z - oz) < WIN; }

static inline int get(int x, int y, int z)
{
    if (y < 0) return BEDROCK;
    if (y >= WH) return AIR;
    if (!in_window(x, z)) return BEDROCK;
    if (ar_walls && ((unsigned)(x - ox - win_cut[0]) >= (unsigned)(WIN - win_cut[0] - win_cut[1]) || (unsigned)(z - oz - win_cut[2]) >= (unsigned)(WIN - win_cut[2] - win_cut[3]))) return BEDROCK;
    return cell_id(vox_at(col_of(x, z), y));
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

/* A column's look: what the land there does to how its blocks look (render.c picks a palette by it). Made with the
   column (gen_column sets gen_look), 4 bits a column. */
enum { LOOK_DRY = 1, LOOK_COLD = 2, LOOK_LUSH = 3 };       /* bits 0-1: its grass and leaves (0: as made) */
#define LOOK_DEAD  4                                       /* its wild wood is dead (a snag, a fallen log): bleached; a
                                                              flower on it is a mushroom (cover_column: the rot's fruit) */
#define LOOK_BURNT 8                                       /* a fire's: the ground black, its dead wood charred */
extern uint8_t clook[WIN * WIN / 2], gen_look, cwet[WIN * WIN / 4], gen_wet;
static inline int col_wet(int x, int z) { int c = col_of(x, z);return cwet[c >> 2] >> ((c & 3) << 1) & 3; }   /* 0 dry .. 3 at a shore */
static inline int col_look(int x, int z) { int c = col_of(x, z);return clook[c >> 1] >> ((c & 1) << 2) & 15; }
static inline bool is_mushroom(int b, int x, int z) { return b >= FLOWER_R && b <= FLOWER_W && in_window(x, z) && (col_look(x, z) & LOOK_DEAD); }
static inline int colh_at(int x, int z) { if (!in_window(x, z)) return WH;return colh[col_of(x, z)]; }

/* A wild plant's form, from its place (no block of its own: a flower block's picture, as the mushroom's). Plants vary
   along two axes, size and cheap-soft against costly-tough leaves (Diaz et al. 2016), and their life form follows the
   climate (Raunkiaer: cushions in the cold, grasses and rosettes where it is temperate, annuals and succulents in the
   dry): reeds at a shore, ferns in a wood's shade, cushions in the cold, cacti on desert sand (the rest of it the
   rain's annuals), bunch grass and cacti on dry land, grass and flowering herbs (forbs) on the plains, in patches of
   4x4 blocks (a meadow's grass patch with a herb on 1 block in 4). The class (cls: LOOK_DRY, LOOK_COLD, LOOK_LUSH or
   0) is the place's lasting climate (climate.c plant_class), not its weather: a dry spell yellows the grass but does
   not make cacti of a plain's herbs. One rule for the land's making (climate.c cover_column) and its drawing (render.c). */
enum { PF_FORB, PF_MUSH, PF_GRASS, PF_REED, PF_FERN, PF_CUSHION, PF_SUCC, PF_N };
static inline int plant_patch(int x, int z) { uint32_t h = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)z * 0x85EBCA77u; h ^= h >> 15; return (int)(h >> 7 & 7); }   /* 0..7 */
int plant_class(int x, int y, int z);     /* climate.c: the place's lasting class for its plants (LOOK_DRY, _COLD, _LUSH, 0) */
static inline int plant_form_of(int look, int cls, int wet, bool shaded, bool sand, int x, int z)
{
    if (look & LOOK_DEAD) return PF_MUSH;
    if (wet == 3) return PF_REED;                          /* water within 3 blocks: a reed bed */
    if (shaded) return cls == LOOK_DRY ? PF_GRASS : PF_FERN;
    if (sand) return plant_patch(x, z) < 2 ? PF_SUCC : PF_FORB;   /* a cactus here and there; the rest blooms after rain */
    int s = plant_patch(x >> 2, z >> 2);
    switch (cls) {
    case LOOK_COLD: return s < 6 ? PF_CUSHION : PF_GRASS;
    case LOOK_DRY:  return s < 3 ? PF_SUCC : s < 7 ? PF_GRASS : PF_FORB;
    case LOOK_LUSH: return s < 6 && plant_patch(x, z) >= 2 ? PF_GRASS : PF_FORB;   /* a meadow's grass has herbs */
    default:        return s < 5 && plant_patch(x, z) >= 2 ? PF_GRASS : PF_FORB;   /* between its tufts, 1 in 4 */
    }
}
/* A wild plant's shape from its place (climate.c plant_shape; render_tex.c form_px draws it): its height in texels (1..8,
   bits 0-3), its spread (PS_W: blades, fronds' reach, a cactus's thickness, a herb's leaves, 1..3), a form's own part (PS_E:
   grass splayed 1 | seed heads 2; a fern's middle frond; a cushion's flowers; a cactus's arms; a herb's flower size),
   its own dice (PS_R, 8 bits: which way it faces, its blades' places). */
enum { PS_W = 4, PS_E = 6, PS_R = 8, PS_T = 16 };
/* Its leaves' colour from its place (PS_T, climate.c leaf_tone; render_tex.c plant_tones): as made, blue-grey waxy or
   cured straw in the dry, deep green in shade, yellow-green on poor soil, red in the cold. */
enum { PT_BASE, PT_DRY, PT_SHADE, PT_POOR, PT_COLD, PT_N };
static inline int ps_h(uint32_t s) { return (int)(s & 15); }
static inline int ps_w(uint32_t s) { return (int)(s >> PS_W & 3); }
static inline int ps_e(uint32_t s) { return (int)(s >> PS_E & 3); }
static inline int ps_r(uint32_t s) { return (int)(s >> PS_R & 255); }
static inline int ps_t(uint32_t s) { return (int)(s >> PS_T & 7); }
int leaf_tone(int pf, int d, int w, int n, int sh, int alt, int u);   /* PT_* (climate.c: d dryness, w warmth 0..15, n soil 0..15, sh shade, alt over the sea, u dice) */
void petal_shares(int w, int d, int alt, int s[4]);     /* a land's flower colours of 256: FLOWER_R, Y, B, W (climate.c) */
void place_petals(int x, int z, int alt, int s[4]);     /* the same at (x, z), alt over the sea (tests) */
uint32_t plant_shape(int pf, int x, int y, int z);
static inline bool form_flowers(int pf) { return pf == PF_FORB || pf == PF_CUSHION || pf == PF_SUCC; }   /* (spring and summer: render_tex.c) */
static inline int plant_form(int b, int x, int y, int z)   /* PF_* of a flower block at (x, y, z), PF_FORB outside the window */
{
    if (b < FLOWER_R || b > FLOWER_W || !in_window(x, z)) return PF_FORB;
    int c = col_of(x, z);
    return plant_form_of(clook[c >> 1] >> ((c & 1) << 2) & 15, plant_class(x, y, z), cwet[c >> 2] >> ((c & 3) << 1) & 3, colh[c] > y,
                         y > 0 && cell_id(vox_at(c, y - 1)) == SAND, x, z);
}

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
    for (int k = 1; k < best && y + k < WH && !(code_flags(vox_at(c, y + k)) & F_OPAQUE); k++) {
        int s = sky_side(c, y + k) + k;
        if (s < best) best = s;
    }
    return best;
}

/* Light in the hand (a torch, lamp or beacon): a small flood from the player's
 * cell into its own grid, not the world's cells, redone when the player's cell,
 * the world or the held item changes. It goes around corners like a placed torch. */
#define LIGHT_R 13                                 /* a light's reach: 7 - d / 2 at d steps (Minecraft's torch halved), 7 beside it, 1 at 12 and 13 */
#define LIGHT_N (2 * LIGHT_R + 1)
#define HL_R LIGHT_R                               /* a held light reaches as far as a placed one */
#define HL_N LIGHT_N
extern uint8_t  hl[(HL_N * HL_N * HL_N + 1) / 2], hl_on;   /* a level per nibble */
extern int      hl_x, hl_y, hl_z;                  /* the grid's centre */
extern uint32_t hl_ver;                            /* changes when the grid does */
void held_light(int on, int x, int y, int z);      /* on 0: none */
void held_lights(int on, int x, int y, int z, int nrem, const int16_t (*rem)[3]);   

static inline int held_at(int x, int y, int z)
{
    unsigned a = (unsigned)(x - hl_x + HL_R), b = (unsigned)(y - hl_y + HL_R), c = (unsigned)(z - hl_z + HL_R);
    unsigned i = (a * HL_N + b) * HL_N + c;
    return hl_on && a < HL_N && b < HL_N && c < HL_N ? hl[i >> 1] >> (i & 1) * 4 & 15 : 0;
}

/* Light level 0..7 of an air cell: the brighter of torches (placed or held) and the sky. */
static inline int light_at(int x, int y, int z)
{
    if (y < 0 || y >= WH || !in_window(x, z)) return 0;
    int s = sky_at(x, y, z), t = cell_light(vox_at(col_of(x, z), y)), l = s > SKY_R ? 0 : sky_S - s;
    int h = held_at(x, y, z);
    if (h > t) t = h;
    return t > l ? t : l < 0 ? 0 : l;
}

static inline int ffloor(float f) { return (int)__builtin_floorf(f); }   /* (the M33's vrintm + vcvt: two instructions; the same value as truncating and stepping down for a negative) */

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
int  vnoise2(int x, int z, int sh, uint32_t salt);   /* 2D value noise, lattice 2^sh blocks, 0..255 */
float fsin(float x);
float fcos(float x);
int  height_at(int x, int z);
int  height_view(int x, int z);            /* height_at for the drawing: cells of its own (the other core may be making columns) */
void world_reset(uint32_t seed);           /* new seed, no edits */
enum { TS_SAPLING, TS_YOUNG, TS_GROWN, TS_OLD, TS_SNAG, TS_FALLEN, NTS_TREE };   /* a wild tree's life (world.c) */
int  tree_stage_at(int x, int z);
int  dune_at(int x, int z);
int  coast_at(int x, int z);                /* the land's height today: height_at, but a shore within 2 of the sea wears back or builds out */                 /* a desert's sand over the land here today: 0-3 blocks (dunes walk downwind) */
int  river_bed(int x, int z);           /* a river's bed (cut from land; the sea's floor is not) */
int  river_at(int x, int z, int cont);   /* blocks from a river's water, 0 in it, 255 none near (cont: the continent field) */
int  river_cut(int x, int z);           /* blocks a river's valley took from the land here (drivers) */
int  tree_of_cell(int cx, int cz, int *tx, int *tz, int *stage);   /* a 6x6 cell's wild tree today: trunk height, 0 none (drivers) */           /* the stage of the wild tree whose wood is in this column today, -1 none */
/* A wild tree's shape (world.c tree_plan): from its form, its neighbours, its water, its height over the tree line, the
   wind and its age, as a real tree's (none stored: a pure function of the cell and the day). */
enum { TH_OPEN, TH_EDGE, TH_FOREST, TH_KRUMM };   /* its habit: alone (a wide low crown), at a wood's edge, in a wood (a tall bare trunk, a small crown high up), at the tree line (a low bent mat) */
enum { TR_GIANT = 1, TR_FLAG = 2, TR_STAG = 4, TR_SPIRE = 8, TR_LEAN = 16 };   /* a 2x2 trunk; wind-flagged (its crown downwind); stag-headed (old: a dead top over the crown); a cold spire; leaning into a gap */
typedef struct {
    int16_t tx, tz;
    uint8_t g, st, dir, form, habit, flags, nb;   /* ground, stage TS_*, a fallen one's way, TF_*, TH_*, TR_*, living neighbours of 8 */
    uint8_t top, base, fork, r2, limbs;           /* trunk top, the crown's lowest and the limbs' y; the crown's radius in half blocks; limbs (a bit a way: +x -x +z -z) */
    int8_t sx, sz, wind;                          /* the crown's shift (a gap's or the wind's way), the wind along x */
    uint32_t v;                                   /* its own dice */
} tree_t;
#define TREE_REACH 3                                /* blocks a tree's wood and leaves reach from its trunk */
bool tree_plan(int cx, int cz, tree_t *t);        /* a 6x6 cell's wild tree today, false none */
bool tree_col(const tree_t *t, int x, int z, uint8_t *c);
int  tree_at(int x, int z, tree_t *t);    /* the wild tree whose wood is in this column today: its stage, -1 none; *t its shape */   /* its wood and leaves in column (x, z) of c; true if it put wood there */
void gen_column(int x, int z, uint8_t *c);   /* a column as generated (cell codes: cell_id them), WH of them */
void world_spawn(float *x, float *y, float *z);
bool world_sky_face(int x, int y, int z, int fy);   /* a stone or ore face the open sky reaches: an air neighbour with sky above, within 3 of height fy */
int  world_spawn_coal(float px, float pz, float yaw);   /* no coal in the open within 24 of the start: one bare stone becomes ore (PLAN 19.8; edits made) */
extern bool spawn_no_wheat;                        /* (checks) no wild wheat by the start */
extern bool spawn_plain_only;                      /* (checks) the old start: no tree asked or planted, no ore placed */
extern bool spawn_tree_ok; extern int spawn_tree_x, spawn_tree_z;   /* (checks) the trunk the start faces, once world_spawn_plant has run */
float world_spawn_yaw(void);                       /* the way a new world's player faces: at a tree 2-6 blocks off (else +x) */
bool world_spawn_tree(int sx, float *yaw);         /* a grown tree stands 2-6 blocks from a start at sx (z = 0); *yaw the way to it (the search's test, for checks) */
int  world_spawn_plant(float px, float pz, float *yaw);   /* a land with no tree near its start gets a small one planted (block-diff edits); returns the edits, *yaw the way to it; call once the window holds the start */
extern int spawn_land;                             /* the zone a new world's start is looked for in (Z_PLAIN unless set before the search) */
extern bool spawn_unfrozen;                        /* and on ground that does not freeze */
int  world_spawn_x(void);                          /* where world_spawn puts a new world's start, along x (z = 0) */
bool world_spawn_step(int budget);                 /* the same search in pieces: up to budget height_at calls; true when the start is found (world_spawn_x then answers at once) */
extern bool world_progressive;             /* set by the playing hosts: world_arrive makes the window in rings over frames (a test's is whole at once) */
extern int16_t world_fog;                  /* arrival fog: its end in quarter blocks, 0 when none (render.c) */
void world_arrive(float px, float pz);     /* world_load, or (progressive) a small made square: the rest ring by ring by the load job, a batch a frame */
bool world_arriving(void);
bool world_load_active(void);              /* a load or arrival job still runs */
void world_load(float px, float pz);       /* fill the RAM window around a point */
void world_load_begin(float px, float pz); /* ... over the next frames (a job a batch of columns a frame); */
bool world_loading(void);                  /* ... true till the last is in: the window holds nothing to draw or read */
int  world_loading_done(void);             /* ... percent made */
void world_load_finish(void);              /* ... all the rest now (tests, a save) */
void world_regen(int x0, int z0, int x1, int z1);   /* the window's columns in a box made again (plants only change) */
void world_stream(float px, float pz);     /* keep it centred, one row per block walked */
extern uint32_t world_work;                 /* the streaming's cost so far, in thousands of instructions (render.c's frame governor takes the difference) */
bool world_light_busy(void);                /* this frame has already flooded light (a tile of it is 0.1-0.4 M insns): a periodic job waits a frame, so the two never meet */
bool world_streaming(void);                 /* a row is still being made (the work a frame is spread over) */
#ifdef LK_PROBE
void world_unmade(float px, float pz, int r, int *unpicked, int *picked);   /* (test only) columns near (px, pz) not made yet */
#endif
void world_relight_all(void);               /* (a check) every cell's light made again from the sources */
uint32_t world_cells_hash(void);            /* (a check) a hash of every cell with its light */
#if LK_FAR
/* The far view's grid (world.c): the ground's height and kind, one byte a FAR_S x FAR_S cell, no blocks (the same land noise gen_column uses). A byte is
   height << 3 | kind: height 0 an empty cell (not made yet), 1 water (sea level), 2..31 the ground's top block y - 19; kind FAR_GRASS... Read by the draw, written only by far_step (the update). */
enum { FAR_GRASS, FAR_SAND, FAR_SNOW, FAR_DRY, FAR_COLD, FAR_LUSH };
int  far_job_n(void);                       /* cells the far job has to make this frame (the governor counts them) */
extern uint32_t far_ver;                   /* changes whenever a cell does */
extern uint8_t gov_far;                    /* render.c: the governor draws the far view (1) or has dropped it */
extern uint8_t far_fog;                    /* render.c: where the fog is whole (blocks): LK_MAX_DIST with the far view off or filling, FAR_FOG on; it moves a block every 2 frames */
extern uint8_t far_g[FAR_N * (1 + LK_FAR2)];   /* (LK_FAR2: the second grid's cells after the first's) */
#if LK_FAR2
extern int far2_cx0, far2_cz0;             /* the second grid's first cell (cell = floor(block / FAR2_S)) */
int  far2_ready(void);                     /* it is whole (since it was last made from nothing) */
#endif
extern int far_cx0, far_cz0;               /* the grid's first cell (cell = floor(block / FAR_S)) */
extern int far_top;                        /* the highest ground top (y) in it (a ray above it and not falling sees nothing) */
void far_step(float px, float pz, int on);     /* (on: the governor draws the far view; off, it does nothing) */         /* the update: shift the ring to the player, make a few cells; a new world or a jump makes all of them */
int  far_ready(void);                      /* the grid is whole (since it was last made from nothing: a moving ring's new row does not undo it) */
int  far_empty(void);                      /* (test) cells not made yet */
void far_reset(void);                      /* forget the grid (a new world) */
static inline int far_slot(int cx, int cz) { int a = cx % FAR_C, b = cz % FAR_C; return (b < 0 ? b + FAR_C : b) * FAR_C + (a < 0 ? a + FAR_C : a); }
#else
int  far_job_n(void);                       /* (LK_FAR=0: world.c has a stub; the governor's budget still asks) */
#endif
void world_stream_flush(void);              /* the rows still being made, made now (a test, a save, a teleport) */
void world_job(void);                       /* make the columns the update picked (game_job: any core, while the frame draws; touches only the window's edge) */
void world_job_apply(void);                 /* the update's first step: finish them (made now if the host did not) */
int  world_ld_min(void);                    /* columns a frame the arrival's ring makes at least while it grows (0 when no arrival): the governor keeps room for them */
int  world_job_n(void);                     /* how many columns the job has to make this frame */
bool set_block(int x, int y, int z, int b);
bool set_wall_torch(int x, int y, int z, int wall);   /* a torch on the wall 1..4 (torch_wall) */
bool set_door(int x, int y, int z, int s);         /* both halves, lower at y; false: nothing changed */
void cell_clear(int x, int y, int z, bool keep_edit);   /* back to air, in the window or not; !keep_edit: its edit goes too */
void door_set_state(int x, int y, int z, int s);   /* a door's new state, both halves (y: either) */
void door_remove(int x, int y, int z);             /* both halves to air (y: either) */
bool edits_touched_ovf(int x, int z);      /* a plain change of the column is on the flash only (a big region): cover_column reads it as 'dug or built' */
edit_t *edit_find(int x, int y, int z);    /* the edit of a cell, 0 = none */
bool edits_region_loaded(int rx, int rz);   /* the table holds this region's changes (a far region is unloaded: the flash holds them; the checks read it) */
bool edits_dirty_any(void);                /* a change or a forgotten cell the flash lacks */
int  edits_unsaved(void);                  /* how many */
int edits_dirty_regions(int cap);          /* regions the flash lacks changes of, up to cap: the autosave starts that many seconds early */
bool edits_pressure(void);                 /* the buffer is half unsaved: save sooner */
int  edits_flush(int max);                 /* write up to max regions with unsaved changes (0: all): -1 refused, 1 more left, 0 none */
bool edits_bound(int slot);
void edits_bind(int slot);                 /* the table's regions on flash are this slot's (a new world: every change is written again) */
void edits_world(int slot);                /* a world just loaded from this slot */
bool edits_import(int slot, edit_t *t, int n);   /* an old save's log of n changes, written into the slot's regions */
extern uint32_t region_saves;              /* regions written since start */
extern bool edits_nostore;                 /* the flash refused the last region */
void edit_changed(const edit_t *e);        /* an edit was added or changed in place: the next save writes it */
bool edit_dirty(int i);                    /* changed since the last save */
extern uint32_t edits_changes;            /* counts edit_changed calls (never reset) */
void grow_tree(int x, int y, int z);
void world_tick(uint32_t frame);           /* crops, saplings and flowing water */
void water_flow(int x, int y, int z, float *fx, float *fz);   /* which way the water in a cell runs (unit, 0 = still) */
void world_grow_away(uint32_t days, int *crops, int *trees);   /* catch up after real days away */
int  world_away_years(uint32_t days);       /* real days away: the world years nature runs on meanwhile */
int  world_overgrow(int years, int *grass, int *moss);   /* those years on the player's works: grass over their soil, moss on their stone, young trees on an old field (returned) */
bool farm_wet(int x, int y, int z);           /* water within 4 blocks of a farmland (y its cell): wet farmland ripens a crop in 60 s, dry in 120 */
#define AWAY_YEAR_D 28                      /* real days away for a world year to pass (a month: Animal Crossing's weeds and roaches) */
#define AWAY_MAX    20                      /* world years at most for one return (a quarter of the ages' swing) */
void world_wild_wheat(float px, float pz, float yaw);   /* a new world: a short row of ripe wild wheat in sight of the start */
void world_lantern(float px, float pz, float yaw);      /* a new world at the turn of the year: a post with a light by the start */
int world_ripe_near(int x, int y, int z, int r, int *cx, int *cz);   /* ripe crops at height y within r: how many; the nearest one */
void world_crops_take(int *ripe);           /* crops that ripened since the last call (the dawn card); then zero */
void world_waiting(int *crops, int *saplings);   /* growing now: crops anywhere, saplings in the window */
size_t world_ram(void);
void world_load_cancel(void);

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

#endif /* LK_WORLD_H */
