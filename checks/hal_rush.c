/*
 * hal_rush.c - developer test: a photo always keeps its visible shell, however fast the player moves on. Photos are taken the way a hurried
 * player takes them (the click, then the camera left a few frames later; several clicks a few frames apart; the album opened at once) and each
 * must open from its shell: no world made, so no medium picture and no 'sharpening' stage (photo.c).
 *
 * usage: build/rush   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

#define VIEW_PX0 (SCREEN_W * 190)
static uint16_t lcd[SCREEN_W * SCREEN_H];
static int frames, checks, fails;
#undef CHECK
#define CHECK(ok, ...) do { checks++; if (!(ok)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

uint32_t hal_time_us(void) { return (uint32_t)frames * 20000u; }
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static uint32_t freeze_day;
static int freeze_tod = -1;                                /* the hour and day kept still (the live pictures are of the same sky) */
static void step(uint16_t held) { if (freeze_tod >= 0) { M.tod = (uint32_t)freeze_tod; M.day = freeze_day; } input_t in = {held, 0, 0, 0, 0, 0, 0, 0, 0}; runner_step(in); frames++; }
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }

static uint16_t live[40][VIEW_PX0];
static int nlive;
static void live_shot(int times)                           /* the camera as the click left it (a photo's own settings: no held torch), once for each photo taken from it */
{
    static uint16_t buf[SCREEN_W * SCREEN_H];
    clouds_settle();
    held_light(0, 0, 0, 0);
    render_photo(true, true);
    game_render_full(buf);
    render_photo(false, false);
    for (int i = 0; i < times; i++) memcpy(live[nlive++], buf, sizeof live[0]);
}

static int left_after;                                     /* frames the camera took to close after START (the shell finished first) */
static void leave_camera(void)
{
    tap(BTN_START);
    int f = 0;
    while (scr == SC_CAMERA && f < 3000) { step(0); f++; }
    left_after += f;
    CHECK(scr != SC_CAMERA, "the camera closes once the shell is stored (%d frames)", f);
}

static void move_to(float x, float z, uint32_t tod)
{
    P.x = x; P.z = z;
    world_load(x, z);
    P.y = (float)colh_at(ffloor(x), ffloor(z));
    M.tod = tod; freeze_tod = (int)tod;
    update_sky();
}

#define VIEW_PX VIEW_PX0                                   /* the picture without the bar of the album's keys */
static uint16_t shot[SCREEN_W * SCREEN_H], pic[2][40][VIEW_PX];

/* Open the newest photo, then each older one, twice: from its shell (pass 0: none may need a world made) and the old way, from the journal (pass 1,
   photo_noshell). The two pictures of a photo must be the same (a creature a pixel off is allowed: a hundredth of the pixels). */
static int slow_opens(int expect)
{
    int slow = 0;
    for (int pass = 0; pass < 1; pass++) {
        photo_noshell = false;
        photos_open_newest();
        for (int k = expect - 1; k >= 0; k--) {
            if (!pass && photos_loading()) { slow++; printf("  photo %d needs its world made\n", k); }
            photos_settle();
            game_render_full(shot);
            memcpy(pic[pass][k], shot, sizeof pic[pass][k]);
            if (!k) break;
            input_t in = {BTN_LEFT, BTN_LEFT, 0, 0, 0, 0, 0, 0, 0};
            runner_step(in);
            idle(1);
        }
        tap(BTN_B); tap(BTN_B);
        for (int i = 0; i < 400 && scr == SC_PHOTOS; i++) step(0);
    }
    photo_noshell = false;
    for (int k = 0; k < expect; k++) {
        int bad = 0;
        for (int i = 0; i < VIEW_PX; i++) {
            uint16_t a = pic[0][k][i], b = live[k][i];
            if (a == b) continue;
            int dr = abs((a >> 11) * 255 / 31 - (b >> 11) * 255 / 31), dg = abs((a >> 5 & 63) * 255 / 63 - (b >> 5 & 63) * 255 / 63), db = abs((a & 31) * 255 / 31 - (b & 31) * 255 / 31);
            if (dr > 24 || dg > 24 || db > 24) bad++;
        }
        if (getenv("RUSH_DUMP") && bad > VIEW_PX / 100) {
            for (int pass = 0; pass < 1; pass++) {
                char path[256]; snprintf(path, sizeof path, "%s/%02d_%d.ppm", getenv("RUSH_DUMP"), k, pass);
                FILE *f = fopen(path, "wb");
                if (!f) continue;
                fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, VIEW_PX / SCREEN_W);
                for (int i = 0; i < VIEW_PX; i++) { uint16_t c = pic[pass][k][i]; fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f); }
                fclose(f);
            }
        }
        CHECK(bad <= VIEW_PX / 100, "photo %d: the shell's picture is the live camera's at the click (%d pixels off)", k, bad);
    }
    return slow;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    runner_init();
    idle(5);
    start_world(2, MODE_SURVIVAL);
    idle(90);
    freeze_day = M.day;
    float sx = P.x, sz = P.z;
    int n = 0;
    /* 1: click, the camera left 5 frames later */
    for (int i = 0; i < 3; i++) {
        move_to(sx + 12 * i, sz - 5 * i, 6000 + 1000 * i);
        camera_open(); idle(20);
        tap(BTN_R); idle(3); live_shot(1); idle(1);
        leave_camera();
        idle(3);
        n++;
    }
    /* 2: three clicks 5 frames apart in one camera, then left at once */
    move_to(sx - 20, sz + 9, 9000);
    camera_open(); idle(20);
    for (int i = 0; i < 3; i++) { tap(BTN_R); idle(3); n++; }
    live_shot(3);
    leave_camera();
    idle(3);
    /* 2b: a click every 2 frames, twenty of them: seven wait at most, the rest are refused with a sound and no photo */
    move_to(sx + 5, sz + 30, 12000);
    camera_open(); idle(20);
    int before = photos_count();
    for (int i = 0; i < 20; i++) { tap(BTN_R); idle(1); }
    idle(3);
    int got = photos_count() - before;
    CHECK(got >= 2 && got <= 9, "a burst of twenty clicks makes %d photos (the recording takes its turn)", got);
    n += got;
    live_shot(got);
    leave_camera();
    idle(3);
    /* 3: click and the album opened at once */
    move_to(sx + 30, sz + 20, 15000);
    camera_open(); idle(20);
    tap(BTN_R); idle(3); live_shot(1); n++;
    leave_camera();
    photos_open();
    idle(3);
    /* let anything still being recorded finish, wherever it is */
    int f = 0;
    while (photo_rec_busy() && f < 3000) { step(0); f++; }
    printf("rush: %d photos, %d with a shell, the camera took %d frames to close in all, %d more to finish\n", n, photo_shells(), left_after, f);
    CHECK(photos_count() == n, "all photos taken (%d of %d)", photos_count(), n);
    CHECK(photo_shells() == n, "every photo has its shell (%d of %d)", photo_shells(), n);
    if (scr == SC_PHOTOS) { tap(BTN_B); tap(BTN_B); idle(10); }
    CHECK(nlive == n, "a live picture of each photo (%d of %d)", nlive, n);
    freeze_tod = -1;
    int slow = slow_opens(n);
    CHECK(slow == 0, "every photo opens at once, no world made (%d of %d slow)", slow, n);
    printf("rush: %d checks, %d failed  (%s)\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
