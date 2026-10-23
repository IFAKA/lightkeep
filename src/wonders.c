/*
 * wonders.c - the seven kinds of wonder and their old lights.
 *
 * Where: the world is cut into WCELL x WCELL cells (Minecraft's "random spread"
 * structure placement: one try per cell, its own salt); a cell holds at most one
 * wonder, at a hashed spot at least WMARGIN from the cell's edges, so a column
 * only ever looks at its own cell. What: the kinds that fit the ground there
 * (a ruin needs deep sea, a temple desert, a frost shrine a snowy peak), one
 * picked by weight, so the rare grounds get their kind. Everything is a pure
 * function of the seed: nothing is stored, the author of the game cannot know
 * what a world holds before going to look.
 *
 * Each wonder has an old light (LIGHT, or GOLDLIGHT for the rare golden ones)
 * where it is hardest to get: on the island, at the bottom of the geode, on the
 * sea floor, in the treehouse, in the pyramid's chamber, under the frost crown,
 * on top of the tower. Lighting it (use) makes it LIT, an edit: the save keeps
 * which lights are lit with no table of its own.
 */
#include "lightkeep.h"

#define WCELL   224                        /* blocks per cell side */
#define WMARGIN 12                         /* a wonder's light at least this far inside its cell (the widest reach is 8) */
#define WEXIST  72                         /* % of cells with a wonder */
#define WGOLD   12                         /* 1 in WGOLD is golden */
#define WSPAWN  64                         /* none this near where a new world starts */

