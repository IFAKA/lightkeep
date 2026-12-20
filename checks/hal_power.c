/*
 * hal_power.c - turning it off never loses play (PLAN 19 step 6): the world saves itself, and START held 2 s says "off".
 *
 * Runs on the board's flash store (core/flashstore.c on the simulated NOR flash, svc_flashsim.h: tool variant tf).
 * 1. Play for minutes of game time: walking, placing and breaking blocks, picking things up, in busy stretches (a button or a stick
 *    every frame) and idle ones. Every frame the state that a save holds (the edit table and the bag) is hashed into a history.
 * 2. Rounds of power cuts: a clean power-off at a random frame, or the power going during a save (the flash goes dead after a random
 *    number of page programs or erases, half-done ones included). The store starts again, the world is loaded from its slot, and
 *    - the world loads (it is the same world, not a new one);
 *    - what loaded is a state it really had (a mix of two saves is found nowhere in the history);
 *    - the play lost, from the first change the slot lacks to the cut, is at most the autosave's limit (AUTO_MAX_S + 2 s).
 * 3. Cost: the flash erases and pages a save takes (the board stops ~45 ms for each erase, PICO.md), the saves per minute of play,
 *    and from them the sector erases an hour of play costs.
 * 4. START: a tap opens the pause screen and holding it for 2 s (not one frame less) saves and puts up the wallpaper; the slot then
 *    holds everything.
 *
 * usage: build/power [rounds=24] [seed=1]   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define LIMIT_S   32                                   /* the autosave's promise: AUTO_MAX_S (30) + the one-second clock + a second to spare */
#define HUNT_LIMIT_S 92                                /* while a hunter watches you the busy save waits up to AUTO_HUNT_S (90) + 2 */
static bool hunted[4096];                              /* per tick of history: tension at the watch stage (lightkeep.c AUTO_HUNTED) */
#define HIST      4096                                 /* ticks of history (2 minutes) */
static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static uint32_t hist[HIST], hist_b[HIST];                            /* hist[t % HIST]: the hash of what a save would hold at the end of tick t */
static long tick;                                      /* ticks played (30 a second), across the power cuts */

/* The changes and the bag are two writes (the regions, then the slot): a cut between them leaves the changes of one save with the bag of the one
 * before, so each is held against its own history. The changes are hashed in no order (the table is a cache: its order is not the world's). */
static uint32_t edits_sig(void)
{
    uint32_t h = (uint32_t)nedits * 2654435761u, s = 0;
    for (int i = 0; i < nedits; i++) {
        uint32_t e = 2166136261u;
        e = (e ^ (uint32_t)edit_x(&edits[i])) * 16777619u; e = (e ^ (uint32_t)edit_z(&edits[i])) * 16777619u;
        e = (e ^ edits[i].y) * 16777619u;                  e = (e ^ edits[i].b) * 16777619u;
        e ^= e >> 15; e *= 2246822519u; e ^= e >> 13;
        s += e;
    }
    return h ^ s;
}
/* A save writes one region a tick: after a cut each region is as of its own save, so the changes are held region by region. */
#define NREG 64
typedef struct { int rx, rz; uint32_t sig, n; } rsig_t;
typedef struct { int n; rsig_t r[NREG]; } rsigs_t;
static void region_sigs(rsigs_t *o)
{
    o->n = 0;
    for (int i = 0; i < nedits; i++) {
        int rx = edit_x(&edits[i]) >> 5, rz = edit_z(&edits[i]) >> 5, k;
        for (k = 0; k < o->n; k++) if (o->r[k].rx == rx && o->r[k].rz == rz) break;
        if (k == o->n) { if (o->n == NREG) continue; o->r[o->n++] = (rsig_t){rx, rz, 0, 0}; }
        uint32_t e = 2166136261u;
        e = (e ^ (uint32_t)edit_x(&edits[i])) * 16777619u; e = (e ^ (uint32_t)edit_z(&edits[i])) * 16777619u;
        e = (e ^ edits[i].y) * 16777619u;                  e = (e ^ edits[i].b) * 16777619u;
        e ^= e >> 15; e *= 2246822519u; e ^= e >> 13;
        o->r[k].sig += e; o->r[k].n++;
    }
}
static uint32_t sig_of(const rsigs_t *o, int rx, int rz) { for (int k = 0; k < o->n; k++) if (o->r[k].rx == rx && o->r[k].rz == rz) return o->r[k].sig; return 0; }
static rsigs_t hist_r[4096];
/* The table holds a region only while it is loaded (the window's: a far region is forgotten, its flash copy stays), so a region the play left
 * and came back to is in no tick of the 2-minute history. side[] holds every state each region had, with the tick it ended (open: still true). */
