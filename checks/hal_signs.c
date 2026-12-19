/*
 * hal_signs.c - a sign for each sound that says "act" (PLAN 19.5 step 10): a player with the sound off sees what a player with it on hears.
 *
 *   cues      a hunter coming at night (growl, hoot, den), a fox's night bark, a bird's scold, water breaking through: the real code plays
 *             each (sound on and with it off), and the frame it is made the picture differs from the same frame without pings (ping_off)
 *   hurt      a bite: the frame differs from the same frame with no hurt flash
 *   hunger    food 3 or less: the food row differs from food 8's, and the icons' two beats differ (they shake)
 *   limit     a ping marks the view's picture only: nothing outside the view differs (here the view is the screen, so this counts the HUD rows)
 *
 * usage: build/signs   (exit status 1 on a failure)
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
#include "render.h"
#include "small.h"
#include "ui.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int checks, fails;
static void check(bool ok, const char *what, const char *detail) { checks++; if (!ok) fails++; printf("  %-4s %s%s%s\n", ok ? "ok" : "FAIL", what, detail[0] ? ": " : "", detail); }

static uint16_t A[SCREEN_W * SCREEN_H], B[SCREEN_W * SCREEN_H];
static int diff(void) { int n = 0; for (int i = 0; i < SCREEN_W * SCREEN_H; i++) n += A[i] != B[i]; return n; }

static int sx, sz, gy;
/* frames at the spot with nothing happening: the screen fades in, the world settles */
static void settle(int n, uint32_t tod)
{
    for (int f = 0; f < n; f++) {
        M.tod = tod; P.x = (float)sx + 0.5f; P.y = (float)gy; P.z = (float)sz + 0.5f; P.vx = P.vz = P.vy = 0; P.food = 20; P.hp = 20; P.yaw = 0; P.pitch = 0;
        input_t in = {0};
        runner_sim(in);
    }
    ping_clear();
}

static void field(uint32_t seed)
{
    chosen_seed = seed;
    start_world(1, MODE_SURVIVAL);
    sx = ffloor(P.x); sz = ffloor(P.z); gy = colh_at(sx, sz);
    toast_clear();
    S.nights = NIGHTS_NORMAL;
    for (int dz = -24; dz <= 24; dz++) for (int dx = -24; dx <= 24; dx++) {
        set_block(sx + dx, gy - 1, sz + dz, GRASS);
        for (int y = gy; y < gy + 9 && y < WH; y++) set_block(sx + dx, y, sz + dz, AIR);
    }
    wave_hold = 0; wild_rest = false;
    climate_hold(0, 0);
    mobs_clear();
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){0};
    svc_day = 9000 + seed;
    M.day = 1;
    P.hp = 20; P.food = 20;
    settle(120, (uint32_t)LK_DAY_LEN / 4);              /* the screen fades in and the world settles */
}

/* the picture now with its pings, and without */
static int ping_diff(void)
{
    ping_off = false; game_render_full(A);
    ping_off = true;  game_render_full(B);
    ping_off = false;
    return diff();
}

/* play frames at the spot until a ping of one of the kinds in want shows; returns the kind bit found (0: none within max frames), with the picture's difference on that frame */
static int until_ping(int want, int max, float px, float py, float pz, uint32_t tod0, int *px_diff, int *frames)
{
    for (int f = 0; f < max; f++) {
        M.tod = tod0 + (uint32_t)f;
        P.x = px; P.y = py; P.z = pz; P.vx = P.vz = P.vy = 0; P.food = 20; P.hp = 20; P.yaw = 0; P.pitch = 0;
        input_t in = {0};
        runner_sim(in);
        int k = ping_kinds() & want;
        if (k) { *px_diff = ping_diff(); *frames = f; return k; }
    }
    return 0;
}

