/*
 * hal_dev.c - build/dev: the loop in real survival, fast, for a person (./dev.sh run). One world started the way the
 * window game starts one with LK_DEV_* set (games/lightkeep/dev.c does the placing), then N frames of the build/loop player: an hour at
 * the house, an hour at the store (the plot's east edge), an hour at the far end, round and round, health and hunger kept full. The same
 * counters as build/loop (hal_loop.c): the game's own update and spawn, nothing forced.
 *
 *   build/dev [--seed N] [--night N] [--moon new|full] [--food rich|lean|none] [--at dx,y,dz] [--frames N] [--shot PATH.ppm] [--panel] [--report]
 *
 * prints ONE last line, e.g.   seed 3 night 3 rich: hunters met 2, crops eaten 40%, bites 0, hunter-hours 2.4
 *   hunters met   wild hunters that came out (a hunter mob appeared) during the frames
 *   crops eaten   times a raider ate a crop (TK_NIGHT 126) over the ripe crops put at the start
 *   bites         TK_HARM 2
 *   hunter-hours  hours (LK_DAY_LEN / 24 frames) in which a hunter was on you (director_danger, TK_HARM 0/1/3, a raider out for your food)
 * --report prints the detail before it; --shot writes the last frame as a PPM (the player at the house, looking at the plot);
 * --panel puts the developer readout (F3 in the window) on that picture.
 * Deterministic: the same flags, the same line. Developer tool: no tally hook.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
static uint16_t lcd[SCREEN_W * SCREEN_H];
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
int hal_audio_want(void) { return 0; }

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

static int hx, hz;
static void step(int site, bool draw)
{
    input_t in = {0};
    P.x = (float)(hx + 8 * site) + 0.5f; P.z = (float)hz + 0.5f; P.y = (float)colh_at(hx + 8 * site, hz);
    P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20; P.yaw = 0; P.pitch = site ? 0 : -0.15f;
    if (draw) { runner_step(in); game_render_full(lcd); } else runner_sim(in);
}

static void shot(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    int seed = 1, night = 0, frames = 3000;
    const char *moon = 0, *food = "none", *at = 0, *shotp = 0;
    bool report = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--seed")) { seed = atoi(v); i++; }
        else if (!strcmp(a, "--night")) { night = atoi(v); i++; }
        else if (!strcmp(a, "--moon")) { moon = v; i++; }
        else if (!strcmp(a, "--food")) { food = v; i++; }
        else if (!strcmp(a, "--at")) { at = v; i++; }
        else if (!strcmp(a, "--frames")) { frames = atoi(v); i++; }
        else if (!strcmp(a, "--shot")) { shotp = v; i++; }
        else if (!strcmp(a, "--report")) report = true;
        else if (!strcmp(a, "--panel")) setenv("LK_DEV_PANEL", "1", 1);
        else { fprintf(stderr, "build/dev: unknown flag %s\n", a); return 2; }
    }
    if (frames < 1) frames = 1;
    char sb[16]; snprintf(sb, sizeof sb, "%d", seed); setenv("LK_DEV_SEED", sb, 1);
    if (night > 0) { snprintf(sb, sizeof sb, "%d", night); setenv("LK_DEV_NIGHT", sb, 1); }
    if (moon) setenv("LK_DEV_MOON", moon, 1);
    if (strcmp(food, "none")) setenv("LK_DEV_FOOD", food, 1);
    if (at) setenv("LK_DEV_AT", at, 1);

    svc_day = 9000 + 31u * (uint32_t)seed % 29;                    /* a day for the moon: each land its own (as build/loop) */
    runner_init();
    start_world(1, MODE_SURVIVAL);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    wave_hold = -1; wild_rest = true;                              /* the game's own spawn, the cells' own life */
    climate_hold(0, 0);
    trail_begin(1, MODE_SURVIVAL);
    hx = ffloor(P.x); hz = ffloor(P.z);
    if (night > 0) M.tod = (uint32_t)night_start();
    int crops = !strcmp(food, "rich") ? 8 : !strcmp(food, "lean") ? 2 : 0;
    int L = LK_DAY_LEN, hour = L / 24, on_frames = 0, ate = 0, bites = 0, foxes = 0, big = 0;
    int site_on[3] = {0}, site_bite[3] = {0};
    bool seen[MAX_MOBS] = {false};
    for (int f = 0; f < frames; f++) {
        int site = (f / hour) % 3;
        uint32_t t0 = trail_at();
        step(site, false);
        bool on = false;
        int out = 0;
        if (director_danger(&out)) on = true;
        for (int i = 0; i < MAX_MOBS; i++) {
            mob_t *m = &mobs[i];
            if (m->type == MOB_FOX && !m->pet) {
                if (!seen[i]) { seen[i] = true; foxes++; big += kind_kg(m->gene) >= 25.0f; }
            } else seen[i] = false;
            if (m->type && !m->pet && (m->pad3 & DKR_ON)) on = true;
            if (P.hp < 20 && m->type == MOB_FOX && m->cd == 30) m->type = 0;
        }
        for (uint32_t i = t0, te = trail_at(); i < te; i++) {
            trail_ev_t e = {0};
            int k = trail_ev(i, &e);
            if (k == TK_NIGHT && e.arg == 126) { ate++; on = true; }
            if (k == TK_HARM) {
                int st = e.arg & 7;
                if (st == 0 || st == 1 || st == 3) on = true;
                if (st == 2) { bites++; site_bite[site]++; }
            }
        }
        if (on) { on_frames++; site_on[site]++; }
    }
    step(0, true);                                                 /* the last frame, drawn */
    if (shotp) shot(shotp);
    int cx = hx + 8, cz = hz;
    float hunger = life_hunger(false, eco_count(cx, cz, EK_GRAZER), moon_phase());
    if (report) {
        printf("clock: day %u tod %u of %d (dusk at %d), moon %d/1024 (512 full)\n", (unsigned)M.day, (unsigned)M.tod, L, night_start(), moon_phase());
        printf("store cell: your food %d units, hunters %d (128 the usual), boldness %d (%d needed), hunger %.2f, mice %d\n",
               eco_food(cx, cz), eco_count(cx, cz, EK_HUNTER), eco_bold(cx, cz), LIFE_ATTACK_BOLD, (double)hunger, eco_mice(cx, cz));
        printf("hunters out %d (25 kg or more %d); by site (house/store/far end): hunter-hours %.1f/%.1f/%.1f, bites %d/%d/%d\n", foxes, big,
               (double)site_on[0] / hour, (double)site_on[1] / hour, (double)site_on[2] / hour, site_bite[0], site_bite[1], site_bite[2]);
    }
    char nb[24];
    if (night > 0) snprintf(nb, sizeof nb, "night %d", night); else snprintf(nb, sizeof nb, "day %u", (unsigned)M.day);
    char cell[96] = "";
    if (report) snprintf(cell, sizeof cell, " | store cell: food %d, hunters %d, bold %d, hunger %d%%", eco_food(cx, cz), eco_count(cx, cz, EK_HUNTER), eco_bold(cx, cz), (int)(hunger * 100.0f + 0.5f));
    printf("seed %d %s %s%s%s: hunters met %d, crops eaten %d%%, bites %d, hunter-hours %.1f%s\n", seed, nb, moon ? moon : "", moon ? " moon " : "", crops ? food : "no food",
           foxes, crops ? 100 * ate / crops : 0, bites, (double)on_frames / hour, cell);
    return 0;
}
