/*
 * hal_shots.c - developer host for the LIGHTKEEP game: plays a scripted session and
 * writes screenshots (PPM) of each screen, to look at how things render.
 * It reaches into the game state directly (night, a torch, mobs in view):
 * this is a test tool, not a game host. Every frame is also checked like the
 * selftest (dirty-rect LCD == full render), which covers screens random
 * input rarely reaches (pets, album, wardrobe, letter entry, parents, camera, photos).
 *
 * usage: build/shots [outdir=shots]
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "strip_check.h"
#include "lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, strips_bad;
static uint64_t lcd_hash = 1469598103934665603ull;   /* every frame's screen folded in: same pictures, same number */
static const char *dir = "shots";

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
    printf("  %s (frame %d)\n", path, frames);
}

static void step(uint16_t held, int8_t lx, int8_t ly, int8_t rx, int8_t ry)
{
    input_t in = {held, 0, lx, ly, rx, ry, 0, 0};
    runner_step(in);
    game_render_full(ref);                 /* the same check as the selftest */
    if (frames % 3 == 0) strips_bad += strip_check(ref, (uint32_t)frames);   /* each strip alone: its own rows, the same pixels */
    frames++;
    {
        const uint32_t *w = (const uint32_t *)lcd;
        uint64_t fh = 1469598103934665603ull;
        for (size_t i = 0; i < sizeof lcd / 4; i++) { lcd_hash = (lcd_hash ^ w[i]) * 1099511628211ull; fh = (fh ^ w[i]) * 1099511628211ull; }
        if (getenv("SHOTS_TRACE")) fprintf(stderr, "%d %016llx %d\n", frames, (unsigned long long)fh, memcmp(ref, lcd, sizeof lcd) != 0);   /* frame, its hash, wrong */
    }
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void wait_ph(void) { for (int i = 0; i < 600 && photos_loading(); i++) step(0, 0, 0, 0, 0); }   /* a photo's world is made over frames */
static void rec_wait(void) { for (int i = 0; i < 3000 && photo_rec_busy(); i++) step(0, 0, 0, 0, 0); }   /* a photo is recorded over ~300 frames */
static void snap(uint32_t tod) { M.tod = tod; step(BTN_R, 0, 0, 0, 0); step(0, 0, 0, 0, 0); rec_wait(); }   /* a real photo, finished before the next change */
static void snapc(uint32_t tod) { photo_dev_clone(tod); }   /* a photo like the newest (its real shell), for albums of many */
/* (a photo's window holds what the picture shows: the wall's blocks the picture reads are there, those out of its sight are not) */
static int wall_seen(const int *x, int y, const int *z) { int k = 0; for (int i = 0; i < 7; i++) k += get(x[i], y, z[i]) >= PAINT0 && get(x[i], y, z[i]) < PAINT0 + 12; return k; }
static void idle(int n) { while (n--) step(0, 0, 0, 0, 0); wait_ph(); }   /* (and a photo's world is made over frames) */
static void tap(uint16_t b) { step(b, 0, 0, 0, 0); step(0, 0, 0, 0, 0); }

int main(int argc, char **argv)
{
    if (argc > 1) dir = argv[1];
    mkdir(dir, 0755);
    runner_init();
    idle(5);
    shot("01-title");
    tap(BTN_A);                          /* PLAY */
    idle(2);
    shot("02-slots");
    tap(BTN_Y);                          /* Y: a new world (1) */
    idle(2);
    shot("03-mode");
    tap(BTN_A);                          /* survival */
    idle(10);
    shot("04-spawn-day");

    /* look at the ground nearby and mine with the hand */
    for (int i = 0; i < 12; i++) step(0, 0, 0, 0, -80);
    for (int i = 0; i < 10; i++) step(BTN_R, 0, 0, 0, 0);
    shot("05-mining-crack");
    for (int i = 0; i < 30; i++) step(BTN_R, 0, 0, 0, 0);
    idle(5);
    shot("06-after-mining");

    /* give some things and open the inventory */
    inv_add(LOG, 5); inv_add(PLANKS, 12); inv_add(I_STICK, 6); inv_add(COBBLE, 20); inv_add(I_COAL, 4);
    inv_add(I_PICK2, 1); inv_add(I_SWORD3, 1); inv_add(TORCH, 8); inv_add(I_BREAD, 3); inv_add(I_GEM, 2);
    inv_add(I_SEEDS, 5); inv_add(SAPLING, 2); inv_add(I_RAW_MEAT, 2); inv_add(I_WORM, 3); inv_add(I_FROG, 1);
    tap(BTN_SELECT);
    idle(2);
    shot("07-inventory");
    tap(BTN_A);                          /* craft planks */
    idle(2);
    shot("08-inventory-crafted");
    tap(BTN_B);
    menu_open(SC_INV, ST_TABLE);
    idle(2);
    shot("09-crafting-table");
    tap(BTN_B);
    idle(3);

    /* a torch on the ground ahead, by day and by night, with a gloom */
    P.pitch = -0.30f;
    int tx = ffloor(P.x + fcos(P.yaw) * 3.0f), tz = ffloor(P.z + fsin(P.yaw) * 3.0f);
    int ty = colh_at(tx, tz);
    set_block(tx, ty, tz, TORCH);
    idle(3);
    shot("10-torch-day");
    M.tod = LK_DAY_LEN * 7 / 10;
    idle(3);
    shot("11-torch-night");
    mobs[0] = (mob_t){.type = MOB_FOX, .hp = 20, .gene = 200};   /* a wolf-sized hunter */
    mobs[0].x = P.x + fcos(P.yaw) * 5.0f + fsin(P.yaw) * 1.5f; mobs[0].z = P.z + fsin(P.yaw) * 5.0f - fcos(P.yaw) * 1.5f;
    mobs[0].y = (float)colh_at(ffloor(mobs[0].x), ffloor(mobs[0].z));
    step(0, 0, 0, 0, 0);
    shot("12-hunter-night");
    M.tod = LK_DAY_LEN / 4;
    mobs[0].type = 0;
    mobs[1] = (mob_t){.type = MOB_BOAR, .hp = 10, .mx = 1};
    mobs[1].x = P.x + fcos(P.yaw) * 4.0f - fsin(P.yaw) * 1.5f; mobs[1].z = P.z + fsin(P.yaw) * 4.0f + fcos(P.yaw) * 1.5f;
    mobs[1].y = (float)colh_at(ffloor(mobs[1].x), ffloor(mobs[1].z));
    step(0, 0, 0, 0, 0);
    shot("13-boar-day");

    /* hurt and hungry HUD, then pause and goals */
    P.hp = 7; P.food = 11;
    idle(2);
    shot("14-hud-hurt");
    tap(BTN_START);
    idle(2);
    shot("15-pause");
    tap(BTN_DOWN); tap(BTN_A);           /* PLAN */
    idle(2);
    shot("16-goals");
    tap(BTN_L); idle(6);                 /* NIGHTS: the last tab */
    shot("16-nights");
    tap(BTN_B); tap(BTN_B);
    idle(2);

    /* turn around */
    P.pitch = 0.0f;
    for (int i = 0; i < 60; i++) step(0, 0, 0, 40, 0);
    shot("17-turned");

    /* building: a little painted house corner with glass, a lamp, flowers, wheat and a sapling, by night */
    mobs_clear();
    M.tod = LK_DAY_LEN * 7 / 10;
    {
        int bx = ffloor(P.x) + 7, bz = ffloor(P.z) - 3, by = ffloor(P.y);
        for (int k = 0; k < 5; k++)
            for (int y = 0; y < 3; y++) {
                set_block(bx, by + y, bz + k, PAINT0 + (k * 3 + y) % 12);
                set_block(bx + k, by + y, bz + 5, y == 1 && k == 2 ? GLASS : PAINT0 + 4 + y);
            }
        set_block(bx + 1, by + 2, bz + 2, LAMP);
        for (int k = 0; k < 4; k++) set_block(bx - 1, by, bz + k, FLOWER_R + k);
        for (int k = 0; k < 4; k++) set_block(bx - 1, by, bz + 4 + k, k < 3 ? CROP0 + k : SAPLING);
        P.yaw = 0.25f; P.pitch = -0.05f;
    }
    idle(3);
    shot("21-build-night");
    M.tod = LK_DAY_LEN / 4;
    idle(2);
    shot("22-build-day");
    climate_hold(255, 0); idle(40);
    shot("22b-rain");
    climate_hold(255, 1); idle(90);
    shot("22c-snow");
    climate_hold(0, -1); idle(2);                          /* clear again for the rest: their checks look for one thing at a time */

    /* pets: tame a bunny with seeds, name it, give it a hat */
    S.album[0] = 0xFFFFFFFFu; S.album[1] = 0x3FFFFFu;    /* most of the album: hats unlocked */
    S.album[2] |= 0x80000000u; S.album_more[0] = 0x2555u;   /* some of the lives found (frog, moth, ...), the rest in shadow */
    mobs_clear();
    P.pitch = -0.5f; P.yaw += PI_F;
    mobs[0] = (mob_t){.type = MOB_BUNNY, .hp = 10, .mx = 1};
    mobs[0].x = P.x + fcos(P.yaw) * 2.6f - fsin(P.yaw) * 0.9f; mobs[0].z = P.z + fsin(P.yaw) * 2.6f + fcos(P.yaw) * 0.9f;
    mobs[0].y = (float)colh_at(ffloor(mobs[0].x), ffloor(mobs[0].z));
    P.inv[P.sel] = (slot_t){I_SEEDS, 5, 0};
    mob_use(0, I_SEEDS);
    mob_use(0, I_SEEDS);
    idle(2);
    shot("23-name-pet");
    tap(BTN_START);
    M.pets[0].hat = HAT_PARTY;
    mobs[0].love = 30;
    mobs[1] = (mob_t){.type = MOB_BOAR, .hp = 10, .mx = -1, .pet = 2};
    M.pets[1] = (pet_t){.type = MOB_BOAR, .hat = HAT_CROWN, .name = "TRUFFLE"};
    mobs[1].x = P.x + fcos(P.yaw) * 3.2f + fsin(P.yaw) * 0.9f; mobs[1].z = P.z + fsin(P.yaw) * 3.2f - fcos(P.yaw) * 0.9f;
    mobs[1].y = (float)colh_at(ffloor(mobs[1].x), ffloor(mobs[1].z));
    M.pets[1].x = mobs[1].x; M.pets[1].y = mobs[1].y; M.pets[1].z = mobs[1].z;
    M.pets[0].sit = M.pets[1].sit = 1;
    idle(70);
    toast_clear();
    mobs[0].love = 30;
    step(0, 0, 0, 0, 0);
    shot("24-pets-hats");
    /* (KEEPER: the collection and the wardrobe are cut from the menus) */

    /* the camera: one free camera, started in the player's eyes (looking away from the pets and a wall), flown out and round; then the wall
     * goes, a pillar comes, night falls, and the photo still shows the day it was taken */
    S.hat = HAT_TOP;
    float back = P.yaw;                                 /* the pets are this way */
    P.yaw += PI_F;
    int wx[7], wz[7], wy = ffloor(P.y);
    for (int k = 0; k < 7; k++) {
        wx[k] = ffloor(P.x + fcos(back) * 7.0f - fsin(back) * (float)(k - 3));
        wz[k] = ffloor(P.z + fsin(back) * 7.0f + fcos(back) * (float)(k - 3));
        for (int y = 0; y < 3; y++) set_block(wx[k], wy + y, wz[k], PAINT0 + (k + y) % 12);
    }
    idle(2);
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);                  /* (the wardrobe above is still open) */
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* CAMERA */
    printf("  camera opened from the pause menu: %s\n", scr == SC_CAMERA ? "yes" : "NO  <-- FAIL");
    idle(2);
    shot("38-camera");
    step(BTN_R, 0, 0, 0, 0);
    shot("39-camera-flash");
    idle(4);
    for (int i = 0; i < 3000 && photo_rec_busy() && photo_develop_pct() < 30; i++) step(0, 0, 0, 0, 0);
    shot("39b-camera-developing");                      /* (the bar, the film's top rows) */
    for (int i = 0; i < 3000 && photo_rec_busy() && photo_develop_pct() < 70; i++) step(0, 0, 0, 0, 0);
    shot("39c-camera-developing-late");
    for (int i = 0; i < 3000 && photo_rec_busy() && photo_develop_pct() < 95; i++) step(0, 0, 0, 0, 0);
    shot("39d-camera-saving");                          /* (the draw is done: the film whole, the bar at 95 and the words SAVING) */
    rec_wait();
    shot("40-camera-saved");                            /* (the film's frame flashes in the first frames) */
    idle(70);
    {
        eye_t fe;
        view_eye(&fe);
        printf("  camera starts in the player's eyes: %s\n", !fe.me && fe.th == 0.70f && fe.yaw == P.yaw ? "yes" : "NO  <-- FAIL");
    }
    for (int i = 0; i < 17; i++) step(0, 0, 127, 0, 0);            /* fly out in front of the player ... */
    for (int i = 0; i < 32; i++) step(0, 0, 0, 127, 0);            /* ... and turn round to them and the wall */
    {
        eye_t fe;
        view_eye(&fe);
        printf("  the player is in the picture once the camera is off their head: %s\n", fe.me ? "yes" : "NO  <-- FAIL");
    }
    for (int i = 0; i < 6; i++) step(0, 127, 0, 0, 0);             /* fly sideways */
    shot("41-camera-side");
    for (int i = 0; i < 25; i++) step(BTN_A, 0, 0, 0, 0);           /* A: up */
    shot("41c-camera-high");
    tap(BTN_X); tap(BTN_X); tap(BTN_X); tap(BTN_X);
    shot("41d-camera-zoomed");
    float pyaw = P.yaw;
    step(BTN_R, 0, 0, 0, 0);
    idle(4);
    rec_wait();
    printf("  second photo, the player does not turn: %s\n", P.yaw == pyaw && photos_count() == 2 ? "yes" : "NO  <-- FAIL");
    tap(BTN_START); tap(BTN_B);                         /* the pause menu, then play */
    for (int k = 0; k < 7; k++) for (int y = 0; y < 3; y++) set_block(wx[k], wy + y, wz[k], AIR);
    for (int y = 0; y < 4; y++) set_block(wx[3], wy + y, wz[3], COBBLE);
    M.tod = LK_DAY_LEN * 7 / 10;
    int saved_edits = nedits;
    idle(2);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    idle(2);
    shot("42a-photo-grid");
    tap(BTN_A);                                         /* the newest */
    step(0, 0, 0, 0, 0); step(0, 0, 0, 0, 0);
    wait_ph(); idle(2);
    shot("42-photo-wall");
    printf("  photo shows the wall: %s\n", wall_seen(wx, wy, wz) >= 2 && get(wx[3], wy + 3, wz[3]) == AIR ? "yes" : "NO  <-- FAIL");
    eye_t pe;
    view_eye(&pe);
    printf("  the photo off the head shows the player, 3x lens: %s\n", pe.me && pe.th < 0.24f && pe.th > 0.22f ? "yes" : "NO  <-- FAIL");
    tap(BTN_LEFT);                                      /* the photo from the eyes before it */
    idle(2); wait_ph();
    shot("42b-photo-free");
    view_eye(&pe);
    printf("  the photo from the eyes shows no player, normal lens: %s\n", !pe.me && pe.th == 0.70f ? "yes" : "NO  <-- FAIL");
    tap(BTN_A);                                         /* hide the caption */
    idle(2);
    shot("43-photo-clean");
    tap(BTN_B); tap(BTN_B);                             /* back: the grid, then out: the live world again */
    wait_ph();
    printf("  live world back: %s\n", get(wx[0], wy, wz[0]) == AIR && get(wx[3], wy + 3, wz[3]) == COBBLE &&
                                      nedits == saved_edits && sky_S <= 2 ? "yes" : "NO  <-- FAIL");
    tap(BTN_Y);                                         /* Y on the wall: the camera again, the pillar, at night */
    idle(2);
    shot("44-camera-live");
    tap(BTN_START); tap(BTN_B);                         /* (B flies down in the free view) */
    M.tod = LK_DAY_LEN / 4;
    idle(2);

    /* a dungeon: find a chest in the RAM window and stand in its room, with a torch */
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);                  /* (moved by hand: in play, not behind a paused menu) */
    /* a beacon 30 blocks ahead: its column stands on the block and thins out upward, by day and by night */
    {
        float best = -1.0f, by = P.yaw;                 /* the way with the longest clear view */
        for (int k = 0; k < 8; k++) {
            float yw = (float)k * PI_F / 4.0f, d = ray_free(P.x, P.y + 1.6f, P.z, fcos(yw), 0.0f, fsin(yw), 40.0f);
            if (d > best) { best = d; by = yw; }
        }
        P.yaw = by;
        int bx = ffloor(P.x + fcos(P.yaw) * 30.0f), bz = ffloor(P.z + fsin(P.yaw) * 30.0f);
        set_block(bx, colh_at(bx, bz), bz, BEACON);
        wonders_refresh();
        P.pitch = 0.15f;
        idle(2);
        shot("45-beacon-day");
        M.tod = LK_DAY_LEN * 3 / 4;
        idle(2);
        shot("46-beacon-night");
        set_block(bx, colh_at(bx, bz) - 1, bz, AIR);
        wonders_refresh();
        M.tod = LK_DAY_LEN / 4;
        idle(2);
    }
    int found = 0;
    for (int z = oz + 4; z < oz + WIN - 4 && !found; z++)
        for (int x = ox + 4; x < ox + WIN - 4 && !found; x++)
            for (int y = 2; y < 30; y++)
                if (get(x, y, z) == CHEST) {
                    mobs_clear();
                    P.x = (float)x + 3.5f; P.y = (float)y; P.z = (float)z + 0.5f; P.yaw = PI_F; P.pitch = -0.1f;
                    set_block(x + 2, y, z + 2, TORCH);
                    found = 1;
                    break;
                }
    idle(2);
    if (found) shot("18-dungeon");
    M.mined = 1234; M.kills = 17; M.day = 9;
    menu_open(SC_END, 0);
    idle(2);
    shot("19-ending");
    M.mode = MODE_DAILY; M.frames = 30 * 451; M.daily_day = 9000; S.best_frames = 30 * 402; S.best_day = 9000;
    menu_open(SC_DAILY, 0);
    idle(2);
    shot("20-daily-done");

    /* title side: slots, a world code, settings, parents, rest (KEEPER: today's race is cut) */
    bool was_in = in_world;
    game_suspend();                                            /* the Pico's window is gone: the board keeps running with no input */
    idle(240);                                                 /* (8 s: it comes up out of the dark and stays) */
    printf("  window gone: out of the world, the wallpaper stays: %s\n", was_in && !in_world && scr == SC_SEEYA ? "yes" : "NO  <-- FAIL");    shot("27-seeya");
    tap(BTN_A); idle(2);
    shot("28-title");
    tap(BTN_DOWN); tap(BTN_A);                                 /* PLAY (under CONTINUE) */
    idle(2);
    shot("29-slots");
    tap(BTN_Y);                                                /* Y: a new world (2) */
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);   /* WORLD CODE (past NAME) */
    tap(BTN_UP); tap(BTN_RIGHT); tap(BTN_UP); tap(BTN_UP);
    idle(2);
    shot("33-world-code");
    tap(BTN_START);
    idle(2);
    shot("34-new-world");
    tap(BTN_B); tap(BTN_B);
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);                  /* SETTINGS (from the title, past PHOTOS) */
    tap(BTN_DOWN); tap(BTN_DOWN);
    idle(2);
    shot("35-settings");
    for (int i = 0; i < 4; i++) tap(BTN_DOWN);
    tap(BTN_A);                                                /* PARENTS (past TITLE VIEW, VIEW MOTION, SEASONS) */
    tap(BTN_A); tap(BTN_A); tap(BTN_A);                        /* 60 minutes */
    idle(2);
    shot("36-parents");
    S.pin = 1235;
    S.play_secs = S.limit_min * 60u; S.play_day = svc_today();
    menu_open(SC_REST, 0);
    idle(2);
    shot("37-rest");

    /* photos come back with the world: load world 1 and open the wall */
    S.limit_min = 0;
    chosen_seed = 0;                                   /* the code typed at 33 was never used: NEW WORLD clears it, start_world does not */
    start_world(1, -1);
    idle(2);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS */
    tap(BTN_A);
    idle(2); wait_ph();
    shot("45-photo-after-load");
    printf("  photo after loading: %s\n", scr == SC_PHOTOS && wall_seen(wx, wy, wz) >= 2 ? "yes" : "NO  <-- FAIL");
    tap(BTN_B); tap(BTN_B); wait_ph();                  /* the grid, then out */
    edit_t *we = edit_find(wx[0], wy, wz[0]);
    printf("  live world after loading: %s\n", we && we->b == AIR ? "yes" : "NO  <-- FAIL");
    printf("  full air after loading: %s\n", P.air == 300 ? "yes" : "NO  <-- FAIL");

