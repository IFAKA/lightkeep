/*
 * hal_bigbuild.c - block changes live in flash by region, not in RAM (PLAN 19.9 step 12b): 100,000 changes read back.
 *
 * Runs on the board's flash store (core/flashstore.c on the simulated NOR flash: tool variant tf). One process per core, one seed each
 * (the world, the sites, the blocks). A process walks to sites (the corner where 4 regions meet, one site 300+ blocks from the last), and at each:
 *  - an epoch: random changes (set_block, in the middle 24x24 columns, any height), then a save of all of them (save_world), or a
 *    save that the power cuts at a random page program or erase (save_world_step, one region a call, as the autosave does);
 *  - after a cut the store starts again and the world loads from its slot: every cell of the site holds the value it had
 *    at the last complete save, or the value of the epoch's last write (a region is all or nothing), never another;
 *  - one epoch writes more unsaved changes than the buffer holds: set_block says no (the game's "WORLD MEMORY FULL"), nothing
 *    already placed is lost, and the save frees the buffer;
 *  - at the end every site is visited again after a clean restart: every change ever saved reads back.
 * A changes of a site is far less than a window can show (4096 resident), as in play (PLAN 19.9).
 *
 * usage: build/bigbuild [seeds=8 [changes per seed=12500]]   all seeds, one process per core (exit status 1 on a failure)
 *        build/bigbuild --seed S [changes]                    one seed
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1
#define _DEFAULT_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "lightkeep.h"

static int checks, fails;
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 12) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* The model: every cell ever changed, its value before the first change (base), at the last complete save (com) and now (last). */
#define KEYS 32768
typedef struct { int32_t x, z; uint8_t y, used, base, com, last; uint8_t site; } key_t2;
static key_t2 key[KEYS];
static int nkeys;
static key_t2 *keyf(int x, int y, int z, bool add)
{
    uint32_t h = ((uint32_t)x * 73856093u ^ (uint32_t)z * 19349663u ^ (uint32_t)y * 83492791u) % KEYS;
    for (;;) {
        key_t2 *k = &key[h];
        if (!k->used) { if (!add) return 0; k->used = 1; k->x = x; k->z = z; k->y = (uint8_t)y; nkeys++; return k; }
        if (k->x == x && k->z == z && k->y == y) return k;
        h = (h + 1) % KEYS;
    }
}
#define NSITE 10
static int sx[NSITE + 1], sz[NSITE + 1], nsite;

static void settle(int cx, int cz)                     /* walk the window to the site: the player there, the columns made */
{
    P.x = (float)cx + 0.5f; P.z = (float)cz + 0.5f; P.y = 60.0f; P.vx = P.vz = P.vy = 0;
    world_load((float)cx, (float)cz);
    world_load_finish();
}
static void reload(void)                               /* power on again: the store reads its flash, the slot loads */
{
    fsim_reboot();
    save_bad = false;
    start_world(1, -1);
}

