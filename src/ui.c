/*
 * ui.c - 2D drawing on top of the view: a 3x5 pixel font, item icons, slots,
 * the HUD (crosshair, hearts, food, air, hotbar) and toasts. Everything is
 * clipped to a rectangle so that redrawing one band of the screen gives
 * exactly the pixels a full redraw would.
 */
#include <stdarg.h>
#include "lightkeep.h"

static rect_t clips[NCORES] = {{0, 0, SCREEN_W, SCREEN_H}
#if NCORES > 1
                               , {0, 0, SCREEN_W, SCREEN_H}
#endif
};
#if NCORES > 2
#error "ui.c: clips[] has two initialisers"
#endif
#define clip clips[CORE]

void ui_set_clip(rect_t r) { clip = r; }
rect_t ui_get_clip(void) { return clip; }

/* Could anything at x, y, w x h show? (Drawing a strip: most of the screen is outside it.) */
bool ui_visible(int x, int y, int w, int h)
{
    const rect_t c = clip;
    return x < c.x + c.w && x + w > c.x && y < c.y + c.h && y + h > c.y;
}

LK_HOT void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t c)
{
    const rect_t cl = clip;
    int x0 = x > cl.x ? x : cl.x, y0 = y > cl.y ? y : cl.y;
    int x1 = x + w < cl.x + cl.w ? x + w : cl.x + cl.w;
    int y1 = y + h < cl.y + cl.h ? y + h : cl.y + cl.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SCREEN_W) x1 = SCREEN_W;
    if (y1 > SCREEN_H) y1 = SCREEN_H;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) fb[j * SCREEN_W + i] = c;
    if (x1 > x0 && y1 > y0) g_gfx.px += (uint32_t)((x1 - x0) * (y1 - y0));
}

/* ---------- font: 3x5 glyphs, proportional ---------- */

/* One string per glyph from ' ' to '_': five rows, '#' = ink. The glyph is
 * as wide as its rows; the advance is that plus one column. Drawn for this
 * game. Most glyphs are 3 wide; M V W (5) and N O Q (4) are wider so that
 * no two letters or digits differ by a pixel or two (O / 0, S / 5, B / 8,
 * Z / 2, N / H, M / W, U / V). At scale 2 a letter is 10 px tall: about 1.5 mm on the 2.4"
 * screen, Microsoft's recommended handheld text size (12 px at 720p on a
 * handheld, read from 12 inches) converted to this screen. */
static const char *const glyphs[] = {
    "...|...|...|...|...",                                                           /* space */
    "#|#|#|.|#", "#.#|#.#|...|...|...", "#.#|###|#.#|###|#.#", ".##|##.|.#.|.##|##.",
    "#.#|..#|.#.|#..|#.#", ".#.|#.#|.##|#.#|.##", "#|#|.|.|.", ".#|#.|#.|#.|.#", "#.|.#|.#|.#|#.",
    "...|#.#|.#.|#.#|...", "...|.#.|###|.#.|...", "..|..|..|.#|#.", "...|...|###|...|...",
    ".|.|.|.|#", "..#|..#|.#.|#..|#..",
    ".#.|#.#|#.#|#.#|.#.", ".#.|##.|.#.|.#.|###", ".#.|#.#|..#|.#.|###", "##.|..#|.#.|..#|##.",
    "#.#|#.#|###|..#|..#", "###|#..|##.|..#|##.", ".##|#..|##.|#.#|.#.", "###|..#|.#.|.#.|.#.",
    ".#.|#.#|.#.|#.#|.#.", ".#.|#.#|.##|..#|##.",
    ".|#|.|#|.", "..|.#|..|.#|#.", "..#|.#.|#..|.#.|..#", "...|###|...|###|...", "#..|.#.|..#|.#.|#..",
    "##.|..#|.#.|...|.#.", ".#.|#.#|###|#..|.##",
    ".#.|#.#|###|#.#|#.#", "##.|#.#|##.|#.#|##.", ".##|#..|#..|#..|.##", "##.|#.#|#.#|#.#|##.",
    "###|#..|##.|#..|###", "###|#..|##.|#..|#..", ".##|#..|#.#|#.#|.##", "#.#|#.#|###|#.#|#.#",
    "###|.#.|.#.|.#.|###", "..#|..#|..#|#.#|.#.", "#.#|#.#|##.|#.#|#.#", "#..|#..|#..|#..|###",
    "#...#|##.##|#.#.#|#...#|#...#", "#..#|##.#|#.##|#..#|#..#", ".##.|#..#|#..#|#..#|.##.",
    "##.|#.#|##.|#..|#..", ".##.|#..#|#..#|#.#.|.#.#", "##.|#.#|##.|#.#|#.#", ".##|#..|.#.|..#|##.",
    "###|.#.|.#.|.#.|.#.", "#.#|#.#|#.#|#.#|###", "#...#|#...#|.#.#.|.#.#.|..#..", "#...#|#...#|#.#.#|##.##|#...#",
    "#.#|#.#|.#.|#.#|#.#", "#.#|#.#|.#.|.#.|.#.", "###|..#|.#.|#..|###",
    "##|#.|#.|#.|##", "#..|#..|.#.|..#|..#", "##|.#|.#|.#|##", ".#.|#.#|...|...|...", "...|...|...|...|###",
};
#define NGLYPH ((int)(sizeof glyphs / sizeof glyphs[0]))
static uint8_t font[NGLYPH][6];            /* 5 rows of bits (bit 0 = left), then the width */

void ui_init(void)
{
    for (int g = 0; g < NGLYPH; g++) {
        int row = 0, col = 0, w = 0;
        memset(font[g], 0, 6);
        for (const char *p = glyphs[g]; *p; p++) {
            if (*p == '|') { row++; col = 0; continue; }
            if (*p == '#') font[g][row] |= (uint8_t)(1u << col);
            if (++col > w) w = col;
        }
        font[g][5] = (uint8_t)w;
    }
}

static int glyph_of(int ch)
{
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    ch -= ' ';
    return ch < 0 || ch >= NGLYPH ? -1 : ch;
}

int ui_text_w(const char *s, int sc)
{
    int w = 0;
    for (; *s; s++) { int g = glyph_of(*s); if (g >= 0) w += (font[g][5] + 1) * sc; }
    return w ? w - sc : 0;
}

/* snprintf for %s %d %u %%, with an optional 0-padded width (%02u). The bare-metal
 * build has no libc. */
int ui_fmt(char *b, int n, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    int k = 0;
    for (; *f && k < n - 1; f++) {
        if (*f != '%') { b[k++] = *f; continue; }
        f++;
        if (*f == '%') { b[k++] = '%'; continue; }
        int w = 0;
        if (*f == '0') f++;
        while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
        if (*f == 's') {
            const char *a = va_arg(ap, const char *);
            while (*a && k < n - 1) b[k++] = *a++;
            continue;
        }
        long v = *f == 'd' ? (long)va_arg(ap, int) : (long)va_arg(ap, unsigned);
        char t[12];
        int m = 0;
        bool neg = v < 0;
        unsigned long u = neg ? (unsigned long)-v : (unsigned long)v;
        do { t[m++] = (char)('0' + u % 10); u /= 10; } while (u);
        while (m < w) t[m++] = '0';
        if (neg && k < n - 1) b[k++] = '-';
        while (m && k < n - 1) b[k++] = t[--m];
    }
    b[k] = 0;
    va_end(ap);
    return k;
}