#ifdef LK_HOTEL
    /* HOTEL: the rest of this script is LIGHTKEEP's play (water, farms, albums, towns; its menus never reach SC_PLAY in the hotel and the
       loop below waited for ever). The hotel's own screens and a walk, every frame checked as above. */
    for (int i = 0; i < 12 && scr != SC_PLAY; i++) tap(BTN_B);
    idle(20);
    shot("hotel-hall");
    menu_open(SC_NOTEBOOK, 0); idle(10); shot("hotel-notebook");
    tap(BTN_RIGHT); tap(BTN_DOWN); tap(BTN_DOWN); idle(4); shot("hotel-notebook-log");
    tap(BTN_B); idle(10);
    menu_open(SC_TOOLS, 0); idle(10); shot("hotel-tools");
    tap(BTN_DOWN); tap(BTN_A); idle(4); tap(BTN_B); idle(10);
    menu_open(SC_ROOF, 0); idle(10); shot("hotel-roof");
    tap(BTN_B); idle(10);
    for (int i = 0; i < 300; i++) step(0, 0, 100, (int8_t)(i % 90 < 45 ? 40 : -40), 0);   /* a walk, turning */
    shot("hotel-walk");
    goto shots_done;
#endif
    /* skylight: shade under a tree, a shaft with a tunnel off it, a corner
     * pocket diagonal to the shaft and a torch on the tunnel wall */
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);
    M.tod = LK_DAY_LEN / 4;
    int sx = ffloor(P.x) + 2, sz = ffloor(P.z), sy = colh_at(sx, sz) - 7;
    for (int y = sy; y < colh_at(sx, sz) + 3; y++) set_block(sx, y, sz, AIR);
    for (int k = 1; k <= 6; k++) { set_block(sx + k, sy, sz, AIR); set_block(sx + k, sy + 1, sz, AIR); }
    set_block(sx + 1, sy, sz + 1, AIR); set_block(sx + 1, sy + 1, sz + 1, AIR);
    set_block(sx + 4, sy + 1, sz, TORCH);
    printf("  wall torch held: %s\n", get(sx + 4, sy + 1, sz) == TORCH && torch_wall(sx + 4, sy + 1, sz) > 0 ? "yes" : "NO  <-- FAIL");
    P.x = (float)sx + 0.5f; P.y = (float)sy; P.z = (float)sz + 0.5f; P.yaw = 0.35f; P.pitch = 0;
    idle(3);
    shot("46-shaft-tunnel");
    P.x = M.sx + 236.5f; P.z = M.sz + 0.5f; P.y = (float)colh_at((int)P.x, (int)P.z) + 1; P.yaw = 0; P.pitch = 0.05f;   /* 20 blocks inside the home edge, looking at it */
    idle(3);
    shot("46b-region-wall");
    int gx = sx - 8, gz = sz + 6, gy = colh_at(gx, gz);
    for (int y = gy; y < gy + 8; y++) for (int d = -2; d <= 2; d++) for (int e = -2; e <= 2; e++) set_block(gx + d, y, gz + e, AIR);
    grow_tree(gx, gy, gz);
    P.x = (float)gx - 4.5f; P.y = (float)colh_at(gx - 5, gz); P.z = (float)gz + 0.5f; P.yaw = 0; P.pitch = -0.35f;
    idle(3);
    shot("47-tree-shade");

    /* a boar in a pool climbs out onto the bank (it flees the player) */
    int px0 = ffloor(P.x) + 3, pz0 = ffloor(P.z) + 3, wl = colh_at(px0, pz0) - 1;
    for (int k = -1; k <= 5; k++)
        for (int e = -1; e <= 1; e++) {
            for (int y = wl + 1; y < wl + 4; y++) set_block(px0 + k, y, pz0 + e, AIR);
            set_block(px0 + k, wl - 1, pz0 + e, STONE);
            set_block(px0 + k, wl, pz0 + e, k == 5 ? STONE : WATER);   /* bank: one block above the water */
        }
    set_block(px0 + 5, wl + 1, pz0, STONE);
    mobs_clear();
    mob_t *bm = &mobs[0];
    memset(bm, 0, sizeof *bm);
    bm->type = MOB_BOAR; bm->hp = 10; bm->flee = 250;
    bm->x = (float)px0 + 3.5f; bm->y = (float)wl + 0.6f; bm->z = (float)pz0 + 0.5f;
    P.x = (float)px0 - 0.5f; P.y = (float)wl + 1; P.z = (float)pz0 + 0.5f; P.yaw = 0; P.pitch = -0.2f;
    idle(90);
    printf("  boar out of the water: %s\n", bm->type == MOB_BOAR && bm->x >= (float)px0 + 5 ? "yes" : "NO  <-- FAIL");

    /* the album: one block through three photos, then more photos than it holds, then a reload */
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);
    int fails = 0;
