/*
 * hal_floor.c - the land's plants and fungi from its cells (climate.c cover_column, eco.c), in the game itself.
 *
 *   rot      under the crowns, mushrooms on the share of the ground the model says (fungi_fruit / 128, within a
 *            third, over 4 worlds' windows): a cell of thick fungus has them, a cell of thin fungus none, and never
 *            in the open
 *   autumn   three times summer's; after rain twice; in a dry spell none (fungi fruit in wet, cool weather)
 *   kinds    a wood's mushrooms are mostly its own kind (red under the cold's conifers, yellow in a wet wood, brown
 *            in the rest), about a quarter white
 *   grazed   a cell grazed to half its plants: its open ground a fifth to a third bare (under a tenth as it is),
 *            flowers at most 0.6 times; left to twice its plants, flowers 1.5 times or more (a column of open ground)
 *   scrub    thorn islands on the open ground: 2-8% grazed to half the plants, 8-22% as it is, 35% or more at twice;
 *            grazed, the young trees come up inside the scrub (Olff et al. 1999); a thicket beside you on the trail
 *   drawn    a flower on a column marked dead is drawn as its mushroom (brown cap, no blue petals), and as a
 *            flower without the mark
 *   picked   a mushroom picked is food, a red one (fly agaric) nothing; a flower picked is the flower
 *
 * usage: build/floor [dir]   (with a dir: mushroom.ppm, flower.ppm, picked.ppm, wood.ppm; exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
static const char *dir;
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void shot(const char *name)
{
    if (!dir) return;
    mkdir(dir, 0755);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int j = 0; j < SCREEN_W * SCREEN_H; j++) {
        uint16_t q = lcd[j];
        unsigned char rgb[3] = {(unsigned char)((q >> 11) * 255 / 31), (unsigned char)((q >> 5 & 63) * 255 / 63), (unsigned char)((q & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void press(void) { input_t in = {0}; P.hp = 20; P.food = 20; runner_sim(in); }
static bool flower(int b) { return b >= FLOWER_R && b <= FLOWER_W; }
static void poke_all(int dp, int rot)                       /* the 3x3 live cells round the player */
{
    int cx = ffloor(P.x) >> 5, cz = ffloor(P.z) >> 5;
    for (int i = -1; i <= 1; i++) for (int j = -1; j < 2; j++) eco_poke((cx + i) * ECO_C + 16, (cz + j) * ECO_C + 16, dp, rot);
}
static int day_of(int season)                               /* a day of the first year in the middle of that season */
{
    for (int d = 1; d < 400; d++) { M.day = (uint16_t)d; if (season_now() == season && (int)world_year() % SEASON_D == SEASON_D / 2) return d; }
    return 1;
}
static void set_day(int d) { M.day = (uint16_t)d; M.tod = LK_DAY_LEN / 2; eco_clear(); press(); }

/* the window's columns as generated now: shaded ground, mushrooms on it (and their kinds), open ground, bare, flowers */
typedef struct { long shaded, mush, open, bare, flowers, in_open, want, scrub, sap_in, sap_out; long kind[4][4]; } floor_t;   /* scrub: bush columns; sap_in, sap_out: young trees in scrub, in the open */
static void survey(floor_t *t)
{
    static uint8_t col[WH];
    for (int x = ox; x < ox + WIN; x++) for (int z = oz; z < oz + WIN; z++) {
        if (edit_find(x, colh_at(x, z) - 1, z)) continue;
        gen_column(x, z, col);
        int y = WH - 1, leaves = 0;
        for (; y > 0; y--) {
            int b = cell_id(col[y]);
            if (b == LEAVES) { leaves++; continue; }
            if (b == AIR || flower(b) || b == SAPLING) continue;
            break;
        }
        int b = cell_id(col[y]), up = cell_id(col[y + 1]);
        if (b != GRASS && b != DIRT) continue;
        int sc = up == LEAVES || up == SAPLING ? scrub_at(x, z, eco_plants(x, z)) : 0;
        if (sc == 1 || sc == 2) { t->scrub++; continue; }
        if (up == SAPLING) { if (sc == 3) t->sap_in++; else t->sap_out++; }
        bool m = flower(up) && (gen_look & LOOK_DEAD);
        if (leaves) {
            bool wood = false;
            for (int k = y + 2; k < y + 12 && k < WH; k++) { int c = cell_id(col[k]); wood |= c != AIR && c != LEAVES; }
            if (wood) continue;
            t->shaded++; t->mush += m; t->want += fungi_fruit(x, z);
            if (m) t->kind[tree_form(x, z)][up - FLOWER_R]++;
        } else {
            t->open++; t->in_open += m; t->bare += b == DIRT; t->flowers += flower(up) && !m;
        }
    }
}