static const uint8_t pal[] = { STONE, DIRT, COBBLE, PLANKS, AIR, STONE, AIR, DIRT };   /* (no sand or gravel: they fall when the world ticks) */
static long placed, saves_clean, saves_cut, full_hits, regions_cut;
static void verify_site(int s, const char *why, bool adopt, bool allow_last)
{
    for (int i = 0; i < KEYS; i++) {
        key_t2 *k = &key[i];
        if (!k->used || k->site != s) continue;
        if (k->com == k->base && k->last == k->base) continue;   /* (a cell back at what the land had: no change is stored, the land's own state may move: not a store question) */
        int g = get(k->x, k->y, k->z);
        bool ok = k->com == 255 || g == k->com || (allow_last && g == k->last);   /* (255: not saved yet: the land's own value, read before, may have been a passing state) */
        CHECK(ok, "%s: site %d cell %d,%d,%d reads %d, saved %d, last %d (base %d)", why, s, k->x, k->y, k->z, g, k->com, k->last, k->base);
        if (!ok && fails < 3) { edit_t *e = edit_find(k->x, k->y, k->z); static svc_change_t buf[8192]; int n = svc_region_read(1, k->x >> 5, k->z >> 5, buf, 8192), at = -1; for (int q = 0; q < n; q++) if (buf[q].xz == (uint16_t)((k->z & 31) * 32 + (k->x & 31)) && buf[q].y == k->y) at = buf[q].block; printf("   edit in table %d (dirty %d), flash holds %d (of %d in region), unsaved %d\n", e ? e->b : -1, e ? edit_dirty((int)(e - edits)) : -1, at, n, edits_unsaved()); }
        if (adopt) { k->com = k->last = (uint8_t)g; if (g != STONE && g != DIRT && g != SAND && g != AIR && g != COBBLE && g != GRAVEL && g != PLANKS) k->site = 255; }   /* (a passing state of the land, not a change of ours) */
    }
}
static void epoch(int s, int n)
{
    for (int i = 0; i < n; i++) {
        int y = 1 + (int)(rnd() % (WH - 3)), r = y >= DL ? 7 : 12;   /* (over row DL a column needs a slab from the pool of LK_SLABS: a heap 14 wide, not 24, which a player's tower is nearer to) */
        int x = sx[s] - r + (int)(rnd() % (2 * r)), z = sz[s] - r + (int)(rnd() % (2 * r));
        int b = pal[rnd() % sizeof pal];
        key_t2 *k = keyf(x, y, z, false);
        int was = get(x, y, z);
        if (!k && b == was) continue;                  /* (a change to what the land already has is no change: the store drops it) */
        if (!set_block(x, y, z, b)) { full_hits++; continue; }
        if (!k) { k = keyf(x, y, z, true); k->base = (uint8_t)was; k->com = 255; k->site = (uint8_t)s; }
        k->last = (uint8_t)b;
        if (get(x, y, z) != b) k->site = 255;           /* (the block flowed or settled as it went in, water next to it: not a store question, left out) */
        placed++;
    }
}

static void run(uint32_t seed, long quota)
{
    rng = seed * 2654435761u | 1;
    runner_init();
    chosen_seed = 5000 + seed;
    start_world(1, MODE_CREATIVE);
    for (int i = 0; i < 60; i++) { input_t in; memset(&in, 0, sizeof in); runner_sim(in); }
    while (placed < quota) {
        int s;
        if (nsite < NSITE && (nsite == 0 || rnd() % 3 == 0)) { s = nsite++; sx[s] = 32 * (int)(1000 + 12 * s + rnd() % 8); sz[s] = 32 * (int)(1000 + 12 * s + rnd() % 8); }
        else s = (int)(rnd() % nsite);
        settle(sx[s], sz[s]);
        verify_site(s, "arrive", false, false);       /* (the site is as it was saved) */
        int n = 50 + (int)(rnd() % 350);
        epoch(s, n);
        if (rnd() % 3) {                               /* a complete save */
            CHECK(save_world(1), "site %d: the save was refused", s);
            for (int i = 0; i < KEYS; i++) if (key[i].used) key[i].com = key[i].last;
            saves_clean++;
        } else {                                       /* the power goes in the middle of a save */
            fsim_cut_after((long)(rnd() % 40));
            for (int i = 0; i < 24 && !fsim_dead; i++) if (save_world_step(1) != 2) break;
            if (fsim_dead) regions_cut++;
            saves_cut++;
            reload();
            settle(sx[s], sz[s]);
            verify_site(s, "after a power cut", true, true);
            for (int i = 0; i < KEYS; i++) if (key[i].used) key[i].com = key[i].last;   /* (the other sites were saved whole before) */
            /* adopt for the other sites: they were all saved before this epoch, so unchanged */
        }
        if (rnd() % 4 == 0) { reload(); }
    }
    reload();
    for (int s = 0; s < nsite; s++) { settle(sx[s], sz[s]); verify_site(s, "at the end", false, false); }
    /* The flash fills: one change in a region of its own until a save is refused (each region takes a sector). Then the unsaved
     * changes pile up to their limit and set_block says no (the game's "WORLD MEMORY FULL"); nothing saved is lost. */
    int refused = -1, fs_ = NSITE;
    for (int r = 0; r < 3000 && refused < 0; r++) {
        sx[fs_] = 32 * (3000 + r) + 16; sz[fs_] = 32 * 3000 + 16;
        settle(sx[fs_], sz[fs_]);
        int was = get(sx[fs_], 20, sz[fs_]), b = was == STONE ? DIRT : STONE;
        CHECK(set_block(sx[fs_], 20, sz[fs_], b), "region %d: set_block said no with room", r);
        if (!save_world(1)) refused = r;
        else { key_t2 *k = keyf(sx[fs_], 20, sz[fs_], true); k->base = (uint8_t)was; k->com = k->last = (uint8_t)b; k->site = (uint8_t)fs_; }
    }
    CHECK(refused >= 0, "3000 regions of one change each, and the flash was never full");
    reload();
    for (int s = 0; s < nsite; s++) { settle(sx[s], sz[s]); verify_site(s, "right after the refused save", false, false); }
    settle(sx[fs_], sz[fs_]);
    long full0 = full_hits;
    {
        key_t2 *self = keyf(sx[fs_], 20, sz[fs_], false);
        if (self) self->last = self->com;
        for (int i = 0; i < 3000; i++) {
            int x = sx[fs_] + (int)(rnd() % 24), z = sz[fs_] + (int)(rnd() % 24), y = 30 + (int)(rnd() % 20);
            if (!set_block(x, y, z, STONE)) full_hits++;
        }
    }
    CHECK(full_hits > full0 && full_hits - full0 < 3000, "a full flash: set_block said no %ld times of 3000 (the limit's worth went in first)", full_hits - full0);
    reload();
    for (int s = 0; s < nsite; s++) { settle(sx[s], sz[s]); verify_site(s, "after the flash filled", false, false); }
    printf("seed %u: %ld changes over %d sites (%d cells), %ld saves, %ld cut inside a save, flash full at region %d, set_block said no %ld times, %d fails\n",
           seed, placed, nsite, nkeys, saves_clean + saves_cut, regions_cut, refused, full_hits, fails);
}