static int fdivw(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static int cheb(int dx, int dz) { int a = dx < 0 ? -dx : dx, b = dz < 0 ? -dz : dz; return a > b ? a : b; }

/* How likely each kind is where it fits: the kinds that need rare ground weigh more. */
static const uint8_t kind_weight[NWK] = {[WK_ISLAND] = 3, [WK_GEODE] = 3, [WK_RUIN] = 30, [WK_TREE] = 3,
                                         [WK_TEMPLE] = 12, [WK_SPIRE] = 30, [WK_TOWER] = 3};

static bool fits(int kind, int h, bool desert)
{
    switch (kind) {
    case WK_ISLAND: return h < 34;
    case WK_GEODE:  return h >= 24;
    case WK_RUIN:   return h <= SEA - 5;
    case WK_TREE:   return !desert && h >= SEA + 2 && h <= 34;
    case WK_TEMPLE: return desert && h >= SEA + 2 && h <= 40;
    case WK_SPIRE:  return h >= 40 && h <= 48;
    default:        return !desert && h >= SEA + 3 && h <= 41;   /* the tower: hills */
    }
}

/* The cell's wonder from scratch (the cache is below). The ground decides: WTRIES
   spots of the cell are looked at, each kind takes the first that fits it, then one
   of the kinds that found a spot is picked by weight. A cell with a bay or a peak in
   it so often gets the kind only such ground can have. */
#define WTRIES 12
static bool make(int cx, int cz, wonder_t *w)
{
    uint32_t r = hash4(cx, 7, cz, 301);
    if (r % 100 >= WEXIST) return false;
    int span = WCELL - 2 * WMARGIN, sx = world_spawn_x();
    int at_x[NWK], at_z[NWK], at_h[NWK], total = 0;
    for (int k = 0; k < NWK; k++) at_h[k] = -1;
    for (int t = 0; t < WTRIES; t++) {
        uint32_t q = hash4(cx, 10 + t, cz, 304);
        int ax = cx * WCELL + WMARGIN + (int)(q % (unsigned)span), az = cz * WCELL + WMARGIN + (int)((q >> 12) % (unsigned)span);
        if (ax <= -BORDER_XZ + 16 || ax >= BORDER_XZ - 16 || az <= -BORDER_XZ + 16 || az >= BORDER_XZ - 16) continue;
        if ((ax - sx) * (ax - sx) + az * az < WSPAWN * WSPAWN) continue;
        int h = height_at(ax, az);
        bool desert = climate_zone0(ax, az) == Z_DESERT;   /* where it was made */
        for (int k = 0; k < NWK; k++)
            if (at_h[k] < 0 && fits(k, h, desert)) { at_x[k] = ax; at_z[k] = az; at_h[k] = h; total += kind_weight[k]; }
    }
    if (!total) return false;
    int pick = (int)(hash4(cx, 8, cz, 302) % (unsigned)total), kind = 0;
    for (int k = 0; k < NWK; k++) {
        if (at_h[k] < 0) continue;
        if (pick < kind_weight[k]) { kind = k; break; }
        pick -= kind_weight[k];
    }
    int ax = at_x[kind], az = at_z[kind], h = at_h[kind];
    memset(w, 0, sizeof *w);
    w->kind = (uint8_t)kind; w->gold = (r >> 3) % WGOLD == 0; w->r = hash4(cx, 9, cz, 303);
    w->ax = (int16_t)ax; w->az = (int16_t)az; w->base = (uint8_t)h; w->cx = (int16_t)cx; w->cz = (int16_t)cz;
    int y = h, top = h > SEA ? h : SEA;
    switch (kind) {                        /* each kind's levels and where its light and chest are */
    case WK_ISLAND:
        y = top + 15 + (int)(w->r % 8);
        if (y > 50) y = 50;
        w->lvl = (uint8_t)y;                                  /* the grass */
        w->lx = 0; w->ly = (uint8_t)(y + 1); w->lz = 0;
        w->kx = -2; w->ky = (uint8_t)(y + 1); w->kz = 1;
        break;
    case WK_GEODE:
        y = 7 + (int)(w->r % 5);
        w->lvl = (uint8_t)y;                                  /* the middle */
        w->lx = 0; w->ly = (uint8_t)(y - 3); w->lz = 0;
        w->kx = 2; w->ky = (uint8_t)(y - 2); w->kz = 0; w->nochest = 1;   /* the geode's riches are its gems */
        break;
    case WK_RUIN:
        w->lvl = (uint8_t)h;                                  /* the floor */
        w->lx = 0; w->ly = (uint8_t)(h + 1); w->lz = 0;
        w->kx = 0; w->ky = (uint8_t)(h + 1); w->kz = 2;
        break;
    case WK_TREE:
        y = h + 16 + (int)(w->r % 6);
        if (y > 46) y = 46;
        w->lvl = (uint8_t)y;                                  /* the treehouse floor */
        w->lx = 3; w->ly = (uint8_t)(y + 1); w->lz = 0;
        w->kx = -3; w->ky = (uint8_t)(y + 1); w->kz = 0;
        break;
    case WK_TEMPLE:
        w->lvl = (uint8_t)h;
        w->lx = 0; w->ly = (uint8_t)(h + 1); w->lz = 0;
        w->kx = -2; w->ky = (uint8_t)(h + 1); w->kz = 0;
        break;
    case WK_SPIRE:
        w->lvl = (uint8_t)h;
        w->lx = 0; w->ly = (uint8_t)(h + 2); w->lz = 0;
        w->kx = 1; w->ky = (uint8_t)(h + 1); w->kz = -1;
        break;
    default:                                                  /* the tower: its top */
        w->lvl = (uint8_t)(h + 14);
        w->lx = 0; w->ly = (uint8_t)(h + 15); w->lz = 0;
        w->kx = -1; w->ky = (uint8_t)(h + 15); w->kz = 1;
        break;
    }
    w->x = (int16_t)(ax + w->lx); w->y = w->ly; w->z = (int16_t)(az + w->lz);
    return true;
}

/* A few cells remembered: a row of new columns falls in one or two. */
#define WC_N 4
static struct { uint32_t seed; int16_t cx, cz; uint8_t on, has; wonder_t w; } wc[WC_N];
static int wc_next;

bool wonder_in_cell(int cx, int cz, wonder_t *w)
{
    for (int i = 0; i < WC_N; i++)
        if (wc[i].on && wc[i].seed == wseed && wc[i].cx == cx && wc[i].cz == cz) { if (wc[i].has) *w = wc[i].w; return wc[i].has; }
    int i = wc_next; wc_next = (wc_next + 1) % WC_N;
    wc[i].on = 1; wc[i].seed = wseed; wc[i].cx = (int16_t)cx; wc[i].cz = (int16_t)cz;
    wc[i].has = make(cx, cz, &wc[i].w);
    if (wc[i].has) *w = wc[i].w;
    return wc[i].has;
}

bool wonder_at(int x, int z, wonder_t *w) { return wonder_in_cell(fdivw(x, WCELL), fdivw(z, WCELL), w); }
int  wonder_cell(int v) { return fdivw(v, WCELL); }
int  wonder_cell_size(void) { return WCELL; }
size_t wonders_ram(void);


/* ---------- building them, a column at a time ---------- */

static void put(uint8_t *c, int y, int id) { if (y >= 1 && y < WH) c[y] = cell_of(id); }
static bool open_at(const uint8_t *c, int y) { int b = cell_id(c[y]); return b == AIR || b == WATER || b == LEAVES || (bflag[b] & F_CROSS); }
static int light_id(const wonder_t *w) { return w->gold ? GOLDLIGHT : LIGHT; }

/* The light and the chest, when this column holds them. */
static void marks(const wonder_t *w, int dx, int dz, uint8_t *c)
{
    if (dx == w->lx && dz == w->lz) put(c, w->ly, light_id(w));
    if (!w->nochest && dx == w->kx && dz == w->kz) put(c, w->ky, CHEST);
}

static void island(const wonder_t *w, int x, int z, int dx, int dz, uint8_t *c)
{
    int y0 = w->lvl, R = 5 + (int)(w->r >> 3 & 1), R2 = R * R + R, d2 = dx * dx + dz * dz;
    if (d2 <= R2) {
        int depth = 1 + (R2 - d2) * 5 / R2 + (int)(hash4(x, 0, z, 311) & 1);
        for (int y = y0 - depth; y < y0; y++) put(c, y, depth > 3 && y < y0 - depth + 2 ? STONE : DIRT);
        put(c, y0, GRASS);
        uint32_t f = hash4(x, 1, z, 312);
        if (f % 6 == 0 && cheb(dx - 2, dz + 2) > 2) put(c, y0 + 1, FLOWER_R + (int)(f >> 8) % 4);
    }
    int tx = dx - 2, tz = dz + 2, at = tx < 0 ? -tx : tx, bt = tz < 0 ? -tz : tz;   /* a small tree on it */
    if (at <= 2 && bt <= 2) {
        int t = y0 + 4;
        if (at < 2 || bt < 2) { if (open_at(c, t - 1)) put(c, t - 1, LEAVES); if (open_at(c, t)) put(c, t, LEAVES); }
        if (at <= 1 && bt <= 1 && open_at(c, t + 1)) put(c, t + 1, LEAVES);
        if (at + bt <= 1 && open_at(c, t + 2)) put(c, t + 2, LEAVES);
        if (!at && !bt) for (int y = y0 + 1; y <= t; y++) put(c, y, LOG);
    }
    marks(w, dx, dz, c);
}

static void geode(const wonder_t *w, int x, int z, int dx, int dz, uint8_t *c)
{
    int cy = w->lvl;
    for (int y = cy - 6; y <= cy + 6; y++) {
        int dy = y - cy, d3 = dx * dx + dy * dy + dz * dz;
        if (d3 > 28 || y < 1) continue;
        if (d3 >= 17) put(c, y, CRYSTAL);                     /* the shell */
        else if (d3 >= 11) {                                  /* inside it: crystals growing in, a few gems */
            uint32_t h = hash4(x, y, z, 313);
            put(c, y, h % 40 == 0 ? GEM_ORE : h % 10 < 3 ? CRYSTAL : AIR);
        } else put(c, y, AIR);
    }
    if (dx == w->lx && dz == w->lz) put(c, w->ly - 1, CRYSTAL);   /* the light stands on crystal */
    marks(w, dx, dz, c);
}

static void ruin(const wonder_t *w, int x, int z, int dx, int dz, uint8_t *c)
{
    int f = w->lvl, m = cheb(dx, dz);
    if (m > 4) return;
    uint32_t h = hash4(x, 2, z, 314);
    for (int y = f + 1; y <= SEA; y++) put(c, y, WATER);      /* (a dungeon room poking up from below leaves air in the sea) */
    put(c, f, h % 3 ? STONEBRICK : MOSSY);                    /* the floor */
    bool post = m == 4 && (dx == 0 || dx == 4 || dx == -4) && (dz == 0 || dz == 4 || dz == -4);
    if (post) {                                               /* broken columns, up toward the surface */
        int n = 2 + (int)(h >> 4) % (SEA - f - 2 > 1 ? SEA - f - 2 : 1);
        for (int y = f + 1; y <= f + n && y < SEA; y++) put(c, y, hash4(x, y, z, 315) % 3 ? STONEBRICK : MOSSY);
    } else if (m == 4 && h % 3 == 0) put(c, f + 1, MOSSY);   /* what is left of the walls */
    if (dx == 4 && f + 4 < SEA) put(c, f + 4, STONEBRICK);    /* a lintel along one side */
    marks(w, dx, dz, c);
}

/* The 16 cells of the ring 2 out from a 3 x 3 trunk, clockwise from (2, 0): the stairs go round it. */
static int ring2(int dx, int dz)
{
    if (dx == 2) return dz >= 0 ? dz : 16 + dz;               /* (2,0) 0, (2,1) 1, (2,2) 2 ... (2,-1) 15 */
    if (dz == 2) return 2 + (2 - dx);                         /* (1,2) 3 ... (-2,2) 6 */
    if (dx == -2) return 6 + (2 - dz);                        /* (-2,1) 7 ... (-2,-2) 10 */
    return 10 + (dx + 2);                                     /* dz == -2: (-1,-2) 11 ... (1,-2) 13; (2,-2) 14 */
}

static void tree(const wonder_t *w, int x, int z, int h, int dx, int dz, uint8_t *c)
{
    int m = cheb(dx, dz), yp = w->lvl, top = yp + 4;
    if (m > 6) return;
    (void)x; (void)z;
    for (int y = h + 1; y < WH; y++) if (cell_id(c[y]) == LEAVES || cell_id(c[y]) == LOG) c[y] = AIR;   /* no other tree in its way */
    if (m <= 1) for (int y = h + 1; y <= top; y++) put(c, y, LOG);   /* the trunk */
    if (m == 2) {                                             /* the stairs: one block up a cell, round and round */
        int k = ring2(dx, dz);
        for (int y = w->base + 1 + k; y <= yp; y += 16) if (y > h) put(c, y, PLANKS);
    }
    if (m >= 3 && m <= 4) put(c, yp, PLANKS);                 /* the treehouse: a floor round the trunk */
    if (m == 4 && (dx + dz) % 2 == 0) put(c, yp + 1, LOG_X + ((dx == 4 || dx == -4) ? 0 : 1));   /* a low rail */
    for (int y = yp + 4; y <= top + 3 && y < WH; y++) {       /* the crown */
        int dy = y - top;
        if ((dx * dx + dz * dz) * 9 + dy * dy * 36 <= 36 * 9 && m > 1) put(c, y, LEAVES);
    }
    if (m <= 1) for (int y = top + 1; y <= top + 2; y++) put(c, y, LEAVES);
    if (m == 4 && (dx == 4 || dx == -4) && dz == 0) { put(c, yp + 1, AIR); }   /* the rail opens at the light and the chest */
    marks(w, dx, dz, c);
}

static void temple(const wonder_t *w, int x, int z, int h, int dx, int dz, uint8_t *c)
{
    int m = cheb(dx, dz), b = w->lvl;
    if (m > 7) return;
    (void)x; (void)z;
    for (int y = h + 1; y <= b; y++) put(c, y, SANDSTONE);    /* a level ground */
    for (int y = b + 1; y < WH; y++) put(c, y, AIR);
    if (m == 7) return;
    for (int y = b + 1; y <= b + 7 - m; y++) put(c, y, y == b + 2 && m >= 3 ? BRICKS : SANDSTONE);   /* steps */
    if (m <= 2) for (int y = b + 1; y <= b + 3; y++) put(c, y, AIR);                                  /* the chamber */
    if (dz == 0 && dx >= 3) for (int y = b + 1; y <= b + 2; y++) put(c, y, AIR);                      /* its way in */
    marks(w, dx, dz, c);
}

static void spire(const wonder_t *w, int x, int z, int h, int dx, int dz, uint8_t *c)
{
    int m = cheb(dx, dz), b = w->lvl;
    if (m > 3) return;
    (void)x; (void)z;
    for (int y = h + 1; y <= b; y++) put(c, y, SNOW);
    for (int y = b + 1; y < WH; y++) put(c, y, AIR);
    if (m == 3) return;
    put(c, b, m <= 1 ? SNOW : ICE);
    if (m == 2 && (dx == 2 || dx == -2) && (dz == 2 || dz == -2)) for (int y = b + 1; y <= b + 5; y++) put(c, y, ICE);   /* four pillars */
    if (m == 2) put(c, b + 6, ICE);                           /* their crown */
    if (m == 0) { put(c, b + 1, SNOW); for (int y = b + 6; y <= b + 9; y++) put(c, y, ICE); }   /* the pedestal; the spike */
    if (m == 1 && dx * dz == 0) put(c, b + 6, ICE);
    marks(w, dx, dz, c);
}

/* The 8 cells round the tower's middle, clockwise from (1, 0) (beside the door at (2, 0)). */
static int ring1(int dx, int dz)
{
    static const int8_t at[3][3] = {{5, 4, 3}, {6, -1, 2}, {7, 0, 1}};   /* [dx + 1][dz + 1] */
    return at[dx + 1][dz + 1];
}

static void tower(const wonder_t *w, int x, int z, int h, int dx, int dz, uint8_t *c)
{
    int m = cheb(dx, dz), b = w->base, T = w->lvl;
    if (m > 3) return;
    for (int y = h + 1; y < WH; y++) put(c, y, AIR);
    if (m == 3) return;
    for (int y = h + 1; y <= b; y++) put(c, y, COBBLE);       /* the footing */
    if (m == 2) {
        for (int y = b + 1; y <= T; y++) {
            bool door = dx == 2 && dz == 0 && y <= b + 2;
            bool window = (dx == 0 || dz == 0) && (y - b) % 4 == 3 && y < T;
            if (!door && !window) put(c, y, hash4(x, y, z, 316) % 4 ? STONEBRICK : MOSSY);
        }
        if ((dx + dz) % 2 == 0) put(c, T + 1, STONEBRICK);  /* battlements */
    } else {
        put(c, b, COBBLE);
        if (m == 0) for (int y = b + 1; y < T; y++) put(c, y, STONEBRICK);   /* the middle post */
        else {
            int i = ring1(dx, dz), last = T - b - 2;          /* steps up round the post; the last one at T - 1 */
            for (int k = i; k <= last; k += 8) put(c, b + 1 + k, STONEBRICK);
            bool hole = i == last % 8 || i == (last + 7) % 8;  /* the way up through the top */
            if (!hole) put(c, T, STONEBRICK);
        }
        if (m == 0) put(c, T, STONEBRICK);
    }
    marks(w, dx, dz, c);
}

/* gen_column's last step: the wonder of the column's cell, if this column is part of it. */
void wonder_column(const wonder_t *pw, int x, int z, int h, uint8_t *c)
{
    wonder_t w = *pw;
    int dx = x - w.ax, dz = z - w.az;
    if (cheb(dx, dz) > 8) return;
    switch (w.kind) {
    case WK_ISLAND: island(&w, x, z, dx, dz, c); break;
    case WK_GEODE:  geode(&w, x, z, dx, dz, c); break;
    case WK_RUIN:   ruin(&w, x, z, dx, dz, c); break;
    case WK_TREE:   tree(&w, x, z, h, dx, dz, c); break;
    case WK_TEMPLE: temple(&w, x, z, h, dx, dz, c); break;
    case WK_SPIRE:  spire(&w, x, z, h, dx, dz, c); break;
    default:        tower(&w, x, z, h, dx, dz, c); break;
    }
}

/* ---------- the lights at play ----------
 * Asleep until the first morning (M.awake): then the next light stands in the
 * sky as a pillar, pale blue, and the lit ones in gold (golden ones paler, the
 * player's own beacons white). The next light: the one the star chart chose, else
 * the nearest unlit one, a kind whose gift is not had yet counting as half as
 * far. Looked at every two seconds and when something changes. */

const char *const wonder_name[NWK] = {"SKY ISLAND", "CRYSTAL ROCK", "SUNKEN RUIN", "GIANT TREE", "DESERT TEMPLE",
                                      "ICE PALACE", "WATCHTOWER"};
const char *const wonder_hint[NWK] = {"FLOATS HIGH ABOVE THE LAND", "DEEP DOWN IN THE STONE", "ON THE FLOOR OF THE SEA",
                                      "AMONG THE TREES, VERY TALL", "IN THE SAND OF THE DESERT", "ON THE HIGHEST PEAKS",
                                      "ON THE HILLS"};
const char *const gift_name[NWK] = {"WINGS", "THE GEM BELL", "THE BUBBLE HELMET", "AN OWL FRIEND", "SUN STONES",
                                    "SWIFT BOOTS", "THE STAR CHART"};
const char *const gift_how[NWK][2] = {
    {"HOLD JUMP WHILE YOU FALL", "TO GLIDE FAR AND LAND SOFTLY"},
    {"UNDER GROUND IT RINGS", "WHEN ORE IS NEAR: CLOSER, HIGHER"},
    {"BREATHE FOUR TIMES LONGER", "UNDER WATER. A NEW HAT TOO!"},
    {"IT FOLLOWS YOU AND HOOTS", "WHEN A HUNTER COMES NEAR"},
    {"THE SHY STAY OUT OF ITS LIGHT", "MAKE MORE: 4 SANDSTONE + LAMP"},
    {"YOU WALK AND SWIM FASTER", "AND A FROST CROWN TO WEAR"},
    {"SEE EVERY WONDER NEAR YOU", "AND PICK: PAUSE > GOALS"},
};
const uint8_t wonder_icon[NWK] = {GRASS, CRYSTAL, STONEBRICK, LOG, SANDSTONE, ICE, COBBLE};

#define LSEARCH 6                          /* cells round the player looked at */
#define NPIL    12                         /* pillars drawn at most */
#define GROW_T  45                         /* frames a new pillar takes to rise */

static pillar_t pil[NPIL];
static int npil, grow_t;
static wonder_t nextw;
static bool next_on;
static uint32_t pil_ver;
static int16_t told_cx = 0x7FFF, told_cz;   /* the wonder last announced: not again while near it */

bool wonder_lit(const wonder_t *w)
{
    const edit_t *e = edit_find(w->x, w->y, w->z);
    return e && e->b == LIT;
}

static int hd(float dx, float dz)          /* the straight line, within 8% (guide.c's) */
{
    float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
}
int wonder_dist(const wonder_t *w) { return hd((float)w->x + 0.5f - P.x, (float)w->z + 0.5f - P.z); }

/* The search for the next light done a few cells a frame (the whole search is 13 M instructions on the board, with the
 * cells cold: a second of frames over budget every two seconds): the same cells in the same order, the nearest by the
 * same score; the player's place is read as each cell is reached. */
#define SCAN_CELLS 3                       /* cells looked at a frame */
static struct { bool on, wake, has; int cx, cz, pcx, pcz, bs; wonder_t best; } scan;

size_t wonders_ram(void) { return sizeof wc + sizeof wc_next + sizeof scan; }

static void scan_start(bool wake)
{
    scan.on = true; scan.wake = wake; scan.has = false; scan.bs = 0;
    scan.pcx = wonder_cell(ffloor(P.x)); scan.pcz = wonder_cell(ffloor(P.z));
    scan.cx = scan.pcx - LSEARCH; scan.cz = scan.pcz - LSEARCH;
}

/* The unlit wonders near the player, nearest (by the score) first; returns how many. */
int wonders_near(wonder_t *out, int max)
{
    int n = 0, pcx = wonder_cell(ffloor(P.x)), pcz = wonder_cell(ffloor(P.z));
    int score[48];
    if (max > 48) max = 48;
    for (int cz = pcz - LSEARCH; cz <= pcz + LSEARCH; cz++)
        for (int cx = pcx - LSEARCH; cx <= pcx + LSEARCH; cx++) {
            wonder_t w;
            if (!wonder_in_cell(cx, cz, &w) || wonder_lit(&w)) continue;
            int d = wonder_dist(&w), s = d * (has_gift(w.kind) ? 2 : 1);
            if (d > LSEARCH * WCELL) continue;
            int k;
            if (n < max) k = n++;
            else if (s >= score[max - 1]) continue;                /* full, and no nearer than the last */
            else k = max - 1;
            while (k > 0 && score[k - 1] > s) { out[k] = out[k - 1]; score[k] = score[k - 1]; k--; }
            out[k] = w; score[k] = s;
        }
    return n;
}

static uint32_t pil_hash(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)pil;
    for (size_t i = 0; i < (size_t)npil * sizeof pil[0]; i++) h = (h ^ b[i]) * 16777619u;
    return (h ^ (uint32_t)npil) * 16777619u;
}

