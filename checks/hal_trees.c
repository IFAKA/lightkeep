/*
 * hal_trees.c - a wild tree's shape from the world (world.c tree_plan, tree_col), as a real tree's: its neighbours,
 * its water, the cold, the wind, light and age. Over the grown trees of a band of land from an equator to a pole
 * (thousands), each tree's blocks read from tree_col on flat ground:
 *
 *   alone     an open-grown broadleaf's crown wider than a wood's, 1.3 times or more (an open tree's crown about 25
 *             times its trunk across, a wood's about 18: 1.4), and longer: its crown 55-95% of its height, a wood's
 *             30-55% (the lower half of a wood's trunk bare: live crown ratios under 40% in closed stands, 60-90% in
 *             the open)
 *   limbs     an open broadleaf forks into limbs under its crown (branch wood off the trunk, on 9 in 10), a wood's
 *             keeps one stem (none); every limb a pole thinner than the block and thinning outward, the trunk's foot
 *             whole (Leonardo: a limb narrower than the stem it leaves)
 *   cones     a conifer's widest layer in its crown's lower third (excurrent, 9 in 10 or more); a broadleaf's above it
 *             (decurrent, 8 in 10 or more); a cold spire no wider than 3
 *   water     taller with more water (the rank correlation of a broadleaf's height with its moisture 0.5 or more;
 *             real: height follows the water balance, about 19 m + 0.077 m a mm)
 *   line      at the tree line (within 0.4 C) a low mat (krummholz: 3 high at most, every one); 0.4-1.2 C over it
 *             shorter than 1.8 C or more over on the mean (the cold's woods span 3 C of the year's mean here)
 *   wind      a flag tree's leaves downwind of its trunk, 85% or more; a sheltered tree's 35-65%; flag trees a
 *             quarter shorter than the rest alone on the mean (0.6-0.9 of)
 *   gaps      a tree with two more standing neighbours on one side than the other (read from the cells themselves,
 *             not the tree's own reading) leans its crown away from them, into the gap: 8 in 10 or more (real: about 9 in 10 at a gap's edge)
 *   giants    a 2x2 trunk on 2-15% of the grown broadleaves, only a plain or wet wood's; a wet giant's foot finned
 *   whole     no limb apart from its trunk and a leaf in 500 at most apart from its tree (joined through wood and
 *             leaves touching, as the eye joins them); and in the game the land's columns hold every block of a tree's wood (none cut off at the reach)
 *             and tree_at finds the tree from each of its wood's columns
 *   variety   outlines: distinct (height, width, crown's base) sets 40 or more (134 now; not measured on the old shapes)
 *
 * usage: build/trees [dir]   (with a dir: sheet.ppm, every kind of tree side on, and views in the game; exit 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define R TREE_REACH
#define S (2 * R + 1)
typedef struct { uint8_t b[S][S][WH], r[S][S][WH]; } vox_t;   /* [dx][dz][y] block ids, a log's branch radius (0: whole) */

static bool is_wood(int b) { return b == LOG || b == LOG_X || b == LOG_Z; }

static void build(const tree_t *t, vox_t *v)            /* the tree alone on flat ground */
{
    for (int i = 0; i < S; i++)
        for (int k = 0; k < S; k++) {
            uint8_t c[WH] = {0};
            for (int y = 0; y <= t->g; y++) c[y] = STONE;
            tree_col(t, t->tx + i - R, t->tz + k - R, c);
            for (int y = 0; y < WH; y++) { v->b[i][k][y] = (uint8_t)(y <= t->g ? AIR : cell_id(c[y])); v->r[i][k][y] = (uint8_t)(y <= t->g ? 0 : branch_r(c[y])); }
        }
}

typedef struct {
    int h, w, base, leaves, lee, wind, branch, fat, widest3, floating, loose, cx2, cz2;   /* cx2, cz2: the leaves' centre, twice, from the trunk */
} shape_t;