/* Layouts reserve a 7-row line (the old 5x7 font); centre the 5 rows in it. */
static void text_raw(uint16_t *fb, int x, int y, const char *s, uint16_t c, int sc)
{
    y += sc;
    if (y >= clip.y + clip.h || y + 5 * sc <= clip.y) return;
    for (; *s; s++) {
        int g = glyph_of(*s);
        if (g < 0) continue;
        for (int r = 0; r < 5; r++)
            for (int k = 0, m = font[g][r]; m; k++, m >>= 1)
                if (m & 1) ui_fill(fb, x + k * sc, y + r * sc, sc, sc, c);
        x += (font[g][5] + 1) * sc;
    }
}

/* Block letters (the title's logo): each ink pixel of the font a small cube, extruded down and to the
 * right by sc * 3 / 4 in the side's tone, its face in the face's, a lit edge along the top and the left. */
void ui_text_3d(uint16_t *fb, int x, int y, const char *s, int sc, uint16_t top, uint16_t face, uint16_t side)
{
    int d = sc * 3 / 4;
    y += sc;
    if (y >= clip.y + clip.h || y + 5 * sc + d <= clip.y) return;
    for (int pass = 0; pass < 2; pass++) {
        int xx = x;
        for (const char *p = s; *p; p++) {
            int g = glyph_of(*p);
            if (g < 0) continue;
            for (int r = 0; r < 5; r++)
                for (int k = 0, m = font[g][r]; m; k++, m >>= 1) {
                    if (!(m & 1)) continue;
                    int px = xx + k * sc, py = y + r * sc;
                    if (pass == 0) { for (int e = 1; e <= d; e++) ui_fill(fb, px + e, py + e, sc, sc, side); continue; }
                    ui_fill(fb, px, py, sc, sc, face);
                    ui_fill(fb, px, py, sc, 1, top);
                    ui_fill(fb, px, py, 1, sc, top);
                }
            xx += (font[g][5] + 1) * sc;
        }
    }
}

/* Text with a dark shadow so it reads on any background. */
void ui_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, int sc)
{
    text_raw(fb, x + 1, y + 1, s, RGB565(20, 20, 24), sc);
    text_raw(fb, x, y, s, c, sc);
}

/* A scroll or "change" mark: a 5x3 chevron drawn at scale 2 (10x6 px), with
 * the text shadow. Letters make lopsided arrows (a small ^, a tall V). */
void ui_arrow(uint16_t *fb, int x, int y, bool up, uint16_t c)
{
    static const uint8_t rows[3] = {0x04, 0x0a, 0x11};        /* ..#..  .#.#.  #...# */
    for (int pass = 0; pass < 2; pass++) {
        int o = pass ? 0 : 1;
        for (int r = 0; r < 3; r++)
            for (int k = 0; k < 5; k++)
                if (rows[up ? r : 2 - r] >> k & 1)
                    ui_fill(fb, x + o + k * 2, y + o + r * 2, 2, 2, pass ? c : RGB565(20, 20, 24));
    }
}

/* ---------- item icons ---------- */

enum { A_PICK, A_AXE, A_SHOVEL, A_SWORD, A_HOE, A_STICK, A_LUMP, A_INGOT, A_GEM, A_MEAT, A_APPLE,
       A_SEEDS, A_WHEAT, A_BREAD, A_TORCH, A_SAPLING, A_FLOWER, A_BUCKET, A_DOOR, A_MUSHROOM, A_ROD, A_FISH, A_WORM, A_FROG, A_CRAY, A_COAT, A_RAFT, NART };
static const char *const art[NART][8] = {
    {".mmmmmm.", "m..hh..m", "...hh...", "...hh...", "...hh...", "...hh...", "...hh...", "........"},
    {".mmm....", "mmmmhh..", "mmm.hh..", ".m..hh..", "....hh..", "....hh..", "....hh..", "........"},
    {"...mm...", "..mmmm..", "..mmmm..", "...mm...", "...hh...", "...hh...", "...hh...", "........"},
    {"...mm...", "...mm...", "...mm...", "...mm...", ".hhhhhh.", "...hh...", "...hh...", "...hh..."},
    {".mmmhh..", "....hh..", "....hh..", "....hh..", "....hh..", "....hh..", "....hh..", "........"},
    {"......h.", ".....h..", "....h...", "...h....", "..h.....", ".h......", "........", "........"},
    {"........", "..mmm...", ".mmmmm..", ".mmmmmm.", "..mmmmm.", "...mmm..", "........", "........"},
    {"........", "........", "...mmmmm", "..mmmmm.", ".mmmmm..", "mmmmm...", "........", "........"},
    {"...mm...", "..mmmm..", ".mmwmmm.", "mmmmmmmm", ".mmmmmm.", "..mmmm..", "...mm...", "........"},
    {"........", "..mmmm..", ".mmmmmm.", ".mmmmmm.", "..mmmmw.", "......ww", "........", "........"},
    {"....h...", "...h....", ".mmmmmm.", "mmwmmmmm", "mmmmmmmm", "mmmmmmmm", ".mmmmmm.", "..mm.mm."},
    {"........", ".m...m..", "...m...m", ".m..m...", "...m..m.", ".m...m..", "........", "........"},
    {".m.m.m..", ".m.m.m..", "mmmmmm..", ".hmhmh..", "..hhh...", "..hhh...", "..hhh...", "........"},
    {"........", "........", "..mmmm..", ".mmmmmmm", "mmmmmmmm", "mmmmmmm.", "........", "........"},
    {"...mm...", "...mm...", "...hh...", "...hh...", "...hh...", "...hh...", "...hh...", "........"},
    {"..mmm...", ".mmmmm..", ".mmmmm..", "..mhm...", "...h....", "...h....", "...h....", "........"},
    {"..m.m...", ".mmwmm..", "..mmm...", "...h....", "...h.hh.", "...hh...", "...h....", "...h...."},
    {"........", ".h....h.", "h......h", "mmmmmmmm", ".mmmmmm.", ".mmmmmm.", "..mmmm..", "........"},
    {".hhhhhh.", ".hwwwwh.", ".hwwwwh.", ".hmmmmh.", ".hmhhmh.", ".hmmmmh.", ".hmhhmh.", ".hhhhhh."},
    {"........", "..mmmm..", ".mmwmmm.", "mmmmmmmm", "...hh...", "...hh...", "..hhhh..", "........"},
    {"w.......", ".h......", "..h.....", "...h....", "....h...", ".....hmm", "......mm", ".......h"},
    {"........", "........", "..mmmm.m", ".mwmmmmm", "mmmmmmmm", ".hhhhhhm", "..hhhh.m", "........"},
    {"........", "....mmm.", "...mm.mm", "...hh...", "..mm....", "mmm.....", "mm......", "........"},
    {"........", ".wm..mw.", ".mmmmmm.", "mmmmmmmm", ".mhmmhm.", "hm.mm.mh", "h..hh..h", "........"},
    {"m......m", "mm.mm.mm", ".mmmmmm.", "..mhhm..", "..mmmm..", ".h.mm.h.", "...mm...", "...mm..."},   /* claws up, the tail curled under */
    {"mm.mm.mm", "mmmmmmmm", ".mhmmhm.", ".mmmmmm.", ".mmhhmm.", ".mmmmmm.", ".mmmmmm.", "........"},   /* a coat: sleeves, a collar */
    {"........", "........", ".mmmmmm.", "mmmmmmmm", "hhhhhhhh", "mmmmmmmm", "hhhhhhhh", "........"},   /* boards side by side, their seams darker */
};

