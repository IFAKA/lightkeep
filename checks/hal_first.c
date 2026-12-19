/*
 * hal_first.c - the first 10 minutes (PLAN 19.8 step 9, part A: the start spot and the first dusk).
 *
 *   start  over NSEEDS lands (a new survival world each, the game's own start): wood of a tree within 8 blocks and in view (the
 *          player faces it), exposed stone (a face open to air) within 24, exposed coal (the land's torch fuel) within 24, food (a
 *          ripe apple on a leaf, or a mushroom) within 24, and the first dusk at minute 7-9. min / median / max are printed; a land
 *          outside a band is named and the check fails.
 *   bot    a naive player per land: it turns on the spot until a thing it needs is in view (an eye ray reaches it), walks to it and digs
 *          it, and uses what it holds: log -> planks -> sticks -> table (placed) -> wooden pick -> stone -> coal -> torch (placed).
 *          It reads no map. The game's own goals (G_LOG, G_TABLE, G_PICK1, G_STONE, G_TORCH) stamp each first; the median minute of
 *          each is printed against the table of PLAN 19.8. A land it cannot finish is named.
 *
 * usage: build/first [NSEEDS [BOTSEEDS]]   (exit 1 when a start band fails; the bot's times are reported, not banded)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
static void shot(const char *dir, int k)                   /* FIRST_SHOT=dir: the first view of the first lands, as PPM */
{
    char path[256];
    snprintf(path, sizeof path, "%s/first%d.ppm", dir, k);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define FMIN (60.0f * TARGET_FPS)
#define RANGE 24
#define TREE_BAND 8.0f
#define STONE_BAND 24.0f
#define FUEL_BAND 24.0f
#define FOOD_BAND 24.0f
#define DUSK_LO 7.0f
#define DUSK_HI 9.0f
#define HALF_FOV 0.6f       /* radians either side of the facing the 320x240 view shows (about 70 degrees across) */
#define MAXN 400

static bool open_face(int x, int y, int z)
{
    static const int8_t n[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for (int i = 0; i < 6; i++) if (get(x + n[i][0], y + n[i][1], z + n[i][2]) == AIR) return true;
    return false;
}

static float wrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }

/* does the eye's ray to the middle of (tx,ty,tz) meet that block first? */
static bool sees(int tx, int ty, int tz)
{
    float ex = P.x, ey = P.y + 1.6f, ez = P.z, dx = (float)tx + 0.5f - ex, dy = (float)ty + 0.5f - ey, dz = (float)tz + 0.5f - ez;
    int n = (int)(sqrtf(dx * dx + dy * dy + dz * dz) / 0.08f) + 1;
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n;
        int x = ffloor(ex + dx * t), y = ffloor(ey + dy * t), z = ffloor(ez + dz * t), b = get(x, y, z);
        if (x == tx && y == ty && z == tz) return true;
        if (b != AIR && b != WATER && !(b >= FLOWER_R && b <= FLOWER_W) && b != SAPLING && b != TORCH) return false;
    }
    return true;
}

enum { W_LOG, W_STONE, W_COAL, W_FOOD };
static bool is_want(int w, int b, int x, int y, int z)
{
    switch (w) {
    case W_LOG: return b == LOG || b == LOG_X || b == LOG_Z;
    case W_STONE: return b == STONE && open_face(x, y, z);
    case W_COAL: return b == COAL_ORE && open_face(x, y, z);
    default: return b == LEAVES ? leaf_apple(x, y, z) : is_mushroom(b, x, z);
    }
}