static void pillars(bool was, int16_t ocx, int16_t ocz);

/* The next light and the pillars, again. */
void wonders_refresh(void)
{
    scan.on = false;                                       /* (a search under way is not wanted now) */
    bool was = next_on;
    int16_t ocx = nextw.cx, ocz = nextw.cz;
    next_on = false;
    if (M.awake) {
        wonder_t w;
        if (M.tgt_on && wonder_in_cell(M.tgt_cx, M.tgt_cz, &w) && !wonder_lit(&w)) { nextw = w; next_on = true; }
        else {
            M.tgt_on = 0;
            next_on = wonders_near(&nextw, 1) > 0;
        }
    }
    pillars(was, ocx, ocz);
}

/* The pillars again, after next_on and nextw were set. */
static void pillars(bool was, int16_t ocx, int16_t ocz)
{
    uint32_t before = pil_hash();
    npil = 0;
    if (next_on) pil[npil++] = (pillar_t){nextw.x, nextw.z, -1, PIL_NEXT};
    /* the lit ones and the beacons: the nearest few, from the edit table */
    int far[NPIL];
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (e->b != LIT && e->b != BEACON) continue;
        int d = hd((float)edit_x(e) - P.x, (float)edit_z(e) - P.z), k;
        if (d > 1600) continue;
        uint8_t kind = PIL_BEACON;
        if (e->b == LIT) { wonder_t w; kind = wonder_at(edit_x(e), edit_z(e), &w) && w.gold ? PIL_GOLD : PIL_LIT; }
        if (npil < NPIL) k = npil++;
        else {                                             /* full: in place of the farthest, if nearer */
            k = next_on ? 1 : 0;
            for (int j = k; j < npil; j++) if (far[j] > far[k]) k = j;
            if (d >= far[k]) continue;
        }
        pil[k] = (pillar_t){edit_x(e), edit_z(e), (int16_t)e->y, kind};
        far[k] = d;
    }
    if (next_on && (!was || nextw.cx != ocx || nextw.cz != ocz)) grow_t = GROW_T;
    if (pil_hash() != before) pil_ver++;
}