static uint16_t coat_color(int tier) { return tier == 1 ? RGB565(165, 115, 60) : tier == 2 ? RGB565(215, 215, 225) : RGB565(90, 230, 220); }   /* hide brown, iron white, gem cyan */

static void item_look(int id, int *a, uint16_t *m, uint16_t *h)
{
    static const uint16_t tier_c[5] = {0, RGB565(165, 125, 70), RGB565(140, 140, 140), RGB565(225, 225, 232), RGB565(90, 230, 220)};   /* gem: the gem's cyan */
    *h = RGB565(115, 80, 40);
    const item_t *it = &items[id];
    if (it->kind == K_COAT) { *a = A_COAT; *m = coat_color(it->tier); return; }
    if (it->kind >= K_PICK) {
        *a = it->kind == K_PICK ? A_PICK : it->kind == K_AXE ? A_AXE : it->kind == K_SHOVEL ? A_SHOVEL :
             it->kind == K_SWORD ? A_SWORD : it->kind == K_ROD ? A_ROD : A_HOE;
        if (it->kind == K_ROD) { *m = RGB565(150, 150, 158); return; }   /* the reel's grey */
        *m = tier_c[it->tier];
        return;
    }
    switch (id) {
    case I_STICK:       *a = A_STICK; *m = *h; break;
    case I_COAL:        *a = A_LUMP;  *m = RGB565(45, 45, 50); break;
    case I_HIDE:        *a = A_LUMP;  *m = RGB565(165, 115, 60); break;
    case I_IRON:        *a = A_INGOT; *m = RGB565(220, 220, 228); break;
    case I_GEM:         *a = A_GEM;   *m = RGB565(90, 230, 220); break;
    case I_RAW_MEAT:    *a = A_MEAT;  *m = RGB565(220, 95, 95); break;
    case I_COOKED_MEAT: *a = A_MEAT;  *m = RGB565(150, 85, 45); break;
    case I_APPLE:       *a = A_APPLE; *m = RGB565(210, 40, 40); break;
    case I_RAW_FISH:    *a = A_FISH; *m = RGB565(120, 150, 165); *h = RGB565(215, 215, 205); break;
    case I_COOKED_FISH: *a = A_FISH; *m = RGB565(170, 110, 60); *h = RGB565(215, 170, 110); break;
    case I_WORM:        *a = A_WORM; *m = RGB565(205, 120, 125); *h = RGB565(160, 80, 90); break;   /* pink, its saddle darker */
    case I_FROG:        *a = A_FROG; *m = RGB565(110, 140, 60); *h = RGB565(60, 80, 35); break;   /* olive, its legs darker, gold-rimmed eyes */
    case I_RAFT:        *a = A_RAFT; *m = RGB565(190, 145, 80); *h = RGB565(120, 85, 45); break;   /* planks, their seams darker */
    case I_CRAYFISH:    *a = A_CRAY; *m = RGB565(170, 70, 45); *h = RGB565(110, 40, 30); break;   /* brick red, its claws darker */
    case I_MUSHROOM:    *a = A_MUSHROOM; *m = RGB565(150, 100, 55); *h = RGB565(225, 215, 190); break;
    case I_SEEDS:       *a = A_SEEDS; *m = RGB565(120, 175, 60); break;
    case I_WHEAT:       *a = A_WHEAT; *m = RGB565(225, 195, 90); *h = RGB565(170, 140, 60); break;
    case I_BREAD:       *a = A_BREAD; *m = RGB565(195, 145, 75); break;
    case I_BUCKET:      *a = A_BUCKET; *m = RGB565(200, 200, 208); *h = RGB565(140, 140, 150); break;
    case I_WATER_BUCKET: *a = A_BUCKET; *m = RGB565(60, 110, 225); *h = RGB565(140, 140, 150); break;
    case TORCH:         *a = A_TORCH; *m = RGB565(255, 200, 70); break;
    case DOOR:          *a = A_DOOR; *m = RGB565(175, 130, 75); *h = RGB565(105, 70, 35); break;
    case SAPLING:       *a = A_SAPLING; *m = RGB565(60, 150, 50); break;
    case FLOWER_R:      *a = A_FLOWER; *m = RGB565(220, 45, 50); *h = RGB565(70, 150, 50); break;
    case FLOWER_Y:      *a = A_FLOWER; *m = RGB565(245, 215, 50); *h = RGB565(70, 150, 50); break;
    case FLOWER_B:      *a = A_FLOWER; *m = RGB565(70, 110, 235); *h = RGB565(70, 150, 50); break;
    case FLOWER_W:      *a = A_FLOWER; *m = RGB565(235, 235, 235); *h = RGB565(70, 150, 50); break;
    case BLOOM:         *a = A_FLOWER; *m = RGB565(120, 180, 255); *h = RGB565(70, 150, 50); break;
    default:            *a = -1; *m = 0; break;
    }
}

#define SHADOW RGB565(55, 55, 66)

/* look: 0 as it is, 1 its dark outline, 2 at half brightness; sc pixels per texel (2: the 16 x 16 icon) */
static void item_px(uint16_t *fb, int x, int y, int id, int look, int sc)
{
#define LOOK(c) (look == 1 ? SHADOW : look == 2 ? (uint16_t)(((c) >> 1) & 0x7BEF) : (c))
    int a;
    uint16_t m, h;
    if (!id || !ui_visible(x, y, 8 * sc, 8 * sc)) return;
    item_look(id, &a, &m, &h);
    if (a < 0) {                                           /* a block: its side or top face */
        int f = (id == GRASS || id == LOG || id == FURNACE || id == CHEST || id == TABLE) ? 0 : 1;
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 8; u++) ui_fill(fb, x + u * sc, y + v * sc, sc, sc, LOOK(TEXC(id, f, 7 - v, u)));
        return;
    }
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            char c = art[a][v][u];
            if (c == '.') continue;
            ui_fill(fb, x + u * sc, y + v * sc, sc, sc, LOOK(c == 'm' ? m : c == 'h' ? h : RGB565(245, 245, 240)));
        }
}

#undef LOOK
#ifdef LK_COOP
/* The icon as sprite art (render.c draws it in the other player's hand): 1..3 index rgb. A block's texels go by
   brightness into three shades. */