/* the nearest block wanted, from the eye (999: none). view: inside the cone the player faces, and seen by the eye's ray */
static float nearest(int w, bool view, int *bx, int *by, int *bz)
{
    float ex = P.x, ey = P.y + 1.6f, ez = P.z, best = 999;
    int px = ffloor(P.x), pz = ffloor(P.z);
    struct { float d; int x, y, z; } c[48];
    int nc = 0;
    for (int dz = -RANGE; dz <= RANGE; dz++) for (int dx = -RANGE; dx <= RANGE; dx++) {
        int x = px + dx, z = pz + dz;
        if (!in_window(x, z)) continue;
        if (view && dx * dx + dz * dz > 2 && fabsf(wrap(atan2f((float)z + 0.5f - ez, (float)x + 0.5f - ex) - P.yaw)) > HALF_FOV) continue;
        int g = ffloor(P.y), lo = g - 17 < 1 ? 1 : g - 17, hi = g + 16 > WH ? WH : g + 16;
        for (int y = lo; y < hi; y++) {
            int b = get(x, y, z);
            if (b == AIR || b == WATER || b == GRASS || b == DIRT || b == SAND) continue;
            if (!is_want(w, b, x, y, z)) continue;
            float fx = (float)x + 0.5f - ex, fy = (float)y + 0.5f - ey, fz = (float)z + 0.5f - ez, d = sqrtf(fx * fx + fy * fy + fz * fz);
            if (d > (float)RANGE) continue;
            if (nc == 48 && d >= c[47].d) continue;
            int i = nc < 48 ? nc++ : 47;
            c[i].d = d; c[i].x = x; c[i].y = y; c[i].z = z;
            for (; i > 0 && c[i].d < c[i - 1].d; i--) { float td = c[i].d; int a = c[i].x, bb = c[i].y, cc = c[i].z;
                c[i].d = c[i-1].d; c[i].x = c[i-1].x; c[i].y = c[i-1].y; c[i].z = c[i-1].z; c[i-1].d = td; c[i-1].x = a; c[i-1].y = bb; c[i-1].z = cc; }
        }
    }
    for (int i = 0; i < nc; i++) {
        if (view && !sees(c[i].x, c[i].y, c[i].z)) continue;
        best = c[i].d; *bx = c[i].x; *by = c[i].y; *bz = c[i].z;
        break;
    }
    return best;
}

/* ---------- the naive bot ---------- */

enum { F_LOG, F_TABLE, F_PICK, F_STONE, F_TORCH, NFIRST };
static const int goal_bit[NFIRST] = {G_LOG, G_TABLE, G_PICK1, G_STONE, G_TORCH};
static const char *const fname[NFIRST] = {"wood", "table", "wood pick", "stone", "torch"};
static const float table_end[NFIRST] = {1, 3, 5, 5, 7};   /* PLAN 19.8: 0-1 wood, 1-3 planks/sticks/table, 3-5 pick then stone, 5-7 torches */

static bool make(int out)
{
    for (int r = 0; r < nrecipes; r++) if (recipes[r].out == out) {
        if (!can_craft(r)) return false;
        craft(r); craft_goals(out);
        return true;
    }
    return false;
}
static int slot_of(int id) { for (int i = 0; i < 9; i++) if (P.inv[i].id == id && P.inv[i].n) return i; return -1; }

typedef struct { float t[NFIRST]; int reached; } bot_t;

