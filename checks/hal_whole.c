/*
 * hal_whole.c - test host for milestone 8, one game (HISTORY.md "Milestone 8",
 * "The bands"): the game measured as one whole. Each section prints its numbers
 * and judges them against its band:
 *   mood      one light for every reader of "night"; tension and the cave in the picture
 *   feedback  each act answered by sound and by a picture that moves, not by words alone
 *   creatures the world's texel size, a walk and an idle, a gloom that reads at night
 *   water     its colour inside the palette, a surface
 *   steps     presses for the common tasks, through the real input path
 *   motion    every screen change moves or fades; none is a cut
 * Every frame is also checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/whole [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"
#include "render_int.h"
#include "kit.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H], prevf[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails, spied;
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

static void spy(int wave, float f0, float f1, int pitched) { (void)wave; (void)f0; (void)f1; spied += !(pitched & 2); }   /* the music answers nothing */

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

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    memcpy(prevf, lcd, sizeof lcd);
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { if (getenv("WDBG") && mismatches < 4) { int i = 0; while (lcd[i] == ref[i]) i++; printf("mismatch frame %d at x %d y %d\n", frames, i % SCREEN_W, i / SCREEN_W); } mismatches++; memcpy(lcd, ref, sizeof lcd); }
}
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}

/* ---------- colour arithmetic on RGB565 ---------- */
static int R8(uint16_t c) { return (c >> 11) * 255 / 31; }
static int G8(uint16_t c) { return ((c >> 5) & 63) * 255 / 63; }
static int B8(uint16_t c) { return (c & 31) * 255 / 31; }
static int lum(uint16_t c) { return (R8(c) * 54 + G8(c) * 183 + B8(c) * 18) / 255; }
static int chroma(int r, int g, int b) { int mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b); return mx - mn; }

static void face_mean(int b, int f, int *r, int *g, int *bl)
{
    int sr = 0, sg = 0, sb = 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) { uint16_t c = TEXC(b, f, v, u); sr += R8(c); sg += G8(c); sb += B8(c); }
    *r = sr / 64; *g = sg / 64; *bl = sb / 64;
}

/* pixels that changed from the frame before, in the world (the view and the hand) or in the HUD (hotbar, hearts) */
#define HAND_X 264
static void changed(int *world, int *hud)
{
    *world = *hud = 0;
    for (int y = VY + TOAST_H; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            int i = y * SCREEN_W + x;
            if (lcd[i] == prevf[i]) continue;
            if (y < HUD_TOP || x >= HAND_X) (*world)++; else (*hud)++;
        }
}

static void fill(int x0, int y0, int z0, int x1, int y1, int z1, int b)
{
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++)
            for (int z = z0; z <= z1; z++) set_block(x, y, z, b);
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

/* The world of the rest of the run: its seed was made from the keys pressed so far, so a different key in an earlier step made another world,
 * and some worlds fail the fire, rain and ice checks below by their luck. This is the one it was by chance. */
#define WHOLE_SEED 445091783u

static void back_to_play(void) { for (int k = 0; k < 8 && scr != SC_PLAY; k++) { tap(scr == SC_CAMERA ? BTN_START : BTN_B); idle(6); } }   /* (B flies down in the camera) */

/* ---------- feedback: what answers an act, over the frames after it ---------- */
typedef struct { const char *name; int sound, world, hud, words; } chan_t;
static chan_t acts[16];
static int nacts;

/* frames 1.. of an observation: motion is change that goes on after the act's first frame */
static void observe(chan_t *c, int n, uint16_t held)
{
    for (int i = 0; i < n; i++) {
        step(held);
        int w, h;
        changed(&w, &h);
        if (i >= 1 && w >= 20) c->world++;
        if (i >= 1 && h >= 4) c->hud++;
        char a[48], b[48];
        if (toast_peek(0, a, b)) c->words = 1;
    }
}

static chan_t *act(const char *name) { chan_t *c = &acts[nacts++]; memset(c, 0, sizeof *c); c->name = name; spied = 0; toast_clear(); return c; }
static void act_end(chan_t *c) { c->sound = spied; }

/* ---------- steps: presses from where a task starts to where it is done ---------- */
static int presses;
static void press(uint16_t b) { presses++; tap(b); idle(6); }

/* The fewest presses from the pause menu to the option that opens screen s (lists wrap: down or up). */
static int pause_path(int s, uint16_t *dirn)
{
    for (int k = 0; k < 12; k++)
        for (int d = 0; d < 2; d++) {
            uint16_t b = d ? BTN_UP : BTN_DOWN;
            back_to_play();
            tap(BTN_START); idle(6);
            for (int j = 0; j < k; j++) { tap(b); idle(1); }
            tap(BTN_A); idle(6);
            if (scr == SC_BYE) {                                /* saved and on the goodbye card, where any key quits: back in */
                if (s == SC_BYE) { int slot = cur_slot; quit_to_title(); chosen_seed = WHOLE_SEED; start_world(slot, MODE_SURVIVAL); S.nights = NIGHTS_NONE; idle(10); toast_clear(); if (dirn) *dirn = b; return k; }
                int slot = cur_slot;
                quit_to_title(); chosen_seed = WHOLE_SEED; start_world(slot, MODE_SURVIVAL); S.nights = NIGHTS_NONE; idle(10); toast_clear();
                continue;
            }
            if (scr == s) { back_to_play(); if (dirn) *dirn = b; return k; }
        }
    back_to_play();
    return -1;
}