void item_sprite(int id, uint8_t px[64], uint8_t rgb[6][3])
{
    int a, sum[3][3] = {{0}}, cnt[3] = {0};
    uint16_t m, h;
    item_look(id, &a, &m, &h);
    int f = (id == GRASS || id == LOG || id == FURNACE || id == CHEST || id == TABLE) ? 0 : 1;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            int k = 0;
            uint16_t c = 0;
            if (a < 0) {
                c = TEXC(id, f, 7 - v, u);
                int y = (c >> 11) * 16 + (c >> 5 & 63) * 8 + (c & 31) * 4;
                k = y < 300 ? 1 : y < 520 ? 2 : 3;
            } else if (art[a][v][u] != '.') {
                k = art[a][v][u] == 'm' ? 1 : art[a][v][u] == 'h' ? 2 : 3;
                c = k == 1 ? m : k == 2 ? h : RGB565(245, 245, 240);
            }
            px[v * 8 + u] = (uint8_t)k;
            if (k) { sum[k - 1][0] += (c >> 11) << 3; sum[k - 1][1] += (c >> 5 & 63) << 2; sum[k - 1][2] += (c & 31) << 3; cnt[k - 1]++; }
        }
    memset(rgb, 0, 18);
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 3 && cnt[k]; i++) rgb[k][i] = (uint8_t)(sum[k][i] / cnt[k]);
}
#endif
void ui_item(uint16_t *fb, int x, int y, int id) { item_px(fb, x, y, id, 0, 2); }
uint16_t item_color(int id) { int a; uint16_t m, h; item_look(id, &a, &m, &h); return a >= 0 ? m : RGB565(225, 225, 225); }
void ui_item_shadow(uint16_t *fb, int x, int y, int id) { item_px(fb, x, y, id, 1, 2); }
void ui_item_dim(uint16_t *fb, int x, int y, int id) { item_px(fb, x, y, id, 2, 2); }

/* ---------- the hand ----------
 * At the view's bottom right, in 3D: empty, your arm as a box; a block, a cube (top, front, left); an item, its
 * art big, tilted and with thickness, and no arm (as first-person block games do). It sways and bobs with the step,
 * follows the eye's dips with a little lag, and swings on use (down and in over swing_t's 10 frames).
 * SETTINGS > VIEW MOTION: CALM holds it still but for the swing. */
#define HAND_R  (VX + LK_VIEW_W)                           /* the corner it sits in */
#define HAND_B  (VY + LK_VIEW_H)
#define ITEM_X  (HAND_R - 76)                              /* an item's art: its top left, */
                                                           /* its top edge (88, 8) and its left edge (-11, 88) */

/* An item's top: its lowest drawn row ends under the screen's edge, so it is held from below and never floats. */
static int item_top(int a)
{
    int row = 7;
    for (; row > 0; row--) { int i = 0; while (i < 8 && art[a][row][i] == '.') i++; if (i < 8) break; }
    return HAND_B + 12 - (row + 1) * 11;
}

static void hand_offset(int *dx, int *dy)
{
    float sw = P.swing_t ? fsin((float)(10 - P.swing_t) * (PI_F / 10))      /* one swing: a hit, a block placed */
             : crack_stage ? 0.5f + 0.5f * fsin((float)(M.frames & 15) * (PI_F / 8)) : 0;   /* digging: swing after swing */
    *dx = (int)(-10.0f * sw);
    *dy = (int)(14.0f * sw);
    if (P.push_t) {                                        /* placing: a short push forward, toward the cross */
        float p = fsin((float)(10 - P.push_t) * (PI_F / 10));
        *dx = (int)(-18.0f * p); *dy = (int)(-10.0f * p);
    }
    if (P.eat_t) {                                         /* eating: up to the face, chewing */
        float p = fsin((float)(10 - P.eat_t) * (PI_F / 10));
        *dx = (int)(-70.0f * p); *dy = (int)(-52.0f * p) + (P.eat_t & 2 ? 3 : 0);
    }
    if (S.motion) return;
    float s = fsin(P.bob);
    *dx += (int)(2.5f * s);
    *dy += (int)(3.0f * (s < 0 ? -s : s)) - (int)(P.bob_y * 40.0f);
}

/* What the hand shows: while eating, the food, though that was the last one. */
static int hand_id(void) { return P.eat_t ? P.eat_id : P.inv[P.sel].n ? P.inv[P.sel].id : 0; }

uint32_t hand_sig(void)
{
    int dx, dy;
    hand_offset(&dx, &dy);
    return ((uint32_t)(dx + 64) * 128 + (uint32_t)(dy + 64)) * 256 + (uint32_t)hand_id() + 1;
}

/* A line from (tx, ty) to (ex, ey), hanging sag pixels at its middle, clipped to the view. */
static void line_px(uint16_t *fb, int tx, int ty, int ex, int ey, float sag, uint16_t c)
{
    int n = (ex > tx ? ex - tx : tx - ex) + (ey > ty ? ey - ty : ty - ey);
    if (n > 400) n = 400;
    for (int i = 0; i <= n; i++) {
        float s = n ? (float)i / n : 0;
        int px = tx + (int)((float)(ex - tx) * s), py = ty + (int)((float)(ey - ty) * s + 4 * s * (1 - s) * sag);
        if (px >= VX && px < VX + LK_VIEW_W && py >= VY && py < VY + LK_VIEW_H) ui_fill(fb, px, py, 1, 1, c);
    }
}

/* Fishing (fish.c): the line from the rod's tip to the bob or the fish, sagging by its slack, its colour by its
   tension (yellow pulling hard, red near breaking); with a fish on, the tension's bar under the cross, marked where
   the line pays out by itself. */
static void fish_draw(uint16_t *fb, int cx, int cy)
{
    float x, y, z, ten, slack;
    int ex, ey, dx, dy;
    if (!fish_line(&x, &y, &z, &ten, &slack) || !render_project(x, y, z, &ex, &ey)) return;
    hand_offset(&dx, &dy);
    int a, tx = ITEM_X + dx + 3;
    uint16_t m, h;
    item_look(I_ROD, &a, &m, &h);
    int ty = item_top(a) + dy + 4;   /* the rod's tip: its art's top left */
    uint16_t c = ten >= 0.8f ? RGB565(235, 60, 40) : ten >= 0.45f ? RGB565(245, 205, 60) : RGB565(225, 225, 215);
    float sag = 4 + slack * 10;            /* pixels the line hangs at its middle */
    if (sag > 40) sag = 40;
    line_px(fb, tx, ty, ex, ey, sag, c);
    if (!fish_hooked()) return;
    int w = (int)(ten * 21 + 0.5f);
    if (w > 21) w = 21;
    ui_fill(fb, cx - 10, cy + 7, 21, 3, RGB565(40, 40, 44));
    ui_fill(fb, cx - 10, cy + 7, w, 3, c);
    ui_fill(fb, cx - 10 + 12, cy + 6, 1, 5, RGB565(255, 255, 255));   /* 0.55 of the bar: the line pays out from here */
}

