/*
 * render.c - the first-person view: one ray per LK_SCALE x LK_SCALE pixels,
 * marched through the ring of columns (16.16 fixed-point DDA, no x/z bounds
 * checks: the ring offsets wrap), adaptive subsampling (LK_ADAPT: grid corners
 * are traced; a cell whose four corners hit the same face is interpolated),
 * and an early out to the sky above the highest block (`top`).
 *
 * Light: a face takes the light of the air cell in front of it, the brighter
 * of torch light (stored in the cell) and skylight (open sky, next to open
 * sky, shade, inside: from the height map) scaled by the time of day. Torches, crops, saplings
 * and flowers are boxes smaller than a cell, tested only when a ray enters such
 * a cell; glass is seen through except for its frame.
 *
 * The eye is the player's, or the camera's or a photo's (photo.c), which
 * also puts the player in the picture as one more sprite. The camera's map view
 * is isometric: every ray goes the same way from its own point of the picture's
 * plane, and only the cells of a box are drawn (a piece of world cut out, its
 * cut sides lit by the sky). A ray starts where it enters the box.
 *
 * Mobs are camera-facing sprites drawn in the same pass: a pixel shows the
 * nearest mob whose rectangle covers it if the mob is nearer than the world
 * there (the ray parameter t is the camera-space depth, so no depth buffer).
 * The textures are made in render_tex.c.
 */
#include "lightkeep.h"
#include "render_int.h"
#include "cloudtex.h"

#ifdef LK_GOV_DEBUG
#include <stdio.h>
#endif
#include <math.h>

#ifdef LK_HOT_SRAM
/* light_at is a header inline, so each file that calls it out of line has a copy: this one, in SRAM, serves the view. */
static LK_HOT __attribute__((noinline)) int light_at_hot(int x, int y, int z) { return light_at(x, y, z); }
#define light_at light_at_hot
#endif


#define G   LK_ADAPT
#define LG2 (G == 1 ? 0 : G == 2 ? 1 : G == 4 ? 2 : 3)
#ifndef LK_COARSE                          /* corners every 2 G rays, a coarse cell of flat corners filled without more rays (rows(), coarse_row()); 0: the corners every G rays */
#define LK_COARSE (LK_ADAPT == 2)
#endif
#ifndef LK_FLAT_FAR
#define LK_FLAT_FAR 8                      /* a coarse cell is filled from its corners only up to this many blocks (camera depth) */
#endif
#ifndef LK_MIP_T
#define LK_MIP_T 8                         /* blocks: past this a texel is under a pixel, so color() reads the mean of a 2x2 of texels (a mip level without a table: RAM is full), not one of them (a far field sparkled in motion); 0 or less: off */
#endif
#ifndef LK_FAR_RICH
#define LK_FAR_RICH 1                      /* 1: the far view reads as land: a steep cell (a step of FAR_ROCK blocks or more to the cell the ray came from, or to a neighbour under a top) is rock, and a lush or grass cell may hold a tree's dark crown (a hash of the cell: no blocks stored); 0: one flat colour a kind */
#endif
#ifndef FAR_ROCK
#define FAR_ROCK 3
#endif
#ifndef LK_FINE_GOV
#define LK_FINE_GOV 1                      /* 1: the governor spends detail by region: the centre patch (LK_FINE) is drawn at resolution step LK_FINE_RES whatever the level, and the governor's levels coarsen the rest of the picture; a frame that does not fit with the patch drops it (gov_patch) before it takes the outer band to the coarsest level. 0: the patch is off at level 4 and over, as before */
#endif
#ifndef LK_FINE_RES
#define LK_FINE_RES 0                      /* the resolution step (the res of gov_tab) the patch's cells take under LK_FINE_GOV */
#endif
#ifndef LK_FINE_DIAG
#define LK_FINE_DIAG 1                     /* 1: fine_pass traces two of a ray's four pixels (top-left, bottom-right), the other two copy the one in their column: half the retrace */
#endif
#ifndef LK_FINE
#define LK_FINE 0                          /* the centre patch: its width in pixels (its height 3/4 of that), traced at one ray for each pixel over the grid's picture (fine_patch). 0: off; 32 is about a tenth of the screen's width, on while the governor has room */
#endif
#ifndef LK_FOVEA_PATCH
#define LK_FOVEA_PATCH 1                   /* 1: in the outer band of the screen (an ellipse past LK_FOVEA_R percent of the half-diagonal squared) a coarse cell is filled from its corners wherever the four hits are of alike depth, as the governor's level 5 does for the whole picture: the eye sees little at the edge (Guenter 2012) and the fill is the same colours each frame, so it does not flicker; the centre keeps today's rule. 0: off. Not water or a swaying plant (a sway marks few rectangles dirty: marches frame 727). Measured without the governor (prof.sh --flags -DLK_GOV=0): still +1%, walk -4%, turn -7%, tree -11% */
#endif
#ifndef LK_OUTER_CHEAP
#define LK_OUTER_CHEAP 1                  /* 1: a flat coarse cell in the outer band (LK_FOVEA_R) takes its colour once for each 2x2 rays, at their middle, as the governor's level 8 does (no cloud, mob or wall seam in the cell): the per-pixel texel, tint and light blend are the biggest cost of the band. 0: off */
#endif
static bool cell_outer[NCORES];            /* coarse_row's word to cell(): the cell being drawn is in the outer band (one a core: the cores draw at once) */
#ifndef LK_FOVEA_R
#define LK_FOVEA_R 30
#endif
#define CG  (2 * G)                        /* a coarse cell's rays */
#ifndef LK_EDGE2
#define LK_EDGE2 1                         /* in a cell of G rays that is not flat, a ray midway between two corners that share a key is not traced: the edge's value between them (cell()) */
#endif
#ifndef LK_EDGE4
#define LK_EDGE4 1                         /* the same for the rays midway along the edges of a coarse cell that splits (coarse_row()) */
#endif
#ifndef LK_GOV
#define LK_GOV 0                           /* 1: a frame governor (render_gov_step): when the cost the last whole frame's rays imply is over LK_GOV_BUDGET (which follows LK_MHZ) the picture goes down the levels of LK_GOV_MAX, lighting detail first (1 no ambient occlusion, 2 water without its mirror, 3 no look blend or cloud shadows, 4 far water opaque), then resolution (5 flat 4x4 at any distance, 6 coarse edges on leaves too, 7 water, leaves and plants flat, 8 a shadow's edge does not split a cell, 9-11 flat wherever four depths are alike), and back up when a finer level is predicted under the budget */
#endif
#ifndef LK_SEE_FAR
#define LK_SEE_FAR 8                       /* blocks: water farther than this is opaque at LT_SEE */
#endif
#ifndef LK_MHZ
#define LK_MHZ 250                         /* the chip's clock: the governor's budget follows it */
#endif
#ifndef LK_UPD_INSNS
#define LK_UPD_INSNS 130000                /* instructions a frame's sound takes on core 0 after the drawing (measured: 75 to 200 k), at 4.4 cycles each */
#endif
/* The budget, in instructions the drawing may take in a 30 fps frame (33.3 ms): the two cores give 2 x 33.3 ms x MHz cycles; core 0 spends
   the update's and the sound's cycles (x 4.4) first; the drawing runs at about 1.5 cycles an instruction (PICO.md). The update is what the host
   measured (svc_update_insns: 30 k when still, 0.3 M at a walk as rows stream in, 0.6 M in its spikes, 2 M at night with hunters about); the
   budget keeps the largest of the last 30 frames (peak held), so it does not move with every spike. At 250 MHz: 10.6 M with a still update, 6.2 M at a walk. */
#ifndef LK_JOB_COL
#ifdef LK_HOTEL
#define LK_JOB_COL 6000                    /* HOTEL: a column of its generator (flat floors, no terrain) takes 1-6 k in the job: pico-play hhall, 31 k insns of job a frame at 4 to 16 planned columns */
#else
#define LK_JOB_COL 75000                   /* instructions a streamed column takes in the job (gen_column; measured 40-75 k) */
#endif
#endif
#ifndef LK_LD_COL
#define LK_LD_COL 45000                    /* instructions a column of the arrival's ring takes in the job (measured 40-50 k) */
#endif
#ifndef LK_GOV_FRAME_US
#define LK_GOV_FRAME_US 33333              /* the frame the budget fills, us. The board host measures all the non-draw time (plan, SPI wait) and aims at 31 000: the model's error (0.55 M rms of the draw) and the frame's tail the budget does not count (the last strip leaving) need about 2 ms (board run 5: mean 31.8 ms, p99 37.7). Hosts that do not measure them keep the whole 33.3 ms */
#endif
#if LK_GOV
__attribute__((weak)) uint32_t svc_update_insns(void) { return 0; }
__attribute__((weak)) uint32_t svc_spi_wait_insns(void) { return 0; }   /* (the board has it: services.h) */
__attribute__((weak)) uint32_t svc_draw_insns(void) { return 0; }   /* (hosts that measure the draw have it: services.h) */
static uint32_t gov_upd;                   /* the update's instructions (the board's: with the plan), peak held, decaying over 30 frames */
static uint32_t gov_spi;                   /* the cores' idle time at the strip buffers (svc_spi_wait_insns, both cores), peak held the same way: 0 where the host does not measure it */
static uint32_t gov_budget(void)             /* (unsigned: an update of over 1.9 M instructions leaves no budget, 0, and the coarsest level; it must not wrap round to 4 G) */
{
    const uint32_t have = 2u * LK_GOV_FRAME_US * LK_MHZ, spent = 2u * (LK_UPD_INSNS + gov_upd) * 44u / 10u + gov_spi * 44u / 10u + ((uint32_t)world_job_n() * LK_JOB_COL + (uint32_t)far_job_n() * 60000u + (uint32_t)world_ld_min() * LK_LD_COL) * 44u / 10u;   /* (the job's columns run on the other core during the draw: their cycles count once) */
    return spent >= have ? 0u : (have - spent) * 10u / 15u;   /* (the update runs on core 0 while core 1 waits: its cycles count twice) */
}
#define LK_GOV_BUDGET gov_budget()
#endif
#ifndef LK_GOV_BASE
#define LK_GOV_BASE 4710000u               /* instructions of a frame that do not follow the rays (sky, fill, colouring, sprites): the fit over the 5 scenes */
#endif
#ifndef LK_GOV_MARGIN
#define LK_GOV_MARGIN 700000u              /* a finer level is tried only if it is predicted this far under the budget (the model is off by 0.55 M rms; a wrong try costs a few frames and is not repeated for 150) */
#endif
#define LK_GOV_MAX 13
#define GOV_FAR_WAIT 30                    /* frames (1 s) a dropped far view waits before it may come back */
#define GOV_FAR_SLACK 500000u              /* at the coarsest level the far view stays while the frame is under the budget by no more than this: nothing else is left to give, the model is off by 0.55 M, and the far view's own 0.1-0.3 M would not bring the frame under anyway (build/scenes: far view always on at level 13, walk 0 of 380 frames over 33.3 ms with the model at 6.1 M for a 5.9 M budget) */
#define GOV_FAR_OVER 20                    /* whole frames of that in a row (about a second) before the far view goes */
#define GOV_FAR_BACK 150000u               /* it comes back when the frame with it fits this far under the budget */
/* What the governor's light levels drop (gov_lt), apart from the resolution's (gov_res, GOV_LVL below). */
#define LT_AO    1                         /* ambient occlusion */
#define LT_CLOUD 2                         /* a cloud's shadow on the ground */
#define LT_MIX   4                         /* the blend of looks at a land's edge */
#define LT_WATER 8                         /* the water: its own column's palette (not the zones' mix), no mirror */
#define LT_SEE   16                        /* the water far off is opaque (no seeing the bottom) */
#if LK_GOV
static uint32_t gov_w[NCORES];             /* the cost of the rays this core traced since the last render_gov_step, in instructions (by what a ray hit) */
#if defined(LK_HOTEL) && !defined(GOV_W_SOLID)
#define GOV_W_SOLID 1300                   /* HOTEL: a ray ends on a wall a few blocks off, not 30, so it costs less than the outdoor fit says (pico-play hhall: a level 0 whole frame is 6.9 M insns, the outdoor weight predicts 13.5 M, and the governor sat at level 13). 650, 900, 1300 tried on the 6 hall scenes: hall levels 9.7, 9.7, 10.5 (12.4 before), frames over 33.3 ms 5 to 7 of 1140 (2 before); 1300 has the fewest and the lowest worst (34.6 ms) */
#elif !defined(GOV_W_SOLID)
#define GOV_W_SOLID 2019                   /* instructions a ray that hits a solid block costs, one that hits leaves, one that hits water: a fit (render_gov_step) */
#endif
#define GOV_W_LEAF  1823
#define GOV_W_WATER 2970
#define GOV_W_FAR_CELL 20
#define GOV_W_FAR_HIT 400
#define GOV_W_FAR   100                    /* instructions a ray that goes on into the far view costs (build/prof: far_trace 174 k a frame over about 420 rays; the far layer is on at level 0 only) */
static uint32_t gov_wf[NCORES];            /* the same sum for the far rays alone, kept out of gov_w so the coarser levels (far view off) are priced without it */
static uint16_t gov_farw8;                 /* (in units of 8 insns) what the far view added to a level 0 frame lately (a running mean), priced again when a finer level is judged */
#define GOV_LVL gov_res
#define GOV_LT(b) (gov_lt & (b))
#define GOV_RAM (sizeof gov_w + sizeof gov_wf + sizeof gov_far_t + sizeof gov_far_over + sizeof gov_farw8 + sizeof gov_hold + sizeof gov_whole + sizeof gov_seen + sizeof gov_at + sizeof gov_spi + sizeof gov_corr + sizeof gov_cm + sizeof gov_meas + sizeof gov_slack + sizeof gov_t + sizeof gov_lt + sizeof gov_res + sizeof gov_drawn)
#else
#define GOV_LVL 0
#define GOV_LT(b) 0
#define GOV_RAM 0
#endif
#ifndef LK_PERSP
#define LK_PERSP 1                         /* a coarse cell's texel by the plane's own perspective, not a straight line between the corners */
#endif

#if RW % LK_ADAPT || RH % LK_ADAPT || (LK_ADAPT & (LK_ADAPT - 1))
#error "LK_ADAPT must be a power of two dividing the ray grid"
#endif
#if LK_VIEW_W > SCREEN_W || LK_VIEW_H > SCREEN_H || LK_VIEW_W % LK_SCALE || LK_VIEW_H % LK_SCALE
#error "LK_VIEW_W/H must fit the screen and be multiples of LK_SCALE"
#endif

#define DEEP   RGB565(24, 52, 96)          /* fog colour under water (the water, deeper) */
#ifndef FAR_FOG
#define FAR_FOG 56                         /* blocks: the fog is whole here (the far view's edge) */
#endif
#ifndef LK_FOG_AERIAL
#define LK_FOG_AERIAL 1                    /* 1: the open day's haze closes late and fast (fog_ease), so the far land's relief shows; 0: the smoothstep everywhere */
#endif
#define FOG_START 30                       /* the air's fog begins here, in % of the view distance (the old straight ramp began at 50) */

uint8_t  tex[NBLOCK - 1][4][8][8];         /* [block - 1][face: x, top, bottom, z][v from the bottom][u]: an index into the block's palette */
uint16_t tex_pal[TEX_PAL];                 /* the blocks' palettes, each a run from tex_off (a block has 256 texels: 256 colours at most) */
uint16_t tex_off[NBLOCK - 1];

static const uint8_t lk[8] = {5, 7, 10, 13, 17, 21, 26, 32};   /* light level -> brightness / 32: even steps, no cliff at 0 */
/* Shade is blue, not grey: a pixel below full light adds a little blue after its scale (film's day-for-night,
 * the eye's own Purkinje shift), so night and shadow read as moonlit and the ground stays visible at night.
 * By brightness, every k from 0 to 31 (ambient occlusion, a grown face's light and a patch's blend give k between lk's
 * values: a table with lk's entries only added nothing there), straight between lk's steps; the lowest adds the least. Only where the
 * sky's light reaches (level 1 up): at level 0 nothing is added (dark_add), so a closed room or a cave at night is dark, not navy. The add never overflows a
 * channel: at most 31 k / 32 is there before it, and the add is under what is left. */
static const uint16_t moon_add[33] = {
    RGB565(0, 0, 0), RGB565(0, 1, 2), RGB565(0, 2, 5), RGB565(0, 2, 7), RGB565(0, 3, 10), RGB565(0, 4, 12), RGB565(0, 6, 19), RGB565(0, 8, 26),
    RGB565(0, 8, 25), RGB565(0, 8, 25), RGB565(0, 8, 24), RGB565(0, 8, 23), RGB565(0, 7, 21), RGB565(0, 7, 20), RGB565(0, 6, 18), RGB565(0, 6, 17),
    RGB565(0, 6, 16), RGB565(0, 5, 14), RGB565(0, 5, 13), RGB565(0, 4, 12), RGB565(0, 4, 11), RGB565(0, 4, 10), RGB565(0, 4, 10), RGB565(0, 3, 9),
    RGB565(0, 3, 9), RGB565(0, 2, 8), RGB565(0, 2, 8), RGB565(0, 2, 7), RGB565(0, 1, 5), RGB565(0, 1, 4), RGB565(0, 1, 3), RGB565(0, 0, 1),
};
/* Where a torch (placed or held) is the brighter light, the shade is warm instead: a flame's light is orange,
 * so a lit wall at night reads as firelit, not as a brighter moonlit one (Minecraft's block light against its sky
 * light). The same bound as moon_add: the add stays under what the scale leaves in each channel. */
static const uint16_t fire_add[33] = {
    RGB565(0, 0, 0), RGB565(2, 1, 0), RGB565(5, 2, 0), RGB565(7, 3, 0), RGB565(10, 4, 0), RGB565(12, 5, 0), RGB565(21, 8, 0), RGB565(30, 12, 0),
    RGB565(31, 13, 0), RGB565(33, 13, 0), RGB565(34, 14, 0), RGB565(33, 14, 0), RGB565(33, 13, 0), RGB565(32, 13, 0), RGB565(30, 12, 0), RGB565(29, 12, 0),
    RGB565(28, 11, 0), RGB565(26, 10, 0), RGB565(24, 10, 0), RGB565(23, 9, 0), RGB565(22, 8, 0), RGB565(20, 8, 0), RGB565(18, 7, 0), RGB565(17, 7, 0),
    RGB565(15, 6, 0), RGB565(14, 6, 0), RGB565(12, 5, 0), RGB565(10, 4, 0), RGB565(8, 3, 0), RGB565(6, 2, 0), RGB565(4, 2, 0), RGB565(2, 1, 0),
};
/* The low sun's beam (fire 3): the face that square faces the sun at dawn and dusk leans gold, while what the beam
 * does not reach keeps the sky's blue (the two lights of a clear low day, as a photograph sees: a golden sun side,
 * a cool blue side). Softer than fire's orange (the sun is yellow-gold, not flame) and gone at noon, where the
 * day's light is white again. The same bound as the others: under what the scale leaves in each channel. */
static const uint16_t sun_add[33] = {
    RGB565(0, 0, 0), RGB565(0, 0, 0), RGB565(1, 0, 0), RGB565(1, 1, 0), RGB565(2, 1, 0), RGB565(2, 1, 0), RGB565(3, 1, 0), RGB565(4, 1, 0),
    RGB565(5, 2, 0), RGB565(6, 2, 0), RGB565(7, 3, 0), RGB565(8, 3, 0), RGB565(9, 4, 0), RGB565(10, 4, 0), RGB565(11, 4, 0), RGB565(12, 5, 0),
    RGB565(13, 5, 0), RGB565(14, 6, 0), RGB565(14, 6, 0), RGB565(15, 6, 0), RGB565(16, 7, 0), RGB565(16, 7, 0), RGB565(16, 7, 0), RGB565(15, 7, 0),
    RGB565(14, 6, 0), RGB565(13, 6, 0), RGB565(12, 5, 0), RGB565(11, 4, 0), RGB565(9, 4, 0), RGB565(7, 3, 0), RGB565(5, 2, 0), RGB565(3, 1, 0),
};
static const uint16_t dark_add[33];          /* no light at all (level 0, no torch, no sky): no tint, the dark is the dark */
static const uint16_t *const tint_of[4] = {moon_add, fire_add, dark_add, sun_add};   /* by a sample's `fire`: 0 the sky's light, 1 a torch's, 2 none, 3 the low sun */
uint16_t hemi_nows[NCORES];             /* the shaded face's ambient (cam.hemi by its face), 0 off: tinted() sets it with tint_now */
const uint16_t *tint_nows[NCORES] = {[0 ... NCORES - 1] = moon_add};   /* the shade's add the next colour() uses: tinted() sets it by the sample's light */
#define hemi_now hemi_nows[CORE]                /* (a core's own: both cores colour rays at once) */
#define tint_now tint_nows[CORE]

/* Boxes inside a cell, in 1/16: x0, x1 (also z), y0, y1. Plants are drawn as
 * crossed pictures; their box is what the crosshair aims at. */
static const uint8_t sbox[NBLOCK][4] = {
    [TORCH] = {7, 9, 0, 10}, [CROP0] = {1, 15, 0, 5}, [CROP1] = {1, 15, 0, 9},
    [CROP2] = {1, 15, 0, 13}, [SAPLING] = {2, 14, 0, 16},
    [FLOWER_R] = {3, 13, 0, 13}, [FLOWER_Y] = {3, 13, 0, 13}, [FLOWER_B] = {3, 13, 0, 13}, [FLOWER_W] = {3, 13, 0, 13},
    [BLOOM] = {2, 14, 0, 15},
    [BED] = {0, 16, 0, 8}, [BED_NX] = {0, 16, 0, 8}, [BED_Z] = {0, 16, 0, 8}, [BED_NZ] = {0, 16, 0, 8},
};

/* Brightness k/32 in RGB565 without unpacking channels. */
uint16_t scale565(uint16_t c, int k)
{
    uint32_t a = (c | (uint32_t)c << 16) & 0x07E0F81Fu;
    a = (a * (uint32_t)k >> 5) & 0x07E0F81Fu;
    return (uint16_t)(a | a >> 16);
}

/* Blend toward colour s, f = 0..32. */
uint16_t blend565_(uint16_t c, uint16_t sc, int f);
static uint16_t blend565(uint16_t c, uint16_t sc, int f)
{
    uint32_t a = (c | (uint32_t)c << 16) & 0x07E0F81Fu;
    uint32_t s = (sc | (uint32_t)sc << 16) & 0x07E0F81Fu;
    uint32_t r = ((a * (uint32_t)(32 - f) + s * (uint32_t)f) >> 5) & 0x07E0F81Fu;
    return (uint16_t)(r | r >> 16);
}

/* ---------- ray march ---------- */

static int inv_fx(float a)
{
    if (a < 0) a = -a;
    return a > 1.0f / 256 ? (int)(65536.0f / a) : TCAP;
}

/* Ray against a box inside a cell, lo..hi on x, y, z (coords relative to the cell). */
static LK_HOT bool box_hit(const float lo[3], const float hi[3], float ox_, float oy, float oz_, float dx, float dy, float dz,
                    int *t, int *side)
{
    float o[3] = {ox_, oy, oz_}, d[3] = {dx, dy, dz};
    float tn = -1e30f, tf = 1e30f;
    int sd = 0;
    for (int a = 0; a < 3; a++) {
        if (d[a] == 0) {
            if (o[a] < lo[a] || o[a] > hi[a]) return false;
            continue;
        }
        float inv = 1.0f / d[a], t0 = (lo[a] - o[a]) * inv, t1 = (hi[a] - o[a]) * inv;
        if (t0 > t1) { float tmp = t0; t0 = t1; t1 = tmp; }
        if (t0 > tn) { tn = t0; sd = a; }
        if (t1 < tf) tf = t1;
    }
    if (tn > tf || tn < 0) return false;
    *t = (int)(tn * ONE);
    *side = sd;
    return true;
}

/* The small box of a cell: its sbox, or a door's slab. */
static bool sub_hit(int b, int x, int y, int z, float ox_, float oy, float oz_, float dx, float dy, float dz, int *t, int *side)
{
    if (b == DOOR) {
        float d[4];
        door_box(door_state(x, y, z), d);
        const float lo[3] = {d[0], 0, d[2]}, hi[3] = {d[1], 1, d[3]};
        return box_hit(lo, hi, ox_, oy, oz_, dx, dy, dz, t, side);
    }
    const uint8_t *s = sbox[b];
    const float lo[3] = {s[0] / 16.0f, s[2] / 16.0f, s[0] / 16.0f}, hi[3] = {s[1] / 16.0f, s[3] / 16.0f, s[1] / 16.0f};
    return box_hit(lo, hi, ox_, oy, oz_, dx, dy, dz, t, side);
}

/* A torch's small box: on the wall it stands against, higher up (torch_wall). */
static bool torch_hit(int x, int y, int z, float ex, float ey, float ez, float dx, float dy, float dz, int *t, int *side)
{
    static const float wx[5] = {0, 0.4375f, -0.4375f, 0, 0}, wz[5] = {0, 0, 0, 0.4375f, -0.4375f};
    float cx = ex - (float)x, cy = ey - (float)y, cz = ez - (float)z;
    int w = torch_wall(x, y, z);
    if (w > 0) { cx -= wx[w]; cz -= wz[w]; cy -= 0.1875f; }
    return sub_hit(TORCH, x, y, z, cx, cy, cz, dx, dy, dz, t, side);
}

/* A wild tree's branch (a LOG cell with a radius r, lightkeep.h): a pole of 2r/16 at the cell's middle with an arm
 * out to each face whose neighbour is wood too, as thin as the thinner of the two (a branch joins its trunk at its
 * own size; a fence's way, and the Dynamic Trees mod's), and a twig of half its width (2/16 at least) into each leaf
 * beside it (twig_hit goes on inside the leaf at the same width), so a branch runs into its leaves instead of ending cut under them. *ax: the axis of the part
 * hit, for its bark's grain. */
static bool branch_hit(int r, int x, int y, int z, float ox_, float oy, float oz_, float dx, float dy, float dz, int *t, int *side, int *ax)
{
    static const int8_t nb[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
    float w = (float)r * (1.0f / 16), lo[3], hi[3];
    int best = 1 << 30, bs = 0, ba = 1, arms = 0, tt, ss;
    for (int k = 0; k < 6; k++) {
        int nx = x + nb[k][0], ny = y + nb[k][1], nz = z + nb[k][2];
        if (ny < 0 || ny >= WH || !in_window(nx, nz)) continue;
        int c = vox_at(col_of(nx, nz), ny);
        if ((c & BM) != LOG && (c & BM) != LEAVES) continue;
        int nr = (c & BM) == LEAVES ? (r > 3 ? r >> 1 : 1) : c >> LSH, a = k >> 1;
        float wa = (float)(nr && nr < r ? nr : r) * (1.0f / 16);
        for (int i = 0; i < 3; i++) { lo[i] = 0.5f - wa; hi[i] = 0.5f + wa; }
        if (k & 1) hi[a] = 1; else lo[a] = 0;
        arms |= 1 << a;
        if (box_hit(lo, hi, ox_, oy, oz_, dx, dy, dz, &tt, &ss) && tt < best) { best = tt; bs = ss; ba = a; }
    }
    for (int i = 0; i < 3; i++) { lo[i] = 0.5f - w; hi[i] = 0.5f + w; }
    if (box_hit(lo, hi, ox_, oy, oz_, dx, dy, dz, &tt, &ss) && tt < best) { best = tt; bs = ss; ba = arms & 2 ? 1 : arms & 1 ? 0 : arms & 4 ? 2 : 1; }
    if (best == 1 << 30) return false;
    *t = best; *side = bs; *ax = ba;
    return true;
}

/* A leaf's face is open where its tile has a gap between leaves (grow.c leaf_gap): the ray goes on into the crown and
 * meets the leaves behind, a branch, or the sky through it, as a real crown is clumps of leaves and not a wall. The
 * texel as color() picks a grown tile's (G_FREE: each half block its own place in the tile, by the land's look);
 * p: the hit in the world. (Seeing through the cracks between touching leaves too was tried: a crown read as a
 * checkerboard.) */
/* A ripe apple on a leaf's face (items.c leaf_apple says which leaves hold one): a round of 20 texels (5 across) of the face's 16x16
 * at a spot of the block's own, by the world texel (U, V) as leaf_hole and color() read it. 0 not on it, 1 the apple,
 * 2 its shine, 3 its stalk. */
static inline int apple_px(int U, int V)
{
    uint32_t hh = (uint32_t)(U >> 4) * 0x9E3779B1u ^ (uint32_t)(V >> 4) * 0x85EBCA77u;
    hh ^= hh >> 13;
    int du = (U & 15) - 5 - (int)(hh >> 3 & 3) * 2, dv = (V & 15) - 4 - (int)(hh >> 5 & 3) * 2, a = 2 * du + 1, b = 2 * dv + 1;
    if (a * a + b * b <= 26) return du == -1 && dv == 1 ? 2 : 1;
    return du == 0 && dv == 3 ? 3 : 0;
}

static inline bool leaf_hole(int x, int y, int z, int side, float px, float py, float pz)
{
    int pt = col_look(x, z) & 3;
    int U = ffloor((side == 0 ? pz : px) * 16.0f), V = ffloor((side == 1 ? pz : py) * 16.0f), U0 = U, V0 = V;
    uint32_t h = (uint32_t)((U >> 3) + pt * 977) * 0x9E3779B1u ^ (uint32_t)(V >> 3) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    U += (int)h; V += (int)(h >> 4);
    int t = tex[LEAVES - 1][0][0][((V & 15) << 4) + (U & 15)];
    return t == leaf_gap && !(apple_px(U0, V0) && leaf_apple(x, y, z));   /* (an apple fills its gap) */
}

/* Inside a leaf beside a tree's wood (a whole trunk or a branch): a twig from that face to the leaf's middle, seen
 * through the leaf's gaps, as wide as the branch's own twig (branch_hit) that meets it at the face. */
static bool twig_hit(int x, int y, int z, float ox_, float oy, float oz_, float dx, float dy, float dz, int *t, int *side, int *ax)
{
    static const int8_t nb[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
    float lo[3], hi[3];
    int best = 1 << 30, bs = 0, ba = 1, tt, ss;
    for (int k = 0; k < 6; k++) {
        int nx = x + nb[k][0], ny = y + nb[k][1], nz = z + nb[k][2];
        if (ny < 0 || ny >= WH || !in_window(nx, nz)) continue;
        int c = vox_at(col_of(nx, nz), ny), r = c >> LSH, a = k >> 1;
        if ((c & BM) != LOG) continue;
        float w = (float)(r > 3 ? r >> 1 : 1) * (1.0f / 16);
        for (int i = 0; i < 3; i++) { lo[i] = 0.5f - w; hi[i] = 0.5f + w; }
        if (k & 1) hi[a] = 1; else lo[a] = 0;
        if (box_hit(lo, hi, ox_, oy, oz_, dx, dy, dz, &tt, &ss) && tt < best) { best = tt; bs = ss; ba = a; }
    }
    if (best == 1 << 30) return false;
    *t = best; *side = bs; *ax = ba;
    return true;
}

/* A plant cell's form and shape (world.h plant_form, climate.c plant_shape: what the place makes of the plant) are worked out
   from the ground it stands on, a few hundred instructions, and a ray of the view asks for them at each plant cell it crosses,
   its neighbours' rays at the same cells; so the last few are kept (per core, direct-mapped by the cell; forgotten at each
   frame, or whenever the world changes: pc_sync). Keyed by the cell's place in the ring, so only for cells in the window. */
#define PC_N 8
typedef struct { uint32_t k, v; } pcell_t;                 /* k: the cell's ring index + 1 (0: empty); v: the shape, the form over it */
pcell_t pcells[NCORES][PC_N];
#define AO_N 32                                            /* ambient occlusion's corners of a face: key = the air cell in front and the face's axis, + 1 (24 bits), the four corners 0..3 (8 bits); same flush as the plants' */
uint32_t aomemo[NCORES][AO_N];
uint32_t pc_gens[NCORES];
static void pc_sync(uint32_t gen)
{
    if (pc_gens[CORE] != gen) { pc_gens[CORE] = gen; memset(pcells[CORE], 0, sizeof pcells[CORE]); memset(aomemo[CORE], 0, sizeof aomemo[CORE]); }
}
/* The form of the flower block at (x, y, z) and, unless it is a mushroom (drawn from a picture), its shape. */
static inline void plant_cell(int b, int x, int y, int z, int *pf, uint32_t *sh)
{
    if (!in_window(x, z) || (unsigned)y >= WH) { *pf = plant_form(b, x, y, z); *sh = *pf == PF_MUSH ? 0 : plant_shape(*pf, x, y, z); return; }
    pcell_t *e = &pcells[CORE][(x + z * 3 + y * 5) & (PC_N - 1)];
    uint32_t k = (uint32_t)(col_of(x, z) * WH + y) + 1;
    if (e->k != k) {
        int f = plant_form(b, x, y, z);
        e->k = k; e->v = (f == PF_MUSH ? 0 : plant_shape(f, x, y, z)) | (uint32_t)f << 24;
    }
    *pf = (int)(e->v >> 24); *sh = e->v & 0xFFFFFFu;
}

/* Ray against a plant's two crossed pictures (the cell's diagonals), skipping
 * their see-through texels (m: the picture's mask; none: a wild form pf of shape sh, drawn by form_px). */
static bool cross_hit(const uint8_t *m, int pf, uint32_t sh, float ox_, float oy, float oz_, float dx, float dy, float dz, int *t)
{
    float best = 1e30f;
    for (int p = 0; p < 2; p++) {
        float den = p ? dx + dz : dx - dz;
        if (den == 0) continue;
        float tt = p ? (1 - ox_ - oz_) / den : (oz_ - ox_) / den;
        if (tt < 0 || tt >= best) continue;
        float x = ox_ + dx * tt, y = oy + dy * tt;
        if (x < 0 || x >= 1 || y < 0 || y >= 1) continue;
        if (m ? (m[(int)(y * 8)] >> (int)(x * 8)) & 1 : form_px(pf, sh, (int)(x * 8), (int)(y * 8)) >= 0) best = tt;
    }
    if (best == 1e30f) return false;
    *t = (int)(best * ONE);
    return true;
}

/* Drawing sees through a door's window: a hit on a big face of an upper half, in the panes
 * (texels 2..5 both ways, as its texture). cx, cy, cz: the hit, relative to the cell. */
static bool door_window(int x, int y, int z, int side, float cx, float cy, float cz)
{
    if (side == 1 || get(x, y - 1, z) != DOOR) return false;
    int u = (int)((side == 0 ? cz : cx) * 8), v = (int)(cy * 8);   /* a thin edge's u is 0..1 or 6..7: never a pane */
    return u >= 2 && u <= 5 && v >= 2 && v <= 5;
}

/* The walk through empty cells, one copy per sign of the ray's x, y, z, so the
 * steps and the ring's wrap are constants and the loop state fits the registers
 * (the Cortex-M33 has 13). It stops at a cell holding something (returns its
 * code | side << 8, its depth in w->t) or at the end of the ray (-1). The cell's
 * x and z are not tracked: march gets them back from how far tmx and tmz moved. */
typedef struct { int tmx, tmy, tmz, tdx, tdy, tdz, xp, zp, iy, t; } walk_t;

static inline __attribute__((always_inline)) int walk_body(walk_t *w, int maxd, int ylim, const int SX, const int SY, const int SZ)
{
    int tmx = w->tmx, tmy = w->tmy, tmz = w->tmz, xp = w->xp, zp = w->zp, iy = w->iy;
    const int tdx = w->tdx, tdy = w->tdy, tdz = w->tdz;
    const uint8_t *pc = vox + xp + zp;                       /* the column (its dense rows, y < DL: the caller never starts a walk at DL or over, and the walk ends at DL with -6) */
    int t, side, c;
    for (;;) {
        if (tmx < tmy && tmx < tmz) {
            t = tmx; tmx += tdx;
            if (t > maxd) { c = -3; break; }
            xp += SX * XS; pc += SX * XS;
            if (SX > 0 ? xp >= WIN * XS : xp < 0) { xp -= SX * WIN * XS; pc -= SX * WIN * XS; }   /* the ring's seam: the window goes on (march ends a ray at the window's edge, which is somewhere else) */
            c = pc[iy];                                      /* y = 0 is bedrock: never below */
            if (c & BM) { side = 0; break; }
        } else if (tmy < tmz) {
            t = tmy; tmy += tdy; iy += SY;
            if (SY > 0 && iy >= ylim) { c = -2; break; }
            if (t > maxd) { c = -4; break; }
            c = pc[iy];
            if (c & BM) { side = 1; break; }
        } else {
            t = tmz; tmz += tdz;
            if (t > maxd) { c = -5; break; }
            zp += SZ * ZS; pc += SZ * ZS;
            if (SZ > 0 ? zp >= WIN * ZS : zp < 0) { zp -= SZ * WIN * ZS; pc -= SZ * WIN * ZS; }
            c = pc[iy];
            if (c & BM) { side = 2; break; }
        }
    }
    w->tmx = tmx; w->tmy = tmy; w->tmz = tmz; w->xp = xp; w->zp = zp; w->iy = iy; w->t = t;
    return c < 0 ? c : c | side << 8;
}

#define WALK(n, X, Y, Z) static LK_HOT __attribute__((noinline)) int walk_##n(walk_t *w, int maxd, int ylim) { return walk_body(w, maxd, ylim, X, Y, Z); }
WALK(0, 1, 1, 1) WALK(1, -1, 1, 1) WALK(2, 1, -1, 1) WALK(3, -1, -1, 1)
WALK(4, 1, 1, -1) WALK(5, -1, 1, -1) WALK(6, 1, -1, -1) WALK(7, -1, -1, -1)
static int (*const walks[8])(walk_t *, int, int) = {walk_0, walk_1, walk_2, walk_3, walk_4, walk_5, walk_6, walk_7};

/* The same walk at the rows DL and over (PLAN 19.9), where a column's cells are in a slab (or the shared empty one): one copy, a cell read by vox_rd.
 * It is entered where a ray starts at DL or over, or climbs to DL with the world taller than that (top > DL: the fast walk ends at DL with -2 there
 * and `first` asks for that cell to be read first), and it ends like the fast one, and with -6 when the ray comes down below DL (the cell it
 * stepped into is read; the fast walk goes on from there). The cost is only paid by rays that reach the rows over DL: a land of 63 or less never does. */
static __attribute__((noinline)) int walk_hi(walk_t *w, int maxd, int ylim, const int SX, const int SY, const int SZ, bool first)
{
    int tmx = w->tmx, tmy = w->tmy, tmz = w->tmz, xp = w->xp, zp = w->zp, iy = w->iy;
    const int tdx = w->tdx, tdy = w->tdy, tdz = w->tdz;
    int col = (zp / ZS) * WIN + xp / XS;
    int t = w->t, side = 1, c;
    if (first && ((c = *vox_rd(col, iy)) & BM)) goto out;
    for (;;) {
        if (tmx < tmy && tmx < tmz) {
            t = tmx; tmx += tdx;
            if (t > maxd) { c = -3; break; }
            xp += SX * XS;
            if (SX > 0 ? xp >= WIN * XS : xp < 0) xp -= SX * WIN * XS;
            col += SX; if (SX > 0 ? xp == 0 : xp == (WIN - 1) * XS) col -= SX * WIN;
            c = *vox_rd(col, iy);
            if (c & BM) { side = 0; break; }
        } else if (tmy < tmz) {
            t = tmy; tmy += tdy; iy += SY;
            if (SY > 0 && iy >= ylim) { c = -2; break; }
            if (t > maxd) { c = -4; break; }
            c = *vox_rd(col, iy);
            if (c & BM) { side = 1; break; }
            if (SY < 0 && iy < DL) { c = -6; break; }
        } else {
            t = tmz; tmz += tdz;
            if (t > maxd) { c = -5; break; }
            zp += SZ * ZS;
            if (SZ > 0 ? zp >= WIN * ZS : zp < 0) zp -= SZ * WIN * ZS;
            col += SZ * WIN; if (SZ > 0 ? zp == 0 : zp == (WIN - 1) * ZS) col -= SZ * WIN * WIN;
            c = *vox_rd(col, iy);
            if (c & BM) { side = 2; break; }
        }
    }
out:
    w->tmx = tmx; w->tmy = tmy; w->tmz = tmz; w->xp = xp; w->zp = zp; w->iy = iy; w->t = t;
    return c < 0 ? c : c | side << 8;
}

/* Cells of type `skip` are passed through (WATER when picking or under water).
 * With see_glass (drawing), rays pass through glass except its frame (1/8 of a
 * block) and plants are crossed pictures; picking aims at their boxes. */
/* Rock (or earth) over the cell at height y? A tree's leaves and trunk are not a roof: under a canopy the air is the day's. */
static inline int day_w(int x, int y, int z)           /* how much of the day's light reaches an air cell, 0..32 (the sky's own, never a torch's) */
{
    if (y < 0 || y >= WH || !in_window(x, z) || sky_S <= 0) return 32;
    int s = sky_at(x, y, z), l = s > SKY_R ? 0 : sky_S - s;
    return l <= 0 ? 0 : l >= sky_S ? 32 : l * 32 / sky_S;
}

static inline bool rock_over(int x, int z, int y)
{
    int g = colh_at(x, z);
    if (g <= y) return false;
    int top = get(x, g - 1, z);
    return top != LEAVES && top != LOG && top != LOG_X && top != LOG_Z;
}

static inline bool roofed(int x, int z, int y)         /* in a cave: rock within 6 blocks over the cell and a floor within 8 under it (not under an island or a far ridge, open air below) */
{
    if (!rock_over(x, z, y)) return false;
    int top = colh_at(x, z) < y + 6 ? colh_at(x, z) : y + 6, roof = 0;
    for (int c = y + 1; c < top && !roof; c++) roof = (bflag[get(x, c, z) & BM] & F_OPAQUE) != 0;
    if (!roof) return false;
    for (int c = y - 1; c >= 0 && c >= y - 8; c--) if (bflag[get(x, c, z) & BM] & F_OPAQUE) return true;
    return false;
}

/* A pane of glass at the ray's cell: whether the ray stops on it (its frame, the aimed pane's outline) or goes on through. */
static __attribute__((noinline)) bool glass_pane(int ix, int iy, int iz, int side, int t, float ex, float ey, float ez, float dx, float dy, float dz, int sx, int sy, int sz)
{
        float tf = (float)t * (1.0f / ONE), a, c2;     /* where the ray enters, in the face */
        if (side == 0) { a = ey + dy * tf - (float)iy; c2 = ez + dz * tf - (float)iz; }
        else if (side == 1) { a = ex + dx * tf - (float)ix; c2 = ez + dz * tf - (float)iz; }
        else { a = ex + dx * tf - (float)ix; c2 = ey + dy * tf - (float)iy; }
        /* the aimed pane keeps a thin outline on its edges even where it joins its neighbours */
        const float ol = 1.0f / 16;                  /* as the outline of any aimed block */
        if (ix == tgt_x && iy == tgt_y && iz == tgt_z &&
            (a < ol || a > 1 - ol || c2 < ol || c2 > 1 - ol)) return true;
        /* panes join: no frame where the next cell along that edge is glass too */
        int d[3] = {side == 0, side == 1, side == 2}, s3[3] = {sx, sy, sz};
        int ax = side == 0 ? 1 : 0, bx = side == 2 ? 1 : 2;     /* axes of a and c2 */
        if (get(ix - d[0] * s3[0], iy - d[1] * s3[1], iz - d[2] * s3[2]) == GLASS) return false;
        bool fa = a <= 0.125f || a >= 0.875f, fb = c2 <= 0.125f || c2 >= 0.875f;
        if (fa) {
            int o[3] = {0, 0, 0}; o[ax] = a < 0.5f ? -1 : 1;
            fa = get(ix + o[0], iy + o[1], iz + o[2]) != GLASS;
        }
        if (fb) {
            int o[3] = {0, 0, 0}; o[bx] = c2 < 0.5f ? -1 : 1;
            fb = get(ix + o[0], iy + o[1], iz + o[2]) != GLASS;
        }
        if (!fa && !fb) {                            /* inner corner: filled unless the diagonal is glass */
            if ((a > 0.125f && a < 0.875f) || (c2 > 0.125f && c2 < 0.875f)) return false;
            int o[3] = {0, 0, 0}; o[ax] = a < 0.5f ? -1 : 1; o[bx] = c2 < 0.5f ? -1 : 1;
            if (get(ix + o[0], iy + o[1], iz + o[2]) == GLASS) return false;
        }
    return true;
}

#define VISCTX(n) ((void)0)
#define VISHOOK(k, x, y, z, s, b) ((void)0)
#define VISFACE(s) 0
#ifdef LK_PROBE
uint32_t render_edge_ends, render_stray_ends;
int render_nofar;                                   /* (test only: no far view whatever the fog says, as the build before this fix looked when it dropped it) */
int render_cave_old;                                /* (test only: a far ray that starts under rock is lit as the far ground, as before the cave's dark; render_far_cave_lit counts the far ground hits from under rock) */
uint32_t render_far_cave_lit;
#endif
static inline LK_HOT void march(float ex, float ey, float ez, float dx, float dy, float dz, int maxd,
                         int skip, bool see_glass, hit_t *h)
{
    int ix = ffloor(ex), iy = ffloor(ey), iz = ffloor(ez);
    int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1, sz = dz < 0 ? -1 : 1;
    int tdx = inv_fx(dx), tdy = inv_fx(dy), tdz = inv_fx(dz);
    int tmx = (int)((dx < 0 ? ex - (float)ix : (float)ix + 1 - ex) * (float)tdx);
    int tmy = (int)((dy < 0 ? ey - (float)iy : (float)iy + 1 - ey) * (float)tdy);
    int tmz = (int)((dz < 0 ? ez - (float)iz : (float)iz + 1 - ez) * (float)tdz);
    int xp = slot_x(ix) * XS, zp = slot_z(iz) * ZS;          /* ring offsets of the cell */
    int ylim = sy > 0 ? top : 1 << 30;                       /* going up past the top: sky */
    const int ylim_d = sy > 0 && ylim > DL ? DL : ylim;      /* the fast walk goes up to DL (then walk_hi, if the world is taller) */
    int t, side, n = 0;
    const int ix0 = ix, iz0 = iz, tmx0 = tmx, tmy0 = tmy, tmz0 = tmz;
    walk_t w = {tmx, tmy, tmz, tdx, tdy, tdz, xp, zp, iy, 0};
    int (*walk)(walk_t *, int, int) = walks[(sx < 0) | (sy < 0) << 1 | (sz < 0) << 2];

    /* The ray ends where it would leave the made window (past a corner ray's reach, 20 blocks of depth are up to 24 of walk): as at the view distance,
       not as a wrap onto the far side, which is not the next block (the ring's seam is anywhere in the view). win_cut: the rows still being made at each side. */
    int maxw = maxd;
    {
        int nx = sx > 0 ? ox + WIN - 1 - win_cut[1] - ix : ix - ox - win_cut[0], nz = sz > 0 ? oz + WIN - 1 - win_cut[3] - iz : iz - oz - win_cut[2];
        long long lx = (long long)tmx + (long long)(nx < 0 ? 0 : nx) * tdx - 1, lz = (long long)tmz + (long long)(nz < 0 ? 0 : nz) * tdz - 1;   /* (the last t a step may be taken at) */
        if (lx < maxw) maxw = (int)lx;
        if (lz < maxw) maxw = (int)lz;
    }
    h->b = AIR; h->t = TCAP;                                 /* (a miss: TCAP is the sky; TCAP - 1, the dark fog of a ray that ran out of distance under rock, less than that: the daylight there, 0 to 32) */
    if ((unsigned)iy < WH && (vox_at((zp + xp) >> DLS, iy) & BM) == DCODE) {   /* standing in a doorway: its door is in the eye's own cell */
        int st, ss;
        float cx = ex - (float)ix, cy = ey - (float)iy, cz = ez - (float)iz, tf;
        if (sub_hit(DOOR, ix, iy, iz, cx, cy, cz, dx, dy, dz, &st, &ss) && st <= maxd &&
            !(see_glass && (tf = (float)st * (1.0f / ONE), door_window(ix, iy, iz, ss, cx + dx * tf, cy + dy * tf, cz + dz * tf)))) {
            h->b = DOOR; h->x = ix; h->y = iy; h->z = iz; h->side = ss; h->t = st;
            goto done;
        }
    }
    if ((unsigned)iy < WH && (vox_at((zp + xp) >> DLS, iy) & BM) == TORCH) {   /* standing beside a torch in its cell: the walk never tests that cell */
        int st, ss;
        if (torch_hit(ix, iy, iz, ex, ey, ez, dx, dy, dz, &st, &ss) && st <= maxd) {
            h->b = TORCH; h->x = ix; h->y = iy; h->z = iz; h->side = ss; h->t = st;
            goto done;
        }
    }
    for (;;) {
        int r;
        for (;;) {
            if (w.iy >= DL) r = walk_hi(&w, maxw, ylim, sx, sy, sz, false);
            else {
                r = walk(&w, maxw, ylim_d);
                if (r == -2 && w.iy == DL && ylim > DL) r = walk_hi(&w, maxw, ylim, sx, sy, sz, true);
            }
            if (r != -6) break;
        }
        if (r < 0) {
#ifdef LK_PROBE
            if (r <= -3 && w.t <= maxd) {                    /* (the view distance not reached: the ray must be at the made window's edge, not at the ring's seam) */
                int px = ix0 + sx * ((w.tmx - tmx0) / tdx - (r == -3)), pz = iz0 + sz * ((w.tmz - tmz0) / tdz - (r == -5));
                int bx = sx > 0 ? ox + WIN - 1 - win_cut[1] : ox + win_cut[0], bz = sz > 0 ? oz + WIN - 1 - win_cut[3] : oz + win_cut[2];
                render_edge_ends++;
                if (px != bx && pz != bz && (unsigned)(px - ox) < WIN && (unsigned)(pz - oz) < WIN) render_stray_ends++;
            }
#endif
            if (r <= -3) {                                   /* out of distance: with rock overhead at the ray's end (a cave seen from out or in) it is fog, not the sky */
                int ex2 = ix0 + sx * ((w.tmx - tmx0) / tdx - (r == -3)), ez2 = iz0 + sz * ((w.tmz - tmz0) / tdz - (r == -5));   /* (the step that ran out was counted, not taken) */
                if (!in_window(ex2, ez2)) { if (mood.cave >= 16) h->t = TCAP - 1; }   /* (a whole cave's dark only: beside a tree or a hill mood.cave is a few of 16, and the far end of the world is the sky, not black) */
                else {
                    int ey2 = w.iy - (r == -4 ? sy : 0);
                    if (roofed(ex2, ez2, ey2)) h->t = TCAP - 1 - day_w(ex2, ey2, ez2);
                    else if (mood.cave >= 16) h->t = TCAP - 1;   /* (a whole cave: the dark, never the sky. A tall cavern's far end has no rock within 6 blocks over it and was the sky: a blue patch in the dark that is dark when walked to) */   /* fog, not sky: dark where no daylight reaches, the day's haze where it does (an arch's far end) */
                }
            }
            break;
        }
        int c = r & 0xFF, b = c & BM;
        side = r >> 8; t = w.t; iy = w.iy;
        ix = ix0 + sx * ((w.tmx - tmx0) / tdx); iz = iz0 + sz * ((w.tmz - tmz0) / tdz);   /* steps taken on x, z */
        if (b != skip) {
            VISHOOK(0, ix, iy, iz, VISFACE(side), b);
            if (b == DCODE) b = DOOR; else if (b == COBBLE) b = BLOOM;   /* the door's and the swapped code's ids (lightkeep.h) */
            int f = bflag[b];                                /* paged codes: plain solid blocks */
            int bed;
            if (b == LEAVES && see_glass) {
                float tf = (float)t * (1.0f / ONE);
                if (leaf_hole(ix, iy, iz, side, ex + dx * tf, ey + dy * tf, ez + dz * tf)) {   /* through a gap: a twig inside, or on */
                    int ax;
                    if (!twig_hit(ix, iy, iz, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t, &side, &ax)) continue;
                    c = cell_of(ax == 1 ? LOG : ax ? LOG_Z : LOG_X);
                }
            }
            if (b == LOG && c >> LSH) {                     /* a branch: a pole and its arms */
                int ax;
                if (!branch_hit(c >> LSH, ix, iy, iz, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t, &side, &ax)) continue;
                if (see_glass && ax != 1) c = cell_of(ax ? LOG_Z : LOG_X);   /* drawn with a lying log's grain along it */
            } else if (b == BEDPAGE && is_bed(bed = cell_id(c))) {  /* paged, so a full cell to the map: its box is half high */
                if (!sub_hit(bed, ix, iy, iz, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t, &side)) continue;
            } else if ((f & F_CROSS) && see_glass) {
                int pf = -1;
                uint32_t sh = 0;
                if (b >= FLOWER_R && b <= FLOWER_W) plant_cell(b, ix, iy, iz, &pf, &sh);   /* a wild form: drawn from its place */
                const uint8_t *m = pf < 0 ? cutm[cut_of[b]] : pf == PF_MUSH ? cutm[CM_FORM + PF_MUSH] : NULL;
                if (!cross_hit(m, pf, sh, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t)) continue;
                side = 3;
            } else if (f & F_SUB) {
                int st, ss;
                bool hit = b == TORCH ? torch_hit(ix, iy, iz, ex, ey, ez, dx, dy, dz, &st, &ss)
                                      : sub_hit(b, ix, iy, iz, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &st, &ss);
                if (!hit) continue;
                if (b == DOOR && see_glass) {                /* through its window */
                    float tf = (float)st * (1.0f / ONE);
                    if (door_window(ix, iy, iz, ss, ex + dx * tf - (float)ix, ey + dy * tf - (float)iy, ez + dz * tf - (float)iz)) continue;
                }
                t = st; side = ss;
            } else if ((f & F_GLASS) && see_glass) {
                if (!glass_pane(ix, iy, iz, side, t, ex, ey, ez, dx, dy, dz, sx, sy, sz)) continue;
            }
            h->b = cell_id(c); h->x = ix; h->y = iy; h->z = iz; h->side = side; h->t = t;
            VISHOOK(1, ix, iy, iz, VISFACE(side), h->b);
            break;
        }
    }
    n = (w.tmx - tmx0) / tdx + (w.tmy - tmy0) / tdy + (w.tmz - tmz0) / tdz;
done:
    g_gfx.steps += (uint32_t)n;
}

/* The block under the crosshair, skipping water. */
void pick(float reach, hit_t *h)
{
    float cp = fcos(P.pitch);
    march(P.x, P.y + 1.6f + P.bob_y, P.z, fcos(P.yaw) * cp, fsin(P.pitch), fsin(P.yaw) * cp, (int)(reach * ONE), WATER, false, h);
}

void pick_wet(float reach, hit_t *h)
{
    float cp = fcos(P.pitch);
    march(P.x, P.y + 1.6f + P.bob_y, P.z, fcos(P.yaw) * cp, fsin(P.pitch), fsin(P.yaw) * cp, (int)(reach * ONE), -1, false, h);
}

/* How far a ray goes before a block (water does not count), up to maxd. */
float ray_free(float x, float y, float z, float dx, float dy, float dz, float maxd)
{
    hit_t h;
    march(x, y, z, dx, dy, dz, (int)(maxd * ONE), WATER, false, &h);
    return h.b ? (float)h.t / ONE : maxd;
}

/* ---------- camera and sprites ---------- */

typedef struct { int key, u, v, t; uint16_t po, under; uint8_t b, face, k, tg, wa, wd, wk, wu, cov, fire; } samp_t;   /* (32 bytes: the row buffers hold 2 x 81 x NCORES of them; po < 2^15, k <= 32) */   /* po: its palette (the land's look) */   /* wa < 32: water over `under`; a dry sample's top byte is the fog's scatter tint (the ray's nearness to the sun) */

struct {
    float ex, ey, ez, fx, fy, fz, rx, rz, ux, uy, uz, th, tv, bx, bz;
    int skip;
    uint16_t hemi[4];                       /* the ambient a shaded face takes by its way (face 0..3: a side, up, down, a side): the sky's blue above, the ground's warm bounce below (day only) */
    uint16_t sky, fogc, fogu, fogs, sunc;   /* fogc: the view's (a cave's dark when in one); fogu: the dark where rock covers and no daylight reaches; fogs: the scatter's golden fog (the ray toward the sun); sunc: the sun's glare for the water's streak */
    float fog_mul, fog_sub;
    int fog_t0;                            /* depth where the fog starts */
    int fog_soft;                          /* 16: open air, the haze's aerial curve (fog_ease); less as a cave takes over (mood.cave), 0 under water and on the map */
    bool far;                              /* the far view is drawn (open air, not the map, not in a cave) */
    bool map;                              /* the map view: ex, ey, ez the middle of the picture's plane */
    float lo[3], hi[3], inv[3];            /* its box, and 1 / the rays' direction */
    int tu0[4], tv0[4];                    /* each face's (u, v) texel 0 in the world's texels: bx, bz times 8 (see wtex) */
} cam;
const eye_t *eye_over;

#define MAP_DEEP 6                         /* the map's cut goes this far under its lowest ground */
#define BAR_H 24
/* The map: the cells within half of cx, cz (in the RAM window), from MAP_DEEP under their lowest
 * ground to the top of what stands on them, framed so that it fits the picture whichever way it turns. */
void map_eye(eye_t *e, float cx, float cz, int half, float yaw, float el)
{
    static struct { int x0, z0, x1, z1, y0, y1; uint32_t ver; } k = {0, 0, 0, 0, 0, 0, 0xFFFFFFFFu};   /* the last box's heights */
    int x = ffloor(cx), z = ffloor(cz);
    int x0 = x - half, x1 = x + half, z0 = z - half, z1 = z + half;
    if (x0 < ox) x0 = ox;
    if (z0 < oz) z0 = oz;
    if (x1 > ox + WIN) x1 = ox + WIN;
    if (z1 > oz + WIN) z1 = oz + WIN;
    if (k.ver != world_ver || k.x0 != x0 || k.z0 != z0 || k.x1 != x1 || k.z1 != z1) {
        int lo = WH, hi = 1;
        for (int i = x0; i < x1; i++)
            for (int j = z0; j < z1; j++) {
                int cl = col_of(i, j), y = top;
                while (y > hi && (vox_at(cl, y - 1) & BM) == AIR) y--;      /* the highest block + 1 (glass, torches too) */
                if (y > hi) hi = y;
                if (colh[col_of(i, j)] < lo) lo = colh[col_of(i, j)];
            }
        lo -= MAP_DEEP + 1;
        k.x0 = x0; k.z0 = z0; k.x1 = x1; k.z1 = z1; k.ver = world_ver;
        k.y0 = lo < 0 ? 0 : lo; k.y1 = hi;
    }
    e->map = true;
    e->box[0] = (int16_t)x0; e->box[1] = (int16_t)k.y0; e->box[2] = (int16_t)z0;
    e->box[3] = (int16_t)x1; e->box[4] = (int16_t)k.y1; e->box[5] = (int16_t)z1;
    e->x = (float)(x0 + x1) * 0.5f; e->y = (float)(k.y0 + k.y1) * 0.5f; e->z = (float)(z0 + z1) * 0.5f;
    e->yaw = yaw; e->pitch = -el;
    float hw = (float)(x1 - x0 > z1 - z0 ? x1 - x0 : z1 - z0) * 0.5f * 1.4142f, hh = (float)(k.y1 - k.y0) * 0.5f;
    float w = hw, h = hw * fsin(el) + hh * fcos(el);       /* the box's half width and height in the picture, at worst */
    const float up = (float)(2 * BAR_H - 6) / LK_VIEW_H;   /* the bars cover the bottom: fit it above them */
    if (h * (float)RW / ((float)RH * (1 - up)) > w) w = h * (float)RW / ((float)RH * (1 - up));
    e->th = w * 1.05f;
    float lift = e->th * (float)RH / (float)RW * up, se = fsin(el);
    e->x -= fcos(yaw) * se * lift; e->y -= fcos(el) * lift; e->z -= fsin(yaw) * se * lift;
}

#define FFOG far_fog
int wet_k = 256;                     /* rain on the open land: what is under the sky drawn darker (of 256) */
void render_wet(int w) { wet_k = 256 - (w >> 5) * 72 / 7; }   /* soaked: 28% darker, as wet soil, sand, stone (water in the pores); 8 steps, as the view's sig */
bool wflow_seen;                    /* this frame: some window column holds flowing water */
bool flow_drawn;                    /* moving water in the view (since the last whole-view draw) */
uint8_t gov_far = 1;                       /* the far view is drawn (the governor drops it before any other level) */
uint8_t far_fog = LK_MAX_DIST;            /* where the fog is whole now (blocks): LK_MAX_DIST while the far view is off or filling, FAR_FOG when it is on; it moves 1 block every 2 frames (render_gov_step), so a far view that comes or goes is a haze that opens or closes, never a pop */
uint8_t gov_patch = LK_FINE_GOV == 2;       /* LK_FINE_GOV: the centre patch is drawn finer than the level says (render_gov_step decides; 2: always, a test) */
uint8_t gov_lvl;                           /* the governor's level now (0: the full picture); set between frames, read by every core */
#if LK_GOV
static uint8_t gov_lt, gov_res;            /* the level's light drops (LT_*) and resolution step */
#if LK_FINE_GOV == 1
#ifndef LK_FINE_P0
#define LK_FINE_P0 600                     /* the centre patch's cost before the first frame measured it, in 1024 instructions (walk 4.5 M, tree 8 M of retraced rays) */
#endif
#ifndef LK_FINE_MAXLVL
#define LK_FINE_MAXLVL 13                  /* the coarsest level the patch is switched on at (the outer band is rough enough then) */
#endif
static uint16_t gov_pcw = LK_FINE_P0;      /* what the patch added to the last whole frames it was on in, in 1024 instructions (a running mean) */
#ifndef LK_FINE_WAIT
#define LK_FINE_WAIT 45                    /* frames the patch stays off after it was dropped */
#endif
#ifndef LK_FINE_SLACK
#define LK_FINE_SLACK 400                   /* the patch's price is cut by this many 1024 instructions: a frame with the patch may take that much over the budget (the budget keeps room above the measured p95 limit) */
#endif
#define FINE_PC() ((uint32_t)(gov_pcw > LK_FINE_SLACK ? gov_pcw - LK_FINE_SLACK : 0) * 1024u)
static uint32_t gov_patch_t;               /* when the patch was dropped (gov_t): it is not tried again for 150 frames */
#endif
static uint8_t gov_far_over;               /* whole frames in a row at the floor over the budget by more than the slack */
static uint32_t gov_far_t;                 /* when the governor last dropped the far view (it is not tried again for 600 frames, 20 s) */
static uint8_t gov_hold;                   /* frames before the level may change again */
static uint32_t gov_seen[LK_GOV_MAX + 1];  /* the cost the last whole frame implied at each level, and when (gov_t): a finer level that cost too much a moment ago is not tried again at once */
static uint32_t gov_at[LK_GOV_MAX + 1], gov_t;
static int16_t gov_corr[LK_GOV_MAX + 1];   /* what a whole frame really took at each level over what the model said, in 1024 instructions (measured by the host, svc_draw_insns), smoothed: the model is for the mean scene, a view of a wide land is 2.5 M dearer at levels 0-4 */
static bool gov_meas;                      /* the host measures the draw: the estimate of a whole frame is its own cost, not a model's (no 1/8 of slack in a wait) */
static uint16_t gov_cm;                    /* the levels that have a gov_corr (bit n) */
static int32_t gov_slack;                  /* the budget less the last whole frame's estimate: what is left for a job (the arrival's ring) */
static bool gov_whole;                     /* the last frame drew all of the view: its rays are the cost of a view */
#endif
uint32_t rgen, cam_gen = ~0u;       /* a frame's number (render_frame); the frame cam was set up for */

#define FLOW_FALL 10                       /* hit_t.flow: 0 none, 1 + (fx + 1) * 3 + (fz + 1) downhill, falling */
#define WSEE      4                        /* blocks of water a ray sees through: solid by then */

typedef struct {
    float i0, i1, j0, j1, su, sv;          /* rectangle in ray units, texels per ray */
    int   ii0, ii1, jj0, jj1, t, w, h, flip;   /* flip: 1 mirrored, | VIS_NIB its texels two a byte */
    const uint8_t *px;
    uint16_t pal[8];
} vis_t;

#define VIS_NIB 2
#define VIS_HALF 8                         /* drawn see-through: three fifths its colour, the rest what is behind (a web's thread) */
#define VIS_RIM 4                          /* drawn with a rim a ray pixel wide in pal[7] (add_rim) */
#define NFX 5                              /* bits in the air: a broken block's, a gift's, glints, smoke (MAX_VIS's room) */
#define MAX_VIS ((MAX_MOBS + 1) * 3 + NFX) /* a mob (or the player in a photo), its hat, its hearts; the bits */
_Static_assert(MAX_VIS <= 32, "the row and cell masks are 32 bits");
vis_t vis[MAX_VIS];
int   nvis;

/* Sprite art: '.' transparent, letters a..e index the colours. Creatures face
 * right; hx, hy is where a hat goes (texels, hy < 0 above the top row). */
typedef struct {
    const char *rows[16];
    uint8_t w, h;
    uint8_t rgb[6][3];
    float   bw, bh;                        /* size in blocks */
    int8_t  hx, hy;
} art_t;

const uint8_t *hood_rgb(int k)             /* the hood colors, in HOOD_N order */
{
    static const uint8_t hood[HOOD_N][3] = {{60, 140, 220}, {200, 60, 50}, {70, 150, 80}, {225, 180, 50}, {140, 90, 190}, {215, 215, 205}};
    return hood[(unsigned)k % HOOD_N];
}

static const art_t creature_art[NMOB] = {
    [0] = {{"..dddd..", ".dddddd.", ".dabbad.", ".dcbbcd.", ".dbbbbd.", "..abba..", ".dddddd.", "dddddddd",
            "daddddad", "daddddad", "b.ddcc.b", "..ddffd.", "..e..e..", "..e..e..", "..e..e..", ".cc..cc."},
           8, 16, {{60, 140, 220}, {235, 190, 150}, {30, 30, 35}, {60, 140, 220}, {50, 45, 70}, {255, 214, 110}}, 0.9f, 1.8f, 1, -3},
    /* Milestone 8: every creature at the world's 8 texels a block (a block's face is 8 x 8), shadows
       shifted cool and toward purple, not just darker ('f'), and a walk of two frames (creature_walk).
       The wild grazers are not here: each is painted from its genes (kinds.c, kind_drawn). */
    [MOB_OWL]   = {{"a....a", "aaaaaa", "bcaacb", "aaddaa", "feeeef", ".d..d."},
                   6, 6, {{135, 95, 60}, {240, 235, 215}, {25, 20, 20}, {240, 165, 50}, {205, 175, 125}, {95, 68, 70}}, 0.75f, 0.75f, 0, -3},
};
/* The walk: the bottom rows of its two frames (it steps as it goes: the frame follows the ground it covers). */
typedef struct { uint8_t n; const char *rows[2][4]; } gait_t;
static const gait_t creature_walk[NMOB] = {
    [MOB_OWL]   = {1, {{"d...d."}, {".d...d"}}},
};
static const uint8_t creature_legs[NMOB] = {[MOB_OWL] = 1};   /* bottom rows a sitting pet tucks under */

/* The player from behind and from the side (facing right), for photos; the front is creature_art[0]. */
static const art_t player_back = {{"..dddd..", ".dddddd.", ".dddddd.", ".ddaadd.", ".dddddd.", "..adda..", ".dddddd.", "dddddddd",
                                   "daddddad", "daddddad", "b.ccdd.b", "..ffdd..", "..e..e..", "..e..e..", "..e..e..", ".cc..cc."},
                                  8, 16, {{60, 140, 220}, {235, 190, 150}, {30, 30, 35}, {60, 140, 220}, {50, 45, 70}, {255, 214, 110}}, 0.9f, 1.8f, 1, -3};
static const art_t player_side = {{"..dddd..", ".dddddd.", ".dddabb.", ".ddabbcb", ".ddabbb.", "..dddb..", "..dddd..", "..dddd..",
                                   "..dadd..", "..dadd..", "..dbcc..", "..ddff..", "...ee...", "...ee...", "...ee...", "...ccc.."},
                                  8, 16, {{60, 140, 220}, {235, 190, 150}, {30, 30, 35}, {60, 140, 220}, {50, 45, 70}, {255, 214, 110}}, 0.9f, 1.8f, 1, -3};
static const art_t heart_art = {{".a.a.", "aaaaa", ".aaa.", "..a.."}, 5, 4, {{250, 90, 130}}, 0, 0, 0, 0};
static const art_t drop_art = {{"a", "a"}, 1, 2, {{90, 160, 255}}, 0, 0, 0, 0};   /* a drop shaken off a wet pet */
static const art_t puff_art[2] = {                       /* a dead mob's smoke: thick, then thinning out */
    {{".a.", "aba", ".a."}, 3, 3, {{235, 235, 240}, {195, 195, 205}}, 0, 0, 0, 0},
    {{"..a..", ".a.a.", "a...a", ".a.a.", "..a.."}, 5, 5, {{215, 215, 225}}, 0, 0, 0, 0},
};

#define NFIXED 2                           /* the drawn ones: the player, the owl */
static int fixed_of(int type) { return type == MOB_OWL ? 1 : type; }
uint8_t gen_px[MAX_MOBS + 1][KIND_W * KIND_H / 2];   /* this frame's painted wild ones (kinds.c), one a mob, two texels a byte (0..6 each) */
/* The drawn ones' frames, packed: the player one (it has no gait), the owl four of its 6 x 6. */
#define FIXED_PX (16 * 8 + 4 * 6 * 6)
uint8_t fixed_pool[FIXED_PX];
uint16_t fixed_at[NFIXED];          /* where each one's frames start in the pool */
static const uint8_t *fixed_px(int q, int frame)
{
    const art_t *a = &creature_art[q == 1 ? MOB_OWL : q];
    return fixed_pool + fixed_at[q] + (creature_walk[q == 1 ? MOB_OWL : q].n ? frame * a->w * a->h : 0);
}
uint8_t back_px[16 * 8], side_px[16 * 8], heart_px[4 * 5], drop_px[1 * 2], puff_px[2][5 * 5];

static void art_px(const art_t *a, uint8_t *px)
{
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) {
            char c = a->rows[y] ? a->rows[y][x] : '.';
            px[y * a->w + x] = c == '.' ? 0 : (uint8_t)(c - 'a' + 1);
        }
}

static void sprites_init(void)
{
    int at = 0;
    for (int t = 0; t < NMOB; t++) {
        if (kind_drawn(t) || !creature_art[t].w) continue;   /* (1: none, it was the Gloom) */
        const art_t *a = &creature_art[t];
        const gait_t *w = &creature_walk[t];
        int q = fixed_of(t), n = a->w * a->h;
        uint8_t *px = fixed_pool + at;
        fixed_at[q] = (uint16_t)at; at += (w->n ? 4 : 1) * n;
        if (at > FIXED_PX) continue;                       /* (cannot be: FIXED_PX counts them) */
        art_px(a, px);
        if (!w->n) continue;
        for (int f = 0; f < 2; f++) {                       /* a walking frame: the still one, its bottom rows changed */
            art_t s = *a;
            for (int r = 0; r < w->n; r++) s.rows[a->h - w->n + r] = w->rows[f][r];
            art_px(&s, px + (1 + f) * n);
        }
        {                                                   /* the blink: the still one, its eyes ('c') shut */
            char rows[16][17];
            art_t s = *a;
            for (int r = 0; r < a->h; r++) {
                for (int x = 0; x <= a->w; x++) rows[r][x] = a->rows[r][x] == 'c' ? 'a' : a->rows[r][x];
                s.rows[r] = rows[r];
            }
            art_px(&s, px + 3 * n);
        }
    }
    art_px(&player_back, back_px);
    art_px(&player_side, side_px);
    art_px(&heart_art, heart_px);
    art_px(&drop_art, drop_px);
    for (int k = 0; k < 2; k++) art_px(&puff_art[k], puff_px[k]);
}

/* The same art flat on a 2D screen (album, wardrobe): top-left of the body at x, y. */
static void draw_art(uint16_t *fb, int x, int y, int sc, const art_t *a, const uint8_t *px, bool shadow)
{
    if (!ui_visible(x, y, a->w * sc, a->h * sc)) return;
    for (int v = 0; v < a->h; v++)
        for (int u = 0; u < a->w; u++) {
            int k = px[v * a->w + u];
            if (!k) continue;
            const uint8_t *c = a->rgb[k - 1];
            ui_fill(fb, x + u * sc, y + v * sc, sc, sc, shadow ? RGB565(55, 55, 66) : RGB565(c[0], c[1], c[2]));
        }
}

/* A wild one's art from its genes (kinds.c): its shape and colours into a, its texels into px. */
static int kind_art(int type, int gene, int home, bool pied, int frame, art_t *a, uint8_t *px)   /* its leg rows */
{
    kind_look_t k;
    kind_look(type, gene, home, season_now(), pied, &k);
    memset(a, 0, sizeof *a);
    a->w = k.w; a->h = k.h; a->hx = k.hx; a->hy = k.hy;
    kind_size(type, gene, home, &a->bw, &a->bh);               /* its size from its mass */
    memcpy(a->rgb, k.rgb, sizeof k.rgb);
    kind_paint(type, gene, home, pied, frame, px);
    return k.legs;
}

void draw_creature(uint16_t *fb, int x, int y, int sc, int type, const pet_t *pet, bool shadow)
{
    const art_t *a = &creature_art[type];
    const uint8_t *px;
    art_t g; uint8_t gp[KIND_W * KIND_H];
    if (kind_drawn(type)) { kind_art(type, pet ? pet_gene(pet) : 128, kind_typical(type), pet != NULL, 0, &g, gp); a = &g; px = gp; }   /* the album: a typical one */
    else px = fixed_px(fixed_of(type), 0);
    draw_art(fb, x, y, sc, a, px, shadow);
}

/* Fog from the ray's length: 0 to 32, eased in and out (smoothstep of the straight ramp), so it starts as a faint depth cue, no
 * step where it begins, and is whole where the drawing ends: the far land never shows it stops. */
static inline int fog_ease(int f)
{
    if (f <= 0) return 0;
    if (f >= 32) return 32;
    const int o = f * f * (96 - 2 * f) >> 10;
#if LK_FOG_AERIAL
    if (cam.fog_soft && f > 9) {      /* (open day: the smoothstep's first 9 steps (20 blocks: the window's edge, as it was), then a gentle slope and a steep close at the far view's edge: a hill 30 to 45 blocks off keeps its light and dark, 0.28 to 0.56 of the haze against 0.47 to 0.88; a cave's air takes over in 16 steps) */
        const int d = f - 9, e = 6 + (d * 23 >> 6) + d * d * d * 3 / 2048;
        return o + ((e > 32 ? 32 : e) - o) * cam.fog_soft / 16;
    }
#endif
    return o;
}

static int fog_of(int t)
{
    return fog_ease((int)((float)t * cam.fog_mul - cam.fog_sub));
}

/* Insert into the list, kept sorted near to far. */
static void push_vis(const vis_t *v)
{
    if (nvis == MAX_VIS) return;
    int k = nvis++;
    vis[k] = *v;
    while (k > 0 && vis[k - 1].t > vis[k].t) { vis_t tmp = vis[k - 1]; vis[k - 1] = vis[k]; vis[k] = tmp; k--; }
}

static void set_pal(vis_t *v, const art_t *a, int lvl, int fog, bool hurt, int glow)
{
    for (int i = 0; i < 6; i++) {
        uint16_t c = RGB565(a->rgb[i][0], a->rgb[i][1], a->rgb[i][2]);
        if (i != glow) c = scale565(c, lk[lvl]);
        if (hurt) c = blend565(c, RGB565(255, 40, 30), 14);
        if (fog) c = blend565(c, cam.fogc, fog);
        v->pal[i + 1] = c;
    }
}

/* A part on top of a body sprite (hat, hearts) at texel x, y of the body. */
static void add_part(const vis_t *body, const art_t *a, const uint8_t *px, float tx, float ty, int lvl, int fog, int glow)
{
    vis_t v = *body;
    if (body->flip & 1) tx = (float)body->w - tx - (float)a->w;
    v.i0 = body->i0 + tx / body->su; v.i1 = v.i0 + (float)a->w / body->su;
    v.j0 = body->j0 + ty / body->sv; v.j1 = v.j0 + (float)a->h / body->sv;
    v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1; v.jj0 = ffloor(v.j0); v.jj1 = ffloor(v.j1) + 1;
    v.w = a->w; v.h = a->h; v.px = px; v.t = body->t - 1; v.flip &= 1;
    set_pal(&v, a, lvl, fog, false, glow);
    push_vis(&v);
}

#ifdef LK_COOP
static uint8_t step_px[2][16 * 8], held_px[5 * 5], raft_px[14 * 3];
static coop_act_t peer_now;          /* what they are doing, this frame */
static bool peer_on;                 /* the sprite being added is the other player */
/* What goes with the other player's picture: the raft under them and the item in their hand. */
static void peer_things(const vis_t *body, bool profile, int lvl, int fog)
{
    const coop_act_t *a = &peer_now;
    if (a->raft) {
        art_t boards = {{0}, 14, 3, {{150, 105, 55}, {105, 70, 35}}, 0, 0, 0, 0};
        for (int i = 0; i < 14 * 3; i++) raft_px[i] = i >= 28 || i % 4 == 3 ? 2 : 1;
        add_part(body, &boards, raft_px, (float)body->w * 0.5f - 7.0f, (float)body->h - 1.5f, lvl, fog, -1);
    }
    if (!a->id) return;
    art_t held = {{0}, 5, 5, {{0}}, 0, 0, 0, 0};
    uint8_t full[64];
    item_sprite(a->id, full, held.rgb);
    for (int v = 0; v < 5; v++)
        for (int u = 0; u < 5; u++) held_px[v * 5 + u] = full[(v * 8 + 4) / 5 * 8 + (u * 8 + 4) / 5];
    float tx = profile ? 5.5f : 5.5f, ty = profile ? 8.5f : 9.0f;
    if (a->eat) tx = profile ? 6.0f : 3.0f, ty = 3.5f;
    else if (a->push) tx = profile ? 7.0f : 5.5f, ty = profile ? 5.0f : 6.0f;
    else if (a->swing > 5) tx = profile ? 6.0f : 6.0f, ty = 0.0f;
    else if (a->swing) tx = profile ? 7.0f : 5.0f, ty = 9.5f;
    add_part(body, &held, held_px, tx, ty, lvl, fog, -1);
}
#endif

/* In place of a dead body (left: frames to go): three puffs drifting apart and up. */
static void add_puff(const vis_t *body, int left, int lvl, int fog)
{
    static const float dir[3][2] = {{-1, -0.2f}, {1, -0.2f}, {0, -1}};
    float q = (float)(PUFF_T - left) / PUFF_T;
    int k = q >= 0.5f;
    const art_t *a = &puff_art[k];
    float r = (float)body->w * (0.2f + 0.4f * q), up = 4.0f * q;
    for (int d = 0; d < 3; d++)
        add_part(body, a, puff_px[k], (float)body->w * 0.5f + dir[d][0] * r - (float)a->w * 0.5f,
                 (float)body->h * 0.5f + dir[d][1] * r - up - (float)a->h * 0.5f, lvl, fog, -1);
}

/* A den hunter asleep (dens.c): curled on the floor, nose to its flank, the tail's pale tip and a pale muzzle: a low round
   shape with a rim, drawn as a small thing is (add_pal) so it is not lost as a dark brown speck in the dim of a den's mouth. */
static void add_pal(float x, float y, float z, float sw, float sh, const uint8_t *px, int w, int h, const uint16_t *c, int nc, bool glow, uint16_t rim);
static __attribute__((noinline)) void add_den_sleeper(const mob_t *m, float w)
{
    /* 1 the coat, 2 the tail's pale tip, 3 the shut eye (a short slanted line) and the nose, 4 the shade: the tail wrapped round the front along the
       floor; a long low lump, the head at the left end low on the floor with one ear, nothing centred */
    static const uint8_t curl[96] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0,
                                     0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0,
                                     0, 1, 1, 3, 1, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                     3, 1, 3, 1, 1, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                     2, 2, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 1,
                                     0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0};
    const uint16_t pal[4] = {RGB565(206, 142, 84), RGB565(244, 230, 204), RGB565(24, 14, 10), RGB565(134, 88, 52)};
    float sw = w * 1.4f, sh = sw * 0.4f;
    add_pal(m->x, m->y + sh * 0.5f, m->z, sw, sh, curl, 16, 6, pal, 4, false, RGB565(24, 16, 10));
}

/* A sprite stands upright and turns only around its vertical axis: its top and
 * bottom are projected apart, so it gets shorter when seen from above. */
#ifdef LK_COOP
static int peer_step;                /* the other player's legs while they walk: 0 standing, 1 and 2 the two steps */
/* A player's legs from how far they have gone, whichever way: a step every half block, standing after a few still
   frames (the other one's place comes over the air, not every frame). */
typedef struct { float x, z, gone; uint32_t moved; } stride_t;
static int stride(stride_t *s, float x, float z)
{
    float dx = x - s->x, dz = z - s->z, d2 = dx * dx + dz * dz;
    s->x = x; s->z = z;
    if (d2 > 0.000016f && d2 < 1.0f) { s->gone += sqrtf(d2); s->moved = (uint32_t)M.frames; }   /* (over a block at once: a jump, not a walk) */
    if ((uint32_t)M.frames - s->moved >= 6) return 0;       /* (counted in game frames: a frame draws this more than once) */
    int q = ffloor(s->gone * 2.5f) & 3;
    return q == 0 ? 1 : q == 2 ? 2 : 3;
}

/* The other player's picture as they are: legs mid-step (from the front or back one foot comes up, from the side the
   legs open) and the arm raised (swing 10..6), down and forward (5..1), held out (a place) or at the mouth (eating).
   view: 0 front, 1 back, 2 side. Colours: a hair, b skin, c eyes and shoes, d shirt, e legs. */
static const uint8_t *peer_pose(uint8_t *step_px, const uint8_t *px, int view, int step, const coop_act_t *a)
{
    memcpy(step_px, px, 16 * 8);
#define AT(x, y) step_px[(y) * 8 + (x)]
    if (view != 2) {
        if (step == 1 || step == 2) {                       /* one foot up, the arm of the other side swings up with it */
            for (int y = 12; y < 16; y++)
                for (int x = step == 1 ? 0 : 4, end = x + 4; x < end; x++) AT(x, y) = y < 14 ? px[(y + 2) * 8 + x] : 0;
            for (int x = step == 1 ? 6 : 0, end = x + 2; x < end; x++) {
                for (int y = 8; y <= 9; y++) AT(x, y) = px[(y + 1) * 8 + x];
                AT(x, 10) = 0;
            }
        }
    } else if (step == 1 || step == 2) {                    /* from the side the legs open wide and a hand swings */
        static const char *open_legs[4] = {"..ee....", "..e.e...", ".e...e..", "cc....cc"};
        for (int y = 0; y < 4; y++)
            for (int x = 0; x < 8; x++) AT(x, 12 + y) = open_legs[y][x] == '.' ? 0 : (uint8_t)(open_legs[y][x] - 'a' + 1);
        if (step == 1) { AT(5, 9) = 4; AT(6, 10) = 2; } else { AT(1, 9) = 4; AT(0, 10) = 2; }
    }
#undef AT
    if (!a->swing && !a->eat) return step_px;
#define AT(x, y) step_px[(y) * 8 + (x)]
    if (view == 2) {                                        /* from the side, facing right */
        AT(3, 10) = 4;
        if (a->eat) { AT(6, 6) = 4; AT(7, 5) = 2; }
        else if (a->push) { AT(6, 7) = 4; AT(7, 7) = 2; }
        else if (a->swing > 5) { AT(6, 6) = 4; AT(6, 5) = 4; AT(7, 4) = 2; }
        else { AT(5, 8) = 4; AT(6, 9) = 4; AT(7, 10) = 2; }
    } else {                                                /* the arm in column 7 */
        for (int y = 8; y <= 10; y++) AT(7, y) = 0;
        if (a->eat) { AT(7, 7) = 4; AT(7, 6) = 4; AT(6, 5) = 2; }
        else if (a->push) { AT(7, 8) = 2; AT(6, 8) = 2; }
        else if (a->swing > 5) { AT(7, 6) = 4; AT(7, 5) = 4; AT(7, 4) = 4; AT(7, 3) = 2; }
        else { AT(7, 8) = 4; AT(7, 9) = 2; AT(6, 10) = 2; }
    }
#undef AT
    return step_px;
}
#endif

#ifdef LK_COOP
static void peer_things(const vis_t *body, bool profile, int lvl, int fog);
#endif
static void add_sprite(const mob_t *m)
{
    const art_t *a = &creature_art[m->type];
    bool drawn = kind_drawn(m->type), gaits = drawn || creature_walk[m->type].n;
    bool walks = gaits && (m->mx != 0 || m->mz != 0) && !m->dying && !(m->pet && M.pets[m->pet - 1].sit);
    int frame = walks ? 1 + (ffloor((m->x + m->z) * 3.0f) & 1) : gaits && (mob_blinks(m) || (m->type == MOB_FOX && !m->pet && (m->pad0 & 4))) ? 3 : 0;   /* a step every third of a block; a sleeping den hunter's eyes shut */
    const uint8_t *px;
    art_t g;
    bool nib = false;
    int legs = creature_legs[m->type];
    if (drawn) {                                              /* a wild one (or a pet that was one): painted from its genes */
        int slot = m >= mobs && m < mobs + MAX_MOBS ? (int)(m - mobs) : MAX_MOBS;
        uint8_t raw[KIND_W * KIND_H];
        legs = m->pet ? kind_art(m->type, pet_gene(&M.pets[m->pet - 1]), kind_typical(m->type), true, frame, &g, raw)   /* a pet's: from its name */
                      : kind_art(m->type, m->gene, m->home | m->body << 8, false, frame, &g, raw);
        uint8_t *q = gen_px[slot];
        for (int i = 0, n = g.w * g.h; i < n; i += 2) q[i >> 1] = (uint8_t)(raw[i] | (i + 1 < n ? raw[i + 1] << 4 : 0));
        a = &g; px = q; nib = true;
        if (m->type == MOB_FOX && !m->pet && m->pad3 == 1) {      /* a delver (mobs.c): pale as a root, no eye to show (no eye-shine below), a shade darker below */
            static const uint8_t pal[6][3] = {{214, 208, 194}, {234, 230, 220}, {214, 208, 194}, {170, 164, 152}, {190, 184, 172}, {140, 138, 140}};
            memcpy(g.rgb, pal, sizeof pal);
        }
    } else px = fixed_px(fixed_of(m->type), frame);
    bool profile = false;
    if (m->type == 0 && (m->mx != 0 || m->mz != 0)) {        /* the player: front, back or side by where the camera is */
        float vx = cam.ex - m->x, vz = cam.ez - m->z;
        float d = m->mx * vx + m->mz * vz, c = m->mx * vz - m->mz * vx;
        if ((c < 0 ? -c : c) > (d < 0 ? -d : d)) { a = &player_side; px = side_px; profile = true; }
        else if (d < 0) { a = &player_back; px = back_px; }
    }
#ifdef LK_COOP
    static const coop_act_t idle;
    if (m->type == 0 && (peer_on || peer_step))
        px = peer_pose(step_px[!peer_on], px, profile ? 2 : a == &player_back, peer_step, peer_on ? &peer_now : &idle);
#endif
    float w = a->bw, h = a->bh;
    if (mob_young(m)) { w *= YOUNG_K; h *= YOUNG_K; }      /* a wild one's young: smaller */
    if (m->dying > PUFF_T) {                                  /* dying: squashes flat, a little wider; of its age: lies down slowly */
        int t0 = mob_old(m) ? DIE_OLD_T : DIE_T;
        float k = (float)(t0 - m->dying) / (float)(t0 - PUFF_T);
        if (mob_old(m)) { h *= 1.0f - 0.55f * k; w *= 1.0f + 0.25f * k; }
        else { h *= 1.0f - 0.75f * k; w *= 1.0f + 0.35f * k; }
    }
    if (m->type == MOB_FOX && !m->pet && (m->pad0 & 4) && !m->dying) { add_den_sleeper(m, w); return; }   /* asleep in its den (dens.c): curled low on the floor */
    int rows = a->h;
    if (m->pet && (M.pets[m->pet - 1].sit || m->fed)) {      /* a pet that waits, or rests, sits: legs tucked under, body on the ground */
        rows -= legs; h *= (float)rows / (float)a->h;
    }
#ifdef LK_COOP
    if (peer_on && peer_now.raft) { rows -= 4; h *= (float)rows / (float)a->h; }   /* sitting in the raft */
#endif
    float cx = m->x - cam.ex, cy = m->y - cam.ey, cz = m->z - cam.ez;
#ifdef LK_COOP
    if (m->type == 0 && peer_step == 3) cy += 0.1f;      /* between two steps the body rises */
#endif
    float zb = cx * cam.fx + cy * cam.fy + cz * cam.fz, zt = zb + h * cam.fy, zc = (zb + zt) * 0.5f;   /* depths: bottom, top, middle */
    float nb = cx * cam.ux + cy * cam.uy + cz * cam.uz, nt = nb + h * cam.uy;
    float jb, jt, ic, iw;
    if (cam.map) {                                            /* no perspective: only what stands in the box */
        if (m->x < cam.lo[0] || m->x >= cam.hi[0] || m->z < cam.lo[2] || m->z >= cam.hi[2] || m->y < cam.lo[1]) return;
        jb = (1.0f - nb / cam.tv) * (RH * 0.5f); jt = (1.0f - nt / cam.tv) * (RH * 0.5f);
        ic = ((cx * cam.rx + cz * cam.rz) / cam.th + 1.0f) * (RW * 0.5f); iw = w * 0.5f / cam.th * (RW * 0.5f);
    } else {
        if (zc < 0.3f || zc > (float)LK_MAX_DIST || zb < 0.15f || zt < 0.15f) return;
        jb = (1.0f - nb / zb / cam.tv) * (RH * 0.5f); jt = (1.0f - nt / zt / cam.tv) * (RH * 0.5f);
        float bc = (cx * cam.rx + cz * cam.rz) / zc;
        ic = (bc / cam.th + 1.0f) * (RW * 0.5f); iw = w * 0.5f / zc * (RW * 0.5f) / cam.th;
    }
    if (jt >= jb) return;
    float jh = (jb - jt) * 0.5f;
    vis_t v;
    v.i0 = ic - iw; v.i1 = ic + iw; v.j0 = jt; v.j1 = jb;
    if (v.i1 < 0 || v.i0 > RW || v.j1 + 2 * jh < 0 || v.j0 > RH) return;   /* (hats stick out above) */
    v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1; v.jj0 = ffloor(v.j0); v.jj1 = ffloor(v.j1) + 1;
    v.w = a->w; v.h = rows;
    v.px = px;
    v.su = (float)a->w / (v.i1 - v.i0);
    v.sv = (float)rows / (v.j1 - v.j0);
    v.t = (int)(zc * ONE);
    /* side view: face the way it walks (the player: only in profile), seen from the camera */
    float side = m->mx * cam.rx + m->mz * cam.rz;
    v.flip = (m->type == 0 ? profile && side < 0 : side < 0) | (nib ? VIS_NIB : 0);
    int lvl = light_at(ffloor(m->x), ffloor(m->y + 0.5f), ffloor(m->z)), fog = fog_of(v.t);
    bool glow = m->pet && M.pets[m->pet - 1].bond >= BOND_GLOW && lvl < 4;   /* a close pet glows faintly in the dark */
    if (glow) lvl = 4;
    int eye = -1;
    if (drawn && m->type == MOB_FOX && !m->pet && (m->pad0 & 64) && m->pad3 != 1 && !m->dying && (m->pad2 & 127) && lvl < 4) {   /* a night's hunter watching you from the dark (PLAN 19.7): its eyes shine, the growl's sign */
        g.rgb[2][0] = 255; g.rgb[2][1] = 226; g.rgb[2][2] = 96; eye = 2;
    }
    art_t worn;
    if (m->type == 0) {                                       /* a player: their hood's color, the lantern on the belt glows */
        int k = S.hood % HOOD_N;
#ifdef LK_COOP
        if (peer_on) k = coop_peer_hood();
#endif
        worn = *a; a = &worn;
        for (int c = 0; c < 3; c++) worn.rgb[0][c] = (uint8_t)(hood_rgb(k)[c] * 3 / 5), worn.rgb[3][c] = hood_rgb(k)[c];
        eye = 5;
    }
    set_pal(&v, a, lvl, fog, m->hurt != 0 || (m->dying && !mob_old(m)), eye);
    if (mob_old(m)) for (int i = 1; i <= 6; i++) {           /* old: its coat greys */
        uint16_t c = v.pal[i];
        int l = ((c >> 11) * 8 * 77 + (c >> 5 & 63) * 4 * 150 + (c & 31) * 8 * 29) >> 8;
        v.pal[i] = blend565(c, RGB565(l + 24 > 255 ? 255 : l + 24, l + 24 > 255 ? 255 : l + 24, l + 28 > 255 ? 255 : l + 28), 14);
    }
    if (glow) for (int i = 1; i <= 6; i++) v.pal[i] = blend565(v.pal[i], RGB565(255, 214, 140), 3);   /* warm, like lamplight */
    if (m->dying && m->dying <= PUFF_T) { add_puff(&v, m->dying, lvl, fog); return; }
    if (m->wett) {                                            /* wet fur is darker and bluer, drying over time */
        int k = 2 + m->wett * 4 / 120;
        for (int i = 1; i <= 6; i++) v.pal[i] = blend565(v.pal[i], RGB565(40, 60, 110), k);
    }
    if (m->shake) {                                           /* the shake: rocks side to side */
        float jx = (m->shake >> 1 & 1 ? 1.0f : -1.0f) * iw * 0.15f;
        v.i0 += jx; v.i1 += jx;
        v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1;
    }
    push_vis(&v);
#ifdef LK_COOP
    if (peer_on) peer_things(&v, profile, lvl, fog);
#endif
    if (m->shake) {                                           /* drops fly off to the sides */
        float q = (float)(30 - m->shake) / 30.0f;
        for (int d = 0; d < 4; d++) {
            if (((m->shake + d) & 3) == 0) continue;
            float sx = (d & 1 ? 1.0f : -1.0f) * (d < 2 ? 1.0f : 0.6f);
            add_part(&v, &drop_art, drop_px, (float)v.w * 0.5f + sx * (float)v.w * (0.3f + 0.5f * q),
                     (float)v.h * 0.4f - 4.0f * q * (d < 2 ? 1.0f : 1.6f) + 6.0f * q * q, lvl, fog, -1);
        }
    }
    if (m->love) add_part(&v, &heart_art, heart_px, (float)a->hx + 0.5f, (float)a->hy - 5.0f - (float)(m->love & 8) / 8.0f, 7, fog, 0);
}

/* ---------- a fire's smoke column (climate.c lists them) ----------
 * Painted over the sky as the pillars are: a column from the burn's ground rising PL_H blocks, leaning downwind and
 * spreading as it rises (as a real plume: blown over, widening as it mixes), grey lit by the day, thinner the day
 * after. Near one (its puffs show it) draws none. */
#define PL_H 120
uint16_t pl_c[RW];
uint8_t  pl_top[RW], pl_bot[RW], pl_a[RW];
bool     sky_any;                   /* this frame: a smoke column, the moon or stars to paint over the sky */
bool     pl_any;

static bool pl_project(float x, float y, float z, float *i, float *j, float *zc)
{
    *zc = x * cam.fx + y * cam.fy + z * cam.fz;
    if (*zc < 1.0f) return false;
    *i = ((x * cam.rx + z * cam.rz) / *zc / cam.th + 1.0f) * (RW * 0.5f);
    *j = ((1.0f - (x * cam.ux + y * cam.uy + z * cam.uz) / *zc / cam.tv) * RH - 1.0f) * 0.5f;
    return true;
}

/* A column to paint: a wildfire's (climate.c) or a fed town's hearth (keeps.c keep_smoke): thin, pale and low, so the two read apart. */
typedef struct { float x, y, z; int8_t wind; uint8_t a, hearth; } pl_src_t;
#define PL_HEARTHS 8                                       /* the most hearths painted at once (the nearest in reach are not sought: the first found) */

static void plumes_setup(void)
{
    pl_any = false;
    if (cam.map || cam.skip == WATER) return;
    const plume_t *p;
    int n = climate_plumes(&p);
    pl_src_t src[PLUME_MAX + PL_HEARTHS];
    for (int k = 0; k < n; k++) src[k] = (pl_src_t){(float)p[k].x + 0.5f, (float)p[k].y + 1.0f, (float)p[k].z + 0.5f, p[k].wind, p[k].thin ? 9 : 17, 0};
    if (!n) return;
    float near[RW];
    int8_t own[RW];                                        /* which plume holds a column */
    memset(pl_c, 0, sizeof pl_c);
    uint16_t grey = scale565(RGB565(178, 172, 162), lk[sky_S]);
    uint16_t pale = scale565(RGB565(214, 208, 198), lk[sky_S]);
    for (int k = 0; k < n; k++) {
        float bx = src[k].x - cam.ex, by = src[k].y - cam.ey, bz = src[k].z - cam.ez;
        const bool hr = src[k].hearth;
        float d2 = bx * bx + bz * bz;
        if (d2 < (hr ? 10.0f : 24.0f) * (hr ? 10.0f : 24.0f)) continue;
        int a = src[k].a;
        float reach = hr ? 128.0f : 192.0f;
        float far = (float)(reach - sqrtf(d2)) * (1.0f / 64.0f);   /* the last 64 blocks of its reach it fades out */
        if (far < 1.0f) { if (far <= 0.0f) continue; } else far = 1.0f;
        const float ph = hr ? 48.0f : (float)PL_H, w0 = hr ? 0.5f : 1.5f, wg = hr ? 0.07f : 0.2f, lean = hr ? 0.3f : 0.45f;
        uint16_t col = hr ? pale : grey;
        enum { S = 14 };
        float pi[S + 1], pj[S + 1], pw[S + 1], pz[S + 1];
        bool ok = true;
        for (int s = 0; s <= S && ok; s++) {               /* the column's middle and half width at S + 1 heights */
            float h = ph * (float)s / S;
            ok = pl_project(bx + lean * (float)src[k].wind * h, by + h, bz, &pi[s], &pj[s], &pz[s]);
            if (ok) pw[s] = (w0 + wg * h) / pz[s] * (RW * 0.5f) / cam.th;
        }
        if (!ok) continue;
        for (int s = 0; s < S; s++) {
            float j0 = pj[s], j1 = pj[s + 1];
            int r0 = (int)(j1 < j0 ? j1 : j0), r1 = (int)(j1 < j0 ? j0 : j1) + 1;
            for (int r = r0 < 0 ? 0 : r0; r <= r1 && r < RH; r++) {
                float q = j1 == j0 ? 0.0f : ((float)r - j0) / (j1 - j0);
                if (q < 0.0f) q = 0.0f; else if (q > 1.0f) q = 1.0f;
                float ic = pi[s] + (pi[s + 1] - pi[s]) * q, hw = pw[s] + (pw[s + 1] - pw[s]) * q;
                float cov = hw < 0.5f ? hw * 2.0f : 1.0f;   /* narrower than a pixel: as faint as it is thin, not a hard needle */
                if (hw < 0.5f) hw = 0.5f;
                int i0 = (int)(ic - hw + 0.5f), i1 = (int)(ic + hw - 0.5f);
                for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < RW; i++) {
                    if (pl_c[i] && own[i] != k && near[i] < pz[0]) continue;   /* a nearer one is there */
                    if (!pl_c[i] || own[i] != k) { pl_top[i] = pl_bot[i] = (uint8_t)r; pl_c[i] = col ? col : 1; near[i] = pz[0]; own[i] = (int8_t)k; }
                    if (r < pl_top[i]) pl_top[i] = (uint8_t)r;
                    if (r > pl_bot[i]) pl_bot[i] = (uint8_t)r;
                    float f = (hw - fabsf((float)i - ic)) / hw;   /* soft sides, a grain of thicker and thinner columns: smoke, not a cone */
                    int e = (int)(80.0f + 176.0f * (f * 2.5f > 1.0f ? 1.0f : f * 2.5f)) * (int)(208 + hash4(i, k, 0, 61) % 96) >> 8;
                    pl_a[i] = (uint8_t)((float)(a * e >> 8) * cov * far);
                    pl_any = true;
                }
            }
        }
    }
}

int render_plume_cols(void) { int n = 0; if (pl_any) for (int i = 0; i < RW; i++) n += pl_c[i] != 0; return n; }   /* (tests) sky columns a smoke column covers now */

/* ---------- bits of a broken block: a puff of its own colours, falling ---------- */
struct { float x, y, z, vx, vy, vz; uint8_t life; uint16_t c; } fx[NFX];
uint8_t fxg[NFX];                                   /* 1: a pet's gift on its way to you (homes in); 2: a glint (rises, no fall); 3: smoke (rises, drifts, wide); 4: your breath (drifts out, spreads); 5: a drip off you (falls); 6: food's glint (its own light, seen in a crown's shade); 7: a leaf shaken loose (drifts down); 0: a bit of a block */
static const uint8_t dot_px[1] = {1},
    ring8[24] = {0, 1, 1, 1, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, 1, 1, 1, 0};   /* a ring (a fish's rise, a heron's ripple) */

/* ---------- weather: rain and snow over the view while a front is over the player under the sky (climate.c) ---------- */
uint16_t wx_t;                                      /* the fall's frame */
uint8_t wx_on, wx_snow;                             /* how heavy (0: none drawn), and snow */

/* A pet hands over an item: its colour in a few bits that hop up and fly to your chest (about 14 frames). */
void fx_gift(float x, float y, float z, uint16_t c)
{
    for (int k = 0; k < NFX; k++) {
        uint32_t h = hash4((int)(x * 8) + k, (int)(y * 8), (int)(z * 8), 10);
        float a = (float)(h & 255) * (2 * PI_F / 256);
        fx[k].x = x + fcos(a) * 0.15f; fx[k].y = y; fx[k].z = z + fsin(a) * 0.15f;
        fx[k].vx = fcos(a) * 0.03f; fx[k].vz = fsin(a) * 0.03f;
        fx[k].vy = 0.13f + (float)(h >> 8 & 7) * 0.008f;
        fx[k].life = 16;
        fx[k].c = c;
        fxg[k] = 1;
    }
}

/* A glint (the dark's trap and its tame): a few bits of light rise slowly from the cell and go out. tone 0: a trap's
   pale light; 1: a tame creature's gold; 2: food a hungry player could eat (lightkeep.c food signs); 3: a leaf shaken loose (stuck.c: a player with no wood); 4: a stone face's
   glint (stuck.c: a player with a pick and no stone). Uses free bits only, so a break's puff is never cut short. */
void fx_glint(int x, int y, int z, int tone)
{
    static const uint16_t c[5] = {RGB565(230, 238, 255), RGB565(255, 204, 64), RGB565(255, 150, 90), RGB565(120, 190, 60), RGB565(250, 250, 232)};   /* a pale blue-white, a gold, a warm apricot (food, to a hungry eye), a leaf's green, a stone's white */
    for (int k = 0, n = 0; k < NFX && n < 4; k++) {
        if (fx[k].life) continue;
        uint32_t h = hash4(x * 5 + k, y, z, 11 + tone);
        fx[k].x = (float)x + 0.2f + (float)(h & 15) * 0.04f; fx[k].y = (float)y + 0.3f; fx[k].z = (float)z + 0.2f + (float)(h >> 4 & 15) * 0.04f;
        fx[k].vx = fx[k].vz = 0; fx[k].vy = tone == 2 || tone == 4 ? 0.006f : 0.03f + (float)(h >> 8 & 7) * 0.004f;   /* food's twinkles in its open cell: a rising one would go into the crown that holds it */
        if (tone == 2 || tone == 4) fx[k].y += 0.2f + (float)(h >> 16 & 3) * 0.08f;
        fx[k].life = (uint8_t)(18 + (h >> 12) % 8);
        if (tone == 3) { fx[k].y = (float)y + 0.2f; fx[k].vx = (float)(int)(h >> 4 & 7) * 0.004f - 0.014f; fx[k].vy = -0.04f; fx[k].life = 40; }   /* a leaf lets go and drifts down */
        fx[k].c = c[tone > 4 ? 1 : tone];
        fxg[k] = tone == 2 || tone == 4 ? 6 : tone == 3 ? 7 : 2; n++;
        if (tone == 3) break;                                       /* one leaf a call */
    }
}

/* A wildfire's smoke (climate.c): a puff of a dead mob's greys rises from the cell, leaning downwind, in a free bit only. */
void fx_body(float x, float y, float z, int drip)
{
    for (int k = 0; k < NFX; k++) {
        if (fx[k].life) continue;
        fx[k].x = x; fx[k].y = y; fx[k].z = z;
        fx[k].vx = (x - P.x) * 0.02f; fx[k].vz = (z - P.z) * 0.02f; fx[k].vy = drip ? -0.01f : 0.004f;   /* breath goes out the way you face */
        fx[k].life = drip ? 12 : 24;
        fx[k].c = drip ? RGB565(120, 160, 220) : RGB565(225, 230, 238);
        fxg[k] = (uint8_t)(4 + drip);
        return;
    }
}

void fx_smoke(int x, int y, int z, int wind)
{
    for (int k = 0; k < NFX; k++) {
        if (fx[k].life) continue;
        uint32_t h = hash4(x, y, z + k, 13);
        fx[k].x = (float)x + (float)(h & 15) * 0.06f; fx[k].y = (float)y; fx[k].z = (float)z + (float)(h >> 4 & 15) * 0.06f;
        fx[k].vx = (float)wind * 0.012f; fx[k].vz = 0; fx[k].vy = 0.05f + (float)(h >> 8 & 7) * 0.004f;
        fx[k].life = (uint8_t)(90 + (h >> 12) % 40);
        fx[k].c = h >> 16 & 1 ? RGB565(235, 235, 240) : RGB565(195, 195, 205);   /* puff_art's */
        fxg[k] = 3;
        return;
    }
}

/* A splash (fish.c: a jump, a strike, a fish landed): white-blue drops thrown up, falling back, in free bits only. */
void fx_splash(float x, float y, float z)
{
    for (int k = 0, n = 0; k < NFX && n < 4; k++) {
        if (fx[k].life) continue;
        uint32_t h = hash4((int)(x * 8) + k, (int)(y * 8), (int)(z * 8), 14);
        float a = (float)(h & 255) * (2 * PI_F / 256);
        fx[k].x = x; fx[k].y = y; fx[k].z = z;
        fx[k].vx = fcos(a) * 0.03f; fx[k].vz = fsin(a) * 0.03f;
        fx[k].vy = 0.08f + (float)(h >> 8 & 7) * 0.006f;
        fx[k].life = (uint8_t)(10 + (h >> 12) % 4);
        fx[k].c = k & 1 ? RGB565(235, 245, 255) : RGB565(170, 205, 235);
        fxg[k] = 0; n++;
    }
}

void fx_break(int x, int y, int z, int b)
{
    if (b <= AIR || b >= NBLOCK || b == WATER) return;
    for (int k = 0; k < NFX; k++) {
        uint32_t h = hash4(x * 7 + k, y, z, 9);
        float a = (float)(h & 255) * (2 * PI_F / 256);
        fx[k].x = (float)x + 0.5f; fx[k].y = (float)y + 0.5f; fx[k].z = (float)z + 0.5f;
        fx[k].vx = fcos(a) * (0.04f + (float)(h >> 8 & 15) * 0.003f);
        fx[k].vz = fsin(a) * (0.04f + (float)(h >> 8 & 15) * 0.003f);
        fx[k].vy = 0.09f + (float)(h >> 12 & 15) * 0.004f;
        fx[k].life = (uint8_t)(12 + (h >> 16) % 6);
        fx[k].c = TEXC(b, k & 1 ? 1 : 0, 2 + k % 4, 1 + (k * 3) % 6);
        fxg[k] = 0;
    }
}

static inline float wx_x(void) { return P.x; }
static inline float wx_y(void) { return P.y; }
static inline float wx_z(void) { return P.z; }
static void weather_tick(void)
{
    int px = ffloor(P.x), pz = ffloor(P.z);
    bool open = sky_at(px, ffloor(P.y) + 1, pz) <= SKY_R;   /* sky within reach: under a roof the rain is still seen falling outside; deep in a cave it is not */
    wx_on = open ? (uint8_t)climate_wet() : 0;
    wx_snow = climate_snowing();
    if (wx_on) wx_t++;
}

uint32_t weather_sig(void) { return wx_on ? (uint32_t)wx_t * 2654435761u ^ (uint32_t)wx_on << 1 ^ wx_snow : 0; }

/* A farmland's look is its water (world.c farm_wet: dark and rich when wet, pale and dusty when dry): the edit table looked up once a block, as a view of a field
   asks for the same block's pixels in a row. */
int farm_x, farm_y = -1, farm_z, farm_t;
uint32_t farm_ver;
static int farm_look(int x, int y, int z)
{
    if (x != farm_x || y != farm_y || z != farm_z || farm_ver != world_ver) { farm_x = x; farm_y = y; farm_z = z; farm_ver = world_ver; farm_t = farm_wet(x, y, z) ? 0 : 3; }
    return farm_t;
}

/* Rain and snow in the world, as Minecraft's and the real thing's: drops fall in the air round you, each in its own
 * block column from 12 blocks over your feet down to that column's top, slanted by the wind, and strike what is under
 * them with a splash. They are drawn over the finished view but only where no solid block is between them and the
 * eye, so a roof, a wall or a hill hides the ones behind it and a doorway shows the ones outside. A drop is a hash of
 * its column and the frame: no state. Lit by the cell it falls in, so at night rain shows by a torch. */
#define RAIN_R   8                                         /* columns each way from you */
#define RAIN_TOP 12                                        /* blocks over your feet the fall starts */

static bool rain_proj(float x, float y, float z, int *sx, int *sy, float *zc)
{
    float cx = x - cam.ex, cy = y - cam.ey, cz = z - cam.ez;
    float d = cx * cam.fx + cy * cam.fy + cz * cam.fz;
    if (d < 0.4f) return false;
    float ic = ((cx * cam.rx + cz * cam.rz) / d / cam.th + 1.0f) * (RW * 0.5f);
    float jc = (1.0f - (cx * cam.ux + cy * cam.uy + cz * cam.uz) / d / cam.tv) * (RH * 0.5f);
    *sx = (int)(ic * LK_SCALE); *sy = VY + (int)(jc * LK_SCALE); *zc = d;
    return *sx >= -4 && *sx < LK_VIEW_W + 4 && *sy >= VY - 40 && *sy < VY + LK_VIEW_H + 40;
}

static bool rain_seen(float x, float y, float z)           /* no solid block between the eye and the point */
{
    float dx = x - cam.ex, dy = y - cam.ey, dz = z - cam.ez;
    float ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, az = dz < 0 ? -dz : dz, m = ax > ay ? (ax > az ? ax : az) : (ay > az ? ay : az);
    int n = (int)(m * 2.0f) + 1;
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n;
        if (bflag[get(ffloor(cam.ex + dx * t), ffloor(cam.ey + dy * t), ffloor(cam.ez + dz * t))] & F_SOLID) return false;
    }
    return true;
}

/* a drop in open air is lit by the sky, never darker: light_at is 0 outside the loaded window and where sky light is cut off, which drew snow black */
static inline int sky_lit(int l) { return l < sky_S ? sky_S : l; }

static void rain_px(uint16_t *fb, int x, int y, int y0, int y1, uint16_t c, int a)
{
    if (x < 0 || x >= LK_VIEW_W || y < y0 || y >= y1 || y >= VY + LK_VIEW_H) return;
    uint16_t *q = &fb[y * SCREEN_W + VX + x];
    *q = blend565(*q, c, a > 32 ? 32 : a);   /* blend565 wraps to black past 32: near snow asked for 42 */
}

/* Which drops can show this frame, worked out once for all the frame's strips (cam_setup), as the screen draws a strip at a time and
 * each strip used to walk every drop: 2 bits a column of the square (wx_mask), and for the first WX_LIST of the drops that are left
 * the rows they touch, in 16-row steps (a nibble each, last 15 and over: wx_rows). A column wholly behind the eye (none of its
 * drops or splash is further than 0.4 along the view), or wholly to one side of it (its sideways pull beyond the half-width times the
 * furthest it can be, 1.1: the 4 px margin), is not drawn, so it is not worked out; nor is a drop that no row of the view shows, or
 * that a block hides. A strip then looks only at the drops whose rows reach it. */
#define WX_LIST 112
uint8_t wx_mask[((2 * RAIN_R + 1) * (2 * RAIN_R + 1) * 2 + 7) / 8];
uint8_t wx_rows[WX_LIST];                           /* low nibble: the first step, high: the last */
bool wx_masked;                                     /* the above are this frame's */

/* One drop of column (x, z), its q-th: drawn over rows y0..y1 when fb is not 0 (else only whether it shows at all, and which
 * rows: *r0..*r1). The finished picture is what it always was: the order of the tests changed, not what they test. */
static bool rain_drop(uint16_t *fb, int x, int z, int q, int y0, int y1, int top, float lean, int *r0, int *r1)
{
    uint32_t h = hash4(x, z, 7 + q, 0x4A1);
    int g = colh_at(x, z), d16 = (top - g) * 16;
    if (d16 <= 0) return false;
    int sp16 = wx_snow ? 1 : 9;                            /* sixteenths of a block a frame: rain 0.56, snow 0.06 */
    int cyc = d16 + (wx_snow ? 0 : 40), u = (int)(((uint32_t)wx_t * (uint32_t)sp16 + (h >> 8 & 1023) * 16u) % (uint32_t)cyc);
    int sx, sy, sx2, sy2;
    float zc, zc2;
    if (u < d16) {                                         /* falling */
        float y = (float)top - (float)u / 16.0f, off = lean * (y - (float)g), len = wx_snow ? 0.12f : 0.9f;
        float fx = (float)x + 0.5f + off + (wx_snow ? 0.4f * fsin((float)(wx_t + (int)(h >> 4 & 255)) * 0.07f) : 0.0f), fz = (float)z + 0.5f;
        if (!rain_proj(fx, y + len, fz, &sx, &sy, &zc) || sy >= y1) return false;           /* (its head under these rows: the tail is not worked out) */
        if (!rain_proj(fx + (wx_snow ? 0.0f : lean * len), y, fz, &sx2, &sy2, &zc2) || (sy2 < y0 && sy + 1 < y0)) return false;   /* (a drop is two rows at least: its head's second row can reach a strip its tail is above) */
        if (!rain_seen(fx, y + len * 0.5f, fz)) return false;
        if (!fb) { *r0 = sy < sy2 ? sy : sy2; *r1 = (sy > sy2 ? sy : sy2) + 2; return true; }
        uint16_t c = scale565(wx_snow ? RGB565(244, 246, 255) : RGB565(150, 172, 205), lk[sky_lit(light_at(ffloor(fx), ffloor(y), z))]);
        int a = zc < 5.0f ? 28 : zc < 11.0f ? 21 : 15;
        if (wx_snow) { rain_px(fb, sx, sy, y0, y1, c, a + 14); if (zc < 7.0f) rain_px(fb, sx + 1, sy, y0, y1, c, a + 14); return true; }
        int n = sy2 - sy < 2 ? 2 : sy2 - sy;
        for (int k = 0; k < n; k++) rain_px(fb, sx + (sx2 - sx) * k / n, sy + k, y0, y1, c, a);
        return true;
    }
    if (wx_snow) return false;
    {                                                      /* it strikes: a splash on the top of what is under it */
        int st = (u - d16) / 10;
        float fx = (float)x + 0.5f, fz = (float)z + 0.5f, gy = (float)g + 0.03f;
        if (!rain_proj(fx, gy, fz, &sx, &sy, &zc) || zc > 12.0f || sy + 1 < y0 || sy - 4 >= y1) return false;
        if (!rain_seen(fx, gy + 0.1f, fz)) return false;
        if (!fb) { *r0 = sy - 4; *r1 = sy + 1; return true; }
        uint16_t c = scale565(RGB565(170, 190, 215), lk[sky_lit(light_at(x, g, z))]);
        int w = zc < 6.0f ? 2 : 1;
        rain_px(fb, sx, sy - st, y0, y1, c, 20);
        if (st) { rain_px(fb, sx - w * st, sy, y0, y1, c, 14); rain_px(fb, sx + w * st, sy, y0, y1, c, 14); }
        return true;
    }
}

static inline int wx_step(int row) { row -= VY; return row < 0 ? 0 : row >> 4 > 15 ? 15 : row >> 4; }

static void weather_prep(void)
{
    wx_masked = false;
    if (!wx_on || cam.map) return;
    int dens = wx_snow ? wx_on * 120 / 255 : wx_on * 200 / 255;
    int top = ffloor(wx_y()) + RAIN_TOP, px = ffloor(wx_x()), pz = ffloor(wx_z());
    float lean = (float)climate_wind(pz) * (0.05f + 0.1f * (float)wx_on / 255.0f);
    float lean_a = lean < 0 ? -lean : lean, fxa = cam.fx < 0 ? -cam.fx : cam.fx, fza = cam.fz < 0 ? -cam.fz : cam.fz;
    float rxa = cam.rx < 0 ? -cam.rx : cam.rx, rza = cam.rz < 0 ? -cam.rz : cam.rz;
    int i = 0, li = 0;
    for (int dz = -RAIN_R; dz <= RAIN_R; dz++) for (int dx = -RAIN_R; dx <= RAIN_R; dx++, i += 2) {
        int x = px + dx, z = pz + dz;
        int m = 0;
        if (in_window(x, z)) {
            int g0 = colh_at(x, z);
            float lo = (float)g0, hi = (float)(top + 1);
            float slack = 0.9f + lean_a * (hi - lo + 1.0f);   /* (its width, the snow's sway, the wind's lean) */
            float cx = (float)x + 0.5f - cam.ex, cz = (float)z + 0.5f - cam.ez;
            float dmax = cx * cam.fx + cz * cam.fz + slack * (fxa + fza) + ((cam.fy > 0 ? hi : lo) - cam.ey) * cam.fy;
            float uc = cx * cam.rx + cz * cam.rz, su = slack * (rxa + rza), lim = cam.th * 1.1f * dmax;
            if (dmax >= 0.4f && uc - su <= lim && uc + su >= -lim)
                for (int q = 0; q < 2; q++) {
                    if ((int)(hash4(x, z, 7 + q, 0x4A1) & 255) >= dens) continue;
                    int r0, r1;
                    if (!rain_drop(0, x, z, q, -100000, 100000, top, lean, &r0, &r1)) continue;
                    if (r1 < VY || r0 >= VY + LK_VIEW_H) continue;    /* no row of the view */
                    m |= 1 << q;
                    if (li < WX_LIST) wx_rows[li] = (uint8_t)(wx_step(r0) | wx_step(r1) << 4);
                    li++;
                }
        }
        for (int q = 0; q < 2; q++) { if (m >> q & 1) wx_mask[(i + q) >> 3] |= (uint8_t)(1 << ((i + q) & 7)); else wx_mask[(i + q) >> 3] &= (uint8_t)~(1 << ((i + q) & 7)); }
    }
    wx_masked = true;
}

void view_weather(uint16_t *fb, int y0, int y1)
{
    if (!wx_on || cam.map) return;
    if (!wx_masked) weather_prep();
    int top = ffloor(wx_y()) + RAIN_TOP, px = ffloor(wx_x()), pz = ffloor(wx_z());
    float lean = (float)climate_wind(pz) * (0.05f + 0.1f * (float)wx_on / 255.0f);   /* blocks across for each block fallen */
    int s0 = wx_step(y0), s1 = wx_step(y1 - 1), mi = 0, li = 0;
    for (int dz = -RAIN_R; dz <= RAIN_R; dz++) for (int dx = -RAIN_R; dx <= RAIN_R; dx++, mi += 2) {
        if (!(wx_mask[mi >> 3] >> (mi & 7) & 3)) continue;
        int x = px + dx, z = pz + dz;
        for (int q = 0; q < 2; q++) {                      /* two drops a column, out of step */
            if (!(wx_mask[(mi + q) >> 3] >> ((mi + q) & 7) & 1)) continue;
            if (li < WX_LIST) { int r = wx_rows[li++]; if ((r >> 4) < s0 || (r & 15) > s1) continue; } else li++;
            rain_drop(fb, x, z, q, y0, y1, top, lean, 0, 0);
        }
    }
}

void fx_tick(void)
{
    weather_tick();
    for (int k = 0; k < NFX; k++) {
        if (!fx[k].life) continue;
        fx[k].life--;
        if (fxg[k] == 1) {                                      /* a gift: the hop settles into a flight to your chest */
            fx[k].x += (P.x - fx[k].x) * 0.16f + fx[k].vx;
            fx[k].y += (P.y + 1.1f - fx[k].y) * 0.16f + fx[k].vy;
            fx[k].z += (P.z - fx[k].z) * 0.16f + fx[k].vz;
            fx[k].vx *= 0.8f; fx[k].vy *= 0.8f; fx[k].vz *= 0.8f;
            continue;
        }
        if (fxg[k] == 2 || fxg[k] == 6) { fx[k].y += fx[k].vy; continue; }   /* a glint rises */
        if (fxg[k] == 3) { fx[k].x += fx[k].vx; fx[k].y += fx[k].vy; continue; }   /* smoke rises and leans */
        if (fxg[k] >= 4) { fx[k].x += fx[k].vx; fx[k].y += fx[k].vy; fx[k].z += fx[k].vz; fx[k].vy -= fxg[k] == 5 ? 0.006f : 0; continue; }   /* breath drifts out, a drip falls */
        fx[k].vy -= 0.02f;
        float nx = fx[k].x + fx[k].vx, ny = fx[k].y + fx[k].vy, nz = fx[k].z + fx[k].vz;
        if (bflag[get(ffloor(nx), ffloor(ny), ffloor(nz))] & F_SOLID) { fx[k].vx = fx[k].vz = 0; fx[k].vy = 0; continue; }   /* landed */
        fx[k].x = nx; fx[k].y = ny; fx[k].z = nz;
    }
}

uint32_t fx_sig(void)
{
    uint32_t h = 0;
    for (int k = 0; k < NFX; k++)
        if (fx[k].life) {                                   /* (mixed a part at a time: a sum let a drip's step down cancel its life's tick, and the view kept the old drip) */
            const uint32_t p[4] = {(uint32_t)(int)(fx[k].x * 16), (uint32_t)(int)(fx[k].y * 16), (uint32_t)(int)(fx[k].z * 16), fx[k].life};
            for (int i = 0; i < 4; i++) h = (h ^ p[i]) * 16777619u;
        }
    return h;
}

static void add_pal(float x, float y, float z, float sw, float sh, const uint8_t *px, int w, int h, const uint16_t *c, int nc, bool glow, uint16_t rim);
static void add_shape(float x, float y, float z, float sw, float sh, const uint8_t *px, int w, int h, uint16_t c, bool glow)   /* a flat shape of one colour, sw x sh blocks */
{
    add_pal(x, y, z, sw, sh, px, w, h, &c, 1, glow, 0);
}
/* A tiny one found at a glance (LIFE.md, the readability pass): its mask (1 the body, 2 an eye, wings, a shine) with a
   rim one ray pixel wide round it on the screen, outside the body (mob_px). The rim is the body's own colour at a third (a
   shade-matched outline, not black): it parts the body from any ground and doubles the pixels a speck covers. */
static void add_rim(float x, float y, float z, float sw, float sh, const uint8_t *px, int w, int h, uint16_t c, uint16_t c2)
{
    const uint16_t pal[2] = {c, c2};
    add_pal(x, y, z, sw, sh, px, w, h, pal, 2, false, scale565(c, 4));
}
bool pal_half;                      /* the next add_pal is see-through (add_webs) */
bool pal_far;                       /* HOTEL: the next add_pal may be past LK_MAX_DIST (the stairs-up beam) */
static void add_pal(float x, float y, float z, float sw, float sh, const uint8_t *px, int w, int h, const uint16_t *c, int nc, bool glow, uint16_t rim)   /* texel i + 1 in colour c[i]; a rim if not 0 */
{
    float cx = x - cam.ex, cy = y - cam.ey, cz = z - cam.ez;
    float zc = cx * cam.fx + cy * cam.fy + cz * cam.fz;
    if (cam.map || zc < 0.3f || (zc > (float)LK_MAX_DIST && !pal_far)) return;
    float ic = ((cx * cam.rx + cz * cam.rz) / zc / cam.th + 1.0f) * (RW * 0.5f);
    float jc = (1.0f - (cx * cam.ux + cy * cam.uy + cz * cam.uz) / zc / cam.tv) * (RH * 0.5f);
    float hw = sw * 0.5f / zc * (RW * 0.5f) / cam.th, hh = sh * 0.5f / zc * (RW * 0.5f) / cam.th;
    if (hw < 0.5f * (float)w) { hh *= 0.5f * (float)w / hw; hw = 0.5f * (float)w; }   /* at least a pixel a texel */
    if (rim && hh < 0.5f * (float)h) hh = 0.5f * (float)h;   /* a tiny one's every row too: its eye, its wings */
    if (ic + hw < 0 || ic - hw > RW || jc + hh < 0 || jc - hh > RH) return;
    vis_t v;
    memset(&v, 0, sizeof v);
    v.i0 = ic - hw; v.i1 = ic + hw; v.j0 = jc - hh; v.j1 = jc + hh;
    v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1; v.jj0 = ffloor(v.j0); v.jj1 = ffloor(v.j1) + 1;
    if (pal_half) v.flip |= VIS_HALF;
    v.w = w; v.h = h; v.px = px; v.su = (float)w / (v.i1 - v.i0); v.sv = (float)h / (v.j1 - v.j0);
    v.t = (int)(zc * ONE);
    int fog = fog_of(v.t), lv = light_at(ffloor(x), ffloor(y), ffloor(z)), l = lk[lv]; if (lv > 0 && l < 18) l = 18;   /* an eye in the dark takes a small thing at the least the ground's light (the sprite at lk 5 was blacker than its ground) */
    for (int i = 0; i < nc; i++) {
        uint16_t col = glow ? c[i] : (uint16_t)(scale565(c[i], l) + (lv > 0 ? moon_add[l] : 0));   /* in the dim a small one takes the same moon-blue add the ground does, so a dark body is not blacker than its ground */
        v.pal[i + 1] = fog ? blend565(col, cam.fogc, fog) : col;
    }
    if (rim) {
        rim = scale565(rim, l);
        v.pal[7] = fog ? blend565(rim, cam.fogc, fog) : rim;
        v.flip |= VIS_RIM; v.ii0--; v.ii1++; v.jj0--; v.jj1++;
    }
    push_vis(&v);
}
static void add_dot(float x, float y, float z, float s, uint16_t c) { add_shape(x, y, z, s, s, dot_px, 1, 1, c, false); }

#ifdef LK_HOTEL
/* HOTEL's creature: a body grown from the seed, the floor, the room and the kind (games/hotel/body.c), 0.7..1.2 wide and 1.5..1.9 tall, with one to
   three eyes that glow: it is found at the edge of the lamp's light; they fade out with distance, and none is drawn past 12 blocks. */
static void add_hotel_creatures(void)
{
    for (int i = 0; i < hotel_ncreature(); i++) {
        const hcreature_t *c = hotel_creature(i);
        const hbody_t *hb = hotel_body_get(hotel_seed(), hotel_floor(), c->slot, hotel_body_kind_key(c->k.n, c->k.sense, c->k.mode));
        float x = c->x, z = c->z, w = hb->wd * 0.1f, h = hb->ht * 0.1f;
        float lx = 0.0f, lz = 0.0f;                           /* a creature that senses something leans to it (or from it); idle, it stands straight */
        if (c->state == CS_PULL || c->state == CS_FEAR) {
            float ax = c->tx - c->x, az = c->tz - c->z, al = sqrtf(ax * ax + az * az);
            if (al > 0.3f) { lx = ax / al; lz = az / al; }
        }
        x += lx * 0.12f; z += lz * 0.12f;
        uint16_t pal[3];
        for (int k = 0; k < 3; k++) pal[k] = RGB565(hb->rgb[k + 1][0], hb->rgb[k + 1][1], hb->rgb[k + 1][2]);
        float dx = cam.ex - x, dz = cam.ez - z, d = sqrtf(dx * dx + dz * dz);
        add_pal(x, (float)HOTEL_FY + h * 0.5f, z, w, h, hb->px, HBODY_W, HBODY_H, pal, 3, false, RGB565(hb->rgb[0][0], hb->rgb[0][1], hb->rgb[0][2]));
        if (d > 12.0f || d < 0.3f) continue;
        float k = 0.12f / d;                                  /* the eyes a little toward you, so they are in front of the face */
        uint16_t pale = scale565(RGB565(236, 232, 190), 31 - (int)(d * 2.0f));
        add_pal(x + dx * k + lx * 0.22f, (float)HOTEL_FY + h * 0.5f, z + dz * k + lz * 0.22f, w, h, hb->eye, HBODY_W, HBODY_H, &pale, 1, true, 0);   /* (and further the way it leans: it looks) */
    }
    /* the friends: a grown body at his place with his lamp over his head; down, he lies flat and his lamp is out; standing by a decoy (the lure),
       a pale mote hangs over him */
    for (int c = 1; c < hteam_n(); c++) {
        hparty_view_t pv;
        if (!hparty_view(c, &pv)) continue;
        const hbody_t *fb = hotel_friend_body(hotel_seed(), hotel_floor(), pv.player);
        uint16_t fp[3];
        for (int k = 0; k < 3; k++) fp[k] = RGB565(fb->rgb[k + 1][0], fb->rgb[k + 1][1], fb->rgb[k + 1][2]);
        float h = fb->ht * 0.1f, w = fb->wd * 0.1f;
        uint16_t rimc = RGB565(fb->rgb[0][0], fb->rgb[0][1], fb->rgb[0][2]);
        if (pv.down) add_pal(pv.x, (float)HOTEL_FY + w * 0.3f, pv.z, h, w * 0.6f, fb->px, HBODY_W, HBODY_H, fp, 3, false, rimc);
        else {
            add_pal(pv.x, (float)HOTEL_FY + h * 0.5f, pv.z, w, h, fb->px, HBODY_W, HBODY_H, fp, 3, false, rimc);
            if (pv.lamp) add_dot(pv.x, (float)HOTEL_FY + h + 0.25f, pv.z, 0.28f, RGB565(255, 214, 120));
            if (pv.tend) add_dot(pv.x, (float)HOTEL_FY + h + 0.65f, pv.z, 0.22f, RGB565(170, 230, 255));
        }
    }
    /* cause and effect (games/hotel/cue.c): a ring on the floor where a tool landed, and a faint beam over the stairs up */
    {
        static const uint16_t rc[5][3] = {{255, 240, 170}, {170, 212, 255}, {150, 224, 110}, {244, 112, 70}, {214, 172, 100}};
        for (int i = 0; i < HC_RINGS; i++) {
            hcue_ring_t r;
            if (!hotel_cue_ring_get(i, &r)) continue;
            float rad = 0.4f + 0.075f * (float)r.age;
            uint16_t col = scale565(RGB565(rc[r.kind][0], rc[r.kind][1], rc[r.kind][2]), 31 - r.age * 20 / HC_RING_LIFE);
            for (int a = 0; a < 16; a++) {
                float an = (float)a * (6.2831853f / 16.0f);
                float qx = r.x + cosf(an) * rad, qz = r.z + sinf(an) * rad, qd = sqrtf((qx - cam.ex) * (qx - cam.ex) + (qz - cam.ez) * (qz - cam.ez));
                float sz = 0.1f + 0.04f * qd;               /* a dot grows with its distance, so the ring is as thin near as far */
                add_shape(qx, (float)HOTEL_FY + 0.1f, qz, sz > 0.5f ? 0.5f : sz, sz > 0.5f ? 0.5f : sz, dot_px, 1, 1, col, true);
            }
            float cd = sqrtf((r.x - cam.ex) * (r.x - cam.ex) + (r.z - cam.ez) * (r.z - cam.ez)), sw = 0.05f + 0.02f * cd;
            if (r.age < HC_RING_LIFE / 2) add_shape(r.x, (float)HOTEL_FY + 0.4f + 0.03f * (float)r.age, r.z, sw > 0.35f ? 0.35f : sw, sw > 0.35f ? 0.8f : sw * 2.3f, dot_px, 1, 1, col, true);   /* a spark where it landed (a ring in a narrow hall is mostly wall) */
        }
        if (hotel_cue_beam()) {
            pal_half = true;
            pal_far = true;
            add_shape((float)HOTEL_UP_X + 0.5f, (float)HOTEL_FY + 1.5f, (float)HOTEL_UP_Z + 0.5f, 0.5f, 3.0f, dot_px, 1, 1, RGB565(255, 226, 150), true);
            pal_far = false;
        }
        if (hotel_locker_open()) {                   /* the locker pulses, a warm glow over its block, until you leave the lobby: found by looking, never opens by itself */
            int ph = hotel_frames() % 60, up = ph < 30 ? ph : 60 - ph;   /* (a breath a 2 s) */
            add_shape(0.5f, (float)HOTEL_FY + 2.4f, -4.0f, 0.35f + 0.012f * (float)up, 0.35f + 0.012f * (float)up, dot_px, 1, 1, scale565(RGB565(255, 214, 120), 14 + up / 2), true);
        }
        pal_half = false;
    }
    /* the loot on the floors: a small thing in the colour of the signal it gives (metal grey, food green, a shiny thing pale and glowing, a warm thing red) */
    static const uint8_t thing[16] = {0, 1, 1, 0,  1, 2, 1, 1,  1, 1, 1, 1,  0, 1, 1, 0};
    static const uint16_t pal[NSENSE][2] = {{RGB565(235, 225, 140), RGB565(255, 255, 230)}, {RGB565(150, 154, 166), RGB565(220, 224, 232)},
                                            {RGB565(120, 170, 70), RGB565(190, 220, 120)}, {RGB565(210, 80, 60), RGB565(255, 170, 110)}};
    for (int sl = 0; sl < HOTEL_ROOMS; sl++)
        for (int i = 0; i < hotel_loot_n(sl); i++) {
            hloot_t l;
            if (hotel_loot_taken(sl, i) || !hotel_loot(sl, i, &l)) continue;
            float dx = cam.ex - l.x, dz = cam.ez - l.z;
            if (dx * dx + dz * dz > 14.0f * 14.0f) continue;
            add_pal(l.x, (float)HOTEL_FY + 0.18f, l.z, 0.36f, 0.36f, thing, 4, 4, pal[l.sense], 2, l.sense == SN_L, 0);
        }
}
#endif

/* A point's place on the screen (ui.c: a fishing line's end): false if behind or off the view. */
bool render_project(float x, float y, float z, int *sx, int *sy)
{
    float cx = x - cam.ex, cy = y - cam.ey, cz = z - cam.ez;
    float zc = cx * cam.fx + cy * cam.fy + cz * cam.fz;
    if (cam.map || zc < 0.3f) return false;
    float ic = ((cx * cam.rx + cz * cam.rz) / zc / cam.th + 1.0f) * (RW * 0.5f);
    float jc = (1.0f - (cx * cam.ux + cy * cam.uy + cz * cam.uz) / zc / cam.tv) * (RH * 0.5f);
    if (ic < -RW || ic > 2 * RW || jc < -RH || jc > 2 * RH) return false;
    *sx = VX + (int)(ic * LK_SCALE); *sy = VY + (int)(jc * LK_SCALE);
    return true;
}

/* Fish (fish.c): a rise's ring lying on the water (drawn as tall as the water is seen from your eye, by its size on
   the screen: a ring, a smaller ring, a dash), the bob (a red top on a white float, dipping), a fish on the line (its
   dark shape under the water, or silver in a jump), and the fish seen in clear water (a dark fish shape by its
   heading across the view, end on an oval, far a dash, too far none; a school of small ones a scatter of dashes).
   Before small life: dropped after it. */
/* The raft afloat (raft.c): five boards side by side, 2 x 0.5 blocks, a flat sprite at the water's face; a rider sits in it and
   sees none (it is under the eye). One add_pal a frame, and none with no raft. */
#ifdef LK_COOP
/* Your friend asleep: their head on the pillow and the blanket over them, on the one block of the bed (they have not moved). */
static void add_sleeper(int x, int y, int z)
{
    static const uint8_t head[36] = {0,1,1,1,1,0, 1,1,1,1,1,1, 1,2,2,2,2,1, 1,2,3,2,3,1, 1,2,2,2,2,1, 0,1,2,2,1,0};
    static const uint8_t bump[48] = {0,0,0,1,1,1,0,0,0,0,0,0, 0,1,1,1,1,1,1,1,1,0,0,0, 1,1,1,1,1,1,1,1,1,1,1,0, 2,2,2,2,2,2,2,2,2,2,2,2};
    const uint8_t *hood = hood_rgb(coop_peer_hood());
    uint16_t face[3] = {RGB565(hood[0], hood[1], hood[2]), RGB565(235, 190, 150), RGB565(40, 30, 30)};
    uint16_t cover[2] = {RGB565(hood[0] * 3 / 5, hood[1] * 3 / 5, hood[2] * 3 / 5), RGB565(235, 232, 220)};
    int hx, hz; bed_head(get(x, y, z), &hx, &hz);
    float cx = (float)x + 0.5f, cz = (float)z + 0.5f, top = (float)y + 0.5f;
    add_pal(cx + 0.28f * (float)hx, top + 0.19f, cz + 0.28f * (float)hz, 0.38f, 0.38f, head, 6, 6, face, 3, false, 0);
    add_pal(cx - 0.14f * (float)hx, top + 0.1f, cz - 0.14f * (float)hz, 0.66f, 0.22f, bump, 12, 4, cover, 2, false, 0);
}
#endif
static void add_fish(void)
{
    static const uint8_t ring4[12] = {0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0}, two[2] = {1, 1},
        body[18] = {0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 1}, shade[12] = {0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1},
        dash[3] = {1, 1, 1},
        fish7[2][21] = {{1, 0, 0, 1, 1, 1, 0,  0, 1, 1, 1, 1, 1, 1,  1, 0, 0, 1, 1, 1, 0},    /* swimming right: the tail's fork behind */
                        {0, 1, 1, 1, 0, 0, 1,  1, 1, 1, 1, 1, 1, 0,  0, 1, 1, 1, 0, 0, 1}},
        school[3][2][32] = {   /* 3, 4, 5 small ones, swimming right and left */
            {{0, 0, 0, 0, 0, 1, 1, 0,  0, 1, 1, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 1, 1, 0, 0, 0},
             {0, 1, 1, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 1, 1, 0,  0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 1, 1, 0, 0, 0}},
            {{0, 0, 0, 0, 0, 1, 1, 0,  1, 1, 0, 0, 0, 0, 0, 0,  0, 0, 0, 1, 1, 0, 0, 0,  0, 0, 0, 0, 0, 0, 1, 1},
             {0, 1, 1, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 1, 1,  0, 0, 0, 1, 1, 0, 0, 0,  1, 1, 0, 0, 0, 0, 0, 0}},
            {{0, 0, 0, 1, 1, 0, 1, 1,  1, 1, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 1, 1, 0, 0,  0, 1, 1, 0, 0, 0, 1, 1},
             {1, 1, 0, 1, 1, 0, 0, 0,  0, 0, 0, 0, 0, 0, 1, 1,  0, 0, 1, 1, 0, 0, 0, 0,  1, 1, 0, 0, 0, 1, 1, 0}}};
    fish_see_t o;
    for (int i = 0; i < FISH_SEE; i++) {
        if (!fish_see(i, &o)) continue;
        float dx = o.x - cam.ex, dy = cam.ey - o.y, dz = o.z - cam.ez, d = sqrtf(dx * dx + dy * dy + dz * dz) + 1e-3f;
        float el = dy / d;                 /* how far down you look at it: a flat thing's height on the screen */
        if (el < 0.12f) el = 0.12f;
        if (el > 1) el = 1;
        if (o.kind == FV_RING) {
            float px = o.s / d * (RW * 0.5f) / cam.th;   /* its width in rays */
            uint16_t c = o.look > 24 ? RGB565(220, 235, 245) : RGB565(150, 180, 200);   /* young bright, old (the last half of its 48 frames) faded */
            float y = o.y + o.s * el * 0.5f;   /* (upright: lifted its half height, or the water hides its near half) */
            if (px >= 6) add_shape(o.x, y, o.z, o.s, o.s * el, ring8, 8, 3, c, false);
            else if (px >= 3) add_shape(o.x, y, o.z, o.s, o.s * el, ring4, 4, 3, c, false);
            else add_shape(o.x, y, o.z, o.s, o.s * el, two, 2, 1, c, false);
        } else if (o.kind == FV_BOB) {
            add_dot(o.x, o.y + 0.13f, o.z, 0.2f, RGB565(230, 40, 30));
            add_dot(o.x, o.y, o.z, 0.17f, RGB565(240, 240, 235));
        } else if (o.kind == FV_FISH) add_shape(o.x, o.y, o.z, o.s, o.s * 0.5f, body, 6, 3, RGB565(200, 210, 215), false);
        else if (o.kind == FV_TADS) {      /* tadpoles: a cloud of black dots in the warm shallows, wriggling (two frames) */
            static const uint8_t tads[2][40] = {
                {0, 1, 0, 0, 0, 1, 0, 0,  0, 0, 0, 1, 0, 0, 0, 1,  1, 0, 1, 0, 0, 1, 0, 0,  0, 0, 0, 0, 1, 0, 0, 1,  0, 1, 0, 0, 0, 0, 1, 0},
                {1, 0, 0, 0, 1, 0, 0, 0,  0, 0, 1, 0, 0, 0, 1, 0,  0, 1, 0, 0, 1, 0, 0, 1,  0, 0, 0, 1, 0, 0, 1, 0,  1, 0, 0, 0, 0, 1, 0, 0}};
            float px = o.s / d * (RW * 0.5f) / cam.th, h = o.s * 0.6f * (el > 0.45f ? el : 0.45f);
            if (px < 8) continue;          /* (too far to read: not shown as noise) */
            add_shape(o.x, o.y + h * 0.5f, o.z, o.s, h, tads[o.dir & 1], 8, 5, RGB565(14, 16, 12), false);
        }
        else if (o.kind == FV_STRIDER) {   /* a water strider: a dark body on long legs, a pale dimple under each foot (two frames: the legs shift) */
            static const uint8_t legs[2][117] = {   /* 1 body and legs, 2 the pale dimple round each foot (two feet step between the frames) */
                {0, 2, 2, 2, 0, 0, 0, 0, 0, 2, 2, 2, 0,
                 0, 2, 1, 2, 0, 0, 0, 0, 0, 2, 1, 2, 0,
                 0, 2, 2, 1, 0, 0, 1, 0, 0, 1, 2, 2, 0,
                 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0,
                 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0,
                 0, 2, 2, 1, 0, 0, 1, 0, 0, 1, 2, 2, 0,
                 0, 2, 1, 2, 0, 0, 0, 0, 0, 2, 1, 2, 0,
                 0, 2, 2, 2, 0, 0, 0, 0, 0, 2, 2, 2, 0},
                {0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 0,
                 0, 2, 2, 2, 0, 0, 0, 0, 0, 2, 1, 2, 0,
                 0, 2, 1, 2, 0, 0, 1, 0, 0, 1, 2, 2, 0,
                 0, 2, 2, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0,
                 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 0,
                 0, 2, 2, 1, 0, 0, 1, 0, 0, 2, 1, 2, 0,
                 0, 2, 1, 2, 0, 0, 0, 0, 0, 2, 2, 2, 0,
                 0, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
            static const uint16_t spal[2] = {RGB565(18, 18, 14), RGB565(196, 220, 228)};
            float px = o.s / d * (RW * 0.5f) / cam.th, h = o.s * 0.5f * (el > 0.45f ? el : 0.45f);
            if (px < 5) continue;
            add_pal(o.x, o.y + h * 2.0f, o.z, o.s * 1.4f, h * 4.0f, legs[o.dir & 1], 13, 9, spal, 2, false, 0);
        } else if (o.kind == FV_CRAY) {    /* a crayfish on the bed by its stone: a rust body, two claws (one lifted now and then) */
            static const uint8_t cray[2][102] = {   /* seen from the side, claws forward (left): 1 body, 2 claws and tail fan, 3 feelers, 4 the segment lines and legs (a claw opens in the second) */
                {3, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 4, 1, 4, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 4, 1, 4, 1, 2, 2, 2, 2, 0, 2, 0, 4, 0, 4, 0, 4, 0, 4, 0, 0, 0, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
                {0, 3, 3, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 4, 1, 4, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 4, 1, 4, 1, 2, 2, 2, 2, 0, 2, 0, 4, 0, 4, 0, 4, 0, 4, 0, 0, 0, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                stone[10] = {0, 1, 1, 1, 0,  1, 1, 1, 1, 1};
            static const uint16_t cpal[4] = {RGB565(176, 70, 40), RGB565(212, 100, 54), RGB565(214, 170, 130), RGB565(112, 40, 24)};
            float px = o.s / d * (RW * 0.5f) / cam.th, h = o.s * 0.5f * (el > 0.45f ? el : 0.45f);
            if (px < 5) continue;
            add_shape(o.x - cam.rx * o.s * 0.9f, o.y + h * 0.35f, o.z - cam.rz * o.s * 0.9f, o.s * 0.7f, h * 0.7f, stone, 5, 2, RGB565(150, 160, 160), false);
            add_pal(o.x, o.y + o.s * 0.35f, o.z, o.s * 1.8f, o.s * 0.7f, cray[o.dir & 1], 17, 6, cpal, 4, false, 0);
        }
        else if (o.kind == FV_SWIM || o.kind == FV_SCHOOL || o.kind == FV_BLIND) {   /* fish seen in clear water: dark, paler the deeper (a cave's blind ones: white) */
            uint16_t c = o.kind == FV_BLIND ? RGB565(238, 212, 214) : (o.look & 15) == 1 ? RGB565(20, 30, 32) : RGB565(34, 50, 56);
            float a = (float)o.dir * (6.2832f / 256), hx = fcos(a), hz = fsin(a);
            float side = hx * cam.rx + hz * cam.rz;   /* its heading across the view: +1 swimming right */
            if (o.kind == FV_SCHOOL) {
                float px = o.s / d * (RW * 0.5f) / cam.th;
                if (px < 7) continue;      /* (too far to read as fish: not shown as noise) */
                int n = (o.look >> 4) - 3;
                if (n < 0) n = 0;
                if (n > 2) n = 2;
                if (px >= 24) {            /* near: each one a small fish of its own, round the school's middle */
                    for (int m = 0; m < n + 3; m++) {
                        float b = (float)((o.seed * 7 + m * 89) & 255) * (6.2832f / 256), r = 0.12f + 0.3f * (float)((o.seed + m * 53) & 7) / 7;
                        float fw = 0.22f * (0.35f + 0.65f * fabsf(side)), fh = 0.11f * (el > 0.45f ? el : 0.45f);
                        add_shape(o.x + r * fcos(b) * o.s, o.y + fh * 0.5f, o.z + r * fsin(b) * o.s, fw, fh, fabsf(side) < 0.4f ? shade : fish7[side < 0], fabsf(side) < 0.4f ? 6 : 7, fabsf(side) < 0.4f ? 2 : 3, c, false);
                    }
                    continue;
                }
                add_shape(o.x, o.y + o.s * 0.3f * (el > 0.45f ? el : 0.45f), o.z, o.s, o.s * 0.6f * (el > 0.45f ? el : 0.45f), school[n][side < 0], 8, 4, c, false);
            } else {
                float across = fabsf(side), w = o.s * (0.35f + 0.65f * across), h = o.s * 0.5f * (el > 0.45f ? el : 0.45f);
                float px = w / d * (RW * 0.5f) / cam.th;
                if (px < 2.5f) continue;
                if (across < 0.4f && o.kind != FV_BLIND) add_shape(o.x, o.y + h * 0.5f, o.z, w, h, shade, 6, 2, c, false);   /* end on */
                else if (px >= 6 * (o.kind == FV_BLIND ? 0.6f : 1.0f) && o.kind == FV_BLIND) {   /* a spindle with a forked tail, pale pink-white, no eye */
                    static const uint8_t blindr[36] = {1, 1, 0, 0, 1, 1, 1, 0, 0,  0, 1, 1, 1, 1, 1, 1, 1, 1,  0, 1, 1, 1, 1, 1, 1, 1, 1,  1, 1, 0, 0, 1, 1, 1, 0, 0},
                        blindl[36] = {0, 0, 1, 1, 1, 0, 0, 1, 1,  1, 1, 1, 1, 1, 1, 1, 1, 0,  1, 1, 1, 1, 1, 1, 1, 1, 0,  0, 0, 1, 1, 1, 0, 0, 1, 1};
                    add_shape(o.x, o.y + h * 0.5f, o.z, (w < o.s * 0.8f ? o.s * 0.8f : w) * 1.15f, h * 1.2f, side < 0 ? blindl : blindr, 9, 4, c, false);
                }
                else if (px >= 6) add_shape(o.x, o.y + h * 0.5f, o.z, w, h, fish7[side < 0], 7, 3, c, false);
                else add_shape(o.x, o.y + h * 0.5f, o.z, w, h * 0.6f, dash, 3, 1, c, false);
            }
        } else {                             /* under the face: a dark shape, and running, the white of its wake */
            float w = o.s * 1.5f > 0.6f ? o.s * 1.5f : 0.6f;
            float h = w * 0.5f * (el > 0.35f ? el : 0.35f);
            add_shape(o.x, o.y + h * 0.5f, o.z, w, h, shade, 6, 2, RGB565(25, 40, 45), false);
            if (o.look) add_shape(o.x, o.y + w * 0.7f * el + 0.01f, o.z, w * 1.4f, w * 1.4f * el, ring4, 4, 3, RGB565(220, 235, 245), false);
        }
    }
}

/* An otter (small.c): swimming, only its head and back out, a V of wake behind; hauled out on the bank, long and low, a fish in its mouth.
   Texels: 1 the brown coat, 2 the pale throat, 3 the eye, 4 the wake, 5 the darker tail and legs, 6 the fish. Two frames and both ways round
   (it faces where it goes). Cold: a function of its own. */
static const int8_t d4o[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
static __attribute__((noinline)) void add_otter(const small_see_t *o, float L, uint16_t c, uint16_t c2)
{
    static const uint8_t bank[2][2][147] = {
        {{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 0, 0, 0, 5, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 3, 0, 0, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 0, 6, 6, 0, 0, 5, 5, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 6, 6, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0},
 {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 0, 0, 0, 0, 0, 0, 5, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 0, 1, 0, 0, 0, 5, 5, 5, 5, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 0, 6, 6, 0, 0, 5, 5, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 6, 6, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0}},
        {{0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 5, 0, 0, 0, 6, 6, 0, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 0, 6, 6, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 5, 5, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0},
 {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 5, 0, 0, 0, 6, 6, 0, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 5, 5, 5, 5, 0, 0, 6, 6, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 5, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0}}};
    const uint16_t pal[6] = {c, c2, RGB565(14, 10, 8), RGB565(176, 208, 224), scale565(c, 24), RGB565(196, 204, 212)};
    float hx, hz;
    int d = o->look >> 4;
    if (o->medium == LM_GROUND) { hx = (float)(d4o[d & 3][0]); hz = (float)(d4o[d & 3][1]); }
    else { hx = (float)((d & 3) - 1); hz = (float)((d >> 2 & 3) - 1); }
    int fl = hx * cam.rx + hz * cam.rz < -0.01f, fr = o->wing == 2;
    if (o->medium == LM_GROUND) {
        float sw = L * 1.5f, sh = sw * 7.0f / 21.0f;
        add_pal(o->x, o->y + sh * 0.5f, o->z, sw, sh, bank[fl][fr], 21, 7, pal, 6, false, scale565(c, 4));
    } else {
        /* it swims low: a dome of head, the eye, a line of back and a tip of tail, its belly under the water, a ripple under them (texels as above;
           [facing right, left][frame]; the sprites are kept until the frame is drawn, so these are constants) */
        static const uint8_t sbody[2][2][64] = {{{0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,3,1,1,0,0,1,1,1,1,1,1,1,1,1,1,1,1,2,1,5,5,1,1,1,1,1,1,1,1,1,1,1,2,2,1},{0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,5,0,1,1,1,1,1,1,1,1,1,1,1,3,1,1,0,0,1,1,1,1,1,1,1,1,1,1,1,1,2,1,0,1,1,1,1,1,1,1,1,1,1,1,1,2,2,1}},{{0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,1,1,3,1,1,1,1,1,1,1,1,1,1,1,0,0,1,2,1,1,1,1,1,1,1,1,1,1,1,1,0,0,1,2,2,1,1,1,1,1,1,1,1,1,1,1,5,5},{0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,1,1,3,1,1,1,1,1,1,1,1,1,1,1,0,5,1,2,1,1,1,1,1,1,1,1,1,1,1,1,0,0,1,2,2,1,1,1,1,1,1,1,1,1,1,1,1,0}}},
            swake[2][2][768] = {{{0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,4,4,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}},{{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,0,0,0,0,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,0,0,4,4,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}}};
        const uint16_t wpal[6] = {scale565(c, 86), c2, pal[2], pal[3], pal[4], pal[5]};   /* (wet fur reads lighter than the water) */
        float sw = L * 2.6f, bh = sw * 4.0f / 16.0f, wh = sw * 2.0f / 16.0f;
        add_pal(o->x + (fl ? 0.5f : -0.5f) * sw * cam.rx, o->y + sw * 3.0f / 16.0f, o->z + (fl ? 0.5f : -0.5f) * sw * cam.rz, sw * 2.0f, sw * 6.0f / 16.0f, swake[fl][fr], 64, 12, pal, 6, false, 0);
        add_pal(o->x, o->y + bh * 0.25f + wh * 0.45f, o->z, sw, bh, sbody[fl][fr], 16, 4, wpal, 6, false, scale565(c, 4));
    }
}

/* Small life (small.c): a bird by its body (kinds.c bird_body: its way of life and land), sitting as long as its
   tail, upright on a trunk, or in the air a V or a caret of round or long pointed wings; a butterfly two wings or
   one edge-on, by its land's colours; a firefly a lit dot. What sits on the ground or a trunk has a rim (add_rim).
   Last in the list: dropped first. */
static void add_small(void)
{
    static const uint8_t round[2][6] = {{1, 0, 1, 0, 1, 0}, {0, 1, 0, 1, 0, 1}}, two[2] = {1, 1},
        sharp[2][10] = {{1, 0, 0, 0, 1, 0, 1, 1, 1, 0}, {0, 1, 1, 1, 0, 1, 0, 0, 0, 1}},   /* long wings: tips up, tips down */
        sit0[4] = {1, 1, 1, 1}, sit1[6] = {1, 1, 0, 0, 1, 1}, sit2[8] = {1, 1, 0, 0, 0, 1, 1, 1}, up[6] = {1, 0, 1, 1, 0, 1};
    small_see_t o;
    for (int i = 0; i < SMALL_SEE; i++) {
        if (!small_see(i, &o)) continue;
        if (o.kind == SK_BIRD) {
            bird_t b;
            bird_body(o.look, o.hx, o.hz, o.who, &b);
            uint16_t c = RGB565(b.r, b.g, b.b);
            float L = b.len;
            if (o.wing) {
                bool pt = b.wing >= 8;
                add_shape(o.x, o.y, o.z, L * (1.6f + 0.08f * (float)b.wing), L * 0.6f, pt ? sharp[o.wing - 1] : round[o.wing - 1], pt ? 5 : 3, 2, c, false);
            } else if (o.trunk) add_rim(o.x, o.y + L * 0.5f, o.z, L * 0.4f, L, up, 2, 3, c, c);
            else if (b.tail == 0) add_rim(o.x, o.y + L * 0.25f, o.z, L * 0.6f, L * 0.5f, sit0, 2, 2, c, c);
            else if (b.tail == 1) add_rim(o.x, o.y + L * 0.25f, o.z, L * 0.8f, L * 0.5f, sit1, 3, 2, c, c);
            else add_rim(o.x, o.y + L * 0.25f, o.z, L, L * 0.5f, sit2, 4, 2, c, c);
        } else if (o.kind == SK_FLY) {
            uint8_t wing[3];
            fly_rgb(o.look, o.hx, o.hz, wing);
            uint16_t c = RGB565(wing[0], wing[1], wing[2]);
            if (o.wing == 1) add_shape(o.x, o.y, o.z, 0.16f, 0.08f, two, 2, 1, c, false);
            else add_dot(o.x, o.y, o.z, 0.06f, c);
        } else if (o.kind == SK_GLOW) add_shape(o.x, o.y, o.z, 0.08f, 0.08f, dot_px, 1, 1, RGB565(210, 255, 90), true);
        else {                                         /* a LIFE.md kind: its body (kinds.c small_body) and its own outline */
            static const uint8_t frog[15] = {0, 0, 0, 1, 2,  0, 1, 1, 1, 1,  1, 1, 1, 1, 0},   /* sitting, head up, its gold eye */
                leap[12] = {0, 0, 0, 1, 1, 2,  1, 1, 1, 1, 0, 0}, eyes[3] = {1, 0, 1},
                bat[2][21] = {{1, 0, 0, 0, 0, 0, 1,  1, 1, 0, 1, 0, 1, 1,  0, 1, 1, 1, 1, 1, 0},   /* wings up; down, the fingers' scallops */
                              {0, 0, 0, 1, 0, 0, 0,  0, 1, 1, 1, 1, 1, 0,  1, 1, 0, 1, 0, 1, 1}},
                dart[2][77] = {{0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0},
                               {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  0, 0, 0, 0, 2, 0, 2, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                mouse8[32] = {0, 0, 0, 0, 0, 1, 0, 1,   0, 0, 0, 1, 1, 1, 1, 1,   2, 2, 1, 1, 1, 1, 3, 1,   0, 2, 0, 1, 1, 1, 1, 0},   /* a mouse facing right: ears, body (1), a dark eye (3), the pink tail (2) behind */
                moth[3] = {1, 2, 1};   /* wings, the body */
            small_body_t b;
            small_body(o.kind, o.look, o.hx, o.hz, o.who, &b);
            uint16_t c = RGB565(b.r, b.g, b.b), c2 = RGB565(b.r2, b.g2, b.b2);
            float L = b.len, least = o.kind == SK_DART || o.kind == SK_MOTH ? 0.12f : o.kind == SK_CRICKET ? 0.3f : o.kind == SK_FROG && o.medium != LM_WATER ? 0.22f : 0.16f;   /* drawn at least this long: a mouse,
                a dragonfly twice their size, a frog out of the water three times (its 5 by 3 outline 5 pixels wide 3 blocks off, where it plops in),
                or at 3 blocks they are a smudge */
            if (L < least) L = least;
            if ((o.kind == SK_FROG || o.kind == SK_MOUSE || o.kind == SK_HERON) && o.medium == LM_GROUND && !o.wing)
                add_shape(o.x, o.y + 0.01f, o.z, L * (o.kind == SK_HERON ? 0.5f : 1.3f), L * 0.12f, dot_px, 1, 1, RGB565(24, 30, 18), false);   /* its shadow on the ground under it */
            switch (o.kind) {
            case SK_FROG:
                if (o.medium == LM_WATER) add_shape(o.x, o.y + 0.02f, o.z, L * 0.5f, L * 0.15f, eyes, 3, 1, c2, false);
                else if (o.wing) add_rim(o.x, o.y + L * 0.2f, o.z, L * 1.3f, L * 0.4f, leap, 6, 2, c, c2);
                else add_rim(o.x, o.y + L * 0.3f, o.z, L, L * 0.6f, frog, 5, 3, c, c2);
                break;
            case SK_CRICKET: {                         /* side view facing right: a humped back, the feelers up, the long hind leg folded; hopping, the leg out behind */
                static const uint8_t sit[40] = {0, 0, 0, 0, 0, 0, 2, 0,  0, 0, 1, 1, 1, 1, 0, 2,  0, 1, 1, 1, 1, 1, 1, 1,  2, 0, 2, 1, 0, 1, 2, 0,  2, 0, 0, 2, 0, 2, 0, 0},
                    hop[40] = {0, 0, 0, 0, 0, 0, 2, 0,  0, 0, 0, 1, 1, 1, 0, 2,  0, 0, 1, 1, 1, 1, 1, 1,  0, 2, 0, 1, 0, 1, 2, 0,  2, 0, 0, 0, 0, 0, 0, 0};
                const uint16_t cc[2] = {c, c2};
                add_pal(o.x, o.y + L * 0.5f, o.z, L * 1.2f, L * 0.75f, o.wing ? hop : sit, 8, 5, cc, 2, false, scale565(c2, 4));
                break;
            }
            case SK_OTTER: add_otter(&o, L, c, c2); break;
            case SK_BAT: add_rim(o.x, o.y, o.z, L, L * 0.4f, bat[o.wing == 2], 7, 3, c, c); break;   /* its rim parts it from a dusk sky */
            case SK_MOTH:                              /* in the light's glow: wings open, then a dot as they close */
                if (o.wing == 1) add_rim(o.x, o.y, o.z, L, L * 0.5f, moth, 3, 1, c, c2);
                else add_rim(o.x, o.y, o.z, L * 0.4f, L * 0.4f, dot_px, 1, 1, c2, c2);
                break;
            case SK_DART: add_rim(o.x, o.y + L * 0.4f, o.z, L * 1.3f, L * 0.83f, dart[o.wing == 2], 11, 7, c, c2); break;   /* from above: the long thin body, two pairs of clear wings in a cross (the beat: wide, then narrow) */
            case SK_HERON: {                           /* texels: 1 grey, 2 dark (crest, flight feathers), 3 the yellow bill, 4 the pale neck, 5 the legs */
                const uint16_t hc[5] = {c, c2, RGB565(228, 190, 60), RGB565(222, 226, 230), RGB565(150, 128, 70)};
                if (o.medium == LM_AIR) {               /* flying off: the broad slow wings (dark tips), the neck folded back, the legs trailing */
                    static const uint8_t fl[2][120] = {
                        {2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2,  2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2,  0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0,  0, 0, 1, 1, 1, 1, 1, 4, 1, 1, 1, 1, 1, 0, 0,
                         0, 0, 0, 0, 1, 1, 1, 4, 1, 1, 1, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0},
                        {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0,  0, 0, 1, 1, 1, 1, 1, 4, 1, 1, 1, 1, 1, 0, 0,
                         0, 1, 1, 1, 1, 1, 1, 4, 1, 1, 1, 1, 1, 1, 0,  2, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 2,  2, 2, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 2, 2,  0, 0, 0, 0, 0, 0, 5, 0, 5, 0, 0, 0, 0, 0, 0}};
                    add_pal(o.x, o.y, o.z, L * 2.0f, L * 1.07f, fl[o.wing == 2], 15, 8, hc, 5, false, scale565(c, 4));
                    break;
                }
                static const uint8_t stand[162] = {      /* a grey heron wading: crest, the yellow dagger bill, the S of the neck, the grey body, thin legs */
                    0, 0, 0, 0, 2, 2, 0, 0, 0,
                    0, 0, 0, 0, 4, 4, 3, 3, 3,
                    0, 0, 0, 0, 4, 4, 0, 0, 0,
                    0, 0, 0, 4, 4, 0, 0, 0, 0,
                    0, 0, 0, 4, 0, 0, 0, 0, 0,
                    0, 0, 0, 4, 4, 0, 0, 0, 0,
                    0, 0, 0, 0, 4, 4, 0, 0, 0,
                    0, 0, 1, 1, 1, 1, 1, 0, 0,
                    0, 1, 1, 1, 1, 1, 1, 1, 0,
                    1, 1, 1, 1, 1, 1, 1, 1, 0,
                    0, 1, 1, 1, 1, 1, 1, 0, 0,
                    0, 0, 0, 1, 1, 1, 0, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0,
                    0, 0, 0, 0, 5, 0, 5, 0, 0},
                    strike[162] = {                      /* the strike: the neck out and down, the bill at the water */
                    0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0, 1, 1, 1, 1, 0, 0, 0, 0,
                    1, 1, 1, 1, 1, 1, 4, 0, 0,
                    0, 1, 1, 1, 1, 4, 4, 4, 0,
                    0, 0, 1, 1, 1, 0, 0, 4, 2,
                    0, 0, 0, 5, 0, 5, 0, 4, 4,
                    0, 0, 0, 5, 0, 5, 0, 0, 3,
                    0, 0, 0, 5, 0, 5, 0, 0, 3,
                    0, 0, 0, 5, 0, 5, 0, 0, 3,
                    0, 0, 0, 5, 0, 5, 0, 0, 3,
                    0, 0, 0, 5, 0, 5, 0, 0, 3,
                    0, 0, 0, 5, 0, 5, 0, 0, 0,
                    0, 0, 0, 5, 0, 5, 0, 0, 0,
                    0, 0, 0, 5, 0, 5, 0, 0, 0};
                add_pal(o.x, o.y + L * 0.5625f, o.z, L * 0.6f, L * 1.125f, o.wing == 3 ? strike : stand, 9, 18, hc, 5, false, scale565(c, 4));
                if (o.medium == LM_WATER)               /* a ripple ring where the legs meet the water */
                    add_shape(o.x, o.y + 0.2f, o.z, L * 0.8f, L * 0.2f, ring8, 8, 3, RGB565(196, 214, 226), false);
                break;
            }
            default:
                if (o.medium == LM_SOIL) add_rim(o.x, o.y + L * 0.12f, o.z, L * 0.4f, L * 0.25f, two, 2, 1, c, c);   /* its head at the hole */
                else {                                  /* a grey-brown body, round ears, a dark eye, a pink tail trailing behind; the rim parts it from the grass */
                    const uint16_t mc[3] = {c, RGB565(226, 150, 160), RGB565(24, 18, 16)};
                    add_pal(o.x, o.y + L * 0.62f, o.z, L * 2.5f, L * 1.25f, mouse8, 8, 4, mc, 3, false, scale565(c, 4));
                }
            }
        }
    }
}

/* The signs of a den and of a cave floor (dens.c): bones, a musk stain, guano and what lives on it, pale fungus. Cold: a function of its own. */
static __attribute__((noinline)) void add_cave_sign(const sign_see_t *o)
{
    static const uint8_t stain[12] = {0, 1, 0, 1,  1, 1, 1, 1,  0, 1, 1, 0}, guano[8] = {0, 1, 1, 0, 1, 1, 1, 1}, specks[10] = {1, 0, 0, 1, 0,  0, 1, 0, 0, 1},
        cap[12] = {0, 1, 0, 0, 1, 0,  1, 1, 1, 1, 1, 1}, stalk[6] = {0, 1, 0, 0, 1, 0};
    switch (o->kind) {
    case SG_BONES: {                               /* a small skull, a long bone with knobbed ends (a second one by the look), a few paw prints leading in; all with a dark rim */
        static const uint8_t skull[25] = {0, 1, 1, 1, 0,  1, 1, 1, 1, 1,  1, 2, 1, 2, 1,  0, 1, 1, 1, 0,  0, 1, 2, 1, 0},
            lbone[24] = {1, 1, 0, 0, 0, 0, 1, 1,  0, 1, 1, 1, 1, 1, 1, 0,  1, 1, 0, 0, 0, 0, 1, 1}, paw[42] = {0, 0, 1, 0, 1, 0, 0,  1, 0, 0, 0, 0, 0, 1,  0, 0, 0, 0, 0, 0, 0,  0, 0, 1, 1, 1, 0, 0,  0, 1, 1, 1, 1, 1, 0,  0, 0, 1, 1, 1, 0, 0};
        const uint16_t bp[2] = {RGB565(226, 218, 196), RGB565(20, 16, 12)}, pp[1] = {RGB565(30, 22, 16)};
        uint16_t rim = RGB565(22, 18, 14);
        add_pal(o->x - 0.16f, o->y + 0.11f, o->z, 0.22f, 0.22f, skull, 5, 5, bp, 2, false, rim);
        add_pal(o->x + 0.2f, o->y + 0.07f, o->z + 0.02f, 0.46f, 0.14f, lbone, 8, 3, bp, 1, false, rim);
        if (o->look & 1) add_pal(o->x + 0.02f, o->y + 0.04f, o->z - 0.03f, 0.4f, 0.12f, lbone, 8, 3, bp, 1, false, rim);
        for (int k = 0; k < 4; k++)   /* a staggered trail into the den: dark, no rim (its pixel would fill the gaps between the toes), 2 texels of floor between prints */
            add_pal(o->x - 0.5f - 0.3f * (float)k, o->y + 0.1f, o->z + (k & 1 ? 0.1f : -0.1f), 0.18f, 0.18f, paw, 7, 6, pp, 1, false, 0);
        break;
    }
    case SG_MUSK: add_shape(o->x, o->y + 0.02f, o->z, 0.5f, 0.2f, stain, 4, 3, RGB565(34, 26, 18), false); break;   /* a dark wet stain, a few coarse hairs caught in it */
    case SG_GUANO:
        add_shape(o->x, o->y + 0.04f, o->z, 0.44f, 0.16f, guano, 4, 2, RGB565(30, 24, 18), false);
        if (o->look) {                             /* beetles and springtails on it: pale specks, two dark backs */
            add_shape(o->x + 0.04f, o->y + 0.09f, o->z, 0.4f, 0.16f, specks, 5, 2, RGB565(236, 232, 214), false);
            add_shape(o->x - 0.14f, o->y + 0.08f, o->z, 0.1f, 0.05f, specks, 2, 1, RGB565(92, 74, 44), false);
        }
        break;
    case SG_PALE:                                  /* a few pale caps on thin stalks: no green in them */
        add_shape(o->x, o->y + 0.02f, o->z, 0.2f, 0.18f, stalk, 3, 2, RGB565(190, 186, 172), false);
        add_shape(o->x, o->y + 0.14f, o->z, 0.34f, 0.1f, cap, 6, 2, RGB565(222, 218, 200), false);
        break;
    }
}

/* A spider: eight thin legs, four a side, bent at the knee (the front pair reaching forward), no rim (a rim would fatten a one
   texel leg); over them a small head and chest, a narrow waist and a round abdomen with a pale mark, in a dark rim. Both sprites
   have the same texel (0.02 block). (tx, tz): the body is that much toward the eye, so it is drawn over its legs. */
static void spider_at(float x, float y, float z, float tx, float tz, const uint8_t *legs, const uint16_t *bc, const uint16_t *lc)
{
    static const uint8_t body[35] = {0, 0, 1, 0, 0,  0, 1, 1, 1, 0,  0, 0, 1, 0, 0,  0, 1, 1, 1, 0,  1, 1, 2, 1, 1,  1, 1, 1, 1, 1,  0, 1, 1, 1, 0};
    add_pal(x, y, z, 0.26f, 0.26f * 11.0f / 13.0f, legs, 13, 11, lc, 1, false, 0);
    add_pal(x + tx, y, z + tz, 0.26f * 5.0f / 13.0f, 0.26f * 7.0f / 13.0f, body, 5, 7, bc, 2, false, RGB565(18, 13, 9));
}

/* Webs (signs.c, LIFE.md 5.1): thin pale threads, see-through (a texel mask, no rim: a rim would fill the gaps), an orb's
   spokes and wheel or a tangle's crossed lines, 21 texels near and 11 far (a texel is never under a ray pixel, so a far one
   would be too wide at 21). Dew beads the outside ones at dawn (bright white dots on the wheel); a torch lights the cave's by
   the ground's own light (add_pal). A spider sits at some hubs, a dark rimmed body with a pale mark; one startled drops on its
   thread and runs. Cold: a function of its own. Reads only (signs.c does the breaking). */
static __attribute__((noinline)) void add_webs(void)
{
    static const uint8_t orb33[1089] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 3, 3, 3, 3, 3, 3, 3, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 1, 3, 0, 0, 0, 0, 0, 0, 0, 3, 3, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 3, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 3, 3, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 1, 0, 3, 3, 3, 0, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 3, 1, 3, 0, 0, 0, 0, 3, 3, 1, 0, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 3, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 3, 3, 0, 0, 0, 0, 3, 0, 1, 0, 0,
        0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 3, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 3, 3, 0, 0, 0, 1, 1, 0, 0, 0,
        0, 1, 1, 1, 3, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 3, 3, 1, 1, 0, 3, 3, 0, 0,
        0, 0, 0, 1, 1, 1, 0, 0, 3, 3, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 3, 0, 0,
        0, 0, 0, 3, 3, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 3, 0, 0, 0, 3, 0, 0,
        0, 0, 0, 3, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 3, 0, 0, 0, 3, 3, 0,
        0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0,
        0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0,
        0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 3, 0,
        0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 3, 0,
        0, 0, 0, 3, 0, 0, 0, 0, 3, 0, 1, 1, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0,
        0, 0, 0, 0, 3, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0,
        0, 0, 0, 0, 3, 1, 1, 1, 0, 3, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 3, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 3, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 1, 0, 0, 3, 0, 0, 0, 0, 3, 3, 0, 0, 1, 0, 0, 0, 1, 0, 3, 3, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 3, 1, 1, 0, 0, 0, 1, 3, 0, 0, 0, 0, 0, 3, 0, 1, 1, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 1, 0, 3, 3, 3, 1, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 3, 3, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 0, 0, 0, 0, 0, 0, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 3, 3, 3, 3, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t orb23[529] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 0, 0, 3, 3, 3, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 3, 3, 0, 1, 1, 0,
        0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0,
        0, 0, 0, 0, 0, 3, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 3, 0, 0, 0,
        0, 0, 0, 0, 3, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 1, 0, 0, 3, 3, 0, 0,
        0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 3, 0, 0,
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 0, 0, 0, 3, 0, 0, 0, 3, 0, 0,
        0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 3, 0, 0, 0, 3, 0, 0,
        0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 0, 0, 3, 0, 0,
        0, 0, 0, 0, 0, 3, 0, 0, 0, 1, 1, 0, 1, 0, 0, 3, 0, 1, 1, 1, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 3, 3, 0, 1, 0, 0, 1, 0, 3, 0, 0, 0, 0, 3, 1, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 3, 0, 0, 0,
        0, 0, 0, 3, 0, 0, 0, 0, 1, 3, 3, 3, 0, 1, 0, 0, 0, 0, 3, 0, 0, 0, 0,
        0, 0, 0, 3, 3, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 3, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 3, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 3, 1, 1, 3, 0, 0, 0, 0, 3, 1, 3, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 3, 3, 3, 3, 3, 3, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t orb15[225] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 3, 1, 3, 3, 0, 0, 0, 0, 0,
        0, 0, 1, 0, 0, 3, 3, 1, 0, 3, 3, 0, 0, 0, 0,
        0, 0, 0, 1, 3, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 3, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0,
        0, 0, 3, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 3, 0,
        0, 0, 3, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0,
        0, 0, 3, 0, 0, 0, 1, 2, 1, 0, 3, 0, 0, 0, 0,
        0, 0, 1, 1, 1, 1, 0, 1, 1, 0, 3, 0, 0, 0, 0,
        1, 1, 0, 3, 0, 0, 0, 1, 0, 1, 3, 0, 0, 0, 0,
        0, 0, 0, 0, 3, 0, 1, 0, 0, 3, 1, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 3, 1, 3, 3, 0, 0, 1, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t orb9[81] = {
        0, 0, 0, 1, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 0, 0, 0, 1, 0,
        0, 0, 0, 1, 1, 1, 1, 0, 0,
        1, 1, 1, 1, 2, 0, 3, 0, 0,
        0, 3, 0, 1, 1, 1, 1, 0, 0,
        0, 3, 3, 1, 0, 3, 1, 1, 0,
        0, 0, 0, 1, 0, 3, 0, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t tan33x21_11[693] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 0, 0, 1, 0, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t tan33x21_12[693] = {
        1, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
        1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
        0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
        0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
        0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0,
        0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0,
        1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
        1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    };
    static const uint8_t tan23x15_13[345] = {
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1,
        0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0,
        0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0,
        0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0,
        0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 1, 1, 0, 0, 0, 1, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0,
    };
    static const uint8_t tan23x15_14[345] = {
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0,
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0,
    };
    static const uint8_t tan15x9_15[135] = {
        0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1,
        0, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 1, 0,
        0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0,
        1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0,
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
        0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
        0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const uint8_t tan15x9_16[135] = {
        0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1,
        0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0,
        1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0,
    };
    static const uint8_t legs0[143] = {
        0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0,
        0, 1, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0,
        0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0,
        0, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 0,
        1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1,
        0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0,
        0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0,
        1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
        0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0,
    };
    static const uint8_t legs1[143] = {
        0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0,
        0, 1, 1, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0,
        0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0,
        0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0,
        0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0,
        0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0,
        0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0,
        1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
    };
    static const uint8_t *const orbs[4] = {orb33, orb23, orb15, orb9};
    static const uint8_t *const tans[3][2] = {{tan33x21_11, tan33x21_12}, {tan23x15_13, tan23x15_14}, {tan15x9_15, tan15x9_16}};
    static const uint8_t olod[4] = {33, 23, 15, 9}, tlod[3][2] = {{33, 21}, {23, 15}, {15, 9}};
    static const uint8_t *const legs[2] = {legs0, legs1};
    static const uint8_t moth[6] = {1, 2, 1, 1, 0, 1}, thread[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    const uint16_t bc[2] = {RGB565(46, 34, 24), RGB565(214, 184, 118)}, lc[1] = {RGB565(70, 52, 36)}, mc[2] = {RGB565(214, 204, 180), RGB565(120, 100, 84)};
    sign_see_t o;
    const bool dew = webs_dewy();
    sign_see_t l[WEB_KEEP];
    const int nw = webs_near(l);
    for (int i = 0; i < nw; i++) {
        o = l[i];
        float ex = o.x - cam.ex, ez = o.z - cam.ez, d2 = ex * ex + ez * ez;
        bool low = o.look & WEB_LOW, wet = dew && (o.look & WEB_SURF);
        if (d2 > (low ? 5.5f : 8.0f) * (low ? 5.5f : 8.0f)) continue;
        float il = 1.0f / sqrtf(d2 + 0.01f);
        /* thin threads: one texel each, so the sprite is drawn at the texel count the ray pixels allow (a texel is never under a ray pixel) */
        const bool cv = !(o.look & WEB_SURF);          /* in a cave a torch makes the threads gleam */
        const uint16_t tc[3] = {wet ? RGB565(205, 218, 240) : cv ? RGB565(240, 244, 252) : RGB565(208, 212, 224), wet ? RGB565(255, 255, 255) : cv ? RGB565(248, 250, 255) : RGB565(236, 238, 246), wet ? RGB565(255, 255, 255) : cv ? RGB565(204, 210, 224) : RGB565(190, 196, 210)};
        if (o.look & WEB_TANGLE) {
            float sw = 0.9f + 0.06f * (float)o.dir, px = sw * 0.5f * (float)RW / cam.th * il;
            int q = px >= 33 ? 0 : px >= 23 ? 1 : 2;
            pal_half = true;
            add_pal(o.x, o.y, o.z, sw, sw * (float)tlod[q][1] / (float)tlod[q][0], tans[q][o.dir & 1], tlod[q][0], tlod[q][1], tc, 3, wet, 0);
            pal_half = false;   /* (wet: dew takes the low sun, it shines whatever the light there) */
        } else {
            float sw = low ? 0.5f : 0.8f + 0.05f * (float)o.dir, px = sw * 0.5f * (float)RW / cam.th * il;
            int q = px >= 33 ? 0 : px >= 23 ? 1 : px >= 15 ? 2 : 3;
            pal_half = true;
            add_pal(o.x, o.y, o.z, sw, sw, orbs[q], olod[q], olod[q], tc, 3, wet, 0);
            pal_half = false;
        }
        float tx = -ex * il * 0.06f, tz = -ez * il * 0.06f;   /* what sits on it is a little toward you */
        if (o.look & WEB_SPIDER) spider_at(o.x + tx, o.y + ((o.look & WEB_TANGLE) ? -0.05f : 0.0f), o.z + tz, tx, tz, legs[0], bc, lc);
        if (o.look & WEB_MOTH) add_pal(o.x + tx + 0.14f, o.y - 0.12f, o.z + tz, 0.16f, 0.1f, moth, 3, 2, mc, 2, false, RGB565(40, 34, 28));
    }
    float top;
    if (webs_run(&o, &top)) {                      /* a startled spider: on its thread, then over the floor */
        float ex = o.x - cam.ex, ez = o.z - cam.ez;
        if (o.look == 0) add_pal(o.x, (top + o.y) * 0.5f, o.z, 0.02f, top - o.y, thread, 1, 8, &bc[1], 1, false, 0);
        if (ex * ex + ez * ez < 8.0f * 8.0f) {
            float il = 1.0f / sqrtf(ex * ex + ez * ez + 0.01f);
            spider_at(o.x, o.y + 0.07f, o.z, -ex * il * 0.03f, -ez * il * 0.03f, legs[o.dir & 1], bc, lc);
        }
    }
}

/* An otter's signs (signs.c): a spraint, small dark droppings with pale fish scales in them, on a stone or a tuft by the water; its slide, a
   smooth dark wet groove down the bank with a shine on it. Cold: a function of its own. */
static __attribute__((noinline)) void add_otter_sign(const sign_see_t *o)
{
    static const uint8_t spraint[18] = {1, 0, 1, 2, 1, 0,  0, 1, 1, 0, 1, 1,  2, 0, 1, 1, 0, 1},
        slide[24] = {0, 0, 1, 1, 1, 1, 1, 1,  1, 1, 1, 2, 1, 1, 1, 0,  0, 1, 1, 1, 2, 1, 0, 0};
    const uint16_t sp[2] = {RGB565(38, 30, 22), RGB565(214, 218, 210)}, sl[2] = {RGB565(56, 44, 34), RGB565(132, 146, 144)};
    if (o->kind == SG_SPRAINT) add_pal(o->x, o->y + 0.03f, o->z, 0.3f, 0.12f, spraint, 6, 3, sp, 2, false, 0);
    else add_pal(o->x, o->y + 0.04f, o->z, 0.7f, 0.2f, slide, 8, 3, sl, 2, false, 0);
}

/* Signs of life (signs.c): one small shape each (the list holds 32: a sign never takes two), on the ground, under a
   crown or in a slope's foot. After small life in the list: dropped before it. */
static void add_signs(void)
{
    static const uint8_t pellets[8] = {1, 0, 0, 1, 0, 1, 1, 0}, heap[6] = {0, 1, 0, 1, 1, 1}, scat[3] = {1, 1, 1},
        prints[9] = {1, 0, 1, 0, 1, 0, 1, 0, 1}, hole[8] = {0, 1, 1, 0, 1, 1, 1, 1}, nest[6] = {1, 1, 1, 0, 1, 1},
        fur[16] = {1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    sign_see_t o;
    for (int i = 0; i <= SIGN_CACHE + SIGN_RAIDS; i++) {
        if (!signs_cached(i, &o)) continue;
        float ex = o.x - cam.ex, ez = o.z - cam.ez, d2 = ex * ex + ez * ez;
        if (d2 > 13.0f * 13.0f) continue;
        switch (o.kind) {
        case SG_DUNG:
            if (o.look) add_shape(o.x, o.y + 0.04f, o.z, 0.3f, 0.14f, heap, 3, 2, RGB565(70, 52, 34), false);
            else add_shape(o.x, o.y + 0.03f, o.z, 0.3f, 0.1f, pellets, 4, 2, RGB565(52, 40, 28), false);
            break;
        case SG_SCAT: add_shape(o.x, o.y + 0.02f, o.z, 0.22f, 0.06f, scat, 3, 1, RGB565(110, 98, 84), false); break;
        case SG_PRINTS: if (o.look == 3) {         /* a raid (mobs.c): trodden earth and green scraps, big enough to see from a few blocks */
                add_shape(o.x, o.y + 0.02f, o.z, 0.8f, 0.1f, prints, 9, 1, RGB565(214, 190, 140), false);
                add_shape(o.x - 0.15f, o.y + 0.04f, o.z + 0.3f, 0.34f, 0.12f, pellets, 4, 2, RGB565(236, 200, 90), false);
                add_shape(o.x + 0.25f, o.y + 0.04f, o.z + 0.15f, 0.22f, 0.09f, pellets, 4, 2, RGB565(236, 200, 90), false);
                break;
            } {                          /* a line of steps on the ground: as wide as it lies across the view (a den hunter's, look 2: big, dark) */
            float a = (float)o.dir * (6.2832f / 8), across = fabsf(fcos(a) * ez - fsin(a) * ex) / sqrtf(d2 + 0.01f);
            add_shape(o.x, o.y + 0.02f, o.z, (o.look == 2 ? 0.5f : 0.3f) + 1.8f * across, o.look == 2 ? 0.12f : 0.07f, prints, 9, 1, o.look == 2 ? RGB565(40, 30, 22) : o.look ? RGB565(150, 168, 200) : RGB565(58, 44, 32), false);
            break;
        }
        case SG_HOLE: add_shape(o.x, o.y, o.z, 0.4f, 0.22f, hole, 4, 2, RGB565(22, 16, 12), false); break;
        case SG_NEST: add_shape(o.x, o.y, o.z, 0.38f, 0.2f, nest, 3, 2, RGB565(92, 68, 44), false); break;
        case SG_BONES: case SG_MUSK: case SG_GUANO: case SG_PALE: add_cave_sign(&o); break;
        case SG_SPRAINT: case SG_SLIDE: add_otter_sign(&o); break;
        case SG_KILL:
            add_shape(o.x, o.y + 0.05f, o.z, 1.4f, 0.15f, fur, 8, 2, o.look ? RGB565(88, 72, 60) : o.dir ? RGB565(170, 160, 146) : RGB565(196, 184, 166), false);
            break;
        }
    }
    /* worms (signs.c): a pink curve on the wet ground, all out in rain, half out (the tail in its burrow) at night; as
       wide as it lies across the view. Last in the list: the first dropped. */
    static const uint8_t worm[2][12] = {{0, 1, 2, 0, 0, 0,  1, 0, 0, 1, 1, 1}, {0, 0, 1, 2, 1, 0,  1, 1, 0, 0, 0, 0}};   /* a wet shine (2) */
    for (int i = 0; i < WORM_GRID; i++) {
        if (!worms_see(i, &o)) continue;
        float ex = o.x - cam.ex, ez = o.z - cam.ez, d2 = ex * ex + ez * ez;
        if (d2 > 9.0f * 9.0f) continue;
        float a = (float)o.dir * (6.2832f / 8), across = fabsf(fcos(a) * ez - fsin(a) * ex) / sqrtf(d2 + 0.01f);
        float len = o.look ? 0.42f : 0.24f;
        add_rim(o.x, o.y + 0.03f, o.z, len * (0.6f + 0.4f * across), 0.08f, worm[o.dir & 1], 6, 2, RGB565(236, 136, 146), RGB565(255, 214, 220));
    }
    add_webs();
}

static void sky_rows(void);

/* ---------- clouds (climate.c's map): drawn on the sky at CL_Y, their shadows on the sunlit ground ---------- */
#define CL_Y     100.0f                    /* their base: over the highest ground */
#define CL_SHADE 190                       /* a shadow: 26% darker (the sun's direct light gone, the sky's left) */
bool cl_on, cl_shade;               /* this frame: clouds in the sky; their shadows (by day) */
float cl_ox, cl_oz;                 /* the map's corner in world blocks this frame */
uint16_t cl_lit, cl_dark;           /* a cloud's sunlit top colour, a rain cloud's grey underside (sky_rows) */
uint16_t sky_row[RH];               /* the sky by elevation: the zenith deeper and bluer, the horizon paler and warmer (sunset: orange under a violet sky; night: a lighter band the hills stand against), from the hour's one colour (sky_col); the fog's colour is the horizon's, so distance and sky agree. One colour per ray row, set up with the camera (sky_rows, and the water's mirror reads it) */

static inline __attribute__((always_inline)) int cl_dens(float cx, float cz)   /* the map, bilinear, at cell coordinates */
{
    if (!(cx >= 0 && cz >= 0 && cx < CLM - 1 && cz < CLM - 1)) return 0;
    int qx = (int)(cx * 256), qz = (int)(cz * 256), fx = qx & 255, fz = qz & 255;
    const uint8_t *m = &clouds.m[qz >> 8][qx >> 8];
    int top = m[0] * (256 - fx) + m[1] * fx, bot = m[CLM] * (256 - fx) + m[CLM + 1] * fx;
    return (top * (256 - fz) + bot * fz) >> 16;
}

/* Each kind's texture (cloudtex.h), in the air's frame so it drifts with the cloud: texels a cell along the wind (su)
   and across it (sv), in 16ths; amp: how deep its thin parts are (puffs, lumps), or thr: only what is over it shows
   (cirrus strands, cirrocumulus grains, altocumulus rolls); mamp: its relief, lit toward the sun and grey away. */
typedef struct { uint8_t su, sv, amp, thr, mamp; } ck_tex_t;
static const ck_tex_t ck_tex[NCK] = {
    [CK_CI] = {6, 72, 0, 150, 0},   [CK_CC] = {72, 72, 0, 140, 0},  [CK_CS] = {8, 40, 14, 0, 0},
    [CK_AC] = {56, 28, 0, 110, 6},  [CK_AS] = {4, 4, 10, 0, 0},     [CK_NS] = {6, 6, 14, 0, 10},
    [CK_SC] = {16, 12, 32, 0, 12},  [CK_ST] = {2, 2, 6, 0, 0},      [CK_CU] = {24, 24, 40, 0, 10},
    [CK_CB] = {12, 12, 30, 0, 18},
};
static inline int cl_t(int u, int v)                       /* the texture at u, v (texels in 256ths), bilinear, tiled */
{
    int x = u >> 8 & 31, y = v >> 8 & 31, fx = u & 255, fy = v & 255, x1 = (x + 1) & 31, y1 = (y + 1) & 31;
    int a = cl_tex[y][x] * (256 - fx) + cl_tex[y][x1] * fx, b = cl_tex[y1][x] * (256 - fx) + cl_tex[y1][x1] * fx;
    return (a * (256 - fy) + b * fy) >> 16;
}
static inline int cl_kind(float cx, float cz)              /* the kind of the cell nearest (cx, cz) */
{
    int i = (int)(cx + 0.5f), j = (int)(cz + 0.5f);
    if (i < 0 || j < 0 || i >= CLM || j >= CLM) return CK_CLEAR;
    return clouds.k[j][i >> 1] >> (i & 1) * 4 & 15;
}

static inline bool cl_shades(float cx, float cz)          /* a cloud over this ground that shades it (not a thin high one) */
{
    int d = cl_dens(cx, cz);
    return d && cloud_al(cl_kind(cx, cz), d) >= CL_SHADOW;
}

/* The clouds on one row of grid corners: each corner's cover al (0-30) and grey mx (0 a fair cloud's white, 32 a rain
   cloud's underside), from the map's thickness and the kind there, its texture, and a veil's halo; the pixels between
   blend, as the view's own samples do. A row is worked out once a frame (a block row's bottom is the next one's top). */
uint8_t cl_al[NCORES][2][RW / G + 1], cl_mx[NCORES][2][RW / G + 1];
uint32_t cl_gen[NCORES][2];
int16_t cl_j[NCORES][2];
LK_HOT static inline void cl_look(int k, int d, float u0, float v0, float foot, int *al, int *mx)   /* kind k at thickness d, at (u0, v0) cells in the air's frame */
{
    int A = cloud_al(k, d), X = cloud_mx(k, d);
    const ck_tex_t *x = &ck_tex[k];
    float q = foot * (float)(x->su > x->sv ? x->su : x->sv) * (1.0f / 16);   /* texels a step: past one, the texture would alias, so it fades */
    int fac = q <= 0.5f ? 256 : q >= 1.5f ? 0 : (int)((1.5f - q) * 256);
    if (A && fac) {
        int u = (int)(u0 * (float)(x->su * 16)), v = (int)(v0 * (float)(x->sv * 16)), T = cl_t(u, v);
        if (x->thr) { int s = (T - x->thr) * 3; s = s < 0 ? 0 : s > 256 ? 256 : s; A = A * ((s * fac + (256 - fac) * 90) >> 8) >> 7; }
        else A = A * (256 + (((T - 128) * x->amp >> 5) * fac >> 8)) >> 8;
        if (x->mamp) X += (cl_t(u + 160, v + 160) - T) * x->mamp * fac >> 14;   /* lit on the side toward the light */
    }
    *al = A; *mx = X;
}

static void cl_line(int j, uint8_t *al, uint8_t *mx)
{
    memset(al, 0, RW / G + 1); memset(mx, 0, RW / G + 1);
    float a = cam.tv * (1.0f - (2.0f * (float)j + 1.0f) * (1.0f / RH));
    float dy = cam.fy + cam.uy * a;
    if (!(dy > 0.01f)) return;
    float t = (CL_Y - cam.ey) / dy * (1.0f / CLC), b0 = cam.th * (1.0f / RW - 1.0f), db = cam.th * (2.0f / RW) * G;
    float cx = (cam.ex - cl_ox) * (1.0f / CLC) - 0.5f + (cam.fx + cam.rx * b0 + cam.ux * a) * t, dx = cam.rx * db * t;
    float cz = (cam.ez - cl_oz) * (1.0f / CLC) - 0.5f + (cam.fz + cam.rz * b0 + cam.uz * a) * t, dz = cam.rz * db * t;
    float foot = ((dx < 0 ? -dx : dx) + (dz < 0 ? -dz : dz)) / (dy < 0.1f ? 0.1f : dy);   /* cells a corner's step covers (more toward the horizon) */
    float bx = (float)((clouds.ax0 / CLC) & 511), bz = (float)((clouds.az0 / CLC) & 511);   /* (the air's frame: the texture stays with the cloud as the map moves) */
    for (int gi = 0; gi <= RW / G; gi++, cx += dx, cz += dz) {
        if (!(cx >= 0 && cz >= 0 && cx < CLM - 1 && cz < CLM - 1)) continue;
        int qx = (int)(cx * 256), qz = (int)(cz * 256), fx = qx & 255, fz = qz & 255, i0 = qx >> 8, j0 = qz >> 8;
        const uint8_t *m = &clouds.m[j0][i0];
        int d = ((m[0] * (256 - fx) + m[1] * fx) * (256 - fz) + (m[CLM] * (256 - fx) + m[CLM + 1] * fx) * fz) >> 16;
        if (!d) continue;
        int k[4] = {clouds.k[j0][i0 >> 1] >> (i0 & 1) * 4 & 15, clouds.k[j0][(i0 + 1) >> 1] >> ((i0 + 1) & 1) * 4 & 15,
                    clouds.k[j0 + 1][i0 >> 1] >> (i0 & 1) * 4 & 15, clouds.k[j0 + 1][(i0 + 1) >> 1] >> ((i0 + 1) & 1) * 4 & 15};
        int A, X, cs = 0;
        if (k[0] == k[1] && k[0] == k[2] && k[0] == k[3]) { cl_look(k[0], d, cx + bx, cz + bz, foot, &A, &X); cs = k[0] == CK_CS ? 256 : 0; }
        else {                                             /* kinds meet here: each cell's, weighted as the thickness is, so a kind fades into the next */
            int w[4] = {(256 - fx) * (256 - fz) >> 8, fx * (256 - fz) >> 8, (256 - fx) * fz >> 8, fx * fz >> 8};
            A = X = 0;
            for (int n = 0; n < 4; n++) {
                if (!w[n]) continue;
                int a, x;
                cl_look(k[n], d, cx + bx, cz + bz, foot, &a, &x);
                A += a * w[n]; X += x * w[n]; cs += k[n] == CK_CS ? w[n] : 0;
            }
            A >>= 8; X >>= 8;
        }
        if (cs && sky_halo) {                      /* the 22-degree halo along the veil */
            float di = (float)(gi * G) - sky_hi, dj = (float)j - sky_hj, e = (di * di + dj * dj) / sky_hr - sky_hr;   /* (about twice the distance off the ring) */
            if (e < 0) e = -e;
            if (e < 6) { A += (int)(14 - e * 14 / 6) * cs >> 8; X = X * (256 - cs) >> 8; }
        }
        float rx = cx - (CLM / 2 - 0.5f), rz = cz - (CLM / 2 - 0.5f), r = (rx < 0 ? -rx : rx) > (rz < 0 ? -rz : rz) ? (rx < 0 ? -rx : rx) : (rz < 0 ? -rz : rz);
        int fade = (int)((CLM / 2 - 1.5f - r) * 8);        /* far off it thins into the haze */
        if (fade < 32) A = fade <= 0 ? 0 : A * fade >> 5;
        al[gi] = (uint8_t)(A < 0 ? 0 : A > 30 ? 30 : A); mx[gi] = (uint8_t)(X < 0 ? 0 : X > 32 ? 32 : X);
    }
}
LK_HOT static void cl_corners(int j, const uint8_t **al, const uint8_t **mx)
{
    int s = (j / (LK_COARSE ? CG : G)) & 1, c = CORE;   /* (the lines are G rays apart, or CG: the two slots hold a cell row's top and bottom) */
    if (cl_gen[c][s] != rgen || cl_j[c][s] != j) { cl_gen[c][s] = rgen; cl_j[c][s] = (int16_t)j; cl_line(j, cl_al[c][s], cl_mx[c][s]); }
    *al = cl_al[c][s]; *mx = cl_mx[c][s];
}

void cam_setup(void)
{
    if (cam_gen == rgen && !eye_over) return;      /* the frame's strips share it */
    cam_gen = rgen;
    eye_t e;
    if (eye_over) e = *eye_over; else view_eye(&e);
    float cy = fcos(e.yaw), sy = fsin(e.yaw), cp = fcos(e.pitch), sp = fsin(e.pitch);
    cam.fx = cy * cp; cam.fy = sp; cam.fz = sy * cp;
    cam.rx = -sy; cam.rz = cy;
    cam.ux = -cy * sp; cam.uy = cp; cam.uz = -sy * sp;
    cam.th = e.th;
    cam.tv = cam.th * (float)RH / (float)RW;
    cam.ex = e.x; cam.ey = e.y; cam.ez = e.z;
    cam.map = e.map;
    if (cam.map) {                                 /* the plane goes back out of the box: depths stay positive */
        float b2 = 1.0f, back = 1.0f;
        for (int k = 0; k < 3; k++) {
            cam.lo[k] = (float)e.box[k]; cam.hi[k] = (float)e.box[k + 3];
            float h = (cam.hi[k] - cam.lo[k]) * 0.5f;
            b2 += h * h; back += h;
        }
        for (int k = 0; k < 6; k++) back = 0.5f * (back + b2 / back);   /* sqrt: the box's half diagonal */
        cam.ex -= cam.fx * back; cam.ey -= cam.fy * back; cam.ez -= cam.fz * back;
        cam.inv[0] = cam.fx != 0 ? 1.0f / cam.fx : 0; cam.inv[1] = cam.fy != 0 ? 1.0f / cam.fy : 0; cam.inv[2] = cam.fz != 0 ? 1.0f / cam.fz : 0;
    }
    cam.bx = (float)(ffloor(e.x) - 32); cam.bz = (float)(ffloor(e.z) - 32);   /* keeps u, v small */
    cam.tu0[0] = (ffloor(e.z) - 32) * 8; cam.tu0[1] = cam.tu0[2] = cam.tu0[3] = (ffloor(e.x) - 32) * 8;   /* (a side's v is its height: 0) */
    cam.tv0[0] = cam.tv0[3] = 0; cam.tv0[1] = cam.tv0[2] = (ffloor(e.z) - 32) * 8;
    int ey_ = ffloor(cam.ey);
    wflow_seen = false;
    for (size_t i = 0; i < sizeof wcol; i++) wflow_seen |= wcol[i] != 0;
    if (cam.map) {                                 /* no fog: the whole piece is seen */
        cam.skip = AIR; cam.sky = sky_col; cam.fogc = sky_col;
        cam.fog_mul = 0; cam.fog_sub = 0;
    } else if (get(ffloor(cam.ex), ey_, ffloor(cam.ez)) == WATER &&      /* under the surface: flowing water is lower */
        (cam.ey - (float)ey_) * 16 < (float)water_h16(ffloor(cam.ex), ey_, ffloor(cam.ez))) {
        int zl = col_look(ffloor(cam.ex), ffloor(cam.ez)) & 3;   /* the water's own tint: dry water clearer and greener, lush water murkier; from the column, so the view only changes when the camera moves */
        uint16_t deep_now = zl == LOOK_DRY ? RGB565(24, 76, 104) : zl == LOOK_LUSH ? RGB565(24, 56, 72) : DEEP;
        cam.skip = WATER; cam.sky = deep_now; cam.fogc = deep_now;
        cam.fog_mul = 32.0f / (10.0f * ONE); cam.fog_sub = 4.0f;          /* murky after ~1 block */
    } else {
        cam.skip = AIR; cam.sky = sky_col; cam.fogc = sky_col;
#if LK_FAR
        /* the fog starts where it always did (FOG_START% of LK_MAX_DIST) and ends at the far view's edge (FAR_FOG blocks): the ground past the real blocks is in it */
        const float fe = (float)LK_MAX_DIST + (float)(FFOG - LK_MAX_DIST) * (float)(16 - (mood.cave > 16 ? 16 : mood.cave)) * (1.0f / 16.0f);   /* (a cave's air closes the view in again over its eight seconds; a whole cave sees the window only) */
        cam.fog_mul = 32.0f / (fe - 0.01f * FOG_START * LK_MAX_DIST) / (float)ONE / (1.0f - 0.15f / 16.0f * (float)mood.tense);
        cam.fog_sub = 32.0f * 0.01f * FOG_START * LK_MAX_DIST / (fe - 0.01f * FOG_START * LK_MAX_DIST);
        if (world_fog) {                           /* an arrival: the fog closes the made world in (its edge is whole fog), the same curve scaled down; it opens as the world grows */
            float wf = (float)world_fog * 0.25f - 1.0f;
            float sc = (wf > 3.0f ? wf : 3.0f) / fe;
            if (sc < 1.0f) cam.fog_mul /= sc;      /* (start and end both scale by sc: the depth is divided by it; past the fog's own end nothing to close) */
        }
#else
        cam.fog_mul = 32.0f / ((100 - FOG_START) * 0.01f * LK_MAX_DIST * ONE) / (1.0f - 0.15f / 16.0f * (float)mood.tense);   /* fog from FOG_START% of the view to its end, */
        cam.fog_sub = 32.0f * FOG_START / (100 - FOG_START);              /* up to 15% nearer when tense */
#endif
        if (!mood.cave) cam.fog_mul *= 1.0f + 1.5f / 256.0f * (float)(climate_fog() >> 5 << 5);   /* a morning fog: to 2.5x nearer (in steps, as sky_sig sees it) */
    }
    cam.far = LK_FAR && (gov_far || far_fog > LK_MAX_DIST) && !cam.map && cam.skip != WATER && mood.cave < 16
#ifdef LK_HOTEL
        && false                                       /* HOTEL: no far ground (its hills are not the hotel's roof: the roof stands over the dark) */
#endif
#ifdef LK_PROBE
        && !render_nofar
#endif
        ;
    cam.fog_t0 = cam.map ? TCAP : (int)(cam.fog_sub / cam.fog_mul);
    cam.fog_soft = cam.map || cam.skip == WATER ? 0 : 16 - (mood.cave > 16 ? 16 : mood.cave);
    cam.fogs = cam.fogc;                                   /* the scatter's fog: only the open day's air takes it */
    cam.sunc = RGB565(255, 234, 192);                      /* the sun's glare in the water (the streak): white-gold at noon, gold the lower the sun */
    if (sun_on) {
        int am = (int)((0.5f - sun_L[1]) * 16.0f);          /* the lower the sun, the warmer the scatter (its beam the longer through the air) */
        if (am > 12) am = 12;
        if (am > 0) cam.sunc = blend565(cam.sunc, RGB565(255, 168, 84), am);
        if (!cam.map && cam.skip != WATER && !mood.cave) {
            if (am < 6) am = 6;
            cam.fogs = blend565(cam.fogc, RGB565(255, 216, 152), am);
        }
    }
    {                                                      /* the day's hemisphere light: a face in shade is lit by the sky and the ground, by its way (iq's outdoor rig: sky above, a warm bounce below, the sides between) */
        int dw = sun_on && !cam.map && cam.skip != WATER && !mood.cave ? (int)(sun_L[1] * 24.0f) : 0;   /* 0..8: the sun's height, so none at dusk's end */
        if (dw > 8) dw = 8;
        cam.hemi[1] = RGB565(0, dw * 1 >> 1, dw * 5 >> 3);   /* up: the sky's own blue (little: the moon's blue is already in the shade) */
        cam.hemi[0] = cam.hemi[3] = RGB565(dw * 6 >> 3, dw * 4 >> 3, dw * 2 >> 3);   /* a side: the ground and the sky together, warm and neutral */
        cam.hemi[2] = RGB565(dw * 12 >> 3, dw * 8 >> 3, dw * 3 >> 3);   /* down: the ground's bounce, the warmest */
    }
    cl_on = clouds.any && !cam.map && cam.skip != WATER && cam.ey < CL_Y;
    cl_shade = cl_on && sky_S >= 6;                       /* by day */
    cl_ox = (float)(clouds.ax0 + clouds.wind * clouds.drift); cl_oz = (float)(clouds.az0 - clouds.drift / 4);
    sky_rows();
    if (cam.skip == WATER || cam.map) cam.fogu = cam.fogc;   /* (no day or dark air to tell apart) */
    {
        float f[3] = {cam.fx, cam.fy, cam.fz}, r[3] = {cam.rx, 0, cam.rz}, u[3] = {cam.ux, cam.uy, cam.uz};
        sky_setup(f, r, u, cam.th, cam.tv, cam.sky, cam.map, cam.skip == WATER);
    }
    plumes_setup();
    sky_any = sky_on || pl_any;        /* after all: this frame's flag */
    weather_prep();                                /* (once for the frame's strips) */
    nvis = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type) add_sprite(&mobs[i]);
#ifdef LK_HOTEL
    add_hotel_creatures();
#endif
    static const uint8_t twinkle[9] = {0, 1, 0, 1, 1, 1, 0, 1, 0};   /* food's glint: a small star of its own light */
    if (!eye_over) for (int k = 0; k < NFX; k++) {
        if (!fx[k].life) continue;
        if (fxg[k] == 6) { add_shape(fx[k].x, fx[k].y, fx[k].z, 0.4f, 0.4f, twinkle, 3, 3, fx[k].c, true); continue; }
        add_dot(fx[k].x, fx[k].y, fx[k].z, fxg[k] == 3 ? 0.3f + (130 - fx[k].life) * 0.004f : fxg[k] == 4 ? 0.02f + (24 - fx[k].life) * 0.003f : fxg[k] == 5 ? 0.025f : fxg[k] == 7 ? 0.09f : fxg[k] ? 0.15f : 0.11f, fx[k].c);
    }
    if (e.me) {                                    /* the player (type 0 art), facing myaw */
        mob_t me = {0};
        me.x = e.mx; me.y = e.my; me.z = e.mz;
        me.mx = fcos(e.myaw); me.mz = fsin(e.myaw);
#ifdef LK_COOP
        static stride_t mine;
        peer_step = stride(&mine, me.x, me.z);
#endif
        add_sprite(&me);
#ifdef LK_COOP
        peer_step = 0;
#endif
    }
#ifdef LK_COOP
    { mob_t o = {0}; float yaw; static stride_t theirs;
      if (coop_peer(&o.x, &o.y, &o.z, &yaw)) {
          o.mx = fcos(yaw); o.mz = fsin(yaw);
          peer_step = stride(&theirs, o.x, o.z);
          peer_on = coop_peer_act(&peer_now); o.hurt = peer_on && peer_now.hurt;
          if (peer_on && peer_now.sleep) add_sleeper((int)peer_now.lx, (int)peer_now.ly, (int)peer_now.lz);
          else add_sprite(&o);
          peer_step = 0; peer_on = false;
      } }
#endif
    if (!eye_over) { add_fish(); add_small(); add_signs(); }
}

/* ---------- sampling ---------- */

/* The march stops at any water; flowing water stands lower (water_h16). The ray
 * hits where it entered the cell if that is under the surface, else the surface
 * if it gets down to it before it leaves the cell, else it steps on: through
 * more water here, and the march goes on once it is out of the water. Only rays
 * that reach flowing water come here: the march loop itself is left as it is,
 * which keeps the usual frame as fast as before. */
/* Levels of flowing water already looked up (until the world changes): a view
 * of it asks for the same few hundred cells again and again, each an edit-table lookup. */
#define WLC_N 128
struct { int16_t x, z; uint8_t y, lvl : 4, flow : 4, cn[4]; } wlcs[NCORES][WLC_N];   /* flow 0: flow and cn not worked out yet (lvl 0..8 and flow 0..9 share a byte: 11 B an entry, not 12) */
uint32_t wlc_vers[NCORES];
#define wlc     wlcs[CORE]                  /* (each core fills its own: drawing on two cores) */
#define wlc_ver wlc_vers[CORE]

#define WLC_REC 0
static int wlc_slot(int x, int y, int z)       /* the cache entry of a WATER cell, filled with its level */
{
    if (wlc_ver != world_ver) {
        for (int k = 0; k < WLC_N; k++) wlc[k].y = 0xFF;
        wlc_ver = world_ver;
    }
    unsigned k = ((unsigned)x * 7u + (unsigned)z * 13u + (unsigned)y * 3u) & (WLC_N - 1);
    if (WLC_REC || wlc[k].x != x || wlc[k].z != z || wlc[k].y != y) {
        wlc[k].x = (int16_t)x; wlc[k].z = (int16_t)z; wlc[k].y = (uint8_t)y;
        wlc[k].lvl = (uint8_t)water_level(x, y, z); wlc[k].flow = 0;
    }
    return (int)k;
}
static int level_at(int x, int y, int z) { return wlc[wlc_slot(x, y, z)].lvl; }   /* as water_level */
static int height_of(int lvl) { return lvl && lvl < 8 ? 16 - 2 * lvl : 16; }

/* Which way flowing water runs: downhill, toward lower water or open cells beside it. */
static int flow_of(int x, int y, int z, int wh)
{
    static const int8_t d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int vx = 0, vz = 0;
    for (int k = 0; k < 4; k++) {
        int nx = x + d4[k][0], nz = z + d4[k][1], b = get(nx, y, nz), nh;
        if (b == WATER) nh = height_of(level_at(nx, y, nz));
        else if (b == AIR) nh = 0;
        else continue;
        vx += (wh - nh) * d4[k][0]; vz += (wh - nh) * d4[k][1];
    }
    return 1 + ((vx > 0) - (vx < 0) + 1) * 3 + ((vz > 0) - (vz < 0) + 1);
}

/* How high water stands in a cell, as Minecraft's surface sees it: 1 with water
 * on it (falling), its level's height, 0 open, -1 solid (left out). */
static float stand_of(int x, int y, int z)
{
    int b = get(x, y, z);
    if (b == WATER) return get(x, y + 1, z) == WATER ? 1.0f : (float)height_of(level_at(x, y, z)) * (1.0f / 16);
    return bflag[b] & F_SOLID ? -1.0f : 0.0f;
}

/* One corner of a flowing surface, Minecraft's calculateAverageHeight: full
 * beside a fall, else the water around it averaged, fuller water (a source)
 * counting ten times. c the cell, a and b beside it, d across the corner. */
static float corner_of(float c, float a, float b, float d)
{
    if (a >= 1 || b >= 1) return 1;
    float h[4] = {c, a, b, d}, s = 0, w = 0;
    int n = a > 0 || b > 0 ? 4 : 3;                         /* the corner across counts once water reaches it */
    if (n == 4 && d >= 1) return 1;
    for (int k = 0; k < n; k++) {
        if (h[k] >= 0.8f) { s += h[k] * 10; w += 10; }
        else if (h[k] >= 0) { s += h[k]; w += 1; }
    }
    return s / w;                                           /* c >= 0: never 0 / 0 */
}

/* The heights of a flowing cell's 4 top corners (-x-z, +x-z, -x+z, +x+z) in 1/255. */
static void corners_of(int x, int y, int z, uint8_t cn[4])
{
    float g[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) g[i][j] = stand_of(x + i - 1, y, z + j - 1);
    for (int k = 0; k < 4; k++) {
        int i = k & 1 ? 2 : 0, j = k & 2 ? 2 : 0;
        cn[k] = (uint8_t)(corner_of(g[1][1], g[i][1], g[1][j], g[i][j]) * 255.0f + 0.5f);
    }
}

/* How far a point of the ray (at t) is over a flowing cell's sloped surface (q: its corners, in blocks). */
static inline float over_surface(const float q[4], const float e[3], const float d[3], const int c[3], float t)
{
    float u = e[0] + d[0] * t - (float)c[0], v = e[2] + d[2] * t - (float)c[2];
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    float lo = q[0] + (q[1] - q[0]) * u, hi = q[2] + (q[3] - q[2]) * u;
    return e[1] + d[1] * t - (float)c[1] - (lo + (hi - lo) * v);
}

static __attribute__((noinline)) void low_water(float ox, float oy, float oz, float dx, float dy, float dz, int maxd, hit_t *h)
{
    float d[3] = {dx, dy, dz}, e[3] = {ox, oy, oz}, inv[3];
    for (int a = 0; a < 3; a++) inv[a] = d[a] != 0 ? 1.0f / d[a] : 0;
    int c[3] = {h->x, h->y, h->z};
    float tf = (float)h->t * (1.0f / ONE);
    for (int k = 0; k < 64; k++) {
        int lvl = level_at(c[0], c[1], c[2]), wh = height_of(lvl);
        h->x = c[0]; h->y = c[1]; h->z = c[2]; h->t = (int)(tf * ONE); h->wh = wh;
        float q[4];
        if (lvl == 8) h->flow = FLOW_FALL;
        else if (!lvl) h->flow = 0;
        else {                                              /* worked out once per cell */
            int k = wlc_slot(c[0], c[1], c[2]);
            if (WLC_REC || !wlc[k].flow) {
                uint8_t cn[4];
                int f = flow_of(c[0], c[1], c[2], wh);
                corners_of(c[0], c[1], c[2], cn);
                k = wlc_slot(c[0], c[1], c[2]);             /* the neighbours' lookups may have taken its entry */
                wlc[k].flow = (uint8_t)f;
                memcpy(wlc[k].cn, cn, sizeof cn);
            }
            h->flow = wlc[k].flow;
            for (int i = 0; i < 4; i++) q[i] = (float)wlc[k].cn[i] * (1.0f / 255);
        }
        if (wh == 16) return;                               /* full: hit as the march found it */
        float f0 = over_surface(q, e, d, c, tf);
        if (f0 <= 0) return;                                /* entered under the surface */
        float out = 1e30f;
        int ax = 0;
        for (int a = 0; a < 3; a++)
            if (d[a] != 0) {
                float tt = ((float)(c[a] + (d[a] > 0)) - e[a]) * inv[a];
                if (tt < out) { out = tt; ax = a; }
            }
        float f1 = over_surface(q, e, d, c, out);
        if (f1 <= 0) {                                      /* it reaches the sloped surface in this cell: close in once */
            float t0 = tf, t1 = out, t = tf + (out - tf) * f0 / (f0 - f1), f = over_surface(q, e, d, c, t);
            if (f > 0) { t0 = t; f0 = f; } else { t1 = t; f1 = f; }
            h->t = (int)((t0 + (t1 - t0) * f0 / (f0 - f1)) * ONE); h->side = 1;
            return;
        }
        c[ax] += d[ax] > 0 ? 1 : -1;                        /* over it, into the next cell */
        tf = out;
        h->side = ax;
        if (c[1] < 0 || c[1] >= WH || out * ONE > (float)maxd) { h->b = AIR; return; }
        if (get(c[0], c[1], c[2]) == WATER) continue;
        float r = out - 1.0f / 512;                         /* the march tests the cells it steps into */
        int t0 = (int)(r * ONE);
        VISCTX(3);
        march(e[0] + dx * r, e[1] + dy * r, e[2] + dz * r, dx, dy, dz, maxd - t0, cam.skip, true, h);
        VISCTX(0);
        h->wh = 16; h->flow = 0;
        if (h->b != AIR) h->t += t0;
        if (h->b != WATER) return;
        c[0] = h->x; c[1] = h->y; c[2] = h->z;
        tf = (float)h->t * (1.0f / ONE);
    }
}

/* What a hit looks like (o: where its ray started; map: the map view, a constant where it is called). */
/* The water's look at a column: the zones' looks (dry, cold, lush) in the 5x5 columns around it, as weights of 32,
   so a zone's edge fades over about 5 blocks (as Minecraft blends a biome's water). */
static __attribute__((noinline)) void water_tint(int x, int z, samp_t *s)
{
    int n[4] = {0}, c = in_window(x, z) ? col_look(x, z) & 3 : 0, m = 0;
    for (int dz = -2; dz <= 2; dz++)
        for (int dx = -2; dx <= 2; dx++)                   /* (water columns only: a shore's land carries its spot's look, not the zone's) */
            if (!in_window(x + dx, z + dz)) { n[c]++; m++; }
            else if (colh_at(x + dx, z + dz) <= SEA) { n[col_look(x + dx, z + dz) & 3]++; m++; }
    if (!m) { n[c] = m = 1; }
    s->wd = (uint8_t)(n[LOOK_DRY] * 32 / m); s->wk = (uint8_t)(n[LOOK_COLD] * 32 / m); s->wu = (uint8_t)(n[LOOK_LUSH] * 32 / m);
}

/* Grass and leaves blend like the water: the looks in the 5x5 columns around, as weights of 32, the as-made look the rest, so
   a land's edge fades over about 5 blocks (Minecraft's biome colour map is blended over a radius too). Where all five
   probe columns agree the sample is one plain palette and costs nothing more. */
static LK_HOT __attribute__((noinline)) void look_mix(int x, int z, int row, int lv, samp_t *s)
{
    if (!in_window(x - 4, z - 4) || !in_window(x + 4, z + 4)) return;
    if ((col_look(x - 4, z - 4) & 3) == lv && (col_look(x + 4, z - 4) & 3) == lv && (col_look(x - 4, z + 4) & 3) == lv &&
        (col_look(x + 4, z + 4) & 3) == lv && (col_look(x, z) & 3) == lv) return;
    int n[4] = {0};
    for (int dz = -4; dz <= 4; dz += 2)                    /* 25 columns spread over 9x9: a tree's crown (5 wide) takes its land's mix whole, not its own columns' */
        for (int dx = -4; dx <= 4; dx += 2) n[col_look(x + dx, z + dz) & 3]++;
    s->po = look_po[row][0];
    s->wd = (uint8_t)(n[LOOK_DRY] * 32 / 25); s->wk = (uint8_t)(n[LOOK_COLD] * 32 / 25); s->wu = (uint8_t)(n[LOOK_LUSH] * 32 / 25);
    s->key ^= (int)((((unsigned)s->wd | (unsigned)s->wk << 6 | (unsigned)s->wu << 12) * 2654435761u >> 16) << 12 & 0xFFFF000u);   /* (the weights in the key: two samples differ where they differ) */
}

extern int look_winter;                                /* render_tex.c: the season shown is winter (snow on the grass) */

/* Grass patches: within one land the grass drifts drier or lusher over about 8 blocks (smooth noise), by the same weights
   the land's edge uses, so a big meadow is not one tile. Costs no RAM; where the noise is middling (about a twelfth of the ground) the
   sample is the plain land's. Not under snow: a patch's straw would show through it. Read where the ray hit, to 1/16 of a
   block, not once per block: the weights and the darkness are not in the key, so the grid blends them between its
   corners (grid_row) and no block's edge shows in a patch. */
static __attribute__((noinline)) void grass_patch(float wx, float wz, int lv, samp_t *s)
{
    int p = vnoise2(ffloor(wx * 16.0f), ffloor(wz * 16.0f), 7, 71) - 128, a = (p < 0 ? -p : p) - 10;
    if (a <= 0) return;
    int w = a * 12 / 118;                                  /* up to 12 of 32: straw, never cream */
    if (p < 0) s->k = s->k * (256 - a * 36 / 118) >> 8;   /* (a dry patch is a little darker too) */
    if (p < 0) { if (lv == LOOK_DRY) return; if (s->wd + s->wk + s->wu + w > 32) w = 32 - s->wd - s->wk - s->wu; s->wd = (uint8_t)(s->wd + w); }
    else { if (lv == LOOK_LUSH) return; if (s->wd + s->wk + s->wu + w > 32) w = 32 - s->wd - s->wk - s->wu; s->wu = (uint8_t)(s->wu + w); }
}

#ifndef SUN_STEPS
#define SUN_STEPS 7                         /* the sun is 0.5 degrees, near a point: a hair's gap blocks it whole, so growing steps cannot miss a real umbra (an iq-SDF-soft-shadow insight, voxel-adapted); penumbra comes from the grid blend instead */
#endif
#ifndef SUN_GROW
#define SUN_GROW 2.4f                       /* steps 0.8, 1.6, 2.4, 3.2, 4.0 then 9.5, 23: four hair-gaps inside 4 blocks, then what a wall 10 and 24 blocks tall throws */
#endif
#ifndef SUN_FAR
#define SUN_FAR 24.0f                       /* past 24 blocks a cast shadow is beyond the 20-block view anyway */
#endif
#ifndef SUN_K
#define SUN_K 150
#endif
#ifndef AO_NEAR
#define AO_NEAR 4.0f                        /* blocks: farther, a block is a few pixels and its corners are lost in them; the effect fades out toward it, so no edge shows */
#endif
#ifndef AO_STEP
#define AO_STEP 40                         /* a fully shut corner takes 47% of the light */
#endif
/* The sun map (exact: the picture is the same with or without it). A face's sun march looks at SUN_STEPS cells along the sun's
   direction; for a column it is certain that every one of them is air when the face is at or above a height that depends on the
   blocks in the columns up-sun (their highest block, less the sun's rise over the distance). That height is kept per column as a nibble,
   relative to the column's own ctop (-4..+10; 15: no certainty), built once per change of the sun (more than SM_E in a component of
   sun_L), of any ctop or of the window (render_frame, before the cores split), only read by the draw. A face the map clears skips
   the march; any other is marched as always. */
#define SM_E 0.015f
uint8_t sm_tab[WIN * WIN / 2];
#if LK_GOV
static bool gov_smb;                       /* the sun map was rebuilt since the governor last looked (render_gov_step) */
#endif
struct { int ox, oz, rox, roz; uint32_t ver; float L[3]; bool ok; } sm;
bool sm_uses[NCORES];                              /* this frame's check (rows) said the map is current */
static inline bool sm_current(void)
{
    return sm.ok && sun_on && sm.ox == ox && sm.oz == oz && sm.rox == rox && sm.roz == roz && sm.ver == ctop_ver &&
           fabsf(sun_L[0] - sm.L[0]) <= SM_E && fabsf(sun_L[1] - sm.L[1]) <= SM_E && fabsf(sun_L[2] - sm.L[2]) <= SM_E;
}
/* Is a face at (column cx, cz; height py) certainly in the sun's light as far as the march goes? */
static inline bool sm_lit(int cx, int cz, float py)
{
    if ((unsigned)(cx - ox) >= WIN || (unsigned)(cz - oz) >= WIN) return false;
    int c = col_of(cx, cz), n = sm_tab[c >> 1] >> ((c & 1) << 2) & 15;
    return n != 15 && py >= (float)(ctop[c] + n - 4);
}

/* A water sample's colour at texel (u, v) and distance t: its base palette mixed with the zones' by its weights. */
static inline uint16_t tinted(const samp_t *c, int u, int v, int t);

/* The cold parts of shade(), not inlined: a bed or branch, a wild plant, and the water's mirror each take code a frame's hot loop
   does not need in the SRAM (LK_HOT) or the flash cache. */
static __attribute__((noinline)) int bed_light(int qx, int qy, int qz)
{
        static const int8_t bn[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        int lvl = 0;
        for (int i = 0; i < 5; i++) { int l = light_at(qx + bn[i][0], qy + bn[i][1], qz + bn[i][2]); if (l > lvl) lvl = l; }
    return lvl;
}

static __attribute__((noinline)) void wild_form(int wild, uint32_t sh, int tg, samp_t *s, int *tb, int *wpo, int *wtone)
{
        int tu = s->u >> FX & 7, tv = s->v >> FX & 7, pt = form_px(wild, sh, tu, tv);
        if (tg) { int fu = (s->u >> (FX - 2)) & 31, fv = (s->v >> (FX - 2)) & 31; s->tg = 2 + (fu == 0 || fu == 31 || fv == 0 || fv == 31); }   /* (aimed: its outline from where on the block, not the part) */
        if (pt < 0) pt = 0;
        s->u = (form_col0[wild] + pt) << FX; s->v = ((tu * 5 + tv * 3 + ps_r(sh)) & 7) << FX;
        *wtone = ps_t(sh); *wpo = plant_pal(wild, pt, *wtone, tb); s->b = *tb;
}

static __attribute__((noinline)) void water_mirror(float dx, float dy, float dz, samp_t *s)
{
        float nn = dx * dx + dy * dy + dz * dz;            /* the ray's length squared: the corners' rays are near one, wider at the frame's edge, so both of the flat water's reads normalise by it */
        float qn = 1.0f, inv;                              /* 1 / length: the rows' own sqrt (newton from a near guess, three rounds) */
        for (int k2 = 0; k2 < 3; k2++) qn = qn * (1.5f - 0.5f * nn * qn * qn);
        inv = qn;                                          /* inv scales into unit */
        float cos_th = -dy * inv;                          /* the ray's cosine to the flat surface, and the reflect ray's sine of elevation: one number, the flat water turns the down look straight up */
        int sj = 0, gw = 0;
        float ri, rj, zc;
        if (pl_project(dx, -dy, dz, &ri, &rj, &zc)) {      /* the reflect ray's row: behind the eye's forward is the horizon's up (the row at the top) */
            if (rj < 0) rj = 0;
            if (rj >= RH) rj = RH - 1;
            sj = (int)rj;
        }
        if (sun_on) {
            float cg = (dx * sun_L[0] - dy * sun_L[1] + dz * sun_L[2]) * inv;   /* the reflect ray against the sun itself: its streak */
            if (cg > 0.985f && sun_L[1] > 0.f) {           /* inside 10 degrees of the sun's mirror: the streak, full within about 3 degrees */
                gw = (int)((cg - 0.985f) * 512.0f);
                if (gw > 7) gw = 7;
            }
        }
        float p5 = 1.0f - cos_th;                          /* (1 - cos)^5 by three squares */
        p5 *= p5;
        p5 *= 1.0f - cos_th;
        int wrf = (int)(32.0f * (0.05f + 0.95f * p5));
        if (wrf < 1) wrf = 1; else if (wrf > 31) wrf = 31;
        s->under = (uint16_t)(sj << 8 | gw << 5 | wrf);    /* (tinted() reads it: bit 32 the streak of seven, the low bits the mirror's strength; the scatter byte is gone, the sun in it comes through the sky row) */
}

/* LK_DEV only: the frame-capture hooks (checks/hal_capture.c, `make capture-lk`). A ray that ends reports what ended it, how far, the light it
   was given, whether the sun-shadow march shadowed it and its tile's raw colour; a shipping build compiles all of it away. */
#ifdef LK_DEV
#define CAPX(...) __VA_ARGS__
void (*render_cap_ray)(const cap_ray_t *r);
void (*render_cap_sprite)(int i, int j);
bool render_cap_nohud;
bool render_exact;                                    /* every ray its own colour: no shared patches (a drawing's pixels measured against an empty frame) */
#define EXACT() render_exact
static int cap_sun, cap_marches, cap_far_steps;           /* this ray: 0 sun march not made, 1 lit, 2 shadowed; sun marches walked; far-grid cells walked */
static bool cap_far;                                      /* this ray ended on the far view's grid */
#else
#define EXACT() 0
#define CAPX(...)
#endif

/* LK_STATS (prof.sh --stats): counts of how a frame's cells were drawn and why the coarse ones split, printed by the picoplay host at
   the end of a run (hal/hal_picoplay.c). Off: no code. Per core, like every static the draw writes. */
#ifdef LK_STATS
#define ST_LIST(X) X(PX) X(RAYS) X(STEPS) X(R_MISS) X(R_LEAF) X(R_WATER) X(R_SOLID) X(C4) X(F4) X(S4_LIGHT) X(S4_LOOK) X(S4_SAMEBLK) X(S4_BLOCK) X(S4_LEAFWALL) X(S4_MISS) X(S4_WATER) X(S4_CROSS) X(S4_FAR) X(S4_TCAP) \
    X(SUN_RAYS) X(SUN_SKIP) X(SUN_BAD) X(SM_BUILD) X(SUN_H0) X(SUN_H1) X(SUN_H2) X(SUN_H3) X(SUN_H4) X(SUN_H5) X(SUN_H6) X(SUN_N) X(AO_RAYS) X(AO_HIT) X(E4_MIDS) X(E4_SKIP) X(E2_INNER) X(E2_SKIP) X(C2) X(C2_FAST) X(C2_LERP) X(C2_FLATSLOW) X(C2_TRACED) X(T2_LIGHT) X(T2_LOOK) X(T2_SAMEBLK) X(T2_BLOCK) X(T2_LEAFWALL) X(T2_MISS) X(T2_WATER) X(T2_CROSS) X(T2_FAR) X(T2_TCAP)
#define ST_ENUM(n) ST_##n,
enum { ST_LIST(ST_ENUM) ST_N };
#define ST_NAME(n) #n,
static const char *const st_names[] = {ST_LIST(ST_NAME)};
static uint32_t st_n[NCORES][ST_N];
#define ST(x) (st_n[CORE][ST_##x]++)
#define STADD(x, n) (st_n[CORE][ST_##x] += (uint32_t)(n))
#else
#define ST(x) ((void)0)
#define STADD(x, n) ((void)0)
#endif

static inline __attribute__((always_inline)) void shade(const hit_t *h, float ox, float oy, float oz, float dx, float dy, float dz, bool map, samp_t *s)
{
    float tf = (float)h->t * (1.0f / ONE);
    s->under = 0;                                          /* a dry sample's top byte carries the fog's scatter tint (the water's colour sits there only when it is water) */
    if (sun_on && !cam.map && cam.skip != WATER && !mood.cave && h->t > cam.fog_t0) {   /* (ONE is a power of two: the same test in ints) */
        float fd = dx * sun_L[0] + dy * sun_L[1] + dz * sun_L[2];
        if (fd > 0.f) s->under = (uint16_t)((int)(fd * 255.f) << 8);
    }
    float hx = ox + dx * tf - cam.bx, hy = oy + dy * tf, hz = oz + dz * tf - cam.bz;
    float u, v;
    int face, plane, qx = h->x, qy = h->y, qz = h->z, tb = h->b, wild = -1;
    uint32_t wsh = 0;                                      /* the wild form's shape (plant_cell) */
      /* q: the air cell in front of the face; tb: the block whose picture it is; wild: a wild form's (form_px) */
    bool thin = (h->b == LOG || h->b == LOG_X || h->b == LOG_Z) && h->y >= 0 && h->y < WH && in_window(h->x, h->z) && (branch_r(vox_at(col_of(h->x, h->z), h->y)) || (vox_at(col_of(h->x, h->z), h->y) & BM) == LEAVES);   /* a branch, or a twig in a leaf */
    const uint8_t bf = bflag[h->b]; const bool bl = (bf & (F_LIGHT | F_GLOW)) != 0;
    bool sub = (bf & F_SUB) || is_bed(h->b) || thin || h->wh < 16;   /* small boxes (and low water) are lit by their own cell */
    if (h->side == 0)      { u = hz; v = hy; face = 0; plane = h->x; if (!sub) qx -= dx < 0 ? -1 : 1; }
    else if (h->side == 1) { u = hx; v = hz; face = dy < 0 ? 1 : 2; plane = (h->y * 16 + h->wh) | (h->wh < 16 ? ((h->x & 1) | (h->z & 1) << 1) << 11 : 0);   /* sloped: each cell its own */ if (!sub) qy -= dy < 0 ? -1 : 1; }
    else if (h->side == 2) { u = hx; v = hy; face = 3; plane = h->z; if (!sub) qz -= dz < 0 ? -1 : 1; }
    else                   { u = hx; v = hy; face = 0; plane = h->x;   /* a plant picture (a bloom: its land's look; a wild one: its form's, world.h plant_form) */
                             if (h->b >= FLOWER_R && h->b <= FLOWER_W) { int pf; plant_cell(h->b, h->x, h->y, h->z, &pf, &wsh); face = form_face[pf]; if (!form_own[pf]) tb = SAPLING; if (pf != PF_MUSH) wild = pf; } }
    if (h->b == DOOR) face = h->side == 1 ? 2 : get(h->x, h->y - 1, h->z) == DOOR;   /* its own faces: lower, upper half, edges */
    int lvl = 7;
    if (!bl) lvl = light_at(qx, qy, qz);
    if (thin || is_bed(get(qx, qy, qz))) {                 /* the lit cell is a bed or a branch (solid, so dark): take the brightest air around it; the bed's own faces, and a wall behind it */
        lvl = bed_light(qx, qy, qz);
    }
    if (map && lvl < sky_S && ((float)qx < cam.lo[0] || (float)qx >= cam.hi[0] || (float)qz < cam.lo[2] || (float)qz >= cam.hi[2]))
        lvl = sky_S;                                       /* a cut side of the map: in the open */
    if (h->b == GRAVE && lvl < 3) lvl = 3;                 /* a grave shows faintly in the dark; it lights nothing */
    int tg = h->x == tgt_x && h->y == tgt_y && h->z == tgt_z;
    s->b = tb; s->face = face; s->k = lk[lvl];
    if (wet_k < 256 && lvl >= sky_S && h->b != WATER && !bl) s->k = s->k * wet_k >> 8;   /* (lvl in the key: the same) */
    s->tg = tg; s->t = h->t; s->wa = 32; s->wd = s->wk = s->wu = 0; s->cov = rock_over(qx, qz, qy + 1) ? day_w(qx, qy, qz) : 32;   /* (rock overhead: its distance is the dark, not the day's air) */
    s->u = (int)(u * (8.0f * ONE)); s->v = (int)(v * (8.0f * ONE));
    int wpo = -1, wtone = 0;
    if (wild >= 0) {                                       /* a wild form: its part's column, a grain down it by the texel */
        wild_form(wild, wsh, tg, s, &tb, &wpo, &wtone);
    }
    s->key = (tb | face << 6 | lvl << 8 | tg << 11 | (plane & 0xFFFF) << 12) ^ wtone << 21;   /* (a tone: on the plane's bits) */
    s->fire = lvl ? 0 : 2;                                 /* (level 0 is in the key: no key bit for it) */
    if (lvl && !bl && qy >= 0 && qy < WH && in_window(qx, qz)) {   /* the torch, not the sky, gives this light: its warm shade */
        int tl = cell_light(vox_at(col_of(qx, qz), qy)), hl = held_at(qx, qy, qz);
        if ((hl > tl ? hl : tl) >= lvl) { s->fire = 1; s->key = (int)((unsigned)s->key | 1u << 31); }   /* (in the key: a patch is all firelit or all not) */
    }
    if (cl_shade && !GOV_LT(LT_CLOUD) && lvl >= sky_S && !bl && cl_shades((hx + cam.bx - cl_ox) * (1.0f / CLC) - 0.5f, (hz + cam.bz - cl_oz) * (1.0f / CLC) - 0.5f)) {
        s->k = s->k * CL_SHADE >> 8; s->key |= 1 << 30;     /* a cloud's shadow: the sun's light off, the sky's left */
        int tl = cell_light(vox_at(col_of(qx, qz), qy)), hl = held_at(qx, qy, qz);
        if (hl > tl) tl = hl;
        if (tl) { int k2 = s->k + lk[tl] * 3 / 4; s->k = k2 > lk[7] ? lk[7] : k2; s->key |= 1 << 29; }   /* a torch fills the shade back in, its own warm light shows */
    }
    if (sun_on && lvl >= sky_S && s->fire != 1 && !bl && h->side != 3) {   /* the sun's face work, one dot for all of it: the cast shadow below, the low sun's gold through fd */
        float nx = h->side == 0 ? (dx < 0 ? 1.f : -1.f) : 0.f, ny = h->side == 1 ? (dy < 0 ? 1.f : -1.f) : 0.f, nz = h->side == 2 ? (dz < 0 ? 1.f : -1.f) : 0.f;
        float fd = nx * sun_L[0] + ny * sun_L[1] + nz * sun_L[2];   /* the face toward the sun: 0 face on, 1 square in it */
        float px = hx + cam.bx + nx * 0.02f, py = hy + ny * 0.02f, pz = hz + cam.bz + nz * 0.02f;
        bool sh = false;
        if (fd > 0.f) {                                    /* the sun over the face's horizon: no march to waste */
            ST(SUN_RAYS);
            float tt = 0.8f;                                   /* first sample a short block's length out (the own block's corner must not shade its face) */
            bool lit = sm_uses[CORE] && sm_lit(ffloor(px), ffloor(pz), py);   /* (the sun map: certainly all air along it) */
            if (lit) ST(SUN_SKIP);
#ifdef LK_STATS
            bool marched = true;                               /* (the stats build marches anyway, to count a map that is wrong) */
#else
            bool marched = !lit;
#endif
            const float sLx = sun_L[0], sLy = sun_L[1], sLz = sun_L[2];
            for (int i = 0; marched && i < SUN_STEPS; i++) {
                int cx = ffloor(px + sLx * tt), cy = ffloor(py + sLy * tt), cz = ffloor(pz + sLz * tt);
                if (cy >= WH || tt > SUN_FAR) break;
                ST(SUN_N);
#ifdef LK_STATS
                if (bflag[get(cx, cy, cz)] & F_SOLID) st_n[CORE][ST_SUN_H0 + i]++;
#endif
                if (bflag[get(cx, cy, cz)] & F_SOLID) { sh = true; break; }
                tt = i < 4 ? tt + 0.8f : tt * SUN_GROW;
            }
            if (lit) { if (sh) ST(SUN_BAD); sh = false; }
            CAPX(cap_sun = sh ? 2 : 1; if (marched) cap_marches++;)
        }
        if (sh) { s->k = s->k * SUN_K >> 8; s->key ^= 1 << 27; }
        else if (sun_warm && !s->fire && !(s->key & 1 << 30) && fd > 0.25f) s->fire = 3;   /* the low sun's beam: the face the sun lights leans gold, the shade keeps the sky's blue; no key bit (the grid dithers the seam) */
    }
    if (tf < AO_NEAR && !GOV_LT(LT_AO) && s->k >= 13 && !sub && h->side != 3 && h->b != WATER && !(bf & (F_LIGHT | F_GLOW | F_CROSS))) {   /* ambient occlusion: a face is darker toward a corner where blocks meet (0fps's vertex AO, read here at the sample's own spot, so the grid's blend makes it smooth) */
        ST(AO_RAYS);
        int ua = h->side == 0 ? 2 : 0, va = h->side == 1 ? 2 : 1;       /* the face's two axes (0 x, 1 y, 2 z) */
        int fu = (int)((u - (float)ffloor(u)) * 256.0f), fv = (int)((v - (float)ffloor(v)) * 256.0f);
        int cr[2][2];                                       /* each corner's shut-ness 0..3, from the 3x3 cells in the face's plane: kept per core (the rays of a cell share a face) */
        uint32_t *ae = NULL, ak = 0, ap = 0;
        bool ahit = false;
        if (in_window(qx, qz) && (unsigned)qy < WH) {
            ak = (uint32_t)(col_of(qx, qz) * WH + qy) * 3 + (uint32_t)h->side + 1;
            ae = &aomemo[CORE][(qx * 5 + qy * 3 + qz * 7 + h->side) & (AO_N - 1)];
            if ((*ae & 0xFFFFFFu) == ak) { ap = *ae >> 24; ahit = true; ST(AO_HIT); }
        }
        if (!ahit) {
            int sl[3][3];
            for (int du = -1; du <= 1; du++)
                for (int dv = -1; dv <= 1; dv++) {
                    if (!du && !dv) continue;
                    sl[du + 1][dv + 1] = (bflag[get(qx + (ua == 0 ? du : 0) + (va == 0 ? dv : 0), qy + (ua == 1 ? du : 0) + (va == 1 ? dv : 0), qz + (ua == 2 ? du : 0) + (va == 2 ? dv : 0))] & F_SOLID) != 0;
                }
            for (int cu = 0; cu < 2; cu++)
                for (int cv = 0; cv < 2; cv++) {
                    int s1 = sl[cu * 2][1], s2 = sl[1][cv * 2], c = sl[cu * 2][cv * 2];
                    cr[cu][cv] = s1 && s2 ? 3 : s1 + s2 + c;
                    ap |= (uint32_t)cr[cu][cv] << (cu * 4 + cv * 2);
                }
            if (ae) *ae = ak | ap << 24;
        } else
            for (int cu = 0; cu < 2; cu++)
                for (int cv = 0; cv < 2; cv++) cr[cu][cv] = (int)(ap >> (cu * 4 + cv * 2) & 3);
        int d = (cr[0][0] * (256 - fu) * (256 - fv) + cr[1][0] * fu * (256 - fv) + cr[0][1] * (256 - fu) * fv + cr[1][1] * fu * fv) >> 8;   /* 0..768 */
        int fade = (int)((1.0f - tf * (1.0f / AO_NEAR)) * 256.0f), k16 = s->k * (256 - ((d * AO_STEP >> 8) * fade >> 8)), thr = (((s->u >> (FX - 1)) * 7 + (s->v >> (FX - 1)) * 13) & 15) * 16;   /* k has 32 steps: a fade would band, so the part between two steps goes to one or the other by a pattern in the texels (a dither) */
        s->k = (k16 >> 8) + ((k16 & 255) > thr);
    }
    if (grown[h->b][face]) s->k = s->k * grown_face[face] >> 8;   /* a grown block's face light (its tile serves every face) */
    if (!cam.map && cam.skip != WATER && !mood.cave && h->b == WATER && h->side == 1 && dy < 0 && !GOV_LT(LT_WATER)) {   /* the water's mirror: what a deep top face's flat reflection sees of the sky (the reflect ray is the world's rows turned up, by the rays' own projection), fading with Schlick's Fresnel — a look steep down the mirror nearly none, a look far across it nearly the whole sky */
        water_mirror(dx, dy, dz, s);
    }
    int row = look_row[h->b] - 1;
    if (row < 0) { s->po = wpo >= 0 ? wpo : tex_off[tb - 1]; return; }
    int lk = col_look(h->x, h->z), wt = col_wet(h->x, h->z) >= 2, lv = row == 10 ? farm_look(h->x, h->y, h->z) : row == 9 ? (wt ? 3 : lk & 3) : row < 2 || row >= 6 ? lk & 3 : row == 2 ? ((lk & 8) ? 1 : (lk & 3) == LOOK_DRY && !wt ? 2 : ((lk & 3) || wt) ? 3 : 0) : lk & LOOK_DEAD ? 1 + (lk >> 3 & 1) : (lk & 3) >= LOOK_COLD || wt ? 3 : 0;
    if (h->b == WATER) { lv = 0; if (GOV_LT(LT_WATER)) { if (in_window(h->x, h->z)) lv = lk & 3; } else water_tint(h->x, h->z, s); }   /* (dropped: the column's own palette, no mixture to colour three times) */   /* the look is not the column's own: the zones' mix around it (see water_tint) */
    s->po = look_po[row][lv] | (row < 2 ? lv << 12 : 0);   /* (a leaf's or grass's pattern rides in po's top bits: see color) */
    s->key ^= lv << (h->b == WATER ? 26 : 28);              /* (water's: under its flow bits, on its plane's) */
    if (row < 2 && !GOV_LT(LT_MIX)) look_mix(h->x, h->z, row, lv, s);
    if (row == 0 && !look_winter && !GOV_LT(LT_MIX)) grass_patch(hx + cam.bx, hz + cam.bz, lv, s);
    if (h->b == LEAVES && leaf_apple(h->x, h->y, h->z)) { s->po |= 1 << 14; s->key ^= 1 << 26; }   /* a ripe apple on it (color() draws it; a patch never spans a leaf with and one without) */
}

#ifdef LK_SPLIT
/* One shade() per map value, called not inlined: it was inlined at each of sample()'s two calls and each of trace()'s
   three uses (code the instruction cache has to hold; the map's copy is cold). */
static LK_HOT __attribute__((noinline)) void shade_n(const hit_t *h, float ox, float oy, float oz, float dx, float dy, float dz, samp_t *s) { shade(h, ox, oy, oz, dx, dy, dz, false, s); }
static __attribute__((noinline, cold)) void shade_m(const hit_t *h, float ox, float oy, float oz, float dx, float dy, float dz, samp_t *s) { shade(h, ox, oy, oz, dx, dy, dz, true, s); }
#define shade_call(h, ox, oy, oz, dx, dy, dz, map, s) ((map) ? shade_m(h, ox, oy, oz, dx, dy, dz, s) : shade_n(h, ox, oy, oz, dx, dy, dz, s))
#else
#define shade_call(h, ox, oy, oz, dx, dy, dz, map, s) shade(h, ox, oy, oz, dx, dy, dz, map, s)
#endif

static inline uint16_t miss_fog(int t) { int w = TCAP - 1 - t; return w <= 0 ? cam.fogu : w >= 32 ? cam.fogc : blend565(cam.fogu, cam.fogc, w); }   /* a fog miss: t says the daylight there */
uint16_t fog_nows[NCORES];   /* the fog colour the next colour() fades to: tinted() sets it by whether rock is overhead */
#define fog_now fog_nows[CORE]
static inline uint16_t color(int b, int po, int face, int k, int tg, int u, int v, int t);

static __attribute__((noinline)) void sample_water(hit_t *h, float ox, float oy, float oz, float dx, float dy, float dz, int maxd, bool map, samp_t *s)   /* (the water's moving texture and what shows through it: out of the hot loop) */
{
    if (h->flow && h->flow != 5) {                            /* moving water: the texture runs downhill (or down) */
        int off = (int)(wanim & 7) << FX, fx = (h->flow - 1) / 3 - 1, fz = (h->flow - 1) % 3 - 1;
        if (h->flow == FLOW_FALL) { if (h->side != 1) s->v += off; }
        else if (h->side == 1) { s->u -= fx * off; s->v -= fz * off; }
        else s->u -= (h->side == 0 ? fz : fx) * off;
        s->key |= (int)((unsigned)h->flow << 28);
        flow_drawn = true;
    }
    if (cam.skip == WATER) return;                          /* under water: as before */
    if (GOV_LT(LT_SEE) && h->t > LK_SEE_FAR * ONE) return;  /* far off: opaque */
    /* seen from above it is slightly clear: what is under it shows through, less the deeper it is */
    float r = (float)h->t * (1.0f / ONE) + 1.0f / 256;
    int see = maxd - (int)(r * ONE);
    hit_t g;
    VISCTX(2);
    march(ox + dx * r, oy + dy * r, oz + dz * r, dx, dy, dz, see < WSEE * ONE ? see : WSEE * ONE, WATER, true, &g);
    VISCTX(0);
    int wl = (s->wu - s->wd) / 8;   /* dry land's clearer, wet land's murkier */
    int wa = g.b == AIR ? 32 : 20 + wl + (g.t * 3 >> FX);    /* 20/32 water at the surface, solid ~4 blocks down */
    if (wa >= 32) return;
    samp_t b;
    g.wh = 16; g.flow = 0;
    shade_call(&g, ox + dx * r, oy + dy * r, oz + dz * r, dx, dy, dz, map, &b);
    b.t += (int)(r * ONE);
    fog_now = cam.fogc; tint_now = tint_of[b.fire]; hemi_now = 0;
    s->under = color(b.b, b.po, b.face, b.k, b.tg, b.u, b.v, b.t);
    s->wa = wa;
}

static inline __attribute__((always_inline)) void sample(float ox, float oy, float oz, float dx, float dy, float dz, int maxd, bool map, samp_t *s)
{
    hit_t h;
    VISCTX(1);
    march(ox, oy, oz, dx, dy, dz, maxd, cam.skip, true, &h);
    if (h.b == AIR) VISHOOK(2, 0, 0, 0, 0, AIR);
    VISCTX(0);
    h.wh = 16; h.flow = 0;
    if (h.b == WATER && wflow_seen) low_water(ox, oy, oz, dx, dy, dz, maxd, &h);
    if (h.b == AIR) { s->key = 0; s->t = map ? TCAP : h.t; s->wa = 32; return; }
    shade_call(&h, ox, oy, oz, dx, dy, dz, map, s);
    if (h.b == WATER) {
        CAPX(int sun0 = cap_sun;)
        sample_water(&h, ox, oy, oz, dx, dy, dz, maxd, map, s);
        CAPX(cap_sun = sun0;)                                /* (the water's own face, not what shows through it) */
    }
}

/* The aimed block's outline: near black on a bright pixel, pale on a dark one
 * (night, caves), so it shows wherever the block is. */
static inline uint16_t outline_of(uint16_t c)
{
    int lum = (c >> 11) * 8 * 77 + ((c >> 5) & 63) * 4 * 150 + (c & 31) * 8 * 29;   /* 0..255 << 8 */
    return lum > 110 << 8 ? scale565(c, 4) : blend565(c, RGB565(255, 255, 255), 20);
}

/* Ground laid by the world, not by the block: snow's texel is picked from its 8x8 by a hash of where it is in the world,
   so a snowfield is one surface with no 1x1 grid in it. The grown blocks (render_int.h) read their 16x16 tile at the
   world's place, in 16ths of a block: a cliff's beds and a beach's ripples run on across blocks, and an edge shows only
   where the shape turns (light, ambient occlusion). */
static const uint8_t wtex[NBLOCK] = {[SNOW] = 2};

static inline uint16_t avg565(uint16_t a, uint16_t b) { return (uint16_t)((((a ^ b) & 0xF7DEu) >> 1) + (a & b)); }

static inline __attribute__((always_inline)) uint16_t color(int b, int po, int face, int k, int tg, int u, int v, int t)
{
    int tu = (u >> FX) & 7, tv = (v >> FX) & 7, cu = tu, cv = tv;   /* c: the block's own texel (its cracks) */
    int m = grown[b][face], pt = po >> 12 & 3, ap = po >> 14 & 1;    /* pt: the land's own layout (grass, leaves); ap: a ripe apple's texel */
    po &= 4095;
    const uint8_t *tx;
    bool mip = false;
    int mstep = 8;                                     /* (a 2x2 of texels: the row's stride) */
    if (m) {
        int U = (u >> (FX - 1)) + cam.tu0[face] * 2, V = (v >> (FX - 1)) + cam.tv0[face] * 2;
        if (ap) ap = apple_px(U, V);
        if (m == G_BARKS) { int s = U; U = V; V = s; }
        if (m <= G_BEDS || m >= G_SIDE) {                  /* each patch from its own place in the tile */
            uint32_t h = (uint32_t)((U >> 3) + pt * 977) * 0x9E3779B1u ^ (uint32_t)(m == G_FREE || m == G_UNDER ? V >> 3 : V >> 4) * 0x85EBCA77u;
            h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
            U += (int)h;
            if (m == G_FREE) V += (int)(h >> 4);
            else if (m == G_BEDS) V += (V >> 4) * 11;     /* each block's height its own beds */
            else if (m == G_UNDER) V = (V & 7) + (int)(h >> 4);
        } else if (m != G_RING) V += (U >> 4) * 5 + (V >> 4) * 11;   /* bark: each block's another stretch of the same fissures */
        mip = LK_MIP_T > 0 && t > LK_MIP_T * ONE;
        tx = &tex[grown_tile(b, m)][0][0][0] + ((V & (mip ? 14 : 15)) << 4) + (U & (mip ? 14 : 15));
        mstep = 16;
    } else {
        if (wtex[b]) {
            uint32_t h = (uint32_t)((u >> FX) + cam.tu0[face]) * 0x9E3779B1u ^ (uint32_t)((v >> FX) + cam.tv0[face]) * 0x85EBCA77u;
            h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
            tu = (int)(h & 7); tv = (int)(h >> 3 & 7);
        }
        mip = LK_MIP_T > 0 && t > LK_MIP_T * ONE;
        if (mip) { tu &= 6; tv &= 6; }
        tx = &tex[b - 1][face][tv][tu];
        ap = 0;
    }
    if (ap && k < 32) k += (32 - k) / 3;              /* an apple's skin shines: its red still red in a crown's shade */
    uint16_t c;
    const int cr = CORE;                               /* (the core asked once: on the board each CORE is a call and a read of the chip, and tint_now, hemi_now and fog_now are three to five of them a colour) */
    const uint16_t *const tnow = tint_nows[cr];
    const uint16_t hnow = hemi_nows[cr];
    if (ap) c = (const uint16_t[]){0, RGB565(214, 40, 32), RGB565(255, 170, 140), RGB565(90, 60, 30)}[ap];
    else if (mip) c = avg565(tex_pal[po + tx[0]], tex_pal[po + tx[mstep + 1]]);   /* (two taps on the diagonal) */
    else c = tex_pal[po + *tx];   /* a ripe apple: red, its shine, its stalk */
    bool line = false;
    if (tg) {
        int fu = (u >> (FX - 2)) & 31, fv = (v >> (FX - 2)) & 31;   /* 1/32 of a block */
        line = tg > 1 ? tg == 3 : fu == 0 || fu == 31 || fv == 0 || fv == 31;   /* outline: 1/32 wide (a wild plant's: shade's) */
        if (!line && crack_stage && crackm[cv][cu] <= crack_stage) c = scale565(c, 19);
    }
    if (k < 32) { c = (uint16_t)(scale565(c, k) + tnow[k]); if (hnow) c = (uint16_t)(c + scale565(hnow, 32 - k)); }   /* (the hemisphere's share is the dark's: more where less of the light is left) */
    if (m && face != 1 && tnow == moon_add) c = (uint16_t)(c + GROWN_COOL(k));   /* a grown block's shaded face leans blue (its tile is the top's) */
    if (t > cam.fog_t0) {
        c = blend565(c, fog_nows[cr], fog_ease((int)((float)t * cam.fog_mul - cam.fog_sub)));
    }
    if (line) c = outline_of(c);
    return c;
}

static LK_HOT __attribute__((noinline)) uint16_t color_at(const samp_t *c, int po, int u, int v, int t)   /* (color() once, not at each of the mixture's four reads) */
{
    return color(c->b, po, c->face, c->k, c->tg, u, v, t);
}

static __attribute__((noinline)) uint16_t mirror_mix(uint16_t col, const samp_t *c, int u, int v, int t)   /* the water's mirror: out of the hot loop */
{
        int rf = c->under;
        if (rf & 255) {
            int sj = rf >> 8, wb = (rf & 31);
            if (sj >= RH) sj = RH - 1;
            int jst = ((u >> (FX - 1)) * 7 + (v >> (FX - 1)) * 13) & 15;   /* the corner shade's own dither: the mirror's strength wobbles by the texel, so a flat blend does not wash the sea's ripple out */
            wb = wb * (28 + (jst & 7)) >> 5;
            if (t > cam.fog_t0) wb = wb * (32 - fog_ease((int)((float)t * cam.fog_mul - cam.fog_sub))) >> 5;   /* the reflect is the sky's own, no deeper than the sample: the fog covers it as the fog covers the sample */
            if (wb > 32) wb = 32;
            if (wb > 0) {
                col = blend565(col, sky_row[sj], wb);
                int gw = (rf >> 5 & 7) << 2;               /* the sun's own streak: the cone's heart goes most of the way to the glare's colour */
                if (gw) col = blend565(col, cam.sunc, gw * (4 + (jst & 3)) >> 2 > 32 ? 32 : gw * (4 + (jst & 3)) >> 2);   /* (and a dither by the texel, like a wave face) */
            }
        }
    return col;
}

static inline void tint_setup(const samp_t *c)           /* what color() reads besides the pixel: set by the sample's light and cover, the same for every pixel of a patch that shares it */
{
    const int cr = CORE;                                   /* (once: on the board each CORE is a call, three here)  */
    uint16_t fg = c->cov >= 32 ? cam.fogc : blend565(cam.fogu, cam.fogc, c->cov);
    int fx = c->wa < 32 ? 0 : c->under >> 8;               /* the top byte the sample's shade left: the ray's nearness to the sun (a water sample's scatter is the water's) */
    if (fx >= 220 && cam.fogs != cam.fogc) {               /* the fog leans gold toward the sun (iq's in-scatter, cast to one byte: 220 is 30 degrees around it) */
        int am = (fx - 200) * 2 / 3;
        fg = blend565(fg, cam.fogs, am > 24 ? 24 : am);
    }
    fog_nows[cr] = fg;
    tint_nows[cr] = tint_of[c->fire];
    hemi_nows[cr] = c->fire == 0 && c->face < 4 ? cam.hemi[c->face] : 0;
}

static inline LK_HOT uint16_t tinted_body(const samp_t *c, int u, int v, int t)   /* (after tint_setup of c, or of a sample with the same cover, fire and face) */
{
    uint16_t col = color_at(c, c->po, u, v, t);
    if (c->b == WATER && c->face == 1 && c->wa >= 32 && cam.skip == AIR) col = mirror_mix(col, c, u, v, t);
    if (!(c->wd | c->wk | c->wu)) return col;
    int lr = c->b == WATER ? 8 : look_row[c->b] - 1;
    int a = c->wd, b = c->wk, w = c->wu, left = 32;      /* a mixture: each step takes its share of what is left (a ripe apple in each) */
    if (a) { col = blend565(col, color_at(c, look_po[lr][LOOK_DRY] | (lr < 2 ? LOOK_DRY << 12 : 0) | (c->po & 1 << 14), u, v, t), a); left -= a; }
    if (b && left > 0) { col = blend565(col, color_at(c, look_po[lr][LOOK_COLD] | (lr < 2 ? LOOK_COLD << 12 : 0) | (c->po & 1 << 14), u, v, t), b * 32 / left); left -= b; }
    if (w && left > 0) col = blend565(col, color_at(c, look_po[lr][LOOK_LUSH] | (lr < 2 ? LOOK_LUSH << 12 : 0) | (c->po & 1 << 14), u, v, t), w * 32 / left);
    return col;
}

static inline LK_HOT uint16_t tinted(const samp_t *c, int u, int v, int t) { tint_setup(c); return tinted_body(c, u, v, t); }

static inline __attribute__((always_inline)) uint16_t color_of(const samp_t *s)   /* (a sky sample: sky_row[j], the caller's) */
{
    uint16_t c = tinted(s, s->u, s->v, s->t);
    return s->wa < 32 ? blend565(s->under, c, s->wa) : c;
}

/* The map view's ray from point (b, a) of the picture's plane: from where it enters the box to where it leaves. */
static void map_trace(float b, float a, samp_t *s)
{
    float o[3] = {cam.ex + cam.rx * b + cam.ux * a, cam.ey + cam.uy * a, cam.ez + cam.rz * b + cam.uz * a};
    float d[3] = {cam.fx, cam.fy, cam.fz}, tn = 0, tf = 1e30f;
    for (int k = 0; k < 3; k++) {
        if (d[k] == 0) { if (o[k] < cam.lo[k] || o[k] >= cam.hi[k]) tf = -1; continue; }
        float t0 = (cam.lo[k] - o[k]) * cam.inv[k], t1 = (cam.hi[k] - o[k]) * cam.inv[k];
        if (t0 > t1) { float tmp = t0; t0 = t1; t1 = tmp; }
        if (t0 > tn) tn = t0;
        if (t1 < tf) tf = t1;
    }
    if (tn >= tf) { s->key = 0; s->t = TCAP; s->wa = 32; return; }
    tn -= 1.0f / 1024;                                     /* just outside: the march tests the cells it steps into */
    sample(o[0] + d[0] * tn, o[1] + d[1] * tn, o[2] + d[2] * tn, d[0], d[1], d[2], (int)((tf - tn) * ONE), true, s);
    if (s->key) s->t += (int)(tn * ONE);                   /* depth from the plane, as the sprites' */
}


#ifdef LK_STATS
static inline bool st_eq(const samp_t *a, const samp_t *b) { return a->key == b->key && (a->key ? a->b != WATER && !(bflag[a->b] & F_CROSS) : (a->t >= TCAP) == (b->t >= TCAP)); }
/* Why four corners are not one flat patch: 0 keys differ only in light bits (level, shadow, cloud shadow, torch), 1 only in light and look bits,
   2 same block but another face or plane (a depth edge), 3 another block, 4 a leaf among the differing (a see-through leaf wall), 5 a miss
   (sky/fog) against a miss or hit, 6 water, 7 a plant, 8 too far for a coarse fill, 9 a ray that ran out. Same order as S4_*, T2_*. */
static int st_why(const samp_t *A, const samp_t *B, const samp_t *C, const samp_t *D)
{
    const samp_t *q[4] = {A, B, C, D};
    unsigned d = 0;
    bool leaf = false, hit = false, miss = false, water = false, cross = false;
    for (int c = 0; c < 4; c++) {
        d |= (unsigned)(A->key ^ q[c]->key);
        if (q[c]->key) { hit = true; if (q[c]->b == LEAVES) leaf = true; if (q[c]->b == WATER) water = true; if (bflag[q[c]->b] & F_CROSS) cross = true; } else miss = true;
    }
    if (d) {
        if (leaf) return 4;
        if (miss && hit) return 5;
        if (!(d & ~(7u << 8 | 1u << 27 | 1u << 30 | 1u << 31))) return 0;
        if (!(d & ~(7u << 8 | 1u << 27 | 1u << 30 | 1u << 31 | 3u << 28))) return 1;
        bool sb = true;
        for (int c = 1; c < 4; c++) sb &= q[c]->b == A->b;
        return sb ? 2 : 3;
    }
    if (!hit) return 5;
    if (water) return 6;
    if (cross) return 7;
    for (int c = 0; c < 4; c++) if (q[c]->t >= TCAP) return 9;
    return 8;
}
#define ST_WHY(base, A, B, C, D) (st_n[CORE][ST_##base##_LIGHT + st_why(A, B, C, D)]++)
#else
#define ST_WHY(base, A, B, C, D) ((void)0)
#endif


#ifdef LK_PROBE
uint32_t render_far_calls, render_far_steps, render_far_hits;
int32_t render_pr_t[RW * RH];                       /* (test only, one per ray of the last frame: where it ended, in blocks * ONE) and what it was: */
uint8_t render_pr_k[RW * RH];                       /* 0 not traced, 1 ground, 2 sky from a ray that rises or is level, 3 sky from a ray that falls, 5 fog (a dark roofed end, a cave), 4 sky from a ray that falls so steeply it is under the lowest ground before the fog is whole (a hard edge: the made world's end with ground beyond it) */
/* (test only: rays that went on into the far view, the cells they stepped, the ones that ended on ground) */
#endif
#if LK_FAR
/* The far view: a ray that left the real blocks without a hit goes on over the height grid (world.c far_g, one column per FAR_S x FAR_S blocks):
   stepped cell by cell (a DDA on the ground plan), it ends on the first column it is under the top of, and the sample is that column's flat
   colour: a top (or a side facing the ray) of grass, sand, snow, dirt or water, lit by the sky as an open top is, and in the same fog as the near
   ground (the fog is whole at FAR_FOG). Most far rays are the sky: a ray that does not fall and is over the highest ground ends at once. */
#ifdef LK_PROBE
#define FARP(x) (x)
#else
#define FARP(x) ((void)0)
#endif
#if LK_GOV
#define FAR_COST_ADD(n, hit) (gov_wf[CORE] += GOV_W_FAR + GOV_W_FAR_CELL * (n) + GOV_W_FAR_HIT * (hit))   /* (the cost model: a ray, the cells it walked, a ground hit's colour) */
#else
#define FAR_COST_ADD(n, hit) ((void)0)
#endif
static const uint8_t far_blk[6] = {GRASS, SAND, SNOW, GRASS, GRASS, GRASS};
#define FH(v) (float)((v) + 20)
static const float far_hf[32] = {0, SEA + 0.9f, FH(2), FH(3), FH(4), FH(5), FH(6), FH(7), FH(8), FH(9), FH(10), FH(11), FH(12), FH(13), FH(14), FH(15), FH(16), FH(17), FH(18), FH(19), FH(20), FH(21), FH(22), FH(23), FH(24), FH(25), FH(26), FH(27), FH(28), FH(29), FH(30), FH(31)};   /* (the top of a cell's column by its byte's height: no int to float and no test in the loop) */
static inline bool under_rock(int x, int z, int y)     /* any solid block (not a tree) over the cell: the ray is in a cave under the ground, whatever grows on top */
{
    for (int c = y + 1, g = colh_at(x, z); c < g; c++) {
        int b = get(x, c, z) & BM;
        if ((bflag[b] & F_OPAQUE) && b != LEAVES && b != LOG && b != LOG_X && b != LOG_Z) return true;
    }
    return false;
}
static __attribute__((noinline)) LK_HOT bool far_trace(float ox, float oy, float oz, float dx, float dy, float dz, samp_t *s)
{
    const float t0 = (float)LK_MAX_DIST - 0.02f, top = (float)far_top;
    float y0 = oy + dy * t0, tin = t0;
    if (dy >= 0 ? y0 >= top : false) { FAR_COST_ADD(0, 0); return false; }
    bool ucave = false;                                             /* (probe: the ray starts under rock) */
    {   /* a ray that ran out of distance in the made window's air under rock is in a cave, not looking out over the land: the dark, never the far ground's sunlit flat colour (a pale lit shape in a cave's far dark that is pitch dark when walked to; this view is on in a cave with a shaft or a ravine in reach, mood.cave under 16) */
        const int fx = ffloor(ox + dx * t0), fy = ffloor(y0), fz = ffloor(oz + dz * t0);
        if (in_window(fx, fz) && (unsigned)fy < WH && under_rock(fx, fz, fy)) {
#ifdef LK_PROBE
            if (render_cave_old) ucave = true; else
#endif
            { FAR_COST_ADD(0, 0); s->t = TCAP - 1 - day_w(fx, fy, fz); return false; }
        }
    }
    if (y0 > top) tin = t0 + (y0 - top) / -dy;                      /* (falling, over the highest ground: on to where it meets it) */
    float x = ox + dx * tin, z = oz + dz * tin;
    int cx = ffloor(x * (1.0f / FAR_S)), cz = ffloor(z * (1.0f / FAR_S));
    int sx = dx < 0 ? -1 : 1, sz = dz < 0 ? -1 : 1;
    float idx = dx != 0 ? 1.0f / dx : 1e30f, idz = dz != 0 ? 1.0f / dz : 1e30f;
    float tnx = ((float)((cx + (sx > 0)) * FAR_S) - ox) * idx, tnz = ((float)((cz + (sz > 0)) * FAR_S) - oz) * idz;
    float tdx = (float)FAR_S * (idx < 0 ? -idx : idx), tdz = (float)FAR_S * (idz < 0 ? -idz : idz);
    int ax = cx - far_cx0, az = cz - far_cz0;                       /* the cell in the ring: 0..FAR_C - 1; its slot's column and row (a step wraps them) */
    int mx = far_slot(cx, 0), mz = far_slot(0, cz);
    int face = 1, g, gp = 0;                                        /* (gp: the byte of the cell the ray came from) */
    float yin = oy + dy * tin;
    const bool down = dy < 0;
    uint32_t nsteps = 0;
    (void)nsteps;
    FARP(render_far_calls++);
    for (;;) {
        FARP(render_far_steps++);
        CAPX(cap_far_steps++;)
        nsteps++;
        if ((unsigned)ax >= FAR_C || (unsigned)az >= FAR_C) { FAR_COST_ADD(nsteps, 0); return false; }
        const bool xs = tnx < tnz;
        const float tout = xs ? tnx : tnz;
        const float yout = oy + dy * tout;
        if ((g = far_g[mz + mx]) != 0) {
            const float H = far_hf[g >> 3];
            if ((down ? yout : yin) <= H) {                        /* under the top somewhere in the cell */
                if (yin <= H) break;                                /* in at the side (or at the start) */
                tin += (yin - H) / -dy; face = 1; break;            /* down onto the top */
            }
        }
        if (!down && yout > top) { FAR_COST_ADD(nsteps, 0); return false; }  /* rising out over the ground */
        yin = yout; tin = tout; gp = g;
        if (xs) { ax += sx; mx += sx; mx = mx < 0 ? mx + FAR_C : mx >= FAR_C ? mx - FAR_C : mx; tnx += tdx; face = 0; }
        else    { az += sz; mz += sz * FAR_C; mz = mz < 0 ? mz + FAR_C * FAR_C : mz >= FAR_C * FAR_C ? mz - FAR_C * FAR_C : mz; tnz += tdz; face = 3; }
    }
    FARP(render_far_hits++);
    (void)ucave;
#ifdef LK_PROBE
    if (ucave) render_far_cave_lit++;
#endif
    FAR_COST_ADD(nsteps, 1);
    int kind = g & 7, water = g >> 3 == 1, tb = water ? WATER : far_blk[kind];     /* (a side is the top's own kind, darker: a hill seen from far is one colour, not its dirt's steps) */
    if (water) face = 1;
    int lv = kind == FAR_DRY ? LOOK_DRY : kind == FAR_COLD ? LOOK_COLD : kind == FAR_LUSH ? LOOK_LUSH : 0;
    bool rock = false;
#if LK_FAR_RICH
    if (!water && tb != SNOW && tin < (float)(FAR_FOG - 10)) {   /* (the last 10 blocks are all haze: no relief to show) */
        const int h0 = (g >> 3) + 20;
        int step = 0;
        if (face != 1) { if (gp && (gp >> 3) >= 2) { step = h0 - ((gp >> 3) + 20); if (step < 0) step = -step; } else if (gp == 0) step = 0; }
        else {                                                      /* a top: the steepest way down to a neighbour, over a ring that wraps */
            const int mxl = mx == 0 ? FAR_C - 1 : mx - 1, mxr = mx == FAR_C - 1 ? 0 : mx + 1, mzb = mz, mzu = mzb == 0 ? FAR_C * FAR_C - FAR_C : mzb - FAR_C, mzd = mzb == FAR_C * FAR_C - FAR_C ? 0 : mzb + FAR_C;
            const int nb[4] = {far_g[mzb + mxl], far_g[mzb + mxr], far_g[mzu + mx], far_g[mzd + mx]};
            int up = 0, dn = 0;                                      /* (a slope has a way up and a way down; the edge of a flat top has only a way down: still grass) */
            for (int i = 0; i < 4; i++) if (nb[i] >> 3 >= 2) { int d = h0 - ((nb[i] >> 3) + 20); if (d < 0) { if (-d > up) up = -d; } else if (d > dn) dn = d; if (up >= FAR_ROCK && dn >= FAR_ROCK) break; }
            step = up < dn ? up : dn;
        }
        rock = step >= FAR_ROCK;
        if (rock) { tb = tb == SAND ? SANDSTONE : STONE; lv = 0; }
        else if (face == 1 && (kind == FAR_LUSH || kind == FAR_GRASS)) {   /* a tree's crown: a round of 2 blocks across at a place of the cell's own, in 1 cell of 2 (lush) or 1 of 4 */
            const int wx = far_cx0 + ax, wz = far_cz0 + az;
            uint32_t h = (uint32_t)wx * 0x9E3779B1u ^ (uint32_t)wz * 0x85EBCA77u; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 13;
            if ((h & (kind == FAR_LUSH ? 1u : 3u)) == 0) {
                const float qx = ox + dx * tin - (float)(wx * FAR_S) - (1.0f + (float)(h >> 8 & 3) * (2.0f / 3.0f)), qz = oz + dz * tin - (float)(wz * FAR_S) - (1.0f + (float)(h >> 12 & 3) * (2.0f / 3.0f));
                if (qx * qx + qz * qz < 1.0f) tb = LEAVES;
            }
        }
    }
#endif
    int lvl = sky_S > 7 ? 7 : sky_S, row = look_row[tb] - 1;
    if (tb == WATER || tb == SAND || tb == SNOW) lv = 0;
    s->b = tb; s->face = face; s->k = lk[lvl];
    if (wet_k < 256 && lvl >= sky_S && !water) s->k = s->k * wet_k >> 8;
    if (face != 1) s->k = s->k * 7 >> 3;
    if (rock) s->k = s->k * 3 >> 2;                                 /* (a cliff and a steep slope: darker than the ground it stands on, so a hill has relief) */
    s->tg = 0; s->t = (int)(tin * (float)ONE); s->wa = 32; s->wd = s->wk = s->wu = 0; s->cov = 32;
    s->u = s->v = 4 << FX;                                          /* (one texel for the whole class: the picture is flat) */
    s->under = 0;
    if (sun_on && !water) {
        float fd = dx * sun_L[0] + dy * sun_L[1] + dz * sun_L[2];
        if (fd > 0.f) s->under = (uint16_t)((int)(fd * 255.f) << 8);
    }
    s->po = row < 0 ? tex_off[tb - 1] : (uint16_t)(look_po[row][lv] | (row < 2 ? lv << 12 : 0));
    s->key = tb | face << 6 | lvl << 8 | (0xF000 | tb) << 12;
    s->key ^= lv << (tb == WATER ? 26 : 28);
    s->fire = lvl ? 0 : 2;
    if (sun_warm && !s->fire && face == 1 && sun_L[1] > 0.25f) s->fire = 3;
    return true;
}
#endif

#ifdef LK_DEV
static __attribute__((noinline)) void cap_emit(int i, int j, const samp_t *s, uint32_t steps)
{
    cap_ray_t r = {.i = i, .j = j, .path = 0, .t = s->t, .k = 0, .shadow = cap_sun, .steps = (int)steps, .far_steps = cap_far_steps, .marches = cap_marches, .raw = 0};
    if (s->key || cap_far) {                               /* a hit: the tile's colour at full light, no tint, no fog (t 0) */
        r.path = cap_far ? 2 : s->b == WATER ? 4 : 1;
        r.k = s->k;
        const uint16_t *t0 = tint_now; const uint16_t h0 = hemi_now;
        tint_now = dark_add; hemi_now = 0;
        r.raw = color(s->b, s->po, s->face, 32, 0, s->u, s->v, 0);
        tint_now = t0; hemi_now = h0;
    }
    render_cap_ray(&r);
}
#endif

static inline __attribute__((always_inline)) void trace_ab(int i, int j, float a, float b, bool map, bool fine, samp_t *s)
{
    ST(RAYS);
    if (map) { map_trace(b, a, s); return; }
#ifdef LK_STATS
    uint32_t st0 = g_gfx.steps;
#endif
    float rdx = cam.fx + cam.rx * b + cam.ux * a, rdy = cam.fy + cam.uy * a, rdz = cam.fz + cam.rz * b + cam.uz * a;
    CAPX(const uint32_t cap_s0 = g_gfx.steps; cap_sun = 0; cap_marches = 0; cap_far_steps = 0; cap_far = false;)
    sample(cam.ex, cam.ey, cam.ez, rdx, rdy, rdz, LK_MAX_DIST * ONE, false, s);
    bool went_far = false;
#if LK_FAR
    if (cam.far && !s->key && s->t >= TCAP) {              /* (a sky miss: on over the far ground; its own count in the cost model) */
        if (rdy >= 0.0f && cam.ey + rdy * ((float)LK_MAX_DIST - 0.02f) >= (float)far_top) FAR_COST_ADD(0, 0);   /* (rising, and over the highest ground at the window's edge: the sky, without the call; half of a frame's far rays) */
        else {
#ifdef LK_DEV
            cap_far =
#endif
            far_trace(cam.ex, cam.ey, cam.ez, rdx, rdy, rdz, s);
        }
        went_far = true;
    }
    (void)went_far;
#endif
#ifdef LK_DEV
    if (render_cap_ray && !fine) cap_emit(i, j, s, g_gfx.steps - cap_s0);
#endif
#ifdef LK_PROBE
    if (!map && !fine && (unsigned)i < RW && (unsigned)j < RH) {
        float hl = sqrtf(rdx * rdx + rdz * rdz);
        bool steep = false;                                /* (the ray is under the grid's ground at 85% of the fog's end, over the ring: ground it must have met) */
        if (rdy < 0 && hl > 1e-6f) {
            float D = 0.85f * ((float)LK_MAX_DIST + (float)(FFOG - LK_MAX_DIST) * (float)(16 - (mood.cave > 16 ? 16 : mood.cave)) * (1.0f / 16.0f));
            int cx = ffloor((cam.ex + rdx / hl * D) * (1.0f / FAR_S)), cz = ffloor((cam.ez + rdz / hl * D) * (1.0f / FAR_S));
            if ((unsigned)(cx - far_cx0) < FAR_C && (unsigned)(cz - far_cz0) < FAR_C && D > (float)LK_MAX_DIST) {
                int g = far_g[far_slot(cx, 0) + far_slot(0, cz)];
                float H = g >> 3 == 1 ? (float)SEA + 0.9f : (float)((g >> 3) + 20);
                steep = g != 0 && cam.ey + rdy / hl * D < H - 1.0f;
            } else steep = cam.ey + rdy / hl * D < 18.0f;
        }
        render_pr_k[j * RW + i] = s->key ? 1 : s->t < TCAP ? 5 : steep ? 4 : rdy < 0 ? 3 : 2; render_pr_t[j * RW + i] = s->key ? s->t : 0;
    }
#endif
#if LK_GOV
    if (!went_far) gov_w[CORE] += !s->key ? 0u : s->b == LEAVES ? GOV_W_LEAF : s->b == WATER ? GOV_W_WATER : GOV_W_SOLID;   /* (a sky or fog miss is nearly free) */
#endif
#ifdef LK_STATS
    STADD(STEPS, g_gfx.steps - st0);
    if (!s->key) ST(R_MISS); else if (s->b == LEAVES) ST(R_LEAF); else if (s->b == WATER) ST(R_WATER); else ST(R_SOLID);
#endif
}

static inline __attribute__((always_inline)) void trace(int i, int j, bool map, samp_t *s)
{
    float a = cam.tv * (1.0f - (2.0f * (float)j + 1.0f) * (1.0f / RH));
    float b = cam.th * ((2.0f * (float)i + 1.0f) * (1.0f / RW) - 1.0f);
    trace_ab(i, j, a, b, map, false, s);
}

#ifdef LK_SPLIT
static LK_HOT __attribute__((noinline)) void trace_n(int i, int j, samp_t *s) { trace(i, j, false, s); }
static __attribute__((noinline, cold)) void trace_m(int i, int j, samp_t *s) { trace(i, j, true, s); }
#define trace_raw(i, j, map, s) ((map) ? trace_m(i, j, s) : trace_n(i, j, s))
#else
#define trace_raw(i, j, map, s) trace(i, j, map, s)
#endif
#define trace_call trace_raw

int plot_ys0[NCORES], plot_ys1[NCORES];   /* the screen rows rows() may write (a strip's: no others exist) */
#define plot_y0 plot_ys0[CORE]
#define plot_y1 plot_ys1[CORE]

static LK_HOT void plot(uint16_t *fb, int i, int j, uint16_t col)
{
    uint16_t *p = fb + (VY + j * LK_SCALE) * SCREEN_W + VX + i * LK_SCALE;
#if LK_SCALE == 2
    const uint32_t two = (uint32_t)col * 0x10001u;           /* (a word a row: half the stores) */
    __builtin_memcpy(p, &two, 4); __builtin_memcpy(p + SCREEN_W, &two, 4);
#else
    for (int y = 0; y < LK_SCALE; y++)
        for (int x = 0; x < LK_SCALE; x++) p[y * SCREEN_W + x] = col;
#endif
}

/* plot for a grid row that sticks out of plot_y0..plot_y1 (a part that does not start or end on one). */
static LK_HOT void plot_part(uint16_t *fb, int i, int j, uint16_t col)
{
    int y0 = VY + j * LK_SCALE;
    uint16_t *p = fb + y0 * SCREEN_W + VX + i * LK_SCALE;
    for (int y = 0; y < LK_SCALE; y++)
        if (y0 + y >= plot_y0 && y0 + y < plot_y1)
            for (int x = 0; x < LK_SCALE; x++) p[y * SCREEN_W + x] = col;
}

#if LK_GOV || LK_OUTER_CHEAP
/* The four rays (i, j) to (i + 1, j + 1) in one colour (governor level 12): one copy of the code, not one for each of the four. */
static LK_HOT __attribute__((noinline)) void plot4(uint16_t *fb, int i, int j, uint16_t col, bool part)
{
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++) {
            if (part) plot_part(fb, i + x, j + y, col); else plot(fb, i + x, j + y, col);
        }
}
#endif

/* Vis v's texel at ray point (fi, fj), 0 if none. */
static LK_HOT int vis_at(const vis_t *v, float fi, float fj)
{
    if (fi < v->i0 || fi >= v->i1 || fj < v->j0 || fj >= v->j1) return 0;
    int tu = (int)((fi - v->i0) * v->su), tv = (int)((fj - v->j0) * v->sv);
    if (tu >= v->w || tv >= v->h) return 0;                 /* float edge */
    if (v->flip & 1) tu = v->w - 1 - tu;
    int n = tv * v->w + tu;
    return v->flip & VIS_NIB ? v->px[n >> 1] >> ((n & 1) << 2) & 15 : v->px[n];
}

/* The nearest mob covering ray (i, j) in front of the world, else col. */
static LK_HOT uint16_t mob_px(int i, int j, int t, uint16_t col, unsigned mask)
{
    float fi = (float)i + 0.5f, fj = (float)j + 0.5f;
    for (int k = 0; k < nvis; k++) {
        if (!(mask & (1u << k))) continue;
        const vis_t *v = &vis[k];
        if (v->t >= t) break;                                   /* sorted: the rest are farther */
        int idx = vis_at(v, fi, fj);
        if (idx) { CAPX(if (render_cap_sprite) render_cap_sprite(i, j);) return v->flip & VIS_HALF ? blend565(col, v->pal[idx], 20) : v->pal[idx]; }
        if ((v->flip & VIS_RIM) && (vis_at(v, fi - 1, fj) || vis_at(v, fi + 1, fj) || vis_at(v, fi, fj - 1) || vis_at(v, fi, fj + 1)))
            { CAPX(if (render_cap_sprite) render_cap_sprite(i, j);) return v->pal[7]; }
    }
    return col;
}

/* The red flash of a hit: the view's rim blends toward red, fading inward over E pixels. */
int fade_scale(int k)
{
    int s = k >= 30 ? 32 : k * 32 / 30;
    return s * s * (96 - 2 * s) >> 10;                     /* smooth-step: eases out of the light and into it */
}

/* The boat: a real hull in the world (floor, four walls, two oars), filled face by face over the finished view. It floats only on deep water with no land
   within 1.3 blocks, so nothing stands between its rider and it; seen from further off it is drawn only if its middle is in sight. */
typedef struct { float f0, f1, s0, s1, h0, h1; int8_t oar; uint8_t wood; } hull_t;   /* wood 1: darker */   /* a box: along, across, up from the water; oar: its side (-1, 1), 0 none */
static void boat_face(uint16_t *fb, int y0, int y1, const float p[4][3], int face, int k, const uint16_t *tint, int fog)   /* p[0] to p[1]: the grain */
{
    float c[4][3], q[8][2]; int n = 0;
    for (int i = 0; i < 4; i++) {
        float x = p[i][0] - cam.ex, y = p[i][1] - cam.ey, z = p[i][2] - cam.ez;
        c[i][0] = x * cam.rx + z * cam.rz; c[i][1] = x * cam.ux + y * cam.uy + z * cam.uz; c[i][2] = x * cam.fx + y * cam.fy + z * cam.fz;
    }
    for (int i = 0; i < 4; i++) {                              /* cut at the near plane: parts of the hull are beside and behind your eye */
        const float *u = c[i], *v = c[(i + 1) & 3];
        float cut[2][3]; int m = 0;
        if (u[2] >= 0.08f) memcpy(cut[m++], u, sizeof cut[0]);
        if ((u[2] >= 0.08f) != (v[2] >= 0.08f)) { float k = (0.08f - u[2]) / (v[2] - u[2]); for (int a = 0; a < 3; a++) cut[m][a] = u[a] + (v[a] - u[a]) * k; m++; }
        for (int j = 0; j < m; j++, n++) {
            q[n][0] = (float)VX + (cut[j][0] / cut[j][2] / cam.th + 1.0f) * (LK_VIEW_W * 0.5f);
            q[n][1] = (float)VY + (1.0f - cut[j][1] / cut[j][2] / cam.tv) * (LK_VIEW_H * 0.5f);
        }
    }
    if (n < 3) return;
    uint16_t lut[64];                                          /* the planks' own texels, lit and fogged as a block's */
    for (int i = 0; i < 64; i++) {
        uint16_t col = (uint16_t)(scale565(tex_pal[tex_off[PLANKS - 1] + tex[PLANKS - 1][face][i >> 3][i & 7]], k) + tint[k]);
        lut[i] = fog ? blend565(col, cam.fogc, fog) : col;
    }
    float e1[3], e2[3], N[3], A[3], B[3], len1 = 0, len2 = 0;    /* a ray meets the face at u = A.r / N.r along the grain, v = B.r / N.r across */
    for (int a = 0; a < 3; a++) { e1[a] = c[1][a] - c[0][a]; e2[a] = c[3][a] - c[0][a]; len1 += e1[a] * e1[a]; len2 += e2[a] * e2[a]; }
#define CROSS(o, a, b) (o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0])
    CROSS(N, e1, e2); CROSS(A, e2, c[0]); CROSS(B, c[0], e1);
#undef CROSS
    len1 = sqrtf(len1) * 8.0f; len2 = sqrtf(len2) * 8.0f;        /* 8 texels a block, as the world's */
    const float dsx = cam.th / (LK_VIEW_W * 0.5f);
    float lo = q[0][1], hi = q[0][1];
    for (int i = 1; i < n; i++) { if (q[i][1] < lo) lo = q[i][1]; if (q[i][1] > hi) hi = q[i][1]; }
    int ya = lo > (float)y0 ? (int)(lo + 0.5f) : y0, yb = hi < (float)y1 ? (int)(hi + 0.5f) : y1;
    for (int y = ya; y < yb; y++) {
        float yc = (float)y + 0.5f, xa = 1e9f, xb = -1e9f;
        for (int i = 0; i < n; i++) {
            const float *u = q[i], *v = q[(i + 1) % n];
            if ((u[1] <= yc) == (v[1] <= yc)) continue;
            float x = u[0] + (v[0] - u[0]) * (yc - u[1]) / (v[1] - u[1]);
            if (x < xa) xa = x;
            if (x > xb) xb = x;
        }
        if (xa < (float)VX) xa = (float)VX;
        if (xb > (float)(VX + LK_VIEW_W)) xb = (float)(VX + LK_VIEW_W);
        int x = (int)(xa + 0.5f), end = (int)(xb + 0.5f);
        float sx = ((float)x + 0.5f - (float)VX) * dsx - cam.th, sy = (1.0f - (yc - (float)VY) / (LK_VIEW_H * 0.5f)) * cam.tv;
        const float nr = N[1] * sy + N[2], ar = A[1] * sy + A[2], br = B[1] * sy + B[2], up = face == 1 ? 0.0f : 1.2f;   /* (a low wall takes in the plank's dark joint) */
        float den = N[0] * sx + nr, iz = den != 0 ? 1.0f / den : 0;
        int u = (int)((A[0] * sx + ar) * iz * len1 * 65536.0f), v = (int)(((B[0] * sx + br) * iz * len2 + up) * 65536.0f);
        uint16_t *out = fb + y * SCREEN_W;
        while (x < end) {                                      /* exact every 16 pixels, stepped between: a division a pixel was too slow on the board */
            int run = end - x > 16 ? 16 : end - x;
            sx += dsx * (float)run;
            den = N[0] * sx + nr; iz = den != 0 ? 1.0f / den : 0;
            const int u1 = (int)((A[0] * sx + ar) * iz * len1 * 65536.0f), v1 = (int)(((B[0] * sx + br) * iz * len2 + up) * 65536.0f);
            const int du = run == 16 ? (u1 - u) >> 4 : (u1 - u) / run, dv = run == 16 ? (v1 - v) >> 4 : (v1 - v) / run;
            for (; run; run--, x++, u += du, v += dv) out[x] = lut[(v >> 13 & 56) | (u >> 16 & 7)];
            u = u1; v = v1;
        }
    }
}

void view_boat(uint16_t *fb, int y0, int y1)
{
    if (!raft.on || cam.map) return;
    float dx = raft.x - cam.ex, dy = raft.y + 0.3f - cam.ey, dz = raft.z - cam.ez, d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d > (float)LK_MAX_DIST) return;
    for (float t = 2.0f; t < d - 1.5f; t += 0.7f) {
        int b = get(ffloor(cam.ex + dx / d * t), ffloor(cam.ey + dy / d * t), ffloor(cam.ez + dz / d * t));
        if (b != AIR && b != WATER && b != LEAVES && b != GLASS) return;
    }
    hull_t h[] = {
        {-0.90f, 1.90f, -0.55f, 0.55f, 0.02f, 0.10f, 0, 1},    /* floor */
        {-0.90f, 1.90f, -0.70f, -0.55f, 0.02f, 0.36f, 0, 0},   /* sides */
        {-0.90f, 1.90f, 0.55f, 0.70f, 0.02f, 0.36f, 0, 0},
        {1.90f, 2.04f, -0.70f, 0.70f, 0.02f, 0.38f, 0, 0},     /* bow, stern */
        {-1.07f, -0.90f, -0.70f, 0.70f, 0.02f, 0.46f, 0, 0},
        {0, 0, 0, 0, 0, 0, -1, 2}, {0, 0, 0, 0, 0, 0, 1, 2},   /* oars */
    };
    const float fx = cosf(raft.yaw), fz = sinf(raft.yaw), stroke = raft_stroke() * 0.8f;   /* a stroke in 8 blocks: about one a second at full speed */
    float ef = (cam.ex - raft.x) * fx + (cam.ez - raft.z) * fz, es = (cam.ez - raft.z) * fx - (cam.ex - raft.x) * fz;
    float eh = cam.ey - raft.y, key[7]; int order[7];
    for (int i = 0; i < 7; i++) {                              /* painted by key, highest first: floor, far end, far oar, sides (far one first), near oars, near end */
        if (i == 0) key[i] = 1e9f;
        else if (i <= 2) { float b = es - (h[i].s0 + h[i].s1) * 0.5f; key[i] = b * b; }
        else if (i <= 4) key[i] = (i == 3 ? ef > h[i].f0 : ef < h[i].f1) ? -2.0f : 1e8f;   /* an end is in front only seen from beyond it */
        else key[i] = es * (float)h[i].oar < -0.7f ? 1e7f : -1.0f;
        order[i] = i;
        for (int j = i; j > 0 && key[order[j]] > key[order[j - 1]]; j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    }
    int lv = light_at(ffloor(raft.x), ffloor(raft.y + 0.5f), ffloor(raft.z)), l = lk[lv]; if (lv > 0 && l < 18) l = 18;
    if (wet_k < 256 && lv >= sky_S) l = l * wet_k >> 8;
    const int fog = fog_of((int)(d * ONE));
    for (int oi = 0; oi < 7; oi++) {
        const hull_t *b = &h[order[oi]];
        float v[8][3];                                          /* corners: bit 0 f, bit 1 s, bit 2 h */
        for (int c = 0; c < 8; c++) {
            float f, s, up;
            if (b->oar) {                                      /* a shaft from the hand's place over the side to a blade at the water, swept and dipped with the stroke */
                f = 0; s = 0; up = 0;
            } else { f = c & 1 ? b->f1 : b->f0; s = c & 2 ? b->s1 : b->s0; up = c & 4 ? b->h1 : b->h0; }
            v[c][0] = raft.x + fx * f - fz * s; v[c][1] = raft.y + up; v[c][2] = raft.z + fz * f + fx * s;
        }
        for (int part = 0; part < (b->oar ? 2 : 1); part++) {
            if (b->oar) {
                const float side = (float)b->oar, sw = sinf(stroke), dip = cosf(stroke);
                const float a[3] = {1.05f - 0.22f * sw, side * 0.40f, 0.60f}, e[3] = {1.90f + 0.55f * sw, side * 1.30f, 0.08f + 0.20f * (dip > 0 ? dip : 0)};
                float m[3]; for (int k = 0; k < 3; k++) m[k] = a[k] + (e[k] - a[k]) * 0.72f;
                const float *from = part ? m : a, *to = part ? e : m, wf = part ? 0.16f : 0.045f, wh = part ? 0.03f : 0.045f;
                for (int c = 0; c < 8; c++) {
                    const float *p = c & 2 ? to : from;
                    float f = p[0] + (c & 1 ? wf : -wf), s = p[1], up = p[2] + (c & 4 ? wh : -wh);
                    v[c][0] = raft.x + fx * f - fz * s; v[c][1] = raft.y + up; v[c][2] = raft.z + fz * f + fx * s;
                }
            }
            static const uint8_t face[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
            static const uint8_t tone[6] = {10, 32, 28, 28, 24, 24};   /* under, top (as the ground), the two sides (as a far side: 7/8), the two ends */
            const bool sees[6] = {b->oar ? false : eh < b->h0, b->oar ? true : eh > b->h1, b->oar ? true : es < b->s0, b->oar ? true : es > b->s1, b->oar ? true : ef < b->f0, b->oar ? true : ef > b->f1};
            for (int k = 0; k < 6; k++) {
                if (!sees[k]) continue;
                float p[4][3]; for (int i = 0; i < 4; i++) memcpy(p[i], v[face[k][i]], sizeof p[0]);
                const int kk = l * (b->oar ? (k == 1 ? 32 : 30) : tone[k]) / 32 * (b->wood == 1 ? 3 : 4) / 4;   /* the floor: darker wood; an oar is thin, lit all round */
                const uint16_t *tint = lv <= 0 ? dark_add : sun_warm && k == 1 && sun_L[1] > 0.25f ? sun_add : moon_add;
                boat_face(fb, y0, y1, p, k <= 1 ? 1 : k <= 3 ? 0 : 3, kk, tint, fog);
            }
        }
    }
}

void view_fade(uint16_t *fb, int y0, int y1, int k)
{
    int s = fade_scale(k);
    for (int y = y0; y < y1; y++) {
        uint16_t *row = fb + y * SCREEN_W + VX;
        for (int x = 0; x < LK_VIEW_W; x++) row[x] = s ? scale565(row[x], s) : 0;
    }
}

void view_hurt(uint16_t *fb, int y0, int y1, int k)
{
    enum { E = 28 };
    const uint16_t red = RGB565(200, 0, 0);
    for (int y = y0; y < y1; y++) {
        int dy = y - VY < VY + LK_VIEW_H - 1 - y ? y - VY : VY + LK_VIEW_H - 1 - y;
        uint16_t *row = fb + y * SCREEN_W + VX;
        for (int x = 0; x < LK_VIEW_W; x++) {
            int d = x < LK_VIEW_W - 1 - x ? x : LK_VIEW_W - 1 - x;
            if (dy < d) d = dy;
            if (d >= E) { if (x < LK_VIEW_W - E) x = LK_VIEW_W - E - 1; continue; }   /* skip the middle */
            row[x] = blend565(row[x], red, k * (E - d) * (E - d) / (E * E));
        }
    }
}

/* ---------- pings: the sign of a sound that says "act" (PLAN 19 step 10) ----------
 * A growl, a night bark, a bird's scold, the rush of water breaking through: each also puts a mark where it came from
 * for about a second (PING_LIFE frames), sound on or off. Where it is in the view, a ring opens round it; where it is
 * not (behind you, to a side) the edge of the screen toward it glows and the ring sits on the guide marker's free box
 * (marker.c). All inside the view's rectangle, drawn after the picture: no new dirty rect (the view's signature
 * carries ping_sig, so the view is redrawn each frame a ping lives). */
#define PING_N    4
#define PING_LIFE 36
static struct { float x, y, z; uint8_t kind, life; } ping[PING_N];
#ifdef LK_DEV
bool ping_off;                                              /* tests: the picture without them */
#endif

void ping_at(int kind, float x, float y, float z)
{
    float dx = x - P.x, dy = y - (P.y + 1.0f), dz = z - P.z;
    if (dx * dx + dy * dy + dz * dz >= 256.0f) return;      /* as far as its sound is heard (16 blocks) */
    int k = 0;
    for (int i = 0; i < PING_N; i++) { if (!ping[i].life) { k = i; break; } if (ping[i].life < ping[k].life) k = i; }
    ping[k].x = x; ping[k].y = y; ping[k].z = z; ping[k].kind = (uint8_t)kind; ping[k].life = PING_LIFE;
}
void ping_tick(void) { for (int i = 0; i < PING_N; i++) if (ping[i].life) ping[i].life--; }
void ping_clear(void) { memset(ping, 0, sizeof ping); }
int ping_kinds(void) { int b = 0; for (int i = 0; i < PING_N; i++) if (ping[i].life) b |= 1 << ping[i].kind; return b; }
int ping_live(void) { int n = 0; for (int i = 0; i < PING_N; i++) n += ping[i].life != 0; return n; }
uint32_t ping_sig(void)
{
    uint32_t h = 0;
    for (int i = 0; i < PING_N; i++) if (ping[i].life) h = (h * 31u + ping[i].life) * 7u + ping[i].kind + 1u;
    return h;
}

/* The edge toward a ping glows: f is its strength 0..24 of 32; along the edge it tapers over SPAN from where the line to it meets it. */
static void ping_glow(uint16_t *fb, int y0, int y1, const marker_t *m, uint16_t cl, int f)
{
    enum { E = 26, SPAN = 44 };
    for (int y = y0; y < y1; y++) {
        uint16_t *row = fb + y * SCREEN_W + VX;
        int dy = y - m->y < 0 ? m->y - y : y - m->y, down = y - VY, up = VY + LK_VIEW_H - 1 - y;
        if ((m->edge & (MK_L | MK_R)) && dy < SPAN)
            for (int x = 0; x < E; x++) {
                int w = f * (E - x) * (E - x) / (E * E) * (SPAN - dy) / SPAN;
                if (!w) continue;
                if (m->edge & MK_L) row[x] = blend565(row[x], cl, w);
                if (m->edge & MK_R) row[LK_VIEW_W - 1 - x] = blend565(row[LK_VIEW_W - 1 - x], cl, w);
            }
        for (int s = 0; s < 2; s++) {
            int r = s ? up : down;
            if (!(m->edge & (s ? MK_D : MK_U)) || r >= E) continue;
            for (int x = m->x - SPAN + 1; x < m->x + SPAN; x++) {
                int dx = x < m->x ? m->x - x : x - m->x, w = f * (E - r) * (E - r) / (E * E) * (SPAN - dx) / SPAN;
                if (w && x >= 0 && x < LK_VIEW_W) row[x] = blend565(row[x], cl, w);
            }
        }
    }
}

void view_pings(uint16_t *fb, int y0, int y1)
{
    static const uint16_t col[NPING] = {RGB565(255, 64, 40), RGB565(255, 150, 50), RGB565(255, 230, 90), RGB565(70, 160, 255)};
#ifdef LK_DEV
    if (ping_off) return;
#endif
    eye_t e;
    mk_cam_t c;
    bool have = false;
    for (int i = 0; i < PING_N; i++) {
        if (!ping[i].life) continue;
        if (!have) { view_eye(&e); if (e.map) return; marker_cam(&c, fsin(e.yaw), fcos(e.yaw), fsin(e.pitch), fcos(e.pitch), e.th); have = true; }
        marker_t m;
        marker_place(&c, ping[i].x - e.x, ping[i].y - e.y, ping[i].z - e.z, &m);
        int life = ping[i].life;
        uint16_t cl = col[ping[i].kind];
        if (!m.in) ping_glow(fb, y0, y1, &m, cl, 4 + life * 20 / PING_LIFE);
        int r = 3 + (PING_LIFE - life) * 7 / PING_LIFE;                    /* a ring that opens, and a dot while it is young */
        for (int y = m.y - r < y0 ? y0 : m.y - r; y <= m.y + r && y < y1; y++) {
            uint16_t *row = fb + y * SCREEN_W;
            for (int x = m.x - r < VX ? VX : m.x - r; x <= m.x + r && x < VX + LK_VIEW_W; x++) {
                int dx = x - m.x, dy = y - m.y, q = dx * dx + dy * dy;
                bool ring = q <= r * r && q > (r - 1) * (r - 1) + 1, dot = life > PING_LIFE / 2 && q <= 2;
                if (ring || dot) row[x] = blend565(row[x], cl, ring ? 26 : 32);
            }
        }
    }
}

/* One colour per ray row, set up with the camera (sky_row is declared with the clouds above) */
static void sky_rows(void)
{
    if (cam.map || cam.skip == WATER) { for (int j = 0; j < RH; j++) sky_row[j] = cam.sky; return; }
    int r = (sky_col >> 11) * 255 / 31, g = ((sky_col >> 5) & 63) * 255 / 63, b = (sky_col & 31) * 255 / 31;
    int zr = r * 140 >> 8, zg = g * 180 >> 8, zb = b;
    int hr = r * 372 / 256 + 6, hg = g * 320 / 256 + 6, hb = b * 277 / 256 + 6;
    uint16_t zenith = RGB565(zr, zg, zb), horizon = RGB565(hr > 255 ? 255 : hr, hg > 255 ? 255 : hg, hb > 255 ? 255 : hb);
    int wet = climate_wet() >> 3 << 3;                     /* in steps, as sky_sig sees it */
    if (wet) {                                              /* a front over you: the sky clouds over, grey and lower */
        int l = (r + g + b) / 3 * 7 / 8 + 10;
        uint16_t grey = RGB565(l, l, l + 8 > 255 ? 255 : l + 8);
        zenith = blend565(zenith, grey, wet * 24 / 255); horizon = blend565(horizon, grey, wet * 20 / 255);
    }
    int fog = mood.cave ? 0 : climate_fog() >> 5 << 5;
    if (fog) {                                              /* a fog: the sky goes its white, lit as the sky is */
        int l = (r + g + b) / 3 + 40;
        l = l > 250 ? 250 : l;
        uint16_t mist = RGB565(l, l, l + 5);
        zenith = blend565(zenith, mist, fog * 22 / 256); horizon = blend565(horizon, mist, fog * 30 / 256);
    }
    {                                                       /* clouds: lit as the sky is (white by day, warm at sunset, dark grey at night) */
        int l = (r + g + b) / 3, lt = l * 5 / 4 + 50, dk = l * 3 / 4 + 6;
        cl_lit = blend565(RGB565(lt > 255 ? 255 : lt, lt > 255 ? 255 : lt, lt + 6 > 255 ? 255 : lt + 6), horizon, 6);
        cl_dark = RGB565(dk, dk, dk + 10 > 255 ? 255 : dk + 10);
    }
    cam.fogc = horizon; cam.fogu = RGB565(14, 16, 24);
    if (mood.cave) cam.fogc = blend565(cam.fogc, RGB565(14, 16, 24), mood.cave * 2);   /* a cave: distance is the dark */
    if (mood.tense) {                                       /* tension: nearer, colder */
        cam.fogc = blend565(cam.fogc, RGB565(20, 28, 70), mood.tense / 2);
        cam.fogu = blend565(cam.fogu, RGB565(20, 28, 70), mood.tense / 2);
    }
    for (int j = 0; j < RH; j++) {
        float a = cam.tv * (1.0f - (2.0f * (float)j + 1.0f) * (1.0f / RH));
        float n = 1.0f + a * a, q = n > 1.5f ? 1.25f : 1.0f;    /* 1/sqrt(n): Newton from a near guess */
        for (int k = 0; k < 3; k++) q = q * (1.5f - 0.5f * n * q * q);
        float sl = (cam.fy + cam.uy * a) * q - 0.05f;           /* the sine of the row's elevation, less a haze band (3 degrees): there the sky is the fog's colour, so the far land fades into it with no edge */
        int t = sl <= 0 ? 0 : sl >= 0.7f ? 32 : (int)(sl * (32.0f / 0.7f));
        t = t * (64 - t) >> 5;                                  /* ease out: most of the change is low, where it is seen */
        sky_row[j] = blend565(horizon, zenith, t);
    }
}

uint16_t render_sky_at(int y)                              /* the sky's colour on screen row y, as drawn (tests) */
{
    int j = (y - VY) / LK_SCALE;
    return sky_row[j < 0 ? 0 : j >= RH ? RH - 1 : j];
}

void render_fog_info(int *t0, uint16_t *c) { *t0 = cam.fog_t0; *c = cam.fogc; }   /* the view's fog: where it starts, its colour (tests) */

void render_creature_tones(int type, uint8_t lit[3], uint8_t shade[3])
{
    static const uint8_t tone[NMOB][2] = {{0, 4}, {0, 0}, {0, 5}, {0, 5}, {0, 5}, {0, 5}};   /* the body's colour, its shadow side's ('f'; 1: none) */
    const art_t *a = &creature_art[type];
    art_t g; uint8_t gp[KIND_W * KIND_H];
    if (kind_drawn(type)) { kind_art(type, 128, kind_typical(type), false, 0, &g, gp); a = &g; }   /* a typical one */
    memcpy(lit, a->rgb[tone[type][0]], 3); memcpy(shade, a->rgb[tone[type][1]], 3);
}

void render_creature_info(int type, int *tw, int *th, float *bw, float *bh, int *frames)   /* a creature's art (tests) */
{
    const art_t *a = &creature_art[type];
    art_t g; uint8_t gp[KIND_W * KIND_H];
    if (kind_drawn(type)) { kind_art(type, 128, kind_typical(type), false, 0, &g, gp); a = &g; }   /* a typical one */
    *tw = a->w; *th = a->h; *bw = a->bw; *bh = a->bh; *frames = kind_drawn(type) || creature_walk[type].n ? 4 : 1;   /* still, two steps, the blink */
}

/* Per core (drawing on two cores): */
samp_t row_bufs[NCORES][2][RW / G + 1];   /* two rows of grid corners */
uint32_t cont_gens[NCORES];               /* the frame cont_gj is from */
int cont_gjs[NCORES] = {[0 ... NCORES - 1] = -1}, cont_ats[NCORES];   /* the last grid row traced (in row_buf[cont_at]): the next strip starts there */

/* A new frame (or a full redraw) starts: strips drawn from here on may share the grid row between
   them. whole: all of the view is drawn this time, so moving water in it is found again. */
#ifdef LK_SM_CHECK
#include <stdio.h>
#include <stdlib.h>
#endif
typedef struct { int ulo[SUN_STEPS], uhi[SUN_STEPS], vlo[SUN_STEPS], vhi[SUN_STEPS], fl[SUN_STEPS], ns, u0, u1, v0, v1; } sm_steps_t;   /* u0..v1: the places whose every step is in the window */

static void sm_steps(sm_steps_t *S)
{
    S->ns = 0; S->u0 = S->v0 = 0; S->u1 = S->v1 = WIN - 1;
    float tt = 0.8f, lymin = sm.L[1] - SM_E;
    for (int i = 0; i < SUN_STEPS && tt <= SUN_FAR; i++) {  /* (the march's own steps) */
        float ex = SM_E * tt + 0.01f;                      /* the sun's slack over this distance, and the float's */
        int ns = S->ns++;
        S->ulo[ns] = ffloor(sm.L[0] * tt - ex); S->uhi[ns] = ffloor(1.0f + sm.L[0] * tt + ex);
        S->vlo[ns] = ffloor(sm.L[2] * tt - ex); S->vhi[ns] = ffloor(1.0f + sm.L[2] * tt + ex);
        S->fl[ns] = ffloor(lymin * tt - 0.03f);
        if (-S->ulo[ns] > S->u0) S->u0 = -S->ulo[ns];
        if (-S->vlo[ns] > S->v0) S->v0 = -S->vlo[ns];
        if (WIN - 1 - S->uhi[ns] < S->u1) S->u1 = WIN - 1 - S->uhi[ns];
        if (WIN - 1 - S->vhi[ns] < S->v1) S->v1 = WIN - 1 - S->vhi[ns];
        tt = i < 4 ? tt + 0.8f : tt * SUN_GROW;
    }
}

/* The highest block that shades at window place (u, v). */
static inline uint8_t sm_top_at(int u, int v)
{
    int c = col_of(ox + u, oz + v), y = ctop[c] - 1;
    while (y > 0 && !(bflag[cell_id(vox_at(c, y))] & F_SOLID)) y--;   /* (a plant or water on top is not one) */
    return (uint8_t)(y + 1);
}
/* The map is kept from build to build (sm_hi), as it was made for the window it stands in (smh: ox, oz, rox, roz); a part build (only some columns came or went)
 * reads the blocks of those columns only, not all 2,304: on the board a column's walk down is a voxel lookup, and a season's remake changes a column a frame, so the
 * whole map was made again every frame for one column (night frames 30-600: plan +2-5 ms). The columns a job may be making hold their ctop as a placeholder, and the
 * next build makes the whole map again (smh_pend), as the old build did. */
static uint8_t sm_hi[WIN * WIN];
static struct { int ox, oz, rox, roz; bool ok, pend; } smh;
static void sm_highest(const uint8_t *dirty)                /* dirty: the columns (ring slots) to read again, or NULL for all of them */
{
    uint8_t *M = sm_hi;
    const bool some = dirty && smh.ok && !smh.pend && smh.ox == ox && smh.oz == oz && smh.rox == rox && smh.roz == roz;
    if (some) {
        for (int c = 0; c < WIN * WIN; c += 8)
            if (dirty[c >> 3])
                for (int k = c; k < c + 8; k++)
                    if (dirty[k >> 3] >> (k & 7) & 1) M[((k / WIN - roz + WIN) % WIN) * WIN + (k % WIN - rox + WIN) % WIN] = 0xFF;
    } else memset(M, 0xFF, WIN * WIN);                     /* (no top is 255: WH is 128) */
    smh.pend = ctop_pending_fill(M);                       /* (a column the job may be making is not read: it runs while this does, game.h) */
    smh.ox = ox; smh.oz = oz; smh.rox = rox; smh.roz = roz; smh.ok = true;
    if (some) {
        for (int c = 0; c < WIN * WIN; c += 8)
            if (dirty[c >> 3])
                for (int k = c; k < c + 8; k++)
                    if (dirty[k >> 3] >> (k & 7) & 1) {
                        int u = (k % WIN - rox + WIN) % WIN, v = (k / WIN - roz + WIN) % WIN;
                        if (M[v * WIN + u] == 0xFF) M[v * WIN + u] = sm_top_at(u, v);
                    }
    } else
        for (int v = 0; v < WIN; v++)
            for (int u = 0; u < WIN; u++)
                if (M[v * WIN + u] == 0xFF) M[v * WIN + u] = sm_top_at(u, v);
}

static void sm_entry(const uint8_t *M, const sm_steps_t *S, int u, int v)   /* the nibble of the column at window place (u, v) */
{
    int c = col_of(ox + u, oz + v), thr = -1000, lim = ctop[c] + 10, n = 15;   /* (lim: above it the nibble says 15) */
    if (u < S->u0 || u > S->u1 || v < S->v0 || v > S->v1) thr = 1000;   /* (a step leaves the window: rock there) */
    else for (int k = S->ns - 1; k >= 0; k--) {            /* (the far steps first: they end most) */
        const uint8_t *r = M + (v + S->vlo[k]) * WIN + u + S->ulo[k];
        int m = 0, w = S->uhi[k] - S->ulo[k];
        for (int dv = S->vlo[k]; dv <= S->vhi[k]; dv++, r += WIN) {
            int q = r[0] > r[1] ? r[0] : r[1];
            if (w > 1 && r[2] > q) q = r[2];
            if (q > m) m = q;
        }
        if (m - S->fl[k] > thr) { thr = m - S->fl[k]; if (thr > lim) { thr = 1000; break; } }
    }
    if (thr < 1000) { n = thr - ctop[c] + 4; n = n < 0 ? 0 : n; }
    sm_tab[c >> 1] = (uint8_t)((sm_tab[c >> 1] & ~(15 << ((c & 1) << 2))) | n << ((c & 1) << 2));
}

static void sm_build(void)
{
    if (!sun_on) { sm.ok = false; return; }
    if (sm_current()) { if (ctop_any) { memset(ctop_bits, 0, sizeof ctop_bits); ctop_any = false; } return; }
    const uint8_t *M = sm_hi;
    ST(SM_BUILD);
#if LK_GOV
    gov_smb = true;
#endif
    /* Only blocks came or went (same window, same sun): an entry is a function of the columns the sun's steps reach from it, and of its own
     * column, so only the entries up-sun of a changed column (and its own) are made again; the rest are as a whole build would make them. */
    bool part = sm.ok && fabsf(sun_L[0] - sm.L[0]) <= SM_E && fabsf(sun_L[1] - sm.L[1]) <= SM_E && fabsf(sun_L[2] - sm.L[2]) <= SM_E;
    const int oox = sm.ox, ooz = sm.oz;                    /* (the window the map was made for) */
    sm.ox = ox; sm.oz = oz; sm.rox = rox; sm.roz = roz; sm.ver = ctop_ver;
    if (!part) for (int i = 0; i < 3; i++) sm.L[i] = sun_L[i];
    sm_steps_t S;
    sm_steps(&S);
    ctop_pending();
    sm_highest(part && ctop_any ? ctop_bits : part ? (const uint8_t[WIN * WIN / 8]){0} : NULL);
    if (part) {
        /* An entry is a function of the world columns its steps reach, of its own column, and of whether every step is inside the window. So
         * the ones to make again are: those up-sun of a changed column or of a column that came into the window (and those columns' own),
         * and those whose "every step is inside" turned over with the window's move. Each once. */
        uint8_t need[WIN * WIN / 8], dirty[WIN * WIN / 8];
        memset(need, 0, sizeof need);
        if (ctop_any) { memcpy(dirty, ctop_bits, sizeof dirty); memset(ctop_bits, 0, sizeof ctop_bits); ctop_any = false; } else memset(dirty, 0, sizeof dirty);
        #define SM_NEED(u, v) (need[((v) * WIN + (u)) >> 3] |= (uint8_t)(1 << (((v) * WIN + (u)) & 7)))
        #define SM_NEED_REACH(u, v) do { SM_NEED(u, v); \
            for (int k = 0; k < S.ns; k++) \
                for (int vv = (v) - S.vhi[k]; vv <= (v) - S.vlo[k]; vv++) \
                    for (int uu = (u) - S.uhi[k]; uu <= (u) - S.ulo[k]; uu++) \
                        if ((unsigned)uu < WIN && (unsigned)vv < WIN) SM_NEED(uu, vv); } while (0)
        for (int c = 0; c < WIN * WIN; c++)
            if (dirty[c >> 3] && (dirty[c >> 3] >> (c & 7) & 1)) {
                int u = c % WIN - rox, v = c / WIN - roz;
                if (u < 0) u += WIN;
                if (v < 0) v += WIN;
                SM_NEED_REACH(u, v);
            }
        if (ox != oox || oz != ooz) for (int v = 0; v < WIN; v++) {
            const bool zin = (unsigned)(oz + v - ooz) < WIN, vin = v >= S.v0 && v <= S.v1;
            const int dv = oz + v - ooz;
            for (int u = 0; u < WIN; u++) {
                const int du = ox + u - oox;
                if (!zin || (unsigned)du >= WIN) { SM_NEED_REACH(u, v); continue; }   /* (came into the window) */
                bool now = vin && u >= S.u0 && u <= S.u1, was = dv >= S.v0 && dv <= S.v1 && du >= S.u0 && du <= S.u1;
                if (now != was) SM_NEED(u, v);
            }
        }
        for (int e = 0; e < WIN * WIN; e++)
            if (need[e >> 3] && (need[e >> 3] >> (e & 7) & 1)) sm_entry(M, &S, e % WIN, e / WIN);
        #undef SM_NEED_REACH
        #undef SM_NEED
    } else {
        memset(ctop_bits, 0, sizeof ctop_bits); ctop_any = false;
        for (int v = 0; v < WIN; v++)
            for (int u = 0; u < WIN; u++) sm_entry(M, &S, u, v);
    }
    sm.ok = true;
#ifdef LK_SM_CHECK                                         /* (a test build: the map made in part is the map made whole) */
    if (part) {
        static uint8_t keep[sizeof sm_tab];
        memcpy(keep, sm_tab, sizeof sm_tab);
        for (int v = 0; v < WIN; v++) for (int u = 0; u < WIN; u++) sm_entry(M, &S, u, v);
        { static uint8_t hk[WIN * WIN]; memcpy(hk, sm_hi, sizeof hk); sm_highest(NULL); if (memcmp(hk, sm_hi, sizeof hk)) { fprintf(stderr, "sun map: the kept tops differ from the whole\n"); abort(); } }
        if (memcmp(keep, sm_tab, sizeof sm_tab)) { fprintf(stderr, "sun map: the part made differs from the whole\n"); abort(); }
    }
#endif
}

void render_frame(bool whole)
{
    rgen++;
    sm_build();
    if (whole) flow_drawn = false;
#if LK_GOV
    gov_whole = whole;
#endif
}

/* The governor: before a frame is planned, from what the last whole frame's rays cost (a model, below; the same on every host: no clock). Only a frame
   that drew the whole view says what a view costs. Too dear: down to the first level predicted to fit, at once, and a wait of 3 whole frames. Well under:
   up, and a wait of 8; a finer level that came out too dear is not tried again for 150 frames. PICO.md, "The frame governor". */
#if LK_GOV
/* The levels, finest first: what each drops on top of those before it. The order is by the picture it costs for a million instructions saved,
   cheapest first (the numbers: PICO.md, "The frame governor"). */
static const struct { uint8_t lt, res; } gov_tab[LK_GOV_MAX + 1] = {
    {0, 0},
    {LT_AO, 0},                                           /* 1 no ambient occlusion */
    {LT_AO | LT_WATER, 0},                                /* 2 the water in its column's own palette, no mirror */
    {LT_AO | LT_WATER | LT_MIX | LT_CLOUD, 0},            /* 3 no blend of looks (nor the grass's patches of straw and lush: each is one more colouring of the pixel), no cloud shadows */
    {31, 0},                                              /* 4 far water opaque */
    {31, 1}, {31, 2}, {31, 3},                            /* 5-7 resolution: flat 4x4 at any distance; coarse edges on leaves too; water, leaves and plants flat */
    {31, 4},                                              /* 8 a sun shadow's edge across a cell does not split it */
    {31, 5}, {31, 6}, {31, 7},                            /* 9-11 flat wherever four hits are at depths within 1/8, 1/4, 1/2 */
    {31, 8},                                              /* 12 the colour of a flat 4x4 cell once for each 2x2 rays (a quarter of the colouring) */
    {31, 9},                                              /* 13 the same for a cell with a blended light, and a cell that splits is four 2x2 quads of one ray each (three rays, not nine to twelve) */
};
static uint32_t gov_last_est, gov_smr;
#define GOV_SM_COST 1100000u               /* a sun map rebuild, in instructions */
/* (tests, build/gov) the level, the cost the last whole frame implied at it, and the budget */
uint32_t render_gov_farw(void) { return (uint32_t)gov_farw8 * 8u; }
int render_gov_cols(int lo, int hi)
{
#if LK_GOV
    const int32_t room = gov_slack - 2 * (int32_t)LK_GOV_MARGIN, per = (int32_t)(LK_LD_COL * 44u / 15u);   /* (a column's cycles over a draw instruction's 1.5) */
    int n = lo + (room > 0 ? room / per : 0);
    return n > hi ? hi : n;
#else
    (void)lo; return hi;
#endif
}
void render_gov_info(int *lvl, uint32_t *est, uint32_t *bud) { *lvl = gov_lvl; *est = gov_last_est; *bud = LK_GOV_BUDGET; }
void render_gov_nondraw(uint32_t *upd, uint32_t *spi) { *upd = gov_upd; *spi = gov_spi; }
static uint8_t gov_drawn;                   /* the level the last whole frame was drawn at: the last that is known to fit */
static void gov_set(int l) { gov_lvl = (uint8_t)l; gov_lt = gov_tab[l].lt; gov_res = gov_tab[l].res; }
#endif
#if !LK_GOV
void render_gov_info(int *lvl, uint32_t *est, uint32_t *bud) { *lvl = 0; *est = 0; *bud = 0; }   /* (no governor: the measuring build prints level 0) */
void render_gov_nondraw(uint32_t *upd, uint32_t *spi) { *upd = 0; *spi = 0; }
#endif

/* The cost model. A frame's instructions are a base the rays do not change (sky, fill, sprites, the strips: 4.7 M) plus the weighted rays W
   (gov_w: 2019 instructions a ray that hits a block, 1823 leaves, 2970 water, a miss nothing) times a factor per level, gov_k in 1/1000 (the lighting
   it drops makes each ray cheaper; level 0's includes the ambient occlusion). Fitted on the 5 scenes at every level, 8,700 frames: rms 0.55 M, no
   scene's mean off by more than 0.25 M (a ray count alone: 0.99 M; the cells a ray walks added nothing). A sun map rebuild (1.1 M) comes in runs while the window
   streams columns in, so its recent mean (gov_smr) is added to the estimate. gov_rw: the weighted rays at a level against level 0's, in 1/1000 (mean of the scenes; a scene with more flat ground drops less, so
   a finer level is predicted too dear, never too cheap). */
__attribute__((unused)) static const uint16_t gov_k[LK_GOV_MAX + 1] = { 1132, 1099, 1064, 917, 886, 884, 888, 890, 892, 939, 963, 986, 986, 36 };
__attribute__((unused)) static const uint16_t gov_rw[LK_GOV_MAX + 1] = { 1000, 1000, 1000, 1000, 1007, 993, 965, 918, 885, 684, 566, 451, 451, 290 };
/* (level 12 colours a quarter of the flat cells' pixels: a fixed saving, 1.0 to 1.8 M in the scenes, taken at the least; level 13's cost hardly follows the rays: 4.7 M and 36/1000 of them, rms 0.38 M) */
__attribute__((unused)) static uint32_t gov_cost(int lvl, uint32_t w) { return LK_GOV_BASE + (uint32_t)((uint64_t)gov_k[lvl] * w / 1000u) - (lvl == 12 ? 1000000u : 0u); }
#if LK_GOV
#define GOV_CORR_LIFE 900                  /* frames (30 s) a level's measured correction is kept after the level was last drawn */
/* The model's error for this view at a level, as the host measured it the last time that level was drawn; a level not drawn lately takes the current level's
   (the view is the same; the error is mostly the view's), else none. */
static bool gov_known(int t) { return (gov_cm >> t & 1) && gov_at[t] && gov_t - gov_at[t] < GOV_CORR_LIFE; }
static int32_t gov_cf(int t, int cur) { return gov_known(t) ? (int32_t)gov_corr[t] * 1024 : gov_known(cur) ? (int32_t)gov_corr[cur] * 1024 : 0; }
static uint32_t gov_costc(int t, int cur, uint32_t w) { int32_t c = (int32_t)gov_cost(t, w) + gov_cf(t, cur); return c > 0 ? (uint32_t)c : 0u; }
#endif

void render_gov_forget(void) {
#if LK_GOV
    gov_cm = 0;
#endif
}   /* (a new world or a jump: the view is not the one the corrections were learnt on) */
void render_gov_back(void)                 /* a whole redraw is coming that nothing looked at (after the camera's flash): at the level that last fitted, not at a finer one the governor stepped to since */
{
#if LK_GOV
    int t = gov_drawn;
    if (t < LK_GOV_MAX) t++;                               /* (the estimate is a few ms off, and a whole frame nobody saw coming must not be over: a level coarser, which the next move may take back) */
    if (t != gov_lvl) gov_set(t);
    gov_hold = 4;                                          /* (the flash's three frames draw no rays: they must not read as a light frame and step finer) */
#endif
}

void render_gov_step(void)
{
#if LK_FAR
    {   /* the fog's end follows the far view: out to FAR_FOG once it is on and its grid whole, back in to the made window's edge when it is off (it stays drawn, fading, until then) */
        const int want = gov_far && far_ready() ? FAR_FOG : LK_MAX_DIST;
        static uint8_t tick;
        if (far_fog != want && (tick ^= 1) == 0) far_fog = (uint8_t)(far_fog < want ? far_fog + 1 : far_fog - 1);
    }
#endif
#if LK_GOV
#if defined(LK_GOV_FIX_LT) || defined(LK_GOV_FIX_RES)
#ifndef LK_GOV_FIX_LT
#define LK_GOV_FIX_LT 0
#endif
#ifndef LK_GOV_FIX_RES
#define LK_GOV_FIX_RES 0
#endif
    gov_lt = LK_GOV_FIX_LT; gov_res = LK_GOV_FIX_RES; return;
#endif
    uint32_t n = 0;
    for (int c = 0; c < NCORES; c++) { n += gov_w[c]; gov_w[c] = 0; }
#ifdef LK_GOV_CAL
    { /* (calibration, on the Pico model only: qemu's console through semihosting) */
        char b[48], *e = b + sizeof b - 1; *e = 0; *--e = '\n';
        *--e = (char)('0' + gov_patch); *--e = ' ';
        uint32_t x = gov_lvl; do { *--e = (char)('0' + x % 10); x /= 10; } while (x);
        *--e = ' ';
        x = n; do { *--e = (char)('0' + x % 10); x /= 10; } while (x);
        *--e = ' '; *--e = 'L'; *--e = 'A'; *--e = 'C';
        register int r0 __asm("r0") = 4; register const char *r1 __asm("r1") = e;
        __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    }
#endif
#ifdef LK_GOV_FIX
    gov_set(LK_GOV_FIX); return;                           /* (tests: one level for good) */
#endif
    { uint32_t u = svc_update_insns(); if (!u) u = 30000; gov_upd = u > gov_upd ? u : gov_upd - (gov_upd + 31) / 32; if (gov_upd > 2500000u) gov_upd = 2500000u; }
    { uint32_t w = svc_spi_wait_insns(); gov_spi = w > gov_spi ? w : gov_spi - (gov_spi + 31) / 32; if (gov_spi > 2000000u) gov_spi = 2000000u; }
    gov_t++;                                               /* (every frame: a level seen too dear is not tried for 150 frames, 5 s, whether or not the view was redrawn) */
    if (!gov_whole) return;
    gov_whole = false;
    const int cur = gov_lvl;
    gov_drawn = (uint8_t)cur;
    gov_smr = gov_smr - gov_smr / 4 + (gov_smb ? GOV_SM_COST / 4 : 0);   /* (the rebuilds come in runs, as columns stream in at the window's edge: a run lasts, so what it cost lately is expected again) */
    gov_smb = false;
    { uint32_t f = 0; for (int c = 0; c < NCORES; c++) { f += gov_wf[c]; gov_wf[c] = 0; }
      if (gov_far && f) gov_farw8 = (uint16_t)(gov_farw8 - gov_farw8 / 4 + f / 32); }   /* (what the far view adds to a frame: a running mean, kept while it is off. The same at every level: its rays are the corners of the flat 4x4 cells of the sky, which stay when the picture goes coarse; measured on the Pico model, walk: +0.31 M at level 13, 0.30 at level 0) */
#define FAR_COST(l) (gov_far ? (uint32_t)gov_farw8 * 8u : 0u)
    uint32_t est = gov_cost(cur, n) + FAR_COST(cur) + gov_smr;
    {   /* what the host measured the whole frame to cost, against the model: kept per level (the error is the view's, and it is not the same at every level) */
        const uint32_t m = svc_draw_insns();
        gov_meas = m != 0;
#if LK_FINE_GOV == 1
        if (m && gov_patch) {                              /* a frame with the patch: what it cost over the model's picture (the correction kept for the level is the picture's, learnt without it) */
            if (gov_known(cur)) {
                est += (uint32_t)((int32_t)gov_corr[cur] * 1024);
                int32_t pe = ((int32_t)m - (int32_t)est) / 1024;
                if (pe < 0) pe = 0; else if (pe > 16000) pe = 16000;
                gov_pcw = (uint16_t)(gov_pcw + (pe - (int32_t)gov_pcw) / 4);
            }
            est = m;                                       /* (what the frame really cost) */
        } else
#endif
        if (m) {
            int32_t e = ((int32_t)m - (int32_t)est) / 1024;
            if (e < -2000) e = -2000; else if (e > 5000) e = 5000;
            if (gov_known(cur)) gov_corr[cur] = (int16_t)(gov_corr[cur] + (e - gov_corr[cur]) / 4);
            else gov_corr[cur] = (int16_t)e;
            gov_cm |= (uint16_t)(1u << cur);
            est += (uint32_t)((int32_t)gov_corr[cur] * 1024);   /* (clamped: an est below 0 is nothing) */
        }
    }
    gov_last_est = est;
    gov_slack = (int32_t)LK_GOV_BUDGET - (int32_t)est;
    gov_seen[cur] = est; gov_at[cur] = gov_t;
    if (gov_hold) { gov_hold--; if (est <= LK_GOV_BUDGET + (gov_meas ? 0u : LK_GOV_BUDGET / 8)) return; else gov_hold = 0; }   /* (a try that turns out well over the budget is not waited out) */
#ifdef LK_GOV_DEBUG
    fprintf(stderr, "gov t=%u lvl=%d far=%d w=%u est=%u bud=%u smr=%u\n", (unsigned)gov_t, cur, gov_far, (unsigned)n, (unsigned)est, (unsigned)LK_GOV_BUDGET, (unsigned)gov_smr);
#endif
    const uint32_t bud = LK_GOV_BUDGET;
    if (est <= bud + GOV_FAR_SLACK) gov_far_over = 0;      /* (the far view goes only after a run of such frames: the budget is 0 for the first frames of a world, a spike is not a reason) */
    if (est + LK_GOV_MARGIN > bud) {                       /* too dear: a coarser level first, the first predicted to fit with the far view in it, or the coarsest at once; the far view is part of the floor and goes only when even that does not fit */
        int t = cur + 1;
#if LK_FINE_GOV == 1
        uint32_t pc = gov_patch ? FINE_PC() : 0u;   /* (the outer band goes coarser first, the patch stays while the frame can fit with it) */
        while (t < LK_GOV_MAX && gov_costc(t, cur, (uint32_t)((uint64_t)n * gov_rw[t] / gov_rw[cur])) + FAR_COST(t) + gov_smr + pc + LK_GOV_MARGIN > bud) t++;
        if (gov_patch && gov_costc(t, cur, (uint32_t)((uint64_t)n * gov_rw[t] / gov_rw[cur])) + FAR_COST(t) + gov_smr + pc + LK_GOV_MARGIN > bud) {
            gov_patch = 0; gov_patch_t = gov_t;            /* (no level fits with the patch: it goes, and the levels are those of the picture alone) */
            t = cur;
            if (est - pc + LK_GOV_MARGIN > bud) t = cur + 1;
            while (t < LK_GOV_MAX && gov_costc(t, cur, (uint32_t)((uint64_t)n * gov_rw[t] / gov_rw[cur])) + FAR_COST(t) + gov_smr + LK_GOV_MARGIN > bud) t++;
        }
#else
        while (t < LK_GOV_MAX && gov_costc(t, cur, (uint32_t)((uint64_t)n * gov_rw[t] / gov_rw[cur])) + FAR_COST(t) + gov_smr + LK_GOV_MARGIN > bud) t++;
#endif
        if (t <= LK_GOV_MAX) { gov_set(t); gov_hold = 3; }
        if (gov_far && cur >= LK_GOV_MAX && est > bud + GOV_FAR_SLACK && ++gov_far_over >= GOV_FAR_OVER) {
            gov_far = 0; gov_far_t = gov_t;                /* (already at the floor and over the budget by more than the slack, far view and all: it goes, and is back once it fits) */
        }
    }
#if LK_FINE_GOV == 1
    else if (!gov_patch && gov_t - gov_patch_t >= LK_FINE_WAIT) {   /* it fits: the patch on, at the finest level that fits with it (up to LK_FINE_MAXLVL), before any finer level for the band */
        int t = cur;
        const uint32_t pc = FINE_PC();
        while (t <= LK_FINE_MAXLVL && gov_costc(t, cur, (uint32_t)((uint64_t)n * gov_rw[t] / gov_rw[cur])) + FAR_COST(t) + gov_smr + pc + 3 * LK_GOV_MARGIN > bud) t++;
        if (t <= LK_FINE_MAXLVL) { gov_patch = 1; if (t != cur) gov_set(t); gov_hold = 8; }
    }
    if (gov_patch && gov_hold == 8) { /* (just switched on: nothing else this frame) */ }
    else
#endif
    if (cur > 0 && est + 3 * LK_GOV_MARGIN <= bud && est + LK_GOV_MARGIN <= bud) {   /* well under: finer (one level at a time, the ray counts of far levels are a guess), if that level did not turn out too dear a moment ago */
        int t = cur;
        while (t > 0 && cur - t < 1 && gov_costc(t - 1, cur, (uint32_t)((uint64_t)n * gov_rw[t - 1] / gov_rw[cur])) + FAR_COST(t - 1) + gov_smr + 3 * LK_GOV_MARGIN <= bud &&
               !(gov_at[t - 1] && gov_t - gov_at[t - 1] < 150 && gov_seen[t - 1] + LK_GOV_MARGIN > bud)) t--;
        if (t == cur && t > 0 && t - 1 < 12 && !gov_known(t - 1) && !(gov_at[t - 1] && gov_t - gov_at[t - 1] < 150 && gov_seen[t - 1] + LK_GOV_MARGIN > bud)) t--;   /* (the table is for the mean scene and may be too dear for this one: try one level; not from 13 to 12, the saving there is big and the scene's own) */
        if (t < cur) { gov_set(t); gov_hold = 8; }
    }
    if (!gov_far && gov_lvl == cur && gov_t - gov_far_t >= GOV_FAR_WAIT && est + (uint32_t)gov_farw8 * 8u + GOV_FAR_BACK <= bud + (cur == LK_GOV_MAX ? GOV_FAR_SLACK : 0u)) { gov_far = 1; gov_hold = 8; }   /* (the far view back, at any level, once it fits with a little to spare: the gap between GOV_FAR_BACK and dropping it is its hysteresis) */
#endif
}

/* Two corners that share a key (one face of one block, lit alike; a sky or fog miss of the same kind) and are not water or a plant: the ray
   between them is taken to hit the same face (the same call flat cells make of four corners). */
static inline bool edge_eq(const samp_t *a, const samp_t *b)
{
    if (a->key != b->key) return false;
    if (!a->key) return (a->t >= TCAP) == (b->t >= TCAP);
    return a->b != WATER && !(bflag[a->b] & F_CROSS) && a->t < TCAP && b->t < TCAP;
}

/* The same for the middle of a coarse cell's edge (twice as far between corners): only a solid face, not a leaf's see-through wall (a gap
   between its corners shows) or a plant. */
static inline bool edge_eq4(const samp_t *a, const samp_t *b, const int gl) { return edge_eq(a, b) && (gl >= 2 || !a->key || (a->b != LEAVES && (bflag[a->b] & F_SOLID))); }

/* The sample midway between two corners of one key, as a ray there would give it: a plane's 1/t, u/t, v/t are straight lines of the screen. */
static inline void mid_samp(const samp_t *a, const samp_t *b, samp_t *m)
{
    *m = *a;
    if (!a->key) { m->t = (a->t + b->t) >> 1; return; }
    float ia = 1.0f / (float)(a->t > 0 ? a->t : 1), ib = 1.0f / (float)(b->t > 0 ? b->t : 1);
    float ft = 2.0f / (ia + ib);
    m->t = (int)ft;
    m->u = (int)(((float)a->u * ia + (float)b->u * ib) * 0.5f * ft);
    m->v = (int)(((float)a->v * ia + (float)b->v * ib) * 0.5f * ft);
    m->k = (uint8_t)((a->k + b->k + 1) >> 1);
    m->cov = (uint8_t)((a->cov + b->cov + 1) >> 1);
}

/* What lies over a sky pixel (ray i, j): the moon and stars (mark), the clouds (al, mx: their cover and shade there), then a smoke pillar. */
static inline __attribute__((always_inline)) uint16_t sky_over(int i, int j, uint16_t col, bool mark, int al, int mx)
{
    if (mark && sky_on) col = sky_px(i, j, col);
    if (al) col = blend565(col, mx ? blend565(cl_lit, cl_dark, mx) : cl_lit, al);
    if (pl_any && pl_c[i] && j >= pl_top[i] && j <= pl_bot[i]) {   /* the top half thins out, as smoke mixes away */
        int t = (j - pl_top[i]) * 2, span = pl_bot[i] - pl_top[i] + 1, b = (pl_bot[i] - j) * 3;   /* the top half thins out, the foot hazes into the land */
        int a = t < span ? pl_a[i] * t / span : pl_a[i];
        col = blend565(col, pl_c[i], b < span ? a * b / span * b / span : a);   /* the lowest third fades out, eased: no cut-off foot hanging over ground that is not drawn */
    }
    return col;
}

/* One cell of S x S rays (S = G, or the coarse cell's 2 G) with its corners A, B, C, D: the pixels between them. part: a constant,
   the row sticks out of the rows being drawn (each pixel row is tested then). coarse: a constant, the corners share a face and a
   light (flat4) and the cell is not water: its rays are never traced. ci: the cloud corners' index of the cell's left corner
   (they are every G rays), cs: their step across the cell. */
#if LK_FINE
#define FINE_ON 1
_Static_assert(LK_SCALE == 2, "LK_FINE: the patch is pixels of a 2x2-pixel ray");
/* The centre patch, in rays: LK_FINE pixels wide (3/4 of that high) round the middle of the view, on coarse cells' edges. A cell inside it (when the
   governor is at its finer levels) draws each of its rays as 2 x 2 pixels: a flat patch of one face from the corners' texels at the pixel's own spot
   (cell(): the same weights in quarters of a ray); any other cell is drawn as before and its rays are marked in fine_bits, and fine_pass then traces
   them again at each pixel (the edges, where a pixel's own ray differs from its ray's). */
#define FRX0 (((RW / 2 - LK_FINE / 4) / CG) * CG)
#define FRX1 (RW - FRX0)
#define FRY0 (((RH / 2 - LK_FINE * 3 / 16) / CG) * CG)
#define FRY1 (RH - FRY0)
_Static_assert(FRX1 - FRX0 <= 64, "LK_FINE: a row of the patch is one 64-bit word");
uint64_t fine_bits[FRY1 - FRY0];                   /* by ray row from FRY0: bit n is ray FRX0 + n */
static inline bool fine_cell(int i0, int j0, int S) { return i0 >= FRX0 && i0 + S <= FRX1 && j0 >= FRY0 && j0 + S <= FRY1 ; }
static inline void fine_mark(int i0, int j0, int S, bool on)
{
    const uint64_t m = (((uint64_t)1 << S) - 1) << (i0 - FRX0);
    for (int j = j0; j < j0 + S; j++) { if (on) fine_bits[j - FRY0] |= m; else fine_bits[j - FRY0] &= ~m; }
}
#else
#define FINE_ON 0
#endif

#if FINE_ON
/* The patch's flat cell, drawn per pixel. Out of line and out of the SRAM (not LK_HOT): inlined in each of cell()'s three callers it
   was 2 KB of SRAM the USB-link build did not have. (tint_setup(A) was done by the caller.) */
static __attribute__((noinline)) void fine_flat(uint16_t *fb, const int S, const int LS, const bool coarse, int i0, int j0,
                                                const samp_t *A, const samp_t *B, const samp_t *C, const samp_t *D, const bool lerp)
{
    samp_t m;
    if (lerp) m = *A;
#if LK_PERSP
    float pw[4], pU[4], pV[4];
    if (coarse) {
        const samp_t *q[4] = {A, B, C, D};
        for (int c = 0; c < 4; c++) { float iw = 1.0f / (float)(q[c]->t > 0 ? q[c]->t : 1); pw[c] = iw; pU[c] = (float)q[c]->u * iw; pV[c] = (float)q[c]->v * iw; }
    }
#endif
    fine_mark(i0, j0, S, false);
            const int DN = 4 * S, SH = 2 * LS + 4;
            for (int py = 0; py < 2 * S; py++) {
                const int y = 2 * j0 + py + VY;            /* (the screen row) */
                if (y < plot_y0 || y >= plot_y1) continue;
                uint16_t *row = fb + y * SCREEN_W + VX + 2 * i0;
                const int fy = 2 * py - 1 < 0 ? 0 : 2 * py - 1;
                for (int px = 0; px < 2 * S; px++) {
                    const int fx = 2 * px - 1 < 0 ? 0 : 2 * px - 1;
                    const int wa = (DN - fx) * (DN - fy), wb = fx * (DN - fy), wc = (DN - fx) * fy, wd = fx * fy;
                    int t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> SH;
                    int pu = (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> SH,
                        pv = (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> SH;
#if LK_PERSP
                    if (coarse) {
                        float fw = (pw[0] * (float)wa + pw[1] * (float)wb + pw[2] * (float)wc + pw[3] * (float)wd) * (1.0f / (float)(DN * DN));
                        float fu = (pU[0] * (float)wa + pU[1] * (float)wb + pU[2] * (float)wc + pU[3] * (float)wd) * (1.0f / (float)(DN * DN));
                        float fv = (pV[0] * (float)wa + pV[1] * (float)wb + pV[2] * (float)wc + pV[3] * (float)wd) * (1.0f / (float)(DN * DN));
                        float ft = 1.0f / fw;
                        t = (int)ft; pu = (int)(fu * ft); pv = (int)(fv * ft);
                    }
#endif
                    if (lerp) {
                        int k = A->k * wa + B->k * wb + C->k * wc + D->k * wd, f = ((k & (DN * DN - 1)) << 4) >> SH;
                        m.k = (k >> SH) + (f > (((2 * i0 + px) * 7 + (2 * j0 + py) * 13) & 15));
                        m.wd = (uint8_t)((A->wd * wa + B->wd * wb + C->wd * wc + D->wd * wd) >> SH);
                        m.wk = (uint8_t)((A->wk * wa + B->wk * wb + C->wk * wc + D->wk * wd) >> SH);
                        m.wu = (uint8_t)((A->wu * wa + B->wu * wb + C->wu * wc + D->wu * wd) >> SH);
                        row[px] = tinted_body(&m, pu, pv, t);
                    } else row[px] = tinted_body(A, pu, pv, t);
                }
            }
}
#endif

static inline __attribute__((always_inline)) void cell(uint16_t *fb, const int S, const int LS, const int gr, const bool coarse, int i0, int j0, int ci, const int cs,
                                                       const samp_t *A, const samp_t *B, const samp_t *C, const samp_t *D, int wA, int wB, int wC, int wD,
                                                       unsigned rmask, bool map, bool part,
                                                       const uint8_t *cat, const uint8_t *cmt, const uint8_t *cab, const uint8_t *cmb)
{
    bool flat = coarse || (A->key == B->key && A->key == C->key && A->key == D->key &&
                (A->key || ((A->t >= TCAP) == (B->t >= TCAP) && (A->t >= TCAP) == (C->t >= TCAP) && (A->t >= TCAP) == (D->t >= TCAP))) &&   /* (sky and fog misses never share a patch) */
                !(A->key && (bflag[A->b] & F_CROSS)));  /* gaps between corners */
    if (!flat && A->key && B->key && C->key && D->key && A->b == WATER && B->b == WATER && C->b == WATER && D->b == WATER &&
        A->face == B->face && A->face == C->face && A->face == D->face && !A->tg && !B->tg && !C->tg && !D->tg &&
        (wA < 32 || wB < 32 || wC < 32 || wD < 32))
        flat = true;                                    /* water's shelf edge (its own flow, light or depth keys differ): blended across, not stepped per pixel */
    bool clear = !coarse && flat && A->key && A->b == WATER &&     /* clear water in the patch: blend what is under */
                 (wA < 32 || wB < 32 || wC < 32 || wD < 32);
    bool mixpo = !coarse && flat && A->key && A->b == WATER && (A->wd != B->wd || A->wd != C->wd || A->wd != D->wd || A->wk != B->wk || A->wk != C->wk || A->wk != D->wk ||
                                       A->wu != B->wu || A->wu != C->wu || A->wu != D->wu);
    bool lerp = flat && A->key && A->b != WATER &&      /* the same face, but its light (ambient occlusion, a patch's darkness) or a patch's weights differ: blended per pixel */
                (A->k != B->k || A->k != C->k || A->k != D->k || A->wd != B->wd || A->wd != C->wd || A->wd != D->wd ||
                 A->wu != B->wu || A->wu != C->wu || A->wu != D->wu || A->wk != B->wk || A->wk != C->wk || A->wk != D->wk);
    unsigned cmask = 0;
    for (int k = 0; rmask && k < nvis; k++)
        if ((rmask & (1u << k)) && vis[k].ii1 > i0 && vis[k].ii0 < i0 + S) cmask |= 1u << k;
#if FINE_ON
    const bool fine = !map && gr < 4 && fine_cell(i0, j0, S);
    if (fine) fine_mark(i0, j0, S, true);
#endif
    bool cl_cell = cl_on && (cat[ci] | cat[ci + cs] | cab[ci] | cab[ci + cs]);   /* a cloud in this block's sky? */
    bool mark = sky_any;                                /* this block's columns hold a pillar, the moon or a star? */
    if (mark && !pl_any) { mark = false; for (int c = 0; c < S; c++) mark |= sky_ci[i0 + c] != 0; }
#ifdef LK_STATS
    STADD(PX, S * S * LK_SCALE * LK_SCALE);
    if (!coarse) {
        ST(C2);
        if (!flat) { ST(C2_TRACED); ST_WHY(T2, A, B, C, D); STADD(E2_INNER, 3); STADD(E2_SKIP, st_eq(A, B) + st_eq(A, C)); }
        else if (A->key && !clear && !mixpo && A->wa >= 32 && A->t < TCAP && B->t < TCAP && C->t < TCAP && D->t < TCAP) { ST(C2_FAST); if (lerp) ST(C2_LERP); }
        else ST(C2_FLATSLOW);
    }
#endif
    if (flat && A->key && !clear && !mixpo && A->wa >= 32 && A->t < TCAP && B->t < TCAP && C->t < TCAP && D->t < TCAP) {
        /* the common patch, one face lit the same, solid, on ground (no sky in it, so no moon, cloud or pillar to lay over): the
           colour's cover, fire and ambient are the corner A's for all its pixels (set once), and with the loops unrolled the
           corners' weights are constants */
        samp_t m;
        if (lerp) m = *A;
        tint_setup(A);
#if LK_PERSP
        float pw[4], pU[4], pV[4];
        if (coarse) {
            const samp_t *q[4] = {A, B, C, D};
            for (int c = 0; c < 4; c++) { float iw = 1.0f / (float)(q[c]->t > 0 ? q[c]->t : 1); pw[c] = iw; pU[c] = (float)q[c]->u * iw; pV[c] = (float)q[c]->v * iw; }
        }
#endif
#if FINE_ON
        if (fine && !cmask && !EXACT()) {                 /* the centre patch: each ray's four pixels from the corners at the pixel's own spot (quarters of a ray; the first column and row clamp to the corner) */
            fine_flat(fb, S, LS, coarse, i0, j0, A, B, C, D, lerp);
            return;
        }
#endif
#if LK_GOV || LK_OUTER_CHEAP
        if (coarse && ((gr >= 8 && (!lerp || gr >= 9)) || (LK_OUTER_CHEAP && cell_outer[CORE])) && !cmask && !EXACT()) {   /* the last levels: the colour once for each 2x2 rays, at their middle (from level 13 a blended light too: its blend taken there) */
            const int S2 = 2 * S;
#pragma GCC unroll 2
            for (int jj = 0; jj < S; jj += 2)
#pragma GCC unroll 2
                for (int ii = 0; ii < S; ii += 2) {
                    int wa = (S2 - 2 * ii - 1) * (S2 - 2 * jj - 1), wb = (2 * ii + 1) * (S2 - 2 * jj - 1), wc = (S2 - 2 * ii - 1) * (2 * jj + 1), wd = (2 * ii + 1) * (2 * jj + 1);
                    int t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> (2 * LS + 2);
                    int pu = (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> (2 * LS + 2),
                        pv = (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> (2 * LS + 2);
#if LK_PERSP
                    {
                        float fw = (pw[0] * (float)wa + pw[1] * (float)wb + pw[2] * (float)wc + pw[3] * (float)wd) * (1.0f / (S2 * S2));
                        float fu = (pU[0] * (float)wa + pU[1] * (float)wb + pU[2] * (float)wc + pU[3] * (float)wd) * (1.0f / (S2 * S2));
                        float fv = (pV[0] * (float)wa + pV[1] * (float)wb + pV[2] * (float)wc + pV[3] * (float)wd) * (1.0f / (S2 * S2));
                        float ft = 1.0f / fw;
                        t = (int)ft; pu = (int)(fu * ft); pv = (int)(fv * ft);
                    }
#endif
                    uint16_t col;
                    if (lerp) {
                        int k = A->k * wa + B->k * wb + C->k * wc + D->k * wd, f = ((k & (4 * S * S - 1)) << 4) >> (2 * LS + 2);
                        m.k = (k >> (2 * LS + 2)) + (f > (((i0 + ii) * 7 + (j0 + jj) * 13) & 15));
                        m.wd = (uint8_t)((A->wd * wa + B->wd * wb + C->wd * wc + D->wd * wd) >> (2 * LS + 2));
                        m.wk = (uint8_t)((A->wk * wa + B->wk * wb + C->wk * wc + D->wk * wd) >> (2 * LS + 2));
                        m.wu = (uint8_t)((A->wu * wa + B->wu * wb + C->wu * wc + D->wu * wd) >> (2 * LS + 2));
                        col = tinted_body(&m, pu, pv, t);
                    } else col = tinted_body(A, pu, pv, t);
                    plot4(fb, i0 + ii, j0 + jj, col, part);
                }
            return;
        }
#endif
#pragma GCC unroll 4
        for (int jj = 0; jj < S; jj++)
#pragma GCC unroll 4
            for (int ii = 0; ii < S; ii++) {
                int i = i0 + ii, j = j0 + jj;
                int wa = (S - ii) * (S - jj), wb = ii * (S - jj), wc = (S - ii) * jj, wd = ii * jj;
                int t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> (2 * LS);
                int pu = (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> (2 * LS),
                    pv = (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> (2 * LS);
#if LK_PERSP
                if (coarse) {                      /* a plane: 1/t, u/t and v/t are straight lines of the screen, so the texel is exact */
                    float fw = (pw[0] * (float)wa + pw[1] * (float)wb + pw[2] * (float)wc + pw[3] * (float)wd) * (1.0f / (S * S));
                    float fu = (pU[0] * (float)wa + pU[1] * (float)wb + pU[2] * (float)wc + pU[3] * (float)wd) * (1.0f / (S * S));
                    float fv = (pV[0] * (float)wa + pV[1] * (float)wb + pV[2] * (float)wc + pV[3] * (float)wd) * (1.0f / (S * S));
                    float ft = 1.0f / fw;
                    t = (int)ft; pu = (int)(fu * ft); pv = (int)(fv * ft);
                }
#endif
                uint16_t col;
                if (lerp) {
                    int k = A->k * wa + B->k * wb + C->k * wc + D->k * wd, f = ((k & (S * S - 1)) << 4) >> (2 * LS);
                    m.k = (k >> (2 * LS)) + (f > ((i * 7 + j * 13) & 15));
                    m.wd = (uint8_t)((A->wd * wa + B->wd * wb + C->wd * wc + D->wd * wd) >> (2 * LS));
                    m.wk = (uint8_t)((A->wk * wa + B->wk * wb + C->wk * wc + D->wk * wd) >> (2 * LS));
                    m.wu = (uint8_t)((A->wu * wa + B->wu * wb + C->wu * wc + D->wu * wd) >> (2 * LS));
                    col = tinted_body(&m, pu, pv, t);
                } else col = tinted_body(A, pu, pv, t);
                if (cmask) col = mob_px(i, j, t, col, cmask);
                if (part) plot_part(fb, i, j, col); else plot(fb, i, j, col);
            }
        return;
    }
    if (coarse && flat && A->key && A->wa < 32 && A->t < TCAP && B->t < TCAP && C->t < TCAP && D->t < TCAP) {
        /* a coarse patch of water seen through (what is under it shows at the corner A's pixel only): the pixels' colours as the loop below makes
           them (the cover, fire and ambient are A's for all of them, set once, and the weights are constants), without its tests for sky and mixes */
        tint_setup(A);
#pragma GCC unroll 4
        for (int jj = 0; jj < S; jj++)
#pragma GCC unroll 4
            for (int ii = 0; ii < S; ii++) {
                int i = i0 + ii, j = j0 + jj;
                int wa = (S - ii) * (S - jj), wb = ii * (S - jj), wc = (S - ii) * jj, wd = ii * jj;
                int t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> (2 * LS);
                int pu = (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> (2 * LS),
                    pv = (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> (2 * LS);
                uint16_t col = tinted_body(A, pu, pv, t);
                if (ii + jj == 0) col = blend565(A->under, col, A->wa);
                if (cmask) col = mob_px(i, j, t, col, cmask);
                if (part) plot_part(fb, i, j, col); else plot(fb, i, j, col);
            }
        return;
    }
    for (int jj = 0; jj < S; jj++)
        for (int ii = 0; ii < S; ii++) {
            int i = i0 + ii, j = j0 + jj, t;
            uint16_t col;
            const samp_t *Q = ii ? B : C;                  /* (the far corner of the edge a ray midway between corners lies on) */
            const bool eq2 = LK_EDGE2 && !flat && !map && S == 2 && ii + jj == 1 && edge_eq(A, Q);   /* (not flat, but this ray's edge is) */
            const bool lerp_e = eq2 && (A->k != Q->k || A->wd != Q->wd || A->wu != Q->wu || A->wk != Q->wk);
            if (ii == 0 && jj == 0) { col = A->key ? color_of(A) : A->t < TCAP ? miss_fog(A->t) : sky_row[j]; t = A->t; }
            else if ((flat || eq2) && !A->key) { col = A->t < TCAP ? miss_fog(A->t) : sky_row[j]; t = A->t; }
            else if (flat || eq2) {
                int wa = (S - ii) * (S - jj), wb = ii * (S - jj), wc = (S - ii) * jj, wd = ii * jj;
                t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> (2 * LS);
                int pu = (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> (2 * LS),
                    pv = (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> (2 * LS);
                if (lerp || lerp_e) {
                    samp_t m = *A;
                    int k = A->k * wa + B->k * wb + C->k * wc + D->k * wd, f = ((k & (S * S - 1)) << 4) >> (2 * LS);
                    m.k = (k >> (2 * LS)) + (f > ((i * 7 + j * 13) & 15));   /* (k has 32 steps: the part between two goes to one or the other by a dither) */
                    m.wd = (uint8_t)((A->wd * wa + B->wd * wb + C->wd * wc + D->wd * wd) >> (2 * LS));
                    m.wk = (uint8_t)((A->wk * wa + B->wk * wb + C->wk * wc + D->wk * wd) >> (2 * LS));
                    m.wu = (uint8_t)((A->wu * wa + B->wu * wb + C->wu * wc + D->wu * wd) >> (2 * LS));
                    col = tinted(&m, pu, pv, t);
                } else col = tinted(A, pu, pv, t);
                if (mixpo) {                         /* water of another look at a corner: its colour fades in, not steps */
                    uint16_t cb = tinted(B, pu, pv, t), cc = tinted(C, pu, pv, t), cd = tinted(D, pu, pv, t);
                    col = blend565(blend565(col, cb, ii * 32 / S), blend565(cc, cd, ii * 32 / S), jj * 32 / S);
                }
                int a = clear ? (wA * wa + wB * wb + wC * wc + wD * wd) >> (2 * LS) : 32;
                if (a < 32) {                    /* what is under it, between the corners */
                    uint16_t ua = A->wa < 32 ? A->under : col, ub = B->wa < 32 ? B->under : col;   /* (a corner that was opaque: the water's own colour) */
                    uint16_t uc = C->wa < 32 ? C->under : col, ud = D->wa < 32 ? D->under : col;
                    uint16_t un = blend565(blend565(ua, ub, ii * 32 / S), blend565(uc, ud, ii * 32 / S), jj * 32 / S);
                    col = blend565(un, col, a);
                }
            } else {
                samp_t s;
                trace_call(i, j, map, &s);
                col = s.key ? color_of(&s) : s.t < TCAP ? miss_fog(s.t) : sky_row[j];
                t = s.t;
            }
            if ((mark || cl_cell) && t >= TCAP) {                    /* the sky: the moon and stars, the clouds over them, then a pillar */
                int al = 0, mx = 0;
                if (cl_cell) {
                    int wa = (S - ii) * (S - jj), wb = ii * (S - jj), wc = (S - ii) * jj, wd = ii * jj;
                    al = (cat[ci] * wa + cat[ci + cs] * wb + cab[ci] * wc + cab[ci + cs] * wd) >> (2 * LS);
                    if (al) mx = (cmt[ci] * wa + cmt[ci + cs] * wb + cmb[ci] * wc + cmb[ci + cs] * wd) >> (2 * LS);
                }
                col = sky_over(i, j, col, mark, al, mx);
            }
            if (cmask) col = mob_px(i, j, t, col, cmask);
            if (part) plot_part(fb, i, j, col); else plot(fb, i, j, col);   /* part: a constant */
        }
}

#if LK_GOV
/* Level 13: the 2x2 rays (i0, j0) to (i0 + 1, j0 + 1) of a cell that splits, in the colour of the one ray A traced at their top left corner. */
static inline __attribute__((always_inline)) void quad(uint16_t *fb, int i0, int j0, int ci, const samp_t *A, unsigned rmask, bool part,
                                                       const uint8_t *cat, const uint8_t *cmt, const uint8_t *cab, const uint8_t *cmb)
{
    unsigned cmask = 0;
    for (int k = 0; rmask && k < nvis; k++)
        if ((rmask & (1u << k)) && vis[k].ii1 > i0 && vis[k].ii0 < i0 + 2) cmask |= 1u << k;
    const int t = A->t;
    uint16_t col = A->key ? color_of(A) : t < TCAP ? miss_fog(t) : sky_row[j0];
    if (t >= TCAP) {
        bool mark = sky_any;
        if (mark && !pl_any) mark = sky_ci[i0] != 0 || sky_ci[i0 + 1] != 0;
        int al = 0, mx = 0;
        if (cl_on) {
            al = (cat[ci] + cat[ci + 1] + cab[ci] + cab[ci + 1] + 2) >> 2;
            if (al) mx = (cmt[ci] + cmt[ci + 1] + cmb[ci] + cmb[ci + 1] + 2) >> 2;
        }
        if (mark || al || pl_any) col = sky_over(i0, j0, col, mark, al, mx);
    }
    if (cmask) {                                        /* a creature or a thing in hand: at the rays' own size */
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 2; x++) {
                uint16_t c = mob_px(i0 + x, j0 + y, t, col, cmask);
                if (part) plot_part(fb, i0 + x, j0 + y, c); else plot(fb, i0 + x, j0 + y, c);
            }
    } else plot4(fb, i0, j0, col, part);
}
#endif

#if !LK_COARSE
/* One row of grid cells: the corners in top_row and bot_row, the pixels between them. */
static inline __attribute__((always_inline)) void grid_row(uint16_t *fb, int gj, const samp_t *top_row, const samp_t *bot_row,
                                                           unsigned rmask, bool map, bool part)
{
    uint8_t swt[RW / G + 1], swb[RW / G + 1];       /* water's clearness at the corners, spread over ~5 corners (a drop in the floor fades, not steps) */
    uint8_t wsp[RW / G + 1 + 4];                    /* both rows' clearness at each corner, the ends repeated twice: the five taps (weights 1 2 2 2 1) are then plain reads */
    for (int n = 0; n <= RW / G; n++) wsp[n + 2] = (uint8_t)(top_row[n].wa + bot_row[n].wa);
    wsp[0] = wsp[1] = wsp[2]; wsp[RW / G + 3] = wsp[RW / G + 4] = wsp[RW / G + 2];
    for (int gi = 0; gi <= RW / G; gi++)
        swt[gi] = swb[gi] = (uint8_t)((wsp[gi] + 2 * (wsp[gi + 1] + wsp[gi + 2] + wsp[gi + 3]) + wsp[gi + 4]) >> 4);   /* (weights sum 8; two rows) */
    const uint8_t *cat = 0, *cab = 0, *cmt = 0, *cmb = 0;   /* the clouds at the corners (top row, bottom row) */
    if (cl_on) { cl_corners(gj * G, &cat, &cmt); cl_corners(gj * G + G, &cab, &cmb); }
    for (int gi = 0; gi < RW / G; gi++)
        cell(fb, G, LG2, GOV_LVL, false, gi * G, gj * G, gi, 1, &top_row[gi], &top_row[gi + 1], &bot_row[gi], &bot_row[gi + 1],
             swt[gi], swt[gi + 1], swb[gi], swb[gi + 1], rmask, map, part, cat, cmt, cab, cmb);
}
#else
/* The coarse grid (LK_COARSE): corners every CG = 2 G rays. A row of coarse cells holds the corners of its top and bottom lines
   (every second entry of the two row buffers; the entries between them, the edges' middles, are traced when a cell next to
   them splits, and marked untraced, t < 0, until then). A coarse cell whose four corners share a face, a light and a block that
   is not water or a plant (flat4) is filled from them alone; any other splits into four cells of G rays, which trace what they
   always did: the edges' middles, the centre and the middle of the left and right edges, then flat cells interpolate, others
   trace their inner rays. */
#ifndef LK_L4MASK
#define LK_L4MASK (7u << 8 | 1u << 30 | 1u << 31)   /* the key bits that are light only (level, cloud shadow, torch; the sun shadow, bit 27, below): corners that differ in no others are one face, and the cell blends the light */
#endif
static inline bool flat4(const samp_t *A, const samp_t *B, const samp_t *C, const samp_t *D, bool outer, const int gl0)
{
#if LK_FOVEA_PATCH
    /* (the outer band: the governor's level 5, any four hits of alike depth are one patch; not water or a swaying plant, whose frames change the picture past the rectangles a sway marks dirty: marches frame 727) */
    const int gl = outer && gl0 < 5 && A->key && B->key && C->key && D->key && A->b != WATER && B->b != WATER && C->b != WATER && D->b != WATER
                   && !((bflag[A->b] | bflag[B->b] | bflag[C->b] | bflag[D->b]) & F_CROSS) ? 5 : gl0;
#else
    const int gl = gl0; (void)outer;
#endif
    /* (the governor's resolution step: 0 is the full picture, 4 a shadow's edge does not split a cell, 5 to 7 flat wherever the depths are alike) */
    const unsigned ign = (unsigned)(LK_L4MASK | 1u << 27) | (gl >= 5 ? ~0u : 0u);   /* (key bits that may differ: light, a sun shadow; from 5 all of them) */
    if ((((unsigned)(A->key ^ B->key) | (unsigned)(A->key ^ C->key) | (unsigned)(A->key ^ D->key)) & ~ign) != 0) return false;
    if (gl < 4) { int n27 = ((A->key >> 27) & 1) + ((B->key >> 27) & 1) + ((C->key >> 27) & 1) + ((D->key >> 27) & 1); if (n27 == 2) return false; }   /* (a sun shadow's edge across the cell, two against two: the cell splits; one against three it blends, the odd corner's spot) */
    if (A->key != B->key || A->key != C->key || A->key != D->key) { if (!A->key || !B->key || !C->key || !D->key) return false; }
    if (gl >= 5 && A->key && B->key && C->key && D->key) {          /* last resorts: any four hits at alike depths (the deepest within 1/8, 1/4 or 1/2 more than the nearest) are one patch of A's block */
        int tl = A->t < B->t ? A->t : B->t, th = A->t > B->t ? A->t : B->t;
        if (C->t < tl) tl = C->t;
        if (C->t > th) th = C->t;
        if (D->t < tl) tl = D->t;
        if (D->t > th) th = D->t;
        return th < TCAP && th * 8 <= tl * (gl == 5 ? 9 : gl == 6 ? 10 : 12);
    }
    if (!A->key) return (A->t >= TCAP) == (B->t >= TCAP) && (A->t >= TCAP) == (C->t >= TCAP) && (A->t >= TCAP) == (D->t >= TCAP);   /* (sky and fog misses never share a patch) */
    if (!((gl >= 3 || (A->b != WATER && !(bflag[A->b] & F_CROSS))) && A->t < TCAP && B->t < TCAP && C->t < TCAP && D->t < TCAP)) return false;
    int tx = A->t > B->t ? A->t : B->t; if (C->t > tx) tx = C->t; if (D->t > tx) tx = D->t;
    if (gl < 1 && tx > LK_FLAT_FAR * ONE) return false;                   /* (near the camera a texel is many pixels: a corner's miss shows; measured on 60 frames: no guard 0.49% of pixels visibly off and 6209 rays a frame, 8 blocks 0.44% and 6304, 6 blocks 0.40% and 6408) */
    return true;
}

static inline __attribute__((always_inline)) int wat(const samp_t *row, int n)   /* a corner's clearness; an edge's middle not traced is the mean of its two sides */
{
    return row[n].t >= 0 ? row[n].wa : (row[n - 1].wa + row[n + 1].wa + 1) >> 1;
}

#if FINE_ON && LK_FINE_GOV
#define FINE_GOV_BOX(k, gc) ((k) * CG >= FRX0 && ((k) + 1) * CG <= FRX1 && (gc) * CG >= FRY0 && ((gc) + 1) * CG <= FRY1)   /* (the coarse cell is in the patch's box) */
#else
#define FINE_GOV_BOX(k, gc) 0
#endif

#define COARSE_K0 0
#define COARSE_K1 (RW / CG)

static inline __attribute__((always_inline)) void coarse_row(uint16_t *fb, int gc, samp_t *top_row, samp_t *bot_row, unsigned rmask, bool map, bool part)
{
    enum { NC = RW / CG, NF = RW / G };
    const int k0 = COARSE_K0, k1 = COARSE_K1;                    /* (the shipping copy draws the whole row: constants) */
    const int ja = gc * CG, jb = ja + G, jc = ja + CG;           /* the rays' lines: top, middle, bottom */
    uint8_t split[NC];
#if FINE_ON && LK_FINE_GOV
    int8_t gl[NC];                                               /* the resolution step of each coarse cell (the governor's, or the centre patch's under LK_FINE_GOV) */
    uint8_t gk[NC];                                              /* 1: the cell is in the patch's box (not the outer band) */
#define GLK(k) gl[k]
#define GKK(k) gk[k]
#else
#define GLK(k) GOV_LVL
#define GKK(k) 0
#endif
    for (int k = k0 > 2 ? k0 - 2 : 0; k < (k1 + 2 < NC ? k1 + 2 : NC); k++) {   /* (a slice: the two cells each side too, the clearness taps below read their middles) */
        const int ex = 2 * k + 1 - NC, fy = 2 * gc + 1 - RH / CG;           /* (the cell from the centre, in half cells: outer when its ellipse is past LK_FOVEA_R percent) */
#if FINE_ON && LK_FINE_GOV
        gk[k] = FINE_GOV_BOX(k, gc);
        gl[k] = (int8_t)(gk[k] && gov_patch && GOV_LVL > LK_FINE_RES ? LK_FINE_RES : GOV_LVL);
#endif
        const bool outer = (ex * ex * (RH / CG) * (RH / CG) + fy * fy * NC * NC) * 100 > LK_FOVEA_R * NC * NC * (RH / CG) * (RH / CG);
        split[k] = map || !flat4(&top_row[2 * k], &top_row[2 * k + 2], &bot_row[2 * k], &bot_row[2 * k + 2], outer && !GKK(k), GLK(k));
        ST(C4);
        if (!split[k]) ST(F4); else if (!map) ST_WHY(S4, &top_row[2 * k], &top_row[2 * k + 2], &bot_row[2 * k], &bot_row[2 * k + 2]);
        if (split[k]) {
#ifdef LK_STATS
            { const samp_t *a = &top_row[2 * k], *b = &top_row[2 * k + 2], *c = &bot_row[2 * k], *d = &bot_row[2 * k + 2]; STADD(E4_MIDS, 4); STADD(E4_SKIP, st_eq(a, b) + st_eq(c, d) + st_eq(a, c) + st_eq(b, d)); }
#endif
            if (top_row[2 * k + 1].t < 0) {
                if (LK_EDGE4 && !map && edge_eq4(&top_row[2 * k], &top_row[2 * k + 2], GLK(k))) mid_samp(&top_row[2 * k], &top_row[2 * k + 2], &top_row[2 * k + 1]);
                else trace_call(k * CG + G, ja, map, &top_row[2 * k + 1]);
            }
            if (bot_row[2 * k + 1].t < 0 && GLK(k) < 9) {   /* (level 13 uses the top middle only: the bottom one is the next row's) */
                if (LK_EDGE4 && !map && edge_eq4(&bot_row[2 * k], &bot_row[2 * k + 2], GLK(k))) mid_samp(&bot_row[2 * k], &bot_row[2 * k + 2], &bot_row[2 * k + 1]);
                else trace_call(k * CG + G, jc, map, &bot_row[2 * k + 1]);
            }
        }
    }
    uint8_t sw[NF + 1];                                          /* water's clearness at the corners, spread over ~5 corners (a drop in the floor fades, not steps) */
    {
        uint8_t wsp[NF + 1 + 4];                                 /* both lines' clearness at each corner, the ends repeated twice: the five taps (weights 1 2 2 2 1) are then plain reads */
        int lo = 64;
        for (int n = 0; n <= NF; n++) { int w = wat(top_row, n) + wat(bot_row, n); wsp[n + 2] = (uint8_t)w; if (w < lo) lo = w; }
        if (lo >= 64) memset(sw, 32, sizeof sw);                 /* (no water: 32 everywhere) */
        else {
            wsp[0] = wsp[1] = wsp[2]; wsp[NF + 3] = wsp[NF + 4] = wsp[NF + 2];
            for (int n = 0; n <= NF; n++) sw[n] = (uint8_t)((wsp[n] + 2 * (wsp[n + 1] + wsp[n + 2] + wsp[n + 3]) + wsp[n + 4]) >> 4);   /* (weights sum 8; two lines) */
        }
    }
    const uint8_t *cat = 0, *cab = 0, *cmt = 0, *cmb = 0;       /* the clouds at the corners (top line, bottom line), and the middle line's: the mean of the two */
    uint8_t mal[NF + 1], mmx[NF + 1];
    bool mready = false;
    if (cl_on) { cl_corners(ja, &cat, &cmt); cl_corners(jc, &cab, &cmb); }
    samp_t Mc[3];                                                /* the middle line's corners of a split cell: left, centre, right */
    bool mv = false;                                             /* Mc[2] is the right edge of the cell before, the next one's left */
    for (int k = k0; k < k1; k++) {
        if (!split[k]) {
            cell_outer[CORE] = LK_OUTER_CHEAP && ((2 * k + 1 - NC) * (2 * k + 1 - NC) * (RH / CG) * (RH / CG) + (2 * gc + 1 - RH / CG) * (2 * gc + 1 - RH / CG) * NC * NC) * 100 > LK_FOVEA_R * NC * NC * (RH / CG) * (RH / CG);
            cell(fb, CG, LG2 + 1, GLK(k), true, k * CG, ja, 2 * k, CG / G, &top_row[2 * k], &top_row[2 * k + 2], &bot_row[2 * k], &bot_row[2 * k + 2],
                 GLK(k) >= 3 ? sw[2 * k] : 32, GLK(k) >= 3 ? sw[2 * k + 2] : 32, GLK(k) >= 3 ? sw[2 * k] : 32, GLK(k) >= 3 ? sw[2 * k + 2] : 32, rmask, map, part, cat, cmt, cab, cmb);
            mv = false;
            continue;
        }
        const samp_t *cA = &top_row[2 * k], *cB = &top_row[2 * k + 2], *cC = &bot_row[2 * k], *cD = &bot_row[2 * k + 2];
#if LK_GOV
        if (GLK(k) >= 9) {                                        /* level 13: four quads of one ray each: this cell's corner, its top middle, its left middle, its centre */
            trace_call(k * CG, jb, map, &Mc[0]);
            trace_call(k * CG + G, jb, map, &Mc[1]);
            mv = false;
            if (cl_on && !mready) { for (int n = 0; n <= NF; n++) { mal[n] = (uint8_t)((cat[n] + cab[n] + 1) >> 1); mmx[n] = (uint8_t)((cmt[n] + cmb[n] + 1) >> 1); } mready = true; }
            const samp_t *qs[4] = {cA, &top_row[2 * k + 1], &Mc[0], &Mc[1]};
            for (int b = 0; b < 2; b++)
                for (int a = 0; a < 2; a++) {
                    int n = 2 * k + a;
                    quad(fb, n * G, ja + b * G, n, qs[2 * b + a], rmask, part, b ? mal : cat, b ? mmx : cmt, b ? cab : mal, b ? cmb : mmx);
                }
            (void)cB; (void)cC; (void)cD;
            continue;
        }
#endif
        if (mv) Mc[0] = Mc[2];
        else if (LK_EDGE4 && !map && edge_eq4(cA, cC, GLK(k))) mid_samp(cA, cC, &Mc[0]);
        else trace_call(k * CG, jb, map, &Mc[0]);
        trace_call(k * CG + G, jb, map, &Mc[1]);
        if (LK_EDGE4 && !map && edge_eq4(cB, cD, GLK(k))) mid_samp(cB, cD, &Mc[2]);
        else trace_call(k * CG + CG, jb, map, &Mc[2]);
        mv = true;
        if (cl_on && !mready) { for (int n = 0; n <= NF; n++) { mal[n] = (uint8_t)((cat[n] + cab[n] + 1) >> 1); mmx[n] = (uint8_t)((cmt[n] + cmb[n] + 1) >> 1); } mready = true; }
        const samp_t *ln[3][3] = {{&top_row[2 * k], &top_row[2 * k + 1], &top_row[2 * k + 2]}, {&Mc[0], &Mc[1], &Mc[2]},
                                  {&bot_row[2 * k], &bot_row[2 * k + 1], &bot_row[2 * k + 2]}};
        for (int b = 0; b < 2; b++)
            for (int a = 0; a < 2; a++) {
                int n = 2 * k + a;
                cell(fb, G, LG2, GLK(k), false, n * G, ja + b * G, n, 1, ln[b][a], ln[b][a + 1], ln[b + 1][a], ln[b + 1][a + 1],
                     sw[n], sw[n + 1], sw[n], sw[n + 1], rmask, map, part,
                     b ? mal : cat, b ? mmx : cmt, b ? cab : mal, b ? cmb : mmx);
            }
    }
}
#endif

#if FINE_ON
/* The rays cell() marked, traced again at each of their four pixels (ray rows ja..jb of this strip): a pixel redrawn only on a dry solid hit; a miss,
   water, a plant, the sky and anything a creature or a region's wall lays over keep the picture cell() drew. */
static __attribute__((noinline)) void fine_pass(uint16_t *fb, int ja, int jb)
{
#if LK_FINE_GOV && LK_GOV
    const uint32_t w0 = gov_w[CORE];                           /* (the patch's retraced rays are priced apart, gov_pcw: the model's ray counts are the picture's) */
#endif
    for (int jr = ja > FRY0 ? ja : FRY0; jr < (jb < FRY1 ? jb : FRY1); jr++) {
        uint64_t bits = fine_bits[jr - FRY0];
        if (!bits) continue;
        unsigned vm = 0;
        for (int k = 0; k < nvis; k++)
            if (vis[k].jj1 > jr - 1 && vis[k].jj0 < jr + 2) vm |= 1u << k;
        for (; bits; bits &= bits - 1) {
            const int ir = FRX0 + __builtin_ctzll(bits);
            bool skip = false;
            for (int k = 0; vm && k < nvis; k++)
                if ((vm & (1u << k)) && vis[k].ii1 > ir - 1 && vis[k].ii0 < ir + 2) skip = true;
            if (skip) continue;
#if LK_FINE_DIAG
            {   /* two traces for the four pixels (the top-left and the bottom-right); the other two take the colour of the one in their column */
                uint16_t cv[2]; bool ok[2];
                for (int d = 0; d < 2; d++) {
                    const int y = 2 * jr + d, x = 2 * ir + d;
                    samp_t s;
                    ok[d] = false;
                    if (VY + y < plot_y0 || VY + y >= plot_y1) continue;
                    const float a = cam.tv * (1.0f - (2.0f * (float)y + 1.0f) * (1.0f / LK_VIEW_H));
                    trace_ab(ir, jr, a, cam.th * ((2.0f * (float)x + 1.0f) * (1.0f / LK_VIEW_W) - 1.0f), false, true, &s);
                    if (!s.key || s.t >= TCAP || s.wa < 32 || s.b == WATER || (bflag[s.b] & F_CROSS)) continue;
                    tint_setup(&s);
                    cv[d] = tinted_body(&s, s.u, s.v, s.t); ok[d] = true;
                }
                for (int dy = 0; dy < 2; dy++) {
                    const int y = 2 * jr + dy;
                    if (VY + y < plot_y0 || VY + y >= plot_y1) continue;
                    uint16_t *row = fb + (VY + y) * SCREEN_W + VX;
                    for (int dx = 0; dx < 2; dx++) if (ok[dx]) row[2 * ir + dx] = cv[dx];
                }
            }
#else
            for (int dy = 0; dy < 2; dy++) {
                const int y = 2 * jr + dy;
                if (VY + y < plot_y0 || VY + y >= plot_y1) continue;
                const float a = cam.tv * (1.0f - (2.0f * (float)y + 1.0f) * (1.0f / LK_VIEW_H));
                uint16_t *row = fb + (VY + y) * SCREEN_W + VX;
                for (int dx = 0; dx < 2; dx++) {
                    const int x = 2 * ir + dx;
                    samp_t s;
                    trace_ab(ir, jr, a, cam.th * ((2.0f * (float)x + 1.0f) * (1.0f / LK_VIEW_W) - 1.0f), false, true, &s);
                    if (!s.key || s.t >= TCAP || s.wa < 32 || s.b == WATER || (bflag[s.b] & F_CROSS)) continue;
                    tint_setup(&s);
                    row[x] = tinted_body(&s, s.u, s.v, s.t);
                }
            }
#endif
        }
    }
#if LK_FINE_GOV && LK_GOV
    gov_w[CORE] = w0;
#endif
}
#endif

/* map: a constant, so the usual view has no test of it per ray. */
static inline __attribute__((always_inline)) void rows(uint16_t *fb, int y0, int y1, bool map)
{
#if LK_COARSE
    const int ch = LK_SCALE * CG;                               /* pixels per row of coarse cells */
    const int gstep = CG;
#else
    const int ch = LK_SCALE * G;                                /* pixels per grid row */
    const int gstep = G;
#endif
    int gj0 = (y0 - VY) / ch, gj1 = (y1 - VY + ch - 1) / ch;
    if (gj0 < 0) gj0 = 0;
    if (gj1 > RH / gstep) gj1 = RH / gstep;
    if (gj0 >= gj1) return;
    plot_y0 = y0; plot_y1 = y1;
#if FINE_ON
    for (int j = gj0 * gstep > FRY0 ? gj0 * gstep : FRY0; j < (gj1 * gstep < FRY1 ? gj1 * gstep : FRY1); j++) fine_bits[j - FRY0] = 0;
#endif
    pc_sync(rgen + world_ver * 0x9E3779B1u);

    const int core = CORE;
    sm_uses[core] = sm_current();
    samp_t (*row_buf)[RW / G + 1] = row_bufs[core];
    samp_t *top_row = row_buf[0], *bot_row = row_buf[1];
    if (cont_gens[core] == rgen && cont_gjs[core] == gj0) { top_row = row_buf[cont_ats[core]]; bot_row = row_buf[cont_ats[core] ^ 1]; }   /* the strip above traced it */
    else
#if LK_COARSE
        for (int k = 0; k <= RW / CG; k++) { trace_call(k * CG, gj0 * CG, map, &top_row[2 * k]); if (k < RW / CG) top_row[2 * k + 1].t = -1; }
#else
        for (int gi = 0; gi <= RW / G; gi++) trace_call(gi * G, gj0 * G, map, &top_row[gi]);
#endif

    for (int gj = gj0; gj < gj1; gj++) {
        bool part = VY + gj * ch < y0 || VY + (gj + 1) * ch > y1;   /* (strips start and end on grid rows) */
#if LK_COARSE
        for (int k = 0; k <= RW / CG; k++) { trace_call(k * CG, (gj + 1) * CG, map, &bot_row[2 * k]); if (k < RW / CG) bot_row[2 * k + 1].t = -1; }
#else
        for (int gi = 0; gi <= RW / G; gi++) trace_call(gi * G, (gj + 1) * G, map, &bot_row[gi]);
#endif
        unsigned rmask = 0;
        for (int k = 0; k < nvis; k++)
            if (vis[k].jj1 > gj * gstep && vis[k].jj0 < (gj + 1) * gstep) rmask |= 1u << k;
#if LK_COARSE
#define GRID_ROW(part_) coarse_row(fb, gj, top_row, bot_row, rmask, map, part_)
#else
#define GRID_ROW(part_) grid_row(fb, gj, top_row, bot_row, rmask, map, part_)
#endif
#ifdef LK_SPLIT
        GRID_ROW(part);   /* (one copy: part is only a test per pixel; two copies were 4 KB more of the hot code) */
#else
        if (part) GRID_ROW(true);
        else GRID_ROW(false);
#endif
#undef GRID_ROW
        samp_t *tmp = top_row; top_row = bot_row; bot_row = tmp;
    }
    cont_gens[core] = rgen; cont_gjs[core] = gj1; cont_ats[core] = top_row == row_buf[0] ? 0 : 1;
#if FINE_ON
    if (!map) fine_pass(fb, gj0 * gstep, gj1 * gstep);
#endif
    g_gfx.px += (uint32_t)(LK_VIEW_W * (gj1 - gj0) * ch);
}

#ifdef LK_SPLIT
static __attribute__((noinline, cold)) void rows_map(uint16_t *fb, int y0, int y1) { rows(fb, y0, y1, true); }
#endif

#ifndef LK_SMOOTH
#define LK_SMOOTH 1                        /* after the rows are drawn, at the sky's edge a ray's corner pixel takes the other side's colour where two of its sides are on that side (Scale2x on sky or not): slanted edges step by 1 pixel */
#endif
#if LK_SMOOTH
/* Only the edge between the sky and anything else: a ray is sky when it has its row's sky colour (a cloud or a star counts as a thing). */
LK_HOT static void smooth_rows(uint16_t *fb, int y0, int y1)
{
    static uint16_t line[NCORES][3][RW];          /* the rays' colours of the row above, this row, the row below, as drawn (fb is changed in place) */
    static uint8_t sky[NCORES][3][RW];
    uint16_t *up = line[CORE][0], *cur = line[CORE][1], *dn = line[CORE][2];
    uint8_t *us = sky[CORE][0], *cs = sky[CORE][1], *ds = sky[CORE][2];
    const int j0 = (y0 - VY + 1) / 2, j1 = (y1 - VY) / 2;
    if (j0 >= j1) return;
    int un = 0, cn = 0, dnn;                      /* sky rays in each of the three rows */
    for (int i = 0; i < RW; i++) {
        up[i] = cur[i] = fb[(VY + 2 * j0) * SCREEN_W + VX + 2 * i];
        cn += us[i] = cs[i] = cur[i] == sky_row[j0];
    }
    un = cn;
    for (int j = j0; j < j1; j++) {
        const int jn = j + 1 < j1 ? j + 1 : j;
        dnn = 0;
        for (int i = 0; i < RW; i++) {
            dn[i] = fb[(VY + 2 * jn) * SCREEN_W + VX + 2 * i];
            dnn += ds[i] = dn[i] == sky_row[jn];
        }
        const int n = un + cn + dnn;
        if (n != 0 && n != 3 * RW) {              /* (no edge of the sky in a row with no sky round it, or nothing else) */
            uint16_t *p = fb + (VY + 2 * j) * SCREEN_W + VX, *q = p + SCREEN_W;
            for (int i = 0; i < RW; i++) {
                if (i && i + 4 < RW) {            /* 4 rays at once: the same flag all round them, nothing to smooth */
                    uint32_t w, wu, wd, wl, wr;
                    __builtin_memcpy(&w, cs + i, 4); __builtin_memcpy(&wu, us + i, 4); __builtin_memcpy(&wd, ds + i, 4);
                    __builtin_memcpy(&wl, cs + i - 1, 4); __builtin_memcpy(&wr, cs + i + 1, 4);
                    if (w == wu && w == wd && w == wl && w == wr) { i += 3; continue; }
                }
                const int l = i ? i - 1 : 0, r = i + 1 < RW ? i + 1 : i;
                const int e = cs[i], a = us[i], d = ds[i], c = cs[l], b = cs[r];
                if (a == e && d == e && b == e && c == e) continue;
                if (c == a && c != d && a != b && a != e) p[2 * i] = up[i];
                if (a == b && a != c && b != d && b != e) p[2 * i + 1] = cur[r];
                if (d == c && d != b && c != a && c != e) q[2 * i] = cur[l];
                if (b == d && b != a && d != c && d != e) q[2 * i + 1] = dn[i];
            }
        }
        uint16_t *t = up; up = cur; cur = dn; dn = t;
        uint8_t *ts = us; us = cs; cs = ds; ds = ts;
        un = cn; cn = dnn;
    }
}
/* A ray looks no farther than its own cell's row, and the rectangles and strips redrawn start and end on such rows
   (render_row_h), so a part redrawn alone gives the same pixels as the whole view (build/cores, build/headless-lk). */
static void smooth_view(uint16_t *fb, int y0, int y1)
{
    const int h = LK_SCALE * (LK_COARSE ? CG : G);
    for (int y = y0, n; y < y1; y = n) {
        n = VY + ((y - VY) / h + 1) * h;
        smooth_rows(fb, y, n < y1 ? n : y1);
    }
}
#endif

LK_HOT void render_rows(uint16_t *fb, int y0, int y1)
{
#ifdef LK_SPLIT
    if (cam.map) rows_map(fb, y0, y1); else rows(fb, y0, y1, false);
#else
    if (cam.map) rows(fb, y0, y1, true); else rows(fb, y0, y1, false);
#endif
#if LK_SMOOTH
    smooth_view(fb, y0, y1);
#endif
}


/* While moving water is in view, its texture's step: the view redraws as it moves. */
uint32_t render_water_sig(void) { return flow_drawn ? (wanim & 7) + 1 : 0; }

#ifdef LK_STATS
/* The counts of all cores summed; names[i] goes with out[i]. */
int render_stats(uint32_t *out, const char *const **names)
{
    for (int i = 0; i < ST_N; i++) { out[i] = 0; for (int c = 0; c < NCORES; c++) out[i] += st_n[c][i]; }
    *names = st_names;
    return ST_N;
}
#endif

int render_row_h(void)
{
#if !LK_SMOOTH
    return 1;
#else
    return LK_SCALE * (LK_COARSE ? CG : G);
#endif
}

size_t render_ram(void)
{
#if FINE_ON
    const size_t fine_ram = sizeof fine_bits;
#else
    const size_t fine_ram = 0;
#endif
    return fine_ram + sizeof fx + sizeof fxg + sizeof pl_c + sizeof pl_top + sizeof pl_bot + sizeof pl_a + sizeof pl_any + sizeof tex + sizeof tex_pal + sizeof tex_off + sizeof tex_n + sizeof tex_end + sizeof look_po + sizeof farm_x + sizeof farm_y + sizeof farm_z + sizeof farm_t + sizeof farm_ver + sizeof wet_k + sizeof cl_on + sizeof cl_shade + sizeof cl_ox + sizeof cl_oz + sizeof cl_lit + sizeof cl_dark + sizeof cl_al + sizeof cl_mx + sizeof cl_gen + sizeof cl_j + sizeof crackm + sizeof cutm + sizeof leaf_gap + sizeof vis + sizeof fixed_pool + sizeof fixed_at + sizeof gen_px + sizeof back_px + sizeof side_px +
#ifdef LK_COOP
        sizeof step_px + sizeof held_px + sizeof raft_px + sizeof peer_now +
#endif
        sizeof heart_px + sizeof drop_px + sizeof puff_px + sizeof cam + sizeof wlcs +
           sizeof row_bufs + sizeof sky_row + sizeof wx_t + sizeof wx_mask + sizeof wx_rows + sizeof wx_masked + sizeof wx_on + sizeof wx_snow + sizeof hemi_nows + sizeof tint_nows + sizeof fog_nows + sizeof pcells + sizeof pc_gens + sizeof aomemo + sizeof gov_lvl + sizeof gov_far + sizeof far_fog + GOV_RAM + sizeof sm_tab + sizeof sm_hi + sizeof smh + sizeof sm + sizeof sm_uses + sizeof ping;
}

void render_init(void) { tex_init(); sprites_init(); }

uint16_t blend565_(uint16_t c, uint16_t sc, int f) { return blend565(c, sc, f); }
