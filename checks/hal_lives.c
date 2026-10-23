/*
 * hal_lives.c - the album's life entries (LIFE.md 9; games/lightkeep/album.c life_seen and its hooks in small.c, fish.c, signs.c). In the game itself,
 * on a cleared field with a lake (x -10..10, z 8..30), the walker holds still and each of the NLV lives is set at a block's distance:
 *
 *   table    the last NLV entries of the album are the lives in LV_ order, each with a plain name and a hint that says where, not what to press
 *   near     it stands in front of the walker, within its reach, nothing between: found, once, and counted (SES.finds, one trail event)
 *   away     the same life behind the walker: not found
 *   far      the same life farther than its reach: not found
 *   wall     the same life behind a stone wall: not found
 *   old      a profile saved before the album grew (it ends before album_more) loads with every old find kept, and the new ones none; a find past
 *            bit 96 is kept through a save and a load; the profile fits its flash sector
 *   icons    each life's picture is told from the others (a different set of pixels), and there is a shadow of it
 *
 * usage: build/lives   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static int checks, fails;
uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int sx, sz, gy, tod, day;
static float px, pz, yaw, pitch;

static void hold_player(void)
{
    M.tod = (uint32_t)tod; M.day = (uint32_t)day; P.x = px; P.y = (float)gy; P.z = pz; P.vx = P.vz = P.vy = 0; P.hp = 20; P.food = 20;
    P.yaw = yaw; P.pitch = pitch;
}
static void step(void) { hold_player(); input_t in = {0}; runner_sim(in); }
static void settle(int n) { for (int i = 0; i < n; i++) step(); }
static void sb(int x, int y, int z, int b) { if (get(x, y, z) != b) set_block(x, y, z, b); }
static void dig(void)
{
    for (int dz = -10; dz <= 34; dz++) for (int dx = -13; dx <= 13; dx++) {   /* (what the edit table can hold) */
        int x = sx + dx, z = sz + dz;
        for (int y = gy - 9; y < gy - 1; y++) sb(x, y, z, DIRT);
        sb(x, gy - 1, z, GRASS);
        for (int y = gy; y < gy + 12 && y < WH; y++) sb(x, y, z, AIR);
        if (dx >= -10 && dx <= 10 && dz >= 8 && dz <= 30) for (int k = 1; k <= (dz <= 11 ? 2 : 4); k++) sb(x, gy - k, z, WATER);   /* (a shelf of two on the near shore: fish want shallows) */
    }
}
static int night_t(void) { M.day = (uint32_t)day; return night_start() + night_start() / 5; }
static int dusk_t(void) { M.day = (uint32_t)day; return night_start() - night_start() / 26; }
static int noon_t(void) { M.day = (uint32_t)day; return night_start() * 4 / 10; }
static uint32_t trail_at(void) { trail_flush(); trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }

typedef struct { int lv; const char *name; float reach; int when; } life_t;   /* when: 0 dusk, 1 midday, 2 warm night with rain (worms) */
static const life_t lives[NLV] = {
    {LV_FROG, "frog", 8, 0}, {LV_BAT, "bat", 12, 0}, {LV_MOTH, "moth", 8, 3}, {LV_DRAGONFLY, "dragonfly", 10, 1}, {LV_HERON, "heron", 18, 0},
    {LV_MOUSE, "mouse", 8, 0}, {LV_OTTER, "otter", 16, 0}, {LV_STRIDER, "water strider", 8, 1}, {LV_CRAYFISH, "crayfish", 8, 1},
    {LV_WORM, "worm", 3, 2}, {LV_CRICKET, "cave cricket", 7, 0}, {LV_BLIND, "blind white fish", 8, 1}, {LV_SPIDER, "spider", 4, 1},
    {LV_FISH, "fish", 7, 1}, {LV_TADPOLE, "tadpole", 8, 1},
};
static float tx, ty, tz;                       /* where the life is (its sight line's end) */
static int tix, tiz;