int wonders_pillars(const pillar_t **p) { *p = pil; return npil; }
int wonders_rise(void) { return grow_t * 32 / GROW_T; }   /* 0: risen; 32: not yet */
uint32_t wonders_sig(void) { return pil_ver * 64u + (uint32_t)grow_t; }
bool wonders_next(wonder_t *w) { if (next_on) *w = nextw; return next_on; }

static bool auto_arrow;                    /* the arrow was turned on by an arrival, not asked for */
static uint32_t arrive_f;                  /* the frame the player came to the wonder they are at */

/* After a new world, a load, the title's world: nothing announced yet, pillars again. */
void wonders_reset(void)
{
    told_cx = 0x7FFF;
    auto_arrow = false;
    grow_t = 0;
    next_on = false;
    wonders_refresh();
    grow_t = 0;
}

/* The arrow follows the next light only when the player asked it to (PLACES or the LIGHTS
   tab: GUIDE ME), or once they are at an unlit wonder (wonders_tick). The pillar in the sky is
   the guide on the way: it is in the world, so looking for it is looking at the world (a HUD
   marker would replace that); at the wonder it stands overhead and points at nothing. */
static void arrow_next(void)
{
    int kind, x, z;
    if (!guide_on(&kind, &x, &z) || kind != SP_LIGHT) return;
    if (!next_on) { guide_off(); return; }
    guide_to(SP_LIGHT, 0, nextw.x, nextw.y, nextw.z);
}

