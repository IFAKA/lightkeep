/*
 * hal_nights.c - the real night (PLAN 19.7, mobs.c night_spawn/hunter_mind, lightkeep.c survival_rules): one bot per policy lives one night on a land.
 *
 *   policies  nothing (stands in the open) | torch at its feet | a hole two deep with a block over its head | a stone sword swung at what comes
 *   bands     night 1, survived = hp never reached 0: nothing <= 40%, torch >= 80%, hole >= 80%, sword 40-80%; every first bite came after a growl (TK_HARM 1) 100%
 *   n         each policy runs on up to NMAX lands (a seed each), stops early when its 95% Wilson interval lies wholly in or wholly out of the band; n is printed
 *   nights    nights 2 and 3 (the count of hunters grows) are printed, not banded
 *   delver    night 2 forced to a delver night (one comes: the delver; the delver goes to what the bot makes noise with: nothing, torch, hole and sword are heard, "still" has a torch and is silent):
 *             torch <= 40%, hole <= 40%, sword 40-80%, still >= 70%, nothing <= 40%; every delver bite after the dusk rumble 100%
 *
 * usage: build/nights [NMAX]   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

enum { P_NOTHING, P_TORCH, P_HOLE, P_SWORD, P_IRONCOAT, P_HIDECOAT, P_GEMCOAT, P_STILL, NPOL };   /* the coats: a stone sword and a coat worn (PLAN 13a); P_STILL (delver nights only): a torch, and not a sound once the dusk rumbles */
static const char *pname[NPOL] = {"nothing", "torch", "hole", "sword", "sword+iron coat", "sword+hide coat", "sword+gem coat", "still"};

static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int trail_ev(uint32_t i, trail_ev_t *e) { svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof *e, e, sizeof *e); return e->kind; }

typedef struct { bool lived; int bites, early, dbites, dearly; } run_t;