static shape_t measure(const tree_t *t, const vox_t *v)
{
    shape_t s = {0};
    int top = 0, lo = WH, x0 = S, x1 = -1, z0 = S, z1 = -1, wl = 0, wy = 0, sx = 0, sz = 0;
    for (int y = t->g + 1; y < WH; y++) {
        int n = 0, lx0 = S, lx1 = -1, lz0 = S, lz1 = -1;
        for (int i = 0; i < S; i++)
            for (int k = 0; k < S; k++) {
                int b = v->b[i][k][y];
                if (b == AIR) continue;
                top = y;
                bool limb = b == LOG && v->b[i][k][t->g + 1] != LOG;   /* wood off the trunk's columns */
                if (b == LOG_X || b == LOG_Z || limb) s.branch++;
                s.fat += limb && (v->r[i][k][y] == 0 || v->r[i][k][y] > 5);
                if (b != LEAVES) continue;
                n++; s.leaves++; sx += i - R; sz += k - R;
                if (y < lo) lo = y;
                if (i < x0) x0 = i; if (i > x1) x1 = i; if (k < z0) z0 = k; if (k > z1) z1 = k;
                if (i < lx0) lx0 = i; if (i > lx1) lx1 = i; if (k < lz0) lz0 = k; if (k > lz1) lz1 = k;
                int e = (i - R) * t->wind;
                s.lee += e > 0; s.wind += e < 0;
            }
        if (n > wl) { wl = n; wy = y; }                      /* the widest: the most leaf (the lowest of equals) */
    }
    s.h = top - t->g;
    s.w = x1 >= 0 ? (x1 - x0 > z1 - z0 ? x1 - x0 : z1 - z0) + 1 : 0;
    s.base = lo < WH ? lo - t->g : 0;
    s.widest3 = s.leaves && (wy - lo) * 3 < (top - lo + 1);      /* the widest layer in the crown's lower third */
    if (s.leaves) { s.cx2 = sx * 2 / s.leaves; s.cz2 = sz * 2 / s.leaves; }
    /* joined: flood from the trunk's foot through wood and leaves (faces) */
    static uint8_t seen[S][S][WH];
    static int16_t q[S * S * WH][3];
    memset(seen, 0, sizeof seen);
    int qh = 0, qt = 0;
    for (int i = 0; i < S; i++) for (int k = 0; k < S; k++)
        if (v->b[i][k][t->g + 1] == LOG) { seen[i][k][t->g + 1] = 1; q[qt][0] = (int16_t)i; q[qt][1] = (int16_t)k; q[qt][2] = (int16_t)(t->g + 1); qt++; }
    while (qh < qt) {
        int i = q[qh][0], k = q[qh][1], y = q[qh][2]; qh++;
        for (int d = 0; d < 27; d++) {                       /* (touching: a face, an edge or a corner, as the eye joins them) */
            int a = i + d % 3 - 1, b = k + d / 3 % 3 - 1, c = y + d / 9 - 1;
            if (a < 0 || a >= S || b < 0 || b >= S || c <= t->g || c >= WH || seen[a][b][c] || v->b[a][b][c] == AIR) continue;
            seen[a][b][c] = 1; q[qt][0] = (int16_t)a; q[qt][1] = (int16_t)b; q[qt][2] = (int16_t)c; qt++;
        }
    }
    for (int i = 0; i < S; i++) for (int k = 0; k < S; k++) for (int y = t->g + 1; y < WH; y++) {
        int b = v->b[i][k][y];
        if (b == LEAVES && !seen[i][k][y]) s.floating++;
        if (is_wood(b) && !seen[i][k][y]) s.loose++;
    }
    return s;
}

/* rank correlation */
static double spearman(const double *a, const double *b, int n)
{
    double *ra = malloc(sizeof(double) * (size_t)n), *rb = malloc(sizeof(double) * (size_t)n);
    for (int p = 0; p < 2; p++) {
        const double *x = p ? b : a; double *r = p ? rb : ra;
        for (int i = 0; i < n; i++) {
            int lt = 0, eq = 0;
            for (int j = 0; j < n; j++) { lt += x[j] < x[i]; eq += x[j] == x[i]; }
            r[i] = lt + (eq - 1) / 2.0;
        }
    }
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;
    for (int i = 0; i < n; i++) { ma += ra[i]; mb += rb[i]; }
    ma /= n; mb /= n;
    for (int i = 0; i < n; i++) { sab += (ra[i] - ma) * (rb[i] - mb); saa += (ra[i] - ma) * (ra[i] - ma); sbb += (rb[i] - mb) * (rb[i] - mb); }
    free(ra); free(rb);
    return saa > 0 && sbb > 0 ? sab / sqrt(saa * sbb) : 0;
}