/* ONE region with more than 20,000 changes (a region is 32 x 32 columns of 64 cells: 65,536 cells). The list is written to the store, then rounds
 * add 300 changes through the game (set_block, then save_world, a complete one or one the power cuts) so region_save merges the
 * flash's whole list with the dirty ones a chunk at a time; after each round (and each cut) every change of the region is read back from the
 * flash: all of the old list, with the same values, and the round's changes all there or all missing (a region is all or nothing). */
#define BIGN 20000
static svc_change_t bigC[BIGN + 4000], bigS[BIGN + 4000];
static uint8_t bigbit[65536 / 8];
static int bign;
static bool big_in(int xz, int y) { int k = xz * 64 + y; return bigbit[k >> 3] >> (k & 7) & 1; }
static void big_mark(int xz, int y) { int k = xz * 64 + y; bigbit[k >> 3] |= (uint8_t)(1 << (k & 7)); }
static int big_read(svc_change_t *out, int max)       /* the region from flash, a random few at a time */
{
    int n = 0;
    if (!svc_region_open(1, 50, 50)) return -1;
    for (;;) {
        int cap = 1 + (int)(rnd() % 300);
        if (n + cap > max) cap = max - n;
        if (cap <= 0) return -2;
        int k = svc_region_next(out + n, cap);
        if (k < 0) return -3;
        if (!k) return n;
        n += k;
    }
}
static void bigregion(void)
{
    rng = 99991;
    runner_init();
    chosen_seed = 7000;
    start_world(1, MODE_CREATIVE);
    for (int i = 0; i < 60; i++) { input_t in; memset(&in, 0, sizeof in); runner_sim(in); }
    const int RX = 50, RZ = 50, X0 = RX * 32, Z0 = RZ * 32;
    settle(X0 + 16, Z0 + 16);
    CHECK(save_world(1), "big: the first save");
    while (bign < BIGN) { int xz = (int)(rnd() % 1024), y = (int)(rnd() % 64); if (!big_in(xz, y)) { big_mark(xz, y); bign++; } }
    int n = 0;
    for (int xz = 0; xz < 1024; xz++) for (int y = 0; y < 64; y++) if (big_in(xz, y)) bigC[n++] = (svc_change_t){(uint16_t)xz, (uint8_t)y, pal[rnd() % 8]};
    CHECK(svc_region_begin(1, RX, RZ), "big: begin");
    for (int at = 0; at < n;) { int k = 1 + (int)(rnd() % 700); if (at + k > n) k = n - at; CHECK(svc_region_put(bigC + at, k), "big: put at %d", at); at += k; }
    CHECK(svc_region_commit(), "big: commit");
    int m = big_read(bigS, BIGN + 4000);
    CHECK(m == n && !memcmp(bigS, bigC, (size_t)n * sizeof bigC[0]), "big: %d changes in one region read back (%d)", n, m);
    long cuts = 0, whole = 0;
    for (int r = 0; r < 10; r++) {
        static svc_change_t add[300];
        int na = 0;
        while (na < 300) {
            int xz = (int)(rnd() % 1024), y = 1 + (int)(rnd() % 50), x = X0 + (xz & 31), z = Z0 + (xz >> 5);
            if (big_in(xz, y)) continue;
            int cur = get(x, y, z), b = pal[rnd() % 8];
            if (b == cur) continue;
            if (!set_block(x, y, z, b)) { CHECK(false, "big: set_block said no with room (round %d)", r); break; }
            big_mark(xz, y);
            add[na++] = (svc_change_t){(uint16_t)xz, (uint8_t)y, (uint8_t)b};
        }
        bool cut = r % 2 == 1;
        if (cut) {
            fsim_cut_after((long)(rnd() % 90));
            for (int i = 0; i < 4 && !fsim_dead; i++) if (save_world_step(1) != 2) break;
            if (fsim_dead) cuts++;
            fsim_reboot();
        } else CHECK(save_world(1), "big: round %d save", r);
        int m2 = big_read(bigS, BIGN + 4000);
        CHECK(m2 >= n, "big: round %d: %d changes read, %d before", r, m2, n);
        int i = 0, lost = 0, missing_old = 0;
        for (int q = 0; q < n && m2 > 0; q++) {                      /* every old change, same value */
            while (i < m2 && (bigS[i].xz < bigC[q].xz || (bigS[i].xz == bigC[q].xz && bigS[i].y < bigC[q].y))) i++;
            if (i >= m2 || bigS[i].xz != bigC[q].xz || bigS[i].y != bigC[q].y || bigS[i].block != bigC[q].block) missing_old++;
        }
        CHECK(!missing_old, "big: round %d: %d old changes missing or changed", r, missing_old);
        for (int q = 0; q < na; q++) {
            int lo = 0, hi = m2 - 1, f = 0;
            while (lo <= hi) { int mid = (lo + hi) / 2; uint32_t a = (uint32_t)bigS[mid].xz << 8 | bigS[mid].y, b2 = (uint32_t)add[q].xz << 8 | add[q].y;
                               if (a == b2) { f = bigS[mid].block == add[q].block; break; } if (a < b2) lo = mid + 1; else hi = mid - 1; }
            lost += !f;
        }
        CHECK(cut ? (lost == 0 || lost == na) : lost == 0, "big: round %d (%s): %d of %d new changes missing", r, cut ? "cut" : "clean", lost, na);
        whole += lost == 0;
        n = m2;
        memcpy(bigC, bigS, (size_t)n * sizeof bigC[0]);
        memset(bigbit, 0, sizeof bigbit);
        for (int q = 0; q < n; q++) big_mark(bigC[q].xz, bigC[q].y);
    }
    printf("one region: %d changes at the start, %d at the end, 10 merges of 300 (5 cut inside a save, %ld cut for real, %ld whole), %d fails\n", BIGN, n, cuts, whole, fails);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int nseeds = 8; long per = 12500; int one = -1;
    if (argc > 1 && !strcmp(argv[1], "--region")) one = -2;
    else if (argc > 2 && !strcmp(argv[1], "--seed")) { one = atoi(argv[2]); if (argc > 3) per = atol(argv[3]); }
    else { if (argc > 1) nseeds = atoi(argv[1]); if (argc > 2) per = atol(argv[2]); }
    if (one == -2) { bigregion(); return fails ? 1 : 0; }
    if (one >= 0) { run((uint32_t)one, per); return fails ? 1 : 0; }
    int nproc = (int)sysconf(_SC_NPROCESSORS_ONLN); if (nproc < 1) nproc = 1;
    int bad = 0, running = 0;
    { pid_t p = fork(); if (p == 0) { bigregion(); _exit(fails ? 1 : 0); } running++; }
    for (int s = 1; s <= nseeds; s++) {
        if (running >= nproc) { int st; wait(&st); running--; if (!WIFEXITED(st) || WEXITSTATUS(st)) bad++; }
        pid_t p = fork();
        if (p == 0) { run((uint32_t)s, per); _exit(fails ? 1 : 0); }
        running++;
    }
    while (running > 0) { int st; wait(&st); running--; if (!WIFEXITED(st) || WEXITSTATUS(st)) bad++; }
    printf("bigbuild: %d seeds x %ld changes = %ld, %d seeds failed\n", nseeds, per, nseeds * per, bad);
    printf(bad ? "FAIL\n" : "PASS\n");
    return bad ? 1 : 0;
}
