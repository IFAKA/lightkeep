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
 * The eye is the player's, or the selfie camera's or a photo's (photo.c), which
 * also puts the player in the picture as one more sprite. The camera's map view
 * is isometric: every ray goes the same way from its own point of the picture's
 * plane, and only the cells of a box are drawn (a piece of world cut out, its
 * cut sides lit by the sky). A ray starts where it enters the box.
 *
 * Mobs are camera-facing sprites drawn in the same pass: a pixel shows the
 * nearest mob whose rectangle covers it if the mob is nearer than the world
 * there (the ray parameter t is the camera-space depth, so no depth buffer).
 */
#include "lightkeep.h"

#define G   LK_ADAPT
#define LG2 (G == 1 ? 0 : G == 2 ? 1 : G == 4 ? 2 : 3)

#if RW % LK_ADAPT || RH % LK_ADAPT || (LK_ADAPT & (LK_ADAPT - 1))
#error "LK_ADAPT must be a power of two dividing the ray grid"
#endif
#if LK_VIEW_W > SCREEN_W || LK_VIEW_H > SCREEN_H || LK_VIEW_W % LK_SCALE || LK_VIEW_H % LK_SCALE
#error "LK_VIEW_W/H must fit the screen and be multiples of LK_SCALE"
#endif

#define DEEP   RGB565(24, 52, 96)          /* fog colour under water (the water, deeper) */

uint8_t  tex[NBLOCK - 1][4][8][8];         /* [block - 1][face: x, top, bottom, z][v from the bottom][u]: an index into the block's palette */
uint16_t tex_pal[TEX_PAL];                 /* the blocks' palettes, each a run from tex_off (a block has 256 texels: 256 colours at most) */
uint16_t tex_off[NBLOCK - 1];
static uint16_t tex_n[NBLOCK - 1], tex_end;   /* colours in each palette; the pool used up to tex_end */

/* Keep only the colours block b's texels use (texel `keep`, being rewritten, counts as unused). */
static void tex_trim(int b, int keep)
{
    uint8_t *t = &tex[b][0][0][0], map[256];
    uint16_t *p = &tex_pal[tex_off[b]];
    uint8_t used[32] = {0};
    for (int i = 0; i < 256; i++) if (i != keep) used[t[i] >> 3] |= (uint8_t)(1 << (t[i] & 7));
    int n = 0;
    for (int c = 0; c < tex_n[b]; c++) if (used[c >> 3] >> (c & 7) & 1) { map[c] = (uint8_t)n; p[n++] = p[c]; }
    for (int i = 0; i < 256; i++) t[i] = i == keep ? 0 : map[t[i]];
    tex_n[b] = (uint16_t)n;
}

/* Every palette trimmed and packed to the front of the pool, in their order. */
static void tex_compact(void)
{
    uint16_t at = 0;
    uint8_t moved[NBLOCK - 1] = {0};
    for (int done = 0; done < NBLOCK - 1; done++) {
        int b = -1;
        for (int k = 0; k < NBLOCK - 1; k++)              /* the lowest palette not moved yet */
            if (!moved[k] && (b < 0 || tex_off[k] < tex_off[b])) b = k;
        tex_trim(b, -1);
        memmove(&tex_pal[at], &tex_pal[tex_off[b]], tex_n[b] * sizeof tex_pal[0]);
        tex_off[b] = at;
        at = (uint16_t)(at + tex_n[b]);
        moved[b] = 1;
    }
    tex_end = at;
}

void tex_set(int blk, int f, int v, int u, uint16_t c)
{
    int b = blk - 1, i = (f * 8 + v) * 8 + u;
    uint8_t *t = &tex[b][0][0][0];
    uint16_t *p = &tex_pal[tex_off[b]];
    for (int k = 0; k < tex_n[b]; k++) if (p[k] == c) { t[i] = (uint8_t)k; return; }
    if (tex_n[b] == 256) tex_trim(b, i);                   /* every colour taken: drop those no texel uses */
    int end = tex_off[b] + tex_n[b] == tex_end;
    if (tex_end + (end ? 1 : tex_n[b] + 1) > TEX_PAL) {     /* the pool full: pack it */
        tex_compact();
        end = tex_off[b] + tex_n[b] == tex_end;
        if (tex_end + (end ? 1 : tex_n[b] + 1) > TEX_PAL) return;   /* never with TEX_PAL's margin: the texel keeps its colour */
    }
    if (!end) {                                            /* a palette grows at the pool's end only */
        memmove(&tex_pal[tex_end], &tex_pal[tex_off[b]], tex_n[b] * sizeof tex_pal[0]);
        tex_off[b] = tex_end;
        tex_end = (uint16_t)(tex_end + tex_n[b]);
    }
    tex_pal[tex_end++] = c;
    t[i] = (uint8_t)tex_n[b]++;
}
static uint8_t crackm[8][8];               /* crack stage at which a texel cracks, 1..5 */
static uint8_t cutm[NBLOCK][8];            /* plants: bit u of row v set where the picture is solid */
static const uint8_t lk[8] = {5, 7, 10, 13, 17, 21, 26, 32};   /* light level -> brightness / 32: even steps, no cliff at 0 */
/* Shade is blue, not grey: a pixel below full light adds a little blue after its scale (film's day-for-night,
 * the eye's own Purkinje shift), so night and shadow read as moonlit and the ground stays visible at night.
 * By brightness (lk's values); the lowest adds the least, so caves stay dark. The add never overflows a
 * channel: at most 31 k / 32 is there before it, and the add is under what is left. */
static const uint16_t moon_add[33] = {
    [5] = RGB565(0, 4, 12), [7] = RGB565(0, 8, 26), [10] = RGB565(0, 8, 24), [13] = RGB565(0, 7, 20),
    [17] = RGB565(0, 5, 14), [21] = RGB565(0, 4, 10), [26] = RGB565(0, 2, 8),
};

/* Boxes inside a cell, in 1/16: x0, x1 (also z), y0, y1. Plants are drawn as
 * crossed pictures; their box is what the crosshair aims at. */
static const uint8_t sbox[NBLOCK][4] = {
    [TORCH] = {7, 9, 0, 10}, [CROP0] = {1, 15, 0, 5}, [CROP1] = {1, 15, 0, 9},
    [CROP2] = {1, 15, 0, 13}, [SAPLING] = {2, 14, 0, 16},
    [FLOWER_R] = {3, 13, 0, 13}, [FLOWER_Y] = {3, 13, 0, 13}, [FLOWER_B] = {3, 13, 0, 13}, [FLOWER_W] = {3, 13, 0, 13},
    [BLOOM] = {2, 14, 0, 15},
    [BED] = {0, 16, 0, 8}, [BED_NX] = {0, 16, 0, 8}, [BED_Z] = {0, 16, 0, 8}, [BED_NZ] = {0, 16, 0, 8},
};

/* Plant pictures, top row first: '.' see-through, l leaf, s stem, t trunk,
 * w ripe wheat, p petal, c flower centre. */
static const char *const plant_art[6][8] = {
    {"........", "........", "........", "........", "........", "..l...l.", ".l.l.l..", "..l.l..l"},
    {"........", "........", "........", ".l...l..", "...l...l", ".l.l.l..", "l..l.l.l", ".l.l..l."},
    {"........", ".w...w..", ".w.w.w.w", "w..w.w.w", ".l.l.l.l", "l..l.l.l", ".l.l..l.", ".l.l.l.l"},
    {"..ll....", ".llll.l.", "llllllll", ".llllll.", "..lt.l..", "...t....", "...t....", "...t...."},
    {"........", "..p.p...", ".ppcpp..", "..ppp...", "...s....", "...s.ll.", "..ls....", "...s...."},
    {"...pp...", "..pccp..", "..pccp.p", "...pp.pc", "...s..p.", "...s.s..", ".l.ss...", "..ls...."},   /* the bloom: taller, two heads */
};
/* The bloom's four looks (faces 0..3), petal and centre: the sky (island, tower), the deep (geode,
 * ruin), the sun (temple, giant tree), the frost (shrine). */
static const uint8_t bloom_rgb[4][2][3] = {{{225, 235, 255}, {120, 180, 255}}, {{90, 200, 220}, {200, 140, 255}},
                                           {{255, 170, 60}, {255, 240, 150}}, {{215, 190, 255}, {255, 255, 255}}};

static const uint8_t paint_rgb[NPAINT][3] = {
    {235, 235, 235}, {200, 50, 45}, {235, 130, 40}, {240, 210, 50}, {80, 170, 60}, {70, 190, 210},
    {50, 80, 200}, {140, 70, 190}, {240, 140, 180}, {120, 80, 45}, {120, 120, 125}, {40, 40, 45},
};
static const uint8_t petal_rgb[4][3] = {{220, 45, 50}, {245, 215, 50}, {70, 110, 235}, {245, 245, 245}};

static const uint8_t base_rgb[NBLOCK][3] = {
    [GRASS] = {142, 102, 68}, [DIRT] = {142, 102, 68}, [STONE] = {125, 125, 125},
    [COBBLE] = {110, 110, 110}, [PLANKS] = {187, 149, 88}, [LOG] = {105, 80, 45},
    [LOG_X] = {105, 80, 45}, [LOG_Z] = {105, 80, 45},
    [LEAVES] = {55, 125, 45}, [SAND] = {215, 200, 145}, [WATER] = {42, 80, 152},   /* on the palette: no more saturated than grass, its value between log and leaves (milestone 8) */
    [SNOW] = {235, 240, 245}, [GRAVEL] = {130, 122, 118}, [BEDROCK] = {60, 60, 60},
    [COAL_ORE] = {125, 125, 125}, [IRON_ORE] = {125, 125, 125}, [GEM_ORE] = {125, 125, 125},
    [TABLE] = {187, 149, 88}, [FURNACE] = {115, 115, 115}, [TORCH] = {120, 85, 40},
    [CHEST] = {165, 115, 50}, [CHEST_OPEN] = {140, 95, 40}, [MOSSY] = {110, 110, 110},
    [FARMLAND] = {110, 75, 45}, [CROP0] = {80, 160, 50}, [CROP1] = {120, 175, 50},
    [CROP2] = {215, 185, 75}, [SAPLING] = {60, 150, 50}, [STONEBRICK] = {135, 135, 135},
    [BEACON] = {110, 240, 230}, [GLASS] = {205, 230, 240}, [LAMP] = {255, 220, 130},
    [FLOWER_R] = {70, 150, 50}, [FLOWER_Y] = {70, 150, 50}, [FLOWER_B] = {70, 150, 50}, [FLOWER_W] = {70, 150, 50}, [BLOOM] = {70, 150, 50},
    [LIGHT] = {150, 158, 172}, [GOLDLIGHT] = {205, 170, 85}, [LIT] = {215, 240, 255}, [CRYSTAL] = {165, 105, 215},
    [SANDSTONE] = {218, 196, 136}, [ICE] = {160, 205, 240}, [SUNSTONE] = {255, 190, 60},
    [BRICKS] = {165, 80, 60}, [DOOR] = {160, 115, 65}, [GRAVE] = {120, 122, 130}, [BED] = {200, 55, 60}, [BED_NX] = {200, 55, 60}, [BED_Z] = {200, 55, 60}, [BED_NZ] = {200, 55, 60},
};

