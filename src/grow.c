/*
 * grow.c - the grown blocks' 16x16 tiles (ground, leaves, wood), made at start by what makes the real material, not
 * drawn: grass in tussocks with bare soil between, soil with pebbles, rock in beds split by joints, sand in ripples
 * the wind piles up, gravel packed, bark split by the trunk's growth, a log's end in the rings of its good and bad years.
 * Each tile wraps at its edges (render.c lays it by the world, render_int.h). A land's look (render_tex.c, look_colour)
 * changes what the process left: the weakest blades cure first on dry land, moss takes the cracks on wet land.
 */
#include "lightkeep.h"
#include "render_int.h"
#include <math.h>

/* Scales from the real ones (a texel is 1/16 of a block, about 6 cm): tussocks about 25 cm apart, beds 20-40 cm
   thick with joints 0.3-1.2 times a bed's thickness apart (Bai and Pollard 2000), ripples about 25 cm apart, crests
   across the wind (Anderson 1987), gravel stones 1-3 texels, bark plates 2-4 texels wide. */

#ifdef LK_DEV
/* Growth stages for the explainer site (checks/hal_textures.c): grow_lim >= 0 stops a tile's process early (fewer pebbles, leaves or stones thrown, fewer
   wind steps, fewer bark rows, fewer layers of shading); -1, the default and what every game build has, runs it whole. Shipping builds compile it away. */
int grow_lim = -1;
#define GLIM(n) (grow_lim >= 0 && grow_lim < (n) ? grow_lim : (n))
#else
#define GLIM(n) (n)
#endif

static uint32_t gh(int a, int b, int k) { return hash4(a, b, k, 7); }

static int clampc(int x) { return x < 0 ? 0 : x > 255 ? 255 : x; }

/* A texel of block b's palette: colour (r, g, bl) shaded by l (-128..96): lighter goes warm (toward yellow), darker
   cool and a little bluer (pixel art's hue shift: a shade only darker turns grey). In the top's light, as the tiles
   serve every face (render.c darkens the others). Steps of 6 in l keep a palette small. */
static uint16_t shade565(int r, int g, int bl, int l)
{
    l = l / 6 * 6;
    int f = 256 + l;
    r = r * f >> 8; g = g * f >> 8; bl = bl * f >> 8;
    if (l > 0) { r += l / 4; g += l / 6; }
    else { r += l / 6; bl -= l / 8; }
    return RGB565(clampc(r), clampc(g * 252 >> 8), clampc(bl * 244 >> 8));
}
static void put(int b, int row, int i, int r, int g, int bl, int l) { tex_put(b, row, i, shade565(r, g, bl, l)); }

static int wrapd(int d) { d &= 15; return d > 8 ? d - 16 : d; }   /* the shortest way round the tile */

/* Value noise that wraps at 16: a lattice every `cell` texels (a divisor of 16), smoothly between; 0..255. */
static int vnoise(int x, int y, int cell, int key)
{
    int n = 16 / cell, x0 = x / cell, y0 = y / cell, fx = (x % cell) * 256 / cell, fy = (y % cell) * 256 / cell;
    int a = gh(x0 % n, y0 % n, key) & 255, b = gh((x0 + 1) % n, y0 % n, key) & 255;
    int c = gh(x0 % n, (y0 + 1) % n, key) & 255, d = gh((x0 + 1) % n, (y0 + 1) % n, key) & 255;
    int top = a + ((b - a) * fx >> 8), bot = c + ((d - c) * fx >> 8);
    return top + ((bot - top) * fy >> 8);
}

/* Points thrown at the tile, none nearer than `gap` texels to another (a Poisson disc: Bridson 2007's aim, by darts). */
static int darts(float px[], float py[], int max, float gap, int key)
{
    int n = 0;
    for (int k = 0; k < 400 && n < max; k++) {
        uint32_t h = gh(k, n, key);
        float x = (float)(h & 1023) / 64.0f, y = (float)(h >> 10 & 1023) / 64.0f;
        int ok = 1;
        for (int j = 0; j < n && ok; j++) {
            float dx = x - px[j], dy = y - py[j];
            dx -= 16.0f * (float)(int)(dx / 8.0f); dy -= 16.0f * (float)(int)(dy / 8.0f);
            if (dx * dx + dy * dy < gap * gap) ok = 0;
        }
        if (ok) { px[n] = x; py[n] = y; n++; }
    }
    return n;
}

