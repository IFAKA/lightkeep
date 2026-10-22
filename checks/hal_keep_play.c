/*
 * hal_keep_play.c - keeps through the real path (keeps.c): the site's numbers show while a BEACON is
 * held; placing one opens FOUND KEEP; founding pays the shown cost (the bag first, then the stores)
 * and is refused without it; the tier rises with each keep; a WATCH keeps Glooms away in its light;
 * the night's danger rises with the distance from a hub; land a keep holds is shared, not counted
 * twice; a GRANARY doubles its land's crops; a ROAD takes a quarter off the next keep near it; each
 * land yields into its keep at dawn and A on the beacon takes it; keeps survive a save; creative
 * shows nothing. It also prints the median site (the calibration of keeps.c's RATE against DAY_MED).
 * Every frame is checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/keeps   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

/* a town's land as made now (climate.c's cover): flowers and young trees in 20 blocks of (cx, cz); grassy tops in 4
 * blocks of a nest, and how many of them died to bare dirt */
static int green(int cx, int cz)
{
    uint8_t c[WH];
    int n = 0;
    for (int z = cz - 20; z <= cz + 20; z++)
        for (int x = cx - 20; x <= cx + 20; x++) {
            if ((x - cx) * (x - cx) + (z - cz) * (z - cz) > 400) continue;
            int h = height_at(x, z);
            if (h <= SEA || h >= WH - 2) continue;
            gen_column(x, z, c);
            n += (c[h + 1] >= FLOWER_R && c[h + 1] <= FLOWER_W) || (c[h + 1] == SAPLING && tree_stage_at(x, z) < 0);   /* (not a wild tree's own) */
        }
    return n;
}
static void bare(int nx, int nz, int *tops, int *dirt)
{
    uint8_t c[WH];
    for (int z = nz - 4; z <= nz + 4; z++)
        for (int x = nx - 4; x <= nx + 4; x++) {
            if ((x - nx) * (x - nx) + (z - nz) * (z - nz) > 16) continue;
            int h = height_at(x, z);
            if (h <= SEA || h >= WH - 2) continue;
            gen_column(x, z, c);
            *tops += c[h] == GRASS || c[h] == DIRT;
            *dirt += c[h] == DIRT;
        }
}

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        mismatches++;
        int x0 = SCREEN_W, y0 = SCREEN_H, x1 = -1, y1 = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (ref[i] != lcd[i]) { int x = i % SCREEN_W, y = i / SCREEN_W; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        printf("mismatch at frame %d: %d,%d..%d,%d (screen %d)\n", frames, x0, y0, x1, y1, scr);
        memcpy(lcd, ref, sizeof lcd);
    }
}
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); idle(2); }

static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; }
static int ground(int x, int z) { return colh_at(x, z); }
static void go(int x, int z) { stand((float)x + 0.5f, (float)ground(x, z), (float)z + 0.5f); world_load(P.x, P.z); idle(7); stand((float)x + 0.5f, (float)ground(x, z), (float)z + 0.5f); idle(2); }
static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}
static void hold(int id) { P.inv[0].id = (uint8_t)id; P.inv[0].n = 1; P.sel = 0; }
static void shot(const char *name)                         /* KEEPS_SHOTS=dir: the screen, as a PPM */
{
    const char *d = getenv("KEEPS_SHOTS");
    if (!d) return;
    char p[256];
    snprintf(p, sizeof p, "%s/%s.ppm", d, name);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 63) << 2), (unsigned char)((c & 31) << 3)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* Places a BEACON on the ground two blocks east of where the player stands: the real use path. */
static bool place_beacon(int *bx, int *by, int *bz)
{
    int x = ffloor(P.x) + 2, z = ffloor(P.z), y = ground(x, z);
    for (int dy = 0; dy < 4; dy++) set_block(x, y + dy, z, AIR);   /* (open sky above it) */
    hold(BEACON);
    idle(2);
    aim_at((float)x + 0.5f, (float)y - 0.02f, (float)z + 0.5f);
    tap(BTN_L);
    *bx = x; *by = y; *bz = z;
    return get(x, y, z) == BEACON;
}
static void press_on(int x, int y, int z) { aim_at((float)x + 0.5f, (float)y + 0.5f, (float)z + 0.5f); tap(BTN_L); }
static void back_to_play(void) { for (int i = 0; i < 6 && scr != SC_PLAY; i++) tap(BTN_B); }
static void stock(int n) { for (int r = 0; r < NKR; r++) inv_add(keep_res_item[r], n); }

static int cell6(int v) { return v >= 0 ? v / 6 : -((5 - v) / 6); }   /* the 6-block tree cell */

