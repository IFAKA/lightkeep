/*
 * hal_climate.c - the climate (climate.c) against the real one: seeds of world, sampled on a grid, checked
 * for what a real map shows, not for how it is made.
 *
 *   shares      desert, cold, forest, plains: each a real part of the world
 *   belts       deserts sit in the dry belt beside an equator (lat 40..120 of 255), not on it or in the
 *               middle latitudes; the cold grows toward a pole
 *   altitude    high land is cold land; low land in the warm half is not
 *   shadow      land past a range (upwind ridge 10+ blocks above it) is drier than land with none
 *   contact     a desert next to the cold is rare (only where a peak stands by it)
 *   reach       from each start, every zone within 1200 blocks
 *   trees       forests have the most trees, deserts none, and no tree above the tree line
 *   the year    by the world's days (a year of YEAR_D): more snow in winter than in summer, the other way past an equator, the year's
 *               mean with no clock; flowers fewer in winter; a desert's bloom only in a wet year (a town's land
 *               greener and a nest's bare: build/keeps, where a town is founded)
 *   trees       each cell's tree lives 24-48 days, stands dead, falls and rots, the next most often at a new spot:
 *               the shares of each age as the model's (sapling 5%, young 10%, grown 55%, old 18%, dead 13%), the wood
 *               as thick at the end as at the start (the window made again by day, a roof over a trunk: build/keeps)
 *   fire        a spot burns every 3-15 world years on a grassland (real 2-25), 60+ in a wet forest, 40+ in the cold,
 *               never on a desert, mostly in dry years; after one the ground is black, its trees stand dead, fall, and
 *               a young wood comes up all at once; flowers come thick
 *   rivers      2-6% of the land, one within 320 blocks of most starts, every bed running to the sea or on (no closed
 *               pond), 2 deep, its valley no steeper than twice the land's; a desert's dry but in a wet spring,
 *               frozen where snow lies
 *   weather     fronts on the wind: wet 6-22% of the time on land, a desert a quarter of a forest's or less, a
 *               forest wetter than plains, a spell 2-8 game hours, the front upwind three hours before
 *
 * usage: build/climate [seeds] [out.ppm]   (default 12; with a path, seed 1's map, 4096 blocks a side)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool covered(const uint8_t *c, int h)   /* anything over a column's top (climate.c cover_column's) */
{
    for (int y = h + 2; y < WH; y++) if (code_flags(c[y]) & F_OPAQUE) return true;
    return false;
}