/* The two nearest points to texel (x, y)'s centre, round the tile: which, the distances, and the way to the nearest. */
static void nearest(const float px[], const float py[], int n, int x, int y, int *i1, float *d1, float *d2, float *ox, float *oy)
{
    *d1 = *d2 = 1e9f; *i1 = 0;
    for (int j = 0; j < n; j++) {
        float dx = (float)x + 0.5f - px[j], dy = (float)y + 0.5f - py[j];
        while (dx > 8) dx -= 16;
        while (dx < -8) dx += 16;
        while (dy > 8) dy -= 16;
        while (dy < -8) dy += 16;
        float d = dx * dx + dy * dy;
        if (d < *d1) { *d2 = *d1; *d1 = d; *i1 = j; *ox = dx; *oy = dy; } else if (d < *d2) *d2 = d;
    }
    *d1 = sqrtf(*d1); *d2 = sqrtf(*d2);
}

/* ---------- soil ---------- */
/* Soil: a mottle of humus and mineral (25 cm patches), grains in clusters, pebbles thrown in (lit on top, a shadow
   under them). depth: 0 the surface's humus-dark topsoil .. 2 the paler subsoil (grass's side shows the profile). */
static void soil_texel(int b, int row, int i, int x, int y, int depth, const float *px, const float *py, int np)
{
    int r = 142, g = 102, bl = 68;
    int l = (vnoise(x, y, 4, 31) - 128) / 5 + (vnoise(x, y, 2, 32) - 128) / 8 - 6;
    if (depth == 0) { l -= 26; r -= 8; }                   /* topsoil: dark with humus, roots */
    else if (depth == 1) l -= 6;
    int k1; float d1, d2, ox, oy;
    nearest(px, py, np, x, y, &k1, &d1, &d2, &ox, &oy);
    if (d1 < 1.0f) {                                       /* a pebble: grey-brown, its top left catches the light */
        int t = (int)(gh(k1, 0, 33) & 31);
        r = 128 + t; g = 116 + t; bl = 100 + t / 2;
        l = ox + oy < 0 ? 18 : -10;
    } else if (d1 < 1.6f && ox + oy > 0) l -= 22;          /* its shadow on the soil */
    put(b, row, i, r, g, bl, l);
}

static int soil_pebbles(float *px, float *py, int key) { return darts(px, py, 7, 4.5f, key); }

static void grow_dirt(void)
{
    float px[8], py[8];
    int n = darts(px, py, GLIM(7), 4.5f, 41);
    for (int i = 0; i < 256; i++) soil_texel(DIRT, DIRT - 1, i, i & 15, i >> 4, 1, px, py, n);
}

/* ---------- grass ---------- */
/* Tussocks on a jittered grid (bunch grass sits in clumps, apart by the water each one's roots take: Lejeune and Tlidi),
   each its own vigour; a blade's height is its clump's vigour toward the clump's middle, and blades lean together
   (pairs along a diagonal: the wind). Low blades are darker and cooler, tips lighter and warmer. Where nothing
   stands, the soil shows under a litter of dead blades. The land's look changes the rest (look_colour). */
static int grass_h(int x, int y)
{
    int best = 1 << 30, vig = 0;
    for (int cy = 0; cy < 4; cy++)
        for (int cx = 0; cx < 4; cx++) {
            uint32_t h = gh(cx, cy, 51);
            int px = cx * 4 + (int)(h & 3), py = cy * 4 + (int)(h >> 2 & 3);
            int dx = wrapd(x - px), dy = wrapd(y - py), d = dx * dx + dy * dy;
            if (d < best) { best = d; vig = 150 + (int)(h >> 8 & 127); }
        }
    int blade = ((int)(gh(x, y, 52) & 127) + (int)(gh((x + 15) & 15, (y + 1) & 15, 52) & 127)) / 2;
    return vig - best * 14 + blade - 64;                   /* ~0..300 */
}

static const uint8_t grass_rgb[4][3] = {{110, 185, 70}, {105, 183, 67}, {150, 160, 62}, {96, 150, 70}};   /* spring, summer, autumn, winter's */

