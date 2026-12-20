/*
 * hal_stuck.c - the "if stuck" signs (PLAN 19.8 step 9 part B, src/stuck.c). For each of the five signs, in a new survival world:
 *   hit    a stuck player sees it within its time + 2 s (wood 90 s, craft 60 s, stone 120 s, dusk: 20 s before sunset, place 60 s), and the picture differs
 *          from the same frame of the same world with the signs off (stuck_off); where it differs (bounding box) is printed
 *   done   a player who has done the thing (log got, table made, stone mined, torch made, table put down) never sees it, for 10 s past its time
 *   creat  a creative world never shows any, with every condition met
 * One child process per scenario. PPM of each sign's frame: STUCK_SHOT=dir (stuck<h>.ppm). usage: build/stuck   (exit 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <sys/wait.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"
#include "render.h"
#include "ui.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

#define SEED 7131u
#define FPSN TARGET_FPS
static const char *const hname[5] = {"wood", "craft", "stone", "dusk", "place"};
static const int tsec[5] = {90, 60, 120, 20, 60};            /* its time (dusk: seconds before sunset the amber and the call begin) */
enum { MODE_HIT, MODE_DONE, MODE_ALL };

typedef struct { int hit_s10, hit_f, shown, amber, ping, sky; } res_t;   /* hit time in tenths of a second since the stuck began; its frame */

static uint16_t pic[SCREEN_W * SCREEN_H];

static void setup(int h, int mode)
{
    if (h != 0 || mode == MODE_ALL) goal(G_LOG);                       /* the others: wood is not what they are stuck at */
    if (mode == MODE_ALL) { goal(G_PICK1); inv_add(LOG, 4); inv_add(TABLE, 1); M.tod = (uint32_t)(night_start() - 20 * FPSN - 3 * FPSN); return; }
    if (h == 0 && mode == MODE_DONE) goal(G_LOG);
    if (h == 1) { if (mode == MODE_DONE) goal(G_TABLE); inv_add(LOG, 4); }
    if (h == 4) { goal(G_TABLE); if (mode != MODE_DONE) inv_add(TABLE, 1); }   /* made; done: put down (not in the bag) */
    if (h == 2) { goal(G_PICK1); if (mode == MODE_DONE) goal(G_STONE); }
    if (h == 3) { if (mode == MODE_DONE) goal(G_TORCH); M.tod = (uint32_t)(night_start() - 20 * FPSN - 3 * FPSN); }
}

/* one run of a new world. render_f < 0: run until the sign shows (or limit_s), draw SETTLE frames later and return that frame; else draw at frame render_f */
static res_t run(int h, int mode, bool off, int limit_s, int render_f, uint32_t seed)
{
    res_t r; memset(&r, 0, sizeof r); r.hit_s10 = r.hit_f = -1;
    chosen_seed = seed;
    start_world(1, mode == MODE_ALL ? MODE_CREATIVE : MODE_SURVIVAL);
    for (int i = 0; i < 40; i++) { input_t z = {0}; runner_sim(z); }    /* the arrival fade */
    setup(h, mode);
    stuck_off = off;
    uint32_t f0 = h == 0 ? 0 : M.frames;                              /* (the wood sign counts from the world's start) */
    float yaw0 = P.yaw;
    int settle = h == 0 ? 4 : 1, left = -1, late = -1;
    for (int f = 0; f < limit_s * FPSN; f++) {
        P.hp = 20; P.food = 20;
        if (h == 2 && mode == MODE_HIT && f >= tsec[2] * FPSN - 2) P.yaw = yaw0 + (float)((f / 8) % 6) * 1.0472f;   /* the player looks round */
        input_t z = {0};
        runner_sim(z);
        if (mode == MODE_ALL) { if (stuck_amber()) r.amber++; continue; }
        if (render_f < 0 && r.hit_s10 < 0 && stuck_shown(h) > 0) { r.hit_s10 = (int)((M.frames - f0) * 10 / FPSN); left = settle; }
        if (left > 0) left--;
        if (left == 0 || (render_f >= 0 && f == render_f && late < 0)) {
            game_render_full(pic); r.hit_f = f; r.ping = ping_kinds(); left = -2;
            if (h != 3) break;
            late = f + 10 * FPSN;                                         /* the amber is read 10 s on */
        }
        if (late >= 0 && f == late) { r.amber = stuck_amber(); r.sky = sky_col; break; }
    }
    for (int k = 0; k < 5; k++) if (stuck_shown(k)) r.shown |= 1 << k;
    return r;
}

typedef struct { res_t a, b; int diff, x0, y0, x1, y1; int nseeds, nhit, tmin, tmax, seed_shown; } out_t;