#ifdef LK_COOP
static void peer_line(uint16_t *fb)                        /* the other one's fishing line and bob */
{
    coop_act_t a;
    float x, y, z, yaw;
    int tx, ty, ex, ey;
    if (!coop_peer(&x, &y, &z, &yaw) || !coop_peer_act(&a) || !a.line) return;
    float vx = x - P.x, vz = z - P.z, d = sqrtf(vx * vx + vz * vz) + 0.001f, rx = -vz / d, rz = vx / d;
    float side = fcos(yaw) * rx + fsin(yaw) * rz < -0.7f ? -0.25f : 0.25f;   /* the hand's side on screen: left only when they walk left */
    if (!render_project(x + rx * side, y + 0.75f, z + rz * side, &tx, &ty) || !render_project(a.lx, a.ly, a.lz, &ex, &ey)) return;   /* the rod's end */
    line_px(fb, tx, ty, ex, ey, 6, RGB565(225, 225, 215));
    if (ex >= VX && ex < VX + LK_VIEW_W - 3 && ey >= VY && ey < VY + LK_VIEW_H - 3) ui_fill(fb, ex - 1, ey - 1, 3, 3, RGB565(230, 60, 50));
}
#endif

#ifdef LK_COOP
static void peer_name(uint16_t *fb)                        /* the other one's name over their head */
{
    float x, y, z, yaw;
    int sx, sy;
    const char *n = coop_peer_name();
    if (!n[0] || !coop_peer(&x, &y, &z, &yaw)) return;
    coop_act_t a;
    if (coop_peer_act(&a) && a.sleep) { x = a.lx + 0.5f; y = a.ly - 0.9f; z = a.lz + 0.5f; }   /* the name stays over the bed */
    if (!render_project(x, y + 2.05f, z, &sx, &sy)) return;
    int w = ui_text_w(n, 1);
    sx -= w / 2; sy -= 9;
    if (sx < VX + 2 || sx + w + 2 > VX + LK_VIEW_W || sy < VY + 2 || sy + 10 > VY + LK_VIEW_H) return;
    ui_fill(fb, sx - 2, sy - 2, w + 3, 11, RGB565(30, 30, 34));
    ui_text(fb, sx, sy, n, RGB565(255, 255, 255), 1);
}
#endif

static int hand_light = 32;                                /* the sleep fade, on the hand as on the view */
/* How many steps of s a value v (in 4ths of det's cells) takes to leave its cell (at det wide): at least 1. */
static inline int cell_left(int v, int s, int cell, int det)
{
    if (s > 0) return ((cell + 1) * det - v + s - 1) / s;
    return s < 0 ? (v - cell * det) / -s + 1 : SCREEN_W;
}

/* One face: 8x8 colours on the parallelogram from (ox, oy) with edges u and v (ux * vy - uy * vx > 0), lit k/256;
 * a texel whose mask bit is off is a hole. Filled by runs: divisions only where a
 * texel starts, not for each pixel (the hand was 23% of a walking frame). */
static void hand_face(uint16_t *fb, int ox, int oy, int ux, int uy, int vx, int vy, const uint16_t tx[64], uint64_t mask, int k)
{
    const rect_t cl = clip;
    const int det = ux * vy - uy * vx, sa = 8 * vy, sb = -8 * uy, lit = (k >> 3) * hand_light >> 5;
    int x0 = ox + (ux < 0 ? ux : 0) + (vx < 0 ? vx : 0), x1 = ox + (ux > 0 ? ux : 0) + (vx > 0 ? vx : 0);
    int y0 = oy + (uy < 0 ? uy : 0) + (vy < 0 ? vy : 0), y1 = oy + (uy > 0 ? uy : 0) + (vy > 0 ? vy : 0);
    if (x0 < VX) x0 = VX;
    if (x0 < cl.x) x0 = cl.x;
    if (y0 < VY) y0 = VY;
    if (y0 < cl.y) y0 = cl.y;
    if (x1 > HAND_R) x1 = HAND_R;
    if (x1 > cl.x + cl.w) x1 = cl.x + cl.w;
    if (y1 > HAND_B) y1 = HAND_B;
    if (y1 > cl.y + cl.h) y1 = cl.y + cl.h;
    if (x0 >= x1 || y0 >= y1) return;
    uint16_t c[64];
    for (int i = 0; i < 64; i++) c[i] = scale565(tx[i], lit);
    for (int y = y0; y < y1; y++) {
        const int px = 2 * (x0 - ox) + 1, py = 2 * (y - oy) + 1;    /* the pixel's centre, doubled */
        int a = 4 * (px * vy - py * vx), b = 4 * (ux * py - uy * px), x = x0;   /* 0 to 8 det across the face */
        while (x < x1 && ((unsigned)a >= (unsigned)(8 * det) || (unsigned)b >= (unsigned)(8 * det))) x++, a += sa, b += sb;
        if (x >= x1) continue;
        int i = a / det, j = b / det, na = cell_left(a, sa, i, det), nb = cell_left(b, sb, j, det);   /* the texel, and the pixels left in it */
        uint16_t *row = fb + y * SCREEN_W;
        for (;;) {                                         /* a texel's run; a pixel's step is under one texel */
            const int n = na < nb ? na : nb, end = x + n < x1 ? x + n : x1, at = j * 8 + i;
            if (mask >> at & 1) { const uint16_t cc = c[at]; g_gfx.px += (uint32_t)(end - x); for (; x < end; x++) row[x] = cc; }
            x = end;
            if (x >= x1) break;
            a += n * sa; b += n * sb;
            if (!(na -= n)) { i += sa > 0 ? 1 : -1; if ((unsigned)i > 7) break; na = cell_left(a, sa, i, det); }
            if (!(nb -= n)) { j += sb > 0 ? 1 : -1; if ((unsigned)j > 7) break; nb = cell_left(b, sb, j, det); }
        }
    }
}