/* ---------- motion: the largest one-frame change as a share of a screen change's whole ---------- */
#define NSEQ 48                                                  /* long enough for the title-to-world glide to settle */
static uint16_t seq[NSEQ][SCREEN_W * SCREEN_H];
static int cut_share(uint16_t btn, int *moving)
{
    memcpy(seq[0], lcd, sizeof lcd);
    for (int i = 1; i < NSEQ; i++) { step(i == 1 ? btn : 0); memcpy(seq[i], lcd, sizeof lcd); }
    long long d[NSEQ], f[NSEQ], mx = 0, fsum = 0, fmx = 0;
    for (int i = 0; i < NSEQ; i++) {                            /* d: how far (colour distance) from where the change settles; f: from the frame before */
        d[i] = f[i] = 0;
        for (int p = 0; p < SCREEN_W * SCREEN_H; p++) {
            uint16_t u = seq[i][p], v = seq[NSEQ - 1][p], w = seq[i ? i - 1 : 0][p];
            d[i] += abs(R8(u) - R8(v)) + abs(G8(u) - G8(v)) + abs(B8(u) - B8(v));
            f[i] += abs(R8(u) - R8(w)) + abs(G8(u) - G8(w)) + abs(B8(u) - B8(w));
        }
        fsum += f[i];
        if (f[i] > fmx) fmx = f[i];
    }
    *moving = 0;
    if (!d[0] && !fsum) return 0;
    int mv1 = 0, mv2 = 0;
    for (int i = 1; i < NSEQ; i++) {
        long long drop = d[i - 1] - d[i];
        if (drop > mx) mx = drop;
        mv1 += d[0] && drop * 20 >= d[0];                       /* frames carrying >= 5% of the way */
        mv2 += f[i] * 20 >= fsum;                               /* or of the path (a glide that comes back home) */
    }
    int s1 = d[0] ? (int)(mx * 100 / d[0]) : 100, s2 = fsum ? (int)(fmx * 100 / fsum) : 100;
    *moving = s1 <= s2 ? mv1 : mv2;                             /* a hard cut is large both ways */
    return s1 <= s2 ? s1 : s2;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    audio_spy = spy;
    idle(3);

    /* ================= mood ================= */
    printf("--- mood\n");
    {
        /* every frame of a day: when do the readers of the light disagree about night? */
        int n3 = 0, n45 = 0, ndark = 0;
        uint32_t keep = M.tod;
        for (uint32_t t = 0; t < LK_DAY_LEN; t++) {
            M.tod = t; update_sky();
            n3 += mood.night != (sky_S <= 3);                   /* every reader takes mood.night; the moon is up at light 3 */
            n45 += sky_S == 4 || sky_S == 5;                    /* birds: day; the sun that burns glooms and brings boars: not yet */
            ndark += sky_S <= 2;
        }
        M.tod = keep; update_sky();
        printf("seconds a day the readers of night disagree: %.1f (light 3); light 4-5: %.1f; full night %.1f\n",
               n3 / (double)TARGET_FPS, n45 / (double)TARGET_FPS, ndark / (double)TARGET_FPS);
        CHECK(n3 == 0, "the readers of night disagree with the moon %.1f s a day", n3 / (double)TARGET_FPS);
    }
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    int bx = (int)M.sx, bz = (int)M.sz, by = 50;
    {
        /* tension at night, in the open: does the picture follow it? (the music does above 6,000) */
        M.tod = (uint32_t)(night_start() + LK_DAY_LEN / 12);
        stand((float)bx + 0.5f, (float)by + 4, (float)bz + 0.5f);
        P.flying = true; P.pitch = 0; P.yaw = 0;
        idle(4);
        int t0lo, t0mid, t0hi; uint16_t clo, cmid, chi;
        render_fog_info(&t0lo, &clo);
        director_set(3000); idle(40);
        render_fog_info(&t0mid, &cmid);
        director_set(10000); idle(40);
        render_fog_info(&t0hi, &chi);
        printf("fog start at tension ~0 / ~3,000 / %d: %d / %d / %d\n", director_tension(), t0lo, t0mid, t0hi);
        CHECK(t0hi < t0lo, "tension high: the fog comes nearer (start %d vs %d)", t0hi, t0lo);
        CHECK(t0mid == t0lo, "tension under 6,000: the picture as calm (%d vs %d)", t0mid, t0lo);
        P.flying = false;
    }
    {
        /* a dark tunnel at noon: what colour does its far end fade to? */
        M.tod = (uint32_t)(night_start() / 2);
        fill(bx - 8, by - 2, bz - 8, bx + 8, by + 10, bz + 48, STONE);    /* a tunnel in a hill, out of the daylight's reach */
        fill(bx, by + 1, bz, bx, by + 2, bz + 38, AIR);
        stand((float)bx + 0.5f, (float)by + 1, (float)bz + 0.5f);
        P.pitch = 0; P.yaw = PI_F / 2;
        idle(20);                                                           /* the mood eases in over half a second */
        int t0; uint16_t c;
        render_fog_info(&t0, &c);
        int far = lum(lcd[(VY + LK_VIEW_H / 2 - 6) * SCREEN_W + SCREEN_W / 2]);
        shot("01-tunnel-noon");
        printf("a dark tunnel at noon: fog colour luminance %d, the far end %d\n", lum(c), far);
        CHECK(lum(c) <= 40, "in a cave the fog is the dark, not the day's sky (luminance %d)", lum(c));
        printf("the tunnel's echo: space %d (0 open, 1 room, 2 cave), its fog's dark %d of 16\n", mood.space, mood.cave);
        CHECK(mood.space == 2 && mood.cave == 16, "the cave's echo and its fog together (space %d, dark %d)", mood.space, mood.cave);
        fill(bx - 8, by - 2, bz - 8, bx + 8, by + 10, bz + 48, AIR);
        idle(20);
        CHECK(mood.space == 0 && mood.cave == 0, "out under the sky: no echo, no dark (space %d, dark %d)", mood.space, mood.cave);
    }

    /* ================= feedback ================= */
    printf("--- feedback (frames of motion after the act's first, of 8; sound: voices started)\n");
    {
        M.tod = (uint32_t)(night_start() / 2);
        fill(bx - 4, by - 1, bz - 4, bx + 4, by - 1, bz + 4, STONE);          /* a stone room, open to the sky */
        fill(bx - 4, by, bz - 4, bx + 4, by + 6, bz - 4, STONE);
        fill(bx - 4, by, bz + 4, bx + 4, by + 6, bz + 4, STONE);
        fill(bx - 4, by, bz - 4, bx - 4, by + 6, bz + 4, STONE);
        fill(bx + 4, by, bz - 4, bx + 4, by + 6, bz + 4, STONE);
        fill(bx - 3, by, bz - 3, bx + 3, by + 6, bz + 3, AIR);
        mobs_clear();
        stand((float)bx + 0.5f, (float)by, (float)bz + 0.5f);
        memset(P.inv, 0, sizeof P.inv);
        P.inv[0] = (slot_t){I_PICK2, 1, 0};
        P.inv[1] = (slot_t){STONE, 32, 0};
        P.inv[2] = (slot_t){I_BREAD, 4, 0};
        P.inv[9] = (slot_t){LOG, 4, 0};
        P.sel = 0;
        aim_at((float)bx + 0.5f, (float)by + 1.5f, (float)bz + 4.0f);
        idle(30); toast_clear(); idle(10);
        shot("10-room");

        chan_t *c = act("nothing");                                         /* the control: nothing happens */
        observe(c, 8, 0); act_end(c);

        c = act("dig");
        observe(c, 8, BTN_R); act_end(c);

        c = act("break+pickup");                                            /* hold until the block goes, then watch */
        int wx = bx, wy = by + 1, wz = bz + 4, k = 0;
        while (get(wx, wy, wz) != AIR && k++ < 200) { spied = 0; step(BTN_R); }
        observe(c, 8, 0); act_end(c);

        P.sel = 1;
        aim_at((float)bx + 0.5f, (float)by - 0.5f, (float)bz + 2.5f);        /* the floor, two ahead */
        idle(4);
        c = act("place");
        step(BTN_L); observe(c, 8, 0); act_end(c);

        aim_at((float)bx + 0.5f, (float)by + 1.5f, (float)bz + 4.0f);
        P.sel = 2; P.food = 8; idle(4);
        c = act("eat");
        observe(c, 40, BTN_L); act_end(c);

        P.sel = 0; idle(4);
        c = act("hurt");
        player_hurt(2, 0, 0, HC_OTHER); observe(c, 8, 0); act_end(c);

        P.y = (float)by + 2.5f; P.vy = 0; P.fall_top = P.y;               /* a short drop: no damage */
        c = act("land");
        for (k = 0; k < 60 && !P.on_ground; k++) step(0);       /* (the fall is silent: what sounds is the landing's frame) */
        observe(c, 8, 0); act_end(c);

        c = act("goal");
        goal(G_FURNACE); observe(c, 8, 0); act_end(c);

        tap(BTN_SELECT); idle(8);
        c = act("craft");                                                   /* the inventory: planks from a log */
        step(BTN_A); observe(c, 8, 0); act_end(c);
        back_to_play();

        fill(bx - 3, by, bz - 3, bx + 3, by + 6, bz + 3, AIR);
        mobs[0] = (mob_t){0};                                               /* a bunny two ahead: its first treat */
        mobs[0].type = MOB_BUNNY; mobs[0].hp = 10;
        mobs[0].x = (float)bx + 0.5f; mobs[0].y = (float)by; mobs[0].z = (float)bz + 2.5f;
        P.inv[3] = (slot_t){I_SEEDS, 4, 0}; P.sel = 3;
        aim_at(mobs[0].x, (float)by + 0.4f, mobs[0].z); idle(2); toast_clear();
        c = act("tame");
        step(BTN_L); observe(c, 8, 0); act_end(c);
        CHECK(mobs[0].fed == 1, "the bunny took the treat (fed %d)", mobs[0].fed);
        mobs_clear(); P.sel = 0;

        wonder_t lw; bool have_w = false;                                   /* the nearest old light, lit by hand */
        for (int r = 0; r <= 6 && !have_w; r++)
            for (int cz = wonder_cell(bz) - r; cz <= wonder_cell(bz) + r && !have_w; cz++)
                for (int cx = wonder_cell(bx) - r; cx <= wonder_cell(bx) + r && !have_w; cx++)
                    if ((abs(cx - wonder_cell(bx)) == r || abs(cz - wonder_cell(bz)) == r) && wonder_in_cell(cx, cz, &lw) && !wonder_lit(&lw)) have_w = true;
        CHECK(have_w, "an old light near the start");
        if (have_w) {
            set_block(bx + 2, by, bz - 2, BEACON);                          /* home: somewhere to travel to */
            stand((float)lw.x + 0.5f, (float)lw.y, (float)lw.z - 1.5f);
            fill(lw.x, lw.y, lw.z - 2, lw.x, lw.y + 1, lw.z - 1, AIR);
            fill(lw.x, lw.y - 1, lw.z - 2, lw.x, lw.y - 1, lw.z - 1, STONE);
            aim_at((float)lw.x + 0.5f, (float)lw.y + 0.5f, (float)lw.z + 0.5f);
            idle(20); toast_clear();
            c = act("light");
            step(BTN_L); observe(c, 8, 0); act_end(c);
            CHECK(get(lw.x, lw.y, lw.z) == LIT, "the light is lit");
            back_to_play();
            aim_at((float)lw.x + 0.5f, (float)lw.y + 0.5f, (float)lw.z + 0.5f);
            idle(2);
            tap(BTN_L); idle(8);                                            /* use the lit light: where to go */
            CHECK(scr == SC_TRAVEL, "a lit light offers travel (screen %d)", scr);
            c = act("travel");
            step(BTN_A); observe(c, 8, 0); act_end(c);
            for (k = 0; k < 120 && travel_fade(); k++) step(0);
            back_to_play();
        }

        printf("%-14s %6s %6s %6s %6s\n", "act", "sound", "world", "hud", "words");
        for (int i = 0; i < nacts; i++)
            printf("%-14s %6d %6d %6d %6d\n", acts[i].name, acts[i].sound, acts[i].world, acts[i].hud, acts[i].words);
        CHECK(acts[0].sound == 0 && acts[0].world == 0 && acts[0].hud == 0, "the control is quiet and still");
        int ok = 0;
        for (int i = 1; i < nacts; i++) {
            if (!strcmp(acts[i].name, "goal")) {             /* KEEPER: the lists are muted, a goal is kept but not announced */
                CHECK(acts[i].sound == 0 && acts[i].words == 0 && (M.goals >> G_FURNACE & 1), "goal: kept, quiet (sound %d, words %d)",
                      acts[i].sound, acts[i].words);
                continue;
            }
            bool moves = acts[i].world >= 2 || acts[i].hud >= 2;
            CHECK(acts[i].sound > 0 && moves, "%s: answered by sound (%d) and a picture that moves (world %d, hud %d)",
                  acts[i].name, acts[i].sound, acts[i].world, acts[i].hud);
            ok += acts[i].sound > 0 && moves;
        }
        printf("acts answered by sound and motion: %d of %d\n", ok, nacts - 2);
    }

    /* ================= creatures ================= */
    printf("--- creatures\n");
    {
        static const char *nm[NMOB] = {"player", "-", "boar", "bunny", "owl", "fox"};
        for (int t = 0; t < NMOB; t++) {
            if (t == 1) continue;                                           /* (1 was the Gloom) */
            int tw, th, fr; float bw, bh;
            render_creature_info(t, &tw, &th, &bw, &bh, &fr);
            float dx = tw / bw, dy = th / bh;
            printf("%-7s %2dx%-2d texels over %.2fx%.2f blocks: %.1f x %.1f texels a block, %d frame%s\n",
                   nm[t], tw, th, bw, bh, dx, dy, fr, fr == 1 ? "" : "s");
            if (t == 0) continue;                                           /* the player is seen only in photos */
            if (kind_drawn(t))                                              /* a wild one is as long as its mass (kinds.c): its 12 texels at most stretch over it */
                CHECK(dx >= 4 && dx <= 20 && fabsf(dx - dy) < 0.5f, "%s near the world's 8 texels a block, square (%.1f x %.1f)", nm[t], dx, dy);
            else CHECK(fabsf(dx - 8) <= 1 && fabsf(dy - 8) <= 1, "%s at the world's 8 texels a block (%.1f x %.1f)", nm[t], dx, dy);
            CHECK(fr >= 4, "%s has a walk (2 frames) and an idle, a blink (%d frames)", nm[t], fr);
            uint8_t lt[3], sh[3];
            render_creature_tones(t, lt, sh);
            float lbr = (lt[2] + 1.0f) / (lt[0] + 1.0f), sbr = (sh[2] + 1.0f) / (sh[0] + 1.0f);
            int lv = (lt[0] * 54 + lt[1] * 183 + lt[2] * 18) / 255, sv = (sh[0] * 54 + sh[1] * 183 + sh[2] * 18) / 255;
            printf("        its shadow: B/R %.2f (in the light %.2f), value %d (%d)\n", sbr, lbr, sv, lv);
            CHECK(sbr > lbr && sv < lv, "%s: its shadow cooler (B/R %.2f vs %.2f) and darker (%d vs %d)", nm[t], sbr, lbr, sv, lv);
        }
        /* a hunter at midnight under the open sky, 5 blocks ahead: how much of it can be seen? */
        fill(bx - 4, by, bz - 4, bx + 4, by + 6, bz + 4, AIR);
        M.tod = (uint32_t)(night_start() + (LK_DAY_LEN - night_start()) / 2);
        stand((float)bx + 0.5f, (float)by, (float)bz + 0.5f);
        P.pitch = 0; P.yaw = PI_F / 2;
        mobs_clear();
        idle(4);
        static uint16_t without[SCREEN_W * SCREEN_H];
        step(0);
        int noise = 0;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) noise += lcd[i] != prevf[i];
        mobs_clear(); step(0);
        memcpy(without, lcd, sizeof lcd);
        mobs[0] = (mob_t){0};
        mobs[0].type = MOB_FOX; mobs[0].hp = 10; mobs[0].gene = 200;   /* wolf-sized */
        mobs[0].x = (float)bx + 0.5f; mobs[0].y = (float)by; mobs[0].z = (float)bz + 5.5f;
        P.pitch = 0; P.yaw = PI_F / 2;
        step(0);
        int seen = 0, diff = 0;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
            if (lcd[i] != without[i]) { diff++; seen += lum(lcd[i]) >= 8; }
        shot("20-hunter-midnight");
        printf("(a frame to the next without it: %d pixels change)\n", noise);
        printf("a hunter at midnight, 5 blocks: %d pixels drawn, %d of them seen (luminance >= 8)\n", diff, seen);
        CHECK(seen >= 40, "a hunter at night reads as a body (%d pixels seen)", seen);
        mobs_clear();
        /* the four by day, side by side three blocks ahead (a picture to look at, not a check) */
        M.tod = LK_DAY_LEN / 2 + LK_DAY_LEN / 8;
        static const int line[4] = {MOB_FOX, MOB_BOAR, MOB_BUNNY, MOB_OWL};
        P.pitch = -0.15f; idle(1);
        for (int k = 0; k < 4; k++) {
            mobs[k] = (mob_t){0};
            mobs[k].type = (uint8_t)line[k]; mobs[k].hp = 10;
            mobs[k].x = (float)bx - 1.7f + 1.2f * (float)k; mobs[k].y = (float)by; mobs[k].z = (float)bz + 3.5f;
        }
        static uint16_t keep[SCREEN_W * SCREEN_H];
        memcpy(keep, lcd, sizeof lcd);
        game_render_full(lcd);                                             /* now, before they wander */
        shot("21-creatures-day");
        memcpy(lcd, keep, sizeof lcd);
        mobs_clear();
    }

    /* ================= water ================= */
    printf("--- water\n");
    {
        int wr, wg, wb, gr, gg, gb;
        face_mean(WATER, 1, &wr, &wg, &wb);
        face_mean(GRASS, 1, &gr, &gg, &gb);
        int lo = 255, hi = 0;
        static const int mats[] = {GRASS, DIRT, STONE, SAND, PLANKS, LEAVES, LOG};
        for (size_t i = 0; i < sizeof mats / sizeof mats[0]; i++) {
            int r, g, b; face_mean(mats[i], mats[i] == LOG ? 0 : 1, &r, &g, &b);
            int l = (r * 54 + g * 183 + b * 18) / 255;
            if (l < lo) lo = l; if (l > hi) hi = l;
        }
        int wl = (wr * 54 + wg * 183 + wb * 18) / 255;
        printf("water (%d %d %d): chroma %d (grass %d), value %d (the land's %d-%d)\n", wr, wg, wb, chroma(wr, wg, wb), chroma(gr, gg, gb), wl, lo, hi);
        CHECK(chroma(wr, wg, wb) <= chroma(gr, gg, gb), "water no more saturated than grass (%d vs %d)", chroma(wr, wg, wb), chroma(gr, gg, gb));
        CHECK(wl >= lo && wl <= hi, "water's value inside the land's (%d in %d-%d)", wl, lo, hi);
        /* its surface from above, at noon: a 4 x 4 block pool */
        M.tod = (uint32_t)(night_start() / 2);
        fill(bx - 3, by - 2, bz - 3, bx + 3, by - 1, bz + 3, STONE);
        fill(bx - 2, by - 1, bz - 2, bx + 1, by - 1, bz + 1, WATER);
        stand((float)bx + 0.5f, (float)by, (float)bz + 3.5f);
        aim_at((float)bx, (float)by - 1, (float)bz);
        idle(6);
        shot("30-pool-noon");
        int vals[256] = {0}, nv = 0;
        for (int y = VY + LK_VIEW_H / 2 - 12; y < VY + LK_VIEW_H / 2 + 12; y++)
            for (int x = SCREEN_W / 2 - 16; x < SCREEN_W / 2 + 16; x++) { int l = lum(lcd[y * SCREEN_W + x]); if (!vals[l]++) nv++; }
        printf("the pool's surface: %d values in the middle 32 x 24 pixels\n", nv);
        CHECK(nv >= 3, "the water has a surface, not one flat colour (%d values)", nv);
    }

    /* ================= steps ================= */
    printf("--- steps (presses)\n");
    {
        back_to_play();
        int to_cam = pause_path(SC_CAMERA, NULL);
        presses = 0;
        press(BTN_UP);
        int cam = scr == SC_CAMERA ? presses : 1 + to_cam + 1;
        printf("camera from play: %d (%s; through the pause menu %d)\n", cam, scr == SC_CAMERA ? "D-pad up" : "the menu", 1 + to_cam + 1);
        CHECK(cam <= 1, "the camera in one press from play (%d)", cam);
        if (scr == SC_CAMERA) {                                             /* a summer photo, looked at in winter */
            int took = season_now();
            idle(10); tap(BTN_R); for (int w_ = 0; w_ < 3000 && photo_rec_busy(); w_++) step(0);   /* the shutter, then the store */
            back_to_play();
            uint32_t keep_day = M.day;
            for (int d = 0; d < YEAR_D && season_now() == took; d += SEASON_D / 2) M.day = keep_day + (uint32_t)d;   /* game days on */
            int later = season_now();                                       /* (a shell photo pins its own day while open: today's is read before) */
            photos_open_newest(); photos_settle(); idle(6);                                  /* (the way there is not what is counted here) */
            int t0, m0, tp, mp, tn, mn;
            audio_init(); step(0); audio_key(&t0, &m0);                     /* between pieces: the key the game asks for */
            audio_init(); music_tick(false, photo_season()); audio_key(&tp, &mp);
            audio_init(); music_tick(false, later); audio_key(&tn, &mn);
            printf("a photo of season %d on screen in season %d: the music's mode %d (the photo's %d, today's %d)\n",
                   photo_season(), later, m0, mp, mn);
            CHECK(photo_season() == took && took != later, "the photo shows another season (%d, now %d)", photo_season(), later);
            CHECK(m0 == mp && mp != mn, "with a photo on screen the music is in its season (mode %d, the photo's %d, today's %d)", m0, mp, mn);
            M.day = keep_day;
            back_to_play();
        }
        back_to_play();
        int kind, gx, gz;
        if (guide_on(&kind, &gx, &gz)) guide_off();
        stand((float)bx + 40.5f, (float)by + 4, (float)bz + 0.5f);       /* away from the start */
        P.flying = true; idle(4);
        presses = 0;
        press(BTN_DOWN);
        bool arrow = guide_on(&kind, &gx, &gz);
        printf("guided to the next thing from play: %d (%s, kind %d)\n", presses, arrow ? "an arrow" : "no arrow", arrow ? kind : -1);
        CHECK(presses <= 2 && arrow, "the next thing's guide in two presses (%d)", presses);
        press(BTN_DOWN);
        CHECK(!guide_on(&kind, &gx, &gz), "D-pad down again: no arrow");
        P.flying = false;
        back_to_play();
        uint16_t qd;
        int to_quit = pause_path(SC_BYE, &qd);
        presses = 0;
        press(BTN_START);
        for (int j = 0; j < to_quit; j++) press(qd);
        press(BTN_A);
        printf("saved from play: %d presses (START, %d, A); the goodbye card's OK to the title\n", presses, to_quit);
        CHECK(presses <= 3 && scr == SC_BYE, "saved in three presses (%d)", presses);
        press(BTN_A);
        idle(40);
        printf("after save and quit: %s (screen %d)\n", in_world ? "still in the world" : "out of the world", scr);
        press(BTN_A);                                          /* SEE YOU SOON: its OK */
        presses = 0;
        for (int k = 0; k < 6 && !(in_world && scr == SC_PLAY); k++) press(BTN_A);
        printf("continue from the title: %d\n", presses);
        CHECK(presses <= 1 && in_world, "the last world in one press from the title (%d)", presses);

        memset(P.inv, 0, sizeof P.inv);                                     /* a recipe made before, made again */
        P.inv[9] = (slot_t){LOG, 8, 0}; P.inv[10] = (slot_t){PLANKS, 16, 0};
        idle(4);
        tap(BTN_SELECT); idle(8);
        int made = 0, tot0[NITEM], tot1[NITEM];
        for (int r = 0; r < 6 && !made; r++) {
            tap(BTN_RIGHT); idle(1);
            memset(tot0, 0, sizeof tot0); for (int i = 0; i < INV_N; i++) tot0[P.inv[i].id] += P.inv[i].n;
            tap(BTN_A); idle(2);
            memset(tot1, 0, sizeof tot1); for (int i = 0; i < INV_N; i++) tot1[P.inv[i].id] += P.inv[i].n;
            for (int id = 1; id < NITEM; id++) if (tot1[id] > tot0[id]) made = id;
        }
        back_to_play();
        presses = 0;
        memset(tot0, 0, sizeof tot0); for (int i = 0; i < INV_N; i++) tot0[P.inv[i].id] += P.inv[i].n;
        press(BTN_SELECT); press(BTN_A);
        memset(tot1, 0, sizeof tot1); for (int i = 0; i < INV_N; i++) tot1[P.inv[i].id] += P.inv[i].n;
        printf("a recipe made before (item %d), made again: %d presses (the inventory, A)\n", made, presses);
        CHECK(made && made != PLANKS && tot1[made] > tot0[made] && presses <= 3, "a known recipe in three presses (%d, made %d)", presses, tot1[made] - tot0[made]);
        back_to_play();
    }

    /* a face's texels: a grown block's whole 16x16 tile (render_int.h), another block's 8x8 face */
