/*
 * hal_dawn.c - the dawn card (PLAN 19.5 step 8, mobs.c dawn_card): when a night you were in ends, one card of what it did.
 *
 *   sleep    a bed pressed at night, the black, the morning: the card has the new day, the night just lived, a line that
 *            matches the hunters' trail (bites counted from TK_HARM, not a guess), one TK_SLEEP 1 in the trail
 *   dawn     a night walked to its end (no bed): the same card; a field of young wheat: the ripe count it says is the
 *            ripe wheat there is
 *   not      a plain boot by day, a bed pressed by day (home only, the day stays), a new world after a night, a dead
 *            player, creative, nights off: no card
 *   closes   the card's toasts are gone 3 s after the last one showed, and a button is never needed
 *
 * usage: build/dawn [shot dir]   (exit status 1 on a failure; with a dir, the card's frame as a PPM)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H];
static int checks, fails;
static const char *dir;

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2); }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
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

static bool has(const char *s, const char *sub) { return strstr(s, sub) != NULL; }

/* the toasts showing now and waiting, joined; n of them */
static int toasts(char a[6][40], char b[6][40])
{
    int n = 0;
    for (int k = 0; k < 6; k++) if (toast_peek(k, a[n], b[n])) n++;
    return n;
}
static int card_at(char a[6][40], int n) { for (int k = 0; k < n; k++) if (has(a[k], "SURVIVED")) return k; return -1; }

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

static void run(uint16_t held, int n, bool keep)
{
    input_t in = {0}; in.held = held;
    for (int i = 0; i < n; i++) { if (keep) P.hp = 20, P.food = 20; runner_sim(in); }
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

/* a walled yard (hunters cannot reach it) with the player in it; returns the floor's top y */
static int yard(uint32_t seed, int mode, int *px, int *pz)
{
    chosen_seed = seed;
    start_world(1, mode);
    S.nights = NIGHTS_NORMAL;
    *px = ffloor(P.x); *pz = ffloor(P.z);
    int fy = ffloor(P.y) + 1;
    for (int x = *px - 5; x <= *px + 5; x++)
        for (int z = *pz - 5; z <= *pz + 5; z++) {
            bool ring = x == *px - 5 || x == *px + 5 || z == *pz - 5 || z == *pz + 5;
            set_block(x, fy - 2, z, STONE); set_block(x, fy - 1, z, STONE);
            for (int y = fy; y <= fy + 6; y++) set_block(x, y, z, ring && y <= fy + 4 ? STONE : AIR);
        }
    mobs_clear(); toast_clear();
    P.x = (float)*px + 0.5f; P.y = (float)fy; P.z = (float)*pz + 0.5f; P.vx = P.vz = P.vy = 0;
    P.hp = 20; P.food = 20;
    run(0, 5, false);
    return fy;
}


/* a night in the open on a cleared field (hal_nights.c's bot), the hp kept up so the player lives to the dawn; torch: one at the feet.
   Returns the card's lines (a, b) and the bites and drives-off the trail logged for the night. */
static bool open_night(uint32_t seed, bool torch, char *ca, char *cb, int *bites, int *lit, int *came, int day, int stop_at)
{
    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    int sx = ffloor(P.x), sz = ffloor(P.z), gy = colh_at(sx, sz);
    S.nights = NIGHTS_NORMAL;
    for (int dz = -24; dz <= 24; dz++) for (int dx = -24; dx <= 24; dx++) {
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 9 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    wave_hold = 0; wild_rest = false;
    climate_hold(0, 0);
    mobs_clear(); toast_clear();
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0};
    if (torch) set_block(sx + 1, gy, sz, TORCH);
    svc_day = 9000 + seed;
    M.day = (uint32_t)day; M.tod = (uint32_t)night_start();
    bool want_stop = stop_at != 0;
    uint32_t t0 = trail_at();
    for (int f = 0; f < 2 * LK_DAY_LEN && (M.day == (uint32_t)day || mood.night); f++) {
        P.x = (float)sx + 0.5f; P.y = (float)gy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.yaw = 0; P.pitch = 0;
        P.hp = 20; P.food = 20;
        toast_clear();
        input_t in = {0};
        runner_sim(in);
        if (stop_at && f % 10 == 9) {                          /* a few bites are enough: the dawn comes now */
            int nb = 0; uint32_t te = trail_at();
            for (uint32_t i = t0; i < te; i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) == TK_HARM && (e.arg & 7) == 2) nb++; }
            if (nb >= stop_at) { M.tod = (uint32_t)(LK_DAY_LEN / 25); M.day++; update_sky(); stop_at = 0; }
        }
    }
    run(0, 3, true);
    char a[6][40], b[6][40];
    int n = toasts(a, b), k = card_at(a, n);
    *bites = *lit = *came = 0;
    uint32_t t1 = trail_at();
    for (uint32_t i = t0; i < t1; i++) { trail_ev_t e = {0}; if (trail_ev(i, &e) != TK_HARM) continue; int st = e.arg & 7; *bites += st == 2; *lit += st == 3; *came += st < 4; }
    if (k < 0) { ca[0] = cb[0] = 0; return false; }
    strcpy(ca, a[k]); strcpy(cb, b[k]);
    if (dir) { for (int i = 0; i < 3; i++) { input_t in = {0}; runner_step(in); } game_render_full(lcd); shot(torch ? "dawn_lit" : want_stop ? "dawn_bitten" : "dawn_many"); }
    return true;
}

