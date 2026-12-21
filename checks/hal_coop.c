/*
 * hal_coop.c - two copies of the game in two processes (src/coop.c): each must get the other's place and the other's
 * placed block. A's last frame, with B standing in front, is written to DIR/coop.ppm.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"
#include "menus.h"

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

static int run(int who)
{
    input_t in = {0};
    runner_init();
    int bx = 0, by = 0, bz = 0;
    float ax = 0, ay, az = 0, aw, ex, ey, ez, ew;
    for (int f = 0; f < 300; f++) {
        runner_step(in);
        usleep(10000);
        if (f == 60) {
            bx = (int)P.x + 1; by = (int)P.y + 3; bz = (int)P.z;
            if (who) { P.x += fcos(P.yaw) * 3; P.z += fsin(P.yaw) * 3; }
        }
        if (f == 200 && who) P.x += fsin(P.yaw) * 1.5f, P.z -= fcos(P.yaw) * 1.5f;
        if (f == 190 && !who) shot("coop0");
        if (f == 180 && !who) coop_peer(&ax, &ay, &az, &aw);
        if (f == 120) CHECK(set_block(bx + who, by, bz, who ? TORCH : PLANKS), "%d could not place", who);
    }
    float x, y, z, yaw;
    CHECK(coop_peer(&x, &y, &z, &yaw), "%d does not see the other", who);
    CHECK(get(bx + !who, by, bz) == (who ? PLANKS : TORCH), "%d did not get the other's block", who);
    if (!who && coop_peer(&ex, &ey, &ez, &ew)) CHECK((ex - ax) * (ex - ax) + (ez - az) * (ez - az) > 0.25f, "the other's walk: %.2f %.2f to %.2f %.2f", ax, az, ex, ez);
    CHECK(coop_ping() >= 0 && coop_ping() < 500, "%d ping %d", who, coop_ping());
    CHECK(who == 0 || M.day >= 1, "clock");
    if (!who) shot("coop");
    menu_open(SC_PAUSE, 0);
    for (int f = 0; f < 20; f++) { runner_step(in); usleep(10000); }
    if (!who) shot("pause");
    menu_push(SC_PLAYERS, 0);
    for (int f = 0; f < 20; f++) { runner_step(in); usleep(10000); }
    if (!who) shot("players");
    printf("player %d: ping %d ms, clock %u\n", who, coop_ping(), (unsigned)M.tod);
    printf("player %d: %d checks, %d failed\n", who, checks, fails);
    fflush(stdout);
    return fails != 0;
}

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : NULL;
    pid_t b = fork();
    if (!b) _exit(run(1));
    int a = run(0), st = 1;
    waitpid(b, &st, 0);
    return a || st;
}