static uint32_t thash(int u, int v, int k) { return hash4(u, v, k, 3) ; }

static void set_rgb(int *r, int *g, int *b, int R, int G_, int B) { *r = R; *g = G_; *b = B; }

/* Pixel art's rules, applied once, when the textures are made (nothing per frame):
 * a shadow is cooler, not greyer (the sides and the bottom lose more red than
 * blue), light is a little warm (the top); a face has a rim (its top-left texels
 * lighter, its bottom-right darker: a wall of stone reads as blocks, not as a
 * stone-coloured plane); the grain comes in clusters (a texel's noise is mostly
 * its neighbours') so nothing speckles with lone texels. */
static const uint16_t face_rgbk[4][3] = {{205, 210, 225}, {256, 252, 244}, {118, 123, 154}, {164, 169, 195}};   /* x side, top, bottom, z side */

static bool rimmed(int b)                                  /* plain cubes: not the ones with edges of their own */
{
    switch (b) {
    case GRASS: case DIRT: case STONE: case COBBLE: case PLANKS: case LOG: case SAND: case SNOW: case GRAVEL:
    case BEDROCK: case COAL_ORE: case IRON_ORE: case GEM_ORE: case MOSSY: case FARMLAND: case STONEBRICK:
    case SANDSTONE: case ICE: case BRICKS: case TABLE: case FURNACE: case GRAVE:
        return true;
    default:
        return b >= PAINT0 && b <= PAINT11;
    }
}

static int grain(int u, int v, int key)                    /* 0..31: half a texel's own hash, half its four neighbours' */
{
    int c = 4 * (int)(thash(u, v, key) & 31) + (int)(thash((u + 7) & 7, v, key) & 31) + (int)(thash((u + 1) & 7, v, key) & 31) +
            (int)(thash(u, (v + 7) & 7, key) & 31) + (int)(thash(u, (v + 1) & 7, key) & 31);
    return c >> 3;
}

static void put_tex(int b, int f, int v, int u, int r, int g, int bl, int k)
{
    const uint16_t *fk = face_rgbk[b == DOOR ? (f == 2 ? 3 : 0) : f];   /* a door's halves match */
    if (rimmed(b)) {
        if (u == 0 || v == 7) k = k * 266 >> 8;            /* +4%: a light's edge is slight */
        else if (u == 7 || v == 0) k = k * 238 >> 8;       /* -7%: the shadow is what reads */
    }
    int R = r * fk[0] * k >> 16, G_ = g * fk[1] * k >> 16, B = bl * fk[2] * k >> 16;
    tex_set(b, f, v, u, RGB565(R > 255 ? 255 : R, G_ > 255 ? 255 : G_, B > 255 ? 255 : B));
}

static void tex_init(void)
{
    uint32_t keep = wseed;
    wseed = 1;                                             /* textures do not depend on the world */
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) crackm[v][u] = (uint8_t)(1 + thash(u, v, 999) % 5);
    for (int b = 1; b < NBLOCK; b++)
        for (int f = 0; f < 4; f++)
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) {
                    const uint8_t *base = b >= PAINT0 && b <= PAINT11 ? paint_rgb[b - PAINT0] : base_rgb[b];
                    int r = base[0], g = base[1], bl = base[2];
                    int n = (int)(thash(u, v, b * 4 + f) & 31);   /* a texel's own hash: specks, holes, ore */
                    int ns = grain(u, v, b * 4 + f);              /* its grain, in clusters */
                    int k = 224 + ns;
                    bool side = f == 0 || f == 3, cap = f == 1 || f == 2, edge = u == 0 || u == 7 || v == 0 || v == 7;
                    switch (b) {
                    case GRASS:
                        if (f == 1 || (side && v >= 6)) set_rgb(&r, &g, &bl, 105, 183, 67);
                        break;
                    case COBBLE: case FURNACE: case MOSSY:
                        k = 176 + n * 2 + ((u + v * 3) % 4 == 0 ? -40 : 0);
                        if (b == MOSSY && n < 12) set_rgb(&r, &g, &bl, 80, 125, 60);
                        if (b == FURNACE && side && u >= 2 && u <= 5 && v >= 1 && v <= 3) {
                            set_rgb(&r, &g, &bl, 45, 35, 35); k = 256;
                            if (v == 1) set_rgb(&r, &g, &bl, 200, 110, 40);
                        }
                        break;
                    case PLANKS: k = (v % 4 == 3) ? 180 : 230 + ns / 2; break;
                    case TABLE:
                        k = (v % 4 == 3) ? 180 : 230 + ns / 2;
                        if (f == 1 && (u % 4 == 0 || v % 4 == 0)) { set_rgb(&r, &g, &bl, 95, 65, 35); k = 256; }
                        if (side && v >= 2 && v <= 4 && (u == 2 || u == 5)) set_rgb(&r, &g, &bl, 90, 90, 95);
                        break;
                    case LOG:
                        if (side) k = (u % 3 == 0) ? 190 : 235 + ns / 2;
                        else { int du = u * 2 - 7, dv = v * 2 - 7; set_rgb(&r, &g, &bl, 170, 135, 80); k = (du * du + dv * dv) / 12 % 2 ? 210 : 245; }
                        break;
                    case LEAVES: k = n < 6 ? 150 : 210 + n; break;
                    case COAL_ORE: if (n < 7) set_rgb(&r, &g, &bl, 35, 35, 35); break;
                    case IRON_ORE: if (n < 7) set_rgb(&r, &g, &bl, 210, 170, 130); break;
                    case GEM_ORE: if (n < 6) { set_rgb(&r, &g, &bl, 90, 230, 220); k = 256; } break;
                    case BEDROCK: k = 120 + ns * 4; break;
                    case SNOW: if (side && v < 6) set_rgb(&r, &g, &bl, 142, 102, 68); break;
                    case TORCH:
                        if (v == 4 || f == 1) set_rgb(&r, &g, &bl, 255, 170, 40);
                        if (v >= 5 || f == 1) set_rgb(&r, &g, &bl, 255, 235, 130);
                        k = 256;
                        break;
                    case CHEST: case CHEST_OPEN:
                        if (edge || (side && v == 5)) { set_rgb(&r, &g, &bl, 90, 60, 25); k = 240; }
                        if (side && v == 5 && (u == 3 || u == 4) && b == CHEST) { set_rgb(&r, &g, &bl, 210, 210, 210); k = 256; }
                        if (b == CHEST_OPEN && f == 1 && !edge) { set_rgb(&r, &g, &bl, 35, 25, 15); k = 256; }
                        break;
                    case FARMLAND:
                        if (f == 1) k = v % 2 ? 200 + n : 150 + n;
                        else set_rgb(&r, &g, &bl, 142, 102, 68);
                        break;
                    case CROP0: case CROP1: case CROP2:
                        k = u % 2 ? 190 + n : 240 + n / 2;
                        if (b == CROP2 && v >= 4 && u % 2 == 0) set_rgb(&r, &g, &bl, 235, 210, 110);
                        break;
                    case SAPLING:
                        k = n < 8 ? 160 : 220 + n;
                        if (side && v < 3 && (u == 3 || u == 4)) set_rgb(&r, &g, &bl, 105, 80, 45);
                        break;
                    case STONEBRICK:
                        if (v % 4 == 3 || (u + (v / 4) * 4) % 8 == 0) k = 170;
                        else k = 230 + ns / 2;
                        break;
                    case GLASS:                            /* only the frame is seen in the world */
                        k = edge ? 256 : 200 + n / 2;
                        if (!edge) set_rgb(&r, &g, &bl, 150, 200, 230);
                        if (!edge && u == v + 1) set_rgb(&r, &g, &bl, 245, 250, 255);
                        break;
                    case LAMP:
                        k = 256;
                        if (edge) set_rgb(&r, &g, &bl, 95, 85, 70);
                        else if ((u + v) % 3 == 0) set_rgb(&r, &g, &bl, 255, 245, 200);
                        break;
                    case FLOWER_R: case FLOWER_Y: case FLOWER_B: case FLOWER_W: {
                        const uint8_t *pc = petal_rgb[b - FLOWER_R];
                        if (f == 1 || v >= 5) { set_rgb(&r, &g, &bl, pc[0], pc[1], pc[2]); k = 220 + n; }
                        if (f == 1 && (u == 3 || u == 4) && (v == 3 || v == 4)) set_rgb(&r, &g, &bl, 250, 200, 40);
                        break;
                    }
                    case BRICKS:
                        if (v % 4 == 3 || (u + (v / 4) * 4) % 8 == 0) set_rgb(&r, &g, &bl, 190, 185, 175);
                        k = 225 + ns;
                        break;
                    case DOOR: {                           /* faces (see shade): 0 the lower half, 1 the upper, 2 the edges */
                        bool up = f == 1;
                        k = u % 3 == 1 ? 205 + n / 2 : 232 + n / 2;          /* upright boards */
                        if (f == 2) break;
                        if (u == 0 || u == 7 || (up ? v == 7 : v == 0)) k = 175;   /* the frame */
                        else if (!up && (u == 2 || u == 5) && v >= 2 && v <= 5) k = 190;   /* a panel */
                        else if (up && u >= 2 && u <= 5 && v >= 2 && v <= 5) {   /* a window */
                            set_rgb(&r, &g, &bl, 150, 200, 230); k = 225 + n / 2;
                            if (u == v) set_rgb(&r, &g, &bl, 235, 245, 255);
                        }
                        break;
                    }
                    case GRAVE:                            /* a headstone: a pale cross on the sides, moss on top */
                        k = 200 + n;
                        if (side && v == 0) k = 160 + n;
                        if (side && (((u == 3 || u == 4) && v >= 2 && v <= 6) || (v == 5 && u >= 2 && u <= 5))) {
                            set_rgb(&r, &g, &bl, 225, 225, 215); k = 256;
                        }
                        if (f == 1 && n < 9) set_rgb(&r, &g, &bl, 85, 130, 65);
                        if (f == 1 && edge) k = 170;
                        break;
                    case BED:                              /* a red blanket, a white pillow at the +x end, a wooden frame */
                        k = 220 + n / 2;
                        if (f == 2 || (side && v <= 1)) { set_rgb(&r, &g, &bl, 150, 105, 55); k = (v == 0 || f == 2) ? 190 : 230 + n / 2; }
                        else if (f == 1 && v >= 1 && v <= 6 && u >= 5 && u <= 6) { set_rgb(&r, &g, &bl, 235, 235, 228); k = 250; }
                        else if (side && v == 3) k = 250;               /* the box is 8 high: rows 0..3 of the sides */
                        else if (f == 1 && edge) k = 185;
                        break;
                    case LIGHT: case GOLDLIGHT: case LIT: {   /* an old light: a carved stone, a rune glowing in its middle */
                        int du = u * 2 - 7, dv = v * 2 - 7, d = du * du + dv * dv;
                        k = edge ? 170 : 225 + n / 2;
                        if (d <= 10 || ((u == 3 || u == 4) && v >= 1 && v <= 6) || ((v == 3 || v == 4) && u >= 1 && u <= 6)) {
                            if (b == LIGHT) set_rgb(&r, &g, &bl, 110, 225, 255);
                            else if (b == GOLDLIGHT) set_rgb(&r, &g, &bl, 255, 235, 140);
                            else set_rgb(&r, &g, &bl, 255, 255, 255);
                            k = 256;
                        }
                        break;
                    }
                    case CRYSTAL:                          /* facets: light streaks running across */
                        k = (u + v) % 4 == 0 ? 256 : (u + 2 * v) % 5 == 0 ? 175 : 205 + n;
                        if ((u + v) % 4 == 0) set_rgb(&r, &g, &bl, 230, 195, 255);
                        break;
                    case SANDSTONE:                        /* bands on the sides, smooth on top */
                        k = side ? (v % 3 == 0 ? 200 : 236 + ns / 3) : 232 + ns / 3;
                        break;
                    case ICE:                              /* pale, with white cracks */
                        k = 230 + n / 2;
                        if (u == (v * 3) % 8 || (u + v) == 9) set_rgb(&r, &g, &bl, 235, 248, 255);
                        break;
                    case SUNSTONE: {                       /* a small sun: a bright core, rays to the edge */
                        int du = u * 2 - 7, dv = v * 2 - 7, d = du * du + dv * dv;
                        k = 256;
                        if (d <= 18) set_rgb(&r, &g, &bl, 255, 245, 170);
                        else if (u == v || u == 7 - v) set_rgb(&r, &g, &bl, 255, 220, 110);
                        else if (edge) set_rgb(&r, &g, &bl, 200, 120, 40);
                        break;
                    }
                    case BEACON:
                        k = 256;
                        if (edge) set_rgb(&r, &g, &bl, 230, 250, 255);
                        else if ((u == 3 || u == 4) && (v == 3 || v == 4)) set_rgb(&r, &g, &bl, 255, 255, 255);
                        break;
                    default:
                        if (b >= PAINT0 && b <= PAINT11) k = edge ? 200 : 236 + ns / 2;
                        break;
                    }
                    (void)cap;
                    put_tex(b, f, v, u, r, g, bl, k);
                }
    /* a log lying down: the bark runs along it and the rings show on its two ends.
     * shade() maps u to z on the x face (0) and to x on the top, bottom and z faces;
     * the bark is turned a quarter where its stripes must run along u. */
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            for (int f = 1; f < 4; f++) tex_set(LOG_X, f, v, u, TEXC(LOG, 0, u, v));
            tex_set(LOG_Z, 0, v, u, TEXC(LOG, 0, u, v));
            tex_set(LOG_Z, 1, v, u, TEXC(LOG, 0, v, u));
            tex_set(LOG_Z, 2, v, u, TEXC(LOG, 0, v, u));
            tex_set(LOG_X, 0, v, u, TEXC(LOG, 1, v, u));
            tex_set(LOG_Z, 3, v, u, TEXC(LOG, 1, v, u));
        }
    for (int b = BED_NX; b <= BED_NZ; b++)                /* the bed turned: only its top has a head */
        for (int f = 0; f < 4; f++)
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++)
                    tex_set(b, f, v, u, f != 1 ? TEXC(BED, f, v, u) : b == BED_NX ? TEXC(BED, 1, v, 7 - u) :
                                        b == BED_Z ? TEXC(BED, 1, u, v) : TEXC(BED, 1, u, 7 - v));
    for (int b = 1; b < NBLOCK; b++) {                    /* plants: the picture, on face 0 */
        if (!(bflag[b] & F_CROSS)) continue;
        bool fl = b >= FLOWER_R && b <= FLOWER_W;
        const char *const *art = plant_art[b == BLOOM ? 5 : fl ? 4 : b == SAPLING ? 3 : b - CROP0];
        for (int look = 0; look < (b == BLOOM ? 4 : 1); look++)
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 8; u++) {
                int ch = art[7 - v][u], n = (int)(thash(u, v, b * 4 + 1) & 31), k = 210 + n;
                int r = base_rgb[b][0], g = base_rgb[b][1], bl = base_rgb[b][2];   /* '.': the base, so */
                if (ch == 'l') set_rgb(&r, &g, &bl, 90, 170, 60);   /* a rounded edge looks right */
                if (ch == 's') set_rgb(&r, &g, &bl, 60, 135, 45);
                if (ch == 't') set_rgb(&r, &g, &bl, 105, 80, 45);
                if (ch == 'w') set_rgb(&r, &g, &bl, 230, 200, 100);
                if (b == BLOOM && (ch == 'p' || ch == 'c')) {
                    const uint8_t *pc = bloom_rgb[look][ch == 'c'];
                    set_rgb(&r, &g, &bl, pc[0], pc[1], pc[2]);
                } else if (ch == 'p') set_rgb(&r, &g, &bl, petal_rgb[b - FLOWER_R][0], petal_rgb[b - FLOWER_R][1],
                                              petal_rgb[b - FLOWER_R][2]);
                else if (ch == 'c') {
                    if (b == FLOWER_Y) set_rgb(&r, &g, &bl, 200, 110, 30);
                    else set_rgb(&r, &g, &bl, 250, 200, 40);
                }
                if (ch == 'l' && b != SAPLING && !fl) set_rgb(&r, &g, &bl, base_rgb[b][0], base_rgb[b][1], base_rgb[b][2]);
                if (ch != '.') cutm[b][v] |= (uint8_t)(1 << u);
                int R = r * k >> 8, Gc = g * k >> 8, B = bl * k >> 8;
                tex_set(b, look, v, u, RGB565(R, Gc, B));
            }
    }
    wseed = keep;
}

