/*
 * render_tex.c - the blocks' textures, made at start from a few colours each (no image files): every block's
 * 8x8 faces and palettes, cracks, plant cut-outs, and grass and leaves for each season. render.c samples them.
 */
#include "lightkeep.h"
#include "render_int.h"

uint16_t tex_n[NBLOCK - 1], tex_end;   /* colours in each palette; the pool used up to tex_end */

/* A land's look on its blocks (a column's LOOK_*, world.h): each block that shows it has a palette a variant, made from
   its own after the pool's end, so a texel costs the same to draw. Grass and leaves by the climate: tints on the green
   texels only (autumn's, blossom and snow stay), as the real ones (cured gold grass on dry land, dark blue-green
   conifers in the cold, deep green on wet land; Minecraft's biome colour map does the same by warmth and rain); bare
   ground after a fire black with ash; dead wood bleached silver, or charred black by a fire. Stone and cobble by the
   climate too: moss on a third of their grain where the land is wet, sun-warmed tan on dry land, a cold blue-grey with
   pale lichen in the cold. Winter's snow by the climate: none on a dry land's grass and leaves (too little falls), half
   the green under it in the cold (a snowbound land), as made elsewhere. Water by the climate, as real water's colour is
   what is in it and under it (Minecraft's biome water colours do the same): clear turquoise on dry land (little life in
   it, pale sand under: light comes back off the floor), a dark deep blue in the cold, green-brown on wet land (plankton
   and the tea of dead leaves); render.c makes the dry land's clearer and the wet land's murkier. */
static void tex_compact(void);
static void tex_trim(int b, int keep);
static int tex_rows(int b, int rs[2]);
uint16_t look_po[LOOK_ROWS][4];
int look_winter;
static int tex_season;
const int8_t look_row[NBLOCK] = {[GRASS] = 1, [LEAVES] = 2, [DIRT] = 3, [LOG] = 4, [LOG_X] = 5, [LOG_Z] = 6, [STONE] = 7, [COBBLE] = 8, [WATER] = 9, [SAND] = 10, [FARMLAND] = 11};
static const uint8_t look_nv[LOOK_ROWS] = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4};

/* sh: the colour's shade in its palette, 0 its darkest, 255 its brightest. On a grown tile (grow.c) the shade says
   where a texel is (a crack, a lit lip, a fissure), so a land's moss, lichen and cured tips go where they grow. */