typedef struct { int rx, rz; uint32_t sig; long end; bool open; } side_t;
static side_t side[1024]; static int nside;
static side_t *side_latest(int rx, int rz) { for (int i = nside - 1; i >= 0; i--) if (side[i].rx == rx && side[i].rz == rz && side[i].open) return &side[i]; return NULL; }
static void side_set(int rx, int rz, uint32_t sig, long t)
{
    side_t *o = side_latest(rx, rz);
    if (o && o->sig == sig) return;
    if (!o && sig == 0) return;
    if (o) { o->open = false; o->end = t; }
    if (nside < 1024) side[nside++] = (side_t){rx, rz, sig, 0, true};
}
static void side_update(const rsigs_t *cur, long t)    /* the table at tick t */
{
    for (int k = 0; k < cur->n; k++) side_set(cur->r[k].rx, cur->r[k].rz, cur->r[k].sig, t);
    for (int i = 0; i < nside; i++) {                  /* a loaded region the table no longer has changes of: empty */
        if (!side[i].open) continue;
        int rx = side[i].rx, rz = side[i].rz, k;
        for (k = 0; k < cur->n; k++) if (cur->r[k].rx == rx && cur->r[k].rz == rz) break;
        if (k == cur->n && edits_region_loaded(rx, rz)) side_set(rx, rz, 0, t);
    }
}
/* the last tick the region was as `want` (f for a state still true), -1 if never */
static long side_last(int rx, int rz, uint32_t want, long f)
{
    long best = -1;
    if (want == 0 && !side_latest(rx, rz)) return f;
    for (int i = 0; i < nside; i++)
        if (side[i].rx == rx && side[i].rz == rz && side[i].sig == want) { long e = side[i].open ? f : side[i].end; if (e > best) best = e; }
    return best;
}
static uint32_t bag_sig(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)P.inv;
    for (size_t i = 0; i < sizeof P.inv; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static uint32_t state_sig(void) { return edits_sig() * 31u ^ bag_sig(); }

static uint32_t erases_now(void) { return fs_stats().writes; }   /* sectors written: each one takes a sector to erase in the end (the store rotates through all of them) */
static uint32_t total_writes, cost_ticks, cost_saves;   /* over the ticks with a healthy store */
static uint32_t saves_seen, erases_all, pages_all, worst_erases, worst_pages;
static uint32_t busy_ticks;
static uint32_t worst_frame_pages, over_pages, frame_erases;   /* per frame (runner_sim): pages programmed, frames over FS_TICK_PAGES, frames with an inline sector erase */

/* One tick of play: busy (a stick every frame, a change every 2 s) or idle (nothing, a change every 5 s). */
static bool busy;
static void play_tick(void)
{
    input_t in;
    memset(&in, 0, sizeof in);
    if (busy) { in.lx = (int8_t)(rnd() % 120); in.ly = (int8_t)(60 + rnd() % 60); in.rx = (int8_t)(rnd() % 40); busy_ticks++; }
    if (tick % (busy ? 60 : 150) == 7) {
        int x = ffloor(P.x) + (int)(rnd() % 9) - 4, z = ffloor(P.z) + (int)(rnd() % 9) - 4;
        int y = colh_at(x, z) + (int)(rnd() % 3);
        if (rnd() & 1) set_block(x, y, z, rnd() & 1 ? COBBLE : AIR);
        else inv_add(rnd() & 1 ? I_APPLE : I_STICK, 1);
    }
    uint32_t w0 = fs_stats().writes, sv = save_count, e0 = erases_now(), p0 = (uint32_t)(svc_written / FS_PAGE);
    uint32_t pg0 = (uint32_t)(svc_written / FS_PAGE), er0 = fsim_erase_calls;
    bool was_play = scr == SC_PLAY;
    runner_sim(in);
    if (fsim_budget < 0 && was_play && scr == SC_PLAY && tick > 10 && !(in.held & BTN_START)) {   /* (the first frames of a world write its slot on purpose; a frame the player asked a save of - pause, quit, suspend, START held - finishes its sectors on purpose) */ uint32_t pg = (uint32_t)(svc_written / FS_PAGE) - pg0, er = fsim_erase_calls - er0; if (pg > worst_frame_pages) worst_frame_pages = pg; if (pg > 2) over_pages++; if (er) frame_erases++; }
    tick++;
    if (fsim_budget < 0) { total_writes += fs_stats().writes - w0; cost_ticks++; cost_saves += save_count - sv; }
    hist[tick % HIST] = state_sig(); region_sigs(&hist_r[tick % HIST]); if (!fsim_dead) side_update(&hist_r[tick % HIST], tick);   /* (a dead flash: the window may not have read its regions back) */ hist_b[tick % HIST] = bag_sig();
    hunted[tick % HIST] = director_tension() >= 4000;
    if (save_count != sv && fsim_budget < 0) {            /* a save in this tick (not a cut one): what it cost the flash */
        uint32_t e = erases_now() - e0, p = (uint32_t)(svc_written / FS_PAGE) - p0;
        saves_seen++; erases_all += e; pages_all += p;
        if (e > worst_erases) worst_erases = e;
        if (p > worst_pages) worst_pages = p;
    }
}

static void play(long n) { for (long i = 0; i < n; i++) { if (tick % 900 == 0) busy = !busy; play_tick(); } }

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int rounds = argc > 1 ? atoi(argv[1]) : 24;
    rng = argc > 2 ? (uint32_t)atoi(argv[2]) * 2654435761u | 1 : 12345;
    runner_init();
    fs_async(true);                                     /* as on the board: a sector is staged and programmed 2 pages a frame (svc_flash_tick, once a frame) */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    uint32_t seed0 = M.seed;
    play(60);                                           /* the start's own save (save_new) */
    CHECK(save_count >= 1, "a new world saves itself at the start");

    long worst_lost = 0; int cuts = 0, clean = 0, mid = 0, hunt_rounds = 0;
    for (int r = 0; r < rounds; r++) {
        play(30 + rnd() % (50 * 30));                   /* up to 50 s of play, anywhere in the autosave's cycle */
        bool cut = r % 4 != 3;
        if (cut) {
            fsim_cut_after((long)(rnd() % 24));
            long t0 = tick;
            while (!fsim_dead && tick - t0 < 100 * 30) { if (tick % 900 == 0) busy = !busy; play_tick(); }
            CHECK(fsim_dead, "round %d: the power was never cut: no save in 100 s of changes", r);
            if (!fsim_dead) { fsim_budget = -1; }
            else mid++;
            cuts++;
        } else clean++;
        long f = tick;
        fsim_reboot();                                  /* power on: the store reads its flash again */
        save_bad = false;
        start_world(1, -1);
        bool same = in_world && M.seed == seed0 && scr == SC_PLAY;
        CHECK(same, "round %d: the world did not load (in_world %d seed %u of %u)", r, in_world, M.seed, seed0);
        if (!same) break;
        uint32_t loaded = state_sig(), lb = bag_sig();
        rsigs_t lr; region_sigs(&lr);
        long g = -1, ge = f, gb = -1;                       /* ge: the oldest save any region is as of */
        for (long k = f; k > f - HIST + 1 && k > 0; k--) if (hist_b[k % HIST] == lb) { gb = k; break; }
        {
            rsigs_t keys = lr;                              /* the regions the loaded world holds (the window it comes up in is where the slot's player stands: older than the play at the cut) */
            for (int q = 0; q < keys.n && ge >= 0; q++) {
                long gr = -1;
                uint32_t want = sig_of(&lr, keys.r[q].rx, keys.r[q].rz);
                for (long k = f; k > f - HIST + 1 && k > 0; k--) {
                    const rsigs_t *h = &hist_r[k % HIST];
                    if (sig_of(h, keys.r[q].rx, keys.r[q].rz) == want) { gr = k; break; }
                }
                { long sl = side_last(keys.r[q].rx, keys.r[q].rz, want, f); if (sl > gr) gr = sl; }
                if (gr < 0) { ge = -1; printf("  region %d,%d: loaded %u changes\n", keys.r[q].rx, keys.r[q].rz, lr.r[q].n); break; }
                if (gr < ge) ge = gr;
            }
        }
        if (ge >= 0 && gb >= 0) g = ge < gb ? ge : gb;     /* (the older of the two: what the play lost) */
        CHECK(g >= 0, "round %d: the loaded world is a state the play never had (changes %s, bag %s; table %d)", r, ge >= 0 ? "ok" : "NEVER", gb >= 0 ? "ok" : "NEVER", nedits);
        if (g >= 0) {
            long lost = f - g;                          /* from the first change the slot lacks to the cut */
            if (lost > worst_lost) worst_lost = lost;
            int lim = LIMIT_S;
            for (long k = g; k <= f; k++) if (hunted[k % HIST]) { lim = HUNT_LIMIT_S; hunt_rounds++; break; }
            CHECK(lost <= lim * TARGET_FPS, "round %d: %.1f s of play lost (limit %d s%s)", r, (double)lost / TARGET_FPS, lim, lim == LIMIT_S ? "" : ", hunted");
        }
        hist[tick % HIST] = loaded; hist_r[tick % HIST] = lr; hist_b[tick % HIST] = lb; side_update(&lr, tick);   /* from here the loaded world is the truth */
        play(2);
    }
    double mins = (double)cost_ticks / TARGET_FPS / 60.0;
    double saves_min = (double)cost_saves / mins, erases_save = (double)total_writes / (double)(cost_saves ? cost_saves : 1);
    printf("power: %d cuts (%d in a save, %d clean, %d with a hunter on you: limit %d s), worst loss %.1f s (limit %d s)\n", cuts + clean, mid, clean, hunt_rounds, HUNT_LIMIT_S, (double)worst_lost / TARGET_FPS, LIMIT_S);
    printf("save cost: %u saves in %.1f min of play (%.2f a minute); %.2f sectors written (so erased, in the end) a save on average, worst %u sectors, %u pages; %.0f sector erases an hour of play, all writes counted\n",
           saves_seen, mins, saves_min, erases_save, worst_erases, worst_pages, (double)total_writes / mins * 60.0);

    /* START: a tap opens the pause screen; held 2 s it saves at once and puts up the wallpaper */
    start_world(1, -1);
    play(30);
    set_block(ffloor(P.x) + 2, colh_at(ffloor(P.x) + 2, ffloor(P.z)), ffloor(P.z), COBBLE);
    inv_add(I_APPLE, 3);
    rsigs_t want_r; region_sigs(&want_r); uint32_t want_b = bag_sig(), sv0 = save_count;
    input_t st; memset(&st, 0, sizeof st);
    st.held = BTN_START;
    for (int i = 0; i < 2 * TARGET_FPS - 1; i++) { st.pressed = i == 0 ? BTN_START : 0; runner_sim(st); }
    CHECK(in_world && scr == SC_PAUSE, "START held for 1.97 s: the pause screen, still in the world (in_world %d scr %d)", in_world, scr);
    st.pressed = 0; runner_sim(st);
    CHECK(!in_world && scr == SC_SEEYA, "START held for 2 s: the wallpaper (in_world %d scr %d)", in_world, scr);
    CHECK(save_count > sv0, "START held for 2 s saved the world");
    rsigs_t saved_r; region_sigs(&saved_r);                 /* (the table at the cut: the window may have read more regions from the flash during the 2 s than want_r held; they were on flash before) */
    fsim_reboot(); save_bad = false;
    start_world(1, -1);
    bool same_all = in_world && bag_sig() == want_b;
    { rsigs_t now; region_sigs(&now); for (int q = 0; q < now.n; q++) if (now.r[q].sig != sig_of(&saved_r, now.r[q].rx, now.r[q].rz)) same_all = false; }   /* (the regions the world came up with: the table at the cut, nothing lost, nothing made up) */
    CHECK(same_all, "after START held 2 s the slot holds every change (power cut right then loses nothing)");
    /* a tap only pauses */
    play(30);
    st.held = BTN_START; st.pressed = BTN_START; runner_sim(st);
    st.held = 0; st.pressed = 0; for (int i = 0; i < 90; i++) runner_sim(st);
    CHECK(in_world && scr == SC_PAUSE, "a tap of START pauses and stays in the world (in_world %d scr %d)", in_world, scr);
    /* a hold that is let go early starts over */
    st.held = BTN_START; for (int i = 0; i < 50; i++) runner_sim(st);
    st.held = 0; runner_sim(st);
    st.held = BTN_START; for (int i = 0; i < 50; i++) runner_sim(st);
    CHECK(in_world, "two holds of 50 frames do not add up to 2 s");

    CHECK(over_pages == 0, "a play frame programmed %u pages (worst), over the tick's 2, in %u frames: a game call finished a staged sector", worst_frame_pages, over_pages);
    CHECK(frame_erases == 0, "%u play frames erased a sector inside a call", frame_erases);
    printf("flash per frame: worst %u pages, %u frames over 2 pages, %u frames with an inline erase\n", worst_frame_pages, over_pages, frame_erases);
    printf("%s (%d checks)\n", fails ? "FAIL" : "PASS: a power cut loses at most the autosave's limit, the world always loads, START held 2 s saves and says so", checks);
    return fails ? 1 : 0;
}