/* Whether the next light is already chosen (a target set), so that no search is needed. */
static bool target_set(void)
{
    wonder_t w;
    return M.tgt_on && wonder_in_cell(M.tgt_cx, M.tgt_cz, &w) && !wonder_lit(&w);
}

/* The search ended: the next light and the pillars, and (a nearer one came into reach) the arrow. */
static void scan_done(void)
{
    bool was = next_on, wake = scan.wake;
    int16_t ocx = nextw.cx, ocz = nextw.cz;
    scan.on = false;
    M.tgt_on = 0;
    next_on = scan.has;
    if (scan.has) nextw = scan.best;
    pillars(was, ocx, ocz);
    if (!next_on) return;
    if (wake) {
        toast("A BEAM RISES IN THE SKY!", "");
        sfx(SFX_WONDER);
        arrow_next();
    } else if (!was || nextw.cx != ocx || nextw.cz != ocz) arrow_next();
}

/* A few cells of the search a frame. */
static void scan_step(void)
{
    for (int n = 0; n < SCAN_CELLS && scan.on; n++) {
        wonder_t w;
        if (wonder_in_cell(scan.cx, scan.cz, &w) && !wonder_lit(&w)) {
            int d = wonder_dist(&w), s = d * (has_gift(w.kind) ? 2 : 1);
            if (d <= LSEARCH * WCELL && (!scan.has || s < scan.bs)) { scan.has = true; scan.bs = s; scan.best = w; }
        }
        if (++scan.cx > scan.pcx + LSEARCH) { scan.cx = scan.pcx - LSEARCH; if (++scan.cz > scan.pcz + LSEARCH) { scan_done(); return; } }
    }
}