static void hand_draw(uint16_t *fb)
{
    int dx, dy, a, id = hand_id();
    uint16_t tx[64], m, h;
    uint64_t mask = ~(uint64_t)0;
    hand_offset(&dx, &dy);
    hand_light = fade_scale(sleep_fade());
    if (!ui_visible(HAND_BOX.x, HAND_BOX.y, HAND_BOX.w, HAND_B - HAND_BOX.y)) return;
    if (!id && raft.on == RAFT_RIDING) return;            /* both hands are on the oars */
    if (!id) {                                             /* the arm: skin to the fist, then your sleeve (your hood's colour) */
        const uint8_t *hood = hood_rgb(S.hood);
        uint16_t end[64];
        for (int i = 0; i < 64; i++) {
            end[i] = (i + i / 8) % 5 ? RGB565(235, 190, 150) : RGB565(224, 178, 138);
            tx[i] = i % 8 < 5 ? end[i] : RGB565(hood[0], hood[1], hood[2]);                /* along u */
        }
        uint16_t top[64];
        for (int i = 0; i < 64; i++) top[i] = tx[(i % 8) * 8 + i / 8];                     /* along v */
        int x = HAND_R - 46 + dx, y = HAND_B - 44 + dy;
        hand_face(fb, x, y, 22, -14, 48, 52, top, mask, 256);
        hand_face(fb, x, y, 48, 52, -4, 22, tx, mask, 176);
        hand_face(fb, x, y, 22, -14, -4, 22, end, mask, 216);
        return;
    }
    item_look(id, &a, &m, &h);
    if (a < 0) {                                           /* a block: a cube */
        int x = HAND_R - 38 + dx, y = HAND_B - 24 + dy;    /* its nearest top corner; edges of one length: (39,-11), (-28,-17), (0,44) */
        for (int face = 0; face < 3; face++) {             /* top, front, left */
            int f = face == 0 ? 1 : face == 1 ? 0 : 3;
            for (int i = 0; i < 64; i++) tx[i] = TEXC(id, f, 7 - i / 8, i % 8);
            if (face == 0) hand_face(fb, x - 28, y - 17, 39, -11, 28, 17, tx, mask, 256);
            else if (face == 1) hand_face(fb, x, y, 39, -11, 0, 44, tx, mask, 208);
            else hand_face(fb, x - 28, y - 17, 28, 17, 0, 44, tx, mask, 156);
        }
        return;
    }
    mask = 0;
    for (int i = 0; i < 64; i++) {
        char c = art[a][i / 8][i % 8];
        tx[i] = c == 'm' ? m : c == 'h' ? h : RGB565(245, 245, 240);
        if (c != '.') mask |= (uint64_t)1 << i;
    }
    for (int d = 6; d >= 0; d -= 2)                        /* the thickness: darker copies behind */
        hand_face(fb, ITEM_X + dx + d, item_top(a) + dy + d / 2, 88, 8, -11, 88, tx, mask, d ? 140 - d * 6 : 256);
}

/* Text in a column w pixels wide, broken between words; one line per LINE.
 * With fb == 0 only counts the lines. */
int ui_wrap(uint16_t *fb, int x, int y, int w, const char *s, uint16_t c)
{
    char line[48];
    int lines = 0;
    while (*s) {
        while (*s == ' ') s++;
        int n = 0, cut = 0;                                /* longest prefix that fits, at a space */
        while (s[n] && n < 47) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (ui_text_w(line, 2) > w) break;
            n++;
            if (!s[n] || s[n] == ' ') cut = n;
        }
        if (!cut) cut = n ? n : 1;                         /* one long word: break it */
        for (int i = 0; i < cut; i++) line[i] = s[i];
        line[cut] = 0;
        if (fb) ui_text(fb, x, y + lines * LINE, line, c, 2);
        lines++;
        s += cut;
    }
    return lines;
}

/* A 22x22 slot: frame, icon, count, durability bar. */
void ui_slot(uint16_t *fb, int x, int y, const slot_t *s, bool hi) { ui_slot_lift(fb, x, y, s, hi, 0); }

/* A slot whose contents stand lift pixels up out of their frame (a pop: a slot that just got more). */
void ui_slot_lift(uint16_t *fb, int x, int y, const slot_t *s, bool hi, int lift)
{
    ui_fill(fb, x, y, 22, 22, hi ? RGB565(255, 255, 255) : RGB565(95, 95, 100));
    ui_fill(fb, x + 2, y + 2, 18, 18, RGB565(28, 28, 32));
    if (!s->n) return;
    y -= lift;
    ui_item(fb, x + 3, y + 3, s->id);
    int mx = tool_max(s->id);
    if (mx && s->dur < mx) {
        int w = 14 * s->dur / mx;
        ui_fill(fb, x + 4, y + 18, 14, 2, RGB565(20, 20, 20));
        ui_fill(fb, x + 4, y + 18, w, 1, s->dur * 3 > mx ? RGB565(60, 220, 60) : RGB565(230, 60, 40));
    }
    if (s->n > 1) {
        char b[4];
        ui_fmt(b, sizeof b, "%d", s->n);
        ui_text(fb, x + 20 - ui_text_w(b, 2), y + 8, b, RGB565(255, 255, 255), 2);
    }
}

/* ---------- HUD ---------- */

#define HB_S   22
#define HB_W   (9 * HB_S + 2)
#define HB_X   (VX + (LK_VIEW_W - HB_W) / 2)
#define HB_Y   (VY + LK_VIEW_H - HB_S - 5)

static const char *const heart_art[8] = {
    ".##...##.", "#rr#.#rr#", "#rrrrrrr#", "#rrrrrrr#", ".#rrrrr#.", "..#rrr#..", "...#r#...", "....#....",
};
static const char *const food_art[8] = {
    "....##...", "...#rr#..", "..#rrrr#.", "..#rrrr#.", "...#rr#..", "..##ww#..", ".#w#.....", "..#......",
};
static const char *const bubble_art[8] = {
    "..###....", ".#rrr#...", "#rwrrr#..", "#rrrrr#..", "#rrrrr#..", ".#rrr#...", "..###....", ".........",
};

/* One icon; fill: 2 full, 1 half (left), 0 empty. What was filled before (was) but no
 * longer is shows in lost instead of empty. */
static uint16_t icon_edge = RGB565(15, 15, 18);             /* an icon's outline (red on the food icons when hunger shows) */
static void hud_icon_lost(uint16_t *fb, int x, int y, const char *const *a, uint16_t full, int fill, int was, uint16_t lost)
{
    if (!ui_visible(x, y, 9, 8)) return;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 9; u++) {
            char c = a[v][u];
            if (c == '.') continue;
            uint16_t col = icon_edge;
            if (c == 'r') col = fill == 2 || (fill == 1 && u < 4) ? full : was == 2 || (was == 1 && u < 4) ? lost : RGB565(60, 40, 40);
            if (c == 'w') col = fill ? RGB565(240, 240, 235) : RGB565(60, 60, 60);
            ui_fill(fb, x + u, y + v, 1, 1, col);
        }
}

static void hud_icon(uint16_t *fb, int x, int y, const char *const *a, uint16_t full, int fill)
{
    hud_icon_lost(fb, x, y, a, full, fill, 0, 0);
}

/* Hunger's sign (the sound of an empty stomach, shown): from 3 food down the food icons' outline turns red and, with motion on, they bob a pixel a quarter second. */
int hunger_bob(void) { return P.food <= 3 && !CREATIVE() && P.hp > 0 && !S.motion ? (int)(M.frames >> 3 & 1) : 0; }

static struct { char a[40], b[40]; int t; uint32_t n; } T;
static struct { char a[40], b[40]; } TQ[4];                /* toasts waiting their turn */
static int tq_n;
static int name_t, name_sel = -1, name_id = -1;            /* the held item's name, shortly */
static uint8_t pick_id, pick_n, pick_t;                    /* the last thing that went to the bag, how many, frames left */
static uint8_t gain_t[9];                                  /* hotbar slots that just got more: frames of gold left */
static int hit_from;                                       /* hp before the last hit (blinks while P.hurt_t) */

void hearts_hit(int from) { hit_from = from; }

#define GAIN_T (TARGET_FPS / 2)
static int8_t bag_slot = -1;                               /* the last slot of all that got more, and its frames since */
static uint8_t bag_age = POP_F;
void slot_gained(int i) { if (i < 9) gain_t[i] = GAIN_T; bag_slot = (int8_t)i; bag_age = 0; }