static bot_t bot(uint32_t seed, int maxf)
{
    bot_t r; for (int i = 0; i < NFIRST; i++) r.t[i] = -1; r.reached = 0;
    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    int tx = 0, ty = 0, tz = 0, spin = 0, walk = 0, still = 0, tabled = 0, torched = 0, tick = 0, collect = 0;
    float lx = P.x, lz = P.z;
    bool have = false;
    for (int f = 0; f < maxf; f++) {
        P.hp = 20; P.food = 20;
        for (int i = 0; i < NFIRST; i++) if (r.t[i] < 0 && (M.goals >> goal_bit[i] & 1)) { r.t[i] = (float)f / FMIN; r.reached++; }
        if (r.t[F_TORCH] >= 0) break;
        input_t in; memset(&in, 0, sizeof in);
        if (!tabled && inv_count(TABLE) == 0 && inv_count(LOG) >= 3) {   /* wood for a table and a pick: planks, sticks, table */
            while (make(PLANKS) && inv_count(PLANKS) < 12) ;
            make(I_STICK); make(I_STICK); make(TABLE);
        }
        if (inv_count(TABLE) && !tabled) {                 /* put it down on the ground in front */
            P.pitch = -0.9f; P.sel = slot_of(TABLE); in.held |= (tick++ & 1) ? 0 : BTN_L;
            runner_sim(in);
            if (inv_count(TABLE) == 0) tabled = 1;
            continue;
        }
        if (tabled && inv_count(I_PICK1) == 0 && !(M.goals >> G_PICK1 & 1)) {   /* use the table: walk is not needed, it is within reach */
            make(I_PICK1);
            if (inv_count(I_PICK1) == 0) { /* planks or sticks short: more wood */ make(PLANKS); make(I_STICK); make(I_PICK1); }
        }
        int want = !(M.goals >> G_PICK1 & 1) ? W_LOG : (!(M.goals >> G_STONE & 1) ? W_STONE : W_COAL);
        if (inv_count(I_COAL) && !torched && !inv_count(TORCH)) { make(I_STICK); make(TORCH); }
        if (inv_count(TORCH) && !torched) {
            P.pitch = -0.9f; P.sel = slot_of(TORCH); in.held |= (tick++ & 1) ? 0 : BTN_L;
            runner_sim(in);
            if (M.goals >> G_TORCH & 1) torched = 1;
            continue;
        }
        if (want != W_LOG && slot_of(I_PICK1) >= 0) P.sel = slot_of(I_PICK1);
        if (want == W_LOG && slot_of(LOG) < 0) P.sel = P.sel;   /* hand: logs break by hand */
        if (have && (!is_want(want, get(tx, ty, tz), tx, ty, tz))) { have = false; collect = 60; }
        if (collect > 0) {                                  /* the block broke: step onto where it was to pick the drop up */
            collect--;
            float fx = (float)tx + 0.5f - P.x, fz = (float)tz + 0.5f - P.z;
            P.yaw = atan2f(fz, fx); P.pitch = 0;
            if (fx * fx + fz * fz > 0.25f) in.ly = 127;
            if (get(ffloor(P.x + cosf(P.yaw) * 0.8f), ffloor(P.y + 0.3f), ffloor(P.z + sinf(P.yaw) * 0.8f)) != AIR) in.held |= BTN_A;
            runner_sim(in);
            continue;
        }
        if (!have && f % 5 == 0) { float d = nearest(want, true, &tx, &ty, &tz); have = d < 998; }
        if (!have) {                                        /* look around; after a full turn walk on and turn again */
            P.pitch = -0.15f;
            if (spin < 55) { P.yaw += 0.12f; spin++; }
            else { in.ly = 127; if (++walk > 60) { walk = 0; spin = 0; P.yaw += 1.9f; } }
            if (get(ffloor(P.x + cosf(P.yaw)), ffloor(P.y + 0.3f), ffloor(P.z + sinf(P.yaw))) != AIR) in.held |= BTN_A;
        } else {
            float fx = (float)tx + 0.5f - P.x, fy = (float)ty + 0.5f - (P.y + 1.6f), fz = (float)tz + 0.5f - P.z;
            float dh = sqrtf(fx * fx + fz * fz), d3 = sqrtf(dh * dh + fy * fy);
            spin = 0; walk = 0;
            P.yaw = atan2f(fz, fx); P.pitch = atan2f(fy, dh < 0.01f ? 0.01f : dh);
            if (d3 > 3.4f) {
                in.ly = 127;
                if (get(ffloor(P.x + cosf(P.yaw) * 0.8f), ffloor(P.y + 0.3f), ffloor(P.z + sinf(P.yaw) * 0.8f)) != AIR) in.held |= BTN_A;
                if (fabsf(P.x - lx) + fabsf(P.z - lz) < 0.01f) { if (++still > 30) { P.yaw += 1.0f; have = false; spin = 40; still = 0; } } else still = 0;
            } else in.held |= BTN_R;
        }
        lx = P.x; lz = P.z;
        runner_sim(in);
    }
    return r;
}