static uint16_t look_colour(int row, int v, int i, int sh, uint16_t c)
{
    int r = c >> 11 << 3, g = (c >> 5 & 63) << 2, b = (c & 31) << 3, l = (r * 77 + g * 150 + b * 29) >> 8;
    static const uint16_t tint[2][3][3] = {{{410, 235, 243}, {170, 205, 275}, {141, 243, 192}},    /* grass: dry, cold, lush (of 256) */
                                           {{435, 243, 256}, {166, 179, 346}, {140, 269, 205}}};   /* leaves */
    if (row == 10) {                                       /* farmland by its soil food: tired, poor, spent fade to a pale dusty tan */
        int k = l * 5 / 4 + 20;
        r += (k + 12 - r) * v / 4; g += (k + 2 - g) * v / 4; b += (k - 16 - b) * v / 4;
    } else if (row == 8) {                                 /* water: dry, cold, wet (of 256) */
        static const uint16_t wt[3][3] = {{243, 435, 282}, {218, 205, 230}, {486, 320, 154}};
        r = r * wt[v - 1][0] >> 8; g = g * wt[v - 1][1] >> 8; b = b * wt[v - 1][2] >> 8;
    } else if (row == 9) {                                 /* sand: bright dry, grey cold, dark wet (a shore, a wet land) */
        static const uint16_t st[3][3] = {{275, 260, 215}, {225, 235, 255}, {185, 175, 150}};
        r = r * st[v - 1][0] >> 8; g = g * st[v - 1][1] >> 8; b = b * st[v - 1][2] >> 8;
    } else if (row >= 6) {                                 /* stone, cobble */
        if (v == 3 && sh < 80) { r = l * 70 / 256 + 20; g = l * 130 / 256 + 30; b = l * 50 / 256 + 10; }   /* moss: in the damp cracks */
        else if (v == 3) { r = r * 205 >> 8; g = g * 226 >> 8; b = b * 205 >> 8; }   /* wet stone darker, a film of algae on it */
        else if (v == 1) { r = r * 290 >> 8; g = g * 250 >> 8; b = b * 200 >> 8; }    /* sun-warmed tan */
        else if (v == 2) { if (sh > 200) { r = l * 290 / 256 + 30; g = l * 300 / 256 + 32; b = l * 250 / 256 + 20; } else { r = r * 220 >> 8; g = g * 236 >> 8; b = b * 280 >> 8; } }   /* pale lichen on the lit lips, blue-grey */
    } else if (row < 2) {
        if (look_winter && r > 190 && g > 190 && b >= r) {     /* winter's snow */
            if (v != 1) return c;
            r = l * 170 / 256; g = l * 150 / 256; b = l * 80 / 256;   /* a dry land's: no snow, cured grass */
        } else if (g < r + 12 || g < b + 12) {             /* not green: autumn's, blossom, the soil */
            if (tex_season == AUTUMN && row == 0 && v && r >= g + 20) {   /* autumn grass: each land's own yellowing */
                if (v == 1) { r = (r + l) * 150 >> 8; g = (g + l) * 135 >> 8; b = (b + l) * 100 >> 8; }   /* dry: dull bleached straw */
                else if (v == 2) { r = (r + l) * 120 >> 8; g = (g + l) * 140 >> 8; b = (b + l) * 130 >> 8; }   /* cold: grey-olive */
                else { r = l + (r - l) * 12 / 8; g = l + (g - l) * 11 / 8; b = l + (b - l) * 7 / 8; }   /* lush: deep gold */
                return RGB565(r > 255 ? 255 : r < 0 ? 0 : r, g > 255 ? 255 : g < 0 ? 0 : g, b > 255 ? 255 : b < 0 ? 0 : b);
            }
            if (tex_season != AUTUMN || row != 1 || v == 0 || r < g + 20) return c;
            if (v == 2) { r = l * 45 / 256; g = l * 110 / 256 + 10; b = l * 80 / 256; }   /* the cold's conifers keep their dark green */
            else if (v == 1) { r = (r + l) * 100 >> 8; g = (g + l) * 100 >> 8; b = (b + l) * 85 >> 8; }   /* a dry land's leaves dull and brown (drought), no blaze */
            else { r = l + (r - l) * 13 / 8; g = l + (g - l) * 13 / 8; b = l + (b - l) * 13 / 8; if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0; }   /* a wet land's: the full red and gold */
        }
        else if (look_winter && v == 2 && sh < 140) { r = 228; g = 236; b = 245; }   /* the cold's: snowbound */
        else {
        const uint16_t *t = tint[row][v - 1];
        r = r * t[0] >> 8; g = g * t[1] >> 8; b = b * t[2] >> 8;
        if (row == 0) {                                    /* the grass's own blades by its place, as the leaf's: a share of the shades change kind */
            int k = (l * 250 >> 8) + 10;
            if (v == 1 && sh > 205) { r = k + 50; g = k + 30; b = k - 25; }                           /* dry: the tips cured to straw */
            else if (v == 2 && sh > 190) { r = l * 120 >> 8; g = (l * 180 >> 8) + 5; b = (l * 190 >> 8) + 5; }   /* cold: frost-grey tips */
            else if (v == 3 && sh > 200) { r = (l * 85 >> 8) + 4; g = (l * 310 >> 8) + 20; b = (l * 125 >> 8) + 10; }   /* lush: bright new blades */
        }
        if (row == 1) {                                    /* the leaf's own grain by its place, not only its colour: a share of the shades change kind */
            int k = (l * 333 >> 8) + 20;
            if (v == 1 && i % 3 == 0) { r = k + 70; g = k + 40; b = k - 25; }                         /* dry: curled straw-yellow leaves among the green */
            else if (v == 2 && i % 4 == 0) { r = l * 90 >> 8; g = (l * 190 >> 8) + 30; b = (l * 170 >> 8) + 30; }   /* cold: pale needle tips */
            else if (v == 3 && i % 3 == 0) { r = (l * 150 >> 8) + 10; g = (l * 330 >> 8) + 15; b = (l * 90 >> 8); }   /* lush: glossy new leaf */
        }
        }
    } else if (row == 2 && v >= 2) {                       /* soil: pale and dry, or dark and damp (wet or cold land) */
        static const uint16_t dt[2][3] = {{300, 270, 220}, {165, 170, 160}};
        const uint16_t *t = dt[v - 2];
        r = r * t[0] >> 8; g = g * t[1] >> 8; b = b * t[2] >> 8;
    } else if (row >= 3 && v == 3) {                        /* living wood in a wet or cold land: dark, damp, moss in the fissures */
        if (sh < 50) { r = l * 80 / 256 + 14; g = l * 118 / 256 + 24; b = l * 54 / 256 + 8; }
        else { r = r * 190 >> 8; g = g * 205 >> 8; b = b * 175 >> 8; }
    } else if (row == 2 || v == 2) { int k = row == 2 ? l * 80 / 256 + 16 : l * 64 / 256 + 6; r = k + 6; g = k + 3; b = k; }   /* ash, char */
    else { int k = l * 333 / 256 + 20; r = k + 6; g = k + 3; b = k; }   /* bleached */
    return RGB565(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

/* The wild plants' leaves by their place (climate.c leaf_tone, world.h PT_*), from a leaf's colour l565: is it a grass
   blade (cured to straw in a dry summer), the season. Each a transform of the colour, so a season's palette carries
   into its tones. */
static int pics_season = SUMMER;
static const char *const form_parts[PF_N];
static uint16_t tone_colour(int t, uint16_t c, bool blade)
{
    int r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31, l = (r * 77 + g * 150 + b * 29) >> 8;
    switch (t) {
    case PT_DRY:
        if (blade && (pics_season == SUMMER || pics_season == AUTUMN)) { r = l + 40; g = l + 26; b = (l * 200 >> 8) + 6; break; }   /* cured straw, a pale tan */
        r = ((r * 90 + (l * 243 >> 8) * 166) >> 8) + 12;   /* a waxy bloom: grey, toward blue, paler */
        g = ((g * 90 + (l * 287 >> 8) * 166) >> 8) + 12;
        b = ((b * 90 + (l * 276 >> 8) * 166) >> 8) + 16;
        break;
    case PT_SHADE: r = r * 160 >> 8; g = g * 205 >> 8; b = (b * 215 >> 8) + 4; break;   /* deeper, bluer */
    case PT_POOR: r = r + ((g - r) * 154 >> 8) + 20; g += 10; b = b * 140 >> 8; break;  /* yellow-green, pale */
    case PT_COLD: { int r2 = (r * 192 + g * 90) >> 8; g = g * 160 >> 8; b = (b * 230 >> 8) + 24; r = r2; break; }   /* red to purple */
    }
    return RGB565(r < 0 ? 0 : r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

/* Their palettes: the sapling's (grass, reeds, ferns) and the herbs' leaves (forbs, cushions, cacti: FLOWER_W's, the
   same in every flower block but the petals), each tone a copy of the palette's wild part from its first leaf colour on,
   the leaves turned, the rest as they are. Past the looks; base where the pool has no room (it has: see TEX_PAL). */
uint16_t plant_po[PT_N - 1][2];
static int plant_tones(int at)
{
    for (int k = 0; k < 2; k++) {
        int b = k ? FLOWER_W : SAPLING, o = tex_off[b - 1], n = tex_n[b - 1], lo = 256;
        uint8_t leaf[32] = {0}, blade[32] = {0};
        for (int pf = 0; pf < PF_N; pf++) {
            if (pf == PF_MUSH || form_own[pf] != k) continue;
            for (int i = 0; form_parts[pf][i]; i++) {
                int ch = form_parts[pf][i];
                if (strchr("pchx", ch)) continue;          /* petals, centres, heads, spines: not leaves */
                for (int v = 0; v < 8; v++) {
                    int c = tex[b - 1][form_face[pf]][v][form_col0[pf] + i];
                    leaf[c >> 3] |= (uint8_t)(1 << (c & 7));
                    if (pf == PF_GRASS) blade[c >> 3] |= (uint8_t)(1 << (c & 7));
                    if (c < lo) lo = c;
                }
            }
        }
        for (int t = 1; t < PT_N; t++) {
            plant_po[t - 1][k] = (uint16_t)o;
            if (lo >= n || at + n - lo > TEX_PAL) continue;
            plant_po[t - 1][k] = (uint16_t)(at - lo);
            for (int i = lo; i < n; i++) tex_pal[at + i - lo] = leaf[i >> 3] >> (i & 7) & 1 ? tone_colour(t, tex_pal[o + i], blade[i >> 3] >> (i & 7) & 1) : tex_pal[o + i];
            at += n - lo;
        }
    }
    return at;
}
int tex_used;                                              /* the pool's end past the looks and tones (tests) */

/* The variants, after every change to the palettes (they live past tex_end, which the next tex_set may take). */
static void tex_looks(void)
{
    tex_compact();                                         /* (the pool packed: room for them, about 340 colours) */
    int at = tex_end;
    for (int row = 0; row < LOOK_ROWS; row++) {
        int b = 0;
        while (look_row[b] != row + 1) b++;
        int o = tex_off[b - 1], n = tex_n[b - 1];
        int lo = 255, hi = 0;
        for (int i = 0; i < n; i++) { uint16_t c = tex_pal[o + i]; int l = ((c >> 11 << 3) * 77 + ((c >> 5 & 63) << 2) * 150 + ((c & 31) << 3) * 29) >> 8; if (l < lo) lo = l; if (l > hi) hi = l; }
        for (int v = 0; v < 4; v++) {
            look_po[row][v] = (uint16_t)o;
            if (!v || v >= look_nv[row] || at + n > TEX_PAL) continue;   /* (never with TEX_PAL's margin) */
            look_po[row][v] = (uint16_t)at;
            for (int i = 0; i < n; i++) tex_pal[at + i] = look_colour(row, v, i, ((((tex_pal[o + i] >> 11 << 3) * 77 + ((tex_pal[o + i] >> 5 & 63) << 2) * 150 + ((tex_pal[o + i] & 31) << 3) * 29) >> 8) - lo) * 255 / (hi - lo + 1), tex_pal[o + i]);
            at += n;
        }
    }
    tex_used = plant_tones(at);
    for (int v = 0; v < 4; v++) look_po[look_row[LOG_X] - 1][v] = look_po[look_row[LOG_Z] - 1][v] = look_po[look_row[LOG] - 1][v];   /* lying logs: the log's */
    leaf_gap = 0xFF;                                       /* the leaf tile's gaps, by their colour (the pool's packing moves texel values) */
    for (int i = 0; i < tex_n[LEAVES - 1]; i++) if (tex_pal[tex_off[LEAVES - 1] + i] == leaf_gap_565()) leaf_gap = (uint8_t)i;
}
uint8_t leaf_gap = 0xFF;

/* Keep only the colours block b's texels use (texel `keep`, being rewritten, counts as unused). */
static void tex_trim(int b, int keep)
{
    int rs[2], nr = tex_rows(b + 1, rs);
    uint8_t map[256];
    uint16_t *p = &tex_pal[tex_off[b]];
    uint8_t used[32] = {0};
    for (int r = 0; r < nr; r++) {
        uint8_t *t = &tex[rs[r]][0][0][0];
        for (int i = 0; i < 256; i++) if (rs[r] * 256 + i != keep) used[t[i] >> 3] |= (uint8_t)(1 << (t[i] & 7));
    }
    int n = 0;
    for (int c = 0; c < tex_n[b]; c++) if (used[c >> 3] >> (c & 7) & 1) { map[c] = (uint8_t)n; p[n++] = p[c]; }
    for (int r = 0; r < nr; r++) {
        uint8_t *t = &tex[rs[r]][0][0][0];
        for (int i = 0; i < 256; i++) t[i] = rs[r] * 256 + i == keep ? 0 : map[t[i]];
    }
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

/* The tiles whose texels index block b's palette (a lying log's two hold the log's ends and grass's sides). */
static int tex_rows(int b, int rs[2])
{
    int n = 0;
    if (b != LOG_X && b != LOG_Z) rs[n++] = b - 1;
    if (b == LOG) rs[n++] = TILE_RINGS;
    if (b == GRASS) rs[n++] = TILE_GSIDE;
    return n;
}

void tex_put(int blk, int row, int i, uint16_t c)
{
    int b = blk - 1;
    uint8_t *t = &tex[row][0][0][0];
    uint16_t *p = &tex_pal[tex_off[b]];
    for (int k = 0; k < tex_n[b]; k++) if (p[k] == c) { t[i] = (uint8_t)k; return; }
    if (tex_n[b] == 256) tex_trim(b, row * 256 + i);       /* every colour taken: drop those no texel uses */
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
void tex_set(int blk, int f, int v, int u, uint16_t c) { tex_put(blk, blk - 1, (f * 8 + v) * 8 + u, c); }

/* Grown blocks' faces (render_int.h): x side, top, bottom, z side. A lying log's bark runs along it, its rings on its ends. */
const uint8_t grown[NBLOCK][4] = {
    [GRASS] = {G_SIDE, G_FREE, G_UNDER, G_SIDE}, [DIRT] = {G_FREE, G_FREE, G_FREE, G_FREE},
    [STONE] = {G_BEDS, G_FREE, G_FREE, G_BEDS}, [SAND] = {G_ROWS, G_ROWS, G_ROWS, G_ROWS},
    [GRAVEL] = {G_FREE, G_FREE, G_FREE, G_FREE}, [BEDROCK] = {G_FREE, G_FREE, G_FREE, G_FREE},
    [LEAVES] = {G_FREE, G_FREE, G_FREE, G_FREE},
    [LOG] = {G_BARK, G_RING, G_RING, G_BARK}, [LOG_X] = {G_RING, G_BARKS, G_BARKS, G_BARKS}, [LOG_Z] = {G_BARKS, G_BARK, G_BARK, G_RING},
};
/* A face's light (render.c folds it into k for a grown block, whose one tile serves every face; a made block has it in its texels). */
const uint8_t grown_face[4] = {212, 256 - 1, 126, 172};

/* Any block's face as 8x8 (icons, flying bits, tests): a grown one's tile, every other texel, in its face's light. */
uint16_t tex8(int b, int f, int v, int u)
{
    int m = grown[b][f];
    if (!m) return tex_pal[tex_off[b - 1] + tex[b - 1][f][v][u]];
    int U = u * 2, V = m == G_UNDER ? v : v * 2;
    if (m == G_BARKS) { int t = U; U = V; V = t; }
    int pb = b == LOG_X || b == LOG_Z ? LOG : b;
    uint16_t c = scale565(tex_pal[tex_off[pb - 1] + tex[grown_tile(b, m)][0][0][(V & 15) * 16 + (U & 15)]], grown_face[f] >> 3);
    return f == 1 ? c : (uint16_t)(c + GROWN_COOL(grown_face[f] >> 3));
}

uint8_t crackm[8][8];               /* crack stage at which a texel cracks, 1..5 */
uint8_t cutm[CM_N][8];              /* plants' pictures (CM_*): bit u of row v set where the picture is solid */
const uint8_t cut_of[NBLOCK] = {[CROP0] = CM_CROP0, [CROP1] = CM_CROP0 + 1, [CROP2] = CM_CROP0 + 2, [SAPLING] = CM_SAPLING, [BLOOM] = CM_BLOOM};

/* A wild plant's form (world.h plant_form): the block its colours are on (its own colour, or the sapling's spare faces for
   the forms with no flower), the face, and its first colour's column there (form_px's parts by column, 8 grains down). */
const uint8_t form_face[PF_N] = {2, 1, 1, 2, 3, 2, 3};
const bool form_own[PF_N] = {true, true, false, false, false, true, true};
const uint8_t form_col0[PF_N] = {4, 0, 0, 0, 0, 0, 0};
const uint8_t form_petal[PF_N] = {0x0C, 0, 0, 0, 0, 0x04, 0x08};   /* the parts (form_parts) a flower block's own: petal, centre */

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
/* The wild forms drawn by code from their shape (climate.c plant_shape: what the place makes of them), not one picture
   each; by their two axes (Diaz et al. 2016): grass (g blade, G its base, h a seed head) cheap-leaved blades, splayed
   from a bunch where dry, an upright sward where moist; a reed (s stem, h its cattail head, g leaves) tallest, by the
   water; a fern (f frond, F its stalk) arching fronds from a crown, their reach the shade's and the wet's; a cushion (m,
   M) a low tough dome with flowers (p) pressed in it, the cold's; a cactus (e, E its ribs, x spines, p its flower) a
   column, thicker and lower where drier, with arms where less; a herb (s stem, l leaves, p petals, c centre) its
   leaves longer where warm and wet, its flower bigger the bigger it is. u, v: the texel, v up from the ground; the
   part's column (form_col0 + it), or -1: see-through. One picture for the hit (render.c cross_hit) and the colour. */
static const char form_keys[] = "gGhsfFmMex";
static const char *const form_parts[PF_N] = {"slpc", "", "gGh", "gGhs", "fF", "mMp", "eExp"};
int form_px(int pf, uint32_t sh, int u, int v)
{
    int H = ps_h(sh), W = ps_w(sh), E = ps_e(sh), r = ps_r(sh), s = tex_season;
    if (r & 1) u = 7 - u;                                  /* which way it faces */
    if ((pf == PF_GRASS || pf == PF_FORB) && s == SPRING) H = H * 3 / 4 > 2 ? H * 3 / 4 : 2;   /* still growing */
    if (pf == PF_GRASS && s == WINTER && H > 2) H--;       /* dead and bent */
    switch (pf) {
    case PF_GRASS: {
        int n = 2 + W;
        bool heads = (E & 2) && (s == SUMMER || s == AUTUMN), splay = E & 1;
        for (int i = 0; i < n; i++) {
            float o = (float)i - (float)(n - 1) * 0.5f;
            int h = H - ((r >> (i + 1)) & 1) - (!splay && (i == 0 || i == n - 1));
            if (v >= h) continue;
            float x = 3.5f + o * (splay ? 0.7f : 1.6f) + (float)v * (splay ? o * 0.45f : ((r >> (i + 4)) & 1 ? 0.15f : -0.15f));
            if ((int)(x + 0.5f) != u) continue;
            return heads && !(i & 1) && v >= h - 2 ? 2 : v < 2 ? 1 : 0;
        }
        return -1;
    }
    case PF_REED: {
        static const uint8_t at[2][3] = {{2, 5, 9}, {1, 4, 6}};
        int n = 1 + W;
        for (int i = 0; i < n; i++) {
            int c = at[n - 2][i] + (r >> 1 & 1) - (n == 3), h = H - ((i + (r >> 2)) % 3 == 2) - ((i + (r >> 2)) % 3 == 1) * ((r >> 4) & 1);
            if (u == c && v < h) return v >= h - 2 ? 2 : 3;
            int sg = (i + r) & 1 ? 1 : -1, d = (u - c) * sg;   /* its leaves: up and out, on one side every third row */
            if (d >= 1 && d <= 2 && v - d >= 1 && v - d < h - 3 && (v - d + i) % 3 == 1) return v < 2 ? 1 : 0;
        }
        return -1;
    }
    case PF_FERN: {
        float d = u < 4 ? 3.5f - (float)u : (float)u - 3.5f;
        if (E && (u == 3 + ((r >> 1) & 1)) && v < H) return v < 2 ? 1 : 0;   /* the middle one, upright */
        for (int f = 0; f < 2; f++) {                     /* an outer frond and an inner, on each side, from the crown */
            float L = (float)(W + 1 - f) + 0.5f, Hf = (float)(H - 2 * f), p = L * 0.6f;
            if (d > L || Hf < 1) continue;
            float q = (d - p) / p, vr = Hf * (1 - q * q), qi = d < 1 ? -1 : (d - 1 - p) / p, vi = Hf * (1 - qi * qi);
            float y = (float)v + 0.5f, lo = (vi < vr ? vi : vr) - 1.1f;   /* down to the next one in: no gap up a steep rise */
            if (y > vr + 0.5f || y < lo) continue;
            bool gap = d > 1 && y < vr - 0.5f && ((u * 3 + v + r) & 3) == 0;   /* lacy: the dark between the pinnae (no hole: a */
            return v < 2 || d < 1 || gap ? 1 : 0;          /* hole would cut a steep frond in two) */
        }
        return -1;
    }
    case PF_CUSHION: {
        float x = ((float)u - 3.5f) / ((float)W + 0.5f), y = ((float)v + 0.5f) / (float)H;
        if (x * x + y * y > 1.0f) return -1;
        float y1 = ((float)v + 1.5f) / (float)H;
        bool top = x * x + y1 * y1 > 1.0f;
        if (top && s <= SUMMER && (u * 5 + v * 3 + r) % (5 - E) == 0) return 2;
        return v == 0 || x * x > 0.7f ? 1 : 0;
    }
    case PF_SUCC: {
        int w = W, lo = 4 - w, hi = 3 + w;
        if (w >= 2 && v == H - 1) { lo++; hi--; }          /* a rounded top */
        if (w == 3 && v == 0) { lo++; hi--; }              /* a barrel's swelling */
        if (s <= SUMMER && v == (H < 8 ? H : 7) && (u == 3 || u == 4)) return 3;   /* in flower, on top */
        if (v < H && u >= lo && u <= hi) return (u - lo) & 1;   /* its ribs, every other column */
        if (v > 0 && v < H - 1 && (u == lo - 1 || u == hi + 1) && (v + r) % 3 == 0) return 2;   /* spines */
        for (int a = 0; a < E; a++) {                     /* arms: out, then up */
            int sg = (a + r) & 1 ? 1 : -1, ar = H / 2 - 1 + a, out = sg > 0 ? hi + 1 : lo - 1, up = out + sg;
            if ((u == out && v == ar) || (u == up && v >= ar && v <= ar + 3 && v < 8)) return 0;
        }
        return -1;
    }
    case PF_FORB: {
        int c = 3, rh = E, hc = H - 1 < 7 - rh ? H - 1 : 7 - rh;
        if (s != WINTER) {
            int du = u - c, dv = v - hc;
            if (rh == 0 ? dv == 0 && (du == 0 || du == 1) : (du < 0 ? -du : du) + (dv < 0 ? -dv : dv) <= rh)
                return rh && !du && !dv ? 3 : 2;
        }
        if (u == c && v < (s == WINTER ? H : hc - (rh > 0))) return 0;
        for (int j = 0; 1 + 2 * j < hc - rh; j++) {       /* its leaves, side to side up the stem */
            int k = 1 + 2 * j, sg = (j + r) & 1 ? 1 : -1, d = (u - c) * sg;
            if (d >= 1 && d <= W && v == k + (d == W && W >= 2)) return 1;
        }
        return -1;
    }
    }
    return -1;
}
uint32_t form_typical(int pf)                              /* a middling one: its cut-out for tests (cutm) */
{
    return pf == PF_CUSHION ? 3 | 2 << PS_W | 1 << PS_E : 6 | 2 << PS_W | (pf == PF_GRASS ? 2 : 1) << PS_E;
}
/* Their colours by season (spring, summer, autumn, winter): fresh green, then summer's, autumn's straw and the bracken's
   rust, winter's dead tan; the cushion and the cactus stay green (evergreen) and flower spring and summer (p: the
   block's petal colour then). */
static const uint8_t form_rgb[4][10][3] = {
    {{110, 190, 70}, {70, 140, 50}, {140, 180, 90}, {90, 150, 60}, {120, 200, 80}, {50, 110, 40}, {95, 150, 80}, {60, 105, 60}, {80, 145, 80}, {230, 225, 190}},
    {{120, 170, 60}, {80, 130, 45}, {200, 180, 110}, {100, 140, 60}, {70, 150, 60}, {45, 100, 40}, {90, 140, 80}, {60, 100, 60}, {80, 140, 80}, {230, 225, 190}},
    {{190, 170, 80}, {150, 125, 60}, {170, 130, 70}, {150, 130, 70}, {180, 110, 50}, {140, 85, 40}, {90, 135, 80}, {60, 100, 60}, {85, 140, 80}, {230, 225, 190}},
    {{175, 160, 120}, {130, 115, 85}, {160, 140, 110}, {150, 130, 90}, {140, 95, 60}, {110, 75, 50}, {80, 120, 80}, {55, 95, 60}, {80, 130, 80}, {230, 225, 190}},
};
static const uint8_t reed_head[4][3] = {{100, 140, 60}, {110, 70, 40}, {100, 65, 40}, {120, 90, 60}};   /* a cattail's head: green, then brown */
/* A mushroom: a flower's second picture (face 1), a big cap and a button; p cap, c its spots or sheen, g gills, s stem.
   Each flower colour's: the fly agaric (red, white spots), the chanterelle (yellow), the bolete (brown, pale pores), the
   white field mushroom (pink-brown gills). */
static const char *const mush_art[8] = {"........", "........", "........", "..pppp..", ".pcppcp.", ".gggggg.", "...ss.pp", "...ss.s."};
static const uint8_t mush_rgb[4][4][3] = {   /* [flower][p c g s] */
    {{200, 40, 30}, {245, 240, 230}, {235, 228, 210}, {235, 228, 210}}, {{232, 160, 40}, {248, 196, 80}, {214, 140, 36}, {230, 172, 64}},
    {{125, 78, 42}, {156, 104, 58}, {214, 192, 110}, {216, 202, 170}}, {{236, 230, 220}, {206, 196, 180}, {150, 105, 100}, {240, 236, 226}}};

/* The bloom's four looks (faces 0..3), petal and centre: the sky (island, tower), the deep (geode,
 * ruin), the sun (temple, giant tree), the frost (shrine). */
static const uint8_t bloom_rgb[4][2][3] = {{{225, 235, 255}, {120, 180, 255}}, {{90, 200, 220}, {200, 140, 255}},
                                           {{255, 170, 60}, {255, 240, 150}}, {{215, 190, 255}, {255, 255, 255}}};

static const uint8_t paint_rgb[NPAINT][3] = {
    {235, 235, 235}, {200, 50, 45}, {235, 130, 40}, {240, 210, 50}, {80, 170, 60}, {70, 190, 210},
    {50, 80, 200}, {140, 70, 190}, {240, 140, 180}, {120, 80, 45}, {120, 120, 125}, {95, 100, 112},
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

/* The plants' pictures (tex_init, and again when the season shown changes): crops, the sapling, the bloom, and the wild
   forms (world.h plant_form) with each its cut-out (cutm). A forb flowers in spring and summer, goes to seed in autumn,
   stands a dry stalk in winter. */
static void plant_tex(int b, int f, int v, int u, int r, int g, int bl, int k) { tex_set(b, f, v, u, RGB565(r * k >> 8, g * k >> 8, bl * k >> 8)); }

static void plant_pics(int season)
{
    pics_season = season;
    memset(cutm, 0, sizeof cutm);
    for (int b = 1; b < NBLOCK; b++) {                    /* plants: the picture, on face 0 */
        if (!(bflag[b] & F_CROSS)) continue;
        bool fl = b >= FLOWER_R && b <= FLOWER_W;
        const char *const *art = plant_art[b == BLOOM ? 5 : fl ? 4 : b == SAPLING ? 3 : b - CROP0];
        uint8_t *cm = fl ? NULL : cutm[cut_of[b]];       /* (a flower's picture is its icon: in the world, form_px) */
        for (int look = 0; look < (b == BLOOM ? 4 : 1); look++)
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 8; u++) {
                int ch = art[7 - v][u], n = (int)(thash(u, v, b * 4 + 1) & 31), k = 210 + n;
                if (fl && season == WINTER && (ch == 'p' || ch == 'c')) ch = '.';   /* winter: the heads gone */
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
                if (fl && season == AUTUMN && ch != '.') {         /* autumn: gone to seed, the leaves yellowing */
                    if (ch == 'p') set_rgb(&r, &g, &bl, 150, 110, 60);
                    else if (ch == 'c') set_rgb(&r, &g, &bl, 90, 60, 35);
                    else set_rgb(&r, &g, &bl, 150, 140, 70);
                }
                if (fl && season == WINTER && ch != '.') set_rgb(&r, &g, &bl, 135, 115, 80);   /* a dry stalk */
                if (ch != '.' && cm) cm[v] |= (uint8_t)(1 << u);
                plant_tex(b, look, v, u, r, g, bl, k);
            }
        if (fl)                                            /* its mushroom, on face 1 */
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) {
                    int ch = mush_art[7 - v][u], n = (int)(thash(u, v, b * 4 + 2) & 31), k = 210 + n;
                    const char *pk = ch == '.' ? NULL : strchr("pcgs", ch);
                    if (!pk) { tex_set(b, 1, v, u, tex8(b, 0, 0, 0)); continue; }   /* (see-through: never drawn) */
                    const uint8_t *c = mush_rgb[b - FLOWER_R][pk - "pcgs"];
                    if (ch == 'g') k = 170 + n;                   /* the gills: in the cap's shadow */
                    cutm[CM_FORM + PF_MUSH][v] |= (uint8_t)(1 << u);
                    plant_tex(b, 1, v, u, c[0], c[1], c[2], k);
                }
    }
    /* a herb's parts as the flower's own picture (face 0): stem, leaf, petal (the block's), centre; gone to seed, a dry stalk */
    static const uint8_t herb_rgb[3][4][3] = {{{60, 135, 45}, {90, 170, 60}, {0, 0, 0}, {250, 200, 40}},
                                              {{150, 140, 70}, {150, 140, 70}, {150, 110, 60}, {90, 60, 35}}, {{135, 115, 80}, {135, 115, 80}, {135, 115, 80}, {135, 115, 80}}};
    static const uint8_t yellow_centre[3] = {200, 110, 30};
    for (int pf = 0; pf < PF_N; pf++) {                    /* the wild forms' colours, a column a part, 8 grains down (form_px) */
        if (pf == PF_MUSH) continue;
        const char *pt = form_parts[pf];
        for (int b = form_own[pf] ? FLOWER_R : SAPLING; b <= (form_own[pf] ? FLOWER_W : SAPLING); b++)
            for (int i = 0; pt[i]; i++)
                for (int v = 0; v < 8; v++) {
                    int ch = pt[i], n = (int)(thash(i, v, pf * 8 + 5) & 31), k = 210 + n;
                    const char *pk = strchr(form_keys, ch == 'E' ? 'e' : ch);
                    const uint8_t *c = pk ? form_rgb[season][pk - form_keys] : NULL;
                    if (pf == PF_FORB) {
                        c = herb_rgb[season == AUTUMN ? 1 : season == WINTER ? 2 : 0][i];
                        if (season <= SUMMER && ch == 'p') c = petal_rgb[b - FLOWER_R];
                        if (season <= SUMMER && ch == 'c' && b == FLOWER_Y) c = yellow_centre;
                    } else if (ch == 'h' && pf == PF_REED) c = reed_head[season];
                    else if (ch == 'p') c = season <= SUMMER ? petal_rgb[b - FLOWER_R] : form_rgb[season][pf == PF_SUCC ? 8 : 6];   /* in flower in spring and summer; else the plant's green */
                    if (ch == 'E') k = 180 + n;            /* the cactus's ribs */
                    plant_tex(b, form_face[pf], v, form_col0[pf] + i, c[0], c[1], c[2], k);
                }
        for (int v = 0; v < 8; v++)                        /* a middling one's cut-out (tests) */
            for (int u = 0; u < 8; u++)
                if (form_px(pf, form_typical(pf), u, v) >= 0) cutm[CM_FORM + pf][v] |= (uint8_t)(1 << u);
    }
}

void tex_init(void)
{
    uint32_t keep = wseed;
    wseed = 1;                                             /* textures do not depend on the world */
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) crackm[v][u] = (uint8_t)(1 + thash(u, v, 999) % 5);
    for (int b = 1; b < NBLOCK; b++)
        for (int f = 0; f < 4 && !grown[b][1]; f++)        /* (the grown ones: grow.c) */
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
                    case GATE:   /* iron bars: bright bars (every third column), dark gaps between */
                        if (u % 3 == 1 || v == 0 || v == 7) k = 250 + ns / 2;
                        else { set_rgb(&r, &g, &bl, 28, 30, 36); k = 200; }
                        break;
                    default:
                        if (b >= PAINT0 && b <= PAINT11) k = edge ? 200 : 236 + ns / 2;
                        break;
                    }
                    (void)cap;
                    put_tex(b, f, v, u, r, g, bl, k);
                }
    grow_tiles(SUMMER);                                    /* ground, leaves and wood: grown by what makes them (grow.c) */
    for (int b = BED_NX; b <= BED_NZ; b++)                /* the bed turned: only its top has a head */
        for (int f = 0; f < 4; f++)
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++)
                    tex_set(b, f, v, u, f != 1 ? TEXC(BED, f, v, u) : b == BED_NX ? TEXC(BED, 1, v, 7 - u) :
                                        b == BED_Z ? TEXC(BED, 1, u, v) : TEXC(BED, 1, u, 7 - v));
    plant_pics(SUMMER);
    wseed = keep;
    tex_looks();
}

/* Grass and leaves as the season has them: spring fresh with blossom, summer as made above,
   autumn yellowing grass and orange, red and gold leaves, winter snow on the grass and frost
   on dark leaves. Redone only when the season shown changes (a photo shows its own). */
static int tex_season = SUMMER;

void render_season(int s)
{
    look_winter = s == WINTER;
    if (s == tex_season) return;
    tex_season = s;
    uint32_t keep = wseed;
    wseed = 1;
    grow_season(s);
    plant_pics(s);
    wseed = keep;
    tex_looks();
}

#ifdef LK_HOTEL
/* HOTEL's surfaces (games/hotel/look.c): the blocks the hotel gives a second life are remade when a floor begins (the same way a season remakes
   the grass): carpets, wallpapers, wood panel, tile, plaster, the ceiling and the wrong things. Only if the hotel's seed or the floor changed. */
static uint32_t hot_seed;
static int hot_floor = -1;

void render_hotel(uint32_t seed, int floor)
{
    static const uint16_t fk[4][3] = {{216, 220, 230}, {256, 252, 244}, {190, 196, 214}, {176, 180, 200}};   /* lighter than the open world's: rooms are lit by lamps */
    if (floor == hot_floor && seed == hot_seed) return;
    hot_floor = floor; hot_seed = seed;
    for (int i = 0; i < hotel_look_nblocks(); i++) {
        int b = hotel_look_block(i);
        for (int f = 0; f < 4; f++)
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) {
                    int r, g, bl, k;
                    if (!hotel_look_texel(seed, floor, b, f, v, u, &r, &g, &bl, &k)) continue;
                    int R = r * fk[f][0] * k >> 16, G = g * fk[f][1] * k >> 16, B = bl * fk[f][2] * k >> 16;
                    tex_set(b, f, v, u, RGB565(R > 255 ? 255 : R, G > 255 ? 255 : G, B > 255 ? 255 : B));
                }
    }
    tex_looks();
}
#endif
