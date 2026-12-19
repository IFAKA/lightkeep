/*
 * hal_title.c - test host for the picture behind the LIGHTKEEP title menus: the stock
 * world with no save, then the world played last (a house, a pet, two photos)
 * after quitting to the title, then STILL, then a deleted world. Checks that
 * the camera moves slowly and never stands in a block or above the sky, that
 * shots change through black, that the title films the saved world (near what
 * was built), that STILL holds one picture, that playing on leaves the title
 * camera, and that nothing on the title saves. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render). Then the title's PHOTOS (a
 * world's album over the title, deleting there) and the creative pause menu.
 *
 * usage: build/title [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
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
#include "lightkeep.h"

#define SHOT_LEN (16 * TARGET_FPS)         /* as title.c */

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
static eye_t mid;                          /* the camera halfway through the last shot filmed */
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

static void check(bool ok, const char *what)
{
    checks++;
    if (!ok) { fails++; printf("FAIL: %s\n", what); }
}

static int8_t fly_rx;                                      /* the camera's right stick held by step */
static void step(uint16_t held)
{
    input_t in = {.held = held, .rx = fly_rx};
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }
static void quit_and_press(void) { quit_to_title(); idle(2); tap(BTN_A); }   /* (the goodbye card, then the title) */

static float dist2(float ax, float az, float bx, float bz) { return (ax - bx) * (ax - bx) + (az - bz) * (az - bz); }

/* The view rows under the panel (the bottom band): how bright, 0 = black. */
static int band_light(void)
{
    long s = 0;
    for (int y = SCREEN_H - 40; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x += 4) { uint16_t c = lcd[y * SCREEN_W + x]; s += (c >> 11) + (c >> 5 & 63) / 2 + (c & 31); }
    return (int)(s / (40 * SCREEN_W / 4));
}