int main(int argc, char **argv)
{
    spawn_no_wheat = true;                                 /* no wild wheat by the start (PLAN 20): it would be counted here */
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    int L = LK_DAY_LEN, ns = night_start(), px, pz;
    char a[6][40], b[6][40];

    /* ---------- not: a plain boot by day, and a bed by day ---------- */
    int fy = yard(4242, MODE_SURVIVAL, &px, &pz);
    M.day = 3; M.tod = (uint32_t)(L / 4);
    run(0, 200, true);
    int n = toasts(a, b);
    CHECK(card_at(a, n) < 0, "no card on a plain boot by day");
    set_block(px + 2, fy, pz, BED);
    P.inv[P.sel] = (slot_t){0, 0, 0};
    aim_at((float)px + 2.5f, (float)fy + 0.3f, (float)pz + 0.5f);
    run(BTN_L, 2, true); run(0, 100, true);
    n = toasts(a, b);
    CHECK(M.day == 3 && card_at(a, n) < 0, "a bed by day sets the home and shows no card (day %u)", M.day);

    /* ---------- sleep: the card after a night in a bed ---------- */
    toast_clear();
    M.day = 3; M.tod = (uint32_t)(ns + 2 * TARGET_FPS);
    run(0, 40, true);
    uint32_t t0 = trail_at();
    run(BTN_L, 2, true);
    run(0, 40, true);
    CHECK(M.day == 4, "slept: day 3 became day 4 (day %u)", M.day);
    run(0, 60, true);
    n = toasts(a, b);
    int k = card_at(a, n);
    CHECK(k >= 0, "a card after sleeping (%d toasts: [%s] [%s]; night %d, tod %u)", n, a[0], b[0], mood.night, M.tod);
    if (k >= 0) {
        printf("card: [%s] [%s]", a[k], b[k]);
        if (k + 1 < n) printf(" [%s]", a[k + 1]);
        printf("\n");
        CHECK(!strcmp(a[k], "DAY 4: NIGHT 3 SURVIVED"), "first line has the new day and the night lived: %s", a[k]);
        int bites = 0, came = 0, lit = 0;
        uint32_t t1 = trail_at(); int sl = 0;
        for (uint32_t i = t0; i < t1; i++) { trail_ev_t e = {0}; int kd = trail_ev(i, &e); if (kd == TK_HARM && (e.arg & 7) == 2) bites++; if (kd == TK_HARM && (e.arg & 7) < 4) came++; if (kd == TK_HARM && (e.arg & 7) == 3) lit++; if (kd == TK_SLEEP && (e.arg & 3) == 1) sl++; }
        CHECK(sl == 1, "one dawn card in the trail (%d)", sl);
        CHECK(bites == 0, "the walled yard: no bites (%d)", bites);
        bool none = !strcmp(b[k], "NO HUNTER CAME NEAR");
        CHECK(!has(b[k], "BIT"), "no bites in the trail, none said: %s", b[k]);
        CHECK(none ? came == 0 : came > 0, "the hunter line matches the trail: %s (hunter events %d, driven off %d)", b[k], came, lit);
        CHECK(has(b[k], "DROVE") ? lit > 0 : true, "driven off only if the trail has it");
        CHECK(b[k][0] && strlen(b[k]) <= 26 && strlen(a[k]) <= 26, "lines fit the toast (%zu, %zu chars)", strlen(a[k]), strlen(b[k]));
        if (dir) { for (int i = 0; i < 3; i++) { input_t in = {0}; runner_step(in); } game_render_full(lcd); shot("dawn_sleep"); }
    }
    /* closes by itself: 3 s per toast */
    run(0, 4 * 3 * TARGET_FPS, true);
    n = toasts(a, b);
    CHECK(n == 0, "the card closes by itself (%d toasts left)", n);

    /* ---------- dawn: a night walked to its end; young wheat on the way ---------- */
    fy = yard(4243, MODE_SURVIVAL, &px, &pz);
    int planted = 0;
    for (int x = px - 3; x <= px + 3; x++) for (int z = pz - 3; z <= pz + 3; z++) if (x != px || z != pz) { set_block(x, fy - 1, z, FARMLAND); set_block(x, fy, z, CROP1); planted++; }
    M.day = 5; M.tod = (uint32_t)(ns - 2 * TARGET_FPS);
    t0 = trail_at();
    for (int i = 0; i < 4000 && !mood.night; i++) run(0, 1, true);   /* the dark sets in a little after dusk */
    run(0, 2, true);
    int ripe0 = 0;
    for (int x = px - 3; x <= px + 3; x++) for (int z = pz - 3; z <= pz + 3; z++) ripe0 += get(x, fy, z) == CROP2;
    M.tod = (uint32_t)(L - 3 * 60 * TARGET_FPS);                 /* three minutes of night left: the field gets its ticks */
    run(0, 3 * 60 * TARGET_FPS + 90, true);
    for (int i = 0; i < 4000 && mood.night; i++) run(0, 1, true);   /* the dark lifts a little after the day turns */
    run(0, 3, true);
    CHECK(M.day == 6, "the day turned (day %u)", M.day);
    n = toasts(a, b);
    k = card_at(a, n);
    CHECK(k >= 0, "a card at the natural dawn (%d toasts; night %d, tod %u, hp %d)", n, mood.night, M.tod, P.hp);
    if (k >= 0) {
        CHECK(!strcmp(a[k], "DAY 6: NIGHT 5 SURVIVED"), "dawn: %s", a[k]);
        int ripe = 0, young = 0;
        for (int x = px - 3; x <= px + 3; x++) for (int z = pz - 3; z <= pz + 3; z++) { ripe += get(x, fy, z) == CROP2; young += get(x, fy, z) == CROP0 || get(x, fy, z) == CROP1; }
        printf("dawn: [%s] [%s] [%s]  wheat ripe %d, young %d of %d\n", a[k], b[k], k + 1 < n ? a[k + 1] : "", ripe, young, planted);
        int said = 0;
        if (k + 1 < n && has(a[k + 1], "RIPE")) said = a[k + 1][0] == 'A' ? 1 : atoi(a[k + 1]);
        ripe -= ripe0;                                          /* (the card counts from the dark's start) */
        CHECK(ripe > 0, "the field ripened some in the night (%d): the check has something to compare", ripe);
        int eaten = 0;                                          /* (the raiders: a rabbit is drawn to this field, PLAN 20) */
        for (uint32_t i = t0, te = trail_at(); i < te; i++) { trail_ev_t e = {0}; eaten += trail_ev(i, &e) == TK_NIGHT && e.arg == 126; }
        CHECK(said == ripe + eaten, "the card says the wheat that ripened: said %d, there are %d and %d eaten", said, ripe, eaten);
    }


    /* ---------- a night in the open: a hunter bites; the card says the bites the trail logged ---------- */
    {
        char ca[40], cb[40]; int bites, lit, came, got = 0, seen = 0;
        for (uint32_t sd = 7001; sd < 7006 && !got; sd++) {
            bool ok = open_night(sd, false, ca, cb, &bites, &lit, &came, 3, 2);
            seen++;
            printf("  seed %u: card %d [%s] [%s] bites %d lit %d came %d\n", sd, ok, ca, cb, bites, lit, came);
            if (ok && bites > 0) {
                got = 1;
                char want[40];
                snprintf(want, sizeof want, bites >= 10 ? "A HUNTER BIT YOU MANY TIMES" : bites > 1 ? "A HUNTER BIT YOU %d TIMES" : "A HUNTER BIT YOU ONCE", bites);
                printf("bitten: [%s] [%s] (trail: %d bites, %d driven off)\n", ca, cb, bites, lit);
                CHECK(!strcmp(cb, want), "the bite line matches the trail: said [%s], wanted [%s]", cb, want);
                CHECK(!strcmp(ca, "DAY 4: NIGHT 3 SURVIVED"), "the day line: %s", ca);
            }
        }
        CHECK(got, "a hunter bit the player in the open on one of %d lands", seen);
        /* a whole night bitten without end (hp kept up by the test): the count saturates, the card says so */
        bool ok = open_night(7001, false, ca, cb, &bites, &lit, &came, 3, 0);
        CHECK(ok && bites >= 10 && !strcmp(cb, "A HUNTER BIT YOU MANY TIMES"), "a night of %d bites: [%s]", bites, cb);

        /* a torch at the feet: a hunter comes, is driven off, no bite */
        got = 0;
        for (uint32_t sd = 7001; sd < 7006 && !got; sd++) {
            bool ok = open_night(sd, true, ca, cb, &bites, &lit, &came, 3, 0);
            if (ok && came > 0 && lit > 0 && bites == 0) {
                got = 1;
                printf("lit: [%s] [%s] (trail: %d bites, %d driven off)\n", ca, cb, bites, lit);
                CHECK(!strcmp(cb, "YOUR LIGHT DROVE IT OFF"), "lit and unbitten: %s", cb);
            }
        }
        CHECK(got, "a hunter came to a lit player and was driven off, no bite");
    }

    /* ---------- not: a new world after a night, a dead player, creative, nights off ---------- */
    fy = yard(4244, MODE_SURVIVAL, &px, &pz);
    M.day = 7; M.tod = (uint32_t)(ns + TARGET_FPS);
    run(0, 90, true);
    fy = yard(4245, MODE_SURVIVAL, &px, &pz);                  /* a new world by day, the old night still in the statics */
    M.day = 2; M.tod = (uint32_t)(L / 3);
    run(0, 300, true);
    n = toasts(a, b);
    CHECK(card_at(a, n) < 0, "no card in a new world after leaving a night");

    fy = yard(4246, MODE_SURVIVAL, &px, &pz);
    M.day = 7; M.tod = (uint32_t)(ns + TARGET_FPS);
    run(0, 90, true);
    P.hp = 0;
    M.tod = (uint32_t)(L - 10); run(0, 40, false);
    n = toasts(a, b);
    CHECK(card_at(a, n) < 0, "no card for a player who died in the night");

    fy = yard(4247, MODE_CREATIVE, &px, &pz);
    M.day = 7; M.tod = (uint32_t)(ns + TARGET_FPS);
    run(0, 90, true);
    M.tod = (uint32_t)(L - 10); run(0, 90, true);
    n = toasts(a, b);
    CHECK(card_at(a, n) < 0, "no card in creative");

    fy = yard(4248, MODE_SURVIVAL, &px, &pz);
    S.nights = NIGHTS_NONE;
    M.day = 7; M.tod = (uint32_t)(ns + TARGET_FPS);
    run(0, 90, true);
    M.tod = (uint32_t)(L - 10); run(0, 90, true);
    n = toasts(a, b);
    CHECK(card_at(a, n) < 0, "no card with nights off");
    (void)fy;

    printf("dawn: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