static void grass_texel(int b, int row, int i, int h, int s, int x, int y, const float *px, const float *py, int np)
{
    const uint8_t *c = grass_rgb[s];
    const int gs = GLIM(3);                                /* stages: 0 the ground, 1 blades in one green, 2 lit and shaded, 3 the season's details */
    if (gs < 1) { soil_texel(b, row, i, x, y, 0, px, py, np); return; }
    if (s == WINTER && h < 190) {                          /* snow lies between the blades; the tallest show through */
        put(b, row, i, 232, 238, 246, (h - 190) / 6);
        return;
    }
    if (h < 70) {                                          /* bare: soil under dead blades */
        if (gh(x, y, 53) % 3 == 0) put(b, row, i, 150, 130, 80, -20);
        else soil_texel(b, row, i, x, y, 0, px, py, np);
        return;
    }
    int l = (h - 170) / 3;
    if (gs < 2) l = 0;
    if (gs < 3) { put(b, row, i, c[0], c[1], c[2], l); return; }
    if (s == AUTUMN && h > 200) { put(b, row, i, 185, 160, 80, l / 2); return; }   /* cured from the tips */
    if (s == SPRING && h > 250 && gh(x, y, 54) % 4 == 0) { put(b, row, i, 245, 240, 200, 10); return; }   /* first flowers */
    put(b, row, i, c[0], c[1], c[2], l);
}

/* Its side: the soil's profile (dark topsoil under the turf, paler below) and the turf's edge, each blade down as far as
   its clump is tall where it reaches the edge. */
static void grow_grass(int s)
{
    float px[8], py[8];
    int n = soil_pebbles(px, py, 41);
    for (int i = 0; i < 256; i++) {
        int x = i & 15, y = i >> 4;
        grass_texel(GRASS, GRASS - 1, i, grass_h(x, y), s, x, y, px, py, n);
    }
    for (int i = 0; i < 256; i++) {
        int x = i & 15, v = i >> 4, len = 2 + grass_h(x, 15) / 70, down = 15 - v;
        if (down < len) {
            int h = 300 - down * 60;
            if (s == WINTER && down == 0) put(GRASS, TILE_GSIDE, i, 232, 238, 246, 0);
            else grass_texel(GRASS, TILE_GSIDE, i, h < 80 ? 80 : h, s, x, v, px, py, n);
        } else soil_texel(GRASS, TILE_GSIDE, i, x, v, down < len + 3 ? 0 : 1, px, py, n);
    }
}

/* ---------- rock ---------- */
/* Rock laid in beds: each bed 3-6 texels thick and its own tone, a bedding plane under it weathered back in places, and
   joints across it spaced by its thickness, staggered from bed to bed. A crack is dark, its lower right edge in its
   shadow, its upper left lip catching the light: the shape the eye reads as stone. */
static void grow_stone(void)
{
    int bed[16], top = 0, nb = 0, btone[8];
    while (top < 16) {
        int t = 3 + (int)(gh(nb, 0, 61) % 4);
        if (16 - top - t < 3) t = 16 - top;
        for (int k = 0; k < t; k++) bed[top + k] = nb | k << 4 | t << 8;
        btone[nb] = (int)(gh(nb, 1, 61) % 29) - 14;
        top += t; nb++;
    }
    uint8_t jt[16][16];                                    /* a joint's texel: 1 the crack, 2 its shadow side, 3 its lip */
    for (int v = 0; v < 16; v++) for (int x = 0; x < 16; x++) jt[v][x] = 0;
    for (int n = 0, v0 = 0; n < nb; n++) {
        int t = bed[v0] >> 8, x = (int)(gh(n, 3, 61) & 15), end = x + 16 - t;
        while (x < end) {                                  /* joints a bed or two apart, irregular (Bai and Pollard 2000) */
            int stop = gh(x, n, 65) % 3 == 0 ? 1 + (int)(gh(x, n, 66) % (unsigned)(t - 1)) : t;   /* a third end inside the bed */
            int jog = gh(x, n, 67) % 2 ? (gh(x, n, 68) % 2 ? 1 : -1) : 0, half = t / 2;   /* and some jog a texel */
            for (int k = 1; k < stop; k++) {
                int jx = (x + (k >= half ? jog : 0)) & 15;
                jt[v0 + k][jx] = 1;
                if (!jt[v0 + k][(jx + 1) & 15]) jt[v0 + k][(jx + 1) & 15] = 2;
                if (!jt[v0 + k][(jx + 15) & 15]) jt[v0 + k][(jx + 15) & 15] = 3;
            }
            x += t + t / 2 + (int)(gh(x, n, 69) % (unsigned)(t * 2));
        }
        v0 += t;
    }
    for (int i = 0; i < 256; i++) {
        int x = i & 15, v = i >> 4, n = bed[v] & 15, k = bed[v] >> 4 & 15, t = bed[v] >> 8;
        const int gs = GLIM(3);                            /* stages: 0 beds of their own tone, 1 + grain, 2 + bedding planes, 3 + joints */
        int l = btone[n] + (gs < 1 ? 0 : (vnoise(x, v, 8, 62) - 128) / 5 + (vnoise(x, v, 4, 60) - 128) / 9 + (int)(gh(x, v, 63) % 7) - 3);
        int warm = btone[n] > 6 ? 8 : 0;                   /* an iron-stained bed */
        if (gs < 2) { put(STONE, STONE - 1, i, 125 + warm, 125, 125 - warm, l); continue; }
        if (gs < 3) jt[v][x] = 0;
        if (k == 0 && vnoise(x, n * 4, 4, 64) > 120) l = -72 + (int)(gh(x, v, 70) % 7);   /* the bedding plane, weathered back in runs */
        else if (jt[v][x] == 1) l = -72 + (int)(gh(x, v, 70) % 7);   /* a joint */
        else if (jt[v][x] == 2 || (k == 1 && vnoise(x, n * 4, 4, 64) > 120)) l -= 14;         /* in the crack's shadow */
        else if (jt[v][x] == 3 || (k == t - 1 && vnoise(x, (n + 1) * 4, 4, 64) > 120)) l += 12;     /* its lip, in the light */
        put(STONE, STONE - 1, i, 125 + warm, 125, 125 - warm, l);
    }
}