/* ---------- the sheet: kinds of tree side on ---------- */
#define SH_N  10                                          /* trees a row */
#define SH_R  8                                           /* rows: open, edge, wood broadleaf; conifer; spire; dry; krummholz and flags; giants */
#define CELLP 3                                           /* pixels a block */
#define SH_W  (SH_N * (S + 1) * CELLP)
#define SH_H  (SH_R * 16 * CELLP)
static uint8_t sheet[SH_H][SH_W][3];
static int sh_n[SH_R];
static void sheet_put(int row, const tree_t *t, const vox_t *v)
{
    if (row < 0 || sh_n[row] >= SH_N) return;
    int col = sh_n[row]++, ox = col * (S + 1) * CELLP, oy = row * 16 * CELLP;
    for (int i = 0; i < S; i++)
        for (int yy = 0; yy < 16; yy++) {
            int y = t->g + 15 - yy, b = AIR;
            if (y <= t->g) b = y == t->g ? DIRT : AIR;
            else for (int k = S - 1; k >= 0; k--) if (v->b[i][k][y] != AIR) { b = v->b[i][k][y]; if (k >= R) break; }   /* the nearest from the front */
            uint8_t rgb[3] = {235, 238, 244};
            if (b == LEAVES) { rgb[0] = 60; rgb[1] = 140; rgb[2] = 60; }
            else if (b == LOG) { rgb[0] = 110; rgb[1] = 72; rgb[2] = 40; }
            else if (b == LOG_X || b == LOG_Z) { rgb[0] = 160; rgb[1] = 100; rgb[2] = 50; }
            if (b == LOG && y > t->g) { int k = R; while (k < S - 1 && v->b[i][k][y] == AIR) k++; if (v->r[i][k][y]) { rgb[0] = 170; rgb[1] = 120; rgb[2] = 80; } }   /* a thin pole: lighter */
            else if (b == DIRT) { rgb[0] = 90; rgb[1] = 70; rgb[2] = 50; }
            for (int a = 0; a < CELLP; a++) for (int c = 0; c < CELLP; c++) memcpy(sheet[oy + yy * CELLP + a][ox + i * CELLP + c], rgb, 3);
        }
}
static void sheet_write(void)
{
    if (!dir) return;
    mkdir(dir, 0755);
    char p[256];
    snprintf(p, sizeof p, "%s/sheet.ppm", dir);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SH_W, SH_H);
    fwrite(sheet, 1, sizeof sheet, f);
    fclose(f);
}