/* n frames of the title: the camera stays in the open and moves slowly (or jumps at a cut, in black). */
static int film(int n, const char *name, float *mx, float *mz)
{
    eye_t a, b;
    view_eye(&a);
    int cuts = 0, bad = 0, fast = 0, dark_cuts = 0;
    float sx = 0, sz = 0;
    for (int i = 0; i < n; i++) {
        int before = band_light();
        step(0);
        view_eye(&b);
        sx += b.x; sz += b.z;
        if (get(ffloor(b.x), ffloor(b.y), ffloor(b.z)) != AIR || b.y >= WH - 1) bad++;
        float d2 = dist2(a.x, a.z, b.x, b.z) + (a.y - b.y) * (a.y - b.y);
        if (d2 > 0.5f * 0.5f) { cuts++; if (before < 2) dark_cuts++; }   /* a cut: the frame before it was black */
        else if (d2 > 0.04f * 0.04f) fast++;                            /* faster than ~1.2 blocks a second */
        if (i == SHOT_LEN / 2) { mid = b; if (name) shot(name); }
        a = b;
    }
    char m[96];
    snprintf(m, sizeof m, "%s: the camera in the open (%d frames not)", name ? name : "title", bad);
    check(bad == 0, m);
    snprintf(m, sizeof m, "%s: slow moves (%d fast frames)", name ? name : "title", fast);
    check(fast == 0, m);
    snprintf(m, sizeof m, "%s: cuts only through black (%d of %d)", name ? name : "title", dark_cuts, cuts);
    check(dark_cuts == cuts, m);
    if (mx) { *mx = sx / (float)n; *mz = sz / (float)n; }
    return cuts;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();

    /* no save yet: the stock world, filmed */
    check(!in_world, "boots on the title");
    idle(1);
    check(band_light() < 2, "the first shot comes up from black");
    eye_t e0, e1;
    view_eye(&e0);
    idle(TARGET_FPS * 4);
    shot("t01-stock");
    view_eye(&e1);
    check(dist2(e0.x, e0.z, e1.x, e1.z) > 0.2f * 0.2f, "the stock title moves");
    check(band_light() > 4, "the stock title is lit");
    {   /* continuous: the whole view is drawn every frame (not a band of rows a frame), so over 10 frames most rows have changed */
        static uint16_t was[SCREEN_W * SCREEN_H];
        memcpy(was, lcd, sizeof was);
        idle(10);
        int rows = 0;
        for (int y = VY; y < VY + LK_VIEW_H; y++)
            if (memcmp(was + y * SCREEN_W + VX, lcd + y * SCREEN_W + VX, sizeof(uint16_t) * LK_VIEW_W) != 0) rows++;
        char m[96];
        snprintf(m, sizeof m, "the turn is continuous: %d of %d view rows change in 10 frames", rows, LK_VIEW_H);
        check(rows * 10 > LK_VIEW_H * 6, m);
    }
    {   /* the shot ends in a fade out in place: the same camera, the picture darker each frame, then black */
        idle(SHOT_LEN - 4 * TARGET_FPS - 10 - 1 - TARGET_FPS * 1 / 2);   /* (up to the frame the fade starts) */
        int prev = band_light(), steps = 0;
        bool mono = true;
        for (int i = 0; i < TARGET_FPS / 2; i++) { idle(1); int b = band_light(); if (b > prev) mono = false; if (b < prev) steps++; prev = b; }
        char m[96];
        snprintf(m, sizeof m, "the shot fades out frame by frame (%d darker steps, last %d)", steps, prev);
        check(mono && steps >= TARGET_FPS / 4 && prev < 2, m);
    }
    film(SHOT_LEN + 10, 0, 0, 0);

    /* play a world: a plank house by the spawn, a pet, two photos; quit to the title */
    tap(BTN_A); tap(BTN_Y); tap(BTN_A);                    /* PLAY, Y: a new world (1), survival */
    for (int i = 0; i < 30 && !in_world; i++) idle(1);       /* (the fade, then the start's search in pieces) */
    check(in_world && cur_slot == 1, "world 1 started");
    float hx = P.x + 8, hz = P.z + 3;
    int bx = ffloor(hx), bz = ffloor(hz), by = colh_at(bx, bz);
    for (int dx = -3; dx <= 3; dx++)
        for (int dz = -3; dz <= 3; dz++)
            for (int y = 0; y < 5; y++) {
                bool wall = dx == -3 || dx == 3 || dz == -3 || dz == 3, roof = y == 4;
                if ((wall || roof) && !(dx == -3 && dz == 0 && y < 2)) set_block(bx + dx, by + y, bz + dz, roof ? COBBLE : PLANKS);
            }
    set_block(bx, by, bz, BED);                            /* the home bed, in the house */
    guide_bed(bx, by, bz);
    for (int dx = 0; dx < 6; dx++)                         /* and a bigger pile of stone the other way */
        for (int dz = 0; dz < 6; dz++) {
            int x = ffloor(P.x) - 14 + dx, z = ffloor(P.z) - 8 + dz, y0 = colh_at(x, z);
            for (int y = 0; y < 5; y++) set_block(x, y0 + y, z, STONE);
        }
    M.pets[0] = (pet_t){.type = MOB_BOAR, .name = "BISCUIT", .x = P.x - 2, .y = P.y, .z = P.z};
    idle(5);
    P.yaw = 0.3f;
    camera_open();
    idle(2);
    step(BTN_R);                                           /* from the eyes: the house */
    for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0);
    for (int i = 0; i < 12; i++) step(BTN_A);              /* up, and turned a little: a second view of the house */
    fly_rx = 127; idle(8); fly_rx = 0;
    step(BTN_R);
    for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0);
    check(photos_count() == 2, "two photos taken");
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);   /* (B flies down in the camera) */
    float px = P.x, pz = P.z;
    int edits_before = nedits;
    quit_to_title();
    check(scr == SC_SEEYA, "a quit shows the goodbye card first");
    tap(BTN_A);
    check(scr == SC_TITLE, "its OK leads to the title");
    check(!in_world && cur_slot == -1, "back on the title, nothing to save into");
    check(S.last_slot == 1, "world 1 is the last played");

    /* the title films world 1: every shot is near what was made there */
    char name[32];
    for (int k = 0; k < 5; k++) {
        float mx, mz;
        snprintf(name, sizeof name, "t%02d-saved-shot%d", 10 + k, k);
        film(SHOT_LEN, name, &mx, &mz);
        float dh = dist2(mx, mz, hx, hz), dp = dist2(mx, mz, px, pz);
        char m[80];
        snprintf(m, sizeof m, "shot %d is of world 1 (%.0f from the house, %.0f from the player)", k, (double)sqrtf(dh), (double)sqrtf(dp));
        check(dh < 20 * 20 || dp < 20 * 20, m);
        if (k == 1) {                                      /* the home shot looks at the bed, not the bigger pile */
            float vx = (float)bx + 0.5f - mid.x, vz = (float)bz + 0.5f - mid.z, vl = sqrtf(vx * vx + vz * vz);
            float c = (cosf(mid.yaw) * vx + sinf(mid.yaw) * vz) / vl;
            snprintf(m, sizeof m, "the home shot looks at the home bed (cos %.2f)", (double)c);
            check(c > 0.98f, m);
        }
    }
    check(nedits == edits_before, "the title changes no blocks");

    /* STILL: one picture */
    S.still_title = 1;
    idle(2);
    view_eye(&e0);
    for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0);
    view_eye(&e1);
    check(e0.x == e1.x && e0.y == e1.y && e0.z == e1.z && e0.yaw == e1.yaw, "STILL holds one picture");
    check(band_light() > 4, "STILL is not black");
    shot("t20-still");
    S.still_title = 0;

    /* the title's PHOTOS: world 1's album over the title, deleting there, then the title again */
    svc_blob_erase(2);                                     /* world 1's preview: as a world photographed before previews */
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);              /* (CONTINUE, PLAY,) PHOTOS */
    idle(200);                                             /* (its newest photo's world is made over ~70 frames, then its preview grabbed) */
    check(scr == SC_GALLERY && photo_has_thumb(1), "the title's PHOTOS lists the worlds, and makes the missing preview itself");
    shot("t21-gallery");
    tap(BTN_A);                                            /* world 1 */
    idle(2);
    check(scr == SC_PHOTOS && photos_count() == 2 && cur_slot == 1, "world 1's photos, from the title");
    shot("t21b-grid");
    tap(BTN_A);                                            /* the newest */
    for (int i = 0; i < 400 && photos_loading(); i++) idle(1);   /* (a world made over frames) */
    idle(2);
    view_eye(&e0);
    idle(TARGET_FPS * 2);
    view_eye(&e1);
    check(e0.x == e1.x && e0.z == e1.z && e0.yaw == e1.yaw && band_light() > 4, "a photo holds still, not dimmed by the title");
    shot("t22-gallery-photo");
    tap(BTN_R);
    check(scr == SC_PHOTOS, "no one to guide on the title: R does nothing");
    tap(BTN_SELECT); tap(BTN_SELECT);                      /* delete one */
    idle(2);
    check(scr == SC_PHOTOS && photos_count() == 1 && photos_in(1) == 1, "a photo deleted from the title");
    tap(BTN_B);                                            /* the grid */
    tap(BTN_B);
    idle(2);
    check(scr == SC_GALLERY && !in_world && cur_slot == -1, "back to the list: nothing to save into");
    tap(BTN_B);
    check(scr == SC_TITLE && S.last_slot == 1 && nedits == edits_before, "the title again: world 1 behind it, unchanged");
    film(SHOT_LEN, 0, 0, 0);                               /* filmed again, from the first shot */

    /* play on: the player's own eyes again, where they left */
    tap(BTN_UP); tap(BTN_A); tap(BTN_A);                   /* PLAY, world 1: continue */
    idle(3 + 6);                                           /* (the title fades out first, 6 frames) */
    eye_t pe;
    view_eye(&pe);
    check(in_world && cur_slot == 1, "world 1 continues from the title");
    check(dist2(pe.x, pe.z, P.x, P.z) < 0.01f && dist2(P.x, P.z, px, pz) < 1.0f, "the view is the player's again, where they left");

    /* the last world deleted: the stock title again */
    quit_and_press();
    svc_erase(1); photos_erase(1);
    quit_and_press();
    idle(TARGET_FPS * 4);
    view_eye(&e1);
    check(!in_world && nedits == 0, "a deleted last world: the stock title");
    shot("t30-deleted");

    /* creative: the same pause menu as survival (the same world, the same plan); no photos to open */
    start_world(1, MODE_CREATIVE);                         /* (the new-world screen has no CREATIVE row: a developer world) */
    idle(3);
    check(in_world && M.mode == MODE_CREATIVE, "a creative world");
    tap(BTN_START); tap(BTN_DOWN); tap(BTN_A);             /* RESUME, then PLAN, as in survival */
    check(scr == SC_GOALS, "creative pause: PLAN right after RESUME");
    tap(BTN_B); tap(BTN_DOWN); tap(BTN_A);                 /* then PLACES */
    check(scr == SC_PLACES, "creative pause: PLACES after PLAN");
    tap(BTN_B); tap(BTN_DOWN); tap(BTN_A);                 /* then CAMERA (KEEPER: no wardrobe) */
    check(scr == SC_CAMERA, "creative pause: CAMERA right after PLACES");
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);   /* (B flies down in the camera) */
    quit_and_press();
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A); tap(BTN_A);  /* (CONTINUE, PLAY,) PHOTOS, the creative world: none */
    check(scr == SC_GALLERY && !in_world, "a world with no photos does not open");
    tap(BTN_B);

    check(mismatches == 0, "dirty-rect LCD == full render");
    printf("title: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