/* The lights wake (the first morning, or the first one found and lit). */
void wonders_wake(void)
{
    if (M.awake) return;
    M.awake = 1;
    if (target_set()) {
        wonders_refresh();
        if (!next_on) return;
        toast("A BEAM RISES IN THE SKY!", "");
        sfx(SFX_WONDER);
        arrow_next();
    } else scan_start(true);                               /* (the beam is told when the search ends, a second on) */
}

/* Every frame of play: the pillar rising. A few times a second: come upon a wonder. Every 2 s: refresh. */
void wonders_tick(uint32_t frame)
{
    if (grow_t) grow_t--;
    if (scan.on) scan_step();
    if (frame % 60 == 0 && !scan.on) {
        if (!M.awake || target_set()) {
            bool was = next_on;
            int16_t ocx = nextw.cx, ocz = nextw.cz;
            wonders_refresh();
            if (next_on && (!was || nextw.cx != ocx || nextw.cz != ocz)) arrow_next();   /* a nearer one came into reach */
        } else scan_start(false);
    }
    if (frame % 15) return;
    wonder_t w;
    if (!wonder_at(ffloor(P.x), ffloor(P.z), &w)) return;
    int d = wonder_dist(&w);
    if (d > 14) return;
    if (w.cx == told_cx && w.cz == told_cz) {             /* at the wonder: its sleeping light glints; stuck, the arrow */
        if (wonder_lit(&w)) return;
        if (frame % 45 == 0) fx_glint(w.x, w.y, w.z, w.gold);
        int gk, gx, gz;
        if (frame - arrive_f >= ARRIVE_STUCK && !guide_on(&gk, &gx, &gz)) { guide_to(SP_LIGHT, 0, w.x, w.y, w.z); auto_arrow = true; }
        return;
    }
    told_cx = w.cx; told_cz = w.cz;
    bool lit = wonder_lit(&w), first = !(M.seen >> w.kind & 1);
    M.seen |= (uint8_t)(1 << w.kind);
    album_find(AL_PLACE, PL_ISLAND + w.kind);
    char a[40];
    if (lit) { ui_fmt(a, sizeof a, "A %s YOU LIT", wonder_name[w.kind]); toast(a, w.gold ? "A GOLDEN ONE!" : ""); return; }
    ui_fmt(a, sizeof a, first ? "A %s!" : "ANOTHER %s!", wonder_name[w.kind]);
    toast(a, w.gold ? "A GOLDEN ONE!" : "");
    sfx(SFX_WONDER);
    arrive_f = frame;
    /* here, the pillar has done its work (it stands overhead); the light itself glints (above), and the arrow
       takes over to it only if the player is still looking after ARRIVE_STUCK (help when stuck) */
    int gk, gx, gz;
    trail(TK_ARRIVE, w.kind);
    if (guide_on(&gk, &gx, &gz) && gk == SP_LIGHT) guide_to(SP_LIGHT, 0, w.x, w.y, w.z);
}