/* The pop of a slot that got more: up fast, settling back (pixels, frames since). */
static int pop_lift(int age) { static const uint8_t k[POP_F] = {1, 3, 4, 3, 2, 1}; return age >= 0 && age < POP_F ? k[age] : 0; }
int slot_pop(int i)
{
    if (i < 9 && gain_t[i]) return pop_lift(GAIN_T - gain_t[i]);
    return i == bag_slot ? pop_lift(bag_age) : 0;
}

static void toast_show(const char *a, const char *b)
{
    ui_fmt(T.a, sizeof T.a, "%s", a);
    ui_fmt(T.b, sizeof T.b, "%s", b ? b : "");
    T.t = 3 * TARGET_FPS;
    T.n++;
}

static bool held;                                          /* toast_hold: the queue waits, nothing shows */

void toast(const char *a, const char *b)
{
    tally_ev(TE_TOAST);
    if (T.t || held) {                                             /* one is showing: queue (or replace the last) */
        int k = tq_n < 4 ? tq_n++ : 3;
        ui_fmt(TQ[k].a, sizeof TQ[k].a, "%s", a);
        ui_fmt(TQ[k].b, sizeof TQ[k].b, "%s", b ? b : "");
        return;
    }
    toast_show(a, b);
}

/* Feedback on what you just did: shown now, over whatever is showing; the queue keeps its place. */
void toast_now(const char *a, const char *b)
{
    if (held) toast(a, b); else { tally_ev(TE_TOAST); toast_show(a, b); } }

static void toast_next(void)                               /* the first waiting one, now */
{
    ui_fmt(T.a, sizeof T.a, "%s", TQ[0].a);
    ui_fmt(T.b, sizeof T.b, "%s", TQ[0].b);
    for (int k = 1; k < tq_n; k++) TQ[k - 1] = TQ[k];
    tq_n--;
    T.t = 3 * TARGET_FPS;
    T.n++;
}

/* A screen that must stand alone (the ending): the one showing goes back to the head of the queue, the
 * rest wait behind it, and they come in turn once it is released. */
void toast_hold(bool on)
{
    if (on == held) return;
    held = on;
    if (on && T.t) {
        int n = tq_n < 4 ? tq_n : 3;
        for (int k = n; k > 0; k--) TQ[k] = TQ[k - 1];
        ui_fmt(TQ[0].a, sizeof TQ[0].a, "%s", T.a);
        ui_fmt(TQ[0].b, sizeof TQ[0].b, "%s", T.b);
        tq_n = n + 1;
        T.t = 0;
    }
    if (!on && !T.t && tq_n) toast_next();
}

void toast_clear(void) { T.t = 0; tq_n = 0; memset(gain_t, 0, sizeof gain_t); bag_age = POP_F; pick_t = 0; }

void toast_tick(void)
{
    if (T.t && --T.t == 0 && tq_n) toast_next();
    int id = P.inv[P.sel].n ? P.inv[P.sel].id : 0;
    if (P.sel != name_sel || id != name_id) { name_sel = P.sel; name_id = id; name_t = id ? 2 * TARGET_FPS : 0; }
    else if (name_t) name_t--;
    if (pick_t) pick_t--;
    for (int i = 0; i < 9; i++) if (gain_t[i]) gain_t[i]--;
    if (bag_age < POP_F) bag_age++;
}

/* The toast's motion: it drops in from above over TOAST_IN frames (ease-out: fast, then settling) and
 * leaves upward over TOAST_OUT (ease-in: the exit quicker than the entrance), the band's rule. */
#define TOAST_IN  6
#define TOAST_OUT 3
int toast_dy(void)                                         /* pixels above its place this frame (<= 0) */
{
    if (!T.t) return 0;
    int age = 3 * TARGET_FPS - T.t;
    if (age < TOAST_IN) { int r = TOAST_IN - age; return -(TOAST_H * r * r) / (TOAST_IN * TOAST_IN); }
    if (T.t <= TOAST_OUT) { int r = TOAST_OUT - T.t + 1; return -(TOAST_H * r * r) / ((TOAST_OUT + 1) * (TOAST_OUT + 1)); }
    return 0;
}

uint32_t toast_sig(void) { return T.t ? (T.n * 2 + 1) * 64u + (uint32_t)(-toast_dy()) : 0; }

/* The toast showing (k = 0) or the k-th waiting; false: none (tests read what the game says). */
bool toast_peek(int k, char *a, char *b)
{
    if (k == 0) { if (!T.t) return false; ui_fmt(a, 40, "%s", T.a); ui_fmt(b, 40, "%s", T.b); return true; }
    if (k < 1 || k > tq_n) return false;
    ui_fmt(a, 40, "%s", TQ[k - 1].a); ui_fmt(b, 40, "%s", TQ[k - 1].b);
    return true;
}
void ui_pickup(int id, int n)
{
    int t = (pick_t && pick_id == id ? pick_n : 0) + n;      /* the same thing again: the count grows */
    pick_id = (uint8_t)id; pick_n = (uint8_t)(t > 99 ? 99 : t); pick_t = 2 * TARGET_FPS;
}
uint32_t name_sig(void) { return (name_t ? (uint32_t)(name_sel * 64 + name_id + 1) : 0) ^ (pick_t ? (uint32_t)(pick_id * 128 + pick_n) << 16 : 0); }
uint32_t gain_sig(void) { uint32_t h = 0; for (int i = 0; i < 9; i++) h = h * 8 + (gain_t[i] != 0) + (uint32_t)slot_pop(i) * 2; return h; }

/* The charge bar's filled width under the cross, 1..8; 0: full (no bar). The view's signature holds it. */
int charge_bar(void)
{
    int need = weapon_charge(P.inv[P.sel].n ? P.inv[P.sel].id : 0);
    return P.atk_t < need && !CREATIVE() ? 1 + 8 * P.atk_t / need : 0;
}


