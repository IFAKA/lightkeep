/*
 * hal_coop.c - two copies of the game in two processes (src/coop.c): each must get the other's place and the other's
 * placed block. With LK_RELAY set (build/relay running) they meet through the relay by code instead of on the LAN.
 * A's last frame, with B standing in front, is written to DIR/coop.ppm.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "runner.h"
#include "svc_mem.h"
#include <math.h>
#include "lightkeep.h"
#include "menus.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static const char *dir;
static int code_pipe[2];
static int early_x, early_y, early_z, listed, asked_at;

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

static int run(int who)
{
    input_t in = {0};
    runner_init();
    memcpy(S.pname, who ? "SAM     " : "ALEX    ", 8);
    S.hood = (uint8_t)(who ? 1 : 0);
    int bx = 0, by = 0, bz = 0;
    float ax = 0, ay, az = 0, aw, ex, ey, ez, ew;
    float sx = 0, sy = 0, sz = 0;
    for (int f = 0; f < 500; f++) {
        runner_step(in);
        /* the real path: player 1 opens, player 2 looks, asks, is let in; the friend's world is the host's */
        if (!who && in_world && coop_mode() == COOP_OFF) { coop_open(); if (coop_far()) CHECK(write(code_pipe[1], coop_code(), 4) == 4, "code not sent"); CHECK(set_block((int)P.x, (int)P.y + 6, (int)P.z, COBBLE), "block before the friend came"); early_x = (int)P.x; early_y = (int)P.y + 6; early_z = (int)P.z; }
        if (who && f == 5) { chosen_seed = 7; start_world(-1, MODE_SURVIVAL); menu_open(SC_TITLE, 0); menu_push(SC_JOIN, 0); coop_seek(); }      /* a world of its own first: the join must replace it */
        if (who && f == 6 && coop_far()) { char c[4]; CHECK(read(code_pipe[0], c, 4) == 4, "no code"); entry_open(E_ROOM, 0); for (int k = 0; k < 3; k++) runner_step(in); shot("code"); menu_pop(); coop_join_code(c); }
        if (who && coop_mode() == COOP_SEEK && coop_found()) { if (!listed) { listed = f; } if (f == listed + 3) { shot("join"); coop_ask(0); menu_open(SC_PLAY, 0); } }
        if (!who && coop_asked()) { if (!asked_at) { asked_at = f; menu_open(SC_PAUSE, 0); menu_push(SC_PLAYERS, 0); } if (f == asked_at + 3) { shot("asked"); menu_open(SC_PLAY, 0); coop_answer(true); } }
        if (in_world && (!who || coop_mode() == COOP_GUEST) && !sy) sx = P.x, sy = P.y, sz = P.z;
        usleep(10000);
        if (f == 60) {
            bx = (int)P.x + 1; by = (int)P.y + 3; bz = (int)P.z;
            if (who) { P.x += fcos(P.yaw) * 3; P.z += fsin(P.yaw) * 3; }
        }
        /* give and fight: stand 2 apart and face each other */
        if (f == 210) { P.inv[P.sel] = (slot_t){PLANKS, who ? 0 : 5, 0}; if (!who) { float ox, oy, oz, ow; coop_peer(&ox, &oy, &oz, &ow); P.x = ox + 2; P.y = oy; P.z = oz; P.vy = 0; } }
        if (f >= 230) {
            float ox, oy, oz, ow;
            if (coop_peer(&ox, &oy, &oz, &ow)) { P.yaw = atan2f(oz - P.z, ox - P.x); P.pitch = atan2f(oy + 0.9f - (P.y + 1.6f), hypotf(ox - P.x, oz - P.z)); }
        }
        in = (input_t){0};
        if ((f == 250 && !who) || (who && f >= 280 && f < 430 && f % 10 == 0 && !P.inv[P.sel].n)) in.pressed = in.held = BTN_L;
        if (f == 320 && !who) coop_fight_toggle();
        if (f == 340 && !who) in.pressed = in.held = BTN_R;
        if (f == 360 && who) { CHECK(P.hp == 20, "hit with fight off: %d", P.hp); coop_fight_toggle(); }
        if (f >= 390 && f % 15 == 0 && !who) in.pressed = in.held = BTN_R;
        if (f == 200 && who) P.x += fsin(P.yaw) * 1.5f, P.z -= fcos(P.yaw) * 1.5f;
        if (f == 190 && !who) shot("coop0");
        if (f == 180 && !who) coop_peer(&ax, &ay, &az, &aw);
        if (f == 120) CHECK(set_block(bx + who, by, bz, who ? TORCH : PLANKS), "%d could not place", who);
    }
    int have = P.inv[P.sel].n;
    CHECK(have == (who ? 1 : 4), "%d give: has %d", who, have);
    CHECK(who ? P.hp < 20 : P.hp == 20, "%d fight: hp %d", who, P.hp);
    float x, y, z, yaw;
    CHECK(coop_peer(&x, &y, &z, &yaw), "%d does not see the other", who);
    CHECK(get(bx + !who, by, bz) == (who ? PLANKS : TORCH), "%d did not get the other's block", who);
    if (!who && coop_peer(&ex, &ey, &ez, &ew)) CHECK((ex - ax) * (ex - ax) + (ez - az) * (ez - az) > 0.25f, "the other's walk: %.2f %.2f to %.2f %.2f", ax, az, ex, ez);
    CHECK(coop_ping() >= 0 && coop_ping() < 500, "%d ping %d", who, coop_ping());
    CHECK(coop_mode() == (who ? COOP_GUEST : COOP_HOST), "%d mode %d", who, coop_mode());
    if (who) CHECK(cur_slot <= 0, "the friend's world has slot %d", cur_slot);
    if (who) CHECK(get((int)sx, (int)sy + 6, (int)sz) == COBBLE || get((int)sx - 1, (int)sy + 6, (int)sz) == COBBLE || get((int)sx + 1, (int)sy + 6, (int)sz) == COBBLE, "the block built before joining did not come");
    if (!who) CHECK(coop_friends[0].bag.has && coop_friends[0].bag.inv[P.sel].id == PLANKS, "the friend's items are not kept here: %d", coop_friends[0].bag.has);
    if (!who) CHECK(!memcmp(coop_friends[0].name, "SAM     ", 8) && coop_friends[0].who && !coop_friends[1].who, "the friend is not remembered by name");
    CHECK(!strcmp(coop_peer_name(), who ? "ALEX" : "SAM"), "%d the other's name: %s", who, coop_peer_name());
    CHECK(who == 0 || M.day >= 1, "clock");
    if (!who) shot("coop");
    /* stress, at the game's 30 frames a second: both walk, place and break (coop_bot); measure how the other moves here */
    float px = 0, pz = 0, step_max = 0, ms_max = 0, ms_sum = 0;
    int frozen = 0, n = 0;
    for (int f = 0; f < 420; f++) {
        in = (input_t){0};
        coop_bot(40);
        uint32_t t0 = hal_time_us();
        runner_step(in);
        float ms = (float)(hal_time_us() - t0) / 1000.0f;
        ms_sum += ms; if (ms > ms_max) ms_max = ms;
        float ox, oy, oz, ow;
        if (coop_peer(&ox, &oy, &oz, &ow) && f > 60 && f < 360) {
            float d = hypotf(ox - px, oz - pz);
            if (n++) { if (d < 0.02f) frozen++; if (d > step_max) step_max = d; }
            px = ox; pz = oz;
        }
        if (ms < 33) usleep((useconds_t)((33 - ms) * 1000));
        if (!who && f % 45 == 0 && f >= 90 && f <= 225) { char n[12]; snprintf(n, sizeof n, "side%d", f / 45 - 1); shot(n); }
    }
    /* the other's row must be here as it was built: 40 toggles leave cells 0..19 placed, then all broken */
    int cx = (int)floorf(sx), cy = (int)sy + 3, cz = (int)floorf(sz), left = 0, mine = 0;
    for (int i = 0; i < 20; i++) {
        float c = (float)i * 0.314159f;
        int x = cx + (int)lroundf(fcos(c) * 5), z = cz + (int)lroundf(fsin(c) * 5);
        left += get(x, cy + 1 + !who, z) != AIR;
        mine += get(x, cy + 1 + who, z) != AIR;
    }
    CHECK(!left && !mine, "%d rows differ: other's %d, mine %d blocks left", who, left, mine);
    CHECK(!frozen, "%d the other stands still %d of %d frames", who, frozen, n);
    CHECK(step_max < 0.2f, "%d the other jumps %.2f blocks in a frame", who, step_max);
    printf("player %d: other frozen %d/%d frames, biggest step %.2f, frame avg %.1f ms max %.1f ms\n", who, frozen, n, step_max, ms_sum / 420, ms_max);
    menu_open(SC_PAUSE, 0);
    for (int f = 0; f < 20; f++) { runner_step(in); usleep(10000); }
    if (!who) shot("pause");
    menu_push(SC_PLAYERS, 0);
    for (int f = 0; f < 20; f++) { runner_step(in); usleep(10000); }
    if (!who) shot("players");
    if (!who) { menu_open(SC_PAUSE, 0); menu_push(SC_JOIN, 0); for (int f = 0; f < 5; f++) runner_step(in); }
    if (who) CHECK(M.seed == 42, "not the host's world: seed %u", (unsigned)M.seed);
    /* the host quits: the friend goes back to the title */
    menu_open(SC_PLAY, 0);
    if (!who) { quit_to_title_fade(); for (int f = 0; f < 90; f++) { runner_step(in); usleep(20000); } }
    else { int f = 0; while (in_world && f++ < 600) { runner_step(in); usleep(20000); } CHECK(!in_world && coop_mode() == COOP_OFF, "still in the world after the host quit (mode %d)", coop_mode()); }
    printf("player %d: ping %d ms, clock %u\n", who, coop_ping(), (unsigned)M.tod);
    printf("player %d: %d checks, %d failed\n", who, checks, fails);
    fflush(stdout);
    return fails != 0;
}