static void shot(const char *name)
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    toast_clear(); game_render_full(lcd);
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t q = lcd[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static int cell6(int v) { return v >= 0 ? v / 6 : -((5 - v) / 6); }
static bool standing(int cx, int cz) { int tx, tz, st; return tree_of_cell(cx, cz, &tx, &tz, &st) && st >= TS_YOUNG && st <= TS_OLD; }   /* a living crown */

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear();

    static vox_t v;
    /* sums by kind */
    double ow = 0, fw = 0, ocr = 0, fcr = 0; int on = 0, fn = 0, olimb = 0, flimb = 0;
    int con_n = 0, con_w3 = 0, br_n = 0, br_up = 0, spire_n = 0, spire_wide = 0;
    int kr_n = 0, kr_tall = 0; double l13 = 0, l40 = 0; int n13 = 0, n40 = 0;
    long fl_lee = 0, fl_all = 0, sh_lee = 0, sh_all = 0; double flh = 0, oph = 0; int fln = 0, opn = 0;
    int gap_n = 0, gap_in = 0, giants = 0, giant_bad = 0, giant_fin = 0, wet_giants = 0, grown_broad = 0;
    long leaves = 0, floating = 0, wood_loose = 0, limb_cells = 0, limb_fat = 0; int foot_thin = 0;
    static uint8_t outline[16][S + 1][16];
    int outlines = 0, trees = 0, forms[4] = {0}, habits[4] = {0}, stags = 0;
    static double wm[20000], wh[20000]; int nwm = 0;
    tree_t ex[8]; bool have[8] = {0};                      /* examples for the views: open broad, wood broad, conifer, spire, dry, krummholz, flag, giant */

    for (int cz = 0; cz < 4096 / 6; cz += 1)
        for (int cx = 0; cx < 60; cx++) {
            tree_t t;
            if (!tree_plan(cx, cz, &t) || (t.st != TS_GROWN && t.st != TS_OLD)) continue;
            build(&t, &v);
            shape_t s = measure(&t, &v);
            trees++; forms[t.form]++; habits[t.habit]++; stags += (t.flags & TR_STAG) != 0;
            leaves += s.leaves; floating += s.floating; wood_loose += s.loose; limb_cells += s.branch; limb_fat += s.fat;
            foot_thin += v.r[R][R][t.g + 1] != 0;
            int hk = s.h < 15 ? s.h : 15, wk = s.w <= S ? s.w : S, bk = s.base < 15 ? s.base : 15;
            if (!outline[hk][wk][bk]) { outline[hk][wk][bk] = 1; outlines++; }
            bool broad = t.form == TF_PLAIN || t.form == TF_WET, flag = t.flags & TR_FLAG;
            double cr = s.h ? (double)(s.h - s.base + 1) / s.h : 0;   /* the crown's share of the height */
            if (broad && !flag && t.habit == TH_OPEN && !(t.flags & TR_GIANT)) { on++; ow += s.w; ocr += cr; olimb += s.branch > 0; }
            if (broad && !flag && t.habit == TH_FOREST) { fn++; fw += s.w; fcr += cr; flimb += s.branch > 0; }
            if (t.form == TF_COLD && t.habit != TH_KRUMM) { con_n++; con_w3 += s.widest3; }
            if (broad && t.habit != TH_KRUMM && !(t.flags & TR_STAG)) { br_n++; br_up += !s.widest3; }
            if (t.flags & TR_SPIRE) { spire_n++; spire_wide += s.w > 3; }
            tree_site_t site = tree_site(t.tx, t.tz);
            if (t.habit == TH_KRUMM) { kr_n++; kr_tall += s.h > 3; }
            else if (t.form == TF_COLD && !flag) {
                if (site.w >= 4 && site.w < 12) { l13 += s.h; n13++; }
                else if (site.w >= 18) { l40 += s.h; n40++; }
            }
            if (broad && !flag && t.habit != TH_KRUMM && nwm < 20000) { wm[nwm] = site.m; wh[nwm] = s.h; nwm++; }
            if (flag && t.habit != TH_KRUMM) { fl_lee += s.lee; fl_all += s.lee + s.wind; flh += s.h; fln++; }
            else if (!flag && !(t.flags & TR_LEAN) && t.habit != TH_KRUMM) { sh_lee += s.lee; sh_all += s.lee + s.wind; }
            if (!flag && t.habit == TH_OPEN && t.form != TF_DRY) { oph += s.h; opn++; }
            /* gaps, from the cells themselves: two more standing neighbours on one side than the other */
            if (!flag && t.habit != TH_KRUMM) {
                int ccx = cell6(t.tx), ccz = cell6(t.tz), side[4] = {0};
                for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
                    if ((!i && !j) || !standing(ccx + i, ccz + j)) continue;
                    if (i) side[i > 0]++;
                    if (j) side[2 + (j > 0)]++;
                }
                for (int a = 0; a < 2; a++) {
                    int d = side[2 * a] - side[2 * a + 1], c2 = a ? s.cz2 : s.cx2;
                    if (d > -2 && d < 2) continue;
                    gap_n++; gap_in += c2 * d > 0;
                }
            }
            if (broad) grown_broad++;
            if (t.flags & TR_GIANT) {
                giants++;
                giant_bad += !broad || v.b[R + 1][R + 1][t.g + 1] != LOG || v.b[R + 1][R][t.g + 1] != LOG || v.b[R][R + 1][t.g + 1] != LOG;
                if (t.form == TF_WET) { wet_giants++; giant_fin += v.b[R - 1][R][t.g + 1] == LOG_X; }
            }
            /* the sheet and the examples */
            int row = t.habit == TH_KRUMM || flag ? 6 : t.flags & TR_GIANT ? 7 : t.form == TF_DRY ? 5 : t.flags & TR_SPIRE ? 4
                    : t.form == TF_COLD ? 3 : t.habit == TH_OPEN ? 0 : t.habit == TH_EDGE ? 1 : 2;
            if ((cx + cz) % 3 == 0) sheet_put(row, &t, &v);
            int e = t.flags & TR_GIANT ? 7 : t.habit == TH_KRUMM ? 5 : flag ? 6 : t.form == TF_DRY ? 4 : t.flags & TR_SPIRE ? 3
                  : t.form == TF_COLD ? 2 : broad && t.habit == TH_OPEN ? 0 : broad && t.habit == TH_FOREST ? 1 : -1;
            if (e >= 0 && !have[e] && t.st == TS_GROWN) { ex[e] = t; have[e] = true; }
        }
    sheet_write();

    printf("trees: %d grown (plain %d, dry %d, cold %d, wet %d; alone %d, edge %d, wood %d, tree line %d; stag-headed %d), %d outlines\n",
           trees, forms[0], forms[1], forms[2], forms[3], habits[0], habits[1], habits[2], habits[3], stags, outlines);
    double mow = on ? ow / on : 0, mfw = fn ? fw / fn : 0, mocr = on ? ocr / on : 0, mfcr = fn ? fcr / fn : 0;
    printf("alone: %d broadleaves, %.2f wide, crown %.0f%% of the height, %d with limbs; a wood's: %d, %.2f wide, crown %.0f%%, %d with limbs\n",
           on, mow, mocr * 100, olimb, fn, mfw, mfcr * 100, flimb);
    CHECK(on >= 50 && fn >= 50 && mow >= 1.3 * mfw, "alone a crown 1.3 times a wood's or wider (%.2f against %.2f)", mow, mfw);
    CHECK(mocr >= 0.55 && mocr <= 0.95 && mfcr >= 0.30 && mfcr <= 0.55, "crown ratio: alone 55-95%%, in a wood 30-55%% (%.0f%%, %.0f%%)", mocr * 100, mfcr * 100);
    CHECK(olimb * 10 >= on * 9 && flimb == 0, "limbs: an open broadleaf forks (%d of %d), a wood's one stem (%d of %d)", olimb, on, flimb, fn);
    printf("thin: %ld limb blocks, %ld of them whole or wider than 10/16; %d grown trunks thin at the foot\n", limb_cells, limb_fat, foot_thin);
    CHECK(limb_cells > 0 && limb_fat == 0 && foot_thin == 0, "a limb a pole thinner than the block, a grown trunk's foot whole (%ld fat of %ld, %d thin feet)", limb_fat, limb_cells, foot_thin);
    printf("cones: %d of %d conifers widest in their lower third; broadleaves above it %d of %d; spires wider than 3: %d of %d\n", con_w3, con_n, br_up, br_n, spire_wide, spire_n);
    CHECK(con_n >= 50 && con_w3 * 10 >= con_n * 9, "a conifer's widest layer low (%d of %d)", con_w3, con_n);
    CHECK(br_n >= 50 && br_up * 10 >= br_n * 8, "a broadleaf's widest layer above its lower third (%d of %d)", br_up, br_n);
    CHECK(spire_n >= 20 && spire_wide == 0, "a cold spire 3 wide at most (%d of %d wider)", spire_wide, spire_n);
    double rho = spearman(wm, wh, nwm);
    printf("water: height against moisture over %d broadleaves, rank correlation %.2f\n", nwm, rho);
    CHECK(nwm >= 100 && rho >= 0.5, "taller with more water (rank correlation %.2f)", rho);
    printf("tree line: %d krummholz, %d taller than 3; conifers 1-3 C over the line %.2f high (%d), 4 C or more %.2f (%d)\n",
           kr_n, kr_tall, n13 ? l13 / n13 : 0, n13, n40 ? l40 / n40 : 0, n40);
    CHECK(kr_n >= 10 && kr_tall == 0, "krummholz at the tree line, low (%d, %d taller than 3)", kr_n, kr_tall);
    CHECK(n13 >= 10 && n40 >= 10 && l13 / n13 < l40 / n40, "shorter toward the tree line (%.2f against %.2f)", n13 ? l13 / n13 : 0, n40 ? l40 / n40 : 0);
    double fr = fl_all ? (double)fl_lee / fl_all : 0, sr = sh_all ? (double)sh_lee / sh_all : 0, hr = fln && opn ? (flh / fln) / (oph / opn) : 0;
    printf("wind: %d flag trees, %.0f%% of their side leaves downwind, %.2f of the height of the rest alone; sheltered %.0f%%\n", fln, fr * 100, hr, sr * 100);
    CHECK(fln >= 30 && fr >= 0.85, "a flag tree's leaves downwind (%.0f%% of %d trees)", fr * 100, fln);
    CHECK(sr >= 0.35 && sr <= 0.65, "a sheltered tree's leaves round it (%.0f%% downwind)", sr * 100);
    CHECK(hr >= 0.6 && hr <= 0.9, "a flag tree a quarter shorter (%.2f of the height)", hr);
    printf("gaps: %d trees beside a gap, %d lean into it\n", gap_n, gap_in);
    CHECK(gap_n >= 100 && gap_in * 10 >= gap_n * 8, "into a gap (%d of %d)", gap_in, gap_n);
    printf("giants: %d of %d grown broadleaves (%d wet, %d finned), %d not on a 2x2 broadleaf trunk\n", giants, grown_broad, wet_giants, giant_fin, giant_bad);
    CHECK(giants * 50 >= grown_broad && giants * 100 <= grown_broad * 15 && giant_bad == 0, "giants 2-15%% of the broadleaves, each on 2x2 (%d of %d, %d bad)", giants, grown_broad, giant_bad);
    CHECK(wet_giants > 0 && giant_fin == wet_giants, "a wet giant's foot finned (%d of %d)", giant_fin, wet_giants);
    printf("whole: %ld leaves, %ld apart from their tree, %ld wood apart\n", leaves, floating, wood_loose);
    CHECK(floating * 500 <= leaves && wood_loose == 0, "no wood apart from its tree, 1 leaf in 500 at most (%ld, %ld)", floating, wood_loose);
    CHECK(outlines >= 40, "outlines: %d (height, width, crown's base) sets", outlines);

    /* ---------- in the game: the land holds each tree whole, tree_at finds it ---------- */
    int ox = ffloor(P.x) - 90, oz = ffloor(P.z) - 90, seen = 0, missing = 0, found = 0, wcols = 0;
    for (int cz = cell6(oz); cz <= cell6(oz + 180); cz++)
        for (int cx = cell6(ox); cx <= cell6(ox + 180); cx++) {
            tree_t t;
            if (!tree_plan(cx, cz, &t) || t.st < TS_YOUNG || t.st > TS_SNAG) continue;
            build(&t, &v);
            seen++;
            for (int i = 0; i < S; i++)
                for (int k = 0; k < S; k++) {
                    uint8_t c[WH];
                    gen_column(t.tx + i - R, t.tz + k - R, c);
                    bool w = false;
                    for (int y = t.g + 1; y < WH; y++)
                        if (is_wood(v.b[i][k][y])) { w = true; if (!is_wood(cell_id(c[y])) && cell_id(c[y]) == AIR) missing++; }
                    if (w) { tree_t u; wcols++; found += tree_at(t.tx + i - R, t.tz + k - R, &u) >= 0; }
                }
        }
    printf("in the game: %d trees round the start, %d of their wood blocks missing from the land; tree_at found %d of %d wood columns\n", seen, missing, found, wcols);
    CHECK(seen >= 50 && missing == 0, "the land holds every tree's wood (%d missing)", missing);
    CHECK(found == wcols, "tree_at finds each wood column's tree (%d of %d)", found, wcols);

    /* ---------- views ---------- */
    if (dir) {
        static const char *nm[8] = {"open", "wood", "conifer", "spire", "dry", "krummholz", "flag", "giant"};
        for (int e = 0; e < 8; e++) {
            if (!have[e]) continue;
            P.x = (float)ex[e].tx + 0.5f; P.z = (float)ex[e].tz + 11.5f; P.y = (float)ex[e].g + 3;
            world_load(P.x, P.z);
            int gy = colh_at(ffloor(P.x), ffloor(P.z));
            for (int i = 0; i < 120; i++) { input_t in = {0}; P.x = (float)ex[e].tx + 0.5f; P.z = (float)ex[e].tz + 11.5f; P.y = (float)(gy + 1); P.yaw = -1.5708f; P.pitch = 0.25f; P.hp = 20; P.food = 20; P.vx = P.vy = P.vz = 0; runner_sim(in); }   /* (4 s: a region's sign gone) */
            P.y = (float)(gy > ex[e].g ? gy : ex[e].g) + 1; P.pitch = 0.2f;   /* standing over the ground between, eye near the crown */
            shot(nm[e]);
            if (e == 0 || e == 7) {                          /* near, eye at the fork: the limbs */
                char n[24]; snprintf(n, sizeof n, "%s-near", nm[e]);
                float d = e == 7 ? 7.5f : 5.5f;                /* side on to a limb: from +z if one goes along x, else from +x */
                if (ex[e].limbs & 3) { P.x = (float)ex[e].tx + 0.5f; P.z = (float)ex[e].tz + d; P.yaw = -1.5708f; }
                else { P.x = (float)ex[e].tx + d; P.z = (float)ex[e].tz + 0.5f; P.yaw = 3.14159f; }
                P.y = (float)ex[e].fork - 1; P.pitch = 0.2f;
                shot(n);
                {   /* a limb's end in its leaves, from the open air beside it (as the player saw a pole stop under leaves) */
                    static const int dx4[4] = {1, -1, 0, 0}, dz4[4] = {0, 0, 1, -1};
                    bool done = false;
                    for (int y = WH - 2; y > ex[e].g && !done; y--)
                        for (int i = -R; i <= R && !done; i++) for (int k = -R; k <= R && !done; k++) {
                            int x = ex[e].tx + i, z = ex[e].tz + k;
                            if ((i == 0 && k == 0) || get(x, y, z) != LOG || get(x, y + 1, z) != LEAVES) continue;
                            for (int d = 0; d < 4 && !done; d++)
                                if (get(x + dx4[d], y, z + dz4[d]) == AIR && get(x + 2 * dx4[d], y, z + 2 * dz4[d]) == AIR && get(x + 2 * dx4[d], y + 1, z + 2 * dz4[d]) == AIR) {
                                    P.x = (float)x + 0.5f + 1.6f * dx4[d]; P.z = (float)z + 0.5f + 1.6f * dz4[d]; P.y = (float)y - 1.3f;
                                    P.yaw = atan2f((float)-dz4[d], (float)-dx4[d]); P.pitch = 0.15f;
                                    snprintf(n, sizeof n, "%s-tip", nm[e]);
                                    shot(n);
                                    done = true;
                                }
                        }
                }
                for (int i = -R; i <= R; i++) for (int k = -R; k <= R; k++) for (int y = ex[e].g + 1; y < WH; y++)   /* bare: its wood alone */
                    if (get(ex[e].tx + i, y, ex[e].tz + k) == LEAVES) set_block(ex[e].tx + i, y, ex[e].tz + k, AIR);
                snprintf(n, sizeof n, "%s-bare", nm[e]);
                shot(n);
            }
        }
    }
    printf("trees: %d checks, %d failed  (%s)\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
