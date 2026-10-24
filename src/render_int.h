/*
 * render_int.h - what render.c and render_tex.c share (included only by them).
 */
#ifndef LK_RENDER_INT_H
#define LK_RENDER_INT_H

extern uint16_t tex_n[NBLOCK - 1], tex_end;  /* colours in each palette; the pool used up to tex_end */
extern uint8_t  crackm[8][8];              /* crack stage at which a texel cracks, 1..5 */
enum { CM_CROP0, CM_SAPLING = CM_CROP0 + 3, CM_BLOOM, CM_FORM, CM_N = CM_FORM + PF_N };   /* the plants' cut-outs: crops, sapling, bloom, a flower block's wild forms (world.h plant_form) */
extern uint8_t  cutm[CM_N][8];             /* plants: bit u of row v set where the picture is solid */
extern const uint8_t cut_of[NBLOCK];       /* a plant block's cut-out (a flower's: CM_FORM + its form) */
extern const uint8_t form_face[PF_N];      /* a wild form's face ... */
extern const bool form_own[PF_N];          /* ... of its own flower block, or else the sapling's */
extern const uint8_t form_col0[PF_N];      /* ... and its first part's column there */
extern const uint8_t form_petal[PF_N];     /* the parts (bits) a flower block's own; the rest, leaves, FLOWER_W's */
extern uint16_t plant_po[PT_N - 1][2];     /* the leaves' palettes by tone (world.h PT_*): the sapling's, the herbs' */
extern int tex_used;                       /* the pool's end past the looks and the tones (tests) */
/* The palette a wild form's part is drawn from, and its tile (tb: the block drawn, in and out): a petal its own
   block's, a leaf the sapling's or FLOWER_W's in its tone. */
static inline int plant_pal(int pf, int part, int tone, int *tb)
{
    int k = form_own[pf];
    if (k && form_petal[pf] >> part & 1) return tex_off[*tb - 1];
    if (k) *tb = FLOWER_W;
    return tone ? plant_po[tone - 1][k] : tex_off[*tb - 1];
}
int form_px(int pf, uint32_t sh, int u, int v);   /* a wild form of shape sh (climate.c plant_shape) at texel u, v (up): its part, -1 see-through */
uint32_t form_typical(int pf);             /* a middling shape (tests; cutm's CM_FORM cut-outs are of it) */
#define LOOK_ROWS 11
extern uint16_t look_po[LOOK_ROWS][4];             /* the palettes of the blocks a column's look changes (LOOK_ROW), by their variant */
extern const int8_t look_row[NBLOCK];        /* 1 + a block's row in look_po, 0: one look everywhere */
/* Grown blocks: how each face reads its 16x16 tile (render.c's color, tex8), 0: a made block's own 8x8 face.
 * FREE: patches of half a block, each from its own place in the tile (no seam shows in a random material);
 * ROWS: the tile's rows run on across blocks (ripples), only shifted along them; BEDS: the same, a block's height
 * a bed's own window (a cliff's strata); BARK, BARKS: bark up the face, or along it (a log lying); RING: the log's end,
 * the block's own; SIDE: grass's side, the block's own height; UNDER: grass's underside, its soil rows. */
enum { G_FREE = 1, G_ROWS, G_BEDS, G_BARK, G_BARKS, G_RING, G_SIDE, G_UNDER };
extern const uint8_t grown[NBLOCK][4];
#define TILE_RINGS (LOG_X - 1)   /* lying logs read the standing log's tiles: their own two hold the log's ends and grass's sides */
#define TILE_GSIDE (LOG_Z - 1)
static inline int grown_tile(int b, int m) { return m == G_RING ? TILE_RINGS : m >= G_SIDE ? TILE_GSIDE : m >= G_BARK ? LOG - 1 : b - 1; }
#define GROWN_COOL(k) (((k) < 16 ? (k) : 32 - (k)) >> 2)   /* blue added to a grown side at light k: most at half light (4 of 31), little in the dark or the sun, so a dark place is not navy (never overflows: see color) */
extern const uint8_t grown_face[4];          /* a face's light, of 256 */
void tex_put(int blk, int row, int i, uint16_t c);   /* texel i of tile row (tex's first index), a colour of block blk's palette */
void grow_tiles(int season);               /* grow.c: every grown tile */
void grow_season(int season);              /* grow.c: the ones a season changes (grass, leaves) */
#ifdef LK_DEV
typedef struct { const char *name; int blk, row, max; const char *unit; void (*fn)(void); } grow_dev_t;   /* grow.c: a tile grown alone, a step at a time (hal_textures.c) */
extern const grow_dev_t grow_dev[];
void grow_dev_run(const grow_dev_t *g, int lim);
#endif
uint16_t leaf_gap_565(void);               /* grow.c: the colour of a leaf tile's gaps between leaves */
extern uint8_t leaf_gap;                   /* its texel value in the leaf tile (0xFF: none): the drawing sees through it */
void tex_init(void);                       /* render_tex.c: make every block's texture */

#endif /* LK_RENDER_INT_H */