/* Bedrock: the oldest rock, crushed into blocks with wide dark seams. */
static void grow_bedrock(void)
{
    float px[16], py[16];
    int n = darts(px, py, 14, 3.6f, 71);
    for (int i = 0; i < 256; i++) {
        int k; float d1, d2, ox, oy;
        nearest(px, py, n, i & 15, i >> 4, &k, &d1, &d2, &ox, &oy);
        int l = d2 - d1 < 0.8f ? -70 : (int)(gh(k, 0, 72) % 40) - 30 + (ox + oy < -1 ? 14 : 0);
        put(BEDROCK, BEDROCK - 1, i, 64, 62, 66, l);
    }
}

/* ---------- sand ---------- */
/* Ripples grown as the wind grows them (Nishimori and Ouchi 1993): each step every site's grains hop downwind (+v) a
   length that grows with the site's height, then roll toward their neighbours (creep). From a flat bed with a little
   noise, crests rise across the wind; the tile wraps, so a whole number of them fits a block. Each texel is lit by
   its slope: the windward face catches the light, the lee is in shade. Dark grains (heavy minerals) gather in the
   troughs, as they do. */
static void grow_sand(void)
{
    int16_t hgt[16][16], nx[16][16];                       /* (1 KB of the 16 KB stack, at start only) */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) hgt[y][x] = (int16_t)(256 + (gh(x, y, 81) & 63));
    for (int step = 0; step < GLIM(200); step++) {
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) nx[y][x] = hgt[y][x];
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                int q = 24, len = 2 + (hgt[y][x] - 200) / 48;   /* higher sites throw grains farther */
                if (len < 1) len = 1;
                if (len > 7) len = 7;
                nx[y][x] = (int16_t)(nx[y][x] - q);
                nx[(y + len) & 15][x] = (int16_t)(nx[(y + len) & 15][x] + q);
            }
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                int a = (nx[(y + 1) & 15][x] + nx[(y + 15) & 15][x] + nx[y][(x + 1) & 15] + nx[y][(x + 15) & 15]) / 4;
                hgt[y][x] = (int16_t)(nx[y][x] + (a - nx[y][x]) * 2 / 5);
            }
    }
    int lo = 1 << 30, hi = -(1 << 30);
    for (int i = 0; i < 256; i++) { int h = hgt[i >> 4][i & 15]; if (h < lo) lo = h; if (h > hi) hi = h; }
    for (int i = 0; i < 256; i++) {
        int x = i & 15, y = i >> 4, h = hgt[y][x];
        int slope = hgt[(y + 1) & 15][x] - hgt[(y + 15) & 15][x];   /* rising downwind: the windward face */
        int l = slope * 50 / (hi - lo + 1) + (int)(gh(x, y, 82) % 7) - 3;
        int trough = (h - lo) * 4 < hi - lo;
        if (trough && gh(x, y >> 1, 83) % 3 == 0) put(SAND, SAND - 1, i, 150, 130, 105, l - 10);
        else put(SAND, SAND - 1, i, 215, 200, 145, l);
    }
}

/* ---------- gravel ---------- */
/* Gravel: stones packed against each other (a Poisson disc), each its own rock (grey, brown, a rusty one), lit on its
   upper left; the gaps between them dark. */