int main(void)
{
    runner_init();
    idle(3);
    chosen_seed = 5151;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NORMAL;
    idle(3);

    /* ---------- the calibration: the median site, against keeps.c's DAY_MED {4, 12, 2, 4} ---------- */
    static const int day_med[NKR] = {4, 12, 2, 4};
    int v[NKR][201];
    uint32_t h = 12345;
    for (int i = 0; i < 201; i++) {
        h = h * 1103515245u + 12345u; int x = (int)(h >> 8) % 2000 - 1000;
        h = h * 1103515245u + 12345u; int z = (int)(h >> 8) % 2000 - 1000;
        uint16_t s[NKR];
        keep_site(x, z, s, NULL);
        for (int r = 0; r < NKR; r++) v[r][i] = s[r];
    }
    printf("median site a day:");
    for (int r = 0; r < NKR; r++) {
        qsort(v[r], 201, sizeof(int), cmp);
        printf(" %d %s (%d-%d)", v[r][100], keep_res_name[r], v[r][50], v[r][150]);
        CHECK(v[r][100] * 2 >= day_med[r] && v[r][100] <= day_med[r] * 2, "the median %s is near DAY_MED (%d, want %d)", keep_res_name[r], v[r][100], day_med[r]);
        CHECK(r == KR_ORE || v[r][150] > v[r][50], "sites differ in %s (the quartiles %d, %d)", keep_res_name[r], v[r][50], v[r][150]);   /* (ore is in every column: it barely varies) */
    }
    printf("\n");

    /* ---------- holding a BEACON: the site here ---------- */
    int sx = ffloor(M.sx), sz = ffloor(M.sz);
    go(sx, sz);
    for (int i = 0; i < INV_N; i++) P.inv[i].id = 0, P.inv[i].n = 0;
    hold(BEACON);
    idle(4);
    char l[3][48];
    int col;
    uint16_t here[NKR];
    int sh;
    CHECK(keep_hud(l, &col), "holding a BEACON shows the site");
    keep_site(ffloor(P.x), ffloor(P.z), here, &sh);
    char want[48];
    snprintf(want, sizeof want, "A DAY HERE: %d LOG %d COBBLE %d IRON %d WHEAT", here[0], here[1], here[2], here[3]);
    CHECK(!strcmp(l[0], want), "its numbers: %s", l[0]);
    CHECK(sh == 0 && strstr(l[1], "HELD BY YOUR TOWNS: 0%"), "no keep holds it yet: %s", l[1]);
    printf("site: %s / %s / %s\n", l[0], l[1], l[2]);
    shot("keeps-1-site");
    P.sel = 1; idle(3);
    CHECK(!keep_hud(l, &col), "nothing shows with another item in hand");

    /* ---------- placing it opens FOUND KEEP; nothing in the bag: refused ---------- */
    int bx, by, bz;
    CHECK(place_beacon(&bx, &by, &bz), "the beacon is placed");
    CHECK(scr == SC_KEEP, "placing it opens FOUND KEEP (screen %d)", scr);
    idle(10); shot("keeps-2-found-poor");
    tap(BTN_A);
    CHECK(scr == SC_KEEP && keeps_n() == 0, "not enough: nothing founded");
    tap(BTN_B);
    CHECK(scr == SC_PLAY && get(bx, by, bz) == BEACON && keep_at(bx, by, bz) < 0, "B: later; the beacon waits, not founded");

    /* ---------- with the cost: A on the beacon, WATCH, founded; the cost paid exactly ---------- */
    stock(400);
    uint16_t c1[NKR];
    keep_cost(KD_WATCH, bx, bz, c1);
    int before[NKR];
    for (int r = 0; r < NKR; r++) before[r] = inv_count(keep_res_item[r]);
    int green0 = green(bx, bz);
    press_on(bx, by, bz);
    CHECK(scr == SC_KEEP, "A on a beacon not founded: FOUND KEEP (screen %d)", scr);
    idle(10); shot("keeps-3-found");
    tap(BTN_A);
    CHECK(scr == SC_PLAY && keeps_n() == 1 && keep_at(bx, by, bz) >= 0, "the WATCH is founded");
    const keep_t *k1 = keep_get(keep_at(bx, by, bz));
    CHECK(k1 && k1->kind == KD_WATCH, "it is a WATCH");
    if (k1) {   /* the land answers (climate.c): a town's tended, greener than it was; its nests' dead to bare dirt; both
                 * grow over its first season (TEND_D dawns), from the beacon and the nests out */
        int green1 = green(bx, bz), tops = 0, dirt = 0, tops1 = 0, dirt1 = 0;
        for (int s = 0; s < 4; s++) { int nx, nz; dark_nest_xz(k1, s, &nx, &nz); bare(nx, nz, &tops1, &dirt1); }
        CHECK(keep_grown(k1) == 0, "a new town's land has not grown (%d days)", keep_grown(k1));
        int stores[NKR]; for (int r = 0; r < NKR; r++) stores[r] = k1->store[r];
        for (int d = 0; d < TEND_D; d++) keeps_dawn();
        for (int r = 0; r < NKR; r++) ((keep_t *)k1)->store[r] = (uint16_t)stores[r];   /* (the dawns' yields: not this test's) */
        int green2 = green(bx, bz);
        for (int s = 0; s < 4; s++) { int nx, nz; dark_nest_xz(k1, s, &nx, &nz); bare(nx, nz, &tops, &dirt); }
        printf("town land: %d flowers and young trees before, %d founded, %d a season on; nests: %d of %d grassy tops bare, then %d of %d\n",
               green0, green1, green2, dirt1, tops1, dirt, tops);
        CHECK(green1 > green0 && green1 * 2 < green0 + green2, "founded, only round its beacon is greener (%d -> %d, of %d grown)", green0, green1, green2);
        CHECK(keep_grown(k1) == TEND_D, "a season of dawns grows it (%d days)", keep_grown(k1));
        CHECK(green2 >= green0 + 50, "a town's land is greener: 50+ more (the model: 8 in 128 more flowers and 6 in 256 more young trees on its open tops; %d -> %d)", green0, green2);
        CHECK(dirt1 * 3 < dirt * 2, "its nests' bare land spreads (%d -> %d)", dirt1, dirt);
        CHECK(tops >= 20 && dirt * 10 >= tops * 9, "its nests' land is bare dirt (%d of %d)", dirt, tops);
    }
    for (int r = 0; r < NKR; r++)
        CHECK(before[r] - inv_count(keep_res_item[r]) == c1[r], "paid the shown %s (%d, shown %d)", keep_res_name[r], before[r] - inv_count(keep_res_item[r]), c1[r]);
    CHECK(c1[KR_STONE] && c1[KR_ORE] && !c1[KR_WOOD] && !c1[KR_CROP], "a WATCH costs stone and ore");
    {   /* the first town's nearest mouth comes with an old pit (a trap shown, PLAN.md learned by playing), and each
         * trail is worn in GRAVEL from its nest to 2 short of the mouth once the dark's tick has run */
        static const int sx[4] = { 0, 1, 0, -1 }, sz[4] = { -1, 0, 1, 0 };
        int best = 0; float bd = 1e9f;
        for (int s = 0; s < 4; s++) {
            float dx = (float)(k1->x + sx[s] * DK_TOWN_R) + 0.5f - P.x, dz = (float)(k1->z + sz[s] * DK_TOWN_R) + 0.5f - P.z;
            if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = s; }
        }
        int mx = k1->x + sx[best] * DK_TOWN_R, mz = k1->z + sz[best] * DK_TOWN_R, h = height_at(mx, mz);
        CHECK(get(mx, h + 1, mz) != AIR || (get(mx, h, mz) == AIR && get(mx, h - 1, mz) == AIR),
              "the first town: its nearest (%s) mouth's middle is an old pit, 2 deep", dark_side_name[best]);
        idle(61);
        int worn = 0;
        for (int s = 0; s < 4; s++) for (int t = DK_TOWN_R + 2; t < DK_TOWN_R + 12; t++) {
            int x = k1->x + sx[s] * t, z = k1->z + sz[s] * t;
            worn += get(x, height_at(x, z), z) == GRAVEL;
        }
        CHECK(worn >= 10, "the trails are worn in GRAVEL toward the mouths (%d of 40 cells)", worn);
    }

    /* the tier: the next costs twice the first */
    uint16_t c2[NKR];
    keep_cost(KD_WATCH, bx + 200, bz, c2);
    CHECK(abs(c2[KR_STONE] - 2 * c1[KR_STONE]) <= 1 && abs(c2[KR_ORE] - 2 * c1[KR_ORE]) <= 1, "keep 2 costs 2x (%d, %d after %d, %d)", c2[KR_STONE], c2[KR_ORE], c1[KR_STONE], c1[KR_ORE]);

    /* ---------- a WATCH's light: no Glooms; farther out, the danger number rises ---------- */
    CHECK(keep_watched((float)bx + 90, (float)bz) && !keep_watched((float)bx + 110, (float)bz), "a WATCH lights 96 blocks");
    CHECK(keep_danger_add((float)bx, (float)bz) == 0 && keep_danger_add((float)bx + 300, (float)bz) >= 3, "the night's danger rises with the distance (+%d at 300)", keep_danger_add((float)bx + 300, (float)bz));
    M.tod = LK_DAY_LEN * 3 / 4;
    int gl = 0, out = 0;
    for (int t = 0; t < 1500; t++) {
        step(0);
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_GLOOM && !mobs[i].pet && !mobs[i].pad3) gl++;   /* (a town's own night is the dark's: its raiders count apart) */
    }
    CHECK(gl == 0 && director_danger(&out) == 0, "a night in the WATCH's light: no Gloom came (%d), the HUD's cap is 0", gl);

    /* ---------- dawn: the land yields into it; A on its beacon takes it ---------- */
    uint16_t y1[NKR];
    keep_yield(KD_WATCH, k1->site, y1);
    int dn0, dh0, dn1, dh1; float dl, dc;
    dark_book_sums(&dn0, &dh0, &dl, &dc);
    M.tod = LK_DAY_LEN - 2;
    idle(4);
    dark_book_sums(&dn1, &dh1, &dl, &dc);
    int days = 1 + (dn1 > dn0 ? (dh1 > dh0 ? 3 : 1) : 0);   /* a day of its land, and what the dark's night paid (siege.c) */
    printf("the first night at the WATCH: %s\n", dn1 > dn0 ? (dh1 > dh0 ? "held" : "lost") : "no dark");
    for (int r = 0; r < NKR; r++) y1[r] = (uint16_t)(y1[r] * days);
    for (int r = 0; r < NKR; r++) CHECK(k1->store[r] == y1[r], "dawn: its %s store is a day of its land and the night's pay (%d, want %d)", keep_res_name[r], k1->store[r], y1[r]);
    hold(BEACON);                                          /* (over whatever slot 0 held: counted after) */
    for (int r = 0; r < NKR; r++) before[r] = inv_count(keep_res_item[r]);
    press_on(bx, by, bz);
    for (int r = 0; r < NKR; r++) CHECK(inv_count(keep_res_item[r]) - before[r] == y1[r] && k1->store[r] == 0, "A on it: its %s into the bag (%d of %d, %d left)", keep_res_name[r], inv_count(keep_res_item[r]) - before[r], y1[r], k1->store[r]);
    back_to_play();

    /* ---------- a second keep next to it: the land it holds is shared, not counted twice ---------- */
    go(bx + 12, bz);
    uint16_t s2[NKR];
    int sh2;
    keep_site(ffloor(P.x) + 2, ffloor(P.z), s2, &sh2);
    CHECK(sh2 >= 30, "next to the WATCH: %d%% of the land is held", sh2);
    int b2x, b2y, b2z;
    CHECK(place_beacon(&b2x, &b2y, &b2z) && scr == SC_KEEP, "a second beacon: FOUND KEEP");
    tap(BTN_DOWN);                                         /* GRANARY */
    tap(BTN_A);
    int k2i = keep_at(b2x, b2y, b2z);
    const keep_t *k2 = keep_get(k2i);
    CHECK(keeps_n() == 2 && k2 && k2->kind == KD_GRANARY, "keep 2: a GRANARY");
    uint16_t y2[NKR];
    if (k2) {
        keep_yield(KD_GRANARY, k2->site, y2);
        CHECK(y2[KR_CROP] == 2 * k2->site[KR_CROP] && y2[KR_WOOD] == k2->site[KR_WOOD], "a GRANARY doubles its crops only (%d of %d)", y2[KR_CROP], k2->site[KR_CROP]);
        CHECK(k2->site[KR_STONE] <= s2[KR_STONE] + 1, "its land is what the WATCH does not hold");
    }

    /* ---------- a ROAD: the next keep near it a quarter off ---------- */
    go(bx + 150, bz);
    int b3x, b3y, b3z;
    CHECK(place_beacon(&b3x, &b3y, &b3z) && scr == SC_KEEP, "a third beacon");
    tap(BTN_UP);                                           /* (up from WATCH: ROAD, the last) */
    tap(BTN_A);
    CHECK(keeps_n() == 3 && keep_get(keep_at(b3x, b3y, b3z)) && keep_get(keep_at(b3x, b3y, b3z))->kind == KD_ROAD, "keep 3: a ROAD");
    uint16_t near[NKR], far[NKR];
    keep_cost(KD_MINE, b3x + 40, b3z, near);
    keep_cost(KD_MINE, b3x + 400, b3z + 400, far);
    CHECK(abs(near[KR_WOOD] * 4 - far[KR_WOOD] * 3) <= 4 && near[KR_WOOD] < far[KR_WOOD], "near the ROAD a MINE costs 25%% less (%d, far %d)", near[KR_WOOD], far[KR_WOOD]);

    /* ---------- the KEEPS tab: PAUSE > PLAN, R ---------- */
    back_to_play();
    tap(BTN_START);
    CHECK(scr == SC_PAUSE, "pause");
    tap(BTN_DOWN); tap(BTN_A);
    CHECK(scr == SC_GOALS, "PLAN opens");
    tap(BTN_R);
    idle(12); shot("keeps-4-tab");
    tap(BTN_DOWN);
    tap(BTN_B);
    CHECK(scr == SC_PAUSE, "back from KEEPS");
    back_to_play();
    tap(BTN_B);

    /* ---------- saved and loaded ---------- */
    int store_before = k1->store[KR_STONE];
    CHECK(save_world(1), "saved");
    start_world(1, -1);
    idle(4);
    CHECK(keeps_n() == 3, "after a reload: 3 keeps (%d)", keeps_n());
    int a = keep_at(bx, by, bz);
    CHECK(a >= 0 && keep_get(a)->kind == KD_WATCH && keep_get(a)->store[KR_STONE] == store_before, "the WATCH and its store kept");

    /* ---------- the dark: a night at a town (siege.c, PLAN.md section 4) ---------- */
    {
        int r3 = keep_at(b3x, b3y, b3z);
        const keep_t *k = keep_get(r3);
        static const int sx[4] = { 0, 1, 0, -1 }, sz[4] = { -1, 0, 1, 0 };
        tally_begin();
        M.tod = (uint32_t)(night_start() + 600);           /* dusk: dark, so only torches light a mouth */
        update_sky();
        go(b3x + 2, b3z + 2);
        P.inv[0] = (slot_t){0, 0, 0};
        idle(2);
        /* each mouth: 3 columns across the trail, DK_TOWN_R out; ground as made, cleared, then each defence built */
        for (int s = 0; s < 4; s++)
            for (int o = -1; o <= 1; o++) {
                int x = k->x + sx[s] * DK_TOWN_R + (sx[s] ? 0 : o), z = k->z + sz[s] * DK_TOWN_R + (sz[s] ? 0 : o), y0 = height_at(x, z) + 1;
                set_block(x, y0 - 1, z, DIRT);
                for (int y = y0; y <= y0 + 3; y++) set_block(x, y, z, AIR);
                for (int u = -3; u <= 3; u++) for (int v = -3; v <= 3; v++) for (int y = y0 - 2; y <= y0 + 3; y++)
                    if (get(x + u, y, z + v) == WATER) set_block(x + u, y, z + v, STONE);   /* a lake by the trail: dammed */
            }
        idle(2);
        for (int s = 0; s < 4; s++) CHECK(dark_mouth(k, s) == DEF_OPEN, "a cleared mouth is OPEN (%s: %s)", dark_side_name[s], dark_def_name[dark_mouth(k, s)]);
        int want[4] = { DEF_WALL, DEF_WATER, DEF_LIGHT, DEF_OPEN };   /* west: a lit trap, an open mouth (stage 3) */
        for (int s = 0; s < 3; s++)
            for (int o = -1; o <= 1; o++) {
                int x = k->x + sx[s] * DK_TOWN_R + (sx[s] ? 0 : o), z = k->z + sz[s] * DK_TOWN_R + (sz[s] ? 0 : o), y0 = height_at(x, z) + 1;
                if (want[s] == DEF_WALL) { set_block(x, y0, z, STONE); set_block(x, y0 + 1, z, STONE); }
                if (want[s] == DEF_WATER) set_block(x, y0 - 1, z, WATER);   /* a ditch a block deep: it stays */
                if (want[s] == DEF_LIGHT && o == 0) set_block(x - sx[s], y0, z - sz[s], TORCH);
            }
        {   /* the west trap: its middle dug 2 deep, lined with stone, a torch beside it */
            int x = k->x - DK_TOWN_R, z = k->z, y0 = height_at(x, z) + 1;
            set_block(x, y0 - 1, z, AIR); set_block(x, y0 - 2, z, AIR);
            set_block(x, y0 - 3, z, STONE);
            set_block(x + 1, y0 - 2, z, STONE); set_block(x - 1, y0 - 2, z, STONE); set_block(x, y0 - 2, z + 1, STONE); set_block(x, y0 - 2, z - 1, STONE);
            set_block(x + 1, y0 - 1, z, TORCH);   /* in the pit's side, a block down: lights the pit, not the mouth */
        }
        idle(2);
        for (int s = 0; s < 4; s++) CHECK(dark_mouth(k, s) == want[s], "the %s mouth reads %s (%s)", dark_side_name[s], dark_def_name[want[s]], dark_def_name[dark_mouth(k, s)]);
        /* tonight's raiders: what the nests show is what comes */
        uint8_t d[4][DK_RMAX]; int r = 0, strict = 0, wall_rest = 0, hulk_wall = 0;
        for (int s = 0; s < 4; s++) {
            r = dark_tonight(k, s, d[s]);
            for (int i = 0; i < r; i++) {
                bool p = dark_pass(d[s][i], want[s]);
                strict += p;
                if (want[s] == DEF_WALL && !p) wall_rest++;
                if (want[s] == DEF_WALL && p) hulk_wall++;   /* a HULK the wall does not stop: it breaks it */
            }
        }
        CHECK(r == dark_r_side(k->x, k->z, 3) && r >= 3, "R raiders a trail (%d)", r);
        int keep_i, bites = 0, left = 0, nf = 0, most = 0, same = 0;
        uint16_t st0[NKR]; memcpy(st0, k->store, sizeof st0);
        while (nf++ < 30 * 300) {
            P.hp = 20; P.hurt_t = 0;
            idle(1);
            if (!dark_night(&keep_i, &bites, &left)) { if (nf > 10) break; continue; }
            if (bites > most) most = bites;
            if (!left) break;
        }
        printf("dark night: R %d, %d through by the rules (+ up to %d after a HULK breaks the wall), %d bites, %d left, %d frames\n",
               r, strict, hulk_wall ? wall_rest : 0, bites, left, nf);
        CHECK(keep_i == r3, "the night comes at the town the player is at");
        CHECK(left == 0, "every raider came to its mouth before dawn (%d left, %d frames)", left, nf);
        int caught = dark_trap(3), tame0 = tame_total();
        CHECK(caught > 0, "the west trap holds the first raider there (%d)", caught);
        CHECK(bites >= strict - 1 && bites <= strict + (hulk_wall ? wall_rest : 0), "bites as the rules say, less the one held (%d; %d..%d)", bites, strict - 1, strict + (hulk_wall ? wall_rest : 0));
        if (hulk_wall) CHECK(dark_mouth(k, 0) == DEF_OPEN, "a HULK broke the north wall: it reads OPEN");
        int nights0, held0, nights, held; float luck, choices;
        dark_book_sums(&nights0, &held0, &luck, &choices);
        siege_dawn();
        dark_book_sums(&nights, &held, &luck, &choices);
        CHECK(nights == nights0 + 1 && held - held0 == (bites <= 5), "the book: one more night, held if 5 bites or fewer (%d, %d)", nights - nights0, held - held0);
        CHECK(!dark_night(&keep_i, &bites, &left), "dawn ends it");
        {   /* an iron gate makes a mouth count every defence built there; two gated mouths a town count */
            int ys[3];
            for (int pass = 0; pass < 2; pass++) {   /* north and south: a ditch, then the wall over it (east has both) */
                for (int s = 0; s < 3; s++)
                    for (int o = -1; o <= 1; o++) {
                        int x = k->x + sx[s] * DK_TOWN_R + (sx[s] ? 0 : o), z = k->z + sz[s] * DK_TOWN_R + (sz[s] ? 0 : o), y0 = height_at(x, z) + 1;
                        ys[s] = y0;
                        if (pass == 0 && s != 1) { set_block(x, y0, z, AIR); set_block(x, y0 + 1, z, AIR); set_block(x, y0 - 1, z, WATER); }
                        if (pass == 1) { set_block(x, y0, z, STONE); set_block(x, y0 + 1, z, STONE); }
                    }
                idle(2);
            }
            idle(2);
            CHECK(dark_mouth(k, 0) == DEF_WATER && dark_mouth(k, 1) == DEF_WATER && dark_mouth(k, 2) == DEF_WATER, "two defences, no gate: one counts (%s %s %s)", dark_def_name[dark_mouth(k, 0)], dark_def_name[dark_mouth(k, 1)], dark_def_name[dark_mouth(k, 2)]);
            for (int s = 0; s < 3; s++) set_block(k->x + sx[s] * DK_TOWN_R, ys[s] + 1, k->z + sz[s] * DK_TOWN_R, GATE);
            idle(2);
            CHECK(dark_mouth(k, 0) == (DEF_WALL | DEF_WATER), "a gate counts wall and water together, north (%d)", dark_mouth(k, 0));
            CHECK(dark_mouth(k, 1) == (DEF_WALL | DEF_WATER), "and east (%d)", dark_mouth(k, 1));
            CHECK(dark_mouth(k, 2) == DEF_WATER, "the third gated mouth reads one defence (%d)", dark_mouth(k, 2));
            CHECK(!dark_pass(TR_HULK, DEF_WALL | DEF_WATER) && !dark_pass(TR_SWIM, DEF_WALL | DEF_WATER) && !dark_pass(TR_HULK | TR_SWIM, DEF_WALL | DEF_WATER) && dark_pass(TR_HULK, DEF_WALL),
                  "a wall and water together stop a HULK (weak to water), a SWIMMER, and the mix; a wall alone passes a HULK");
            CHECK(dark_stopper(TR_HULK, DEF_WALL | DEF_WATER) == DEF_WATER && dark_stopper(TR_SWIM, DEF_WALL | DEF_WATER) == DEF_WALL, "the stopper is the defence that holds it");
        }
        {   /* the held raider in a lit stone trap is tame at dawn; its job by its traits; a miner's stone at the next dawn */
            int idx[TAME_TOWN], n = tame_of(r3, idx), kd = caught - 1;
            CHECK(tame_total() == tame0 + 1 && n == 1 && tame_kind(idx[0]) == kd, "tame at dawn: a %s for the town (%d)", dark_kind_name[kd], n);
            int job = tame_job(idx[0]);
            CHECK(job == (kd & TR_HULK ? TJ_MINE : kd & TR_SWIM ? TJ_CARRY : kd & TR_SHADE ? TJ_SCOUT : TJ_REST), "its first job: %s", tame_job_name[job]);
            for (int i = 0; i < MAX_MOBS; i++) CHECK(!(mobs[i].type && (mobs[i].pad3 & DKR_HELD)), "out of the trap");
            M.tame[idx[0]][1] = (uint8_t)((M.tame[idx[0]][1] & ~0x1F) | TR_HULK | TJ_MINE << 3);   /* as if a HULK: it mines */
            int st = k->store[KR_STONE], ore = k->store[KR_ORE];
            keeps_dawn();
            CHECK(k->store[KR_STONE] >= st + 6 && k->store[KR_ORE] >= ore + 1, "a tame HULK mines 6 stone and 1 ore a dawn (%d, %d)", k->store[KR_STONE] - st, k->store[KR_ORE] - ore);
            {   /* a bite takes iron first (what a gate is made of), else the fullest kind */
                uint16_t *sto = (uint16_t *)k->store;
                int oo = sto[KR_ORE], ss = sto[KR_STONE];
                sto[KR_ORE] = 5; sto[KR_STONE] = 900;
                int br = keep_bite(r3, 2);
                CHECK(br == KR_ORE && sto[KR_ORE] == 3 && sto[KR_STONE] == 900, "a bite takes 2 iron first (%d, ore %d)", br, sto[KR_ORE]);
                sto[KR_ORE] = 0;
                br = keep_bite(r3, 2);
                CHECK(br == KR_STONE && sto[KR_STONE] == 898, "with no iron it takes the fullest kind (%d)", br);
                sto[KR_ORE] = (uint16_t)oo; sto[KR_STONE] = (uint16_t)ss;
            }
            M.tame[idx[0]][1] = (uint8_t)((M.tame[idx[0]][1] & ~0x7F) | TR_HULK | TR_SHADE | TJ_MINE << 3);
            tame_next_job(idx[0]);
            CHECK(tame_job(idx[0]) == TJ_SCOUT, "a HULK-SHADE: either of its traits' jobs (%s)", tame_job_name[tame_job(idx[0])]);
            tame_next_job(idx[0]);
            CHECK(tame_job(idx[0]) == TJ_GUARD && tame_guards(r3) == 1, "then any kind guards (the first free mouth: %d)", tame_guards(r3));
            tame_next_job(idx[0]); tame_next_job(idx[0]);
            CHECK(tame_job(idx[0]) == TJ_MINE, "rests, and back");
            tame_next_job(idx[0]);
            tame_next_nest(idx[0]);
            CHECK(tame_scouts(r3) == 2, "a scout reads its nest (the east: %d)", tame_scouts(r3));
            /* the NIGHTS tab: the town's tame, A its job, X its scout's nest */
            if (dark_town() != r3) go(k->x + 3, k->z);
            tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);
            CHECK(scr == SC_GOALS && dark_town() == r3, "PLAN opens by the town (%d)", dark_town());
            extern int goal_tab;
            for (int i = 0; i < 4 && goal_tab != 3; i++) tap(BTN_L);   /* to NIGHTS (TAB_NIGHTS: menus_int.h) */
            idle(12); shot("keeps-9-tame");
            tap(BTN_A);
            CHECK(tame_job(idx[0]) == TJ_GUARD && tame_guards(r3) == 1, "NIGHTS, A: the next job (%s)", tame_job_name[tame_job(idx[0])]);
            tap(BTN_X);
            CHECK(tame_guards(r3) == 2, "X: the guard's mouth (the east: %d)", tame_guards(r3));
            tap(BTN_A); tap(BTN_X);
            CHECK(tame_job(idx[0]) == TJ_REST && !tame_guards(r3) && !tame_scouts(r3), "X on a rester: no nest");
            tap(BTN_A); tap(BTN_A); tap(BTN_X);
            CHECK(tame_job(idx[0]) == TJ_SCOUT && tame_scouts(r3) == 4, "A, X: it scouts the next nest (the south: %d)", tame_scouts(r3));
            tap(BTN_X); tap(BTN_X); tap(BTN_X);
            CHECK(tame_scouts(r3) == 2, "X round the four nests (%d)", tame_scouts(r3));
            back_to_play();
        }
        for (int q = 0; q < 64; q++) { int x = k->x + 14 + q % 8, z = k->z - 14 - q / 8; same += height_at(x, z) + 1 == colh_at(x, z); }
        CHECK(same >= 40, "a mouth's floor: height_at + 1 is the first air on ground as made (%d of 64; %d, %d)", same, height_at(k->x + 14, k->z - 14), colh_at(k->x + 14, k->z - 14));
        const dark_slot_t *ds = dark_slot(r3);
        CHECK(ds != NULL, "the town's nests are kept");
        float n0 = 0; for (int q = 0; q < DK_KINDS; q++) n0 += ds->nest[0][q];
        CHECK(n0 > 24 * 0.99f && n0 < 40, "a nest bred and was scaled to its cap (%.1f)", (double)n0);
        /* scouting: at a nest late in the day, its ripe eggs are tonight's raiders */
        int nx, nz;
        dark_nest_xz(k, 1, &nx, &nz);
        M.day++;                                   /* the next day (siege_dawn was called by hand) */
        M.tod = (uint32_t)(night_start() - 300);
        update_sky();
        go(nx, nz);
        idle(61);                                  /* a nest's bed is laid every 60 frames */
        uint8_t t1[DK_RMAX]; int tn = dark_tonight(k, 1, t1);
        CHECK(siege_hud(l, &col) && strstr(l[1], "RIPE"), "at the east nest late in the day: %s / %s", l[0], l[1]);
        printf("scouted: %s / %s / %s (%d)\n", l[0], l[1], l[2], tn);
        {   /* the NIGHTS tab: the scouted nest's ripe eggs, every line inside the panel; the nest's bed */
            char nl[13][48]; int nn = dark_lines(nl, 13), ripe = 0, wide = 0;
            for (int i = 0; i < nn; i++) { ripe += !strncmp(nl[i], "E ", 2) && strstr(nl[i], "RIPE") != NULL; if (ui_text_w(nl[i], 1) > 304 - 20) wide++; }
            for (int i = 0; i < nn; i++) printf("  tab: %s\n", nl[i]);
            CHECK(ripe == 1 && wide == 0, "the NIGHTS tab shows the east nest's ripe eggs, every line fits (%d lines, %d too wide)", nn, wide);
            int h = height_at(nx, nz);
            CHECK(get(nx, h, nz) == MOSSY || get(nx, h, nz) == WATER || get(nx, h, nz) == STONE, "the nest's bed: MOSSY in the middle (%d)", get(nx, h, nz));
        }
        CHECK(save_world(1), "saved");
        float before = ds->nest[1][TR_HULK];
        start_world(1, -1);
        idle(4);
        ds = dark_slot(r3);
        CHECK(ds && ds->nest[1][TR_HULK] > before - 0.2f && ds->nest[1][TR_HULK] < before + 0.2f, "a reload keeps the nests (%.2f)", (double)before);
        /* a guarded town (stage 4): a guard at each mouth; with the player away at dusk its night is played off-screen */
        while (tame_of(r3, NULL) < TAME_TOWN) tame_add(r3, TR_HULK);
        int gi[TAME_TOWN]; tame_of(r3, gi);
        for (int q = 0; q < TAME_TOWN; q++) for (int g = 0; g < NTJ && tame_job(gi[q]) != TJ_GUARD; g++) tame_next_job(gi[q]);
        CHECK(tame_guards(r3) == 15, "4 guards, a mouth each (%d)", tame_guards(r3));
        CHECK(!dark_guarded(r3, NULL, NULL), "no guarded night yet");
        M.day++;
        M.tod = (uint32_t)(night_start() + 600);
        update_sky();
        go(k->x + 90, k->z + 90);
        int sum0 = 0; for (int q = 0; q < NKR; q++) sum0 += k->store[q];
        idle(40);
        int gheld = -1, mouths = 0;
        CHECK(dark_guarded(r3, &gheld, &mouths) == 1, "dusk with the player away: the guards' night (held %d, mouths %04x)", gheld, mouths);
        int okm = 1; for (int q = 0; q < 4; q++) { int d = mouths >> (q * 4) & 15; okm &= d == DEF_OPEN || d == DEF_WALL || d == DEF_WATER || d == DEF_LIGHT; }
        CHECK(okm, "each mouth a defence");
        int sum1 = 0; for (int q = 0; q < NKR; q++) sum1 += k->store[q];
        siege_dawn();
        int sum2 = 0; for (int q = 0; q < NKR; q++) sum2 += k->store[q];
        CHECK(gheld ? sum2 > sum1 : sum2 == sum1, "dawn: a held night pays a day (%d, %d, %d)", sum0, sum1, sum2);
        printf("guarded night: held %d, store %d -> %d -> %d, mouths %04x\n", gheld, sum0, sum1, sum2, mouths);
        CHECK(save_world(1), "saved");
        start_world(1, -1);
        idle(4);
        int held2 = -1, mouths2 = 0;
        CHECK(dark_guarded(r3, &held2, &mouths2) == 1 && held2 == gheld && mouths2 == mouths, "a reload keeps the guarded town");
        {   /* the NIGHTS tab at a guarded town: its last night away, each guard's mouth */
            go(k->x + 3, k->z);
            char nl[13][48]; int nn = dark_lines(nl, 13 - TAME_TOWN), says = 0, wide = 0;
            for (int i = 0; i < nn; i++) { says += strstr(nl[i], gheld ? "WARDS HELD" : "WARDS LOST") != NULL; if (strlen(nl[i]) > 36) wide++; }   /* (the panel clips past about 40) */
            CHECK(says == 1 && wide == 0, "NIGHTS: the guarded town's last night (%s), every line fits", nn > 4 ? nl[4] : "?");
            tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);
            extern int goal_tab;
            for (int i = 0; i < 4 && goal_tab != 3; i++) tap(BTN_L);
            idle(12); shot("keeps-10-guarded");
            back_to_play();
        }
    }

    /* ---------- trees' lives, in a new world ---------- */
    start_world(3, MODE_SURVIVAL);
    idle(3);
    sx = ffloor(M.sx); sz = ffloor(M.sz);
    go(sx, sz);
    {   /* trees' lives (world.c): the loaded wood is the day's, made again when the day turns; a built-over trunk grows none */
        int ok0 = 0, n0 = 0, ok1 = 0, n1 = 0, changed = 0;
        int st0[11][11];
        idle(TARGET_FPS + 2);                                  /* (the climate's first look: the window as made) */
        for (int day = 0; day < 2; day++) {
            if (day) { M.day += 9; idle(TARGET_FPS * 2 + WIN + 4); }   /* nine days on: the window made again, a row a frame */
            for (int i = 0; i < 11; i++)
                for (int j = 0; j < 11; j++) {
                    int cx = cell6(sx) + i - 5, cz = cell6(sz) + j - 5, tx, tz, st = -1;
                    if (!tree_of_cell(cx, cz, &tx, &tz, &st)) st = -1;
                    if (day) changed += st != st0[i][j]; else st0[i][j] = st;
                    if (st < 0 || abs(tx - sx) > 22 || abs(tz - sz) > 22) continue;   /* (in the window) */
                    int g = height_at(tx, tz), b = get(tx, g + 1, tz);
                    bool ok = st == TS_SAPLING ? b == SAPLING : b == LOG;
                    if (day) { n1++; ok1 += ok; } else { n0++; ok0 += ok; }
                }
        }
        printf("trees' lives: %d of %d trees as the day says; nine days on %d of %d, %d of 121 cells changed\n", ok0, n0, ok1, n1, changed);
        CHECK(n0 >= 10 && ok0 * 10 >= n0 * 9, "the loaded trees are the day's (%d of %d)", ok0, n0);
        CHECK(changed >= 10 && ok1 * 10 >= n1 * 9, "nine days on the wood has moved on and the land shows it (%d of %d)", ok1, n1);
        int tx = 0, tz = 0, st = -1, cx = cell6(sx), cz = cell6(sz);
        for (int i = 0; i < 64 && st < TS_YOUNG; i++) { cx = cell6(sx) + i % 8 - 4; cz = cell6(sz) + i / 8 - 4; if (!tree_of_cell(cx, cz, &tx, &tz, &st) || abs(tx - sx) > 20 || abs(tz - sz) > 20) st = -1; }   /* (in the window, where a block can be put) */
        int g = height_at(tx, tz);
        set_block(tx, g + 9, tz, PLANKS);                      /* a roof over its trunk */
        M.day++; idle(TARGET_FPS * 2 + WIN + 4);
        CHECK(st >= TS_YOUNG && !tree_of_cell(cx, cz, &tx, &tz, &st) && get(tx, g + 1, tz) != LOG, "a trunk under a block the player put grows no tree");
        set_block(tx, g + 9, tz, AIR);
        int top = colh_at(ffloor(P.x), ffloor(P.z));          /* the land made again rose into you (a dune, a trunk): you stand on it */
        P.y = (float)(top - 2); P.vy = 0;
        M.day++; idle(TARGET_FPS * 2 + WIN + 4);
        CHECK(P.y >= (float)top - 0.01f, "the land made again round you: you are on it, not in it (%.1f, top %d)", P.y, top);
    }

    /* ---------- creative: the same site panel (a town can be founded there too) ---------- */
    start_world(2, MODE_CREATIVE);
    idle(3);
    hold(BEACON);
    idle(3);
    CHECK(keep_hud(l, &col) && keeps_n() == 0, "creative: the site panel, as in survival");

    printf("keeps: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches;
}