#define NTX(b, f) (grown[b][f] ? 256 : 64)
#define TX(b, f, i) (grown[b][f] ? (&tex[grown_tile(b, grown[b][f])][0][0][0])[i] : tex[(b) - 1][f][(i) >> 3][(i) & 7])
    /* ================= the land's look ================= */
    printf("--- the land's look\n");
    {
        /* each look's palette against the block's own: the means of a face's texels (green texels for grass and leaves) */
        int m[LOOK_ROWS][4][4] = {{{0}}};                      /* row, variant: r, g, b, lum */
        for (int row = 0; row < LOOK_ROWS; row++) {
            int b = 0;
            while (look_row[b] != row + 1) b++;
            int f = row == 0 || row == 2 || row == 8 ? 1 : 0;  /* grass, dirt, water: the top; leaves, wood: a side */
            for (int v = 0; v < 4; v++) {
                int sr = 0, sg = 0, sb = 0, n = 0;
                for (int i = 0; i < NTX(b, f); i++) {
                    int o = TX(b, f, i);
                    uint16_t c0 = tex_pal[look_po[row][0] + o], c = tex_pal[look_po[row][v] + o];
                    if (row < 2 && (G8(c0) < R8(c0) + 12 || G8(c0) < B8(c0) + 12)) continue;
                    sr += R8(c); sg += G8(c); sb += B8(c); n++;
                }
                if (n) { m[row][v][0] = sr / n; m[row][v][1] = sg / n; m[row][v][2] = sb / n; m[row][v][3] = (sr * 54 + sg * 183 + sb * 18) / 255 / n; }
            }
        }
        printf("pool: %d of %d; grass %d, leaves %d, dirt %d, log %d colours\n", tex_end, TEX_PAL, tex_n[GRASS - 1], tex_n[LEAVES - 1], tex_n[DIRT - 1], tex_n[LOG - 1]);
        for (int row = 0; row < 2; row++)
            printf("%s: as made %d,%d,%d  dry %d,%d,%d  cold %d,%d,%d  wet %d,%d,%d\n", row ? "leaves" : "grass", m[row][0][0], m[row][0][1], m[row][0][2],
                   m[row][1][0], m[row][1][1], m[row][1][2], m[row][2][0], m[row][2][1], m[row][2][2], m[row][3][0], m[row][3][1], m[row][3][2]);
        printf("dirt %d, ash %d; bark %d, bleached %d (chroma %d of %d), charred %d (lum)\n", m[2][0][3], m[2][1][3], m[3][0][3], m[3][1][3],
               chroma(m[3][1][0], m[3][1][1], m[3][1][2]), chroma(m[3][0][0], m[3][0][1], m[3][0][2]), m[3][2][3]);
        {   /* autumn by the climate: a wet land's leaves blaze (red-green gap widest), a dry land's dull, the cold's conifers stay green */
            render_season(AUTUMN);
            int gap[4] = {0}, gr[4] = {0}, b = 0;
            while (look_row[b] != 2) b++;
            for (int v = 0; v < 4; v++) {
                int n = 0;
                for (int i = 0; i < NTX(b, 0); i++) {
                    int o = TX(b, 0, i);
                    uint16_t c0 = tex_pal[look_po[1][0] + o], c = tex_pal[look_po[1][v] + o];
                    if (R8(c0) < G8(c0) + 20) continue;
                    gap[v] += R8(c) - B8(c); gr[v] += G8(c) - R8(c); n++;
                }
                if (n) { gap[v] /= n; gr[v] /= n; }
            }
            printf("autumn leaves (red minus blue; green minus red): as made %d,%d  dry %d,%d  cold %d,%d  wet %d,%d\n", gap[0], gr[0], gap[1], gr[1], gap[2], gr[2], gap[3], gr[3]);
            CHECK(gap[3] > gap[0] && gap[1] < gap[0], "autumn: wet land's leaves blaze more than as made, dry land's dull");
            CHECK(gr[2] > 0, "autumn: the cold's conifers stay green (green over red)");
            render_season(SUMMER);
        }
        for (int row = 0; row < 2; row++) {
            int (*v)[4] = m[row];
            CHECK(v[1][0] * v[0][1] >= v[0][0] * v[1][1] * 3 / 2, "%s: dry land's is golden (red to green half again the made one's)", row ? "leaves" : "grass");
            CHECK(v[2][3] * 10 <= v[0][3] * 8 && v[2][2] * v[0][1] > v[0][2] * v[2][1], "%s: the cold's is darker and bluer", row ? "leaves" : "grass");
            CHECK(chroma(v[3][0], v[3][1], v[3][2]) > chroma(v[0][0], v[0][1], v[0][2]) && v[3][0] < v[0][0], "%s: wet land's is a deeper green", row ? "leaves" : "grass");
        }
        for (int row = 6; row < 8; row++) {
            int (*v)[4] = m[row];
            printf("%s: as made %d,%d,%d  dry %d,%d,%d  cold %d,%d,%d  wet %d,%d,%d\n", row == 6 ? "stone" : "cobble", v[0][0], v[0][1], v[0][2],
                   v[1][0], v[1][1], v[1][2], v[2][0], v[2][1], v[2][2], v[3][0], v[3][1], v[3][2]);
            CHECK(v[3][1] > v[3][0] + 6 && v[3][1] > v[0][1] - v[0][0] + v[3][0], "%s: wet land's is mossed (greener than as made)", row == 6 ? "stone" : "cobble");
            CHECK(v[1][0] > v[1][2] + 12 && v[1][0] - v[1][2] > v[0][0] - v[0][2], "%s: dry land's is warm (tan)", row == 6 ? "stone" : "cobble");
            CHECK(v[2][2] > v[2][0] && v[2][2] - v[2][0] > v[0][2] - v[0][0], "%s: the cold's is blue-grey", row == 6 ? "stone" : "cobble");
        }
        {   /* water by the climate: turquoise on dry land, a dark deep blue in the cold, green-brown on wet land */
            int (*v)[4] = m[8];
            printf("water: as made %d,%d,%d  dry %d,%d,%d  cold %d,%d,%d  wet %d,%d,%d\n", v[0][0], v[0][1], v[0][2],
                   v[1][0], v[1][1], v[1][2], v[2][0], v[2][1], v[2][2], v[3][0], v[3][1], v[3][2]);
            CHECK(v[1][1] * 10 >= v[1][2] * 7 && v[1][1] * v[0][2] > v[0][1] * v[1][2] * 3 / 2, "water: dry land's is turquoise (green near its blue)");
            CHECK(v[2][3] * 10 <= v[0][3] * 9 && v[2][2] > v[2][1] * 2, "water: the cold's is a darker deep blue");
            CHECK(v[3][1] > v[3][2] && v[3][0] * 2 > v[3][2], "water: wet land's is green-brown");
        }
        {   /* winter's snow by the climate: a grass top's snow-white texels, as made, dry, cold */
            render_season(WINTER);
            int sn[4] = {0};
            for (int v = 0; v < 4; v++)
                for (int i = 0; i < NTX(GRASS, 1); i++) {
                    uint16_t c = tex_pal[look_po[0][v] + TX(GRASS, 1, i)];
                    sn[v] += R8(c) > 190 && G8(c) > 190 && B8(c) >= R8(c);
                }
            render_season(season_now());
            printf("winter grass tops, snow texels of 256: as made %d, dry %d, cold %d, wet %d\n", sn[0], sn[1], sn[2], sn[3]);
            CHECK(sn[1] == 0 && sn[2] > sn[0] && sn[3] == sn[0], "winter: no snow on dry land, more in the cold");
        }
        CHECK(m[2][1][3] * 10 <= m[2][0][3] * 6, "a fire's bare ground is dark ash grey-brown (lum under 60%% of the soil's)");
        for (int row = 3; row < 6; row++)
            CHECK(m[row][1][3] > m[row][0][3] && chroma(m[row][1][0], m[row][1][1], m[row][1][2]) * 2 <= chroma(m[row][0][0], m[row][0][1], m[row][0][2])
                  && m[row][2][3] * 10 <= m[row][0][3] * 4, "dead wood is bleached silver, burnt wood charred (row %d)", row);
        /* the window is made with the looks: every column's as its climate's (or dead wood's, a fire's) */
        int same = 0, cols = 0, kinds[4] = {0};
        for (int z = (int)P.z - 20; z < (int)P.z + 20; z++)
            for (int x = (int)P.x - 20; x < (int)P.x + 20; x++, cols++) {
                { int w = col_look(x, z) & 3, c = climate_look(x, z, coast_at(x, z) >= SEA); same += w == c || (!c && (w == LOOK_LUSH || w == LOOK_COLD)); }   /* (or a neutral land's shore or ridge: gen_column) */   /* (water's: no grain) */
                kinds[col_look(x, z) & 3]++;
            }
        printf("window: %d of %d columns' looks as their climate's; made %d, dry %d, cold %d, wet %d\n", same, cols, kinds[0], kinds[1], kinds[2], kinds[3]);
        CHECK(same == cols, "the window's columns carry their climate's look");
        /* a picture of each look: the nearest place on z = start of each kind (and a fire's) */
        for (int want = 1; want < 4 && dir; want++)
            for (int x = bx; x < bx + 4000; x += 8) {
                int hz = height_at(x, bz);
                if (hz <= SEA + 1 || climate_look(x, bz, 1) != want || desert_at(x, bz)) continue;
                stand((float)x + 0.5f, (float)hz + 1, (float)bz + 0.5f);
                P.yaw = 0.6f; P.pitch = -0.25f; idle(3);
                char nm[16]; snprintf(nm, sizeof nm, "look%d", want); shot(nm);
                break;
            }
        stand((float)bx + 0.5f, (float)by, (float)bz + 0.5f);
        /* rain soaks the open ground: it wets in seconds, darkens what is under the sky, dries in about a minute; snow does not */
        P.pitch = -0.6f;
        climate_hold(0, 0); idle(TARGET_FPS * 70);
        int dry0 = climate_ground_wet();
        climate_hold(255, 1); idle(TARGET_FPS * 10);
        int snowy = climate_ground_wet();
        climate_hold(255, 0); idle(TARGET_FPS * 10);
        int soaked = climate_ground_wet();
        { float pp = P.pitch; P.pitch = 0.05f; idle(3); shot("rain"); P.pitch = pp; }
        long lum[2] = {0};
        for (int w = 0; w < 2; w++) {
            render_wet(w ? soaked : 0); game_render_full(ref);
            for (int i = SCREEN_W * SCREEN_H / 2; i < SCREEN_W * SCREEN_H * 3 / 4; i++) lum[w] += R8(ref[i]) * 54 + G8(ref[i]) * 183 + B8(ref[i]) * 18;
        }
        shot("wet");
        climate_hold(0, 0); idle(TARGET_FPS * 75);
        int dried = climate_ground_wet();
        climate_hold(-1, -1);
        printf("ground wet: dry %d, after 10 s of snow %d, of rain %d, a minute and a quarter later %d; the view's ground %ld%% as bright soaked\n",
               dry0, snowy, soaked, dried, lum[1] * 100 / (lum[0] ? lum[0] : 1));
        CHECK(dry0 == 0 && snowy == 0 && soaked > 224 && dried == 0, "rain soaks the ground in 10 s and it dries in a minute; snow does not");
        CHECK(lum[1] * 100 <= lum[0] * 85 && lum[1] * 100 >= lum[0] * 65, "soaked ground is darker, as wet soil (65-85%% as bright)");
        /* rain falls only from a cloud you see: under rain the sky is grey cloud, under none the sky's own colour; a cloud's
           shadow darkens the sunlit ground below it */
        {
            int cut = M.tod; M.tod = LK_DAY_LEN * 2 / 5;                        /* (by day: shadows need the sun) */
            float kx = P.x, ky = P.y, kz = P.z;
            for (int x = bx; x < bx + 4000; x += 8) if (height_at(x, bz) > SEA + 1) { stand((float)x + 0.5f, (float)height_at(x, bz) + 1, (float)bz + 0.5f); break; }   /* (on land, not under the sea) */
            long sky[2] = {0}, gnd[2] = {0}; int cl[2];
            for (int w = 0; w < 2; w++) {
                climate_hold(w ? 255 : 0, 0); idle(3); render_wet(0); cl[w] = cloud_at(ffloor(P.x), ffloor(P.z));
                P.pitch = 0.5f; idle(2); game_render_full(ref);
                for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++) sky[w] += chroma(R8(ref[i]), G8(ref[i]), B8(ref[i]));
                if (w) shot("overcast");
                P.pitch = -0.6f; idle(2); render_wet(0); game_render_full(ref);
                for (int i = SCREEN_W * SCREEN_H / 2; i < SCREEN_W * SCREEN_H * 3 / 4; i++) gnd[w] += R8(ref[i]) * 54 + G8(ref[i]) * 183 + B8(ref[i]) * 18;
            }
            climate_hold(-1, -1); M.tod = cut; stand(kx, ky, kz); idle(2);
            printf("clouds: overhead %d clear, %d raining; the sky's colour %ld%% under rain; the ground %ld%% as bright in the cloud's shadow\n",
                   cl[0], cl[1], sky[1] * 100 / (sky[0] ? sky[0] : 1), gnd[1] * 100 / (gnd[0] ? gnd[0] : 1));
            CHECK(cl[0] == 0 && cl[1] >= CL_RAIN, "rain has its cloud over it, a clear sky none (%d, %d)", cl[0], cl[1]);
            CHECK(sky[1] * 2 <= sky[0], "under rain the sky is grey cloud (colour half or less of the clear sky's)");
            CHECK(gnd[1] * 100 <= gnd[0] * 85 && gnd[1] * 100 >= gnd[0] * 60, "a cloud's shadow on sunlit ground (60-85%% as bright)");
        }
        idle(2);
        /* a row that came is made over frames: while it is, nothing within reach of the view (LK_MAX_DIST + 1) differs
           from the made land; walking, every frame */
        int diff = 0, walked = 0;
        P.yaw = 0.0f; P.pitch = 0.0f;
        for (int f = 0; f < 90; f++) {
            int ox0 = ox, oz0 = oz;
            P.x += 0.35f; P.z += 0.2f; P.y = (float)height_at(ffloor(P.x), ffloor(P.z)) + 1;   /* (a brisk diagonal walk) */
            step(0);
            walked += ox != ox0 || oz != oz0;
            uint32_t hsh[2];
            for (int pass = 0; pass < 2; pass++) {
                if (pass) world_stream_flush();
                uint32_t hh = 2166136261u;
                int px = ffloor(P.x), pz = ffloor(P.z);
                for (int z = pz - LK_MAX_DIST - 1; z <= pz + LK_MAX_DIST + 1; z++)
                    for (int x = px - LK_MAX_DIST - 1; x <= px + LK_MAX_DIST + 1; x++)
                        for (int y = 0; y < WH; y++) hh = (hh ^ get(x, y, z)) * 16777619u;
                hsh[pass] = hh;
            }
            diff += hsh[0] != hsh[1];
        }
        {   /* a fire's smoke column from afar: stand 100 blocks west of a fire near the start, facing it */
            int sx0 = (int)P.x, sz0 = (int)P.z, fd = -1, fx0 = 0, fz0 = 0, d0 = M.day;
            for (int d = 1; d <= 4 * YEAR_D && fd < 0; d++) {
                M.day = (uint16_t)d;
                for (int q = 0; q < 25 && fd < 0; q++) {
                    int x = ((sx0 >> 6) + q % 5 - 2) * 64 + 32, z = ((sz0 >> 6) + q / 5 - 2) * 64 + 32;
                    if (fire_since(x, z) == 0) { fd = d; fx0 = x; fz0 = z; }
                }
            }
            long px[3] = {0}, mag[3] = {0}; int np[3] = {0}, mid = 0;
            for (int k = 0; k < 3 && fd > 0; k++) {
                M.day = (uint16_t)(fd + (k == 2 ? 3 : k));
                stand((float)fx0 - 100.0f + 0.5f, (float)height_at(fx0 - 100, fz0) + 1, (float)fz0 + 0.5f);
                P.yaw = 0.0f; P.pitch = 0.4f;                     /* above the trees between */
                idle(60);
                const plume_t *pp; np[k] = climate_plumes(&pp);
                memcpy(prevf, lcd, sizeof lcd);
                climate_plumes_clear(); game_render_full(ref);
                long cx = 0;
                for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
                    if (prevf[i] != ref[i]) { px[k]++; cx += i % SCREEN_W; mag[k] += abs(R8(prevf[i]) - R8(ref[i])) + abs(G8(prevf[i]) - G8(ref[i])) + abs(B8(prevf[i]) - B8(ref[i])); }
                if (k == 0) { mid = px[0] ? (int)(cx / px[0]) : 0; memcpy(lcd, prevf, sizeof lcd); shot("plume"); }
                idle(2);
            }
            M.day = (uint16_t)d0; stand((float)sx0 + 0.5f, (float)height_at(sx0, sz0) + 1, (float)sz0 + 0.5f);
            printf("plume: a fire on day %d, from 100 blocks: %ld sky pixels (mean change %ld) about x %d; the day after %ld (%ld); 3 days on %ld (plumes listed %d, %d, %d)\n",
                   fd, px[0], px[0] ? mag[0] / px[0] : 0, mid, px[1], px[1] ? mag[1] / px[1] : 0, px[2], np[0], np[1], np[2]);
            CHECK(fd > 0 && px[0] >= 400 && mid > SCREEN_W / 4 && mid < SCREEN_W * 3 / 4, "a fire's smoke column shows over the sky from 100 blocks, where the fire is");
            CHECK(px[1] > 0 && mag[1] * 2 < mag[0], "the day after: thinner (under half the total change: soft sides leave few pixels strong enough to differ)");
            CHECK(px[2] == 0 && np[2] == 0, "3 days on: none");
        }
        {   /* a river from its bank: the nearest bed to the start, seen from 10 blocks off across it */
            int sx0 = (int)P.x, sz0 = (int)P.z, bx = 0, bz = 0, found = 0;
            for (int r = 8; r < 400 && !found; r += 2)
                for (int a = 0; a < 64 && !found; a++) {
                    int x = sx0 + (int)(r * fcos(a * 0.0982f)), z = sz0 + (int)(r * fsin(a * 0.0982f));
                    if (river_bed(x, z) && climate_zone(x, z) != Z_DESERT && !cold_at(x, z)) { bx = x; bz = z; found = 1; }
                }
            float yaw = 0.0f; int best = -1;
            for (int a = 0; a < 16; a++) {             /* stand where the bank is dry land, facing the bed */
                float t = a * 0.3927f; int x = bx - (int)(10 * fcos(t)), z = bz - (int)(10 * fsin(t));
                if (height_at(x, z) > SEA && height_at(x, z) > best) { best = height_at(x, z); yaw = t; }
            }
            int wx = bx - (int)(10 * fcos(yaw)), wz = bz - (int)(10 * fsin(yaw));
            stand((float)wx + 0.5f, (float)height_at(wx, wz) + 1, (float)wz + 0.5f);
            P.yaw = yaw; P.pitch = -0.25f;
            idle(60); shot("river");
            int water = 0;
            for (int i = 0; i < SCREEN_W * SCREEN_H; i++) water += B8(lcd[i]) > R8(lcd[i]) + 40 && B8(lcd[i]) > G8(lcd[i]) && i / SCREEN_W > SCREEN_H / 2;
            printf("river: a bed %d blocks from the start, seen from its bank: %d%% of the lower half water-blue\n", found ? (int)sqrtf((float)((bx - sx0) * (bx - sx0) + (bz - sz0) * (bz - sz0))) : -1, water * 200 / (SCREEN_W * SCREEN_H));
            CHECK(found && water * 200 >= SCREEN_W * SCREEN_H * 10, "a river near the start shows as water from its bank (10%%+ of the lower half)");
            stand((float)sx0 + 0.5f, (float)height_at(sx0, sz0) + 1, (float)sz0 + 0.5f);
        }
        {   /* ice underfoot: walk 1.5 s along a strip high over the land, let go, how far on (Minecraft: ice keeps 89% a tick, ~1.8 blocks; ground ~0.3) */
            float slid[2];
            int sx0 = (int)P.x, sz0 = (int)P.z, sy = BUILD_TOP - 6;
            for (int k = 0; k < 2; k++) {
                fill(sx0 - 2, sy, sz0 - 2, sx0 + 40, sy, sz0 + 2, k ? STONE : ICE);
                stand((float)sx0 + 0.5f, (float)sy + 1, (float)sz0 + 0.5f);
                P.yaw = 0.0f; P.pitch = 0.0f;
                input_t in = {0};
                in.ly = 127;
                for (int f = 0; f < 45; f++) { runner_step(in); frames++; }
                float x0 = P.x;
                in.ly = 0;
                for (int f = 0; f < 90; f++) { runner_step(in); frames++; }
                slid[k] = fabsf(P.x - x0);
                fill(sx0 - 2, sy, sz0 - 2, sx0 + 40, sy, sz0 + 2, AIR);
            }
            game_render_full(lcd);
            printf("ice: let go at a walk, on for %.2f blocks (stone %.2f)\n", slid[0], slid[1]);
            CHECK(slid[0] >= 1.2f && slid[0] <= 2.6f && slid[1] < 0.5f, "ice slides on 1.2-2.6 blocks when let go at a walk (Minecraft's ~1.8), stone under 0.5");
            stand((float)sx0 + 0.5f, (float)height_at(sx0, sz0) + 1, (float)sz0 + 0.5f);
        }
        printf("streaming: %d rows came walking, %d frames with a column in reach not yet made\n", walked, diff);
        CHECK(walked >= 3 && diff == 0, "a row made over frames is never within the view's reach");
    }

    /* ================= motion ================= */
    printf("--- motion (the largest one-frame change, %% of the change; frames moving)\n");
    {
        back_to_play();
        idle(10);
        struct { const char *name; uint16_t b; } tr[] = {{"open pause", BTN_START}, {"push goals", BTN_A}, {"tab", BTN_R}, {"pop", BTN_B}, {"close", BTN_B}};
        uint16_t gd;
        int to_goals = pause_path(SC_GOALS, &gd);
        idle(10);
        for (size_t i = 0; i < sizeof tr / sizeof tr[0]; i++) {
            if (i == 1) for (int j = 0; j < to_goals; j++) { tap(gd); idle(1); }
            int mv, sh = cut_share(tr[i].b, &mv);
            printf("%-12s %3d%%  %d frames\n", tr[i].name, sh, mv);
            CHECK(sh <= 50 && mv >= 3, "%s: moves or fades over 3+ frames (largest frame %d%%, %d frames)", tr[i].name, sh, mv);
        }
        uint16_t qd;
        int to_quit = pause_path(SC_BYE, &qd);
        tap(BTN_START); idle(6);
        for (int j = 0; j < to_quit; j++) { tap(qd); idle(1); }
        tap(BTN_A); idle(6); tap(BTN_A); idle(30);
        printf("title: %s, screen %d\n", in_world ? "no, in the world" : "yes", scr);
        tap(BTN_A); idle(8);                                       /* PLAY: the worlds */
        int mv, sh = cut_share(BTN_A, &mv);                       /* a world: the title to the world */
        printf("%-12s %3d%%  %d frames\n", "into world", sh, mv);
        CHECK(sh <= 50 && mv >= 3, "the title to the world: moves or fades over 3+ frames (largest frame %d%%, %d frames)", sh, mv);
    }
    {
        chosen_seed = 4242; start_world(1, MODE_SURVIVAL); S.nights = NIGHTS_NONE; toast_clear();   /* (last: it rebuilds the world) */
        int zx = (int)M.sx, zz = (int)M.sz, zy = 50;
        M.tod = (uint32_t)(night_start() / 2);
        /* a zone's edge in the sea: dry water to the west, lush to the east. The colour must fade, not step: the
           biggest jump between neighbouring pixels along the rows may be no more than the one-zone pool's own texture. */
        int worst[2] = {0, 0};
        for (int pass = 0; pass < 2; pass++) {
            fill(zx - 9, zy - 2, zz - 9, zx + 9, zy - 1, zz + 2, STONE);
            fill(zx - 8, zy - 1, zz - 8, zx + 8, zy - 1, zz + 1, WATER);
            for (int z = zz - 9; z <= zz + 2; z++)
                for (int x = zx - 9; x <= zx + 9; x++) {
                    int c = col_of(x, z), lk = pass ? (x < zx ? LOOK_DRY : LOOK_LUSH) : LOOK_LUSH, sh = (c & 1) << 2;
                    clook[c >> 1] = (uint8_t)((clook[c >> 1] & ~(15 << sh)) | lk << sh);
                }
            stand((float)zx + 0.5f, (float)zy, (float)zz + 3.5f);
            aim_at((float)zx + 0.5f, (float)zy - 1, (float)zz - 4);
            idle(6);
            if (pass) shot("31-zone-edge-in-the-sea");
            int prev[3] = {-1, 0, 0};                    /* a band of rows averaged (the texture's noise goes), then the step between neighbouring columns */
            for (int x = SCREEN_W / 2 - 50; x < SCREEN_W / 2 + 50; x++) {
                int m[3] = {0, 0, 0};
                for (int y = VY + LK_VIEW_H / 2 + 6; y < VY + LK_VIEW_H / 2 + 30; y++) {
                    uint16_t a = lcd[y * SCREEN_W + x];
                    m[0] += (a >> 11) * 8; m[1] += ((a >> 5) & 63) * 4; m[2] += (a & 31) * 8;
                }
                if (prev[0] >= 0) {
                    int d = abs(m[0] - prev[0]) + abs(m[1] - prev[1]) + abs(m[2] - prev[2]);
                    if (d > worst[pass]) worst[pass] = d;
                }
                memcpy(prev, m, sizeof m);
            }
        }
        printf("the zone's edge in the sea: biggest step between pixels %d (one zone: %d)\n", worst[1], worst[0]);
        CHECK(worst[1] <= worst[0] + 24 * 3, "water's zone edge steps %d between pixels (one zone's own texture: %d)", worst[1], worst[0]);
    }

    {
        /* a little cave mood in the open (beside a tree or a hill: a few of 16): the far sky and the far end of the world stay the day's, not the cave's black (render.c, a ray that leaves the loaded window) */
        M.tod = (uint32_t)(night_start() / 2);
        stand((float)bx + 0.5f, (float)by + 14, (float)bz + 0.5f);
        P.flying = true; P.pitch = 0;
        long dark = 0, frames_n = 0;
        for (int k = 0; k < 8; k++) {
            P.yaw = k * PI_F / 4;
            for (int f = 0; f < 3; f++) {
                idle(1); mood.cave = 3;                 /* (mood_tick steps it one toward 0 before the next frame draws) */
                idle(1);
                for (int y = VY; y < VY + LK_VIEW_H; y++)
                    for (int x = 0; x < SCREEN_W; x++) dark += lcd[y * SCREEN_W + x] == RGB565(14, 16, 24);
                frames_n++;
            }
        }
        printf("a few of 16 in the open: %ld cave-dark pixels in %ld frames (mood %d)\n", dark, frames_n, mood.cave);
        CHECK(dark == 0, "in the open, a small cave mood leaves no black at the world's far edge (%ld pixels)", dark);
        P.flying = false;
    }

    printf("whole: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