static void grow_gravel(void)
{
    float px[40], py[40];
    int n = darts(px, py, GLIM(40), 2.3f, 91);
    static const uint8_t rock[4][3] = {{135, 130, 128}, {120, 108, 98}, {150, 146, 140}, {140, 112, 90}};
    for (int i = 0; i < 256; i++) {
        int k; float d1, d2, ox, oy;
        nearest(px, py, n, i & 15, i >> 4, &k, &d1, &d2, &ox, &oy);
        const uint8_t *c = rock[gh(k, 0, 92) & 3];
        int l = d2 - d1 < 0.45f ? -60 : (ox + oy < -0.6f ? 16 : ox + oy > 0.8f ? -16 : 0) + (int)(gh(k, 1, 92) % 13) - 6;
        put(GRAVEL, GRAVEL - 1, i, c[0], c[1], c[2], l);
    }
}

/* ---------- leaves ---------- */
/* Leaves: each a small blade of 2-3 texels (darts), its own shade of the season's green, lit on its upper left; between
   them the crown's dark inside. Each leaf turns in its own week: autumn shows green, gold, orange and red together. */
static void grow_leaves(int s)
{
    float px[48], py[48];
    int n = darts(px, py, GLIM(48), 1.75f, 101);
    static const uint8_t fall[4][3] = {{215, 120, 40}, {190, 65, 40}, {220, 180, 60}, {120, 140, 50}};
    for (int i = 0; i < 256; i++) {
        int k; float d1, d2, ox, oy;
        nearest(px, py, n, i & 15, i >> 4, &k, &d1, &d2, &ox, &oy);
        uint32_t h = gh(k, 0, 102);
        int r = 55, g = 125, bl = 45, l = (int)(h % 21) - 10;
        if (s == SPRING) { r = 75; g = 150; bl = 55; }
        if (s == AUTUMN) { const uint8_t *c = fall[h >> 8 & 3]; r = c[0]; g = c[1]; bl = c[2]; }
        if (s == WINTER) { r = 50; g = 100; bl = 55; }
        if (d1 > 1.25f) { put(LEAVES, LEAVES - 1, i, 55, 105, 45, -75); continue; }   /* a gap between leaves: one colour, so the drawing knows it and sees through (leaf_gap) */
        if (d2 - d1 < 0.3f) l = -75;                       /* the crack between two touching: the crown's dark inside */
        else if (ox + oy < -0.5f) l += 22;                 /* the leaf's lit edge */
        else if (ox + oy > 0.7f) l -= 18;
        if (l > -75 && s == SPRING && h % 7 == 0) { r = 240; g = 165; bl = 200; }   /* blossom */
        if (l > -75 && s == WINTER && oy < -0.3f && h % 3 == 0) { r = 225; g = 235; bl = 245; l = 0; }   /* snow on a leaf's top */
        put(LEAVES, LEAVES - 1, i, r, g, bl, l);
    }
}

/* ---------- wood ---------- */
/* Bark: the trunk grows wider and its dead outer bark, which cannot stretch, splits (Federl and Prusinkiewicz). Up the
   trunk each fissure goes on, now and then wanders a texel or closes, and a new one opens where the plates are widest:
   a cellular automaton row by row. Plates between have fibres up the trunk; a fissure's left lip is lit. */
static void grow_bark(void)
{
    int col[16] = {0}, nf = 0;
    for (int x = 0; x < 16; x += 3 + (int)(gh(x, 0, 111) & 1)) col[x] = 1, nf++;
    for (int v = 0; v < GLIM(16); v++) {
        int nxt[16] = {0};
        for (int x = 0; x < 16; x++) {
            if (!col[x]) continue;
            uint32_t h = gh(x, v, 112);
            int d = h % 6 == 0 ? 1 : h % 6 == 1 ? -1 : 0;
            if (h % 23 != 0) nxt[(x + d) & 15] = 1;       /* goes on (rarely closes) */
        }
        for (int x = 0; x < 16; x++) {                     /* a new one where a plate is wider than 5 */
            int w = 0;
            while (w < 16 && !nxt[(x + w) & 15]) w++;
            if (w > 5 && !nxt[(x + 15) & 15] ) { nxt[(x + w / 2) & 15] = 1; }
        }
        for (int x = 0; x < 16; x++) {
            int i = v * 16 + x, l;
            if (nxt[x]) l = -96;
            else if (nxt[(x + 15) & 15]) l = -24;          /* in the fissure's shadow */
            else if (nxt[(x + 1) & 15]) l = 16;            /* the plate's lit lip */
            else l = (int)(gh(x, v >> 2, 113) % 19) - 9 + (int)(gh(x, 0, 114) % 11) - 5;   /* fibres up the trunk */
            put(LOG, LOG - 1, i, 100, 76, 43, l);
        }
        memcpy(col, nxt, sizeof col);
    }
    (void)nf;
#ifdef LK_DEV
    for (int i = GLIM(16) * 16; i < 256; i++) put(LOG, LOG - 1, i, 100, 76, 43, 0);   /* (rows the trunk has not grown yet: the bark's plain colour) */
#endif
}

