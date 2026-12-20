/*
 * hal_arrive.c - the arrival, the eyes adjusting (world_arrive, world.c): a new world's window is made small first and grown ring by ring.
 * Proves: the window it ends in is the one world_load makes (blocks, heights, sky distances, looks: a crc), it takes the steps it says
 * (LD_B columns a frame), it is small at once and whole after, streaming waits for it, and what each step costs on the Mac.
 *
 * usage: build/arrive [seeds] [DIR]   one line out; exit 1 on a failure; DIR: the frames of one start (PPM, to look at)
 */
#define _POSIX_C_SOURCE 200809L
#define SVC_BLOB_CAP (24 * 1024)                               /* (an edit log; pico-play's blobs were 1 KB: ~170 placed blocks and the save was refused) */
#define SVC_MEM_CAP 3840                                       /* the board's one flash sector per slot */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t shot[SCREEN_W * SCREEN_H];
void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) for (int x = r.x; x < r.x + r.w; x++) shot[y * SCREEN_W + x] = fb[y * SCREEN_W + x];
}
static void ppm(const char *dir, int n)
{
    char f[256]; snprintf(f, sizeof f, "%s/arrive-%02d.ppm", dir, n);
    FILE *o = fopen(f, "wb"); if (!o) return;
    fprintf(o, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { uint16_t c = shot[i]; fputc((c >> 11) << 3, o); fputc((c >> 5 & 63) << 2, o); fputc((c & 31) << 3, o); }
    fclose(o);
}
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int px_i(float v) { return (int)v - (v < 0 && v != (int)v); }
static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec / 1e3; }
static uint64_t crc_of(const void *p, size_t n, uint64_t c) { const uint8_t *b = p; while (n--) c = c * 1099511628211ull ^ *b++; return c; }
static uint64_t window_crc(void)
{
    uint64_t c = 1469598103934665603ull;
    for (int col = 0; col < WIN * WIN; col++) for (int y = 0; y < WH; y++) { uint8_t v = vox_at(col, y); c = crc_of(&v, 1, c); }   /* (the cells, not the slabs' numbers: they depend on the order the columns came)  */
    c = crc_of(colh, sizeof colh, c); c = crc_of(colhd, sizeof colhd, c);
    c = crc_of(ctop, sizeof ctop, c); c = crc_of(clook, sizeof clook, c); c = crc_of(cwet, sizeof cwet, c);
    return c;
}

/* the start the plain search finds (world_spawn_x without its shortcut) */
static int spawn_plain(void)
{
    int sx;
    for (sx = 0; sx < 4000; sx++) {
        int h = height_at(sx, 0);
        if (h <= SEA + 2 || h > 36 || climate_zone0(sx, 0) != Z_PLAIN) continue;
        int d = 8;
        while (d <= 160 && height_at(sx + d, 0) > SEA + 1 && climate_zone0(sx + d, 0) != Z_DESERT) d += 8;
        if (d > 160) break;
    }
    return sx;
}