#define CHECK(what, cond) do { bool ok_ = (cond); if (!ok_) fails++; printf("  %s: %s\n", what, ok_ ? "yes" : "NO  <-- FAIL"); } while (0)
    start_world(2, MODE_SURVIVAL);
    idle(2);
    CHECK("new world has no photos", photos_count() == 0);
    int qx = ffloor(P.x) + 2, qz = ffloor(P.z), qy = colh_at(qx, qz) + 3;
    set_block(qx, qy, qz, AIR);
    camera_open();
    snap(101);                            /* photo 0: air */
    set_block(qx, qy, qz, COBBLE);
    set_block(qx + 1, qy, qz, STONE);                   /* and another block, changed only once */
    snap(102);                            /* photo 1: cobble */
    set_block(qx, qy, qz, LOG);
    set_block(qx, qy, qz, COBBLE);
    set_block(qx, qy, qz, LOG);                         /* three changes in one epoch: one journal entry */
    snap(103);                            /* photo 2: log */
    set_block(qx, qy, qz, AIR);
    CHECK("three photos", photos_count() == 3);
    tap(BTN_START); tap(BTN_START);   /* (START leaves the free view; B would fly down) */
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS */
    tap(BTN_A);                                         /* the newest first */
    idle(2); wait_ph();
    CHECK("newest photo shows its log", M.tod == 103 && get(qx, qy, qz) == LOG && get(qx + 1, qy, qz) == STONE);
    tap(BTN_LEFT); idle(2); wait_ph();
    CHECK("the one before shows cobble", M.tod == 102 && get(qx, qy, qz) == COBBLE && get(qx + 1, qy, qz) == STONE);
    tap(BTN_LEFT); idle(2); wait_ph();
    CHECK("the first shows air", M.tod == 101 && get(qx, qy, qz) == AIR && get(qx + 1, qy, qz) == AIR);
    tap(BTN_LEFT); idle(2); wait_ph();
    CHECK("wraps to the newest", M.tod == 103 && get(qx, qy, qz) == LOG);
    tap(BTN_DOWN); idle(2); wait_ph();
    CHECK("down 10 wraps too", M.tod == 102);
    tap(BTN_B); tap(BTN_B); wait_ph();                  /* the grid, then out */
    CHECK("live world back after browsing", get(qx, qy, qz) == AIR && get(qx + 1, qy, qz) == STONE);

    int total = MAX_PHOTOS + 11;                        /* the first 11 + these 3 go */
    camera_open();
    for (int i = 4; i <= total; i++) snapc((uint32_t)(100 + i));
    CHECK("the album is full, not more", photos_count() == MAX_PHOTOS);
    start_world(2, -1);                                 /* a reload */
    idle(2);
    CHECK("a full album comes back", photos_count() == MAX_PHOTOS);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    tap(BTN_A);                                         /* the newest */
    idle(2);
    CHECK("newest after the reload", M.tod == (uint32_t)(100 + total));
    tap(BTN_RIGHT); idle(2);
    CHECK("oldest is the 12th taken", M.tod == (uint32_t)(100 + total - MAX_PHOTOS + 1));
    uint32_t t0 = (uint32_t)(100 + total - MAX_PHOTOS + 1);
    tap(BTN_RIGHT); tap(BTN_RIGHT);                    /* three photos from near the old end go */
    uint32_t gone = M.tod;
    for (int i = 0; i < 3; i++) { tap(BTN_SELECT); tap(BTN_SELECT); idle(1); }
    CHECK("three deleted from a full album", photos_count() == MAX_PHOTOS - 3 && M.tod == gone + 3);
    tap(BTN_B); tap(BTN_B);
    camera_open();
    for (uint32_t t = 7001; t <= 7003; t++) snapc(t);
    CHECK("the freed places take new photos, nothing old is lost", photos_count() == MAX_PHOTOS);
    start_world(2, -1);
    idle(2);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    tap(BTN_A);                                         /* the newest */
    idle(2);
    CHECK("the newest is the last one taken", M.tod == 7003);
    tap(BTN_LEFT); tap(BTN_LEFT); idle(2);
    CHECK("in the order taken, whatever the place", M.tod == 7001);
    tap(BTN_LEFT); idle(2);
    CHECK("and before them, what was newest", M.tod == (uint32_t)(100 + total));
    tap(BTN_RIGHT); tap(BTN_RIGHT); tap(BTN_RIGHT); tap(BTN_RIGHT); idle(2);
    CHECK("the oldest is still there", M.tod == t0);
    tap(BTN_B); tap(BTN_B);
    camera_open();
    snapc(7004);
    CHECK("one more into a full album: the oldest goes", photos_count() == MAX_PHOTOS);
    while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B);                  /* (the wall's B goes to the grid first now) */
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    tap(BTN_A);                                         /* the newest */
    idle(2);
    tap(BTN_RIGHT); idle(2);
    CHECK("the oldest is the next one", M.tod == t0 + 1);
    tap(BTN_B); tap(BTN_B);

    /* deleting: SELECT asks, SELECT again deletes, anything else keeps the photo */
    start_world(3, MODE_SURVIVAL);
    idle(2);
    int dqx = ffloor(P.x) + 2, dqz = ffloor(P.z), dqy = colh_at(dqx, dqz) + 3;
    set_block(dqx, dqy, dqz, AIR);
    camera_open();
    snap(301);                            /* air */
    set_block(dqx, dqy, dqz, COBBLE);
    snap(302);                            /* cobble */
    set_block(dqx, dqy, dqz, LOG);
    snap(303);                            /* log */
    set_block(dqx, dqy, dqz, STONE);
    snap(304);                            /* stone */
    set_block(dqx, dqy, dqz, AIR);
    tap(BTN_START); tap(BTN_START);   /* (START leaves the free view; B would fly down) */
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    tap(BTN_A);                                         /* the newest */
    idle(2);
    tap(BTN_LEFT); idle(2);                             /* 303 */
    tap(BTN_SELECT); idle(2);
    shot("48-photo-delete-ask");
    tap(BTN_B); idle(2);                                /* any other key keeps it, and does nothing else */
    CHECK("asking then B keeps the photo", photos_count() == 4 && scr == SC_PHOTOS && M.tod == 303);
    tap(BTN_SELECT); tap(BTN_SELECT); idle(2);
    CHECK("two SELECTs delete it", photos_count() == 3 && scr == SC_PHOTOS);
    CHECK("the next one shows (the newest, as it was the last but one)", M.tod == 304 && get(dqx, dqy, dqz) == STONE);
    tap(BTN_LEFT); idle(2);
    CHECK("browsing skips the deleted", M.tod == 302 && get(dqx, dqy, dqz) == COBBLE);
    tap(BTN_LEFT); idle(2);
    CHECK("older blocks still right", M.tod == 301 && get(dqx, dqy, dqz) == AIR);
    tap(BTN_B); tap(BTN_B);
    start_world(3, -1);                                 /* a reload remembers */
    idle(2);
    CHECK("deleted photos stay deleted", photos_count() == 3);
    tap(BTN_START);
    for (int i = 0; i < 3; i++) tap(BTN_DOWN);
    tap(BTN_A);                                         /* PHOTOS: the grid */
    tap(BTN_A);                                         /* the newest */
    idle(2);
    tap(BTN_LEFT); tap(BTN_LEFT); idle(2);              /* the oldest: 301 */
    CHECK("after the reload too", M.tod == 301);
    tap(BTN_SELECT); tap(BTN_SELECT); idle(2);          /* delete the oldest */
    CHECK("the oldest can go", photos_count() == 2 && M.tod == 302);
    tap(BTN_SELECT); tap(BTN_SELECT); idle(2);
    tap(BTN_SELECT); tap(BTN_SELECT); idle(2);
    CHECK("the last one closes the wall", photos_count() == 0 && scr != SC_PHOTOS && get(dqx, dqy, dqz) == AIR);
    tap(BTN_B);
    printf("  album tests: %s\n", fails ? "FAIL" : "PASS");

    /* the goodbye card, then the welcome back the next day: wheat and a sapling grow while away,
     * a pet in a hat is glad to see you */
    {
        int f0 = fails;
        start_world(2, MODE_SURVIVAL);
        idle(2);
        int cx = ffloor(P.x) + 3, cz = ffloor(P.z) - 1, cy = ffloor(P.y);
        for (int k = 0; k < 3; k++) { set_block(cx, cy - 1, cz + k, FARMLAND); set_block(cx, cy, cz + k, CROP0); }
        int sy = colh_at(cx + 3, cz + 1);
        set_block(cx + 3, sy, cz + 1, SAPLING);
        M.pets[0] = (pet_t){.type = MOB_BOAR, .name = "BISCUIT", .x = P.x - 2, .y = P.y, .z = P.z};
        SES.seeds = 3; SES.saplings = 1; SES.finds = 2; SES.tamed = 0;
        tap(BTN_START);
        for (int i = 0; i < 5; i++) tap(BTN_DOWN);
        tap(BTN_A);                                     /* SAVE AND QUIT */
        idle(2);
        shot("49-goodbye-card");
        CHECK("save and quit shows the card", scr == SC_BYE);
        tap(BTN_A); idle(8);                            /* (the fade out first) */
        CHECK("then the goodbye", scr == SC_SEEYA);
        tap(BTN_A);
        CHECK("then the title", scr == SC_TITLE);
        svc_day++;                                      /* the next day */
        start_world(2, -1);
        P.yaw = 0; P.pitch = -0.3f;
        idle(3);
        shot("50-welcome-back");
        CHECK("the wheat ripened while away", get(cx, cy, cz) == CROP2 && get(cx, cy, cz + 2) == CROP2);
        CHECK("the sapling is a tree", get(cx + 3, sy, cz + 1) == LOG);
        idle(3 * TARGET_FPS);
        shot("51-welcome-pet");
        tap(BTN_START);
        for (int i = 0; i < 5; i++) tap(BTN_DOWN);
        tap(BTN_A);
        idle(2);
        shot("52-goodbye-quiet");
        tap(BTN_A);
        start_world(2, -1);                             /* the parents' limit runs out while playing */
        SES.mined = 14; SES.placed = 6; SES.goals = 1;
        S.limit_min = 30; S.pin = 0; S.play_day = svc_today(); S.play_secs = 30 * 60 - 2; S.bonus_secs = 0;
        idle(3 * TARGET_FPS);
        shot("53-rest-in-world");
        CHECK("the limit shows the card", scr == SC_REST && in_world);
        tap(BTN_A);
        S.limit_min = 0;
        svc_day--;
        printf("  goodbye and welcome tests: %s\n", fails > f0 ? "FAIL" : "PASS");
    }
    /* flowing water: a stone trough in the air, a source at one end */
    {
        int f0 = fails;
        chosen_seed = 613214285;                        /* (the seed the water tests below were first run on: a hole in other ground can leak by its slope) */
        start_world(2, MODE_SURVIVAL);
        idle(2);
        int wx = ffloor(P.x) + 3, wz = ffloor(P.z), wy = 0;
        for (int k = -1; k <= 11; k++) for (int e = -1; e <= 1; e++) if (colh_at(wx + k, wz + e) + 8 > wy) wy = colh_at(wx + k, wz + e) + 8;   /* over all the land (and trees) below it */
        for (int k = -1; k <= 11; k++)
            for (int e = -1; e <= 1; e++) {
                set_block(wx + k, wy - 1, wz + e, STONE);
                set_block(wx + k, wy, wz + e, e || k < 0 || k > 10 ? STONE : AIR);
                set_block(wx + k, wy + 1, wz + e, AIR);
            }
        set_block(wx, wy, wz, WATER);
        int reach = 0;                                      /* Minecraft: a block every 5 ticks, the 7th in 1.75 s */
        while (reach < 6 * TARGET_FPS && get(wx + 7, wy, wz) != WATER) { idle(1); reach++; }
        printf("  7 blocks in %.2f s (Minecraft 1.75 s)\n", (double)reach / TARGET_FPS);
        CHECK("water spreads at Minecraft's speed, 4 blocks a second", reach >= TARGET_FPS * 3 / 2 && reach <= TARGET_FPS * 2);
        idle(30);
        bool seven = true;
        for (int k = 1; k <= 7; k++) {
            const edit_t *e = edit_find(wx + k, wy, wz);
            seven = seven && get(wx + k, wy, wz) == WATER && e && e->b == WFLOW + k;
        }
        CHECK("water flows 7 blocks, one level each", seven && get(wx + 8, wy, wz) == AIR);
        P.x = (float)wx + 2.5f; P.y = (float)wy; P.z = (float)wz + 0.5f; P.vx = P.vz = 0;   /* standing in the stream, hands off */
        idle(45);
        printf("  carried %.2f blocks in 1.5 s\n", P.x - ((float)wx + 2.5f));
        CHECK("the current carries the player downstream", P.x > (float)wx + 3.5f && P.z > (float)wz + 0.2f && P.z < (float)wz + 0.8f);
        P.x = (float)wx - 0.5f; P.y = (float)wy + 1; P.z = (float)wz + 0.5f; P.yaw = 0; P.pitch = -0.45f;
        idle(2);
        shot("54a-water-levels");                           /* each block lower, down to a thin film */
        uint32_t ws = render_water_sig();
        idle(4);
        CHECK("moving water keeps the view redrawing", ws && render_water_sig() && render_water_sig() != ws);
        P.x = (float)wx + 2.5f; P.y = (float)wy + 1; P.z = (float)wz + 1.5f; P.yaw = -0.6f; P.pitch = -0.6f;
        idle(2);
        shot("54b-water-levels-side");
        P.x = (float)wx - 0.5f; P.y = (float)wy + 1; P.z = (float)wz + 0.5f; P.yaw = 0; P.pitch = -0.5f;   /* on the end wall */
        set_block(wx + 3, wy - 1, wz, AIR);                 /* a hole in the floor */
        int fall0 = 0, fall3 = 0;                           /* Minecraft: falls a block every 5 ticks too */
        for (int n = 1; n <= 90; n++) {
            idle(1);
            if (!fall0 && get(wx + 3, wy - 1, wz) == WATER) fall0 = n;
            if (!fall3 && get(wx + 3, wy - 4, wz) == WATER) fall3 = n;
        }
        printf("  fell 3 blocks in %.2f s (Minecraft 0.75 s)\n", (double)(fall3 - fall0) / TARGET_FPS);
        CHECK("water falls at Minecraft's speed", fall0 && fall3 && fall3 - fall0 >= TARGET_FPS * 2 / 3 && fall3 - fall0 <= TARGET_FPS * 5 / 6);
        shot("54-water-falls");
        CHECK("it falls through a hole", get(wx + 3, wy - 1, wz) == WATER && get(wx + 3, wy - 2, wz) == WATER);
        CHECK("and stops flowing past it", get(wx + 4, wy, wz) == AIR && get(wx + 7, wy, wz) == AIR);
        set_block(wx, wy, wz, STONE);                       /* plug the source */
        bool dry = false;
        int left = 1, gy = colh_at(wx + 3, wz), waited = 0;  /* what fell runs on downhill, then dries: wait for it */
        for (; waited < 60 * TARGET_FPS && (!dry || left); waited += 15) {
            idle(15);
            dry = true;
            for (int y = colh_at(wx + 3, wz) - 1; y <= wy; y++) dry = dry && get(wx + 3, y, wz) != WATER;
            left = 0;                                       /* the earlier pool leaks downhill further away */
            for (int i = 0; i < nedits; i++) {
                const edit_t *e = &edits[i];
                int d = edit_x(e) - wx - 3, f = edit_z(e) - wz;
                left += d >= -8 && d <= 8 && f >= -8 && f <= 8 && e->y >= gy && (e->b > WFLOW || (e->y == gy && e->b != GRASS));   /* grass spreading onto dirt is not the water's */
            }
        }
        printf("  dried in %.1f s\n", (double)waited / TARGET_FPS);
        CHECK("without a source it dries up", dry && get(wx + 1, wy, wz) == AIR);
        CHECK("and gives its edits back", left == 0 && !edit_find(wx + 5, wy, wz));
        set_block(wx + 1, wy, wz, WATER);
        set_block(wx + 3, wy, wz, WATER);
        set_block(wx + 3, wy - 1, wz, STONE);
        idle(30);
        const edit_t *mid = edit_find(wx + 2, wy, wz);
        CHECK("between two sources a new source", get(wx + 2, wy, wz) == WATER && mid && mid->b == WATER);
        int dx0 = wx + 5, dy0 = wy, dz0 = wz + 12;          /* one source on open ground: a sloped diamond */
        for (int d = -9; d <= 9; d++)
            for (int e = -9; e <= 9; e++) { set_block(dx0 + d, dy0 - 1, dz0 + e, STONE); set_block(dx0 + d, dy0, dz0 + e, AIR); }
        set_block(dx0, dy0, dz0, WATER);
        int diag = 0;                                       /* open ground: 7 blocks away on a diagonal, also 1.75 s */
        while (diag < 6 * TARGET_FPS && get(dx0 + 4, dy0, dz0 + 3) != WATER) { idle(1); diag++; }
        printf("  7 blocks away on open ground in %.2f s (Minecraft 1.75 s)\n", (double)diag / TARGET_FPS);
        CHECK("on open ground too, no faster on a diagonal", diag >= TARGET_FPS * 3 / 2 && diag <= TARGET_FPS * 2);
        idle(120 - diag > 0 ? 120 - diag : 0);
        P.x = (float)dx0 + 0.5f; P.y = (float)dy0 + 0.2f; P.z = (float)dz0 - 10.5f; P.yaw = 1.5708f; P.pitch = -0.25f;
        idle(2);
        shot("54c-water-diamond");
        {                                                   /* a source in a hole dug in the grass stays in it */
            int hx = ffloor(P.x) - 6, hz = ffloor(P.z) - 6, hy = colh_at(hx, hz) - 1;
            for (int dx = -1; dx <= 1; dx++)               /* the hole: ground around and under it, whatever the seed's slope */
                for (int dz = -1; dz <= 1; dz++) { set_block(hx + dx, hy - 1, hz + dz, DIRT); if (dx || dz) set_block(hx + dx, hy, hz + dz, GRASS); }
            set_block(hx, hy, hz, WATER);
            idle(150);
            int out = 0;
            for (int i = 0; i < nedits; i++)
                out += edits[i].b > WFLOW && edit_x(&edits[i]) >= hx - 8 && edit_x(&edits[i]) <= hx + 8 && edit_z(&edits[i]) >= hz - 8 &&
                       edit_z(&edits[i]) <= hz + 8 && edits[i].y >= hy - 1 && edits[i].y <= hy + 1;
            CHECK("water in a hole stays in it", out == 0 && get(hx, hy, hz) == WATER);
            int ax = hx + 3;                                /* a source just above another hole pours into it */
            set_block(ax, hy, hz, AIR);
            set_block(ax, hy + 1, hz, WATER);
            idle(150);
            int spread = 0;
            for (int d = -4; d <= 4; d++)
                for (int e = -4; e <= 4; e++) spread += (d || e) && get(ax + d, hy + 1, hz + e) == WATER;
            CHECK("water just above a hole pours into it, not over the grass", get(ax, hy, hz) == WATER && spread == 0);
        }
        {                                                   /* water seeks a drop: a stone floor in the air, two holes */
            int px = wx + 5, pz = wz - 12, py = wy + 4;
            for (int d = -12; d <= 12; d++)
                for (int e = -5; e <= 5; e++) {
                    set_block(px + d, py - 1, pz + e, STONE);
                    for (int u = 0; u < 3; u++) set_block(px + d, py + u, pz + e, AIR);
                }
            int ax = px - 6, bx = px + 5;                   /* a hole beside one source, three blocks from the other */
            set_block(ax + 1, py - 1, pz, AIR); set_block(ax + 1, py - 2, pz, STONE);
            set_block(bx + 3, py - 1, pz, AIR); set_block(bx + 3, py - 2, pz, STONE);
            set_block(ax, py, pz, WATER);
            set_block(bx, py, pz, WATER);
            idle(150);
            CHECK("water beside a hole runs into it", get(ax + 1, py, pz) == WATER && get(ax + 1, py - 1, pz) == WATER);
            CHECK("and nowhere else", get(ax - 1, py, pz) == AIR && get(ax, py, pz - 1) == AIR && get(ax, py, pz + 1) == AIR);
            bool lane = get(bx + 1, py, pz) == WATER && get(bx + 2, py, pz) == WATER && get(bx + 3, py - 1, pz) == WATER;
            CHECK("water runs straight to a hole 3 blocks away", lane);
            CHECK("and not the other ways", get(bx - 1, py, pz) == AIR && get(bx, py, pz - 1) == AIR && get(bx, py, pz + 1) == AIR &&
                                           get(bx + 1, py, pz + 1) == AIR && get(bx + 2, py, pz - 1) == AIR);
            P.x = (float)px + 0.5f; P.y = (float)py + 7; P.z = (float)pz - 9.5f; P.yaw = 1.5708f; P.pitch = -0.75f; P.flying = true;
            idle(2);
            shot("54d-water-seeks-holes");
            P.flying = false;
            int fy = py + 6;                                /* a waterfall: a source 3 up, over a floor of its own */
            for (int d = -7; d <= 7; d++)
                for (int e = -7; e <= 7; e++) {
                    set_block(px + d, fy - 1, pz + e, STONE);
                    for (int u = 0; u < 5; u++) set_block(px + d, fy + u, pz + e, AIR);
                }
            set_block(px, fy + 3, pz, WATER);
            P.x = (float)px + 0.5f; P.y = (float)fy; P.z = (float)pz - 3.5f; P.yaw = 1.5708f; P.pitch = -0.3f; P.flying = true;
            idle(150);                                      /* (watching from there: not standing in the new floor) */
            idle(2);
            shot("54e-waterfall");                          /* the water slopes away from where it lands, as Minecraft's */
            P.x = (float)px + 3.5f; P.y = (float)fy + 2.5f; P.z = (float)pz - 3.5f; P.yaw = 2.3f; P.pitch = -0.5f;
            idle(2);
            shot("54f-waterfall-above");
            P.flying = false;
        }
        printf("  water tests: %s\n", fails > f0 ? "FAIL" : "PASS");
    }

    /* saves write only what changed: a world with 2000 edits saved, one block more, saved again, loaded */
    {
        int f0 = fails;
        start_world(3, MODE_SURVIVAL);
        idle(2);
        int bx = ffloor(P.x) - 20, bz = ffloor(P.z) - 2, by = colh_at(bx, bz) + 8;
        if (by > BUILD_TOP - 14) by = BUILD_TOP - 14;          /* all of it under the top, the extra block too */
        for (int i = 0; i < 2000; i++) set_block(bx + i % 40, by + i / 40 % 10, bz + i / 400, COBBLE);
        size_t w0 = svc_written;
        save_world(3);
        size_t all = svc_written - w0;
        int n = nedits;
        set_block(bx, by + 12, bz, STONE);
        w0 = svc_written;
        save_world(3);
        size_t one = svc_written - w0;
        printf("  a save of %d changed blocks: %zu bytes written; one block more, the next save: %zu bytes\n", n, all, one);
        printf("  (the old format rewrote all of them every time: %zu bytes)\n", (size_t)(n + 1) * sizeof(edit_t) + one);
#ifdef SVC_FLASHSIM                                     /* flash writes whole 4 KB sectors: the log's last one and the slot's */
        CHECK("the next save writes only what changed", one <= 3 * FS_SECTOR);
#else
        CHECK("the next save writes only what changed", one < all / 4);
#endif
        start_world(3, -1);
        idle(2);
        CHECK("loaded back: the 2000 blocks and the one more", nedits == n + 1 && get(bx, by + 12, bz) == STONE &&
              get(bx + 39, by + 9, bz + 4) == COBBLE && get(bx + 17, by + 3, bz + 2) == COBBLE);
        for (int k = 0; k < 40; k++) set_block(bx + k, by + k % 10, bz, AIR);   /* some dug out again: edits go */
        save_world(3);
        int n2 = nedits;
        start_world(3, -1);
        int nl = nedits;   /* (before any frame: a spring may flow into the dug place a tick later, which is no save fault) */
        idle(2);
        CHECK("and after digging some out", nl == n2 && get(bx + 5, by + 5, bz) == AIR && get(bx + 39, by + 9, bz + 4) == COBBLE);
        printf("  append-only saves: %s\n", fails > f0 ? "FAIL" : "PASS");
    }
    /* the inventory: craft all, sort the bag (not the hotbar), trash and undo, a full bag
     * crafts nothing (and loses nothing), a used-up hotbar slot refills from the bag */
    {
        int f0 = fails;
        start_world(2, MODE_SURVIVAL);
        idle(2);
        memset(P.inv, 0, sizeof P.inv);
        for (int i = 0; i < 9; i++) hotbar_forget(i);
        P.sel = 0;                                      /* the cursor opens on it */
        P.inv[0] =(slot_t){I_PICK1, 1, (uint16_t)tool_max(I_PICK1)};
        P.inv[3] = (slot_t){TORCH, 5, 0};
        P.inv[12] = (slot_t){COBBLE, 40, 0}; P.inv[20] = (slot_t){COBBLE, 30, 0};
        P.inv[15] = (slot_t){I_SWORD2, 1, (uint16_t)tool_max(I_SWORD2)};
        P.inv[25] = (slot_t){LOG, 3, 0}; P.inv[30] = (slot_t){I_BREAD, 2, 0};
        tap(BTN_SELECT);
        idle(1);
        shot("55-inventory-recipes");
        tap(BTN_R);                                     /* planks: craft all */
        CHECK("craft all: every log made planks", inv_count(LOG) == 0 && inv_count(PLANKS) == 12);
        tap(BTN_Y);                                     /* to the bag */
        slot_t hot[9];
        memcpy(hot, P.inv, sizeof hot);
        tap(BTN_R);                                     /* sort */
        shot("56-inventory-sorted");
        CHECK("sort: the hotbar stays", !memcmp(hot, P.inv, sizeof hot));
        CHECK("sort: tools, blocks merged, food", P.inv[9].id == I_SWORD2 && P.inv[10].id == COBBLE && P.inv[10].n == 64 &&
              P.inv[11].id == COBBLE && P.inv[11].n == 6 && P.inv[12].id == I_BREAD && !P.inv[13].n);
        for (int i = 0; i < 3; i++) tap(BTN_UP);       /* hotbar -> the bag's first slot */
        tap(BTN_L);
        shot("57-inventory-trashed");
        CHECK("trash: the sword is gone", !P.inv[9].n);
        tap(BTN_L);
        CHECK("Q again on the empty slot: it is back", P.inv[9].id == I_SWORD2 && P.inv[9].n == 1);
        tap(BTN_Y | BTN_WHEEL);                         /* the wheel does not switch halves */
        tap(BTN_L);
        CHECK("after a wheel notch still in the bag (Q trashed)", !P.inv[9].n);
        tap(BTN_L);
        slot_t keep[INV_N];
        memcpy(keep, P.inv, sizeof keep);
        for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){DIRT, 64, 0};
        P.inv[35] = (slot_t){LOG, 2, 0};
        tap(BTN_X);                                     /* to the recipes: planks */
        tap(BTN_A);
        shot("58-inventory-bag-full");
        CHECK("a full bag: no craft, the logs stay", inv_count(LOG) == 2 && !inv_count(PLANKS));
        memcpy(P.inv, keep, sizeof keep);
        tap(BTN_B);
        idle(1);
        CHECK("closed", scr == SC_PLAY);
        P.inv[20] = (slot_t){TORCH, 9, 0};
        P.inv[3] = (slot_t){0, 0, 0};                   /* the last torch placed */
        idle(1);
        CHECK("used up: the hotbar slot refills from the bag", P.inv[3].id == TORCH && P.inv[3].n == 9 && !P.inv[20].n);
        printf("  inventory tests: %s\n", fails > f0 ? "FAIL" : "PASS");
    }
    {                                                   /* the town and region screens: long lines wrap, a tall one scrolls */
        int px = (int)P.x, py = (int)P.y, pz = (int)P.z;
        menu_open(SC_KEEP, 0);
        keep_spot(px, py, pz);
        idle(30);
        shot("59-keep-found");
        for (int i = 0; i < 3; i++) tap(BTN_DOWN);
        shot("59b-keep-found-last");
        tap(BTN_B);
        idle(30);
        for (int k = 1; k <= 3; k++) {
            menu_open(SC_KEEP, 0);
            keep_spot(px + 700 * k, py, pz + 300 * k);
            idle(30);
            char nm[32];
            snprintf(nm, sizeof nm, "59c-claim-%d", k);
            shot(nm);
            tap(BTN_B);
            idle(30);
        }
    }
    {                                                   /* the album: the lives are its last rows, some found, the rest in shadow */
        menu_open(SC_ALBUM, 0);
        idle(10);
        for (int i = 0; i < 9; i++) tap(BTN_DOWN);
        for (int i = 0; i < 5; i++) tap(BTN_RIGHT);
        idle(4);
        shot("61-album-lives");                         /* on the frog: found */
        tap(BTN_RIGHT); tap(BTN_RIGHT); idle(4);
        shot("61b-album-lives-unfound");                /* on the moth: not found, its hint only */
        album_find(AL_LIFE, LV_TADPOLE);
        for (int i = 0; i < LV_TADPOLE - LV_MOTH; i++) tap(BTN_RIGHT);
        idle(4);
        shot("61c-album-tadpole");                      /* on the last entry, the tadpole: found */
        tap(BTN_B);
        idle(30);
    }
    {                                                   /* the TOWNS tab: its detail wraps and scrolls */
        menu_open(SC_GOALS, 1);
        idle(30);
        shot("60-towns-tab");
        tap(BTN_Y); idle(4);
        shot("60b-towns-scrolled");
        tap(BTN_B); idle(30);
    }
shots_done:
#ifndef LK_HOTEL
    mismatches += fails;
#endif
    printf("screen fingerprint (every frame): %016llx\n", (unsigned long long)lcd_hash);
#ifdef GAME_STRIPS
    printf("strips drawn alone (every 3rd frame): %d wrong%s\n", strips_bad, strips_bad ? "  <-- FAIL" : "  (PASS)");
    mismatches += strips_bad;
#endif
    printf("shots: %d frames, mismatches: %d%s\n", frames, mismatches, mismatches ? "  <-- FAIL" : "  (PASS)");
    return mismatches ? 1 : 0;
}