/* ---------- the start of a land ---------- */

static int cmpf(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }

int main(int argc, char **argv)
{
    int N = argc > 1 ? atoi(argv[1]) : 50, NB = argc > 2 ? atoi(argv[2]) : 20, fails = 0;
    if (N > MAXN) N = MAXN;
    if (NB > N) NB = N;
    runner_init();
    static float v[6][MAXN];
    int ed_lands = 0, ed_max = 0, ed_sum = 0;
    static const char *nm[6] = {"tree (any)", "tree in view", "stone", "fuel (coal)", "food", "dusk minute"};
    static const float lo[6] = {0, 0, 0, 0, 0, DUSK_LO}, hi[6] = {TREE_BAND, TREE_BAND, STONE_BAND, FUEL_BAND, FOOD_BAND, DUSK_HI};
    for (int k = 0; k < N; k++) {
        uint32_t seed = 7000u + 131u * (uint32_t)k;
        chosen_seed = seed;
        start_world(1, MODE_SURVIVAL);
        if (getenv("FIRST_SHOT") && k < 4) { input_t z; memset(&z, 0, sizeof z); for (int i = 0; i < 20; i++) runner_step(z); shot(getenv("FIRST_SHOT"), k); }
        int bx, by, bz;
        float q[6] = { nearest(W_LOG, false, &bx, &by, &bz), nearest(W_LOG, true, &bx, &by, &bz), nearest(W_STONE, false, &bx, &by, &bz),
                       nearest(W_COAL, false, &bx, &by, &bz), nearest(W_FOOD, false, &bx, &by, &bz),
                       (float)(night_start() - (int)M.tod) / FMIN };
        for (int i = 0; i < 6; i++) v[i][k] = q[i];
        if (nedits > 0) { ed_lands++; ed_sum += nedits; if (nedits > ed_max) ed_max = nedits; }
        for (int i = 1; i < 6; i++) if (q[i] < lo[i] || q[i] > hi[i]) { fails++; printf("seed %u: %s %.1f outside %.0f-%.0f (start x %d)\n", seed, nm[i], q[i], lo[i], hi[i], world_spawn_x()); }
    }
    printf("start of %d lands (blocks from the eye; band in brackets):\n", N);
    for (int i = 0; i < 6; i++) { qsort(v[i], (size_t)N, sizeof(float), cmpf); printf("  %-13s min %6.1f  median %6.1f  max %6.1f   [%.0f-%.0f]\n", nm[i], v[i][0], v[i][N / 2], v[i][N - 1], lo[i], hi[i]); }

    printf("  edits the start makes: %d of %d lands, %d at most, %d on average over those (6 B each in the save)\n", ed_lands, N, ed_max, ed_lands ? ed_sum / ed_lands : 0);

    static float bt[NFIRST][MAXN];
    int nr[NFIRST] = {0}, maxf = (int)(DUSK_HI * FMIN);
    for (int k = 0; k < NB; k++) {
        uint32_t seed = 7000u + 131u * (uint32_t)k;
        bot_t b = bot(seed, maxf);
        for (int i = 0; i < NFIRST; i++) if (b.t[i] >= 0) bt[i][nr[i]++] = b.t[i];
        if (b.t[F_TORCH] < 0) printf("bot seed %u: %d of %d firsts, stopped after %s\n", seed, b.reached, NFIRST, b.reached ? fname[b.reached - 1] : "nothing");
    }
    printf("bot on %d lands (until the torch or minute %.0f): minute of each first\n", NB, DUSK_HI);
    for (int i = 0; i < NFIRST; i++) {
        float med = -1, p90 = -1;
        if (nr[i]) { qsort(bt[i], (size_t)nr[i], sizeof(float), cmpf); med = bt[i][nr[i] / 2]; p90 = bt[i][nr[i] * 9 / 10]; }
        printf("  %-10s %2d of %2d  median %5.1f  90%% by %5.1f   table: by minute %.0f\n", fname[i], nr[i], NB, med, p90, table_end[i]);
    }
    printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