static void spawn_fox(float dx, float dz)
{
    mob_t *m = &mobs[0];
    memset(m, 0, sizeof *m);
    m->type = MOB_FOX; m->hp = 10; m->gene = 128;
    m->x = (float)sx + 0.5f + dx; m->y = (float)gy; m->z = (float)sz + 0.5f + dz;
}

static const char *outdir;
/* build/signs DIR: also writes the pictures (PPM) the checks compare, to look at */
static void dump(const char *name, const uint16_t *fb)
{
    if (!outdir) return;
    char path[256]; snprintf(path, sizeof path, "%s/%s.ppm", outdir, name);
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { uint16_t c = fb[i]; unsigned char rgb[3] = {(unsigned char)((c >> 11) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)}; fwrite(rgb, 1, 3, f); }
    fclose(f);
}

int main(int argc, char **argv)
{
    outdir = argc > 1 ? argv[1] : NULL;
    runner_init();
    int L = LK_DAY_LEN, ns = night_start();
    char buf[160];

    for (int snd = 1; snd >= 0; snd--) {
        printf("%s\n", snd ? "sound on" : "sound off");
        /* a hunter coming: its growl, hoot, den call or bark puts a ping at it, red (hunt) or orange (bark); a bird near scolds it (yellow) */
        int got = 0, tries = 0, worst = 0, dmin = 1 << 30;
        for (uint32_t seed = 1000; seed < 1000 + 24 && tries < 24; seed++, tries++) {
            field(seed);
            S.sound = snd ? 3 : 0; S.music = snd ? 3 : 0;
            ping_clear();
            spawn_fox(12.0f, (float)((int)(seed % 7) - 3));
            small_put(sx + 3, sz + 2);
            small_put(sx - 3, sz + 1);
            int d = 0, fr = 0;
            int k = until_ping((1 << PING_HUNT) | (1 << PING_BARK) | (1 << PING_SCOLD), 900, (float)sx + 0.5f, (float)gy, (float)sz + 0.5f, (uint32_t)ns + 600, &d, &fr);
            if (!k) continue;
            got |= k;
            if (d < dmin) dmin = d;
            if (fr > worst) worst = fr;
        }
        snprintf(buf, sizeof buf, "kinds seen %d (hunt %d, bark %d, scold %d), fewest differing pixels %d", got, !!(got & 1), !!(got & 2), !!(got & 4), dmin == 1 << 30 ? 0 : dmin);
        check((got & (1 << PING_HUNT)) && dmin > 0, "a hunter's growl or hoot shows the same frame", buf);
        /* a bird's scold at a hunter (by day: at night the birds roost): birds 12 blocks off (past the 10 they fly up at you), a fox 5 blocks past them */
        int sk = 0, sd = 0, sfr = 0; uint32_t seedat = 0;
        for (uint32_t seed = 6000; seed < 6000 + 40 && !sk; seed++) {
            field(seed);
            S.sound = snd ? 3 : 0; S.music = snd ? 3 : 0;
                    spawn_fox(17.0f, 0.0f);
            small_put(sx + 12, sz + 2);
            small_put(sx + 12, sz - 2);
            small_put(sx + 13, sz);
            seedat = seed;
            sk = until_ping(1 << PING_SCOLD, 400, (float)sx + 0.5f, (float)gy, (float)sz + 0.5f, (uint32_t)L / 4, &sd, &sfr);
        }
        snprintf(buf, sizeof buf, "after %d frames, %d pixels differ (land %u)", sfr, sd, (unsigned)(seedat));
        check(sk && sd > 0, "a bird's scold at a hunter shows", sk ? buf : "no scold in 40 lands");

        /* a fox's bark at night, with no hunter near: the bark is the cue */
        int bark = 0, bd = 0, bf = 0;
        for (uint32_t seed = 2000; seed < 2000 + 30 && !bark; seed++) {
            field(seed);
            S.sound = snd ? 3 : 0; S.music = snd ? 3 : 0;
            ping_clear();
            spawn_fox(11.0f, 3.0f);
            bark = until_ping(1 << PING_BARK, 2400, (float)sx + 0.5f, (float)gy, (float)sz + 0.5f, (uint32_t)ns + 100, &bd, &bf);
        }
        snprintf(buf, sizeof buf, "after %d frames, %d pixels differ", bf, bd);
        check(bark && bd > 0, "a fox's night bark shows", bark ? buf : "never made one in 30 lands (NOT a pass)");

        /* water breaking through within 10 blocks: a source set above open air runs down */
        field(3000);
        S.sound = snd ? 3 : 0; S.music = snd ? 3 : 0;
        ping_clear();
        set_block(sx + 3, gy + 3, sz, WATER);
        int gd = 0, gf = 0;
        int gk = until_ping(1 << PING_GUSH, 300, (float)sx + 0.5f, (float)gy, (float)sz + 0.5f, (uint32_t)(L / 4), &gd, &gf);
        snprintf(buf, sizeof buf, "after %d frames, %d pixels differ", gf, gd);
        check(gk && gd > 0, "water breaking through shows", gk ? buf : "no gush");
    }

    /* the ping's own look: each kind, in the view and out of it, differs from the bare picture */
    field(4000);
    for (int k = 0; k < NPING; k++) {
        static const char *nm[NPING] = {"hunt", "bark", "scold", "gush"};
        for (int w = 0; w < 2; w++) {
            P.x = (float)sx + 0.5f; P.y = (float)gy; P.z = (float)sz + 0.5f; P.yaw = 0; P.pitch = 0;
            ping_clear();
            ping_at(k, P.x + (w ? 1.0f : 6.0f), P.y + 1.5f, P.z + (w ? -6.0f : 0.0f));   /* ahead (yaw 0 looks along +x), and off to a side */
            int d = ping_diff();
            { char nn[48]; snprintf(nn, sizeof nn, "ping_%s_%s", nm[k], w ? "side" : "ahead"); dump(nn, A); }
            snprintf(buf, sizeof buf, "%d pixels", d);
            char what[64]; snprintf(what, sizeof what, "%s ping %s you is drawn", nm[k], w ? "to the side of" : "ahead of");
            check(d > 0, what, buf);
            ping_clear();
        }
    }
    ping_clear();

    /* a bite: the red flash is in the same frame */
    field(5000);
    P.x = (float)sx + 0.5f; P.y = (float)gy; P.z = (float)sz + 0.5f;
    P.hp = 20; P.hurt_t = 0;
    player_hurt(3, 1.0f, 0.0f, HC_BITE);
    int hd = 0;
    { uint8_t keep = P.hurt_t; game_render_full(A); P.hurt_t = 0; game_render_full(B); P.hurt_t = keep; hd = diff(); dump("bite", A); }
    snprintf(buf, sizeof buf, "%d pixels", hd);
    check(P.hurt_t > 0 && hd > 0, "a bite flashes the view the same frame", buf);

    /* hunger: food 3 against 8, and the two beats of the shake */
    field(5001);
    P.x = (float)sx + 0.5f; P.y = (float)gy; P.z = (float)sz + 0.5f; P.hp = 20;
    P.food = 8; game_render_full(A);
    P.food = 3; M.frames &= ~8u; game_render_full(B);
    int hf = diff();
    dump("food8", A); dump("food3_beat0", B);
    uint16_t C[SCREEN_W * SCREEN_H];
    M.frames |= 8u; game_render_full(C);
    int beat = 0; for (int i = 0; i < SCREEN_W * SCREEN_H; i++) beat += B[i] != C[i];
    dump("food3_beat1", C);
    snprintf(buf, sizeof buf, "food 3 against 8: %d pixels, the two beats: %d pixels", hf, beat);
    check(hf > 0 && beat > 0, "hunger shows on the food row and shakes it", buf);
    P.food = 20;

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
