/*
 * hal_marches.c - the forever layers through the real path (marches.c, HISTORY.md milestone 12): a keep
 * set to its works from the KEEPS tab makes TORCHES or LANTERNS at dawn at its rate, paying the network,
 * and never below what an open charter asks; walking into ring 1 deals its march (two rules), ring 2 is
 * locked until a claim; a BEACON there opens the claim, refused without lanterns, paid with them; its
 * first keep is a ROAD; a second keep is march keep 2 on the march's own tier; at dawn the march gathers
 * into its store and its roads carry 0.6 of a unit a day each to the network, the rest stays; the
 * charter is paid from the KEEPS tab: mastered, the record kept, its rules' penalties halved; the ninth
 * mastered march settles the oldest (its store to the network, its place not dealt again); all of it
 * survives a save that fits the 3,840-byte slot. A region's edge is a seam of light in the ground (no wall,
 * nothing in the sky): none at a region's middle, some at its side, with a day and a night shot.
 * Every frame is checked (dirty-rect LCD == full render).
 *
 * usage: build/marches   (exit status 1 on a failure)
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

/* Places a BEACON on the ground two blocks east of where the player stands: the real use path. */
static bool place_beacon(int *bx, int *by, int *bz)
{
    int x = ffloor(P.x) + 2, z = ffloor(P.z), y = ground(x, z);
    for (int dy = 0; dy < 32; dy++) set_block(x, y + dy, z, AIR);  /* (open sky above it) */
    for (int ax = x - 2; ax < x; ax++)                     /* and nothing between: a young tree, a flower */
        for (int ay = ax == x - 2 && ffloor(P.y) > y ? ffloor(P.y) : y; ay < ffloor(P.y) + 3; ay++) set_block(ax, ay, z, AIR);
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


static void centre(int ring, int sector, int *x, int *z)   /* as marches.c deals it */
{
    float a = (((float)sector + 0.5f) / 10 - 0.31f * (float)ring) * 6.2831853f, d = 256 + 256 * ((float)ring - 0.5f);
    *x = (int)(M.sx + cosf(a) * d); *z = (int)(M.sz + sinf(a) * d);
}
static void topup(void) { for (int r = 0; r < NKR; r++) if (net_raw(r) < works_reserve(r) + 400) net_add_raw(r, 1000); }
static void dawn(void)                                     /* a day: the towns' people are fed first (UPKEEP: they stop when the store has no wheat) */
{
    for (int i = 0; i < KEEPS_ALL; i++) if (keep_get(i)) keep_store_add(i, KR_CROP, 10);
    keeps_dawn();
}
static void produce(int p, int n) { for (int g = 0; g < 3000 && net_have(NKR + p) < n; g++) { topup(); dawn(); } }
static int tab_r;                                          /* PLAN remembers its tab: R once, from the PLAN tab */
static void open_keeps_tab(void) { back_to_play(); tap(BTN_START); tap(BTN_DOWN); tap(BTN_A); if (!tab_r++) tap(BTN_R); idle(6); }
static void flat(int x, int z)                             /* a spot where the ground two blocks east is level */
{
    for (int d = 0; d < 60; d++) {
        int px = x + (d & 1 ? -1 : 1) * (d / 2), py = ground(px, z);
        if (ground(px + 2, z) == py && ground(px + 1, z) == py && get(px, py - 1, z) != WATER && get(px + 2, py - 1, z) != WATER) { go(px, z); return; }
    }
    go(x, z);
}
static int sel;                                            /* the KEEPS tab's row, as the test moved it */
static void row(int i, int n) { while (sel != i) { tap(BTN_DOWN); sel = (sel + 1) % n; } }

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    runner_init();
    idle(3);
    chosen_seed = 5151;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NORMAL;
    idle(3);
    char l[3][48];
    int col, ring, sector;

    /* ---------- two home keeps; the KEEPS tab sets their works ---------- */
    int sx = ffloor(M.sx), sz = ffloor(M.sz), hx[2], hy[2], hz[2];
    for (int i = 0; i < INV_N; i++) P.inv[i].id = 0, P.inv[i].n = 0;
    stock(400);
    for (int i = 0; i < 2; i++) {
        go(sx + i * 60, sz);
        CHECK(place_beacon(&hx[i], &hy[i], &hz[i]) && scr == SC_KEEP, "home beacon %d: FOUND KEEP", i + 1);
        tap(BTN_A);
        CHECK(keeps_n() == i + 1, "home keep %d founded", i + 1);
    }
    int k0 = keep_at(hx[0], hy[0], hz[0]), k1 = keep_at(hx[1], hy[1], hz[1]);
    go(sx, sz);
    press_on(hx[0], hy[0], hz[0]);                       /* a town's beacon, no wonder lit to travel to: its job, on the TOWNS tab */
    CHECK(scr == SC_TRAVEL && travel_keep() >= 0, "its beacon with other lights to go to: the travel list (scr %d)", scr);
    for (int i = 0; i < travel_hubs(); i++) tap(BTN_DOWN);
    tap(BTN_A); idle(4);                                 /* the last row but one: THIS TOWN'S JOB */
    CHECK(scr == SC_GOALS, "THIS TOWN'S JOB opens the TOWNS tab (scr %d)", scr);
    tap(BTN_B); idle(4);
    CHECK(scr == SC_PLAY, "B: back to play");
    tab_r++;                                             /* the screen remembers its tab: no R press needed next time */
    open_keeps_tab();
    CHECK(scr == SC_GOALS, "PLAN, KEEPS");
    idle(8); shot("marches-1-tab");
    tap(BTN_A);
    CHECK(keep_get(k0)->work == KW_TORCH, "A on keep 1: it makes TORCHES");
    tap(BTN_DOWN); sel = 1;
    tap(BTN_A); tap(BTN_A);
    CHECK(keep_get(k1)->work == KW_LANTERN, "A twice on keep 2: LANTERNS");
    idle(8); shot("marches-2-works");
    back_to_play();

    /* ---------- the works at dawn: their rate, paid from the network ---------- */
    int rt = works_rate(k0), rl = works_rate(k1);
    CHECK(rt > 0 && rt <= 150 && rl > 0 && rl <= 150, "rates %d, %d hundredths a day", rt, rl);
    for (int r = 0; r < NKR; r++) net_add_raw(r, 3000);
    int raw0[NKR];
    for (int r = 0; r < NKR; r++) raw0[r] = net_raw(r);
    for (int d = 0; d < 10; d++) dawn();
    int T = net_have(NKR + NP_TORCH), L = net_have(NKR + NP_LANTERN);
    CHECK(T == 10 * rt / 100 && L == 10 * rl / 100, "ten dawns: %d torches (rate %d), %d lanterns (rate %d)", T, rt, L, rl);
    for (int r = 0; r < NKR; r++)
        CHECK(raw0[r] - net_raw(r) == T * works_in[NP_TORCH][r] + L * works_in[NP_LANTERN][r], "the works paid their %s (%d)", keep_res_name[r], raw0[r] - net_raw(r));
    printf("works: %d.%02d torches, %d.%02d lanterns a day\n", rt / 100, rt % 100, rl / 100, rl % 100);

    /* ---------- ring 1: walking in deals a march; ring 2 locked ---------- */
    int mx, mz, x2, z2;
    centre(1, 0, &mx, &mz);
    centre(2, 0, &x2, &z2);
    CHECK(march_at(mx, mz, &ring, &sector) == MS_LOCKED && ring == 1 && sector == 0, "ring 1 sector 0 not dealt yet");
    go(mx, mz);
    idle(20);
    int set = march_rules(mx, mz);
    CHECK(march_at(mx, mz, &ring, &sector) == MS_OPEN && __builtin_popcount((unsigned)set) == 2, "walked in: dealt, two rules (%x)", set);
    char title[40];
    march_title(set, title, sizeof title);
    CHECK(march_hud(l, &col) && strstr(l[0], title), "the HUD names it: %s / %s / %s", l[0], l[1], l[2]);
    printf("march: %s / %s / %s\n", l[0], l[1], l[2]);
    idle(4); shot("marches-3-hud");
    idle(60); CHECK(march_hud(l, &col), "the sign is still up at 2 s");
    idle(20); CHECK(!march_hud(l, &col), "the sign is gone by 3 s, the region still known");
    CHECK(march_at(x2, z2, &ring, &sector) == MS_LOCKED && ring == 2, "ring 2: locked");
    {   /* D-pad down's goal: here, nothing (or a town to set when short); from a locked region, this open one */
        int gx, gz, town, here = net_have(NKR + NP_LANTERN) >= march_claim_cost(mx, mz);
        bool g = march_goal(&gx, &gz, &town);
        CHECK(here ? !g : g && town == 1, "in an open region: %s", here ? "nothing to find" : "the nearest town");
        go(x2, z2);
        idle(20);
        g = march_goal(&gx, &gz, &town);
        CHECK(g && town == 0 && (gx - mx) * (gx - mx) + (gz - mz) * (gz - mz) < 60 * 60, "from a locked region the goal is the open one (%d, %d)", gx, gz);
        go(mx, mz);
        idle(20);
    }
    {   /* the region's edge: a seam of light in the ground, not a grid in the sky */
        CHECK(render_wall_px() == 0, "no seam at the region's middle (%u px)", render_wall_px());
        /* the seam is on the ground: take a flat, open stretch of the home ring, where it can read */
        go((int)M.sx, (int)M.sz);
        region_t rg;
        CHECK(march_region(&rg), "the home ring is geometry");
        float HR = rg.r1;
        int cand[12], cscore[12], n = 0;
        for (int k = 0; k < 128; k++) {
            float aa = 6.2831853f * (float)k / 128.0f, ca = cosf(aa), sa = sinf(aa);
            int lo = 999, hi = -999;
            for (int dr = -12; dr <= 8; dr += 4)
                for (int dt = -10; dt <= 10; dt += 5) {
                    float rr = HR + (float)dr;
                    int x = (int)(M.sx + rr * ca - (float)dt * sa), z = (int)(M.sz + rr * sa + (float)dt * ca);
                    int h = height_at(x, z);
                    if (h < lo) lo = h;
                    if (h > hi) hi = h;
                }
            int sc = (hi - lo) * 100 + (lo <= SEA + 1 ? 100000 : 0);
            if (n < 12) { cand[n] = k; cscore[n] = sc; n++; }
            else {
                int w = 0;
                for (int i = 1; i < n; i++) if (cscore[i] > cscore[w]) w = i;
                if (sc < cscore[w]) { cand[w] = k; cscore[w] = sc; }
            }
        }
        int bk = cand[0], bq = 1 << 30;
        for (int c = 0; c < n; c++) {                 /* the flattest few: which has the clearest ground in front? */
            float aa = 6.2831853f * (float)cand[c] / 128.0f, ca = cosf(aa), sa = sinf(aa);
            go((int)(M.sx + (HR - 6.0f) * ca), (int)(M.sz + (HR - 6.0f) * sa));
            int plants = 0, trees = 0;
            for (int da = -8; da <= 8; da += 2)
                for (int dr = -10; dr <= 2; dr += 2) {
                    float a2 = aa + 0.01f * (float)da, rr = HR + (float)dr;
                    int px = (int)(M.sx + rr * cosf(a2)), pz = (int)(M.sz + rr * sinf(a2)), hh = height_at(px, pz);
                    if (hh <= SEA) { plants += 20; continue; }
                    if (get(px, hh, pz) != AIR) plants++;
                    if (colh_at(px, pz) > hh + 1) trees++;
                }
            int q = plants * 4 + trees * 12 + cscore[c] / 100;
            if (q < bq) { bq = q; bk = cand[c]; }
        }
        float a = 6.2831853f * (float)bk / 128.0f, r = HR - 6.0f;
        int ex = (int)(M.sx + r * cosf(a)), ez = (int)(M.sz + r * sinf(a));
        go(ex, ez);
        idle(90);                                    /* the region's sign goes: the seam alone */
        for (int k = 0; k < 40 && march_wall_phase() != 3; k++) idle(1);   /* the breath at full */
        P.yaw = a; P.pitch = -0.26f;
        idle(2);
        CHECK(render_wall_px() > 0, "the edge is drawn as light in the ground (%u px)", render_wall_px());
        shot("marches-3b-seam");
        uint32_t tod0 = M.tod;
        M.tod = LK_DAY_LEN * 3 / 4;                  /* night: the seam shows more */
        for (int k = 0; k < 40 && march_wall_phase() != 3; k++) idle(1);
        idle(2);
        shot("marches-3c-seam-night");
        M.tod = tod0; idle(3);
        go(mx, mz); idle(6);
    }

    /* ---------- the claim: refused without lanterns, then paid ---------- */
    int cost = march_claim_cost(mx, mz), spent = net_have(NKR + NP_LANTERN);
    CHECK(cost == 4 * (set >> MR_RICH & 1 ? 2 : 1), "ring 1 costs 4 lanterns (RICH 8): %d", cost);
    {   /* (spend what the works made so the first press is refused) */
        uint16_t z[NKR] = {0}, p[NPROD] = {0};
        p[NP_LANTERN] = (uint16_t)spent;
        net_pay(z, p);
    }
    int bx, by, bz;
    flat(mx, mz);
    CHECK(place_beacon(&bx, &by, &bz) && scr == SC_KEEP, "a beacon in the march: the claim");
    idle(10); shot("marches-4-claim-poor");
    tap(BTN_A);
    CHECK(scr == SC_KEEP && marches_claimed() == 0, "no lanterns: not claimed");
    tap(BTN_B);
    produce(NP_LANTERN, cost);
    int have = net_have(NKR + NP_LANTERN);
    press_on(bx, by, bz);
    CHECK(scr == SC_KEEP, "A on the beacon: the claim again");
    idle(10); shot("marches-5-claim");
    tap(BTN_A);
    CHECK(scr == SC_PLAY && marches_claimed() == 1 && march_at(mx, mz, &ring, &sector) == MS_LIVE, "claimed");
    CHECK(have - net_have(NKR + NP_LANTERN) == cost, "paid %d lanterns (%d)", cost, have - net_have(NKR + NP_LANTERN));
    int mk = keep_at(bx, by, bz);
    CHECK(mk >= MAX_KEEPS && keep_get(mk)->kind == KD_ROAD, "its first keep: a ROAD (slot %d)", mk);
    CHECK(keeps_n() == 2, "the home keeps: still 2");
    {   /* the region's night is its land's (siege.c dark_land): its rules take an answer */
        dark_land_t l; const char *c[8];
        CHECK(dark_land_at(bx, bz, &l) == 1, "a region town's land: ring 1");
        int want = dark_land_card(bx, bz, c);
        char nl[16][48]; int nn = dark_lines(nl, 16), card = 0;
        for (int i = 0; i < nn; i++) for (int j = 0; j < want; j++) card += !strcmp(nl[i], c[j]);
        printf("NIGHTS tab: %d land lines (%s)\n", want, want ? c[0] : "none");
        CHECK(card == want, "the NIGHTS tab shows the land's rule card at its town (%d of %d)", card, want);
    }
    go(x2, z2);
    idle(20);
    CHECK(march_at(x2, z2, &ring, &sector) != MS_OPEN, "a claim alone does not open ring 2 (milestone 13: taken by held nights)");
    CHECK(march_held(bx, bz) == 0, "held: 0 of 3");
    march_night_held(bx, bz); march_night_held(bx, bz);
    CHECK(march_held(bx, bz) == 2, "two held nights: 2 of 3");
    march_night_held(bx, bz);
    CHECK(march_held(bx, bz) == 3, "the third takes it");
    go(x2, z2 + 1); go(x2, z2);
    idle(20);
    CHECK(march_at(x2, z2, &ring, &sector) == MS_OPEN, "a taken region in ring 1 opens ring 2");

    /* ---------- the works keep the books: never below an open charter ---------- */
    for (int r = 0; r < NKR; r++) { net_add_raw(r, -60000); net_add_raw(r, works_reserve(r)); }
    for (int i = 0; i < KEEPS_ALL; i++) { const keep_t *k = keep_get(i); if (k && i < MAX_KEEPS) for (int r = 0; r < NKR; r++) ((keep_t *)k)->store[r] = 0; }
    T = net_have(NKR + NP_TORCH); L = net_have(NKR + NP_LANTERN);
    dawn();
    bool kept = true;
    for (int r = 0; r < NKR; r++) kept &= net_raw(r) >= works_reserve(r);
    CHECK(kept && net_have(NKR + NP_TORCH) == T && net_have(NKR + NP_LANTERN) == L, "only the charter's raw: the works wait");

    /* ---------- march keep 2, on the march's tier ---------- */
    flat(bx + 20, bz);
    int tier = 0, mul = march_keep_cost_mul(ffloor(P.x) + 2, ffloor(P.z), &tier);
    CHECK(mul == (set >> MR_WILD & 1 ? 150 : 100) && tier == 2, "march keep 2 (x%d.%02d)", mul / 100, mul % 100);
    int cx, cy, cz;
    CHECK(place_beacon(&cx, &cy, &cz) && scr == SC_KEEP, "a second beacon in the march");
    idle(10); shot("marches-6-found");
    uint16_t c[NKR];
    keep_cost(KD_WATCH, cx, cz, c);
    int bag[NKR];
    for (int r = 0; r < NKR; r++) bag[r] = inv_count(keep_res_item[r]);
    tap(BTN_A);
    int mk2 = keep_at(cx, cy, cz);
    CHECK(scr == SC_PLAY && mk2 >= MAX_KEEPS && keep_get(mk2)->kind == KD_WATCH && march_at(mx, mz, &ring, &sector) == MS_LIVE, "march keep 2: a WATCH");
    for (int r = 0; r < NKR; r++) CHECK(bag[r] - inv_count(keep_res_item[r]) == c[r], "paid its %s (%d of %d)", keep_res_name[r], bag[r] - inv_count(keep_res_item[r]), c[r]);
    CHECK(keeps_n() == 2, "two keeps");
    {
        char hl[3][48];
        int hc, kg, pk = dark_land_hunters(ffloor(P.x), ffloor(P.z), &kg);
        slot_t was = P.inv[P.sel];
        P.inv[P.sel].id = BEACON; P.inv[P.sel].n = 1;      /* a beacon in hand shows the panel */
        CHECK(march_hud(hl, &hc) && (kg >= DEN_BIG_KG ? strstr(hl[2], "PACKS OF") != NULL : strstr(hl[2], "STORED") != NULL),
              "its panel shows the land's night (packs of %d, %d kg): %s", pk, kg, hl[2]);
        printf("march night: %s\n", hl[2]);
        P.inv[P.sel] = was;
    }

    /* ---------- the roads carry: some to the network, the rest stays ---------- */
    keep_set_work(k0, KW_GATHER); keep_set_work(k1, KW_GATHER);
    int j = mk - MAX_KEEPS;
    uint16_t *st = march_store_of(j), y[NKR], ys[NKR] = {0}, s0[NKR];
    for (int d = 0; d < 6; d++) {
        for (int r = 0; r < NKR; r++) raw0[r] = net_raw(r), s0[r] = st[r], ys[r] = 0;
        for (int q = 0; q < 2; q++) { keep_land_yield(q ? mk2 : mk, y); for (int r = 0; r < NKR; r++) ys[r] += y[r]; }
        ys[KR_CROP] += 2 * (10 - UPKEEP);              /* (dawn() fed each of the two towns 10 wheat and they ate UPKEEP) */
        dawn();
        int moved = 0;
        bool sum = true;
        for (int r = 0; r < NKR; r++) {
            int mv = net_raw(r) - raw0[r];
            sum &= st[r] + mv == s0[r] + ys[r];
            moved += mv * 100 / (int)(r == KR_WOOD ? 20 : r == KR_STONE ? 60 : r == KR_ORE ? 10 : 20);
        }
        CHECK(sum, "dawn %d: what the march gathered is in its store or the network", d);
        CHECK(moved <= 60 + 4, "dawn %d: one ROAD carries 0.6 of a unit (%d hundredths)", d, moved);
        if (d == 5) { CHECK(moved >= 60 - 22, "a full store: it carries its 0.6, less under a unit of each kind the shares round down (%d)", moved); printf("road: %d hundredths of a unit a day, %d %d %d %d left in the store\n", moved, st[0], st[1], st[2], st[3]); }
    }

    /* ---------- the charter, from the KEEPS tab: mastered, the record, penalties halve ---------- */
    uint16_t raw[NKR], prod[NPROD];
    march_charter(0, raw, prod);
    int u = -1;
    uint16_t m0[NKR], m1[NKR];
    for (int q = 0; q < NMRULE && u < 0; q++) if (set >> q & 1) { march_land(1 << q, 1, m0); for (int r = 0; r < NKR; r++) if (m0[r] < 100) u = q; }
    if (u >= 0) march_land(1 << u, 1, m0);
    keep_set_work(k0, KW_TORCH); keep_set_work(k1, KW_LANTERN);
    produce(NP_TORCH, prod[NP_TORCH]); produce(NP_LANTERN, prod[NP_LANTERN]);
    for (int r = 0; r < NKR; r++) net_add_raw(r, raw[r]);
    M.day += 3;
    int day0 = march_days(0);
    open_keeps_tab();
    int nrow = keeps_n() + 2 + marches_rows();
    row(keeps_n() + 2, nrow);
    idle(8); shot("marches-7-charter");
    tap(BTN_A);
    CHECK(march_mastered(u < 0 ? 0 : u) == (u < 0 ? 0 : 1) && marches_rows() == nrow - keeps_n() - 3, "A: the charter paid, mastered");
    CHECK(march_record(set) == day0, "the record: %d days (%d)", day0, march_record(set));
    if (u >= 0) {
        march_land(1 << u, 1, m1);
        for (int r = 0; r < NKR; r++) if (m0[r] < 100) CHECK(abs(m1[r] - (m0[r] + (100 - m0[r]) / 2)) <= 1, "%s's %s: %d%% -> %d%% (half the penalty)", march_rule_name[u], keep_res_name[r], m0[r], m1[r]);
    }
    back_to_play();
    idle(30);

    /* ---------- eight more: the ninth mastered settles the oldest ---------- */
    int first = j / 4;
    for (int s = 1; s <= 8; s++) {
        int x, z;
        centre(1, s, &x, &z);
        go(x, z);
        idle(20);
        CHECK(march_at(x, z, &ring, &sector) == MS_OPEN, "ring 1 sector %d open", s);
        produce(NP_LANTERN, march_claim_cost(x, z));
        int px = ffloor(P.x) + 2, pz = ffloor(P.z), py = ground(px, pz);
        for (int dy = 0; dy < 4; dy++) set_block(px, py + dy, pz, AIR);
        set_block(px, py, pz, BEACON);
        CHECK(march_claim(px, py, pz), "claim %d", s + 1);
        march_charter(0, raw, prod);
        produce(NP_TORCH, prod[NP_TORCH]); produce(NP_LANTERN, prod[NP_LANTERN]);
        for (int r = 0; r < NKR; r++) net_add_raw(r, raw[r]);
        int h0[NKR], keep0[NKR] = {0};
        if (s == 8) for (int r = 0; r < NKR; r++) { h0[r] = keep_have(r); keep0[r] = march_store_of(first * 4)[r]; }
        CHECK(march_deliver(0), "charter %d", s + 1);
        if (s == 8) for (int r = 0; r < NKR; r++) CHECK(keep_have(r) == h0[r] - raw[r] + keep0[r], "settled: its %s store to the network", keep_res_name[r]);
    }
    CHECK(march_at(mx, mz, &ring, &sector) == MS_SETTLED && keep_at(bx, by, bz) < 0, "the first march settled");
    CHECK(marches_claimed() == 9, "nine claimed (%d)", marches_claimed());
    go(mx, mz); idle(20);
    CHECK(march_at(mx, mz, &ring, &sector) == MS_SETTLED, "a settled march is not dealt again");
    int carried[NKR];
    for (int r = 0; r < NKR; r++) carried[r] = net_raw(r);
    keep_set_work(k0, KW_GATHER); keep_set_work(k1, KW_GATHER);
    dawn();
    int got = 0;
    for (int r = 0; r < NKR; r++) got += net_raw(r) - carried[r];
    CHECK(got > 0, "the network still grows at dawn (%d)", got);

    /* ---------- saved and loaded; the slot fits its sector ---------- */
    int nt = net_have(NKR + NP_TORCH), nl = net_have(NKR + NP_LANTERN), live = -1;
    uint16_t site[NKR];
    for (int i = MAX_KEEPS; i < KEEPS_ALL && live < 0; i++) if (keep_get(i)) live = i;
    memcpy(site, keep_get(live)->site, sizeof site);
    CHECK(save_world(1), "saved");
    printf("save slot: %zu of 3840 bytes (marches %zu)\n", svc_len[1], marches_size());
    CHECK(svc_len[1] <= 3840, "the slot fits one sector (%zu)", svc_len[1]);
    start_world(1, -1);
    idle(4);
    CHECK(marches_claimed() == 9 && net_have(NKR + NP_TORCH) == nt && net_have(NKR + NP_LANTERN) == nl, "after a reload: 9 claimed, the products kept");
    CHECK(keep_get(live) && !memcmp(keep_get(live)->site, site, sizeof site), "a march keep's land, recomputed");
    CHECK(march_at(mx, mz, &ring, &sector) == MS_SETTLED && march_record(set) == day0 && march_mastered(u < 0 ? 0 : u) >= (u < 0 ? 0 : 1), "settled, the record, the mastery kept");
    /* a VXH3 slot still loads: the removed dungeon (164 B), kit (136 B) and ruin (132 B) records sit between keeps, siege and marches */
    {
        CHECK(save_world(1), "saved again");
        size_t end = svc_len[1], pm = end - (marches_size() + dark_size() + guards_size() + fish_size() + eco_size()), ps = pm - siege_size(), pk = ps - keeps_size();
        static uint8_t old[SVC_MEM_CAP + 512];
        size_t n = 0;
        memcpy(old, svc_mem[1], pk); n = pk;       memset(old + n, 0, 164); n += 164;
        memcpy(old + n, svc_mem[1] + pk, ps - pk); n += ps - pk; memset(old + n, 0, 136); n += 136;
        memcpy(old + n, svc_mem[1] + ps, pm - ps); n += pm - ps; memset(old + n, 0, 132); n += 132;
        memcpy(old + n, svc_mem[1] + pm, end - pm); n += end - pm;
        old[3] = '3';                              /* "VXH4" read as bytes: V X H 4 */
        memcpy(svc_mem[1], old, n); svc_len[1] = n;
        start_world(1, -1);
        idle(4);
        CHECK(marches_claimed() == 9 && net_have(NKR + NP_TORCH) == nt && net_have(NKR + NP_LANTERN) == nl, "an old (VXH3) slot: its records read past the removed ones (9 claimed, products kept)");
        CHECK(march_at(mx, mz, &ring, &sector) == MS_SETTLED && march_record(set) == day0, "an old (VXH3) slot: marches after the removed records are the right bytes");
    }
    open_keeps_tab();
    idle(8); shot("marches-8-late");
    back_to_play();

    /* ---------- creative: the same regions ---------- */
    start_world(2, MODE_CREATIVE);
    idle(3);
    go(mx, mz); idle(20);
    CHECK(march_hud(l, &col), "creative: the region's panel, as in survival");

    printf("marches: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches;
}