/* Use on an old light: it is lit. Returns the gift it gave (-1 none; -2: not a wonder's light). */
int wonder_claim(int x, int y, int z)
{
    wonder_t w;
    if (!wonder_at(x, z, &w) || w.x != x || w.y != y || w.z != z || wonder_lit(&w)) return -2;
    if (!set_block(x, y, z, LIT)) { toast("WORLD MEMORY FULL", "CANNOT CHANGE MORE BLOCKS"); return -2; }
    M.lit++; SES.lit++; tally_lit(); trail(TK_LIT, 0);
    if (auto_arrow) { auto_arrow = false; guide_off(); }   /* lit: the arrow the arrival turned on goes with it */
    lands_light(&w);
    M.seen |= (uint8_t)(1 << w.kind);
    album_find(AL_PLACE, PL_ISLAND + w.kind);
    if (w.gold) {                                         /* golden: richer, and the first one a crown of gold */
        M.golden++;
        inv_add(I_GEM, 2);
        inv_add(I_IRON, 4);
        if (!(S.hats >> HAT_GOLD & 1)) { S.hats |= 1u << HAT_GOLD; settings_save(); toast("NEW HAT UNLOCKED!", hat_name[HAT_GOLD]); }
    }
    int gift = -1;
    if (!has_gift(w.kind)) {
        gift = w.kind;
        M.gifts |= (uint8_t)(1 << gift);
        if (gift == GF_HELMET || gift == GF_BOOTS) {
            S.hats |= 1u << (gift == GF_HELMET ? HAT_BUBBLE : HAT_FROST);
            settings_save();
        }
        if (gift == GF_SUN) inv_add(SUNSTONE, 3);
        if (gift == GF_OWL) {                               /* the owl in the treehouse comes along */
            int p = pet_adopt(MOB_OWL, (float)w.ax + 0.5f, (float)w.lvl + 1, (float)w.az + 3.5f);
            if (p < 0) toast("THE OWL WANTS TO COME", "BUT YOU HAVE 4 PETS");
        }
    }
    M.awake = 1;
    if (M.tgt_on && M.tgt_cx == w.cx && M.tgt_cz == w.cz) M.tgt_on = 0;
    told_cx = w.cx; told_cz = w.cz;
    wonders_refresh();
    arrow_next();
    sfx(SFX_LIGHT);
    return gift;
}

/* The star chart's choice: this one is the next light. */
void wonders_choose(const wonder_t *w)
{
    M.tgt_on = 1; M.tgt_cx = w->cx; M.tgt_cz = w->cz;
    wonders_refresh();
    if (next_on) guide_to(SP_LIGHT, 0, nextw.x, nextw.y, nextw.z);   /* chosen: followed, whatever the arrow showed */
}

/* "230 BLOCKS AHEAD, LEFT" for the next light, or "" (40 chars). */
void wonders_next_text(char *b, int n)
{
    b[0] = 0;
    if (!next_on) return;
    ui_fmt(b, n, "%s: %d %s", wonder_name[nextw.kind], wonder_dist(&nextw), way_word(nextw.x, nextw.z));
}