void ui_overlays(uint16_t *fb)
{
    int cx = VX + LK_VIEW_W / 2, cy = VY + LK_VIEW_H / 2;
#ifdef LK_DEV
    if (render_cap_nohud) {                                 /* (frame capture: the world without its bars; a friend keeps their rod and name) */
#ifdef LK_COOP
        peer_line(fb);
        peer_name(fb);
#endif
        return;
    }
#endif
    if (!fish_waiting()) {                                  /* (the bob out: no cross over it) */
        ui_fill(fb, cx - 4, cy, 9, 1, RGB565(255, 255, 255));
        ui_fill(fb, cx, cy - 4, 1, 9, RGB565(255, 255, 255));
    }
    if (aim_use)                                            /* the use mark: four corners round the cross, on a block that does something */
        for (int c = 0; c < 4; c++) ui_fill(fb, cx - 6 + (c & 1) * 11, cy - 6 + (c >> 1) * 11, 2, 2, RGB565(255, 255, 255));
    int bar = charge_bar();                                 /* the attack's charge: a bar under the cross */
    if (bar) {
        ui_fill(fb, cx - 4, cy + 7, 9, 2, RGB565(40, 40, 44));
        ui_fill(fb, cx - 4, cy + 7, bar, 2, RGB565(200, 200, 200));
    }
    fish_draw(fb, cx, cy);
#ifdef LK_COOP
    peer_line(fb);
    peer_name(fb);
#endif
    hand_draw(fb);                                       

    /* hotbar (each group skipped whole when the strip being drawn misses it) */
    ui_fill(fb, HB_X, HB_Y, HB_W, HB_S + 2, RGB565(40, 40, 44));
    for (int i = 0; i < 9 && ui_visible(HB_X, HB_Y, HB_W, HB_S + 2); i++) {
        int x = HB_X + 1 + i * HB_S, y = HB_Y + 1;
        ui_slot_lift(fb, x, y, &P.inv[i], i == P.sel, slot_pop(i));
        if (gain_t[i] && P.inv[i].n) {                     /* just got more: a gold frame, a gold count */
            uint16_t c = RGB565(255, 200, 40);
            ui_fill(fb, x, y, 22, 2, c); ui_fill(fb, x, y + 20, 22, 2, c);
            ui_fill(fb, x, y, 2, 22, c); ui_fill(fb, x + 20, y, 2, 22, c);
            if (P.inv[i].n > 1) {
                char b[4];
                ui_fmt(b, sizeof b, "%d", P.inv[i].n);
                ui_text(fb, x + 20 - ui_text_w(b, 2), y + 8 - slot_pop(i), b, c, 2);
            }
        }
    }

    if (!CREATIVE() && ui_visible(HB_X, HB_Y - 21, HB_W, 20)) {   /* hearts, food, air */
        int shake = P.hurt_t > 5 && !S.motion ? (P.hurt_t & 1 ? -1 : 1) : 0;   /* a hit: the hearts jolt, the lost ones blink */
        int bob = hunger_bob();
        uint16_t lost = (P.hurt_t + 1) & 2 ? RGB565(255, 255, 255) : RGB565(60, 40, 40);
        for (int i = 0; i < 10; i++) {
            int hp = P.hp - i * 2, fd = P.food - i * 2, was = P.hurt_t ? hit_from - i * 2 : 0;
            icon_edge = P.coat.n ? coat_color(items[P.coat.id].tier) : RGB565(15, 15, 18);   /* a coat worn: the hearts' outline is its colour */
            hud_icon_lost(fb, HB_X + 1 + i * 9, HB_Y - 10 + shake, heart_art, RGB565(220, 30, 30), hp >= 2 ? 2 : hp == 1,
                          was >= 2 ? 2 : was == 1, lost);
            icon_edge = P.food <= 3 ? RGB565(230, 40, 30) : RGB565(15, 15, 18);
            hud_icon(fb, HB_X + HB_W - 10 - i * 9, HB_Y - 10 - bob, food_art, RGB565(190, 120, 60), fd >= 2 ? 2 : fd == 1);
            icon_edge = RGB565(15, 15, 18);
        }
        if (P.coat.n) {                                        /* its wear: a line under the hearts, short as it goes */
            int mx = tool_max(P.coat.id);
            ui_fill(fb, HB_X + 1, HB_Y - 2, 90 * P.coat.dur / mx, 1, coat_color(items[P.coat.id].tier));
        }
        if (P.air < 300)
            for (int i = 0; i < 10; i++)
                if (P.air > i * 30) hud_icon(fb, HB_X + HB_W - 10 - i * 9, HB_Y - 20, bubble_art, RGB565(80, 150, 255), 2);
    }
    int out, cap = director_danger(&out);
    if ((cap || out) && M.mode != MODE_DAILY && ui_visible(VX + 3, HB_Y - 6, 54, 30)) {   /* the danger number, left of the hotbar */
        char b[8];
        ui_fmt(b, sizeof b, "%d/%d", out, cap);
        uint16_t c = out >= cap ? RGB565(255, 90, 80) : RGB565(255, 255, 255);
        ui_fill(fb, VX + 3, HB_Y - 6, 54, 30, RGB565(30, 30, 50));
        ui_text(fb, VX + 30 - ui_text_w("HUNTERS", 2) / 2, HB_Y - 3, "HUNTERS", RGB565(200, 200, 220), 2);
        ui_text(fb, VX + 30 - ui_text_w(b, 2) / 2, HB_Y + 10, b, c, 2);
    }
    if (M.mode == MODE_DAILY) {                            /* the race clock, left of the hotbar */
        char b[8];
        unsigned t = M.frames / TARGET_FPS;
        ui_fmt(b, sizeof b, "%02u:%02u", t / 60 % 100, t % 60);
        ui_fill(fb, VX + 3, HB_Y + 2, ui_text_w(b, 2) + 8, 20, RGB565(30, 30, 50));
        ui_text(fb, VX + 7, HB_Y + 5, b, RGB565(255, 255, 255), 2);
    }
    if (name_t || pick_t) {
        char got[32];
        const char *nm = items[name_id].name;
        if (pick_t) { ui_fmt(got, sizeof got, "+%d %s", pick_n, items[pick_id].name); nm = got; }
        ui_text(fb, VX + (LK_VIEW_W - ui_text_w(nm, 2)) / 2, HUD_TOP + 2, nm, RGB565(255, 255, 255), 2);
    }

    { rect_t gr = guide_rect(); if (!rect_empty(gr) && ui_visible(gr.x, gr.y, gr.w, gr.h)) guide_hud(fb); }   /* the guide's marker, in the world */
#ifdef LK_DEV
    if (dev_sig()) { rect_t dr = dev_rect(); if (ui_visible(dr.x, dr.y, dr.w, dr.h)) dev_hud(fb); }   /* the developer readout (dev.c) */
#endif

    /* top band: toasts */
    if (T.t && ui_visible(VX, VY, LK_VIEW_W, TOAST_H)) {
        int w = ui_text_w(T.a, 2), w2 = ui_text_w(T.b, 2);
        if (w2 > w) w = w2;
        int x = VX + (LK_VIEW_W - w) / 2 - 6, y = VY + 2 + toast_dy();
        ui_fill(fb, x, y, w + 12, TOAST_H - 4, RGB565(30, 30, 50));
        ui_fill(fb, x, y + TOAST_H - 6, w + 12, 2, RGB565(240, 200, 60));
        ui_text(fb, x + 6, y + 3, T.a, RGB565(255, 230, 120), 2);
        ui_text(fb, x + 6, y + 19, T.b, RGB565(230, 230, 230), 2);
    }

}

/* Every pixel of r at brightness k / 32 (a panel's entrance). */
void ui_dim(uint16_t *fb, rect_t r, int k)
{
    for (int y = r.y; y < r.y + r.h; y++) {
        uint16_t *row = fb + y * SCREEN_W;
        for (int x = r.x; x < r.x + r.w; x++) row[x] = scale565(row[x], k);
    }
}

size_t ui_ram(void) { return sizeof font + sizeof T + sizeof TQ + sizeof clips + sizeof gain_t + sizeof bag_slot + sizeof bag_age + sizeof pick_id + sizeof pick_n + sizeof pick_t; }