static void zero_album(void) { memset(S.album, 0, sizeof S.album); memset(S.album_more, 0, sizeof S.album_more); }

static void clock_for(int when)
{
    day = SEASON_D + SEASON_D / 2;             /* midsummer */
    tod = when == 1 ? noon_t() : when == 0 ? dusk_t() : night_t();
    climate_hold(when == 2 ? 200 : 0, 0);
}

/* The life is put where tix, tiz are (a block of the field or the lake): returns false if this one cannot be had here. */
static bool put(int lv)
{
    small_clear(); fish_pin(0, 0, 0); webs_prey_force = -1;
    switch (lv) {
    case LV_FROG: small_put_kind(tix, gy, tiz, SK_FROG, LM_GROUND, 0); break;
    case LV_BAT: small_put_kind(tix, gy + 2, tiz, SK_BAT, LM_AIR, 0); break;
    case LV_DRAGONFLY: small_put_kind(tix, gy, tiz, SK_DART, LM_AIR, 0); break;
    case LV_HERON: small_put_kind(tix, gy - 1, tiz, SK_HERON, LM_WATER, 0); break;
    case LV_MOUSE: small_put_kind(tix, gy, tiz, SK_MOUSE, LM_GROUND, 0); break;
    case LV_OTTER: small_put_otter(tix, gy - 1, tiz, 0, 1 | 1 << 2, 0); break;
    case LV_CRICKET: small_put_kind(tix, gy, tiz, SK_CRICKET, LM_GROUND, 0); break;
    case LV_STRIDER: fish_pin(tix, tiz, 2); break;
    case LV_CRAYFISH: fish_pin(tix, tiz, 3); break;
    case LV_BLIND: fish_pin(tix, tiz, 4); break;
    case LV_TADPOLE: fish_pin(tix, tiz, 1); break;
    case LV_MOTH: sb(tix, gy, tiz, TORCH); small_put_moths(tix, gy, tiz, 3); break;
    default: break;                            /* worms, spiders and fish are the field's own (found below) */
    }
    return true;
}

/* A natural one: the field's own worm, web or fish, near the walker's start; sets tx, tz. */
static bool natural(int lv)
{
    sign_see_t o;
    if (lv == LV_WORM) {
        settle(40);                            /* (the wet is read by the sign tick) */
        for (int gz = (sz - 6) / 2; gz < (sz + 6) / 2; gz++) for (int gx = (sx - 12) / 2; gx < (sx + 12) / 2; gx++)
            if (worms_square(gx, gz, &o)) { tx = o.x; ty = o.y; tz = o.z; return true; }
    } else if (lv == LV_SPIDER) {
        webs_prey_force = 255;
        settle(10);                            /* (the place is read from where the walker stands) */
        for (int gz = (sz - 8) / 2; gz < (sz + 6) / 2; gz++) for (int gx = (sx - 12) / 2; gx < (sx + 12) / 2; gx++)
            if (webs_square(gx, gz, &o) && (o.look & WEB_SPIDER)) { tx = o.x; ty = o.y; tz = o.z; return true; }
    } else if (lv == LV_FISH) {
        int x, z, g;
        for (int tries = 0; tries < 80; tries++, settle(8))
            for (int gz = (sz + 10) / 2; gz <= (sz + 11) / 2; gz++) for (int gx = (sx - 10) / 2; gx < (sx + 10) / 2; gx++)
                if (fish_square(gx, gz, -1, &x, &z, &g)) { tx = (float)x + 0.5f; ty = (float)gy - 0.3f; tz = (float)z + 0.5f; return true; }
    }
    return false;
}

