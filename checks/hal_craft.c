/*
 * hal_craft.c - test host for milestone 6, the craft pass (BLOCKGAME.md "The
 * bands"): the textures' faces are shaded cooler, not greyer; the materials
 * read in greyscale; the grain is in clusters; the sky is a gradient with a sun
 * by day and the dusk's horizon is warm; night is moonlit blue, not black.
 * Every frame is also checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: ./craft [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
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
#include "../games/mc/mc.h"
#include "../games/mc/kit.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;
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

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        int n = 0, fx = -1, fy = -1;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) if (ref[i] != lcd[i]) { if (fx < 0) { fx = i % SCREEN_W; fy = i / SCREEN_W; } n++; }
        printf("mismatch frame %d scr %d: %d px, first at %d,%d (%04x vs %04x)\n", frames, scr, n, fx, fy, ref[fy * SCREEN_W + fx], lcd[fy * SCREEN_W + fx]);
        mismatches++; memcpy(lcd, ref, sizeof lcd);
    }
}
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }
static void walk(void)                                     /* a frame with the left stick forward */
{
    input_t in = {0};
    in.ly = 127;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}
static void hover(int n) { for (int i = 0; i < n; i++) { P.flying = true; P.vy = 0; idle(1); } P.flying = false; }

/* ---------- colour arithmetic on RGB565 ---------- */
static int R8(uint16_t c) { return (c >> 11) * 255 / 31; }
static int G8(uint16_t c) { return ((c >> 5) & 63) * 255 / 63; }
static int B8(uint16_t c) { return (c & 31) * 255 / 31; }
static int lum(uint16_t c) { return (R8(c) * 54 + G8(c) * 183 + B8(c) * 18) / 255; }   /* 0..255, Rec. 709 weights */

static void face_mean(int b, int f, int *r, int *g, int *bl)
{
    int sr = 0, sg = 0, sb = 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) { uint16_t c = TEX(b)[f][v][u]; sr += R8(c); sg += G8(c); sb += B8(c); }
    *r = sr / 64; *g = sg / 64; *bl = sb / 64;
}
static int face_lum(int b, int f) { int r, g, bl; face_mean(b, f, &r, &g, &bl); return (r * 54 + g * 183 + bl * 18) / 255; }

/* texels whose luminance is more than 24 from all four neighbours' (wrapping): lone specks */
static int lone_texels(int b, int f)
{
    int n = 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            int l = lum(TEX(b)[f][v][u]), lone = 1;
            int nb[4] = {lum(TEX(b)[f][v][(u + 1) & 7]), lum(TEX(b)[f][v][(u + 7) & 7]), lum(TEX(b)[f][(v + 1) & 7][u]), lum(TEX(b)[f][(v + 7) & 7][u])};
            for (int k = 0; k < 4; k++) if (abs(nb[k] - l) <= 24) lone = 0;
            n += lone;
        }
    return n;
}