/* one night of one policy on the land of seed */
static run_t night(int pol, int nightn, uint32_t seed, int delver)
{
    run_t r = {true, 0, 0, 0, 0};
    mobs_delver_force = delver;
    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    int sx = ffloor(P.x), sz = ffloor(P.z), gy = colh_at(sx, sz);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    for (int dz = -24; dz <= 24; dz++) for (int dx = -24; dx <= 24; dx++) {   /* a cleared, flat field */
        if (get(sx + dx, gy - 1, sz + dz) != GRASS) set_block(sx + dx, gy - 1, sz + dz, GRASS);   /* (only what differs: an edit for every cell filled the table, which refused 7,600 of 24,000) */
        for (int y = gy; y < gy + 9 && y < WH; y++) if (get(sx + dx, y, sz + dz) != AIR) set_block(sx + dx, y, sz + dz, AIR);
    }
    wave_hold = 0; wild_rest = false;
    climate_hold(0, 0);
    mobs_clear();
    trail_begin(1, MODE_SURVIVAL);
    float px = (float)sx + 0.5f, pz = (float)sz + 0.5f, py = (float)gy;
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0};
    if (pol == P_TORCH || pol == P_STILL) set_block(sx + 1, gy, sz, TORCH);
    if (pol == P_HOLE) { set_block(sx, gy - 1, sz, AIR); set_block(sx, gy - 2, sz, AIR); set_block(sx, gy, sz, COBBLE); py = (float)(gy - 2); }
    if (pol >= P_SWORD) { P.inv[0] = (slot_t){I_SWORD2, 1, 0}; P.sel = 0; }
    P.coat = pol == P_IRONCOAT ? (slot_t){I_COAT2, 1, (uint16_t)tool_max(I_COAT2)} : pol == P_HIDECOAT ? (slot_t){I_COAT1, 1, (uint16_t)tool_max(I_COAT1)} : pol == P_GEMCOAT ? (slot_t){I_COAT3, 1, (uint16_t)tool_max(I_COAT3)} : (slot_t){0, 0, 0};
    svc_day = 9000 + seed;
    M.day = (uint32_t)nightn;
    P.hp = 20; P.food = 20;
    int L = LK_DAY_LEN, ns = night_start();
    uint32_t t0 = trail_at();
    for (int f = 0; f < L - ns; f++) {
        M.tod = (uint32_t)(ns + f);
        P.x = px; P.y = py; P.z = pz; P.vx = P.vz = P.vy = 0; P.food = 20;
        input_t in = {0};
        if (pol >= P_SWORD) {                                  /* face the nearest hunter within 4 blocks and hold the swing (it waits for a full charge) */
            float best = 16.0f; int bi = -1;
            for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && !mobs[i].pet) {
                float dx = mobs[i].x - P.x, dz = mobs[i].z - P.z, d2 = dx * dx + dz * dz;
                if (d2 < best) { best = d2; bi = i; }
            }
            if (bi >= 0) { P.yaw = atan2f(mobs[bi].z - P.z, mobs[bi].x - P.x); float hd = sqrtf(best) + 0.01f; P.pitch = atan2f(mobs[bi].y + 0.3f - (P.y + 1.6f), hd); if (((uint32_t)(f / 18) * 2654435761u + seed * 40503u) >> 13 & 3) in.held = BTN_R; }   /* (a hand that misses a swing in four, by the clock) */
        } else { P.yaw = 0; P.pitch = 0; }
        if (pol != P_STILL && f % 30 == 0) mobs_noise();       /* a player at work (digging, placing, shifting about) is heard; the still one is not */
        runner_sim(in);
        if (P.hp <= 0) { r.lived = false; break; }
    }
    uint32_t t1 = trail_at();
    bool grow = false, dgrow = false;
    for (uint32_t i = t0; i < t1; i++) {
        trail_ev_t e = {0};
        if (trail_ev(i, &e) != TK_HARM) continue;
        int st = e.arg & 7;
        if (e.arg & 64) {                                      /* a delver's: its rumble at dusk is the sign before its first bite */
            if (st == 1) dgrow = true;
            if (st == 2) { r.dbites++; if (!dgrow) r.dearly++; }
            continue;
        }
        if (st == 1) grow = true;
        if (st == 2) { r.bites++; if (!grow) r.early++; }
    }
    return r;
}

static void wilson(int k, int n, float *lo, float *hi)
{
    float z = 1.96f, p = (float)k / (float)n, d = 1 + z * z / (float)n;
    float c = (p + z * z / (2 * (float)n)) / d, w = z * sqrtf(p * (1 - p) / (float)n + z * z / (4 * (float)n * (float)n)) / d;
    *lo = c - w < 0 ? 0 : c - w; *hi = c + w > 1 ? 1 : c + w;
}

