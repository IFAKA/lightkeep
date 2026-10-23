/*
 * hal_keep_play.c - keeps through the real path (keeps.c): the site's numbers show while a BEACON is
 * held; placing one opens FOUND KEEP; founding pays the shown cost (the bag first, then the stores)
 * and is refused without it; the tier rises with each keep; the hunters' night at a town, a trap, a dog
 * and a cat (siege.c, tame.c); the night's danger rises with the distance from a hub; land a keep holds is shared, not counted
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
    if (k1) {   /* the land answers (climate.c): a town's tended, greener than it was; it grows over its first season
                 * (TEND_D dawns), from the beacon out */
        int green1 = green(bx, bz);
        CHECK(keep_grown(k1) == 0, "a new town's land has not grown (%d days)", keep_grown(k1));
        int stores[NKR]; for (int r = 0; r < NKR; r++) stores[r] = k1->store[r];
        for (int d = 0; d < TEND_D; d++) keeps_dawn();
        for (int r = 0; r < NKR; r++) ((keep_t *)k1)->store[r] = (uint16_t)stores[r];   /* (the dawns' yields: not this test's) */
        int green2 = green(bx, bz);
        printf("town land: %d flowers and young trees before, %d founded, %d a season on\n", green0, green1, green2);
        CHECK(green1 > green0 && green1 * 2 < green0 + green2, "founded, only round its beacon is greener (%d -> %d, of %d grown)", green0, green1, green2);
        CHECK(keep_grown(k1) == TEND_D, "a season of dawns grows it (%d days)", keep_grown(k1));
        CHECK(green2 >= green0 + 50, "a town's land is greener: 50+ more (the model: 8 in 128 more flowers and 6 in 256 more young trees on its open tops; %d -> %d)", green0, green2);
    }
    for (int r = 0; r < NKR; r++)
        CHECK(before[r] - inv_count(keep_res_item[r]) == c1[r], "paid the shown %s (%d, shown %d)", keep_res_name[r], before[r] - inv_count(keep_res_item[r]), c1[r]);
    CHECK(c1[KR_STONE] && c1[KR_ORE] && !c1[KR_WOOD] && !c1[KR_CROP], "a WATCH costs stone and ore");
    {   /* the first town's nearest mouth comes with an old pit (a trap shown, PLAN.md learned by playing) */
        int best = 0; float bd = 1e9f;
        for (int w = 0; w < DK_WAYS; w++) {
            int x, z; dark_mouth_xz(k1, w, 0, 0, &x, &z);
            float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z;
            if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = w; }
        }
        int mx, mz; dark_mouth_xz(k1, best, 0, 0, &mx, &mz);
        int h = height_at(mx, mz);
        CHECK(get(mx, h + 1, mz) != AIR || (get(mx, h, mz) == AIR && get(mx, h - 1, mz) == AIR),
              "the first town: its nearest (%s) mouth's middle is an old pit, 2 deep", dark_side_name[best]);
    }

    /* the tier: the next costs 2^1.0 = 2 times the first */
    uint16_t c2[NKR];
    keep_cost(KD_WATCH, bx + 200, bz, c2);
    CHECK(abs(c2[KR_STONE] - 2 * c1[KR_STONE]) <= 1 && abs(c2[KR_ORE] - 2 * c1[KR_ORE]) <= 1, "keep 2 costs 2x (%d, %d after %d, %d)", c2[KR_STONE], c2[KR_ORE], c1[KR_STONE], c1[KR_ORE]);

    /* ---------- a night's danger is the land's, not the distance: the same hunters 300 out as their land holds ---------- */
    int kg0, kg1, p0 = dark_land_hunters(bx, bz, &kg0), p1 = dark_land_hunters(bx + 300, bz, &kg1);
    CHECK(p0 == dark_pack_at(bx, bz) && p1 == dark_pack_at(bx + 300, bz) && kg0 >= 0 && kg1 >= 0, "a night's hunters are the land's (packs %d of %d kg here, %d of %d kg 300 out)", p0, kg0, p1, kg1);
    M.tod = LK_DAY_LEN * 3 / 4;
    idle(300);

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
    y1[KR_CROP] = (uint16_t)(y1[KR_CROP] - UPKEEP);        /* (its people ate their wheat at the dawn) */
    for (int r = 0; r < NKR; r++) CHECK(k1->store[r] == y1[r], "dawn: its %s store is a day of its land and the night's pay (%d, want %d)", keep_res_name[r], k1->store[r], y1[r]);
    hold(BEACON);                                          /* (over whatever slot 0 held: counted after) */
    for (int r = 0; r < NKR; r++) before[r] = inv_count(keep_res_item[r]);
    press_on(bx, by, bz);
    for (int r = 0; r < NKR; r++) CHECK(inv_count(keep_res_item[r]) - before[r] == y1[r] && k1->store[r] == 0, "A on it: its %s into the bag (%d of %d, %d left)", keep_res_name[r], inv_count(keep_res_item[r]) - before[r], y1[r], k1->store[r]);
    back_to_play();

    /* ---------- hunger: a town at its works has no fields; with no wheat in its store its people are HUNGRY and the works stand still ---------- */
    {
        int slot = keep_at(bx, by, bz);
        keep_set_work(slot, KW_TORCH);
        keeps_dawn();
        CHECK(keep_hungry(slot) && k1->store[KR_CROP] == 0, "no wheat in the store: the town is HUNGRY");
        keep_store_add(slot, KR_CROP, UPKEEP + 2);
        keeps_dawn();
        CHECK(!keep_hungry(slot) && k1->store[KR_CROP] == 2, "UPKEEP wheat in the store: they eat it (%d left of %d)", k1->store[KR_CROP], UPKEEP + 2);
        keeps_dawn();
        CHECK(keep_hungry(slot) && k1->store[KR_CROP] == 0, "too little for another day: HUNGRY, the store reads 0");
        keep_set_work(slot, KW_GATHER);
        for (int r = 0; r < NKR; r++) keep_draw(r, 9999, false);
    }

    /* ---------- the hearth: a fed town smokes in the cooking hours, a hungry one is cold (render.c, from far) ---------- */
    {
        int slot = keep_at(bx, by, bz);
        uint32_t tod0 = M.tod;
        int hp0 = P.hp;
        P.hp = 20; P.hurt_t = 0;                            /* (the night before left the player at 0: a long idle would end in the death screen) */
        int morning = LK_DAY_LEN / 25 + 200;
        go(bx - 50, bz);                                    /* (50 blocks out, west of it) */
        climate_hold(0, 0);                                 /* (clear sky) */
        const slot_t hand0 = P.inv[0]; P.inv[0].id = 0; P.inv[0].n = 0; M.tod = (uint32_t)morning; idle(300); M.tod = (uint32_t)morning;                                 /* (nothing in hand, the toasts gone: the picture is the sky) */
        aim_at((float)bx + 4.5f, (float)by + 20.0f, (float)bz + 3.5f);
        const plume_t *pp;
        CHECK(climate_plumes(&pp) == 0, "no wildfire near: any column is a hearth's");
        keep_store_add(slot, KR_CROP, UPKEEP * 4);
        keeps_dawn();
        M.tod = (uint32_t)morning; idle(3);
        CHECK(!keep_hungry(slot) && keep_smoke(slot), "a fed town's hearth smokes in the morning");
        int fed_cols = render_plume_cols();
        CHECK(fed_cols > 0, "from 50 blocks a fed town's smoke column shows over the sky (%d columns)", fed_cols);
        CHECK(fed_cols < 12, "and it is thin: a hearth's, not a wildfire's (%d columns)", fed_cols);
        shot("keeps-6-hearth-fed");
        M.tod = (uint32_t)(night_start() - LK_DAY_LEN / 16); idle(3);
        CHECK(keep_smoke(slot) && render_plume_cols() > 0, "and in the evening");
        M.tod = (uint32_t)(night_start() / 2 + LK_DAY_LEN / 10); idle(3);
        CHECK(!keep_smoke(slot) && render_plume_cols() == 0, "but not at midday: nobody is cooking");
        keep_set_work(slot, KW_TORCH);                      /* (no fields: it eats what is in the store) */
        for (int d = 0; d < 6 && !keep_hungry(slot); d++) keeps_dawn();
        keep_set_work(slot, KW_GATHER);
        for (int r = 0; r < NKR; r++) keep_draw(r, 9999, false);
        M.tod = (uint32_t)morning; idle(3);
        CHECK(keep_hungry(slot) && !keep_smoke(slot), "a hungry town's hearth is cold");
        CHECK(render_plume_cols() == 0, "no column over a hungry town in the morning (%d columns)", render_plume_cols());
        shot("keeps-7-hearth-cold");
        climate_hold(-1, -1); P.inv[0] = hand0; M.tod = tod0; P.hp = hp0; idle(2);
        back_to_play();
    }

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
    {   /* the same row with no wheat: the first town at its works, its store empty, HUNGRY after a dawn (put back after) */
        int s0 = -1;
        for (int i = 0; i < MAX_KEEPS && s0 < 0; i++) if (keep_get(i)) s0 = i;
        uint16_t save[NKR];
        memcpy(save, keep_get(s0)->store, sizeof save);
        keep_set_work(s0, KW_TORCH);
        for (int r = 0; r < NKR; r++) keep_draw(r, 9999, false);
        keeps_dawn();
        CHECK(keep_hungry(s0), "the first town, empty and at its works: HUNGRY");
        tap(BTN_L); tap(BTN_DOWN); tap(BTN_UP); idle(12); shot("keeps-5-hungry");
        tap(BTN_R);
        keep_set_work(s0, KW_GATHER);
        for (int r = 0; r < NKR; r++) keep_store_add(s0, r, save[r]);
        keeps_dawn();
    }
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

    /* ---------- the hunters at a town at night (siege.c, LIFE.md 14) ---------- */
    {
        int r3 = keep_at(b3x, b3y, b3z);
        keep_t *k = (keep_t *)keep_get(r3);
        tally_begin();
        M.tod = LK_DAY_LEN / 2;                            /* noon: the ways made ready (a mouth reads only placed light) */
        update_sky();
        go(b3x + 2, b3z + 2);
        P.inv[0] = (slot_t){0, 0, 0};
        idle(2);
        /* each way's mouth: 3 blocks across it, DK_TOWN_R out; ground as made, cleared */
        for (int w = 0; w < DK_WAYS; w++)
            for (int o = -1; o <= 1; o++) {
                int x, z; dark_mouth_xz(k, w, o, 0, &x, &z);
                int y0 = height_at(x, z) + 1;
                set_block(x, y0 - 1, z, DIRT);
                for (int y = y0; y <= y0 + 3; y++) set_block(x, y, z, AIR);
                for (int u = -3; u <= 3; u++) for (int v = -3; v <= 3; v++) for (int y = y0 - 2; y <= y0 + 3; y++)
                    if (get(x + u, y, z + v) == WATER) set_block(x + u, y, z + v, STONE);   /* a lake by the way: dammed */
            }
        idle(2);
        int open = 0;
        for (int w = 0; w < DK_WAYS; w++) open += dark_mouth(k, w) == DEF_OPEN;
        CHECK(open == DK_WAYS, "every cleared mouth is OPEN (%d of 8)", open);
        uint8_t o0[DK_WAYS];
        int c0 = dark_ways(k, o0);
        for (int i = 1; i < DK_WAYS; i++) CHECK(dark_cover(k, o0[i]) <= dark_cover(k, o0[i - 1]), "the ways darkest first (%d after %d)", dark_cover(k, o0[i]), dark_cover(k, o0[i - 1]));
        /* the darkest way: a lit trap; the next a wall, then a ditch, then a light; the rest open */
        int tw = o0[0], want[DK_WAYS] = {0};
        want[o0[1]] = DEF_WALL; want[o0[2]] = DEF_WATER; want[o0[3]] = DEF_LIGHT;
        for (int i = 1; i <= 3; i++)
            for (int o = -1; o <= 1; o++) {
                int w = o0[i], x, z; dark_mouth_xz(k, w, o, 0, &x, &z);
                int y0 = height_at(x, z) + 1;
                if (want[w] == DEF_WALL) { set_block(x, y0, z, STONE); set_block(x, y0 + 1, z, STONE); }
                if (want[w] == DEF_WATER) set_block(x, y0 - 1, z, WATER);   /* a ditch a block deep: it stays */
                if (want[w] == DEF_LIGHT && o == 0) { int ix, iz; dark_mouth_xz(k, w, 0, -1, &ix, &iz); set_block(ix, height_at(ix, iz) + 1, iz, TORCH); }
            }
        {   /* the trap: its middle dug 2 deep, lined with stone, a torch in its side a block down (it lights the pit) */
            int x, z; dark_mouth_xz(k, tw, 0, 0, &x, &z);
            int y0 = height_at(x, z) + 1;
            set_block(x, y0 - 1, z, AIR); set_block(x, y0 - 2, z, AIR);
            set_block(x, y0 - 3, z, STONE);
            set_block(x + 1, y0 - 2, z, STONE); set_block(x - 1, y0 - 2, z, STONE); set_block(x, y0 - 2, z + 1, STONE); set_block(x, y0 - 2, z - 1, STONE);
            set_block(x + 1, y0 - 1, z, TORCH);
        }
        idle(2);
        for (int w = 0; w < DK_WAYS; w++) CHECK(dark_mouth(k, w) == want[w], "the %s mouth reads %s (%s)", dark_side_name[w], dark_def_word(want[w]), dark_def_word(dark_mouth(k, w)));
        uint8_t o1[DK_WAYS];
        dark_ways(k, o1);
        CHECK(o1[0] == tw, "the trap's pit does not light its way: still the darkest (%s, now %s)", dark_side_name[tw], dark_side_name[o1[0]]);
        CHECK(o1[DK_WAYS - 1] == o0[3] || dark_cover(k, o0[3]) < dark_cover(k, o0[4]), "a light at a mouth makes its way less dark (%s)", dark_side_name[o0[3]]);
        /* tonight's pack: the town's cell made known (eco_poke_life): many hunters of about 30 kg, boldness 150 */
        eco_poke_life(k->x, k->z, 320, 171, 128, 150);
        k->store[KR_CROP] = 400;
        M.tod = (uint32_t)(night_start() + 600);           /* dusk */
        update_sky();
        int pack, bold; float hu;
        int come = dark_tonight(k, &pack, &bold, &hu);
        printf("the town's cell: darkest %s (cover %d), pack %d, boldness %d, hunger %.2f, %d come\n", dark_side_name[tw], c0, pack, bold, (double)hu, come);
        CHECK(come >= 3 && come <= pack, "a bold cell's pack comes (%d of %d)", come, pack);
        int keep_i = -1, bites = 0, left = 0, nf = 0;
        while (nf++ < 30 * 300) {
            P.hp = 20; P.hurt_t = 0;
            idle(1);
            if (!dark_night(&keep_i, &bites, &left)) { if (nf > 10) break; continue; }
            if (!left) break;
        }
        int caught = dark_trap(tw), tame0 = tame_total(), wall_w = o0[1];
        printf("the night: %d bites, %d left, %d frames, the trap %d (kg + 1)\n", bites, left, nf, caught);
        CHECK(keep_i == r3, "the night comes at the town the player is at");
        CHECK(left == 0, "every hunter came and went before dawn (%d left, %d frames)", left, nf);
        CHECK(caught > 0, "the trap at the darkest way holds the first there (%d)", caught);
        CHECK(bites < come, "the answers held some (%d bites of %d)", bites, come);
        {   /* each bite takes the hunter's night's food by its mass (life_intake): 30 kg at this hunger, give or take the pack's sizes */
            int took = 400 - k->store[KR_CROP], one = life_intake(30.0f, hu);
            printf("wheat taken: %d in %d bites (a 30 kg hunter takes %d)\n", took, bites, one);
            CHECK(took >= bites * life_intake(5.0f, hu) && took <= bites * life_intake(60.0f, 1.0f), "each bite takes the food it came for, by its mass (%d, %d bites)", took, bites);
        }
        CHECK(dark_mouth(k, wall_w) & DEF_WALL, "a 30 kg hunter does not break a wall");
        int nights0, held0, nights, held; float luck, choices;
        dark_book_sums(&nights0, &held0, &luck, &choices);
        siege_dawn();
        dark_book_sums(&nights, &held, &luck, &choices);
        CHECK(nights == nights0 + 1 && held - held0 == (bites <= DK_HELD), "the book: one more night, held if %d bites or fewer (%d, %d)", DK_HELD, nights - nights0, held - held0);
        CHECK(!dark_night(&keep_i, &bites, &left), "dawn ends it");
        int worn = 0;
        for (int w = 0; w < DK_WAYS; w++) for (int t = 2; t <= 12; t++) { int x, z; dark_mouth_xz(k, w, 0, t, &x, &z); worn += get(x, height_at(x, z), z) == GRAVEL; }
        CHECK(!bites || worn >= 3, "the ways a hunter came in by wear to gravel: tracks (%d)", worn);
        {   /* the held one in a lit trap stays at dawn: 30 kg, a dog; it wards the darkest way */
            int idx[TAME_TOWN], n = tame_of(r3, idx);
            CHECK(tame_total() == tame0 + 1 && n == 1 && tame_kind(idx[0]) == TA_DOG, "tame at dawn: a %s for the town (%d)", n ? tame_kind_name[tame_kind(idx[0])] : "-", n);
            for (int i = 0; i < MAX_MOBS; i++) CHECK(!(mobs[i].type && (mobs[i].pad3 & DKR_HELD)), "out of the trap");
            int d = idx[0];
            CHECK(tame_job(d) == TJ_WARD && tame_wards(r3) == 1 << tw, "a dog wards the darkest way first (%s: %02x)", tame_job_name[tame_job(d)], tame_wards(r3));
            CHECK(dark_mouth(k, tw) & DEF_DOG, "and the mouth reads DOG");
            uint16_t *sto = k->store;
            int cc = sto[KR_CROP], ss = sto[KR_STONE];
            sto[KR_CROP] = 5; sto[KR_STONE] = 900;
            int br = keep_bite(r3, 2);
            CHECK(br == KR_CROP && sto[KR_CROP] == 3 && sto[KR_STONE] == 900, "a bite takes 2 wheat first (%d, wheat %d)", br, sto[KR_CROP]);
            sto[KR_CROP] = 0;
            br = keep_bite(r3, 2);
            CHECK(br == KR_STONE && sto[KR_STONE] == 898, "with no wheat it takes the fullest kind (%d)", br);
            sto[KR_CROP] = (uint16_t)cc; sto[KR_STONE] = (uint16_t)ss;
            /* a cat: it takes the mice at its town's store (eco.c counts it as a mouser) */
            int m0 = eco_mousers(k->x >> 5, k->z >> 5);
            CHECK(tame_add(r3, TA_CAT), "a cat to the town");
            n = tame_of(r3, idx);
            int cat = tame_kind(idx[0]) == TA_CAT ? idx[0] : idx[1];
            CHECK(tame_job(cat) == TJ_MOUSE && tame_cats(k->x >> 5, k->z >> 5) == 1 && eco_mousers(k->x >> 5, k->z >> 5) == m0 + 1, "a cat mouses: one more mouser in its cell (%d -> %d)", m0, eco_mousers(k->x >> 5, k->z >> 5));
            tame_next_job(cat);
            CHECK(tame_job(cat) == TJ_REST && tame_cats(k->x >> 5, k->z >> 5) == 0, "a resting cat takes none");
            tame_next_job(cat);
            tame_next_job(d);
            CHECK(tame_job(d) == TJ_CARRY && !tame_wards(r3) && tame_carry(r3) == 1, "a dog's next job: it carries (%s)", tame_job_name[tame_job(d)]);
            tame_next_job(d); tame_next_job(d);
            CHECK(tame_job(d) == TJ_WARD && tame_wards(r3) == 1 << tw, "rests, then wards its darkest way again (%02x)", tame_wards(r3));
            /* the NIGHTS tab: the town's tame, A a job, X a warding dog's way */
            if (dark_town() != r3) go(k->x + 3, k->z);
            tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);
            CHECK(scr == SC_GOALS && dark_town() == r3, "PLAN opens by the town (%d)", dark_town());
            extern int goal_tab, nt_sel;
            for (int i = 0; i < 4 && goal_tab != 3; i++) tap(BTN_L);   /* to NIGHTS (TAB_NIGHTS: menus_int.h) */
            idle(12); shot("keeps-9-tame");
            int sel = idx[nt_sel];
            if (sel != d) { tap(BTN_DOWN); sel = idx[nt_sel]; }
            CHECK(sel == d, "the dog's row");
            tap(BTN_X);
            CHECK(tame_wards(r3) == 1 << ((tw + 1) & 7), "X: the dog's next way (%02x)", tame_wards(r3));
            tap(BTN_A);
            CHECK(tame_job(d) == TJ_CARRY, "A: its next job (%s)", tame_job_name[tame_job(d)]);
            tap(BTN_A); tap(BTN_A);
            CHECK(tame_job(d) == TJ_WARD, "A round to WARDS");
            char nl[13][48]; int nn = dark_lines(nl, 13 - TAME_TOWN), wide = 0, ways = 0;
            for (int i = 0; i < nn; i++) { if (ui_text_w(nl[i], 2) > 304 - 20) { wide++; printf("  too wide (%d): %s\n", ui_text_w(nl[i], 2), nl[i]); } ways += strstr(nl[i], "OPEN") || strstr(nl[i], "WALL") || strstr(nl[i], "DOG"); printf("  tab: %s\n", nl[i]); }
            CHECK(wide == 0 && ways == 4, "NIGHTS: the eight ways, two a line, every line fits (%d lines, %d way lines, %d too wide)", nn, ways, wide);
            back_to_play();
        }
        int same = 0;
        for (int q = 0; q < 64; q++) { int x = k->x + 14 + q % 8, z = k->z - 14 - q / 8; same += height_at(x, z) + 1 == colh_at(x, z); }
        CHECK(same >= 40, "a mouth's floor: height_at + 1 is the first air on ground as made (%d of 64; %d, %d)", same, height_at(k->x + 14, k->z - 14), colh_at(k->x + 14, k->z - 14));
        CHECK(save_world(1), "saved");
        int t0 = tame_total();
        start_world(1, -1);
        idle(4);
        CHECK(tame_total() == t0 && tame_wards(r3), "a reload keeps the tame (%d)", tame_total());
        /* every town is read while you are there (a dog or not); with you away at dusk its night is played on its ways as read */
        {   /* the town has its night away, dogs or not (the world runs without you) */
            go(k->x + 3, k->z);
            idle(601);
            M.day++;
            M.tod = (uint32_t)(night_start() + 600);
            update_sky();
            k->store[KR_CROP] = 60;
            go(k->x + 90, k->z + 90);
            idle(40);
            CHECK(dark_guarded(r3, NULL) == 1, "a town has its night away (wheat %d of 60)", k->store[KR_CROP]);
            siege_dawn();
        }
        while (tame_of(r3, NULL) < TAME_TOWN) tame_add(r3, TA_DOG);
        go(k->x + 3, k->z);
        idle(601);                                 /* (a town with dogs is read every 10 s you are at it) */
        M.day++;
        M.tod = (uint32_t)(night_start() + 600);
        update_sky();
        go(k->x + 90, k->z + 90);
        int sum0 = 0; for (int q = 0; q < NKR; q++) sum0 += k->store[q];
        idle(40);
        int gheld = -1;
        CHECK(dark_guarded(r3, &gheld) == 1, "dusk with the player away: the town's night (held %d)", gheld);
        int sum1 = 0; for (int q = 0; q < NKR; q++) sum1 += k->store[q];
        siege_dawn();
        int sum2 = 0; for (int q = 0; q < NKR; q++) sum2 += k->store[q];
        CHECK(gheld ? sum2 >= sum1 : sum2 == sum1, "dawn: a held night pays a day (%d, %d, %d)", sum0, sum1, sum2);
        printf("a night away: held %d, store %d -> %d -> %d\n", gheld, sum0, sum1, sum2);
        CHECK(save_world(1), "saved");
        start_world(1, -1);
        idle(4);
        int held2 = -1;
        CHECK(dark_guarded(r3, &held2) == 1 && held2 == gheld, "a reload keeps the night away");
        {   /* the NIGHTS tab at that town: its last night away */
            go(k->x + 3, k->z);
            char nl[13][48]; int nn = dark_lines(nl, 13 - TAME_TOWN), says = 0, wide = 0;
            for (int i = 0; i < nn; i++) { says += strstr(nl[i], gheld ? "AWAY: HELD" : "AWAY: LOST") != NULL; if (ui_text_w(nl[i], 2) > 304 - 20) { wide++; printf("  too wide (%d): %s\n", ui_text_w(nl[i], 2), nl[i]); } }
            CHECK(says == 1 && wide == 0, "NIGHTS: the town's last night away (%s), every line fits", nn > 3 ? nl[3] : "?");
            tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);
            extern int goal_tab;
            for (int i = 0; i < 4 && goal_tab != 3; i++) tap(BTN_L);
            idle(12); shot("keeps-10-guarded");
            back_to_play();
        }
    }

    /* ---------- trees' lives, in a new world ---------- */
    chosen_seed = 221398116;                               /* (a fixed world: the random one comes from the frames and keys so far, and a poor-wood one has under 10 trees in the window) */
    start_world(3, MODE_SURVIVAL);
    idle(3);
    sx = ffloor(M.sx); sz = ffloor(M.sz);
    go(sx, sz);
    {   /* trees' lives (world.c): the loaded wood is the day's, made again when the day turns; a built-over trunk grows none */
        int ok0 = 0, n0 = 0, ok1 = 0, n1 = 0, changed = 0;
        int st0[11][11];
        idle(TARGET_FPS + 2);                                  /* (the climate's first look: the window as made) */
        for (int day = 0; day < 2; day++) {
            if (day) { M.day += 9; idle(TARGET_FPS * 2 + WIN * 4 + 8); }   /* nine days on: the window made again, a row in four frames (12 columns a frame) */
            for (int i = 0; i < 11; i++)
                for (int j = 0; j < 11; j++) {
                    int cx = cell6(sx) + i - 5, cz = cell6(sz) + j - 5, tx, tz, st = -1;
                    if (!tree_of_cell(cx, cz, &tx, &tz, &st)) st = -1;
                    if (day) changed += st != st0[i][j]; else st0[i][j] = st;
                    if (st < 0 || abs(tx - sx) > 22 || abs(tz - sz) > 22) continue;   /* (in the window) */
                    int g = height_at(tx, tz), b = get(tx, g + 1, tz);
                    bool ok = st == TS_SAPLING ? b == SAPLING : b == LOG || (st == TS_FALLEN && (b == LOG_X || b == LOG_Z));   /* (a fallen one lies: its rings at the ends) */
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
        M.day++; idle(TARGET_FPS * 2 + WIN * 4 + 8);
        CHECK(st >= TS_YOUNG && !tree_of_cell(cx, cz, &tx, &tz, &st) && get(tx, g + 1, tz) != LOG, "a trunk under a block the player put grows no tree");
        set_block(tx, g + 9, tz, AIR);
        int top = colh_at(ffloor(P.x), ffloor(P.z));          /* the land made again rose into you (a dune, a trunk): you stand on it */
        P.y = (float)(top - 2); P.vy = 0;
        M.day++; idle(TARGET_FPS * 2 + WIN * 4 + 8);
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
