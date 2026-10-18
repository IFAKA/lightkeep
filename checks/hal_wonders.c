/*
 * hal_wonders.c - test host for the wonders and their lights (wonders.c): each
 * of the seven kinds is visited and lit through the real input path (aim, L),
 * the first of a kind gives its gift (its screen, the bit, the block lit), the
 * lights wake on the first morning (a pillar, the arrow), the pillar of the
 * next light shows in the sky at its bearing, the GOALS screen's LIGHTS tab
 * guides there, the star chart picks another. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render).
 *
 * usage: ./wonders [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/mc/mc.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static const char *dir;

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

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        int n = 0, fy = -1, fx = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (ref[i] != lcd[i]) { if (fy < 0) { fy = i / SCREEN_W; fx = i % SCREEN_W; } n++; }
        printf("mismatch frame %d scr %d: %d px, first at %d,%d\n", frames, scr, n, fx, fy);
        mismatches++; memcpy(lcd, ref, sizeof lcd);
    }
}

static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }
static void close_all(void) { for (int i = 0; i < 12 && scr != SC_PLAY; i++) tap(BTN_B); }

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static bool solid(int x, int y, int z) { return (bflag[get(x, y, z)] & F_SOLID) != 0; }
static bool open_cell(int x, int y, int z) { int b = get(x, y, z); return b == AIR || b == WATER || (bflag[b] & F_CROSS); }

/* A place to stand beside the light (feet and head open, something under the feet or water). */
static bool stand_by(const wonder_t *w)
{
    static const int8_t d[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (int dy = 0; dy >= -1; dy--)
        for (int k = 0; k < 8; k++) {
            int x = w->x + d[k][0], y = w->y + dy, z = w->z + d[k][1];
            if (open_cell(x, y, z) && open_cell(x, y + 1, z) && (solid(x, y - 1, z) || get(x, y, z) == WATER)) {
                stand((float)x + 0.5f, (float)y, (float)z + 0.5f);
                return true;
            }
        }
    return false;
}

static const char *const kind_file[NWK] = {"island", "geode", "ruin", "tree", "temple", "spire", "tower"};

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);

    /* a seed with every kind near its start */
    wonder_t found[NWK];
    uint32_t seed = 0;
    for (uint32_t s = 1; s < 400 && !seed; s++) {
        world_reset(s * 7919u);
        int sx = wonder_cell(world_spawn_x()), have = 0;
        for (int cz = -5; cz <= 5; cz++)
            for (int cx = sx - 5; cx <= sx + 5; cx++) {
                wonder_t w;
                if (wonder_in_cell(cx, cz, &w) && !(have >> w.kind & 1)) { found[w.kind] = w; have |= 1 << w.kind; }
            }
        if (have == (1 << NWK) - 1) seed = s * 7919u;
    }
    CHECK(seed, "a seed with all seven kinds near the start");

    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = MC_DAY_LEN / 4;
    toast_clear();
    idle(10);

    /* ---------- asleep on the first day: no pillar, no arrow ---------- */
    const pillar_t *pl;
    int k, gx, gz;
    CHECK(!M.awake && wonders_pillars(&pl) == 0 && !guide_on(&k, &gx, &gz), "day 1: the lights sleep (awake %d)", M.awake);

    /* ---------- the first morning: they wake, a pillar rises, the arrow points ---------- */
    M.tod = MC_DAY_LEN - 3;
    idle(4);
    CHECK(M.day == 2 && M.awake, "morning of day 2: the lights are awake (day %u)", M.day);
    wonder_t nx;
    CHECK(wonders_next(&nx) && !guide_on(&k, &gx, &gz), "a next light, and no arrow: the pillar is the guide (arrow kind %d)", k);
    CHECK(wonders_pillars(&pl) >= 1 && pl[0].kind == PIL_NEXT, "its pillar is in the list");
    CHECK(wonders_rise() > 0, "and rising");
    idle(50);
    CHECK(wonders_rise() == 0, "risen after a second and a half");

    /* ---------- the pillar in the sky: at its bearing, over the sky colour ---------- */
    M.tod = MC_DAY_LEN / 4;
    stand(M.sx, (float)(colh_at(ffloor(M.sx), ffloor(M.sz))), M.sz);
    for (int i = 0; i < 30; i++) {                          /* up in the open air: nothing in front of the sky */
        P.y = 52; P.vy = 0; P.flying = true;
        idle(1);
    }
    aim_at((float)nx.x + 0.5f, P.y + 1.6f + 6.0f, (float)nx.z + 0.5f);
    P.pitch = 0.5f;
    toast_clear();
    idle(3);
    shot("01-pillar");
    int cxp = VX + MC_VIEW_W / 2, beam = 0, beside = 0;     /* rows under the toasts, over the crosshair */
    for (int y = VY + 50; y < VY + 110; y += 4) beam += lcd[y * SCREEN_W + cxp] != sky_col && lcd[y * SCREEN_W + cxp + 1] != sky_col;
    for (int y = VY + 50; y < VY + 110; y += 4) beside += lcd[y * SCREEN_W + cxp + 60] != sky_col;
    CHECK(beam >= 14 && beside <= 2, "a pillar straight ahead in the sky (%d of 15 rows), not beside it (%d)", beam, beside);
    P.yaw += PI_F;
    idle(3);
    beam = 0;
    for (int y = VY + 50; y < VY + 110; y += 4) beam += lcd[y * SCREEN_W + cxp] != sky_col;
    CHECK(beam <= 1, "none behind (%d)", beam);
    P.flying = false;

    /* ---------- every kind: come upon it, light it ---------- */
    int lit0 = M.lit;
    for (int kd = 0; kd < NWK; kd++) {
        wonder_t *w = &found[kd];
        char nm[48];
        toast_clear();                                     /* a look at it: from the side (inside a geode, in the sea at a ruin) */
        if (w->kind == WK_GEODE) { stand((float)w->ax + 0.5f, (float)w->lvl - 1, (float)w->az - 2.5f); P.flying = true; aim_at((float)w->ax + 0.5f, (float)w->ly, (float)w->az + 3.5f); }
        else if (w->kind == WK_RUIN) { stand((float)w->ax + 0.5f, (float)w->ly + 1, (float)w->az + 9.5f); P.flying = true; aim_at((float)w->ax + 0.5f, (float)w->ly, (float)w->az + 0.5f); }
        else {
            int top = w->kind == WK_TREE ? w->lvl + 6 : w->kind == WK_ISLAND ? w->lvl + 2 : w->kind == WK_TOWER ? w->lvl : w->base + 6;
            stand((float)w->ax + 0.5f, (float)top + 2, (float)w->az + 13.5f);
            P.flying = true;
            aim_at((float)w->ax + 0.5f, (float)(top - 6), (float)w->az + 0.5f);
        }
        idle(2);
        snprintf(nm, sizeof nm, "1%d-%s-view", kd, kind_file[kd]); shot(nm);
        P.flying = false;
        int b = get(w->x, w->y, w->z);
        CHECK(b == (w->gold ? GOLDLIGHT : LIGHT), "%s: its light is there (block %d)", kind_file[kd], b);
        CHECK(stand_by(w), "%s: room to stand by its light", kind_file[kd]);
        toast_clear();
        idle(20);
        CHECK(M.seen >> kd & 1, "%s: come upon (seen)", kind_file[kd]);
        aim_at((float)w->x + 0.5f, (float)w->y + 0.5f, (float)w->z + 0.5f);
        idle(1);
        snprintf(nm, sizeof nm, "1%d-%s-light", kd, kind_file[kd]); shot(nm);
        tap(BTN_L);
        CHECK(get(w->x, w->y, w->z) == LIT, "%s: lit (block %d)", kind_file[kd], get(w->x, w->y, w->z));
        CHECK(has_gift(kd), "%s: its gift", kind_file[kd]);
        CHECK(scr == SC_GIFT, "%s: the gift's screen (scr %d)", kind_file[kd], scr);
        snprintf(nm, sizeof nm, "1%d-%s-gift", kd, kind_file[kd]); shot(nm);
        tap(BTN_A);
        if (scr == SC_NAMES) tap(BTN_A);                    /* (the owl: a name) */
        close_all();
        CHECK(scr == SC_PLAY, "%s: back to play (scr %d)", kind_file[kd], scr);
        tap(BTN_L);
        CHECK(M.lit == (uint16_t)(lit0 + kd + 1), "%s: lit once (lit %u)", kind_file[kd], M.lit);
    }
    CHECK(M.gifts == (1 << NWK) - 1, "all seven gifts");
    int nlit = 0;
    for (int i = 0; i < wonders_pillars(&pl); i++) nlit += pl[i].kind == PIL_LIT || pl[i].kind == PIL_GOLD;
    CHECK(nlit >= NWK - 1, "the lit ones stand in the sky (%d)", nlit);

    /* ---------- the LIGHTS tab: A guides to the next; the star chart picks another ---------- */
    guide_off();
    tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);              /* RESUME, GOALS */
    CHECK(scr == SC_GOALS, "GOALS opens (scr %d)", scr);
    tap(BTN_R);
    idle(1);
    shot("20-lights-tab");
    wonder_t before;
    CHECK(wonders_next(&before), "a next light");
    tap(BTN_DOWN); tap(BTN_A);                              /* the chart's first other one */
    wonder_t after;
    CHECK(wonders_next(&after) && (after.cx != before.cx || after.cz != before.cz) && M.tgt_on, "the chart made another the next");
    shot("21-chart-chose");
    tap(BTN_A);                                             /* (the cursor is back on NEXT) guide me */
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_LIGHT && gx == after.x && gz == after.z, "A on NEXT: the arrow (kind %d)", k);

    /* ---------- the arrow turned off stays off, wherever the next light goes ---------- */
    guide_off();
    stand((float)after.x + 300.5f, 60, (float)after.z + 0.5f);
    for (int i = 0; i < 130; i++) { P.flying = true; P.vy = 0; idle(1); }
    CHECK(!guide_on(&k, &gx, &gz), "turned off, the arrow stays off (kind %d)", k);
    stand(M.sx, M.sy, M.sz);                                /* on the ground for the rest */
    idle(10);

    /* ---------- the goodbye card says it ---------- */
    tap(BTN_START);
    tap(BTN_UP); tap(BTN_A);                                /* up from RESUME: the last row, SAVE AND QUIT */
    CHECK(scr == SC_BYE, "the goodbye card (scr %d)", scr);
    shot("30-bye");
    tap(BTN_A);

    printf("wonders: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