static int wx0, wy0, wz0; static bool walled; static uint8_t was[7][7];   /* the wall put last, taken down again to what was there */
static bool trial(const life_t *l, float d, float yawadd, bool wall, bool *had)
{
    if (walled) for (int i = 0; i < 7; i++) for (int j = 0; j < 7; j++) sb(wx0 - 3 + i, wy0 + j, wz0, was[i][j]);
    zero_album();
    clock_for(l->when);
    small_clear(); fish_pin(0, 0, 0);
    bool nat = l->lv == LV_WORM || l->lv == LV_SPIDER || l->lv == LV_FISH;
    if (!nat) {
        bool lake = l->lv == LV_HERON || l->lv == LV_OTTER || l->lv == LV_STRIDER || l->lv == LV_CRAYFISH || l->lv == LV_BLIND || l->lv == LV_DRAGONFLY || l->lv == LV_TADPOLE;
        tix = sx; tiz = sz + (lake ? 20 : 2);
        tx = (float)tix + 0.5f; tz = (float)tiz + 0.5f; ty = (float)gy;
        put(l->lv);
    }
    px = tx; pz = tz - d; yaw = 1.5708f + yawadd; pitch = -0.1f;
    if (nat) {
        px = (float)sx + 0.5f; pz = (float)sz + 0.5f; yaw = -1.5708f;   /* (looking away from the field while it learns its wet and webs) */
        if (!natural(l->lv)) { *had = false; return false; }
        px = tx; pz = tz - d; yaw = 1.5708f + yawadd;
    }
    walled = wall;
    if (wall) {
        wx0 = (int)floorf(tx); wy0 = (int)floorf(ty) - 2; wz0 = (int)floorf(pz) + 1;
        for (int i = 0; i < 7; i++) for (int j = 0; j < 7; j++) { was[i][j] = (uint8_t)get(wx0 - 3 + i, wy0 + j, wz0); sb(wx0 - 3 + i, wy0 + j, wz0, STONE); }
    }
    if (!nat) put(l->lv);
    settle(l->lv == LV_MOTH ? 100 : 40);          /* (a moth waits for its torch to be learned, and the count of moths) */
    *had = true;
    return life_known(l->lv);
}