static void map(const char *path)
{
    enum { N = 512, STEP = 8 };
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", N, N);
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            int x = (i - N / 2) * STEP, z = (j - N / 2) * STEP, h = height_at(x, z), k = climate_zone(x, z);
            int r, g, b;
            if (h <= SEA) { r = 40; g = 70; b = 150; }
            else if (k == Z_DESERT) { r = 220; g = 200; b = 130; }
            else if (k == Z_COLD) { r = 235; g = 240; b = 245; }
            else if (k == Z_WET) { r = 40; g = 110; b = 50; }
            else { r = 120; g = 170; b = 80; }
            int s = 80 + (h - SEA) * 4;
            if (h > SEA) { r = r * s / 128; g = g * s / 128; b = b * s / 128; }
            unsigned char px[3] = {(unsigned char)(r > 255 ? 255 : r), (unsigned char)(g > 255 ? 255 : g), (unsigned char)(b > 255 ? 255 : b)};
            fwrite(px, 1, 3, f);
        }
    fclose(f);
    printf("map: %s (%d blocks a side, z down)\n", path, N * STEP);
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "-s")) {             /* a start: its climate, and the land round it */
        world_reset((uint32_t)atoi(argv[2]));
        int sx = world_spawn_x();
        clim_t c = climate_at(sx, 0);
        printf("seed %s: start x %d, lat %d, t %d m %d (P plains D desert C cold F forest ~ sea, 8 blocks a cell)\n", argv[2], sx, climate_lat(0), c.t, c.m);
        for (int z = -64; z <= 64; z += 8, putchar('\n'))
            for (int x = sx - 96; x <= sx + 96; x += 8) putchar(height_at(x, z) <= SEA ? '~' : "PDCF"[climate_zone(x, z)]);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-e")) {             /* a desert's rim, a block a character: its ground (D sand, . other, ~ sea) */
        world_reset(1);
        for (int x = -2048; x < 2048; x++)
            if (height_at(x, 0) > SEA + 1 && height_at(x + 1, 0) > SEA + 1 && climate_zone(x, 0) != climate_zone(x + 1, 0)
                && (climate_zone(x, 0) == Z_DESERT || climate_zone(x + 1, 0) == Z_DESERT)) {
                printf("seed 1, the desert's climate line at x %d (|), z -16..16\n", x);
                for (int z = -16; z <= 16; z++, putchar('\n'))
                    for (int i = x - 40; i <= x + 40; i++)
                        putchar(height_at(i, z) <= SEA + 1 ? '~' : desert_at(i, z) ? 'D' : z == 0 && i == x ? '|' : '.');
                return 0;
            }
        return 1;
    }
    int seeds = argc > 1 ? atoi(argv[1]) : 12;
    if (seeds < 1) seeds = 12;
    long zn[4] = {0}, land = 0;
    long beltd = 0, belt = 0, eqd = 0, eq = 0, midd = 0, mid = 0;
    long polec = 0, pole = 0, lowc = 0, lowl = 0, hic = 0, hi = 0;
    long shm = 0, shn = 0, nsm = 0, nsn = 0, dz = 0, dzc = 0;
    long tr[4] = {0}, trn[4] = {0}, abovetl = 0;
    int reach_ok = 0;
    for (int sd = 1; sd <= seeds; sd++) {
        world_reset((uint32_t)sd);
        if (sd == 1 && argc > 2) map(argv[2]);
        for (int x = -2048; x < 2048; x += 32)
            for (int z = -2048; z < 2048; z += 32) {
                int h = height_at(x, z);
                if (h <= SEA) continue;
                land++;
                int k = climate_zone(x, z), lat = climate_lat(z);
                zn[k]++;
                if (lat >= 40 && lat <= 120) { belt++; beltd += k == Z_DESERT; }
                if (lat < 25) { eq++; eqd += k == Z_DESERT; }
                if (lat >= 140 && lat <= 190) { mid++; midd += k == Z_DESERT; }
                if (lat > 210) { pole++; polec += k == Z_COLD; }
                if (h >= SEA + 20) { hi++; hic += k == Z_COLD; }
                if (h <= SEA + 5 && lat < 120) { lowl++; lowc += k == Z_COLD; }
                int w = -climate_wind(z), ridge = 0;
                for (int d = 16; d <= 72; d += 8) { int u = height_at(x + w * d, z); if (u > ridge) ridge = u; }
                clim_t c = climate_at(x, z);
                if (lat >= 140 && lat <= 190) {            /* one belt, so latitude does not decide it */
                    if (ridge >= h + 10) { shm += c.m; shn++; } else if (ridge <= h) { nsm += c.m; nsn++; }
                }
                if (k == Z_DESERT) {
                    dz++;
                    bool by = false;
                    for (int a = -8; a <= 8 && !by; a += 8) for (int b = -8; b <= 8; b += 8) if (cold_at(x + a, z + b)) { by = true; break; }
                    dzc += by;
                }
                trn[k]++; tr[k] += tree_share(x, z);
                if (c.t < 40 && tree_share(x, z)) abovetl++;
            }
        int got = 0;
        for (int k = 0; k < 4; k++) {
            bool f = false;
            for (int r = 0; r <= 1200 && !f; r += 24)
                for (int a = 0; a < 64 && !f; a++) {
                    int x = world_spawn_x() + (int)(r * fcos(a * 0.0982f)), z = (int)(r * fsin(a * 0.0982f));
                    if (height_at(x, z) > SEA && climate_zone(x, z) == k) f = true;
                }
            got += f;
        }
        reach_ok += got == 4;
    }
    /* ---------- a desert's edge on the ground: a belt, not a line (seed 1, rows a block apart along x) ---------- */
    long near = 0, nearx = 0, far = 0, farx = 0, sand = 0, dzone = 0, cross = 0, flips = 0;
    {
        enum { W = 4096 };
        static int8_t zd[W], gd[W];
        static int16_t dist[W];
        world_reset(1);
        for (int z = -2048; z < 2048; z += 64) {
            for (int i = 0; i < W; i++) {
                int x = i - W / 2;
                bool l = height_at(x, z) > SEA + 1 && river_cut(x, z) == 0;   /* open land: a river's valley shifts the climate in a strip */
                zd[i] = l ? climate_zone(x, z) == Z_DESERT : -1;
                gd[i] = l ? desert_at(x, z) : -1;
            }
            int last = -9999;   /* the distance to the nearest change of zone, both ways */
            for (int i = 0; i < W; i++) { if (i && zd[i] >= 0 && zd[i - 1] >= 0 && zd[i] != zd[i - 1]) last = i; dist[i] = (int16_t)(i - last > 999 ? 999 : i - last); }
            last = 99999;
            for (int i = W - 1; i >= 0; i--) { if (i < W - 1 && zd[i] >= 0 && zd[i + 1] >= 0 && zd[i] != zd[i + 1]) last = i + 1; if (last - i < dist[i]) dist[i] = (int16_t)(last - i); }
            for (int i = 0; i < W; i++) {
                if (zd[i] < 0) continue;
                sand += gd[i]; dzone += zd[i];
                if (dist[i] <= 8) { near++; nearx += gd[i] != zd[i]; }
                if (dist[i] > 40) { far++; farx += gd[i] != zd[i]; }
                if (i && gd[i - 1] >= 0 && gd[i] != gd[i - 1]) flips++;
                if (i && zd[i - 1] >= 0 && zd[i] != zd[i - 1]) cross++;
            }
        }
        printf("a desert's edge: %ld zone lines crossed, %ld changes of ground (%.1f a line); within 8 of a line %ld%% the other's ground, past 40 %ld%% (%ld of %ld); sand %ld of %ld desert\n",
               cross, flips, cross ? (double)flips / cross : 0.0, near ? nearx * 100 / near : 0, far ? farx * 100 / far : 0, farx, far, sand, dzone);
    }
    /* ---------- the year: seed 1, columns made on a grid, by date ---------- */
    world_reset(1);
    uint8_t col[WH];
    in_world = true; M.start = 1 + SPRING;                 /* the world's year begins in spring: day 30 deep winter, 14 high summer */
    int wet = 1, best = -999;
    for (int d = 1; d <= ENSO_D; d++) { M.day = (uint16_t)d; if (climate_wetyear() > best) { best = climate_wetyear(); wet = d; } }
    int dry = wet + ENSO_D / 2;
    long snow[3][2] = {{0}}, flw[2] = {0}, bloom[2] = {0};
    const uint16_t day[3] = {0, 30, 14};
    for (int d = 0; d < 3; d++) {
        S.seasons = d ? SEASONS_NORTH : SEASONS_OFF;        /* 0: the year's mean */
        M.day = day[d] ? day[d] : 1; M.tod = LK_DAY_LEN / 2;
        int side0 = climate_at(0, 0).a > 0;
        for (int x = -2048; x < 2048; x += 16)
            for (int z = -2048; z < 2048; z += 16) {
                int h = height_at(x, z);
                if (h <= SEA + 1 || h >= WH - 2) continue;
                gen_column(x, z, col);
                int same = (climate_at(x, z).a > 0) == side0;
                snow[d][same] += col[h] == SNOW;
                if (d && same && climate_at(x, z).a >= 24 && col[h + 1] >= FLOWER_R && col[h + 1] <= FLOWER_W) flw[d - 1]++;
            }
    }
    for (int w = 0; w < 2; w++) {
        M.day = (uint16_t)(w ? dry : wet);
        for (int x = -2048; x < 2048; x += 8)
            for (int z = -2048; z < 2048; z += 8) {
                int h = height_at(x, z);
                if (h <= SEA + 1 || h >= WH - 2 || !desert_at(x, z)) continue;
                gen_column(x, z, col);
                bloom[w] += col[h] == SAND && col[h + 1] >= FLOWER_R && col[h + 1] <= FLOWER_W
                            && plant_form_of(gen_look, plant_class(x, h + 1, z), gen_wet, covered(col, h), true, x, z) == PF_FORB;   /* the bloom is herbs; a cactus stands all years */
            }
    }
    S.seasons = SEASONS_NORTH; M.day = 0; M.tod = 0; in_world = false;
    {   /* back after years away: nature ran on in whole years, and the wild came over the player's works */
        world_reset(1);
        in_world = true; M.start = 1 + SPRING; M.day = 10; M.aged = 0;
        int sx = world_spawn_x(), d0 = nature_day(), s0 = season_now();
        world_load((float)sx, 0);
        long dirt = 0, cob = 0, cobz[4] = {0};
        double want = 0;
        for (int x = sx - 40; x < sx + 40; x += 2)              /* a cobble on the land, a dirt beside it, a dirt under a cobble */
            for (int z = -40; z < 40; z += 4) {
                int h = colh_at(x, z);
                if (h <= SEA + 1 || h + 3 >= WH) continue;
                set_block(x, h, z, COBBLE); set_block(x, h + 1, z, AIR);
                set_block(x + 1, colh_at(x + 1, z), z, DIRT);
                set_block(x, h, z + 2, DIRT); set_block(x, h + 1, z + 2, COBBLE);
                cob += 2; dirt++; cobz[climate_zone(x, z)] += 2;
            }
        const int mq[4] = {250, 0, 150, 400};
        for (int z = 0; z < 4; z++) want += cobz[z] * (1 - (1000 - mq[z]) / 1000.0);
        int g1, m1, g2, m2;
        M.aged = 1; world_overgrow(1, &g1, &m1);
        long buried = 0;
        for (int i = 0; i < nedits; i++) buried += edits[i].b == GRASS && edit_find(edit_x(&edits[i]), edits[i].y + 1, edit_z(&edits[i])) && edit_find(edit_x(&edits[i]), edits[i].y + 1, edit_z(&edits[i]))->b == COBBLE;
        M.aged = 4; world_overgrow(3, &g2, &m2);
        printf("away: a world year on, %d of %ld bare soils grassed, %d of %ld stones mossed (the model %.0f); 3 more: %d, %d more\n", g1, dirt, m1, cob, want, g2, m2);
        CHECK(world_away_years(27) == 0 && world_away_years(28) == 1 && world_away_years(5000) == AWAY_MAX, "a world year for each 4 real weeks away, %d at most", AWAY_MAX);
        CHECK(nature_day() == d0 + 4 * YEAR_D && season_now() == s0, "nature runs on in whole years: the season stays where play left it");
        CHECK(dirt >= 200 && g1 * 100 >= dirt * 70 && g1 * 100 <= dirt * 90 && buried == 0, "bare soil the player left grasses over in its first year (70-90%%), never under a block");
        CHECK(cob >= 400 && m1 >= want * 0.75 && m1 <= want * 1.25, "their stone takes moss as damp as the land is (the model's %.0f, within a quarter)", want);
        CHECK(g1 + g2 >= dirt * 98 / 100 && m1 + m2 >= m1 * 2, "years on, all but a few soils green and the moss spreads");
        M.day = 0; M.aged = 0; in_world = false;
    }

    /* ---------- materials (WORLD.md section 3): every block made of something, the rules consistent ---------- */
    {
        int none = 0, flip = 0;
        for (int b = 1; b < NBLOCK; b++) {
            none += bmat[b] == MAT_AIR;
            const mat_t *m = mat_of(b);                     /* a change of state leads to a block that does not change straight back */
            if (m->hot && mat_of(m->hot)->freeze && mat_of(m->hot)->freeze >= m->melt) flip++;
            if (m->cold && mat_of(m->cold)->melt && mat_of(m->cold)->melt <= m->freeze) flip++;
        }
        printf("materials: %d blocks without one, %d that would flip; burn: grass and crops %d, leaves %d, cloth %d, wood %d\n",
               none, flip, mat[MAT_PLANT].burn, mat[MAT_LEAF].burn, mat[MAT_CLOTH].burn, mat[MAT_WOOD].burn);
        CHECK(none == 0, "every block is made of a material");
        CHECK(flip == 0, "ice melts warmer than water freezes (no flipping at the line)");
        CHECK(mat[MAT_PLANT].burn < mat[MAT_LEAF].burn && mat[MAT_LEAF].burn < mat[MAT_CLOTH].burn && mat[MAT_CLOTH].burn < mat[MAT_WOOD].burn
              && !mat[MAT_STONE].burn && !mat[MAT_WATER].burn, "dry plants catch first, then leaves, cloth, wood; stone and water never");
        CHECK(mat[MAT_SOIL].soak > mat[MAT_SAND].soak && mat[MAT_SAND].soak > mat[MAT_STONE].soak && mat[MAT_LEAF].shelter < 255 && !mat[MAT_PLANT].shelter,
              "soil holds more water than sand, sand than stone; leaves keep off some rain, a plant none");
    }

    /* ---------- the weather: seed 1, sixty days, every game hour, on a land grid ---------- */
    in_world = true;
    long rain[4] = {0}, rn[4] = {0}, spells = 0, spell_h = 0, up = 0, down = 0, bare = 0, cloudy = 0, fair = 0, ahead = 0;
    enum { WG = 64, HOURS = 60 * 24 };
    static uint8_t was[WG][WG], wk[WG][WG];
    static uint16_t seen[WG][WG];                          /* the kinds each place has seen (a bit each) */
    long kc[NCK] = {0}, pre_k[NCK] = {0}, k_rain = 0, pre1 = 0, pre6 = 0, cu_h[4] = {0}, st_late = 0, cb_cool = 0, turns = 0, tn = 0;
    memset(was, 0, sizeof was); memset(wk, 0, sizeof wk); memset(seen, 0, sizeof seen);
    for (int hr = 0; hr < HOURS; hr++) {
        M.day = (uint16_t)(1 + hr / 24); M.tod = (uint32_t)((long)LK_DAY_LEN * (hr % 24) / 24);
        for (int i = 0; i < WG; i++)
            for (int j = 0; j < WG; j++) {
                int x = (i - WG / 2) * 64, z = (j - WG / 2) * 64;
                if (height_at(x, z) <= SEA) continue;
                int k = climate_zone(x, z), w = climate_weather_at(x, z) > 0;
                rn[k]++; rain[k] += w;
                if (w) spell_h++;
                int cl = cloud_at(x, z), ck = cloud_kind(x, z), h = hr % 24;
                bool vis = cloud_al(ck, cl) >= CL_SHADOW;          /* a cloud that hides the sun */
                bare += w && cl < CL_RAIN; cloudy += vis; fair += !w && vis && ck >= CK_SC && ck <= CK_CU;
                kc[ck]++; k_rain += w && ck != CK_NS && ck != CK_CB; seen[i][j] |= (uint16_t)(1 << ck);
                if (ck == CK_CU) { int q = (int)M.tod * 20 / night_start(); cu_h[q >= 20 ? 2 : q >= 11 && q < 16 ? 0 : q >= 2 && q < 7 ? 1 : 3]++; }   /* (by the day's light: afternoon, morning, night) */
                st_late += ck == CK_ST && h >= 6;
                cb_cool += ck == CK_CB && climate_at(x, z).t < 48 + 70 - 20;   /* (climate.c: CB_WARM less its 20 of jitter) */
                if (hr > 24) { turns += ck != wk[i][j]; tn++; }
                wk[i][j] = (uint8_t)ck;
                if (w && !was[i][j]) {                     /* the rain's start: was its cloud over an hour before? */
                    spells++;
                    if (hr > 24) { M.tod = (uint32_t)((long)LK_DAY_LEN * ((hr - 1) % 24) / 24); M.day = (uint16_t)(1 + (hr - 1) / 24);
                                   ahead += cloud_at(x, z) > CL_SEEN;
                                   int k1 = cloud_kind(x, z); pre1 += k1 == CK_AS || k1 == CK_NS || k1 == CK_CB; pre_k[k1]++;
                                   M.tod = (uint32_t)((long)LK_DAY_LEN * ((hr - 8) % 24) / 24); M.day = (uint16_t)(1 + (hr - 8) / 24);
                                   int k6 = cloud_kind(x, z); pre6 += k6 >= CK_CI && k6 <= CK_AS;
                                   M.day = (uint16_t)(1 + hr / 24); M.tod = (uint32_t)((long)LK_DAY_LEN * (hr % 24) / 24); }
                }
                was[i][j] = (uint8_t)w;
                if (w && hr % 24 == 0) {                   /* a front here now: was it upwind or downwind three hours ago? */
                    M.tod = (uint32_t)((long)LK_DAY_LEN * 21 / 24); M.day--;
                    int d = climate_wind(z) * 128;
                    up += climate_weather_at(x - d, z + 32) > 0; down += climate_weather_at(x + d, z - 32) > 0;
                    M.day++; M.tod = 0;
                }
            }
    }
    in_world = false; M.day = 0; M.tod = 0; M.start = 0;

    /* ---------- trees' lives: seed 1, the treed cells of a wide square, 240 days ---------- */
    in_world = true;
    enum { TC = 96, TDAYS = 240 };
    static int8_t tst[TC][TC], tsx[TC][TC], tsz[TC][TC];
    memset(tst, -1, sizeof tst);
    long flat = 0, upright = 0;
    long fn[4] = {0}, ftrunk[4] = {0}, fcone[4] = {0}, fthin[4] = {0}, fwide[4] = {0};   /* by form (TF_*): grown trees, trunk, shape */
    static uint8_t fcol[25][WH];
    long stn[NTS_TREE] = {0}, tcells = 0, gens = 0, moved = 0, early = 0, late = 0, same = 0, again = 0;
    for (int d = 0; d < TDAYS; d++) {
        M.day = (uint16_t)d;
        for (int i = 0; i < TC; i++)
            for (int j = 0; j < TC; j++) {
                int cx = i - TC / 2, cz = j - TC / 2, tx, tz, st = -1;
                if (!tree_of_cell(cx, cz, &tx, &tz, &st)) st = -1;
                if (st >= 0) { stn[st]++; tcells++; if (st >= TS_GROWN && st <= TS_OLD) { early += d < 20; late += d >= TDAYS - 20; } }
                if (st == TS_SAPLING && tst[i][j] != TS_SAPLING) { gens++; moved += tst[i][j] >= 0 && (tx - cx * 6 != tsx[i][j] || tz - cz * 6 != tsz[i][j]); }
                if (st >= 0) { tsx[i][j] = (int8_t)(tx - cx * 6); tsz[i][j] = (int8_t)(tz - cz * 6); }
                if (st >= 0 || tst[i][j] != TS_FALLEN) tst[i][j] = (int8_t)st;   /* (a gap after a fallen one: the last spot kept) */
                if (d == TDAYS / 2 && st == TS_FALLEN) {         /* a fallen tree lies: rings at its ends, not a stump's */
                    gen_column(tx, tz, col);
                    for (int y = 0; y < WH; y++) { int b = cell_id(col[y]); flat += b == LOG_X || b == LOG_Z; upright += b == LOG; }   /* (as the game reads a cell: a lying log is paged) */
                }
                if (d == TDAYS / 2 && st == TS_GROWN) {   /* a grown tree's form: its 5x5 columns, leaves by layer (a neighbour's crown may reach in: 85%+ bands) */
                    int f = tree_form(tx, tz), lay[WH] = {0}, lo = WH, hi = -1, tr = 0;
                    scrub_grows = false;                            /* the tree's own shape, no bush under it */
                    for (int k = 0; k < 25; k++) gen_column(tx + k % 5 - 2, tz + k / 5 - 2, fcol[k]);
                    scrub_grows = true;
                    for (int y = 0; y < WH; y++) {
                        tr += cell_id(fcol[12][y]) == LOG;
                        for (int k = 0; k < 25; k++) if (fcol[k][y] == LEAVES) { lay[y]++; if (y < lo) lo = y; if (y > hi) hi = y; }
                    }
                    tree_t sh;
                    bool bent = tree_at(tx, tz, &sh) >= 0 && (sh.habit == TH_KRUMM || (sh.flags & TR_FLAG));   /* the tree line's mat, a wind's flag: shaped by the wind, not a cone (build/trees) */
                    if (hi >= 0 && !bent) {
                        int wide = 0, wy = lo;
                        for (int y = lo; y <= hi; y++) if (lay[y] > wide) wide = lay[y], wy = y;
                        fn[f]++; ftrunk[f] += tr; fwide[f] += wide;
                        fcone[f] += lay[hi] == 1 && wy * 2 < lo + hi;        /* a point on top, widest in the lower half */
                        fthin[f] += hi - lo <= 1;                             /* a crown two layers deep or less */
                    }
                }
                if (d == TDAYS / 2 && (i + j) % 7 == 0) { int tx2, tz2, st2 = -1; again++; same += (tree_of_cell(cx, cz, &tx2, &tz2, &st2) > 0) == (st >= 0) && st2 == st; }
            }
    }
    in_world = false; M.day = 0;

    /* ---------- fire: seed 1, a land grid, ten world years ---------- */
    in_world = true; M.start = 1 + SPRING;
    enum { FG = 48, FDAYS = 10 * YEAR_D, NEV = 64 };
    long fires[4] = {0}, fspots[4] = {0}, fdry = 0, fwet = 0, nev = 0;
    static struct { int16_t x, z; uint16_t d; } ev[NEV];
    for (int i = 0; i < FG; i++)
        for (int j = 0; j < FG; j++) {
            int x = (i - FG / 2) * 80 + 7, z = (j - FG / 2) * 80 + 7;
            if (height_at(x, z) <= SEA) continue;
            int k = climate_zone(x, z);
            fspots[k]++;
            for (int d = 1; d <= FDAYS; d++) {
                M.day = (uint16_t)d;
                if (fire_since(x, z) != 0) continue;
                fires[k]++;
                int wy = climate_wetyear(); fdry += wy < -128; fwet += wy > 128;
                if (k == Z_PLAIN && nev < NEV) ev[nev++].x = (int16_t)x, ev[nev - 1].z = (int16_t)z, ev[nev - 1].d = (uint16_t)d;
            }
        }
    long smoke[3] = {0};                                                   /* puffs in 600 frames by a fire: its day, the next, 3 days on */
    for (int e = 0; e < nev && e < 16; e++)
        for (int k = 0; k < 3; k++) {
            M.day = (uint16_t)(ev[e].d + (k == 2 ? 3 : k)); P.x = (float)ev[e].x; P.z = (float)ev[e].z;
            for (uint32_t f = 0; f < 600; f++) smoke[k] += climate_smoke(f);
        }
    int popmax = 0, popn = 0;                                              /* the most of a burn's trees changed on one day, years on */
    for (int e = 0; e < nev && e < 16; e++) {
        static int16_t cx0[64], cz0[64]; static int8_t st0[64]; int nc = 0;
        M.day = (uint16_t)(ev[e].d + 1);
        for (int a = -4; a <= 4 && nc < 64; a++) for (int b = -4; b <= 4 && nc < 64; b++) {
            int cx = ev[e].x / 6 + a, cz = ev[e].z / 6 + b;
            if (fire_since(cx * 6 + 3, cz * 6 + 3) == 1) cx0[nc] = (int16_t)cx, cz0[nc] = (int16_t)cz, st0[nc++] = -2;
        }
        if (nc < 20) continue;
        popn++;
        for (int d = ev[e].d + 3 * YEAR_D; d < ev[e].d + 8 * YEAR_D && d < 65535; d++) {
            M.day = (uint16_t)d; int ch = 0;
            for (int c = 0; c < nc; c++) {
                int tx, tz, st, has = tree_of_cell(cx0[c], cz0[c], &tx, &tz, &st);
                int v = has ? st : -1;
                int fs = fire_since(cx0[c] * 6 + 3, cz0[c] * 6 + 3);
                if (st0[c] != -2 && v != st0[c] && (v < 0 || st0[c] < 0 || v < st0[c]) && (fs < 0 || fs > 2 * BURN_SNAG + 1)) ch++;   /* a tree came, went or was made younger (not by a new fire) */
                st0[c] = (int8_t)v;
            }
            if (ch * 100 / nc > popmax) popmax = ch * 100 / nc;
        }
    }
    long black = 0, tops = 0, dead1 = 0, dead4 = 0, trees1 = 0, trees4 = 0, young = 0, trees10 = 0, fl_in = 0, fl_out = 0;
    for (int e = 0; e < nev; e++) {
        int x = ev[e].x, z = ev[e].z;
        for (int a = -4; a <= 4; a++) for (int b = -4; b <= 4; b++) {     /* the ground the day after */
            M.day = (uint16_t)(ev[e].d - 1);
            int h = height_at(x + a, z + b);
            if (h <= SEA + 1) continue;
            gen_column(x + a, z + b, col);
            if (col[h] != GRASS) continue;                                   /* (grass the day before) */
            M.day = (uint16_t)(ev[e].d + 1);
            if (fire_since(x + a, z + b) != 1) continue;
            gen_column(x + a, z + b, col); tops++; black += col[h] == DIRT;
        }
        for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) {     /* its wood: dead, fallen, then young */
            int cx = (x >> 0) / 6 + a, cz = z / 6 + b, tx, tz, st;
            M.day = (uint16_t)(ev[e].d + 1);
            if (fire_since(cx * 6 + 3, cz * 6 + 3) != 1) continue;   /* (this fire's) */  if (tree_of_cell(cx, cz, &tx, &tz, &st)) { trees1++; dead1 += st == TS_SNAG; }
            M.day = (uint16_t)(ev[e].d + 4);  if (tree_of_cell(cx, cz, &tx, &tz, &st)) { trees4++; dead4 += st == TS_FALLEN; }
            M.day = (uint16_t)(ev[e].d + 10); if (tree_of_cell(cx, cz, &tx, &tz, &st)) { trees10++; young += st <= TS_YOUNG; }
        }
        for (int d = ev[e].d + BURN_SNAG; d < ev[e].d + 40; d++) {          /* the first warm day after: its flowers, and the land 160 blocks off */
            M.day = (uint16_t)d;
            if (climate_temp_now(x, z) < 116 || fire_since(x, z) < 0) continue;
            for (int a = -4; a <= 4; a++) for (int b = -4; b <= 4; b++)
                for (int o = 0; o < 2; o++) {
                    int xx = x + a + o * 160, h = height_at(xx, z + b);
                    if (h <= SEA + 1 || (o == 0 && fire_since(xx, z + b) < 0) || (o == 1 && (fire_since(xx, z + b) >= 0 || climate_zone(xx, z + b) != Z_PLAIN))) continue;
                    gen_column(xx, z + b, col);
                    long *f = o ? &fl_out : &fl_in;
                    *f += col[h + 1] >= FLOWER_R && col[h + 1] <= FLOWER_W;
                }
            break;
        }
    }
    in_world = false; M.day = 0; M.start = 0;

    /* ---------- the moving land: seed 1, dunes on the wind over a year, the sea's edge over five ---------- */
    in_world = true; M.start = 1 + SPRING;
    long dcols = 0, dsand0 = 0, dsand1 = 0, dmoved = 0, ddown = 0, dmax = 0, dshape = 0, dshaped = 0, dhas = 0;
    for (int x = -6000; x <= 6000; x += 23)
        for (int z = -6000; z <= 6000; z += 29) {
            int h = height_at(x, z);
            if (!desert_at(x, z) || h <= SEA + 1) continue;
            M.day = 1;  int d0 = dune_at(x, z), dw = dune_at(x - climate_wind(z) * (YEAR_D / 2), z);
            M.day = 1 + YEAR_D; int d1 = dune_at(x, z);
            dcols++; dhas += d0 > 0; dsand0 += d0; dsand1 += d1; dmoved += d0 != d1; ddown += d1 == dw; if (d1 > dmax) dmax = d1;
            if (d1 > 0 && dshaped < 400 && (gen_column(x, z, col), col[h] != AIR)) {   /* the column made (not a cave's mouth): sand on the land, as high as the dune */
                dshaped++;
                dshape += col[h + d1] == SAND && (h + d1 + 1 >= WH || col[h + d1 + 1] != SAND);
            }
        }
    long sdays[2] = {0, 0}, sholes = 0, sright = 0, schecked = 0, sx[2][64], sz[2][64];
    int sn[2] = {0, 0};
    for (int x = -3000; x <= 3000 && (sn[0] < 64 || sn[1] < 64); x += 7)   /* the lowest shore, the shallowest floor */
        for (int z = -3000; z <= 3000; z += 11) {
            int h = height_at(x, z), k = h == SEA + 1 ? 0 : h == SEA - 1 ? 1 : -1;
            if (k >= 0 && sn[k] < 64) { sx[k][sn[k]] = x; sz[k][sn[k]] = z; sn[k]++; }
        }
    for (int d = 1; d <= ENSO_D; d++) {
        M.day = (uint16_t)d;
        int s = climate_shore();
        sdays[0] += s > 0; sdays[1] += s < 0;
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < sn[k]; i += 8) {
                int hc = coast_at((int)sx[k][i], (int)sz[k][i]);
                if (hc != (k ? SEA - 1 : SEA + 1)) continue;   /* (the coast has moved it today) */
                if (river_cut((int)sx[k][i], (int)sz[k][i]) > 0 || river_bed((int)sx[k][i], (int)sz[k][i])) continue;   /* (a river's bank: the river's rain sets it, build/water) */
                gen_column((int)sx[k][i], (int)sz[k][i], col);
                schecked++;
                bool sea = col[SEA] == WATER || col[SEA] == cell_of(ICE);   /* (a cold winter's sea is ice) */
                if (k == 0) sright += s > 0 ? sea && col[SEA + 1] == AIR : col[SEA + 1] == SAND;
                else sright += s < 0 ? col[SEA] == SAND : sea;   /* laid bare: a sand flat at the water's level */
                for (int n = 0; n < 4; n++) {                  /* no water made beside air at its level: water as made is still */
                    static const int8_t nd[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    uint8_t nc[WH];
                    gen_column((int)sx[k][i] + nd[n][0], (int)sz[k][i] + nd[n][1], nc);
                    for (int y = 1; y <= SEA; y++) { sholes += col[y] == AIR && nc[y] == WATER; sholes += nc[y] == AIR && col[y] == WATER; }
                }
            }
    }
    long ccols = 0, cdays = 0, coff = 0, csum = 0, cfar = 0, cturn = 0, cmade = 0, cmadeok = 0;
    for (int x = -3000; x <= 3000; x += 13)                /* the coast: ten world decades, a day in four */
        for (int z = -3000; z <= 3000; z += 17) {
            int h = height_at(x, z);
            if (h < SEA - 2 || h > SEA + 1) continue;
            ccols++;
            int last = h;
            for (int d = 1; d <= 10 * 10 * YEAR_D; d += 4) {
                M.day = (uint16_t)d;
                int c = coast_at(x, z);
                cdays++; coff += c != h; csum += c - h; cfar += c - h <= -2 || c - h >= 2; cturn += c != last; last = c;
                if (cmade < 300 && c != h && d % 64 == 1) {   /* the column made at its new height */
                    gen_column(x, z, col); cmade++;
                    int top = SEA + 2; while (top > 0 && (col[top] == AIR || col[top] == WATER || col[top] == cell_of(ICE))) top--;   /* a frozen river's ice is not ground */
                    cmadeok += top == c || (c > SEA && climate_shore() > 0);
                }
            }
        }
    in_world = false; M.day = 0; M.start = 0;
    printf("the coast: %ld columns within 2 of the sea, off their height %ld%% of days (2 off %ld%%), on average %+.2f; changes %.1f a decade each; made at their height %ld of %ld\n",
           ccols, cdays ? 100 * coff / cdays : 0, cdays ? 100 * cfar / cdays : 0, cdays ? (double)csum / cdays : 0.0, ccols ? cturn / 10.0 / ccols : 0.0, cmadeok, cmade);
    CHECK(ccols >= 500 && coff * 100 >= cdays * 30 && coff * 100 <= cdays * 70, "a coast is off its height 30-70%% of days");
    CHECK(cfar * 100 >= cdays * 3 && csum * 10 <= cdays * 3 && csum * 10 >= -cdays * 3, "up to two blocks, wearing back as much as building out");
    CHECK(cturn >= ccols * 10 && cturn <= ccols * 10 * 6, "1-6 changes a decade for a shore column (the field turns over twice a decade; real shores: a few blocks a decade)");
    CHECK(cmade >= 100 && cmadeok == cmade, "the column is made at the coast's height");
    /* the ages: a new world, the warm peak (day 640), the cold one (1920), on a land grid */
    in_world = true; M.start = 1 + SPRING;
    const int aday[3] = {1, AGE_D / 4, AGE_D * 3 / 4};
    long aland = 0, ades[3] = {0}, acold[3] = {0}, aice[3] = {0}, atree[3] = {0}, amoved0 = 0, steep = 0, ascree[3] = {0}, abare = 0;
    for (int x = -8000; x <= 8000; x += 61)
        for (int z = -8000; z <= 8000; z += 53) {
            int h = height_at(x, z);
            if (h <= SEA + 1) continue;
            aland++;
            int z0 = climate_zone0(x, z), lo = h;
            for (int i = 0; i < 4; i++) { int n = height_at(x + (i == 0) - (i == 1), z + (i == 2) - (i == 3)); if (n < lo) lo = n; }
            bool st = h > SEA + 16 && h - lo >= 2 && !desert_at(x, z);
            steep += st;
            for (int a = 0; a < 3; a++) {
                M.day = (uint16_t)aday[a];
                int zn = climate_zone(x, z);
                ades[a] += zn == Z_DESERT; acold[a] += zn == Z_COLD; aice[a] += zn == Z_COLD && ice_at(x, z) > 0; atree[a] += tree_share(x, z) > 0;
                amoved0 += climate_zone0(x, z) != z0;
                if (st && steep <= 400) {
                    gen_column(x, z, col);
                    ascree[a] += col[h] == GRAVEL;
                    abare += a == 2 && col[h + 1] != cell_of(ICE);   /* (under ice: no frost on the face) */
                }
            }
        }
    in_world = false; M.day = 0; M.start = 0;
    long asteep = steep < 400 ? steep : 400;
    printf("the ages: of %ld land columns, desert %.1f%% new, %.1f%% at the warm peak, %.1f%% at the cold; cold %.1f%% / %.1f%% / %.1f%%; "
           "ice %.2f%% / %.2f%% / %.2f%%; trees grow on %.1f%% / %.1f%% / %.1f%%; scree on %ld / %ld / %ld of %ld steep high faces (%ld bare of ice at the cold peak)\n",
           aland, 100.0 * ades[0] / aland, 100.0 * ades[1] / aland, 100.0 * ades[2] / aland, 100.0 * acold[0] / aland, 100.0 * acold[1] / aland, 100.0 * acold[2] / aland,
           100.0 * aice[0] / aland, 100.0 * aice[1] / aland, 100.0 * aice[2] / aland, 100.0 * atree[0] / aland, 100.0 * atree[1] / aland, 100.0 * atree[2] / aland,
           ascree[0], ascree[1], ascree[2], asteep, abare);
    CHECK(ades[1] * 10 <= ades[0] * 8 && ades[2] * 10 >= ades[0] * 11, "a warm, wet age greens the deserts' rims, a cold, dry one widens them");
    CHECK(acold[2] * 10 >= acold[0] * 12 && acold[1] * 10 <= acold[0] * 9, "the cold spreads in a cold age and draws back in a warm one");
    CHECK(aice[0] > 0 && aice[2] >= aice[0] * 2 && aice[1] * 10 <= aice[0] * 8, "ice caps on the coldest land (a tenth, as now), twice as wide or more at the cold peak (the last ice age: a quarter)");
    CHECK(atree[2] < atree[0] && atree[1] >= atree[0], "the tree line comes down in the cold");
    CHECK(asteep >= 50 && ascree[0] == 0 && ascree[1] == 0 && ascree[2] * 100 >= abare * 45 && ascree[2] * 100 <= abare * 80, "scree only in a cold age, on 45-80%% of the steep high faces bare of ice at its peak");
    CHECK(amoved0 == 0, "the land as made (ruins, wonders, the start) keeps its zone");
    printf("the moving land: dunes on %ld%% of a desert's land (at most %ld high), sand %ld then %ld a year on, %ld%% of columns changed, %ld%% as the dunes a year upwind; "
           "a column made as its dune %ld of %ld; the sea over the lowest shore %ld%% of days, off the shallowest floor %ld%%, the columns as the sea says %ld of %ld\n",
           dcols ? 100 * dhas / dcols : 0, dmax, dsand0, dsand1, dcols ? 100 * dmoved / dcols : 0, dcols ? 100 * ddown / dcols : 0,
           dshape, dshaped, 100 * sdays[0] / ENSO_D, 100 * sdays[1] / ENSO_D, sright, schecked);
    CHECK(dcols >= 500 && dmax == 3 && dhas * 100 >= dcols * 15 && dhas * 100 <= dcols * 50, "dunes on 15-50%% of a desert, up to 3 high (%ld columns)", dcols);
    CHECK(dsand1 * 100 >= dsand0 * 85 && dsand1 * 100 <= dsand0 * 115, "the sand stays, the dunes move");
    CHECK(dmoved * 100 >= dcols * 30 && ddown * 100 >= dcols * 90, "a year on: the dunes are where they stood 16 blocks upwind (but at a desert's edge)");
    CHECK(dshaped >= 50 && dshape * 100 >= dshaped * 95, "the column is made as its dune (but where a ruin or a wonder stands)");
    CHECK(sn[0] >= 32 && sn[1] >= 32 && schecked >= 800 && sright == schecked, "the shore's columns follow the sea's edge");
    printf("the shore: air beside water at its level, as made: %ld\n", sholes);
    CHECK(sholes == 0, "water as made is still: no air beside it at its level (else it moves when a block wakes it)");
    CHECK(sdays[0] * 100 >= ENSO_D * 5 && sdays[0] * 100 <= ENSO_D * 15, "the sea over the lowest shore 5-15%% of days (a wet year's spring)");
    CHECK(sdays[1] * 100 >= ENSO_D * 12 && sdays[1] * 100 <= ENSO_D * 28, "off the shallowest floor 12-28%% of days (a dry year's summer and autumn)");
    double fri[4];
    for (int k = 0; k < 4; k++) fri[k] = fires[k] ? (double)fspots[k] * FDAYS / YEAR_D / fires[k] : 9999;
    printf("fire: a spot burns every %.0f world years in the plains, %.0f in a forest, %.0f in the cold, %.0f in a desert; %ld in dry years, %ld in wet; "
           "after one: %ld of %ld tops black, %ld of %ld trees dead standing, %ld of %ld fallen, %ld of %ld young six days on; flowers in the burn %ld, outside %ld\n",
           fri[0], fri[3], fri[2], fri[1], fdry, fwet, black, tops, dead1, trees1, dead4, trees4, young, trees10, fl_in, fl_out);
    CHECK(fri[0] >= 3 && fri[0] <= 15, "a grassland burns every 3-15 years (real: 2-25)");
    CHECK(fri[3] >= 60 && fri[2] >= 40 && fri[1] >= 150, "a wet forest once in 60+ years, the cold in 40+, a desert all but never (only greened by a wet age)");
    CHECK(fdry > fwet * 2, "fires come in the dry years");
    CHECK(nev >= 20 && black * 10 >= tops * 9, "a fire leaves the ground black (%ld)", nev);
    CHECK(trees1 >= 10 && dead1 == trees1 && dead4 == trees4 && young * 10 >= trees10 * 9, "its trees stand dead, fall, and a young wood comes up all at once");
    CHECK(fl_in > fl_out * 2 && fl_in > 30, "flowers come thick after a fire");
    {   /* the model: 100 spots tried in 600 frames, a burn's disc (radius 18-31) about a third of the 81-block square */
        int n = nev < 16 ? (int)nev : 16;
        printf("smoke: %ld puffs a fire in 10 s on its day, %ld the day after, %ld three days on (%d fires)\n", n ? smoke[0] / n : 0, n ? smoke[1] / n : 0, smoke[2], n);
        CHECK(n > 0 && smoke[0] >= 15L * n && smoke[0] <= 50L * n, "a fire is seen by its smoke: 15-50 puffs in 10 s near it on its day (%ld)", n ? smoke[0] / n : 0);
        printf("a burn's wood years on: at most %d%% of its cells' trees changed on one day (%d burns)\n", popmax, popn);
        CHECK(popn > 0 && popmax <= 25, "a fire's wood mixes back into the wild's a tree at a time, not all on one day (%d%%)", popmax);
        CHECK(smoke[1] * 5 >= smoke[0] && smoke[1] * 3 <= smoke[0] * 2 && smoke[2] == 0, "thinner the day after, none when it is out (%ld, %ld)", smoke[1], smoke[2]);
    }
    double sh[NTS_TREE];
    for (int k = 0; k < NTS_TREE; k++) sh[k] = 100.0 * stn[k] / (tcells ? tcells : 1);
    printf("trees' lives: sapling %.0f%%, young %.0f%%, grown %.0f%%, old %.0f%%, dead standing %.0f%%, fallen %.0f%%; %ld new trees in %d days, %.0f%% at a new spot; "
           "grown trees, first 20 days %ld, last 20 %ld\n", sh[0], sh[1], sh[2], sh[3], sh[4], sh[5], gens, TDAYS, 100.0 * moved / (gens ? gens : 1), early, late);
    CHECK(sh[TS_SAPLING] >= 2 && sh[TS_SAPLING] <= 9 && sh[TS_YOUNG] >= 5 && sh[TS_YOUNG] <= 16, "a wood renews itself: saplings 2-9%%, young trees 5-16%%");
    CHECK(sh[TS_GROWN] >= 40 && sh[TS_GROWN] <= 68 && sh[TS_OLD] >= 10 && sh[TS_OLD] <= 26, "most trees grown (40-68%%), old ones 10-26%%");
    CHECK(sh[TS_SNAG] + sh[TS_FALLEN] >= 6 && sh[TS_SNAG] + sh[TS_FALLEN] <= 18, "dead wood, standing or fallen, 6-18%% of the trees (a real wood's snags and logs)");
    CHECK(gens * 41 * 10 >= tcells * 6 && gens * 41 * 10 <= tcells * 14 && moved * 10 >= gens * 7, "a tree lives about 41 days (24-48 and its death), the next most often at a new spot in its cell (%ld new in %ld tree-days)", gens, tcells);
    CHECK(early * 10 >= late * 8 && late * 10 >= early * 8, "the wood stays a wood: as many grown trees at the end as at the start");
    CHECK(same == again, "a tree is the same whenever asked on a day");
    printf("tree forms (plain, dry, cold, wet): %ld / %ld / %ld / %ld grown trees; trunk %.1f / %.1f / %.1f / %.1f; widest layer %.1f / %.1f / %.1f / %.1f leaves; "
           "cones %ld / %ld / %ld / %ld; flat crowns %ld / %ld / %ld / %ld\n", fn[0], fn[1], fn[2], fn[3],
           (double)ftrunk[0] / (fn[0] + !fn[0]), (double)ftrunk[1] / (fn[1] + !fn[1]), (double)ftrunk[2] / (fn[2] + !fn[2]), (double)ftrunk[3] / (fn[3] + !fn[3]),
           (double)fwide[0] / (fn[0] + !fn[0]), (double)fwide[1] / (fn[1] + !fn[1]), (double)fwide[2] / (fn[2] + !fn[2]), (double)fwide[3] / (fn[3] + !fn[3]),
           fcone[0], fcone[1], fcone[2], fcone[3], fthin[0], fthin[1], fthin[2], fthin[3]);
    CHECK(fn[0] >= 30 && fn[1] >= 10 && fn[2] >= 10 && fn[3] >= 30, "every tree form grows somewhere");
    CHECK(fcone[2] * 100 >= fn[2] * 85 && fcone[0] * 10 <= fn[0], "the cold's trees are cones (a point on top, widest low), as a spruce sheds snow; the plain's are not");
    CHECK(fthin[1] * 100 >= fn[1] * 85 && fwide[1] >= fn[1] * 17 && fthin[0] * 10 <= fn[0], "dry land's trees hold a flat crown, two layers deep and wide (17+ leaves), as an acacia");
    CHECK(ftrunk[3] * fn[0] >= ftrunk[0] * fn[3] + 15 * fn[0] * fn[3] / 10, "a wet wood's trees stand taller: 1.5+ blocks more trunk than the plain's");
    CHECK(flat >= 20 && upright == 0, "a fallen tree's log lies along its fall (%ld lying, %ld standing)", flat, upright);
    long all = rn[0] + rn[1] + rn[2] + rn[3], wet_all = rain[0] + rain[1] + rain[2] + rain[3];
    printf("weather: wet %.0f%% of the time (plains %.0f%%, desert %.0f%%, cold %.0f%%, forest %.0f%%); a spell lasts %.1f game hours; "
           "three hours before, upwind %ld downwind %ld\n", 100.0 * wet_all / all, 100.0 * rain[0] / rn[0], 100.0 * rain[1] / rn[1],
           100.0 * rain[2] / rn[2], 100.0 * rain[3] / rn[3], (double)spell_h / (spells ? spells : 1), up, down);
    CHECK(wet_all * 100 >= all * 6 && wet_all * 100 <= all * 22, "rain or snow 6-22%% of the time on land");
    CHECK(rain[1] * rn[3] * 4 < rain[3] * rn[1], "a desert sees a quarter of a forest's rain or less");
    CHECK(rain[0] * rn[3] < rain[3] * rn[0], "a forest is wetter than the plains");
    CHECK(spell_h >= spells * 2 && spell_h <= spells * 8, "a spell of weather lasts 2-8 game hours");
    CHECK(up > down * 2, "fronts come on the wind: upwind three hours before twice as often as downwind");
    printf("clouds: over %.0f%% of the land's hours (fair weather's cumulus %.0f%%); rain from a thin cloud %ld; a rain's start with its cloud over an hour before %ld of %ld\n",
           100.0 * cloudy / all, 100.0 * fair / all, bare, ahead, spells);
    CHECK(bare == 0, "rain falls only from a front's thick cloud, never from a clear sky");
    CHECK(cloudy * 100 >= all * 25 && cloudy * 100 <= all * 65 && cloudy >= wet_all * 2, "cloud over 25-65%% of the time (real land: about 55-70%%, rain a tenth), twice the rain's or more");
    CHECK(ahead * 10 >= spells * 9, "a front's cloud comes over before its rain (9 in 10 or more, an hour ahead)");
    {
        static const char *kn[NCK] = {"clear", "Ci", "Cc", "Cs", "Ac", "As", "Ns", "Sc", "St", "Cu", "Cb"};
        long kall = 0, rare = 0, wide = 0, places = 0;
        for (int k = 0; k < NCK; k++) kall += kc[k];
        printf("cloud kinds:"); for (int k = 0; k < NCK; k++) { printf(" %s %.1f%%", kn[k], 100.0 * kc[k] / kall); rare += kc[k] * 200 < kall; } printf("\n");
        for (int i = 0; i < WG; i++) for (int j = 0; j < WG; j++) if (seen[i][j]) { places++; wide += __builtin_popcount(seen[i][j]) >= 8; }
        printf("  rain from other than Ns/Cb %ld; an hour before rain As/Ns/Cb %ld, 8 hours before a high or mid veil %ld of %ld; cumulus afternoon %ld morning %ld night %ld; "
               "stratus after dawn %ld, Cb in the cold %ld; the kind overhead turns %.1f%% of hours, %ld of %ld places see 8+ kinds\n",
               k_rain, pre1, pre6, spells, cu_h[0], cu_h[1], cu_h[2], st_late, cb_cool, 100.0 * turns / tn, wide, places);
        printf("  an hour before rain:"); for (int k = 0; k < NCK; k++) printf(" %s %.0f%%", kn[k], 100.0 * pre_k[k] / spells); printf("\n");
        CHECK(k_rain == 0, "rain falls only from nimbostratus or a thunderhead (Cb)");
        CHECK(rare == 0, "every kind of cloud is seen, each 0.5%% of the land's hours or more");
        CHECK(pre1 * 3 >= spells * 2 && (pre1 + pre_k[CK_CS]) * 10 >= spells * 8,
              "an hour before rain the sky is altostratus or thicker 2 in 3, a front's veil (Cs) or thicker 8 in 10, as a warm front");
        CHECK(pre6 * 10 >= spells * 4, "8 hours before rain a high or mid veil (Ci, Cc, Cs, Ac, As) is over 4 in 10 or more: cirrus comes first");
        CHECK(cu_h[0] * 5 > cu_h[1] * 6 && cu_h[1] > cu_h[2], "cumulus grows with the day's heat: afternoon over morning over night");
        CHECK(st_late == 0 && cb_cool == 0, "stratus only at dawn, thunderheads only where it is warm");
        CHECK(turns * 100 >= tn * 3 && wide * 10 >= places * 8, "the sky keeps changing: the kind overhead turns 3%%+ of hours, 8 in 10 places see 8 kinds or more");
    }

    /* ---------- the soil's water: the past days' rain greens the land, a dry spell cures it; the land's usual look kept ---------- */
    {
        long n = 0, sum = 0, big = 0, moved = 0, sh[2][4] = {{0}}, wet = 0, wet_up = 0, dry = 0, dry_down = 0, turn = 0, tn = 0;
        uint16_t d_keep = M.day; uint32_t t_keep = M.tod; bool w_keep = in_world; in_world = true;
        for (int pl = 0; pl < 160; pl++) {
            int x = (int)(hash4(pl, 1, 7, 3) % 6000) - 3000, z = (int)(hash4(pl, 2, 7, 3) % 1600) - 800;
            if (height_at(x, z) <= SEA + 1) continue;
            int prev = -1, us = 0;
            for (int k = 0; k < 400; k++) { M.day = (uint16_t)(3 + k / 5); M.tod = (uint32_t)((long)LK_DAY_LEN * (k * 7 % 24) / 24); us += climate_weather_at(x, z) > 96; }   /* its usual rain, of 400 hours */
            for (int d = 6; d < 70; d++) {
                int hrs = 0;                                    /* the rain seen fall here over the past 3 days, hour by hour */
                for (int h = 1; h <= 72; h += 3) { M.day = (uint16_t)(d - (h + 23) / 24); M.tod = (uint32_t)((long)LK_DAY_LEN * ((24 - h % 24) % 24) / 24); hrs += climate_weather_at(x, z) > 96; }
                M.day = (uint16_t)d; M.tod = 0;
                int v = climate_soil(x, z), lk = climate_look(x, z, 1);
                soil_hold = 0; int l0 = climate_look(x, z, 1); soil_hold = SOIL_FREE;
                n++; sum += v; big += v >= 15 || v <= -15; moved += lk != l0; sh[0][l0]++; sh[1][lk]++;
                if (hrs * 400 >= (us + 60) * 24) { wet++; wet_up += v > 0; }      /* rained 15 points of the hours over its usual */
                if (hrs == 0 && us >= 40) { dry++; dry_down += v < 0; }          /* none in 3 days where it rains a tenth of the time or more */
                if (prev >= 0) { tn++; turn += lk != prev; }
                prev = lk;
            }
        }
        M.day = d_keep; M.tod = t_keep; in_world = w_keep;
        printf("soil: mean %+.1f, past +-15 %.0f%%; the look moved by it %.0f%%; dry/lush with it %.1f/%.1f%%, without %.1f/%.1f%%; after a wet 3 days (%ld) wetter %.0f%%, after a dry 3 days (%ld) not wetter %.0f%%; a column's look turns day to day %.1f%%\n",
               (double)sum / n, 100.0 * big / n, 100.0 * moved / n, 100.0 * sh[1][LOOK_DRY] / n, 100.0 * sh[1][LOOK_LUSH] / n, 100.0 * sh[0][LOOK_DRY] / n, 100.0 * sh[0][LOOK_LUSH] / n,
               wet, 100.0 * wet_up / (wet ? wet : 1), dry, 100.0 * dry_down / (dry ? dry : 1), 100.0 * turn / (tn ? tn : 1));
        CHECK(sum <= n * 3 && sum >= -n * 3, "the soil is the land's usual on the whole (mean within 3)");
        CHECK(labs(sh[1][LOOK_DRY] - sh[0][LOOK_DRY]) * 100 <= n * 2 && labs(sh[1][LOOK_LUSH] - sh[0][LOOK_LUSH]) * 100 <= n * 2, "the climate's looks kept on the whole (dry and lush within 2 points)");
        CHECK(wet >= 50 && wet_up * 100 >= wet * 75, "3 days of rain over a place's usual leave its soil wetter (75%%+; it is the land's round about, 32 blocks)");
        CHECK(dry >= 50 && dry_down * 100 >= dry * 70, "3 dry days where it often rains leave it drier (70%%+)");
        CHECK(moved * 100 >= n * 6 && turn * 100 >= tn * 3 && turn * 100 <= tn * 15, "the look moves with the rain (6%%+ of land-days), 3-15%% of columns turn in a day (seen, not a flicker)");
    }
    printf("snow (this hemisphere, other): no clock %ld %ld, winter %ld %ld, summer %ld %ld; flowers winter %ld summer %ld; desert blooms wet %ld dry %ld\n",
           snow[0][1], snow[0][0], snow[1][1], snow[1][0], snow[2][1], snow[2][0], flw[0], flw[1], bloom[0], bloom[1]);
    CHECK(snow[1][1] * 10 > snow[0][1] * 13 && snow[2][1] * 10 < snow[0][1] * 8, "this hemisphere: more snow in winter, less in summer than the mean");
    CHECK(snow[1][0] * 10 < snow[0][0] * 8 && snow[2][0] * 10 > snow[0][0] * 13, "past an equator: the other season");
    CHECK(flw[0] * 2 < flw[1], "flowers where the year swings: fewer than half in winter");
    CHECK(bloom[0] > 20 && bloom[1] == 0, "a desert blooms in a wet year only");

    /* ---------- rivers: each seed, a 1024-block square round the start on a 2-block grid ---------- */
    long vcol = 0, vstep = 0, lcol = 0, lstep = 0, rbed = 0, rland = 0, rjoin = 0, rnear[16] = {0}, wadi = 0, wadin = 0, wadiw = 0, wadir = 0, ice = 0, icen = 0, icex = 0, deep = 0;
    {
        enum { G = 512, ST = 2 };
        static uint8_t wet[G * G];                         /* 1 sea or river, 2 a river's bed, |4 reached */
        static int q[G * G];
        for (int sd = 1; sd <= seeds; sd++) {
            world_reset((uint32_t)sd);
            int x0 = world_spawn_x() - G * ST / 2, z0 = -G * ST / 2, qn = 0;
            for (int j = 0; j < G; j++)
                for (int i = 0; i < G; i++) {
                    int x = x0 + i * ST, z = z0 + j * ST, h = height_at(x, z), bed = river_bed(x, z);
                    wet[j * G + i] = (uint8_t)(h <= SEA ? 1 + bed : 0);
                    rland += h > SEA || bed; rbed += bed; deep += bed && h == SEA - 2;
                    if (h <= SEA && (!bed || i == 0 || j == 0 || i == G - 1 || j == G - 1)) { wet[j * G + i] |= 4; q[qn++] = j * G + i; }
                }
            for (int j = 0; j < G; j += 4)                 /* steps of 2+ blocks: in a river's valley and on the land outside */
                for (int i = 0; i < G; i += 4) {
                    int x = x0 + i * ST, z = z0 + j * ST, h = coast_at(x, z), c0 = vnoise2(x, z, 7, 11);
                    if (h <= SEA && !river_bed(x, z)) continue;
                    int st = 0;
                    for (int n = 0; n < 4; n++) { int u = coast_at(x + (n == 0) - (n == 1), z + (n == 2) - (n == 3)); if (u - h >= 2 || h - u >= 2) st = 1; }
                    (void)c0;
                    if (river_cut(x, z) > 0 || river_bed(x, z)) { vcol++; vstep += st; } else if (h < SEA + 12) { lcol++; lstep += st; }
                }
            for (int k = 0; k < qn; k++) {                 /* from the sea and the square's edge, through water */
                int c = q[k], i = c % G, j = c / G, nb[4] = {c - 1, c + 1, c - G, c + G}, ok[4] = {i > 0, i < G - 1, j > 0, j < G - 1};
                for (int n = 0; n < 4; n++) if (ok[n] && (wet[nb[n]] & 3) && !(wet[nb[n]] & 4)) { wet[nb[n]] |= 4; q[qn++] = nb[n]; }
            }
            for (int c = 0; c < G * G; c++) rjoin += (wet[c] & 6) == 6;
            int f = 15;                                    /* the nearest river's bed from the start, in 64s */
            for (int r = 0; r < 15 * 64 && f == 15; r += 4)
                for (int a = 0; a < 128 && f == 15; a++)
                    if (river_bed(world_spawn_x() + (int)(r * fcos(a * 0.049f)), (int)(r * fsin(a * 0.049f)))) f = r / 64;
            rnear[f]++;
        }
        world_reset(1);                                    /* a desert's river is dry but in a wet spring; the cold's freezes under snow */
        uint8_t cl[WH];
        in_world = true; S.seasons = SEASONS_NORTH; M.start = 1 + SPRING;
        int wetd = 0;
        for (int d = 1; d <= 4 * YEAR_D && !wetd; d++) { M.day = (uint16_t)d; if (climate_shore() > 0) wetd = d; }
        for (int pass = 0; pass < 3; pass++) {
            M.day = (uint16_t)(pass == 0 ? 30 : pass == 1 ? 14 : wetd); M.tod = LK_DAY_LEN / 2;   /* deep winter (north), high summer, a wet spring */
            for (int x = -2048; x < 2048; x += 4)
                for (int z = -2048; z < 2048; z += 4) {
                    if (!river_bed(x, z)) continue;
                    int ch = coast_at(x, z);
                    gen_column(x, z, cl);
                    if (cl[SEA] != SAND && cl[SEA] != WATER && cl[SEA] != cell_of(ICE)) continue;   /* a structure's */
                    if (desert_at(x, z)) {
                        if (pass == 1 && climate_shore() <= 0) { wadin++; wadi += cl[SEA] == SAND; }
                        else if (pass == 2 && ch < SEA) { wadir++; wadiw += cl[SEA] != SAND; }   /* (a bar the coast raised is dry; a cold desert's may be ice, as the Gobi's in spring) */
                    } else if (cold_at(x, z) && pass < 2 && ch < SEA) { bool sn = snow_at(x, z); icen += sn; ice += sn && cl[SEA] == cell_of(ICE); icex += !sn && cl[SEA] == cell_of(ICE); }
                }
        }
        in_world = false; S.seasons = SEASONS_OFF;
    }
    long rvn = 0, rvn5 = 0;
    for (int k = 0; k < 16; k++) { rvn += rnear[k]; if (k < 5) rvn5 += rnear[k]; }
    printf("rivers: %.1f%% of the land, %.0f%% of beds 2 deep; %.0f%% of beds joined to the sea or beyond; nearest from a start:", 100.0 * rbed / rland, 100.0 * deep / (rbed ? rbed : 1), 100.0 * rjoin / (rbed ? rbed : 1));
    for (int k = 0; k < 16; k++) if (rnear[k]) printf(" %d-%d: %ld", k * 64, k * 64 + 63, rnear[k]);
    printf("; steps of 2+: in a valley %.1f%%, low land outside %.1f%%", 100.0 * vstep / (vcol ? vcol : 1), 100.0 * lstep / (lcol ? lcol : 1));
    printf("; a desert's dry in summer %ld of %ld, running in a wet spring %ld of %ld; the cold's frozen under snow %ld of %ld, frozen with none %ld\n", wadi, wadin, wadiw, wadir, ice, icen, icex);
    CHECK(rbed * 100 >= rland * 2 && rbed * 100 <= rland * 6, "rivers are 2-6%% of the land (real 0.6%%; one within an evening's walk)");
    CHECK(rvn5 * 6 >= rvn * 5, "a river's bed within 320 blocks of 5 starts in 6 or more");
    CHECK(rjoin * 100 >= rbed * 95 && deep == rbed, "a river's bed runs to the sea or on (95%%+, not a closed pond), 2 deep");
    CHECK(vcol >= 1000 && vstep * lcol <= 2 * lstep * vcol, "a river's valley is walked in and out: steps of 2+ at most twice the low land's");
    CHECK(wadin >= 100 && wadi == wadin && wadir >= 100 && wadiw == wadir, "a desert's river is a dry wadi but in a wet spring");
    CHECK(icen >= 100 && ice == icen && icex == 0, "a river under snow is frozen, one with none is not");
    printf("land: %.0f%% plains, %.0f%% desert, %.0f%% cold, %.0f%% forest\n", 100.0 * zn[0] / land, 100.0 * zn[1] / land, 100.0 * zn[2] / land, 100.0 * zn[3] / land);
    printf("desert share: dry belt %.0f%%, equator %.0f%%, middle %.0f%%; cold near a pole %.0f%%\n",
           100.0 * beltd / belt, 100.0 * eqd / eq, 100.0 * midd / mid, 100.0 * polec / pole);
    printf("cold: high land %.0f%%, warm lowland %.1f%%; moisture past a range %.0f, open %.0f; desert by cold %.1f%%\n",
           100.0 * hic / hi, 100.0 * lowc / lowl, (double)shm / shn, (double)nsm / nsn, 100.0 * dzc / dz);
    printf("trees per 96 cells: plains %.0f, desert %.0f, cold %.0f, forest %.0f; above the tree line %ld; all zones in reach %d of %d\n",
           (double)tr[0] / trn[0], (double)tr[1] / trn[1], (double)tr[2] / trn[2], (double)tr[3] / trn[3], abovetl, reach_ok, seeds);
    CHECK(zn[1] * 100 >= land * 10 && zn[1] * 100 <= land * 30, "desert is 10-30%% of the land");
    CHECK(zn[2] * 100 >= land * 8 && zn[2] * 100 <= land * 28, "cold is 8-28%% of the land");
    CHECK(zn[3] * 100 >= land * 10 && zn[3] * 100 <= land * 35, "forest is 10-35%% of the land");
    CHECK(zn[0] * 100 >= land * 25 && zn[0] * 100 <= land * 60, "plains are 25-60%% of the land");
    CHECK(beltd * eq > 2 * eqd * belt && beltd * mid > 2 * midd * belt, "deserts sit in the dry belt: twice their share at an equator or in the middle");
    CHECK(polec * 2 > pole, "most land near a pole is cold");
    CHECK(hic * 10 >= hi * 6, "high land is cold land (60%%+)");
    CHECK(lowc * 100 <= lowl * 3, "warm lowland is almost never cold (3%% or less)");
    CHECK(shn > 50 && shm * nsn + 30 * shn * nsn <= nsm * shn, "land past a range is 30+ drier (%ld columns)", shn);
    CHECK(dzc * 100 <= dz * 5, "a desert by the cold is rare (5%% or less)");
    CHECK(tr[3] * trn[0] > tr[0] * trn[3] && tr[1] == 0 && abovetl == 0, "forests hold the most trees, deserts none, none above the tree line");
    CHECK(cross > 20 && flips * 2 >= cross * 5, "a desert's rim is a belt: 2.5+ changes of ground for each crossing of its climate's line (a line: 1)");
    CHECK(near && nearx * 100 >= near * 15 && nearx * 100 <= near * 50, "within 8 blocks of a desert's line, 15-50%% of the ground is the other side's");
    CHECK(farx * 100 <= far, "past 40 blocks from the line, the ground is the zone's (all but 1%%: where the climate changes slowly the belt is wider)");
    CHECK(dzone && labs(sand - dzone) * 100 <= dzone * 8, "the belt takes as much sand as it gives (within 8%%)");
    CHECK(reach_ok == seeds,"every zone within 1200 blocks of every start");
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