/* The log's end: a ring a year, pale spring wood then a dark band of summer wood; good years wide, droughts narrow
   (what tree rings record). The pith a little off the middle (a tree leans toward its light), the heartwood darker
   than the pale sapwood, the bark round it, and a drying crack from the edge in. */
static void grow_rings(void)
{
    float edge[40];
    int ny = 0;
    float rr = 0.3f;
    while (rr < 9.0f && ny < 40) {
        uint32_t h = gh(ny, 0, 121);
        float w = h % 5 == 0 ? 0.55f : h % 7 == 0 ? 1.6f : 0.95f + (float)(h >> 8 & 15) * 0.02f;   /* a drought, a wet year */
        rr += w; edge[ny++] = rr;
    }
    float cx = 7.5f + 0.6f, cy = 7.5f - 0.4f, crack = 0.7f;
    for (int i = 0; i < 256; i++) {
        float dx = (float)(i & 15) + 0.5f - cx, dy = (float)(i >> 4) + 0.5f - cy;
        float r = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
        r *= 1.0f + 0.05f * fsin(a * 3.0f + 1.0f);          /* no ring is a true circle */
        int y = 0;
        while (y < ny - 1 && edge[y] < r) y++;
        float in = y ? (r - edge[y - 1]) / (edge[y] - edge[y - 1]) : r / edge[0];
        int R = r < 4.0f ? 160 : 182, G = r < 4.0f ? 118 : 148, B = r < 4.0f ? 70 : 90;   /* heartwood, sapwood */
        int l = in > 0.72f ? -34 : (int)(in * 12.0f);
        float da = a - crack;
        if (r > 2.5f && r < 7.0f && da > -0.12f && da < 0.12f) l = -60;
        if (r >= 7.0f || (i & 15) == 0 || (i & 15) == 15 || i < 16 || i >= 240) { R = 95; G = 72; B = 42; l = (int)(gh(i, 0, 122) % 21) - 18; }   /* the bark */
        else if (r < 0.7f) l = -40;                        /* the pith */
        put(LOG, TILE_RINGS, i, R, G, B, l);
    }
}

uint16_t leaf_gap_565(void) { return shade565(55, 105, 45, -75); }

void grow_season(int s)
{
    grow_grass(s);
    grow_leaves(s);
}

void grow_tiles(int s)
{
    grow_dirt();
    grow_stone();
    grow_bedrock();
    grow_sand();
    grow_gravel();
    grow_bark();
    grow_rings();
    grow_season(s);
}

#ifdef LK_DEV
/* One tile grown alone, stopped after `lim` steps of its process (-1: whole): checks/hal_textures.c reads it back from the tile table. */
static void grow_grass_summer(void) { grow_grass(SUMMER); }
static void grow_leaves_summer(void) { grow_leaves(SUMMER); }
const grow_dev_t grow_dev[] = {
    {"grass", GRASS, GRASS - 1, 3, "grass_stage", grow_grass_summer}, {"dirt", DIRT, DIRT - 1, 7, "pebbles", grow_dirt},
    {"stone", STONE, STONE - 1, 3, "stone_stage", grow_stone}, {"sand", SAND, SAND - 1, 200, "wind_steps", grow_sand},
    {"gravel", GRAVEL, GRAVEL - 1, 40, "stones", grow_gravel}, {"leaves", LEAVES, LEAVES - 1, 48, "leaves", grow_leaves_summer},
    {"bark", LOG, LOG - 1, 16, "rows_up_the_trunk", grow_bark}, {"log_end", LOG, TILE_RINGS, -1, "", grow_rings},
    {0, 0, 0, 0, 0, 0},
};
void grow_dev_run(const grow_dev_t *g, int lim) { grow_lim = lim; g->fn(); grow_lim = -1; }
#endif