static int sky_marks(int x0, int x1, int y0, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) n += lcd[y * SCREEN_W + x] != render_sky_at(y);
    return n;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);

    /* ---------- the title: the name in block letters (a lit top, a face, a shaded side) ---------- */
    shot("00-title");
    {
        uint16_t t[3];
        int n[3] = {0, 0, 0};
        kit_logo_tones(t);
        for (int y = 8; y < 48; y++)
            for (int x = 0; x < SCREEN_W; x++)
                for (int k = 0; k < 3; k++) n[k] += lcd[y * SCREEN_W + x] == t[k];
        CHECK(n[0] >= 60 && n[1] >= 300 && n[2] >= 200, "the logo's three tones on the title (%d %d %d)", n[0], n[1], n[2]);
        CHECK(lum(t[0]) > lum(t[1]) && lum(t[1]) > lum(t[2]) + 60, "lit top, face, shaded side (%d %d %d)", lum(t[0]), lum(t[1]), lum(t[2]));
    }

    /* ---------- the textures: made once at init, the same in every world ---------- */
    static const int cubes[] = {DIRT, STONE, COBBLE, PLANKS, SAND, GRAVEL, STONEBRICK, BRICKS, SANDSTONE, BEDROCK};
    for (size_t i = 0; i < sizeof cubes / sizeof cubes[0]; i++) {
        int b = cubes[i], r0, g0, b0, r1, g1, b1;
        face_mean(b, 0, &r0, &g0, &b0);                    /* x side */
        face_mean(b, 1, &r1, &g1, &b1);                    /* top */
        CHECK(b0 * r1 > b1 * r0, "block %d: the side is cooler than the top (side B/R %d/%d, top %d/%d)", b, b0, r0, b1, r1);
        int lb = face_lum(b, 2);
        CHECK(lb < face_lum(b, 0) && lb < face_lum(b, 1) && lb < face_lum(b, 3), "block %d: the bottom is the darkest face", b);
    }
    /* value: the materials seen side by side differ in luminance (they read in greyscale) */
    struct { int b, f; const char *name; } mats[] = {{GRASS, 1, "grass"}, {DIRT, 1, "dirt"}, {STONE, 1, "stone"}, {SAND, 1, "sand"},
                                                   {PLANKS, 1, "planks"}, {LEAVES, 1, "leaves"}, {WATER, 1, "water"}, {LOG, 0, "log"}};
    int nm = (int)(sizeof mats / sizeof mats[0]);
    printf("value:");
    for (int i = 0; i < nm; i++) printf(" %s %d", mats[i].name, face_lum(mats[i].b, mats[i].f));
    printf("\n");
    for (int i = 0; i < nm; i++)
        for (int j = i + 1; j < nm; j++) {
            int a = face_lum(mats[i].b, mats[i].f), c = face_lum(mats[j].b, mats[j].f);
            CHECK(abs(a - c) >= 12, "%s (%d) and %s (%d) differ in value", mats[i].name, a, mats[j].name, c);
        }
    /* clusters: no speckle of lone texels */
    static const int grainy[] = {STONE, DIRT, PLANKS, SAND};
    for (size_t i = 0; i < sizeof grainy / sizeof grainy[0]; i++) {
        int n = lone_texels(grainy[i], 1);
        CHECK(n <= 7, "block %d: %d lone texels of 64 (<= 12%%)", grainy[i], n);
    }

    /* ---------- the sky: a gradient, the sun, the dusk, the night ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    toast_clear();
    M.tod = MC_DAY_LEN / 4;
    stand(M.sx, 56, M.sz);
    P.pitch = 0; P.yaw = -PI_F / 2;                         /* level, looking -z: the sun is behind */
    hover(3); toast_clear(); idle(2);
    shot("01-day-sky");
    int zen = lum(render_sky_at(VY + 2)), hor = lum(render_sky_at(VY + MC_VIEW_H / 2 - 2));
    CHECK(zen < hor - 20, "by day the zenith (%d) is deeper than the horizon (%d)", zen, hor);
    uint16_t h = render_sky_at(VY + MC_VIEW_H / 2 - 2);
    CHECK(B8(h) > R8(h), "the day's horizon is blue (%d %d %d)", R8(h), G8(h), B8(h));
    /* noon: the sun 56 degrees up toward +z */
    M.tod = (uint32_t)(night_start() / 2);
    P.pitch = 0.95f; P.yaw = PI_F / 2;
    hover(3); toast_clear(); idle(2);
    shot("02-noon-sun");
    int mid = sky_marks(VX + MC_VIEW_W / 2 - 40, VX + MC_VIEW_W / 2 + 40, VY + TOAST_H + 8, VY + MC_VIEW_H / 2 - 8);
    int all = sky_marks(VX, VX + MC_VIEW_W, VY + TOAST_H + 8, VY + MC_VIEW_H / 2 - 8);
    CHECK(sky_on && mid >= 20 && mid <= 400, "the sun at noon, straight ahead looking +z and up (%d marks)", mid);
    CHECK(all - mid <= 4, "and nothing else in the day sky (%d marks elsewhere)", all - mid);
    uint16_t sun = 0;
    for (int y = VY + TOAST_H + 8; y < VY + MC_VIEW_H / 2 - 8 && !sun; y++)
        for (int x = VX + MC_VIEW_W / 2 - 40; x < VX + MC_VIEW_W / 2 + 40; x++)
            if (lcd[y * SCREEN_W + x] != render_sky_at(y)) { sun = lcd[y * SCREEN_W + x]; break; }
    CHECK(lum(sun) > lum(render_sky_at(VY + 40)) + 30, "the sun is bright against the sky (%d vs %d)", lum(sun), lum(render_sky_at(VY + 40)));
    /* dusk: the horizon warm under a cooler sky */
    M.tod = (uint32_t)(night_start() + MC_DAY_LEN / 25 / 2);
    P.pitch = 0;
    hover(3); toast_clear(); idle(2);
    shot("03-dusk");
    h = render_sky_at(VY + MC_VIEW_H / 2 - 2);
    uint16_t z = render_sky_at(VY + 2);
    CHECK(R8(h) > B8(h) + 40, "the dusk horizon is orange (%d %d %d)", R8(h), G8(h), B8(h));
    CHECK(R8(z) - B8(z) < R8(h) - B8(h), "and the zenith cooler than it (%d %d %d)", R8(z), G8(z), B8(z));
    /* night: a deep blue zenith over a lighter horizon */
    M.tod = (uint32_t)(night_start() + (MC_DAY_LEN - night_start() + MC_DAY_LEN / 25) / 2);
    hover(3); toast_clear(); idle(2);
    shot("04-night-sky");
    zen = lum(render_sky_at(VY + 2)); hor = lum(render_sky_at(VY + MC_VIEW_H / 2 - 2));
    CHECK(zen < hor, "at night the zenith (%d) is darker than the horizon (%d)", zen, hor);
    z = render_sky_at(VY + 2);
    CHECK(B8(z) > R8(z) && B8(z) > G8(z), "the night sky is blue (%d %d %d)", R8(z), G8(z), B8(z));

    /* ---------- night is moonlit: grass under the open sky at midnight is blue, not black ---------- */
    int gx = ffloor(M.sx), gz = ffloor(M.sz), gy = colh_at(gx, gz);
    set_block(gx, gy - 1, gz, GRASS);
    for (int y = gy; y < gy + 4; y++) set_block(gx, y, gz, AIR);
    CHECK(get(gx, gy - 1, gz) == GRASS, "grass under the player");
    stand((float)gx + 0.5f, (float)gy, (float)gz + 0.5f);
    P.pitch = -1.4f;                                       /* straight down */
    hover(1); idle(3);
    shot("05-night-grass");
    uint16_t gp = lcd[(VY + MC_VIEW_H / 2 + 12) * SCREEN_W + VX + MC_VIEW_W / 2 + 12];
    CHECK(B8(gp) > R8(gp) && lum(gp) >= 8 && lum(gp) <= 70, "grass at midnight is blue and seen (%d %d %d)", R8(gp), G8(gp), B8(gp));
    M.tod = MC_DAY_LEN / 4;
    hover(1); idle(3);
    uint16_t gd = lcd[(VY + MC_VIEW_H / 2 + 12) * SCREEN_W + VX + MC_VIEW_W / 2 + 12];
    CHECK(G8(gd) > R8(gd) && G8(gd) > B8(gd) && lum(gd) > lum(gp) * 2, "and green by day (%d %d %d)", R8(gd), G8(gd), B8(gd));

    /* ---------- the hand: the held item or the empty hand, bottom right; it swings; CALM holds it ---------- */
    M.tod = MC_DAY_LEN / 4;
    stand((float)gx + 0.5f, (float)gy, (float)gz + 0.5f);
    P.pitch = 0; P.yaw = 0;
    for (int i = 0; i < 9; i++) P.inv[i].n = 0;
    P.sel = 0; P.swing_t = 0;
    hover(1); idle(3);
    shot("06-hand");
    const uint16_t skin = RGB565(235, 190, 150);
    int hx0 = SCREEN_W, skin_n = 0;
    for (int y = VY + MC_VIEW_H - 48; y < VY + MC_VIEW_H; y++)
        for (int x = VX + MC_VIEW_W - 48; x < VX + MC_VIEW_W; x++)
            if (lcd[y * SCREEN_W + x] == skin) { skin_n++; if (x < hx0) hx0 = x; }
    CHECK(skin_n >= 60, "the empty hand shows bottom right (%d skin pixels)", skin_n);
    P.swing_t = 6; idle(1);                                /* mid-swing: down and in */
    shot("07-hand-swing");
    int hx1 = SCREEN_W, skin_n1 = 0;
    for (int y = VY + MC_VIEW_H - 48; y < VY + MC_VIEW_H; y++)
        for (int x = VX + MC_VIEW_W - 48; x < VX + MC_VIEW_W; x++)
            if (lcd[y * SCREEN_W + x] == skin) { skin_n1++; if (x < hx1) hx1 = x; }
    CHECK(hx1 < hx0 - 4, "the swing brings the hand in (%d -> %d)", hx0, hx1);
    idle(8);
    P.inv[0].id = LOG; P.inv[0].n = 3; P.sel = 0;
    idle(2);
    shot("08-hand-log");
    int bark = 0, skin2 = 0;
    for (int y = VY + MC_VIEW_H - 48; y < VY + MC_VIEW_H; y++)
        for (int x = VX + MC_VIEW_W - 48; x < VX + MC_VIEW_W; x++) {
            uint16_t c = lcd[y * SCREEN_W + x];
            if (c == skin) skin2++;
            for (int v = 0; v < 8 && c; v++) for (int u = 0; u < 8; u++) if (TEX(LOG)[0][v][u] == c) { bark++; c = 0; break; }
        }
    CHECK(bark >= 400 && skin2 < 10, "a held log shows instead of the hand (%d bark pixels, %d skin)", bark, skin2);
    /* the step: the hand sways with it, and VIEW MOTION: CALM holds it */
    uint32_t sig0 = hand_sig();
    int moved = 0;
    for (int i = 0; i < 16; i++) { walk(); moved += hand_sig() != sig0; sig0 = hand_sig(); }
    CHECK(moved >= 4, "walking, the hand sways (%d changes in 16 frames)", moved);
    S.motion = 1;
    idle(2);
    sig0 = hand_sig(); moved = 0;
    for (int i = 0; i < 16; i++) { walk(); moved += hand_sig() != sig0; sig0 = hand_sig(); }
    CHECK(moved == 0, "VIEW MOTION: CALM holds the hand still (%d changes)", moved);
    CHECK(P.bob_y > -0.01f, "and the eye level (bob %.3f)", P.bob_y);
    S.motion = 0;
    /* the camera: no hand in a picture */
    menu_open(SC_CAMERA, 0);
    idle(3);
    int skin3 = 0;
    for (int y = VY + MC_VIEW_H - 48; y < VY + MC_VIEW_H; y++)
        for (int x = VX + MC_VIEW_W - 48; x < VX + MC_VIEW_W; x++) skin3 += lcd[y * SCREEN_W + x] == skin;
    CHECK(skin3 == 0, "no hand in the camera's picture (%d)", skin3);
    menu_pop();
    idle(2);

    /* ---------- motion: a toast drops in with ease-out and leaves faster; a panel comes up over 4 frames ---------- */
    toast_clear(); idle(2);
    toast("MOTION", "A TOAST");
    int dys[8], mono = 1, decel = 1;
    for (int i = 0; i < 8; i++) { step(0); dys[i] = toast_dy(); }
    for (int i = 1; i < 8; i++) { if (dys[i] < dys[i - 1]) mono = 0; if (i >= 2 && i < 6 && dys[i] - dys[i - 1] > dys[i - 1] - dys[i - 2]) decel = 0; }
    CHECK(dys[0] < -10 && mono && decel && dys[6] == 0, "the toast drops in, settling (%d %d %d %d %d %d %d)", dys[0], dys[1], dys[2], dys[3], dys[4], dys[5], dys[6]);
    int out = 0;
    for (int i = 0; i < 3 * TARGET_FPS; i++) { step(0); if (toast_dy() < 0) out++; }
    CHECK(out >= 2 && out <= 4, "and leaves in fewer frames than it came (%d)", out);
    toast_clear(); idle(2);
    tap(BTN_START);                                        /* the pause menu: its first frame dim, settled by the fourth */
    int f0 = menu_fade();
    rect_t mr = menu_rect();
    int l0 = lum(lcd[(mr.y + 12) * SCREEN_W + mr.x + mr.w / 2]);
    idle(1); int f1 = menu_fade();
    idle(3);
    int l1 = lum(lcd[(mr.y + 12) * SCREEN_W + mr.x + mr.w / 2]);
    CHECK(f0 < f1 && f1 < 32 && menu_fade() == 32, "the panel comes up over frames (%d, %d, %d)", f0, f1, menu_fade());
    CHECK(l0 < l1, "its first frame darker than its settled one (%d < %d)", l0, l1);
    tap(BTN_B); idle(2);
    CHECK(scr == SC_PLAY, "back in play (scr %d)", scr);

    printf("craft: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