static const uint32_t seeds[4] = {4242, 7, 1234, 99};
static void worlds(int season, int soil, int dp, int rot, floor_t *t)
{
    memset(t, 0, sizeof *t);
    for (int s = 0; s < 4; s++) {
        chosen_seed = seeds[s];
        start_world(1, MODE_SURVIVAL);
        toast_clear();
        soil_hold = soil;
        set_day(day_of(season));
        poke_all(dp, rot);
        survey(t);
    }
}

static int pixels(bool blue)                               /* the screen's middle: blue petals, or a brown cap (by hue: light shades it) */
{
    int n = 0;
    for (int y = 60; y < 200; y++) for (int x = 100; x < 220; x++) {
        uint16_t q = lcd[y * SCREEN_W + x];
        int r = (q >> 11) * 255 / 31, g = (q >> 5 & 63) * 255 / 63, b = (q & 31) * 255 / 31;
        n += blue ? b > r + 40 && b > g + 20 : r > g + 25 && g > b + 15;
    }
    return n;
}
static int floor_mush(int x, int z)                        /* a mushroom anywhere in the column (under a crown the top is leaves) */
{
    for (int y = 1; y < WH; y++) if (is_mushroom(get(x, y, z), x, z)) return y;
    return 0;
}
static int ground(int x, int z)                            /* the first air over soil or stone (not over a crown) */
{
    for (int y = WH - 2; y > 1; y--) { int m = bmat[get(x, y - 1, z)]; if (m >= MAT_SOIL && m <= MAT_STONE) return y; }
    return 1;
}
static void mark(int x, int z, bool dead)                   /* a column's look marked dead (a mushroom) or not */
{
    int c = col_of(x, z), s = (c & 1) << 2;
    clook[c >> 1] = (uint8_t)((clook[c >> 1] & ~(LOOK_DEAD << s)) | (dead ? LOOK_DEAD << s : 0));
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's old start: the plain one, with no tree asked (PLAN 19.8 step 9) */
    dir = argc > 1 ? argv[1] : NULL;
    runner_init();

    /* ---------- rot ---------- */
    floor_t thick, thin, autumn, wet, dry;
    worlds(SUMMER, 0, INT16_MIN, 152, &thick);
    worlds(SUMMER, 0, INT16_MIN, 110, &thin);
    double m = (double)thick.want / 128, share = 1000.0 * thick.mush / (thick.shaded ? thick.shaded : 1);
    printf("rot: summer, under crowns %ld, mushrooms %ld (%.1f per 1000; the model %.0f), thin fungus %ld of %ld; in the open %ld of %ld\n",
           thick.shaded, thick.mush, share, m, thin.mush, thin.shaded, thick.in_open + thin.in_open, thick.open + thin.open);
    CHECK(thick.shaded > 500 && thick.mush >= m * 0.67 && thick.mush <= m * 1.33 && thick.mush > 0, "thick fungus: mushrooms as the model (%ld of %.0f)", thick.mush, m);
    CHECK(thin.mush == 0, "thin fungus: none (%ld)", thin.mush);
    CHECK(thick.in_open + thin.in_open == 0, "none in the open (%ld)", thick.in_open + thin.in_open);

    /* ---------- autumn, rain, dry ---------- */
    worlds(AUTUMN, 0, INT16_MIN, 152, &autumn);
    worlds(SUMMER, 15, INT16_MIN, 152, &wet);
    worlds(SUMMER, -15, INT16_MIN, 152, &dry);
    double ra = (double)autumn.mush * thick.shaded / ((double)thick.mush * autumn.shaded + 1e-9), rw = (double)wet.mush * thick.shaded / ((double)thick.mush * wet.shaded + 1e-9);
    printf("weather: autumn %ld of %ld (%.1fx summer), after rain %ld of %ld (%.1fx), dry spell %ld of %ld\n",
           autumn.mush, autumn.shaded, ra, wet.mush, wet.shaded, rw, dry.mush, dry.shaded);
    CHECK(ra >= 2.0 && ra <= 4.0, "autumn: three times summer's (%.2f)", ra);
    CHECK(rw >= 1.4 && rw <= 2.6, "after rain: twice (%.2f)", rw);
    CHECK(dry.mush == 0, "a dry spell: none (%ld)", dry.mush);

    /* ---------- kinds ---------- */
    static const int own[4] = {2, 2, 0, 1};                 /* TF_PLAIN, TF_DRY, TF_COLD, TF_WET: brown, brown, red, yellow */
    long all = 0, mine = 0, white = 0;
    for (int f = 0; f < 4; f++) for (int k = 0; k < 4; k++) { long n = autumn.kind[f][k] + wet.kind[f][k]; all += n; mine += k == own[f] ? n : 0; white += k == 3 ? n : 0; }
    printf("kinds: %ld mushrooms, %ld their wood's own, %ld white\n", all, mine, white);
    CHECK(all >= 50 && mine * 2 >= all && white * 100 >= all * 15 && white * 100 <= all * 35, "mostly the wood's own kind, a quarter white (%ld, %ld of %ld)", mine, white, all);

    /* ---------- grazed ---------- */
    floor_t as_is, grazed, grown;
    worlds(SUMMER, 0, 0, -1, &as_is);
    worlds(SUMMER, 0, -16, -1, &grazed);
    worlds(SUMMER, 0, 16, -1, &grown);
    double b0 = (double)as_is.bare / as_is.open, b1 = (double)grazed.bare / grazed.open;
    double fo = (double)as_is.flowers / (as_is.open + 1e-9);   /* flowers a column of open ground (the scrub takes some of it) */
    double f1 = (double)grazed.flowers / (grazed.open + 1e-9) / (fo + 1e-9), f2 = (double)grown.flowers / (grown.open + 1e-9) / (fo + 1e-9);
    printf("grazed: open ground bare %.1f%% as it is, %.1f%% at half the plants; flowers %ld, %.2fx, at twice %.2fx\n", b0 * 100, b1 * 100, as_is.flowers, f1, f2);
    CHECK(b0 < 0.1 && b1 >= 0.2 && b1 <= 0.34, "half the plants: a fifth to a third bare (%.3f, as it is %.3f)", b1, b0);
    CHECK(as_is.flowers >= 30 && f1 <= 0.6 && f2 >= 1.5, "flowers follow the plants (%.2f, %.2f of %ld)", f1, f2, as_is.flowers);

    /* ---------- scrub (ALIVE.md step 6): grazed, a lawn with thorn islands; left, the scrub spreads ---------- */
    double s0 = (double)as_is.scrub / (as_is.open + as_is.scrub), s1 = (double)grazed.scrub / (grazed.open + grazed.scrub),
           s2 = (double)grown.scrub / (grown.open + grown.scrub);
    printf("scrub: of the open ground %.1f%% at half the plants, %.1f%% as it is, %.1f%% at twice; young trees in scrub %ld, in the open %ld (half the plants: %ld, %ld)\n",
           s1 * 100, s0 * 100, s2 * 100, as_is.sap_in, as_is.sap_out, grazed.sap_in, grazed.sap_out);
    CHECK(s1 >= 0.02 && s1 <= 0.08, "grazed: a lawn with thorn islands, 2-8%% scrub (%.3f)", s1);
    CHECK(s0 >= 0.08 && s0 <= 0.22, "as it is: a mosaic, 8-22%% scrub (%.3f)", s0);
    CHECK(s2 >= 0.35 && s2 >= 3 * s1, "left: the scrub spreads, 35%% or more and 3 times the grazed (%.3f)", s2);
    CHECK(grazed.sap_in > 0 && grazed.sap_in >= 2 * grazed.sap_out, "grazed: young trees come up inside the scrub (%ld in, %ld out)", grazed.sap_in, grazed.sap_out);
    {                                                  /* measured: walking by a thicket is on the trail (TK_LIFE, LF_LAND 11) */
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); toast_clear();
        set_day(day_of(SUMMER)); S.nights = NIGHTS_NONE; mobs_clear();
        world_load(P.x, P.z);
        int sx = 0, sz = 0, found = 0;
        for (int x = ox + 12; x < ox + WIN - 12 && !found; x++) for (int z = oz + 12; z < oz + WIN - 12 && !found; z++) {
            int g = colh_at(x - 1, z);
            if (scrub_at(x, z, eco_plants(x, z)) && scrub_at(x - 1, z, eco_plants(x - 1, z)) == 0 && get(x - 1, g - 1, z) == GRASS && get(x, g, z) == LEAVES) { sx = x - 1; sz = z; found = 1; }
        }
        trail_flush(); trail_hdr_t h0 = {0}; svc_blob_read(TRAIL_BLOB, 0, &h0, sizeof h0);
        P.x = (float)sx + 0.5f; P.z = (float)sz + 0.5f; P.y = (float)colh_at(sx, sz);
        for (int f = 0; f < 2 * TARGET_FPS; f++) { P.x = (float)sx + 0.5f; P.z = (float)sz + 0.5f; press(); }
        trail_flush(); trail_hdr_t h1 = {0}; svc_blob_read(TRAIL_BLOB, 0, &h1, sizeof h1);
        int met = 0;
        for (uint32_t i = h0.next; i < h1.next; i++) {
            trail_ev_t e = {0};
            svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
            met += e.kind == TK_LIFE && e.arg == (LF_LAND | 11 << 3);
        }
        CHECK(found && met == 1, "a thicket beside you is on the trail once (%d, bush at %d %d)", met, sx + 1, sz);
    }
    for (int k = 0; dir && k < 2; k++) {               /* pictures: the scrub as it is (scrub.ppm), and left to twice the plants (scrub_left.ppm) */
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); toast_clear();
        set_day(day_of(SUMMER)); S.nights = NIGHTS_NONE; mobs_clear();
        if (k) poke_all(16, -1);
        world_load(P.x, P.z);
        int bx = 0, bz = 0, best = -1;
        for (int x = ox + 12; x < ox + WIN - 12; x++) for (int z = oz + 12; z < oz + WIN - 12; z++) {
            int g = colh_at(x - 9, z);
            if (scrub_at(x, z, eco_plants(x, z)) != 2 || get(x, colh_at(x, z) - 1, z) != LEAVES || get(x - 9, g - 1, z) != GRASS) continue;
            int n = 0;
            for (int dx = -8; dx <= 8; dx++) for (int dz = -8; dz <= 8; dz++) n += abs(colh_at(x + dx, z + dz) - g) <= 2;
            if (n > best) { best = n; bx = x; bz = z; }
        }
        M.tod = LK_DAY_LEN / 3;
        for (int i = 0; i < 4; i++) press();
        P.x = (float)bx - 8.5f; P.z = (float)bz + 0.5f; P.y = (float)colh_at(bx - 9, bz) + 2.5f; P.yaw = 0; P.pitch = -0.3f;   /* over the grass, looking down at the islands */
        printf("scrub picture %d at %d %d (%d flat)\n", k, bx, bz, best);
        toast_clear(); game_render_full(lcd); shot(k ? "scrub_left" : "scrub");
    }

    /* ---------- drawn, picked ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    toast_clear(); soil_hold = SOIL_FREE;
    S.nights = NIGHTS_NONE; M.tod = LK_DAY_LEN / 4;
    climate_hold(0, 0);
    mobs_clear();
    int px = ffloor(P.x), pz = ffloor(P.z), fy = colh_at(px, pz);
    for (int x = px - 3; x <= px + 4; x++) for (int z = pz - 3; z <= pz + 3; z++) {   /* flat open grass */
        set_block(x, fy - 1, z, GRASS);
        for (int y = fy; y < fy + 6; y++) set_block(x, y, z, AIR);
    }
    P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; P.y = (float)fy; P.vx = P.vy = P.vz = 0;
    int mx = px + 2, mz = pz;
    set_block(mx, fy, mz, FLOWER_B);
    int seen[2][2];
    for (int d = 0; d < 2; d++) {
        mark(mx, mz, d);
        for (int i = 0; i < 4; i++) { P.yaw = 0; P.pitch = -0.45f; P.x = (float)px + 0.5f; P.z = (float)pz + 0.5f; press(); }
        toast_clear(); game_render_full(lcd);
        seen[d][0] = pixels(true); seen[d][1] = pixels(false);
        shot(d ? "mushroom" : "flower");
    }
    printf("drawn: a blue flower %d blue px, %d brown; marked dead %d blue, %d brown\n", seen[0][0], seen[0][1], seen[1][0], seen[1][1]);
    CHECK(seen[0][0] > 20 && seen[1][0] == 0 && seen[1][1] > seen[0][1] + 20, "a flower on a column marked dead is drawn as its mushroom (%d %d, %d %d)", seen[0][0], seen[0][1], seen[1][0], seen[1][1]);

    int got[3];
    static const int pick[3] = {FLOWER_B, FLOWER_R, FLOWER_B};
    for (int k = 0; k < 3; k++) {
        set_block(mx, fy, mz, pick[k]); mark(mx, mz, k < 2);
        memset(P.inv, 0, sizeof P.inv); P.sel = 0;
        for (int i = 0; i < 60 && get(mx, fy, mz) != AIR; i++) {
            float dx = (float)mx + 0.5f - P.x, dz = (float)mz + 0.5f - P.z, dy = (float)fy + 0.3f - (P.y + 1.6f + P.bob_y);
            P.yaw = atan2f(dz, dx); P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
            input_t in = {0}; in.held = BTN_R; runner_sim(in);
        }
        press(); press();
        got[k] = inv_count(I_MUSHROOM) * 10 + inv_count(pick[k]);
        if (k == 0) { toast_clear(); game_render_full(lcd); shot("picked"); }
    }
    printf("picked: a brown mushroom %d, a red one %d, a blue flower %d (mushrooms x10 + flowers)\n", got[0], got[1], got[2]);
    CHECK(got[0] == 10 && got[1] == 0 && got[2] == 1, "a mushroom is food, a red one nothing, a flower the flower (%d %d %d)", got[0], got[1], got[2]);
    climate_hold(-1, -1);

    if (dir) {                                              /* a picture: a wood's floor in autumn after rain */
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); toast_clear(); soil_hold = 15;
        set_day(day_of(AUTUMN)); poke_all(INT16_MIN, 160);
        world_regen(ox, oz, ox + WIN - 1, oz + WIN - 1);
        int best = 0, bx = 0, bz = 0;
        for (int x = ox + 4; x < ox + WIN - 4; x++) for (int z = oz + 4; z < oz + WIN - 4; z++) {
            int n = 0, g = ground(x, z);                     /* on the same floor, nothing between */
            for (int dx = 1; dx <= 5; dx++) for (int dz = -2; dz <= 2; dz++) n += floor_mush(x + dx, z + dz) == g && ground(x + dx, z) == g && bmat[get(x + dx, g + 1, z)] == MAT_AIR
                     && (bmat[get(x + dx, g, z)] == MAT_AIR || is_mushroom(get(x + dx, g, z), x + dx, z));
            if (floor_mush(x + 2, z) == g && n > best) { best = n; bx = x; bz = z; }
        }
        P.x = (float)bx + 0.5f; P.z = (float)bz + 0.5f; P.y = (float)ground(bx, bz); M.tod = LK_DAY_LEN / 3;
        for (int i = 0; i < 4; i++) { P.yaw = 0; P.pitch = -0.4f; press(); }
        toast_clear(); game_render_full(lcd); shot("wood");
        printf("picture: %d mushrooms in view at (%d, %d)\n", best, bx, bz);
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
