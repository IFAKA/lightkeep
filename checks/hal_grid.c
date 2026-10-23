/*
 * hal_grid.c - developer test for the photo album's grid: 20 photos, pictures
 * made one by one behind the grid, the cursor, paging, open and back. Every frame
 * is also checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/grid [outdir=shots-grid]   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches;
static const char *dir = "shots-grid";
static int checks, fails;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("FAIL: %s\n", what); } } while (0)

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
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31),
                                (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("  %s\n", path);
}

static void step(uint16_t held, int8_t lx, int8_t ly, int8_t rx, int8_t ry)
{
    input_t in = {held, 0, lx, ly, rx, ry, 0, 0};
    runner_step(in);
    game_render_full(ref);                 /* the same check as the selftest */
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0, 0, 0, 0, 0); }
static void wait_loaded(void) { for (int i = 0; i < 600 && photos_loading(); i++) step(0, 0, 0, 0, 0); }   /* (a world made over frames) */
static void tap(uint16_t b) { step(b, 0, 0, 0, 0); step(0, 0, 0, 0, 0); }

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) dir = argv[1];
    mkdir(dir, 0755);
    runner_init();
    idle(5);
    start_world(2, MODE_SURVIVAL);
    idle(2);
    camera_open();
    M.tod = 1000; tap(BTN_R);
    for (int i = 0; i < 3000 && photo_rec_busy(); i++) step(0, 0, 0, 0, 0);
    for (int i = 1; i < 20; i++) photo_dev_clone((uint32_t)(1000 + i * 700));
    CHECK("twenty photos", photos_count() == 20);
    world_progressive = true;                          /* (as the window: the world grows over frames) */
    tap(BTN_START); tap(BTN_B);                           /* (START leaves the free view) */
    idle(2);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);        /* RESUME, PLAN, PLACES, PHOTOS */
    tap(BTN_A);                                         /* PHOTOS */
    CHECK("PHOTOS opens", scr == SC_PHOTOS);
    idle(1300);                                         /* a picture per photo made over ~70 frames, one photo at a time */
    shot("g1-grid");
    CHECK("the grid, not a photo", photo_rect().w == 296);
    tap(BTN_RIGHT); tap(BTN_DOWN); idle(2);
    shot("g2-moved");
    tap(BTN_R); idle(2);
    shot("g3-page2");
    tap(BTN_L); idle(2);
    tap(BTN_A); wait_loaded(); idle(2);                                /* open the one under the cursor */
    CHECK("a photo opens", photo_rect().w != 296 && scr == SC_PHOTOS);
    shot("g4-photo");
    uint32_t t = M.tod;
    CHECK("the cursor: 0, right, down (6), page on (19), page back (4): the 16th photo", t == 1000 + 15 * 700);
    tap(BTN_B); idle(2);
    CHECK("B: the grid again", photo_rect().w == 296);
    rect_t g = photo_rect();
    int back = 0, black = 0, lit = 0, grid_up = 0;     /* the live world is made behind the grid while it is looked at: the grid stays, the margin is one flat colour, the screen is never black */
    for (int i = 0; i < 150; i++) {
        step(0, 0, 0, 0, 0);
        if (photo_coming_back()) black++;
        if (photo_rect().w == 296) grid_up++;
        if (!photos_loading()) continue;
        back++;
        if (world_loading())                           /* (the frame it is all in shows the whole world, which is right) */
            for (int p = 1; p < g.y * SCREEN_W; p++)   /* the rows above the grid: nothing of the half-made world */
                if (lcd[p] != lcd[0]) { lit++; break; }
    }
    CHECK("the live world is made behind the grid at the normal pace (frames)", back > 10);
    CHECK("the grid stays up and the screen is never black", grid_up == 150 && black == 0);
    CHECK("nothing of the half-made world shows around the grid", g.y > 0 && lit == 0);
    CHECK("the world is in by the time B is pressed", !photos_loading());
    shot("g5-grid-world-back");
    tap(BTN_B);                                        /* the world is in: out of the album at once */
    CHECK("B: out of the album at once", scr != SC_PHOTOS);
    idle(2);                                           /* the quick way: PHOTOS, a photo, back, back at once */
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);
    idle(300);
    tap(BTN_A); wait_loaded(); idle(2);
    tap(BTN_B);
    int fr = 0;
    step(BTN_B, 0, 0, 0, 0);
    while (scr == SC_PHOTOS && fr < 60) { step(0, 0, 0, 0, 0); fr++; }
    CHECK("B, B at once: out of the album within 8 frames, no words", scr != SC_PHOTOS && fr <= 8);
    tap(BTN_B);                                        /* close the menu while the world still grows: play runs at once (no freeze) */
    float px = P.x, pz = P.z;
    for (int i = 0; i < 20; i++) step(0, 0, -100, 0, 0);
    CHECK("closing the menu: you walk at once while the world grows", scr == SC_PLAY && (P.x != px || P.z != pz));
    int dark = 0, panel = 0;                           /* the menu stands over the world as far as it is made (far fog beyond), never a dark panel; settled by the tick under any screen */
    shot("g6-menu-after-quick-back");
    for (int i = 0; i < 200 && (world_loading() || photos_loading()); i++) { step(0, 0, 0, 0, 0); if (photo_coming_back()) dark++; if (world_loading()) panel++; if (i == 5) shot("g7-menu-growing"); }
    CHECK("no dark panel while the world grows back", panel == 0);
    CHECK("the world comes back under the menu and settles", !world_loading() && !photos_loading() && scr != SC_PHOTOS && dark == 0);
    printf("grid: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