/* ---------- the icons: each life's picture is its own ---------- */
static uint16_t icon_fb[SCREEN_W * SCREEN_H];
static void icon_pixels(int k, bool found, uint16_t *out)
{
    memset(icon_fb, 0, sizeof icon_fb);
    album_icon(icon_fb, 0, 0, k, found);
    for (int y = 0; y < 16; y++) memcpy(&out[y * 16], &icon_fb[y * SCREEN_W], 32);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    runner_init();
    chosen_seed = 4545;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    if (gy > WH - 16) gy = WH - 16;
    if (gy < 12) gy = 12;
    dig();
    CHECK(nedits < LK_EDIT_CAP - 500, "the field leaves the edit table room (%d of %d)", nedits, LK_EDIT_CAP);
    mobs_clear();
    yaw = 1.5708f; pitch = 0; px = (float)sx + 0.5f; pz = (float)sz + 0.5f;
    step();

    /* ---------- table ---------- */
    CHECK(nalbum <= (ALBUM_WORDS + ALBUM_MORE) * 32, "the album fits its words (%d)", nalbum);
    int first = nalbum - NLV;
    bool ordered = true, named = true, hinted = true;
    for (int i = 0; i < NLV; i++) {
        ordered &= album[first + i].kind == AL_LIFE && album[first + i].id == i;
        const char *n = album_name(first + i), *h = album_hint(first + i);
        named &= n && n[0] && strlen(n) <= 16;
        hinted &= h && h[0] && strlen(h) <= 40 && !strstr(h, "PRESS");
        for (int j = 0; j < i; j++) named &= strcmp(n, album_name(first + j)) != 0;
    }
    CHECK(ordered, "the last %d entries are the lives, in LV_ order", NLV);
    CHECK(named, "each life has its own short name");
    CHECK(hinted, "each hint says where to look, in a line (no button)");
    printf("table: %d entries, the lives from %d, %d bits of %d\n", nalbum, first, nalbum, (ALBUM_WORDS + ALBUM_MORE) * 32);

    /* ---------- the find rules ---------- */
    for (int i = 0; i < NLV; i++) {
        const life_t *l = &lives[i];
        bool had = false;
        float good = l->lv == LV_FISH ? 3.5f : l->reach - 1.5f;   /* (a fish: close enough to see over the bank) */
        uint32_t t0 = trail_at();
        int f0 = SES.finds;
        bool near = trial(l, good, 0, false, &had);
        if (!had) { CHECK(false, "%s: a life to look at was set up", l->name); continue; }
        uint32_t t1 = trail_at();
        int f1 = SES.finds;
        bool away = trial(l, good, 3.1416f, false, &had);
        bool far = trial(l, l->reach + 5, 0, false, &had);
        bool wall = trial(l, good, 0, true, &had);
        bool again = trial(l, good, 0, false, &had);
        CHECK(near, "%s: found at %.1f blocks in front", l->name, good);
        CHECK(!away, "%s: not found with your back to it", l->name);
        CHECK(!far, "%s: not found at %.0f blocks (reach %.0f)", l->name, l->reach + 5, l->reach);
        CHECK(!wall, "%s: not found behind a wall", l->name);
        CHECK(again, "%s: found again in a fresh album", l->name);
        CHECK(f1 > f0 && t1 > t0, "%s: the find is counted and on the trail (%d, %u)", l->name, f1 - f0, t1 - t0);
        printf("%-16s near %d away %d far %d wall %d\n", l->name, near, away, far, wall);
    }

    /* ---------- the profile ---------- */
    {
        zero_album();
        S.album[0] = 0xA5A5A5A5u; S.album[1] = 0x0F0F1234u; S.album[2] = 0x80000001u;   /* old finds (bit 95 is the last old one) */
        S.music = 0; S.hat = 5; S.visits = 77; S.motion = 1;
        struct { uint32_t magic; settings_t s; } f = {0x32545356u, S};
        CHECK(sizeof f <= 3840, "the profile fits its flash sector (%zu of 3840)", sizeof f);
        size_t old = sizeof(uint32_t) + offsetof(settings_t, album_more);    /* an older profile ends here */
        CHECK(svc_save_open(0), "the profile slot opens");
        svc_save_write(&f, old); svc_save_close();
        S.album[0] = S.album[1] = S.album[2] = 0; S.music = 1; S.hat = 0; S.visits = 0; S.motion = 0; S.album_more[0] = 0xFFFFFFFFu;
        settings_load();
        CHECK(S.album[0] == 0xA5A5A5A5u && S.album[1] == 0x0F0F1234u && S.album[2] == 0x80000001u, "an old profile keeps every old find (%08x %08x %08x)", S.album[0], S.album[1], S.album[2]);
        CHECK(S.album_more[0] == 0, "an old profile has none of the new finds");
        CHECK(S.music == 0 && S.hat == 5 && S.visits == 77 && S.motion == 1, "an old profile keeps its settings");
        int n0 = album_count();
        album_find(AL_LIFE, LV_FISH);
        CHECK(album_count() == n0 + 1 && life_known(LV_FISH), "a new find is counted");
        settings_load();
        CHECK(life_known(LV_FISH) && S.album[2] == 0x80000001u, "a new find, past bit 95, survives a save and a load");
    }

    /* ---------- the icons ---------- */
    {
        static uint16_t a[NLV][256], b[NLV][256], sh[256];
        bool told = true, shadow = true, lit = true;
        for (int i = 0; i < NLV; i++) {
            icon_pixels(first + i, true, a[i]); icon_pixels(first + i, false, b[i]);
            int on = 0, off = 0;
            for (int p = 0; p < 256; p++) { on += a[i][p] != 0; off += b[i][p] != 0; }
            lit &= on >= 30; shadow &= off >= 30 && off == on;
            for (int j = 0; j < i; j++) { int diff = 0; for (int p = 0; p < 256; p++) diff += a[i][p] != a[j][p]; told &= diff >= 40; }
            for (int p = 0; p < 256; p++) sh[p] = 0;
        }
        CHECK(lit, "each picture has enough to see (30 pixels)");
        CHECK(shadow, "each unfound picture is the same shape, dark");
        CHECK(told, "each picture differs from every other in 40 pixels or more");
    }

    printf("album: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