/* Grass and leaves as the season has them: spring fresh with blossom, summer as made above,
   autumn yellowing grass and orange, red and gold leaves, winter snow on the grass and frost
   on dark leaves. Redone only when the season shown changes (a photo shows its own). */
static int tex_season = SUMMER;

void render_season(int s)
{
    if (s == tex_season) return;
    tex_season = s;
    static const uint8_t grass[4][3] = {{110, 185, 70}, {105, 183, 67}, {160, 155, 65}, {105, 183, 67}};
    static const uint8_t fall[3][3] = {{215, 120, 40}, {190, 65, 40}, {220, 180, 60}};
    uint32_t keep = wseed;
    wseed = 1;
    for (int f = 0; f < 4; f++)
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 8; u++) {
                bool side = f == 0 || f == 3;
                int n = (int)(thash(u, v, GRASS * 4 + f) & 31), k = 224 + grain(u, v, GRASS * 4 + f), r = 125, g = 90, b = 60;
                if (f == 1 || (side && v >= 6)) {
                    r = grass[s][0]; g = grass[s][1]; b = grass[s][2];
                    if (s == AUTUMN && n < 6) { r = 180; g = 120; b = 45; }
                    if (s == WINTER && (f == 1 ? n % 4 != 0 : v == 7)) { r = 235; g = 240; b = 245; k = 236 + n / 2; }
                }
                put_tex(GRASS, f, v, u, r, g, b, k);
                n = (int)(thash(u, v, LEAVES * 4 + f) & 31); k = n < 6 ? 150 : 210 + n;
                r = 55; g = 125; b = 45;
                if (s == SPRING) { r = 75; g = 150; b = 55; if (thash(u, v, 771 + f) % 6 == 0) { r = 240; g = 165; b = 200; k = 240; } }
                if (s == AUTUMN) { const uint8_t *c = fall[thash(u, v, 777 + f) % 3]; r = c[0]; g = c[1]; b = c[2]; }
                if (s == WINTER) { r = 50; g = 100; b = 55; if (n % 5 == 0) { r = 225; g = 235; b = 245; k = 240; } }
                put_tex(LEAVES, f, v, u, r, g, b, k);
            }
    wseed = keep;
}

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
static bool box_hit(const float lo[3], const float hi[3], float ox_, float oy, float oz_, float dx, float dy, float dz,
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

/* Ray against a plant's two crossed pictures (the cell's diagonals), skipping
 * their see-through texels. */
static bool cross_hit(int b, float ox_, float oy, float oz_, float dx, float dy, float dz, int *t)
{
    float best = 1e30f;
    for (int p = 0; p < 2; p++) {
        float den = p ? dx + dz : dx - dz;
        if (den == 0) continue;
        float tt = p ? (1 - ox_ - oz_) / den : (oz_ - ox_) / den;
        if (tt < 0 || tt >= best) continue;
        float x = ox_ + dx * tt, y = oy + dy * tt;
        if (x < 0 || x >= 1 || y < 0 || y >= 1) continue;
        if ((cutm[b][(int)(y * 8)] >> (int)(x * 8)) & 1) best = tt;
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
    const uint8_t *pc = vox + xp + zp;                       /* the column */
    int t, side, c;
    for (;;) {
        if (tmx < tmy && tmx < tmz) {
            t = tmx; tmx += tdx;
            if (t > maxd) { c = -1; break; }
            xp += SX * XS; pc += SX * XS;
            if (SX > 0 ? xp >= WIN * XS : xp < 0) { xp -= SX * WIN * XS; pc -= SX * WIN * XS; }
            c = pc[iy];                                      /* y = 0 is bedrock: never below */
            if (c & BM) { side = 0; break; }
        } else if (tmy < tmz) {
            t = tmy; tmy += tdy; iy += SY;
            if (SY > 0 && iy >= ylim) { c = -1; break; }
            if (t > maxd) { c = -1; break; }
            c = pc[iy];
            if (c & BM) { side = 1; break; }
        } else {
            t = tmz; tmz += tdz;
            if (t > maxd) { c = -1; break; }
            zp += SZ * ZS; pc += SZ * ZS;
            if (SZ > 0 ? zp >= WIN * ZS : zp < 0) { zp -= SZ * WIN * ZS; pc -= SZ * WIN * ZS; }
            c = pc[iy];
            if (c & BM) { side = 2; break; }
        }
    }
    w->tmx = tmx; w->tmy = tmy; w->tmz = tmz; w->xp = xp; w->zp = zp; w->iy = iy; w->t = t;
    return c < 0 ? -1 : c | side << 8;
}

#define WALK(n, X, Y, Z) static __attribute__((noinline)) int walk_##n(walk_t *w, int maxd, int ylim) { return walk_body(w, maxd, ylim, X, Y, Z); }
WALK(0, 1, 1, 1) WALK(1, -1, 1, 1) WALK(2, 1, -1, 1) WALK(3, -1, -1, 1)
WALK(4, 1, 1, -1) WALK(5, -1, 1, -1) WALK(6, 1, -1, -1) WALK(7, -1, -1, -1)
static int (*const walks[8])(walk_t *, int, int) = {walk_0, walk_1, walk_2, walk_3, walk_4, walk_5, walk_6, walk_7};

/* Cells of type `skip` are passed through (WATER when picking or under water).
 * With see_glass (drawing), rays pass through glass except its frame (1/8 of a
 * block) and plants are crossed pictures; picking aims at their boxes. */
static inline void march(float ex, float ey, float ez, float dx, float dy, float dz, int maxd,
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
    int t, side, n = 0;
    const int ix0 = ix, iz0 = iz, tmx0 = tmx, tmy0 = tmy, tmz0 = tmz;
    walk_t w = {tmx, tmy, tmz, tdx, tdy, tdz, xp, zp, iy, 0};
    int (*walk)(walk_t *, int, int) = walks[(sx < 0) | (sy < 0) << 1 | (sz < 0) << 2];

    h->b = AIR;
    if ((unsigned)iy < WH && (vox[zp + xp + iy] & BM) == DCODE) {   /* standing in a doorway: its door is in the eye's own cell */
        int st, ss;
        float cx = ex - (float)ix, cy = ey - (float)iy, cz = ez - (float)iz, tf;
        if (sub_hit(DOOR, ix, iy, iz, cx, cy, cz, dx, dy, dz, &st, &ss) && st <= maxd &&
            !(see_glass && (tf = (float)st * (1.0f / ONE), door_window(ix, iy, iz, ss, cx + dx * tf, cy + dy * tf, cz + dz * tf)))) {
            h->b = DOOR; h->x = ix; h->y = iy; h->z = iz; h->side = ss; h->t = st;
            goto done;
        }
    }
    if ((unsigned)iy < WH && (vox[zp + xp + iy] & BM) == TORCH) {   /* standing beside a torch in its cell: the walk never tests that cell */
        int st, ss;
        if (torch_hit(ix, iy, iz, ex, ey, ez, dx, dy, dz, &st, &ss) && st <= maxd) {
            h->b = TORCH; h->x = ix; h->y = iy; h->z = iz; h->side = ss; h->t = st;
            goto done;
        }
    }
    for (;;) {
        int r = walk(&w, maxd, ylim);
        if (r < 0) break;
        int c = r & 0xFF, b = c & BM;
        side = r >> 8; t = w.t; iy = w.iy;
        ix = ix0 + sx * ((w.tmx - tmx0) / tdx); iz = iz0 + sz * ((w.tmz - tmz0) / tdz);   /* steps taken on x, z */
        if (b != skip) {
            if (b == DCODE) b = DOOR; else if (b == COBBLE) b = BLOOM;   /* the door's and the swapped code's ids (lightkeep.h) */
            int f = bflag[b];                                /* paged codes: plain solid blocks */
            int bed;
            if (b == BEDPAGE && is_bed(bed = cell_id(c))) {  /* paged, so a full cell to the map: its box is half high */
                if (!sub_hit(bed, ix, iy, iz, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t, &side)) continue;
            } else if ((f & F_CROSS) && see_glass) {
                if (!cross_hit(b, ex - (float)ix, ey - (float)iy, ez - (float)iz, dx, dy, dz, &t)) continue;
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
                float tf = (float)t * (1.0f / ONE), a, c2;     /* where the ray enters, in the face */
                if (side == 0) { a = ey + dy * tf - (float)iy; c2 = ez + dz * tf - (float)iz; }
                else if (side == 1) { a = ex + dx * tf - (float)ix; c2 = ez + dz * tf - (float)iz; }
                else { a = ex + dx * tf - (float)ix; c2 = ey + dy * tf - (float)iy; }
                /* the aimed pane keeps a thin outline on its edges even where it joins its neighbours */
                const float ol = 1.0f / 16;                  /* as the outline of any aimed block */
                if (ix == tgt_x && iy == tgt_y && iz == tgt_z &&
                    (a < ol || a > 1 - ol || c2 < ol || c2 > 1 - ol)) goto glass_hit;
                /* panes join: no frame where the next cell along that edge is glass too */
                int d[3] = {side == 0, side == 1, side == 2}, s3[3] = {sx, sy, sz};
                int ax = side == 0 ? 1 : 0, bx = side == 2 ? 1 : 2;     /* axes of a and c2 */
                if (get(ix - d[0] * s3[0], iy - d[1] * s3[1], iz - d[2] * s3[2]) == GLASS) continue;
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
                    if ((a > 0.125f && a < 0.875f) || (c2 > 0.125f && c2 < 0.875f)) continue;
                    int o[3] = {0, 0, 0}; o[ax] = a < 0.5f ? -1 : 1; o[bx] = c2 < 0.5f ? -1 : 1;
                    if (get(ix + o[0], iy + o[1], iz + o[2]) == GLASS) continue;
                }
            }
        glass_hit:
            h->b = cell_id(c); h->x = ix; h->y = iy; h->z = iz; h->side = side; h->t = t;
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

typedef struct { int key, b, face, k, tg, u, v, t; uint16_t under; uint8_t wa; } samp_t;   /* wa < 32: water over `under` */

static struct {
    float ex, ey, ez, fx, fy, fz, rx, rz, ux, uy, uz, th, tv, bx, bz;
    int skip;
    uint16_t sky, fogc;
    float fog_mul, fog_sub;
    int fog_t0;                            /* depth where the fog starts */
    bool map;                              /* the map view: ex, ey, ez the middle of the picture's plane */
    float lo[3], hi[3], inv[3];            /* its box, and 1 / the rays' direction */
    int bloom_x, bloom_z;                  /* where the window's second wonder cells start */
    uint8_t bloom[4];                      /* a bloom's look in each of them (lands.c; a call in shade costs 0.25% a frame) */
} cam;
const eye_t *eye_over;
static bool wflow_seen;                    /* this frame: some window column holds flowing water */
static bool flow_drawn;                    /* moving water in the view (since the last whole-view draw) */
static uint32_t rgen, cam_gen = ~0u;       /* a frame's number (render_frame); the frame cam was set up for */

#define FLOW_FALL 10                       /* hit_t.flow: 0 none, 1 + (fx + 1) * 3 + (fz + 1) downhill, falling */
#define WSEE      4                        /* blocks of water a ray sees through: solid by then */

typedef struct {
    float i0, i1, j0, j1, su, sv;          /* rectangle in ray units, texels per ray */
    int   ii0, ii1, jj0, jj1, t, w, h, flip;
    const uint8_t *px;
    uint16_t pal[8];
} vis_t;

#define NFX 5                              /* bits of a broken block in the air */
#define MAX_VIS ((MAX_MOBS + 1) * 3 + NFX) /* a mob (or the player in a photo), its hat, its hearts; the bits */
_Static_assert(MAX_VIS <= 32, "the row and cell masks are 32 bits");
static vis_t vis[MAX_VIS];
static int   nvis;

/* Sprite art: '.' transparent, letters a..e index the colours. Creatures face
 * right; hx, hy is where a hat goes (texels, hy < 0 above the top row). */
typedef struct {
    const char *rows[16];
    uint8_t w, h;
    uint8_t rgb[6][3];
    float   bw, bh;                        /* size in blocks */
    int8_t  hx, hy;
} art_t;

static const art_t creature_art[NMOB] = {
    [0] = {{"..aaaa..", ".aaaaaa.", ".abbbba.", ".bcbbcb.", ".bbbbbb.", "..bbbb..", ".dddddd.", "dddddddd",
            "bddddddb", "bddddddb", "b.dddd.b", "..eeee..", "..e..e..", "..e..e..", "..e..e..", ".cc..cc."},
           8, 16, {{90, 55, 30}, {235, 190, 150}, {30, 30, 35}, {60, 160, 220}, {50, 60, 120}}, 0.9f, 1.8f, 1, -3},
    [MOB_GLOOM] = {{"..aaaa..", ".aaaaaa.", ".acaaca.", ".aaaaaa.", "..aaaa..", "..bbbb..", "bbbbbbbb", "b.bbbb.b",
                    "b.bbbb.b", "b.bbbb.b", "a.bbbb.a", "..bbbb..", "..b..b..", "..b..b..", "..b..b..", ".aa..aa."},
                   8, 16, {{50, 40, 70}, {85, 75, 105}, {120, 255, 230}, {0, 0, 0}, {0, 0, 0}}, 0.9f, 1.8f, 1, -3},
    /* Milestone 8: every creature at the world's 8 texels a block (a block's face is 8 x 8), shadows
       shifted cool and toward purple, not just darker ('f'), and a walk of two frames (creature_walk). */
    [MOB_BOAR] = {{"..aaaaa...", ".aaaaaaaa.", "aaaaaaaaca", "aaaaaaaabb", ".ffffffadb", ".e.e..e.e.", ".e.e..e.e."},
                  10, 7, {{150, 100, 65}, {230, 150, 150}, {20, 20, 20}, {240, 240, 225}, {80, 50, 50}, {112, 70, 62}},
                  1.25f, 0.875f, 4, -2},
    [MOB_BUNNY] = {{"...a.a", "...aaa", "b.aaca", "baaaaa", ".afffa", ".a..a."},
                   6, 6, {{200, 180, 160}, {250, 250, 250}, {20, 20, 20}, {0, 0, 0}, {0, 0, 0}, {150, 132, 140}}, 0.75f, 0.75f, 1, -2},
    [MOB_OWL]   = {{"a....a", "aaaaaa", "bcaacb", "aaddaa", "feeeef", ".d..d."},
                   6, 6, {{135, 95, 60}, {240, 235, 215}, {25, 20, 20}, {240, 165, 50}, {205, 175, 125}, {95, 68, 70}}, 0.75f, 0.75f, 0, -3},
};
/* The walk: the bottom rows of its two frames (it steps as it goes: the frame follows the ground it covers). */
typedef struct { uint8_t n; const char *rows[2][4]; } gait_t;
static const gait_t creature_walk[NMOB] = {
    [MOB_GLOOM] = {4, {{"..b..b..", ".b....b.", ".b....b.", "aa....aa"}, {"..b..b..", "...bb...", "...bb...", "..aaaa.."}}},
    [MOB_BOAR]  = {2, {{".e.e..e.e.", "e...ee...e"}, {".e.e..e.e.", "..e....e.."}}},   /* feet apart, then under it */
    [MOB_BUNNY] = {1, {{"a....a"}, {"..aa.."}}},
    [MOB_OWL]   = {1, {{"d...d."}, {".d...d"}}},
};
static const uint8_t creature_legs[NMOB] = {[MOB_BOAR] = 2, [MOB_BUNNY] = 1, [MOB_OWL] = 1};   /* bottom rows a sitting pet tucks under */

static const art_t hat_art[NHAT] = {
    [HAT_CAP]     = {{"......", ".aaa..", "aaaaa.", "aaaabb"}, 6, 4, {{60, 110, 220}, {40, 80, 170}}, 0, 0, 0, 0},
    [HAT_FLOWERS] = {{"......", "......", "abcabc", "dddddd"}, 6, 4,
                     {{230, 60, 60}, {250, 220, 60}, {80, 120, 240}, {60, 150, 50}}, 0, 0, 0, 0},
    [HAT_PARTY]   = {{"..ab..", "..ba..", ".abab.", "bababa"}, 6, 4, {{240, 80, 160}, {250, 220, 60}}, 0, 0, 0, 0},
    [HAT_BOW]     = {{"......", "aa..aa", "aabbaa", "aa..aa"}, 6, 4, {{245, 130, 180}, {220, 60, 120}}, 0, 0, 0, 0},
    [HAT_TOP]     = {{".aaaa.", ".aaaa.", ".bbbb.", "aaaaaa"}, 6, 4, {{35, 35, 40}, {200, 40, 40}}, 0, 0, 0, 0},
    [HAT_CROWN]   = {{"......", "a.aa.a", "aaaaaa", "abaaba"}, 6, 4, {{250, 210, 60}, {90, 230, 220}}, 0, 0, 0, 0},
    [HAT_BUBBLE]  = {{"......", ".aaaa.", "abbaba", "aaaaaa"}, 6, 4, {{60, 170, 220}, {230, 250, 255}}, 0, 0, 0, 0},
    [HAT_FROST]   = {{"......", "a.ab.a", "aaaaaa", "bbbbbb"}, 6, 4, {{170, 225, 255}, {240, 250, 255}}, 0, 0, 0, 0},
    [HAT_GOLD]    = {{"a.aa.a", "aaaaaa", "abaaba", "aaaaaa"}, 6, 4, {{255, 200, 40}, {255, 90, 120}}, 0, 0, 0, 0},
    [HAT_BEANIE]  = {{"..b...", ".aaaa.", "aaaaaa", "cccccc"}, 6, 4, {{210, 50, 50}, {245, 245, 245}, {170, 35, 35}}, 0, 0, 0, 0},
    [HAT_CHEF]    = {{".aaaa.", "aaaaaa", ".aaaa.", ".bbbb."}, 6, 4, {{250, 250, 250}, {205, 205, 210}}, 0, 0, 0, 0},
    [HAT_PIRATE]  = {{"......", "..aa..", "aabbaa", "aaaaaa"}, 6, 4, {{35, 35, 40}, {240, 240, 240}}, 0, 0, 0, 0},
    [HAT_SUNHAT]  = {{"......", "..aa..", ".abba.", "aaaaaa"}, 6, 4, {{225, 195, 110}, {200, 60, 60}}, 0, 0, 0, 0},
    [HAT_VIKING]  = {{"b....b", "b.aa.b", ".aaaa.", "aaaaaa"}, 6, 4, {{150, 150, 160}, {245, 235, 210}}, 0, 0, 0, 0},
    [HAT_LEAF]    = {{"...b..", "..aa..", ".aaa..", "aaa..."}, 6, 4, {{80, 170, 60}, {110, 80, 40}}, 0, 0, 0, 0},
    [HAT_WIZARD]  = {{"..a...", "..aa..", ".abaa.", "aaaaaa"}, 6, 4, {{90, 60, 170}, {255, 220, 80}}, 0, 0, 0, 0},
    [HAT_HALO]    = {{".aaaa.", "a....a", ".aaaa.", "......"}, 6, 4, {{255, 235, 120}}, 0, 0, 0, 0},
};
/* The player from behind and from the side (facing right), for photos; the front is creature_art[0]. */
static const art_t player_back = {{"..aaaa..", ".aaaaaa.", ".aaaaaa.", ".aaaaaa.", ".aaaaaa.", "...bb...", ".dddddd.", "dddddddd",
                                   "bddddddb", "bddddddb", "b.dddd.b", "..eeee..", "..e..e..", "..e..e..", "..e..e..", ".cc..cc."},
                                  8, 16, {{90, 55, 30}, {235, 190, 150}, {30, 30, 35}, {60, 160, 220}, {50, 60, 120}}, 0.9f, 1.8f, 1, -3};
static const art_t player_side = {{"..aaaa..", ".aaaaaa.", ".aaabbb.", ".aabbbcb", ".abbbbb.", "...bbb..", "..dddd..", "..dddd..",
                                   "..dddd..", "..dddd..", "..dbdd..", "..eeee..", "...ee...", "...ee...", "...ee...", "...ccc.."},
                                  8, 16, {{90, 55, 30}, {235, 190, 150}, {30, 30, 35}, {60, 160, 220}, {50, 60, 120}}, 0.9f, 1.8f, 1, -3};
static const art_t heart_art = {{".a.a.", "aaaaa", ".aaa.", "..a.."}, 5, 4, {{250, 90, 130}}, 0, 0, 0, 0};
static const art_t drop_art = {{"a", "a"}, 1, 2, {{90, 160, 255}}, 0, 0, 0, 0};   /* a drop shaken off a wet pet */
static const art_t puff_art[2] = {                       /* a dead mob's smoke: thick, then thinning out */
    {{".a.", "aba", ".a."}, 3, 3, {{235, 235, 240}, {195, 195, 205}}, 0, 0, 0, 0},
    {{"..a..", ".a.a.", "a...a", ".a.a.", "..a.."}, 5, 5, {{215, 215, 225}}, 0, 0, 0, 0},
};

static uint8_t creature_px[NMOB][4][16 * 8], back_px[16 * 8], side_px[16 * 8], hat_px[NHAT][4 * 6], heart_px[4 * 5], drop_px[1 * 2], puff_px[2][5 * 5];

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
    for (int t = 0; t < NMOB; t++) {
        const art_t *a = &creature_art[t];
        const gait_t *w = &creature_walk[t];
        art_px(a, creature_px[t][0]);
        for (int f = 0; f < 2; f++) {                       /* a walking frame: the still one, its bottom rows changed */
            art_t s = *a;
            for (int r = 0; r < w->n; r++) s.rows[a->h - w->n + r] = w->rows[f][r];
            art_px(&s, creature_px[t][1 + f]);
        }
        if (w->n) {                                         /* the blink: the still one, its eyes ('c') shut */
            static char rows[16][17];
            art_t s = *a;
            for (int r = 0; r < a->h; r++) {
                for (int x = 0; x <= a->w; x++) rows[r][x] = a->rows[r][x] == 'c' ? 'a' : a->rows[r][x];
                s.rows[r] = rows[r];
            }
            art_px(&s, creature_px[t][3]);
        }
    }
    art_px(&player_back, back_px);
    art_px(&player_side, side_px);
    for (int h = 1; h < NHAT; h++) art_px(&hat_art[h], hat_px[h]);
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

void draw_creature(uint16_t *fb, int x, int y, int sc, int type, int hat, bool shadow)
{
    const art_t *a = &creature_art[type];
    draw_art(fb, x, y, sc, a, creature_px[type][0], shadow);
    if (hat) draw_art(fb, x + a->hx * sc, y + a->hy * sc, sc, &hat_art[hat], hat_px[hat], shadow);
}

static int fog_of(int t)
{
    int f = (int)((float)t * cam.fog_mul - cam.fog_sub);
    return f < 0 ? 0 : f > 32 ? 32 : f;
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
    if (body->flip) tx = (float)body->w - tx - (float)a->w;
    v.i0 = body->i0 + tx / body->su; v.i1 = v.i0 + (float)a->w / body->su;
    v.j0 = body->j0 + ty / body->sv; v.j1 = v.j0 + (float)a->h / body->sv;
    v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1; v.jj0 = ffloor(v.j0); v.jj1 = ffloor(v.j1) + 1;
    v.w = a->w; v.h = a->h; v.px = px; v.t = body->t - 1;
    set_pal(&v, a, lvl, fog, false, glow);
    push_vis(&v);
}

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

/* A sprite stands upright and turns only around its vertical axis: its top and
 * bottom are projected apart, so it gets shorter when seen from above. */
static void add_sprite(const mob_t *m)
{
    const art_t *a = &creature_art[m->type];
    bool walks = creature_walk[m->type].n && (m->mx != 0 || m->mz != 0) && !m->dying && !(m->pet && M.pets[m->pet - 1].sit);
    const uint8_t *px = creature_px[m->type][walks ? 1 + (ffloor((m->x + m->z) * 3.0f) & 1) : creature_walk[m->type].n && mob_blinks(m) ? 3 : 0];   /* a step every third of a block */
    bool profile = false;
    if (m->type == 0 && (m->mx != 0 || m->mz != 0)) {        /* the player: front, back or side by where the camera is */
        float vx = cam.ex - m->x, vz = cam.ez - m->z;
        float d = m->mx * vx + m->mz * vz, c = m->mx * vz - m->mz * vx;
        if ((c < 0 ? -c : c) > (d < 0 ? -d : d)) { a = &player_side; px = side_px; profile = true; }
        else if (d < 0) { a = &player_back; px = back_px; }
    }
    float w = a->bw, h = a->bh;
    if (m->dying > PUFF_T) {                                  /* dying: squashes flat, a little wider */
        float k = (float)(DIE_T - m->dying) / (float)(DIE_T - PUFF_T);
        h *= 1.0f - 0.75f * k; w *= 1.0f + 0.35f * k;
    }
    int rows = a->h;
    if (m->pet && (M.pets[m->pet - 1].sit || m->fed)) {      /* a pet that waits, or rests, sits: legs tucked under, body on the ground */
        rows -= creature_legs[m->type]; h *= (float)rows / (float)a->h;
    }
    float cx = m->x - cam.ex, cy = m->y - cam.ey, cz = m->z - cam.ez;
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
    v.flip = m->type == 0 ? profile && side < 0 : m->type != MOB_GLOOM && side < 0;
    int lvl = light_at(ffloor(m->x), ffloor(m->y + 0.5f), ffloor(m->z)), fog = fog_of(v.t);
    bool glow = m->pet && M.pets[m->pet - 1].bond >= BOND_GLOW && lvl < 4;   /* a close pet glows faintly in the dark */
    if (glow) lvl = 4;
    set_pal(&v, a, lvl, fog, m->hurt != 0 || m->dying, m->type == MOB_GLOOM ? 2 : -1);   /* glowing eyes ignore the dark */
    if (m->type == MOB_GLOOM && m->pad2 && !m->hurt && !m->dying) {   /* a siege's kind, told by its colour */
        static const uint16_t kc[NSIEGE] = {RGB565(90, 70, 140), RGB565(150, 60, 40), RGB565(60, 170, 200), RGB565(80, 150, 60),
                                            RGB565(200, 60, 60), RGB565(220, 220, 255), RGB565(200, 160, 40), RGB565(240, 200, 60)};
        for (int i = 1; i <= 6; i++) if (i != 2) v.pal[i] = blend565(v.pal[i], kc[m->pad2 - 1], 3);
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
    int hat = m->pet ? M.pets[m->pet - 1].hat : m->hat;
    if (hat) add_part(&v, &hat_art[hat], hat_px[hat], a->hx, a->hy, lvl, fog, -1);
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

/* ---------- pillars of light (wonders.c lists them) ----------
 * Each is a vertical band over the sky at the light's bearing, as wide as a
 * block and a bit at that distance (at least a ray), painted only where a ray
 * found nothing: whatever stands in front hides it, as it should. The next
 * light's pillar rises from the horizon when it first shows. */
static uint16_t beam_c[RW];                /* a ray column's pillar colour, 0 = none */
static uint8_t  beam_top[RW];              /* its first ray row (rising: lower) */
static int      beam_bot;                  /* the last ray row: a little under the horizon */
static bool     beam_any;
static bool     sky_any;                   /* this frame: a pillar, the moon or stars to paint over the sky */

static void beams_setup(void)
{
    beam_any = false;
    if (cam.map || cam.skip == WATER) return;
    const pillar_t *p;
    int n = wonders_pillars(&p);
    if (!n) return;
    float near[RW];
    memset(beam_c, 0, sizeof beam_c);
    float ah = cam.uy > 0.01f ? -cam.fy / cam.uy : -1e6f;              /* the horizon: a ray level with the eye */
    int jh = (int)(((1.0f - ah / cam.tv) * RH - 1.0f) * 0.5f);
    if (jh >= RH) jh = RH - 1;
    beam_bot = jh + 2 < RH ? jh + 2 : RH - 1;
    if (jh < 0) { jh = 0; beam_bot = RH - 1; }                          /* looking up: the pillars fill the sky */
    bool night = mood.night;
    for (int k = 0; k < n; k++) {
        float dx = (float)p[k].x + 0.5f - cam.ex, dz = (float)p[k].z + 0.5f - cam.ez;
        float zc = dx * cam.fx + dz * cam.fz;
        if (zc < 1.0f || dx * dx + dz * dz < 9.0f) continue;              /* behind, or standing at it */
        float ic = ((dx * cam.rx + dz * cam.rz) / zc / cam.th + 1.0f) * (RW * 0.5f);
        float hw = 0.65f / zc * (RW * 0.5f) / cam.th;
        if (hw < 0.5f) hw = 0.5f;
        int i0 = (int)(ic - hw + 0.5f), i1 = (int)(ic + hw - 0.5f);
        if (i1 < i0) i1 = i0;
        if (i1 < 0 || i0 >= RW) continue;
        static const uint8_t rgb[4][3] = {{150, 225, 255}, {255, 205, 90}, {255, 240, 165}, {255, 255, 255}};
        const uint8_t *c = rgb[p[k].kind];
        int a = night ? 22 : 14, top = p[k].kind == PIL_NEXT ? (jh + 1) * wonders_rise() / 32 : 0;
        for (int i = i0 < 0 ? 0 : i0; i <= i1 && i < RW; i++) {
            if (beam_c[i] && near[i] <= zc) continue;               /* a nearer one is there */
            bool edge = i1 - i0 >= 2 && (i == i0 || i == i1);
            uint16_t col = blend565(cam.sky, RGB565(c[0], c[1], c[2]), edge ? a * 3 / 5 : a);
            beam_c[i] = col ? col : 1;
            beam_top[i] = (uint8_t)top;
            near[i] = zc;
            beam_any = true;
        }
    }
}

/* ---------- bits of a broken block: a puff of its own colours, falling ---------- */
static struct { float x, y, z, vx, vy, vz; uint8_t life; uint16_t c; } fx[NFX];
static uint8_t fxg[NFX];                                   /* 1: a pet's gift on its way to you (homes in), not a bit of a block */
static const uint8_t dot_px[1] = {1};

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

void fx_tick(void)
{
    for (int k = 0; k < NFX; k++) {
        if (!fx[k].life) continue;
        fx[k].life--;
        if (fxg[k]) {                                      /* a gift: the hop settles into a flight to your chest */
            fx[k].x += (P.x - fx[k].x) * 0.16f + fx[k].vx;
            fx[k].y += (P.y + 1.1f - fx[k].y) * 0.16f + fx[k].vy;
            fx[k].z += (P.z - fx[k].z) * 0.16f + fx[k].vz;
            fx[k].vx *= 0.8f; fx[k].vy *= 0.8f; fx[k].vz *= 0.8f;
            continue;
        }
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
        if (fx[k].life) h = h * 31u + (uint32_t)(int)(fx[k].x * 16) * 7u + (uint32_t)(int)(fx[k].y * 16) * 13u + (uint32_t)(int)(fx[k].z * 16) + fx[k].life;
    return h;
}

static void add_dot(float x, float y, float z, float s, uint16_t c)
{
    float cx = x - cam.ex, cy = y - cam.ey, cz = z - cam.ez;
    float zc = cx * cam.fx + cy * cam.fy + cz * cam.fz;
    if (cam.map || zc < 0.3f || zc > (float)LK_MAX_DIST) return;
    float ic = ((cx * cam.rx + cz * cam.rz) / zc / cam.th + 1.0f) * (RW * 0.5f);
    float jc = (1.0f - (cx * cam.ux + cy * cam.uy + cz * cam.uz) / zc / cam.tv) * (RH * 0.5f);
    float hw = s * 0.5f / zc * (RW * 0.5f) / cam.th;
    if (hw < 0.5f) hw = 0.5f;
    if (ic + hw < 0 || ic - hw > RW || jc + hw < 0 || jc - hw > RH) return;
    vis_t v;
    memset(&v, 0, sizeof v);
    v.i0 = ic - hw; v.i1 = ic + hw; v.j0 = jc - hw; v.j1 = jc + hw;
    v.ii0 = ffloor(v.i0); v.ii1 = ffloor(v.i1) + 1; v.jj0 = ffloor(v.j0); v.jj1 = ffloor(v.j1) + 1;
    v.w = v.h = 1; v.px = dot_px; v.su = 1.0f / (v.i1 - v.i0); v.sv = 1.0f / (v.j1 - v.j0);
    v.t = (int)(zc * ONE);
    int fog = fog_of(v.t);
    uint16_t col = scale565(c, lk[light_at(ffloor(x), ffloor(y), ffloor(z))]);
    v.pal[1] = fog ? blend565(col, cam.fogc, fog) : col;
    push_vis(&v);
}

static void sky_rows(void);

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
    {                                              /* the window spans 2 x 2 wonder cells at most */
        int cs = wonder_cell_size(), cx = wonder_cell(ox), cz = wonder_cell(oz);
        cam.bloom_x = (cx + 1) * cs; cam.bloom_z = (cz + 1) * cs;
        for (int k = 0; k < 4; k++) cam.bloom[k] = (uint8_t)lands_look((cx + (k & 1)) * cs, (cz + (k >> 1)) * cs);
    }
    int ey_ = ffloor(cam.ey);
    wflow_seen = false;
    for (size_t i = 0; i < sizeof wcol; i++) wflow_seen |= wcol[i] != 0;
    if (cam.map) {                                 /* no fog: the whole piece is seen */
        cam.skip = AIR; cam.sky = sky_col; cam.fogc = sky_col;
        cam.fog_mul = 0; cam.fog_sub = 0;
    } else if (get(ffloor(cam.ex), ey_, ffloor(cam.ez)) == WATER &&      /* under the surface: flowing water is lower */
        (cam.ey - (float)ey_) * 16 < (float)water_h16(ffloor(cam.ex), ey_, ffloor(cam.ez))) {
        cam.skip = WATER; cam.sky = DEEP; cam.fogc = DEEP;
        cam.fog_mul = 32.0f / (10.0f * ONE); cam.fog_sub = 4.0f;          /* murky after ~1 block */
    } else {
        cam.skip = AIR; cam.sky = sky_col; cam.fogc = sky_col;
        cam.fog_mul = 64.0f / (LK_MAX_DIST * ONE) / (1.0f - 0.15f / 16.0f * (float)mood.tense);   /* fog over the far half, */
        cam.fog_sub = 32.0f;                                              /* up to 15% nearer when tense */
    }
    cam.fog_t0 = cam.map ? TCAP : (int)(cam.fog_sub / cam.fog_mul);
    sky_rows();
    {
        float f[3] = {cam.fx, cam.fy, cam.fz}, r[3] = {cam.rx, 0, cam.rz}, u[3] = {cam.ux, cam.uy, cam.uz};
        sky_setup(f, r, u, cam.th, cam.tv, cam.sky, cam.map, cam.skip == WATER);
    }
    beams_setup();
    sky_any = sky_on || beam_any;                  /* after both: this frame's flag */
    nvis = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type) add_sprite(&mobs[i]);
    if (!eye_over) for (int k = 0; k < NFX; k++) if (fx[k].life) add_dot(fx[k].x, fx[k].y, fx[k].z, fxg[k] ? 0.15f : 0.11f, fx[k].c);
    if (e.me) {                                    /* the player (type 0 art), facing myaw */
        mob_t me = {0};
        me.x = e.mx; me.y = e.my; me.z = e.mz; me.hat = e.hat;
        me.mx = fcos(e.myaw); me.mz = fsin(e.myaw);
        add_sprite(&me);
    }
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
static struct { int16_t x, z; uint8_t y, lvl, flow, cn[4]; } wlcs[NCORES][WLC_N];   /* flow 0: flow and cn not worked out yet */
static uint32_t wlc_vers[NCORES];
#define wlc     wlcs[CORE]                  /* (each core fills its own: drawing on two cores) */
#define wlc_ver wlc_vers[CORE]

static int wlc_slot(int x, int y, int z)       /* the cache entry of a WATER cell, filled with its level */
{
    if (wlc_ver != world_ver) {
        for (int k = 0; k < WLC_N; k++) wlc[k].y = 0xFF;
        wlc_ver = world_ver;
    }
    unsigned k = ((unsigned)x * 7u + (unsigned)z * 13u + (unsigned)y * 3u) & (WLC_N - 1);
    if (wlc[k].x != x || wlc[k].z != z || wlc[k].y != y) {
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
            if (!wlc[k].flow) {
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
        march(e[0] + dx * r, e[1] + dy * r, e[2] + dz * r, dx, dy, dz, maxd - t0, cam.skip, true, h);
        h->wh = 16; h->flow = 0;
        if (h->b != AIR) h->t += t0;
        if (h->b != WATER) return;
        c[0] = h->x; c[1] = h->y; c[2] = h->z;
        tf = (float)h->t * (1.0f / ONE);
    }
}

/* What a hit looks like (o: where its ray started; map: the map view, a constant where it is called). */
static inline __attribute__((always_inline)) void shade(const hit_t *h, float ox, float oy, float oz, float dx, float dy, float dz, bool map, samp_t *s)
{
    float tf = (float)h->t * (1.0f / ONE);
    float hx = ox + dx * tf - cam.bx, hy = oy + dy * tf, hz = oz + dz * tf - cam.bz;
    float u, v;
    int face, plane, qx = h->x, qy = h->y, qz = h->z;      /* q: the air cell in front of the face */
    bool sub = (bflag[h->b] & F_SUB) || is_bed(h->b) || h->wh < 16;         /* small boxes (and low water) are lit by their own cell */
    if (h->side == 0)      { u = hz; v = hy; face = 0; plane = h->x; if (!sub) qx -= dx < 0 ? -1 : 1; }
    else if (h->side == 1) { u = hx; v = hz; face = dy < 0 ? 1 : 2; plane = (h->y * 16 + h->wh) | (h->wh < 16 ? ((h->x & 1) | (h->z & 1) << 1) << 11 : 0);   /* sloped: each cell its own */ if (!sub) qy -= dy < 0 ? -1 : 1; }
    else if (h->side == 2) { u = hx; v = hy; face = 3; plane = h->z; if (!sub) qz -= dz < 0 ? -1 : 1; }
    else                   { u = hx; v = hy; face = h->b == BLOOM ? cam.bloom[(h->x >= cam.bloom_x) | (h->z >= cam.bloom_z) << 1] : 0; plane = h->x; }   /* a plant picture (a bloom: its land's look) */
    if (h->b == DOOR) face = h->side == 1 ? 2 : get(h->x, h->y - 1, h->z) == DOOR;   /* its own faces: lower, upper half, edges */
    int lvl = 7;
    if (!(bflag[h->b] & (F_LIGHT | F_GLOW))) lvl = light_at(qx, qy, qz);
    if (is_bed(get(qx, qy, qz))) {                         /* the lit cell is a bed (solid, so dark): take the brightest air around it; the bed's own faces, and a wall behind it */
        static const int8_t bn[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        lvl = 0;
        for (int i = 0; i < 5; i++) { int l = light_at(qx + bn[i][0], qy + bn[i][1], qz + bn[i][2]); if (l > lvl) lvl = l; }
    }
    if (map && lvl < sky_S && ((float)qx < cam.lo[0] || (float)qx >= cam.hi[0] || (float)qz < cam.lo[2] || (float)qz >= cam.hi[2]))
        lvl = sky_S;                                       /* a cut side of the map: in the open */
    if (h->b == GRAVE && lvl < 3) lvl = 3;                 /* a grave shows faintly in the dark; it lights nothing */
    int tg = h->x == tgt_x && h->y == tgt_y && h->z == tgt_z;
    s->b = h->b; s->face = face; s->k = lk[lvl]; s->tg = tg; s->t = h->t; s->wa = 32;
    s->u = (int)(u * (8.0f * ONE)); s->v = (int)(v * (8.0f * ONE));
    s->key = h->b | face << 6 | lvl << 8 | tg << 11 | (plane & 0xFFFF) << 12;
}

static inline uint16_t color(int b, int face, int k, int tg, int u, int v, int t);

static inline __attribute__((always_inline)) void sample(float ox, float oy, float oz, float dx, float dy, float dz, int maxd, bool map, samp_t *s)
{
    hit_t h;
    march(ox, oy, oz, dx, dy, dz, maxd, cam.skip, true, &h);
    h.wh = 16; h.flow = 0;
    if (h.b == WATER && wflow_seen) low_water(ox, oy, oz, dx, dy, dz, maxd, &h);
    if (h.b == AIR) { s->key = 0; s->t = TCAP; s->wa = 32; return; }
    shade(&h, ox, oy, oz, dx, dy, dz, map, s);
    if (h.b != WATER) return;
    if (h.flow && h.flow != 5) {                            /* moving water: the texture runs downhill (or down) */
        int off = (int)(wanim & 7) << FX, fx = (h.flow - 1) / 3 - 1, fz = (h.flow - 1) % 3 - 1;
        if (h.flow == FLOW_FALL) { if (h.side != 1) s->v += off; }
        else if (h.side == 1) { s->u -= fx * off; s->v -= fz * off; }
        else s->u -= (h.side == 0 ? fz : fx) * off;
        s->key |= (int)((unsigned)h.flow << 28);
        flow_drawn = true;
    }
    if (cam.skip == WATER) return;                          /* under water: as before */
    /* seen from above it is slightly clear: what is under it shows through, less the deeper it is */
    float r = (float)h.t * (1.0f / ONE) + 1.0f / 256;
    int see = maxd - (int)(r * ONE);
    hit_t g;
    march(ox + dx * r, oy + dy * r, oz + dz * r, dx, dy, dz, see < WSEE * ONE ? see : WSEE * ONE, WATER, true, &g);
    int wa = g.b == AIR ? 32 : 20 + (g.t * 3 >> FX);         /* 20/32 water at the surface, solid ~4 blocks down */
    if (wa >= 32) return;
    samp_t b;
    g.wh = 16; g.flow = 0;
    shade(&g, ox + dx * r, oy + dy * r, oz + dz * r, dx, dy, dz, map, &b);
    b.t += (int)(r * ONE);
    s->under = color(b.b, b.face, b.k, b.tg, b.u, b.v, b.t);
    s->wa = wa;
}

/* The aimed block's outline: near black on a bright pixel, pale on a dark one
 * (night, caves), so it shows wherever the block is. */
static inline uint16_t outline_of(uint16_t c)
{
    int lum = (c >> 11) * 8 * 77 + ((c >> 5) & 63) * 4 * 150 + (c & 31) * 8 * 29;   /* 0..255 << 8 */
    return lum > 110 << 8 ? scale565(c, 4) : blend565(c, RGB565(255, 255, 255), 20);
}

static inline __attribute__((always_inline)) uint16_t color(int b, int face, int k, int tg, int u, int v, int t)
{
    int tu = (u >> FX) & 7, tv = (v >> FX) & 7;
    uint16_t c = TEXC(b, face, tv, tu);
    bool line = false;
    if (tg) {
        int fu = (u >> (FX - 2)) & 31, fv = (v >> (FX - 2)) & 31;   /* 1/32 of a block */
        line = fu == 0 || fu == 31 || fv == 0 || fv == 31;           /* outline: 1/32 wide */
        if (!line && crack_stage && crackm[tv][tu] <= crack_stage) c = scale565(c, 19);
    }
    if (k < 32) c = (uint16_t)(scale565(c, k) + moon_add[k]);
    if (t > cam.fog_t0) {
        int fog = (int)((float)t * cam.fog_mul - cam.fog_sub);
        c = blend565(c, cam.fogc, fog > 32 ? 32 : fog);
    }
    if (line) c = outline_of(c);
    return c;
}

static inline __attribute__((always_inline)) uint16_t color_of(const samp_t *s)   /* (a sky sample: sky_row[j], the caller's) */
{
    uint16_t c = color(s->b, s->face, s->k, s->tg, s->u, s->v, s->t);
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

static inline __attribute__((always_inline)) void trace(int i, int j, bool map, samp_t *s)
{
    float a = cam.tv * (1.0f - (2.0f * (float)j + 1.0f) * (1.0f / RH));
    float b = cam.th * ((2.0f * (float)i + 1.0f) * (1.0f / RW) - 1.0f);
    if (map) { map_trace(b, a, s); return; }
    sample(cam.ex, cam.ey, cam.ez, cam.fx + cam.rx * b + cam.ux * a, cam.fy + cam.uy * a, cam.fz + cam.rz * b + cam.uz * a, LK_MAX_DIST * ONE, false, s);
}

static int plot_ys0[NCORES], plot_ys1[NCORES];   /* the screen rows rows() may write (a strip's: no others exist) */
#define plot_y0 plot_ys0[CORE]
#define plot_y1 plot_ys1[CORE]

static void plot(uint16_t *fb, int i, int j, uint16_t col)
{
    uint16_t *p = fb + (VY + j * LK_SCALE) * SCREEN_W + VX + i * LK_SCALE;
    for (int y = 0; y < LK_SCALE; y++)
        for (int x = 0; x < LK_SCALE; x++) p[y * SCREEN_W + x] = col;
}

/* plot for a grid row that sticks out of plot_y0..plot_y1 (a part that does not start or end on one). */
static void plot_part(uint16_t *fb, int i, int j, uint16_t col)
{
    int y0 = VY + j * LK_SCALE;
    uint16_t *p = fb + y0 * SCREEN_W + VX + i * LK_SCALE;
    for (int y = 0; y < LK_SCALE; y++)
        if (y0 + y >= plot_y0 && y0 + y < plot_y1)
            for (int x = 0; x < LK_SCALE; x++) p[y * SCREEN_W + x] = col;
}

/* The nearest mob covering ray (i, j) in front of the world, else col. */
static uint16_t mob_px(int i, int j, int t, uint16_t col, unsigned mask)
{
    float fi = (float)i + 0.5f, fj = (float)j + 0.5f;
    for (int k = 0; k < nvis; k++) {
        if (!(mask & (1u << k))) continue;
        const vis_t *v = &vis[k];
        if (v->t >= t) break;                                   /* sorted: the rest are farther */
        if (fi < v->i0 || fi >= v->i1 || fj < v->j0 || fj >= v->j1) continue;
        int tu = (int)((fi - v->i0) * v->su), tv = (int)((fj - v->j0) * v->sv);
        if (tu >= v->w || tv >= v->h) continue;             /* float edge */
        if (v->flip) tu = v->w - 1 - tu;
        int idx = v->px[tv * v->w + tu];
        if (idx) return v->pal[idx];
    }
    return col;
}

/* The red flash of a hit: the view's rim blends toward red, fading inward over E pixels. */
void view_fade(uint16_t *fb, int y0, int y1, int k)
{
    int s = k >= 30 ? 32 : k * 32 / 30;
    s = s * s * (96 - 2 * s) >> 10;                        /* smooth-step: eases out of the light and into it */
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

/* The sky by elevation: the zenith deeper and bluer, the horizon paler and warmer (sunset: orange under a
 * violet sky; night: a lighter band the hills stand against), from the hour's one colour (sky_col); the
 * fog's colour is the horizon's, so distance and sky agree. One colour per ray row, set up with the camera. */
static uint16_t sky_row[RH];

static void sky_rows(void)
{
    if (cam.map || cam.skip == WATER) { for (int j = 0; j < RH; j++) sky_row[j] = cam.sky; return; }
    int r = (sky_col >> 11) * 255 / 31, g = ((sky_col >> 5) & 63) * 255 / 63, b = (sky_col & 31) * 255 / 31;
    int zr = r * 140 >> 8, zg = g * 180 >> 8, zb = b;
    int hr = r * 372 / 256 + 6, hg = g * 320 / 256 + 6, hb = b * 277 / 256 + 6;
    uint16_t zenith = RGB565(zr, zg, zb), horizon = RGB565(hr > 255 ? 255 : hr, hg > 255 ? 255 : hg, hb > 255 ? 255 : hb);
    cam.fogc = horizon;
    if (mood.cave) cam.fogc = blend565(cam.fogc, RGB565(14, 16, 24), mood.cave * 2);   /* a cave: distance is the dark */
    if (mood.tense) cam.fogc = blend565(cam.fogc, RGB565(20, 28, 70), mood.tense / 2); /* tension: nearer, colder */
    for (int j = 0; j < RH; j++) {
        float a = cam.tv * (1.0f - (2.0f * (float)j + 1.0f) * (1.0f / RH));
        float n = 1.0f + a * a, q = n > 1.5f ? 1.25f : 1.0f;    /* 1/sqrt(n): Newton from a near guess */
        for (int k = 0; k < 3; k++) q = q * (1.5f - 0.5f * n * q * q);
        float sl = (cam.fy + cam.uy * a) * q;                   /* the sine of the row's elevation */
        int t = sl <= 0 ? 0 : sl >= 0.7f ? 32 : (int)(sl * (32.0f / 0.7f));
        t = t * (64 - t) >> 5;                                  /* ease out: most of the change is low, where it is seen */
        sky_row[j] = blend565(horizon, zenith, t);
        if (mood.cave) sky_row[j] = blend565(sky_row[j], cam.fogc, mood.cave * 2 * (32 - t) / 32);   /* in a cave, a ray that runs out of distance is dark, not sky: only high rows keep the sky */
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
    static const uint8_t tone[NMOB][2] = {{0, 4}, {1, 0}, {0, 5}, {0, 5}, {0, 5}};   /* the body's colour, its shadow side's ('f'; the gloom's dark 'a') */
    const art_t *a = &creature_art[type];
    memcpy(lit, a->rgb[tone[type][0]], 3); memcpy(shade, a->rgb[tone[type][1]], 3);
}

void render_creature_info(int type, int *tw, int *th, float *bw, float *bh, int *frames)   /* a creature's art (tests) */
{
    const art_t *a = &creature_art[type];
    *tw = a->w; *th = a->h; *bw = a->bw; *bh = a->bh; *frames = creature_walk[type].n ? 4 : 1;   /* still, two steps, the blink */
}

/* Per core (drawing on two cores): */
static samp_t row_bufs[NCORES][2][RW / G + 1];   /* two rows of grid corners */
static uint32_t cont_gens[NCORES];               /* the frame cont_gj is from */
static int cont_gjs[NCORES] = {[0 ... NCORES - 1] = -1}, cont_ats[NCORES];   /* the last grid row traced (in row_buf[cont_at]): the next strip starts there */

/* A new frame (or a full redraw) starts: strips drawn from here on may share the grid row between
   them. whole: all of the view is drawn this time, so moving water in it is found again. */
void render_frame(bool whole)
{
    rgen++;
    if (whole) flow_drawn = false;
}

/* One row of grid cells: the corners in top_row and bot_row, the pixels between them. part: a
   constant, the row sticks out of the rows being drawn (each pixel row is tested then). */
static inline __attribute__((always_inline)) void grid_row(uint16_t *fb, int gj, const samp_t *top_row, const samp_t *bot_row,
                                                           unsigned rmask, bool map, bool part)
{
    for (int gi = 0; gi < RW / G; gi++) {
        const samp_t *A = &top_row[gi], *B = &top_row[gi + 1], *C = &bot_row[gi], *D = &bot_row[gi + 1];
        bool flat = A->key == B->key && A->key == C->key && A->key == D->key &&
                    !(A->key && (bflag[A->b] & F_CROSS));  /* gaps between corners */
        bool clear = flat && A->key && A->b == WATER &&     /* clear water in the patch: blend what is under */
                     (A->wa < 32 || B->wa < 32 || C->wa < 32 || D->wa < 32);
        unsigned cmask = 0;
        for (int k = 0; rmask && k < nvis; k++)
            if ((rmask & (1u << k)) && vis[k].ii1 > gi * G && vis[k].ii0 < (gi + 1) * G) cmask |= 1u << k;
        bool mark = sky_any;                                /* this block's columns hold a pillar, the moon or a star? */
        if (mark && !beam_any) { mark = false; for (int c = 0; c < G; c++) mark |= sky_ci[gi * G + c] != 0; }
        for (int jj = 0; jj < G; jj++)
            for (int ii = 0; ii < G; ii++) {
                int i = gi * G + ii, j = gj * G + jj, t;
                uint16_t col;
                if (ii == 0 && jj == 0) { col = A->key ? color_of(A) : sky_row[j]; t = A->t; }
                else if (flat && !A->key) { col = sky_row[j]; t = TCAP; }
                else if (flat) {
                    int wa = (G - ii) * (G - jj), wb = ii * (G - jj), wc = (G - ii) * jj, wd = ii * jj;
                    t = (A->t * wa + B->t * wb + C->t * wc + D->t * wd) >> (2 * LG2);
                    col = color(A->b, A->face, A->k, A->tg,
                                (A->u * wa + B->u * wb + C->u * wc + D->u * wd) >> (2 * LG2),
                                (A->v * wa + B->v * wb + C->v * wc + D->v * wd) >> (2 * LG2), t);
                    int a = clear ? (A->wa * wa + B->wa * wb + C->wa * wc + D->wa * wd) >> (2 * LG2) : 32;
                    if (a < 32) {                    /* what is under it, between the corners */
                        uint16_t ua = A->wa < 32 ? A->under : col, ub = B->wa < 32 ? B->under : col;
                        uint16_t uc = C->wa < 32 ? C->under : col, ud = D->wa < 32 ? D->under : col;
                        uint16_t un = blend565(blend565(ua, ub, ii * 32 / G), blend565(uc, ud, ii * 32 / G), jj * 32 / G);
                        col = blend565(un, col, a);
                    }
                } else {
                    samp_t s;
                    trace(i, j, map, &s);
                    col = s.key ? color_of(&s) : sky_row[j];
                    t = s.t;
                }
                if (mark && t >= TCAP) {                               /* the sky: the moon and stars, then a pillar over them */
                    if (sky_on) col = sky_px(i, j, col);
                    if (beam_any && beam_c[i] && j >= beam_top[i] && j <= beam_bot) col = beam_c[i];
                }
                if (cmask) col = mob_px(i, j, t, col, cmask);
                if (part) plot_part(fb, i, j, col); else plot(fb, i, j, col);   /* part: a constant */
            }
    }
}

/* map: a constant, so the usual view has no test of it per ray. */
static inline __attribute__((always_inline)) void rows(uint16_t *fb, int y0, int y1, bool map)
{
    const int ch = LK_SCALE * G;                                /* pixels per grid row */
    int gj0 = (y0 - VY) / ch, gj1 = (y1 - VY + ch - 1) / ch;
    if (gj0 < 0) gj0 = 0;
    if (gj1 > RH / G) gj1 = RH / G;
    if (gj0 >= gj1) return;
    plot_y0 = y0; plot_y1 = y1;

    const int core = CORE;
    samp_t (*row_buf)[RW / G + 1] = row_bufs[core];
    samp_t *top_row = row_buf[0], *bot_row = row_buf[1];
    if (cont_gens[core] == rgen && cont_gjs[core] == gj0) { top_row = row_buf[cont_ats[core]]; bot_row = row_buf[cont_ats[core] ^ 1]; }   /* the strip above traced it */
    else for (int gi = 0; gi <= RW / G; gi++) trace(gi * G, gj0 * G, map, &top_row[gi]);

    for (int gj = gj0; gj < gj1; gj++) {
        bool part = VY + gj * ch < y0 || VY + (gj + 1) * ch > y1;   /* (strips start and end on grid rows) */
        for (int gi = 0; gi <= RW / G; gi++) trace(gi * G, (gj + 1) * G, map, &bot_row[gi]);
        unsigned rmask = 0;
        for (int k = 0; k < nvis; k++)
            if (vis[k].jj1 > gj * G && vis[k].jj0 < (gj + 1) * G) rmask |= 1u << k;
        if (part) grid_row(fb, gj, top_row, bot_row, rmask, map, true);
        else grid_row(fb, gj, top_row, bot_row, rmask, map, false);
        samp_t *tmp = top_row; top_row = bot_row; bot_row = tmp;
    }
    cont_gens[core] = rgen; cont_gjs[core] = gj1; cont_ats[core] = top_row == row_buf[0] ? 0 : 1;
    g_gfx.px += (uint32_t)(LK_VIEW_W * (gj1 - gj0) * ch);
}

void render_rows(uint16_t *fb, int y0, int y1)
{
    if (cam.map) rows(fb, y0, y1, true); else rows(fb, y0, y1, false);
}

/* While moving water is in view, its texture's step: the view redraws as it moves. */
uint32_t render_water_sig(void) { return flow_drawn ? (wanim & 7) + 1 : 0; }

size_t render_ram(void)
{
    return sizeof fx + sizeof fxg + sizeof beam_c + sizeof beam_top + sizeof tex + sizeof tex_pal + sizeof tex_off + sizeof tex_n + sizeof tex_end + sizeof crackm + sizeof cutm + sizeof vis + sizeof creature_px + sizeof back_px + sizeof side_px + sizeof hat_px + sizeof heart_px + sizeof drop_px + sizeof puff_px + sizeof cam + sizeof wlcs +
           sizeof row_bufs + sizeof sky_row;
}

void render_init(void) { tex_init(); sprites_init(); }

uint16_t blend565_(uint16_t c, uint16_t sc, int f) { return blend565(c, sc, f); }