/* "coop-check partner": the other end for a board on the desk. Opens its world, lets the friend in, lays a
 * block beside them every few seconds and says once a second what it sees. */
static int partner(void)
{
    input_t in = {0};
    runner_init();
    int seen_at = 0;
    for (int f = 0; f < 30 * 600; f++) {
        runner_step(in);
        if (in_world && coop_mode() == COOP_OFF) { coop_open(); printf("code %s\n", coop_code()); }
        if (coop_asked()) { coop_answer(true); printf("let in at %d s\n", f / 30); }
        float x, y, z, yaw;
        if (coop_peer(&x, &y, &z, &yaw)) {
            if (!seen_at) seen_at = f;
            if (f % 90 == 0) set_block((int)x + 2, (int)y + 1, (int)z, PLANKS);
            if (f % 30 == 0) printf("friend at %.1f %.1f %.1f, ping %d ms\n", x, y, z, coop_ping());
        } else if (seen_at) { printf("friend gone after %d s\n", (f - seen_at) / 30); break; }
        fflush(stdout);
        usleep(33000);
    }
    return !seen_at;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "partner")) { code_pipe[1] = 1; return partner(); }
    dir = argc > 1 ? argv[1] : NULL;
    if (pipe(code_pipe)) return 1;
    pid_t b = fork();
    if (!b) _exit(run(1));
    int a = run(0), st = 1;
    waitpid(b, &st, 0);
    return a || st;
}