int main(int argc, char **argv)
{
    int NMAX = argc > 1 ? atoi(argv[1]) : 60, fails = 0, early_all = 0, bites_all = 0;
    static const float blo[NPOL] = {0.0f, 0.8f, 0.8f, 0.4f, 0.72f, 0.0f, 0.0f}, bhi[NPOL] = {0.4f, 1.0f, 1.0f, 0.8f, 1.0f, 1.0f, 1.0f};   /* iron coat: at least the sword alone (62) + 10 points, and night 3 under 100 (below); measured: any coat above 10 percent takes the sword's night 1 to 100 (the 62 is a cliff in bite gap, see HISTORY), so there is no upper band; hide and gem coats are printed, not banded */
    runner_init();
    for (int pol = 0; pol < P_STILL; pol++) {
        int live[3] = {0}, n[3] = {0};
        for (int nn = 1; nn <= 3; nn++) {
            for (int k = 0; k < NMAX; k++) {
                run_t r = night(pol, nn + 1, 1000u + 37u * (uint32_t)k, 0);
                n[nn - 1]++; live[nn - 1] += r.lived; early_all += r.early; bites_all += r.bites;
                if (nn == 1 && n[0] >= 8) {
                    float lo, hi; wilson(live[0], n[0], &lo, &hi);
                    if ((lo >= blo[pol] - 1e-4f && hi <= bhi[pol] + 1e-4f) || hi < blo[pol] || lo > bhi[pol]) break;   /* decided */
                }
                if (nn > 1 && k >= 19) break;
            }
        }
        float lo, hi, p = (float)live[0] / (float)n[0]; wilson(live[0], n[0], &lo, &hi);
        bool ok = p >= blo[pol] - 1e-4f && p <= bhi[pol] + 1e-4f;
        printf("%-7s night 2: %3.0f%% survive (n %d, 95%% %.0f-%.0f%%) band %.0f-%.0f%% %s | night 3: %.0f%% (n %d) night 4: %.0f%% (n %d)\n", pname[pol],
               100 * p, n[0], 100 * lo, 100 * hi, 100 * blo[pol], 100 * bhi[pol], ok ? "ok" : "FAIL",
               100.0f * (float)live[1] / (float)n[1], n[1], 100.0f * (float)live[2] / (float)n[2], n[2]);
        if (!ok) fails++;
        if (pol == P_IRONCOAT && live[2] == n[2]) { printf("sword+iron coat: night 4 is 100%% (n %d): too safe FAIL\n", n[2]); fails++; }
    }
    { int bit = 0;                                             /* the first night is calm: it watches and growls, no bite, with nothing done */
      for (int k = 0; k < 10; k++) { run_t r = night(0, 1, 1000u + 37u * (uint32_t)k, 0); bit += r.bites + !r.lived; }
      printf("first night, nothing done: %d bites or deaths in 10 nights %s\n", bit, bit ? "FAIL" : "ok");
      if (bit) fails++; }
    printf("growl before the first bite: %d of %d bites came with no growl before them %s\n", early_all, bites_all, early_all ? "FAIL" : "ok");
    if (early_all) fails++;
    /* delver nights (mobs.c delver_mind), forced on night 2 so the delver is the night's only hunter (from night 3 it is one of two), the delver heard by what the bot does */
    static const float dlo[NPOL] = {0.0f, 0.0f, 0.0f, 0.4f, 0, 0, 0, 0.7f}, dhi[NPOL] = {0.4f, 0.4f, 0.4f, 0.8f, 0, 0, 0, 1.0f};
    int dearly_all = 0, dbites_all = 0;
    for (int pol = 0; pol < NPOL; pol++) {
        if (pol > P_SWORD && pol != P_STILL) continue;      /* the coats are the hunter rows */
        int live = 0, n = 0;
        for (int k = 0; k < NMAX; k++) {
            run_t r = night(pol, 2, 1000u + 37u * (uint32_t)k, 1);
            n++; live += r.lived; dearly_all += r.dearly; dbites_all += r.dbites;
            if (n >= 8) {
                float lo, hi; wilson(live, n, &lo, &hi);
                if ((lo >= dlo[pol] - 1e-4f && hi <= dhi[pol] + 1e-4f) || hi < dlo[pol] || lo > dhi[pol]) break;
            }
        }
        float lo, hi, p = (float)live / (float)n; wilson(live, n, &lo, &hi);
        bool ok = p >= dlo[pol] - 1e-4f && p <= dhi[pol] + 1e-4f;
        printf("delver %-7s night 2: %3.0f%% survive (n %d, 95%% %.0f-%.0f%%) band %.0f-%.0f%% %s\n", pname[pol], 100 * p, n, 100 * lo, 100 * hi, 100 * dlo[pol], 100 * dhi[pol], ok ? "ok" : "FAIL");
        if (!ok) fails++;
    }
    printf("rumble before a delver's first bite: %d of %d bites came with no rumble before them %s\n", dearly_all, dbites_all, dearly_all ? "FAIL" : "ok");
    if (dearly_all) fails++;
    printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