static void child(int h, int mode, int fd)
{
    runner_init();
    static out_t o; static uint16_t A[SCREEN_W * SCREEN_H];
    int lim = mode == MODE_ALL ? 140 : mode == MODE_DONE ? tsec[h] + (h == 3 ? 40 : 10) : tsec[h] + 8 + (h == 3 ? 20 : 0);
    int ns = mode != MODE_HIT ? 1 : h == 2 ? 12 : 4;                   /* hits: several lands (the stone one needs bare stone in sight) */
    o.nseeds = ns; o.tmin = 99999; o.tmax = -1;
    bool shot = false;
    for (int k = 0; k < ns; k++) {
        uint32_t seed = SEED + 131u * (uint32_t)k;
        res_t a = run(h, mode, false, lim, -1, seed);
        if (k == 0 || (!shot && a.hit_f >= 0)) o.a = a;
        if (mode != MODE_HIT) break;
        if (a.hit_f < 0) continue;
        o.nhit++; if (a.hit_s10 < o.tmin) o.tmin = a.hit_s10; if (a.hit_s10 > o.tmax) o.tmax = a.hit_s10;
        if (shot) continue;
        shot = true; o.seed_shown = (int)seed;
        memcpy(A, pic, sizeof A);
        o.b = run(h, mode, true, lim, a.hit_f, seed);
        o.x0 = o.y0 = 9999; o.x1 = o.y1 = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (A[i] != pic[i]) {
            int x = i % SCREEN_W, y = i / SCREEN_W; o.diff++;
            if (x < o.x0) o.x0 = x; if (x > o.x1) o.x1 = x; if (y < o.y0) o.y0 = y; if (y > o.y1) o.y1 = y;
        }
        const char *dir = getenv("STUCK_SHOT");
        if (dir) {
            for (int w = 0; w < 2; w++) {
                char p[256]; snprintf(p, sizeof p, "%s/stuck_%s%s.ppm", dir, hname[h], w ? "_off" : ""); FILE *f = fopen(p, "wb"); if (!f) continue;
                fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
                for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { uint16_t c = w ? pic[i] : A[i]; unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)}; fwrite(rgb, 1, 3, f); }
                fclose(f);
            }
        }
    }
    if (write(fd, &o, sizeof o) < 0) _exit(1);
    _exit(0);
}

static int checks, fails;
static void check(bool ok, const char *what, const char *detail) { checks++; if (!ok) fails++; printf("  %-4s %s%s%s\n", ok ? "ok" : "FAIL", what, detail[0] ? ": " : "", detail); }

int main(void)
{
    enum { N = 11 };                                                   /* 5 hits, 5 dones, 1 creative */
    int fd[N][2]; pid_t pid[N];
    for (int k = 0; k < N; k++) {
        int h = k % 5, mode = k < 5 ? MODE_HIT : k < 10 ? MODE_DONE : MODE_ALL;
        if (pipe(fd[k])) return 2;
        pid[k] = fork();
        if (pid[k] == 0) { close(fd[k][0]); child(h, mode, fd[k][1]); }
        close(fd[k][1]);
    }
    static out_t o[N];
    for (int k = 0; k < N; k++) { size_t got = 0; while (got < sizeof o[k]) { ssize_t n = read(fd[k][0], (char *)&o[k] + got, sizeof o[k] - got); if (n <= 0) break; got += (size_t)n; } int st; waitpid(pid[k], &st, 0); if (got < sizeof o[k] || !WIFEXITED(st) || WEXITSTATUS(st)) { printf("child %d failed\n", k); fails++; } }
    char d[160];
    for (int h = 0; h < 5; h++) {
        out_t *x = &o[h];
        int lo = h == 3 ? 30 : tsec[h] * 10, hi = lo + 20;            /* dusk: the run starts 3 s before the window */
        snprintf(d, sizeof d, "%d of %d lands, first at %d.%d s, last %d.%d s (band %d-%d s)", x->nhit, x->nseeds, x->tmin / 10, x->tmin % 10, x->tmax / 10, x->tmax % 10, lo / 10, hi / 10);
        check(h == 2 ? x->nhit >= 1 : x->nhit == x->nseeds, hname[h], d);
        check(x->nhit > 0 && x->tmin >= lo && x->tmax <= hi, "  within its time + 2 s", d);
        snprintf(d, sizeof d, "%d pixels differ, box x %d-%d y %d-%d", x->diff, x->x0, x->x1, x->y0, x->y1);
        check(x->diff > 0, "  picture differs from the same frame with signs off", d);
        if (h == 1) check(x->y0 >= SCREEN_H - 40 || x->y1 >= SCREEN_H - 40, "  ...in the hotbar (bottom 40 rows)", d);
        if (h == 3) { snprintf(d, sizeof d, "amber %d, ping kinds %d, sky %04x vs %04x", x->a.amber, x->a.ping, x->a.sky, x->b.sky); check(x->a.amber > 0 && (x->a.ping >> PING_HUNT & 1) && x->a.sky != x->b.sky, "  amber sky and the hunter's ping", d); }
        else if (h != 1) check(x->y0 < SCREEN_H - 40, "  ...in the world's view", d);
    }
    for (int h = 0; h < 5; h++) { snprintf(d, sizeof d, "shown mask %d", o[5 + h].a.shown); check(o[5 + h].a.shown == 0, h == 0 ? "done wood: none" : h == 1 ? "done craft: none" : h == 2 ? "done stone: none" : h == 3 ? "done torch: none" : "done place: none", d); }
    snprintf(d, sizeof d, "shown mask %d, amber frames %d", o[10].a.shown, o[10].a.amber);
    check(o[10].a.shown == 0 && o[10].a.amber == 0, "creative with every condition met: none", d);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