int main(int argc, char **argv)
{
    spawn_plain_only = true;                               /* this check pins a seed's start: the plain one, with no tree asked (PLAN 19.8 step 9; build/first covers the new search) */
    int seeds = argc > 1 ? atoi(argv[1]) : 40, bad = 0;
    const char *dir = argc > 2 ? argv[2] : NULL;
    double first = 0, step_max = 0;
    runner_init();
    for (int s = 1; s <= seeds; s++) {
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        { int want = spawn_plain(), got = world_spawn_x(); if (want != got) { printf("arrive: seed %d: the start is %d, the plain search finds %d\n", s, got, want); bad++; } }
        float px, py, pz;
        world_spawn(&px, &py, &pz);
        world_progressive = false;
        world_arrive(px, pz);                                  /* (not progressive: world_load) */
        uint64_t whole = window_crc();
        if (world_arriving()) { printf("arrive: seed %d: arriving without being progressive\n", s); bad++; }
        world_reset((uint32_t)s * 2654435761u & 0x3FFFFFFFu);
        world_progressive = true;
        double t0 = now();
        world_arrive(px, pz);
        first += now() - t0;
        if (!world_arriving() || win_cut[0] != 19 || win_cut[3] != 19) { printf("arrive: seed %d: not small at once (cut %d)\n", s, win_cut[0]); bad++; }
        float qx = px + 40.0f;
        world_stream(qx, pz);                                  /* (waits while the window is made) */
        if (ox != ffloor(px) - WIN / 2) { printf("arrive: seed %d: streamed while arriving\n", s); bad++; }
        int steps = 0;
        while (world_loading_done() < 100 && steps < 400) {      /* (the job's batches, a frame each) */
            double t1 = now();
            world_job_apply(); world_job();
            double d = now() - t1;
            if (d > step_max) step_max = d;
            steps++;
            if (steps == 1) { if (get(px_i(px) + 20, 40, px_i(pz)) != BEDROCK) { printf("arrive: seed %d: the unmade ring is not a wall\n", s); bad++; } }
        }
        if (world_arriving() || steps < 20) { printf("arrive: seed %d: %d steps and still arriving %d\n", s, steps, world_arriving()); bad++; }
        if (win_cut[0] || win_cut[1] || win_cut[2] || win_cut[3]) { printf("arrive: seed %d: a cut is left\n", s); bad++; }
        if (window_crc() != whole) { printf("arrive: seed %d: the window differs from world_load's\n", s); bad++; }
        /* walked 40 blocks while it arrived (the player was told nothing): the window follows, a row at a time, and ends on the player (a stall was a wall) */
        int fr = 0;
        for (; fr < 600 && (ox != ffloor(qx) - WIN / 2 || world_streaming()); fr++) { world_job_apply(); world_stream(qx, pz); world_job(); }
        if (fr == 600) { printf("arrive: seed %d: walked during the arrival, the window never caught up (ox %d, want %d, %d rows pending)\n", s, ox, ffloor(qx) - WIN / 2, world_streaming()); bad++; }
    }
    if (dir) {                                                 /* a start as played: the frames from the key to the whole window */
        world_progressive = true;
        start_world(-1, MODE_SURVIVAL);
        for (int f = 0; f < 100; f++) { input_t in = {0}; double t1 = now(); runner_step(in); printf("  frame %d: %.0f us, arriving %d\n", f, now() - t1, world_arriving()); ppm(dir, f); }
    }
    {                                                          /* new world, walk, save, continue: the same place (the player's torch test) */
        world_progressive = true;
        start_world(1, MODE_SURVIVAL);
        for (int f = 0; f < 400; f++) {
            input_t in = {0};
            if (f > 20 && f < 140) in.ly = 127;
            if (f > 200 && f < 330) in.lx = 127;
            if (f >= 150 && f < 350) for (int j = 0; j < 3; j++) set_block((int)P.x - 8 + (f * 3 + j) % 16, (int)P.y + 2 + (f * 3 + j) / 16 % 10, (int)P.z - 6, STONE);
            runner_step(in);
        }
        float sx = P.x, sz = P.z;
        bool saved = save_world(1);
        if (!saved) { printf("arrive: save_world failed after a torch and a walk\n"); bad++; }
        start_world(1, -1);
        if (P.x != sx || P.z != sz) { printf("arrive: continue puts the player at %.1f,%.1f, saved at %.1f,%.1f\n", P.x, P.z, sx, sz); bad++; }
        else printf("arrive: continue ok at %.1f,%.1f (walked %.1f from the start)\n", sx, sz, sx - world_spawn_x());
    }
    {                                                          /* a refused save is never silent: quitting stays in the world (the player's lost progress) */
        input_t none = {0};
        #define TAP(b) do { input_t t_ = {0}; t_.pressed = (b); t_.held = (b); runner_step(t_); runner_step(none); runner_step(none); } while (0)
        start_world(1, MODE_SURVIVAL);
        for (int f = 0; f < 60; f++) runner_step(none);
        set_block((int)P.x + 2, (int)P.y + 3, (int)P.z, STONE);
        svc_refuse = true;
        TAP(BTN_START);                                        /* the pause screen (its own save is refused too) */
        if (scr != SC_PAUSE) { printf("arrive: START did not open the pause screen (%d)\n", scr); bad++; }
        TAP(BTN_UP); TAP(BTN_A);                               /* the last row: SAVE AND QUIT */
        if (scr != SC_PAUSE || !save_bad) { printf("arrive: a refused save left the world (screen %d, save_bad %d)\n", scr, save_bad); bad++; }
        TAP(BTN_A);                                            /* it now reads QUIT WITHOUT SAVING */
        if (scr != SC_BYE) { printf("arrive: the second press did not quit without saving (screen %d)\n", scr); bad++; }
        svc_refuse = false;
        start_world(1, MODE_SURVIVAL);
        for (int f = 0; f < 60; f++) runner_step(none);
        TAP(BTN_START);
        TAP(BTN_UP); TAP(BTN_A);
        if (scr != SC_BYE || save_bad) { printf("arrive: a normal save did not quit (screen %d, save_bad %d)\n", scr, save_bad); bad++; }
        else printf("arrive: a refused quit stays, a normal one leaves\n");
    }
    printf("arrive: %s; first square %.0f us, a step at most %.0f us on the Mac (%d seeds)\n", bad ? "FAIL" : "ok", first / seeds, step_max, seeds);
    return bad ? 1 : 0;
}
