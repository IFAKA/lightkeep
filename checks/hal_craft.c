/*
 * hal_craft.c - test host for milestone 6, the craft pass (HISTORY.md "The
 * bands"): the textures' faces are shaded cooler, not greyer; the materials
 * read in greyscale; the grain is in clusters; the sky is a gradient with a sun
 * by day and the dusk's horizon is warm; night is moonlit blue, not black.
 * Every frame is also checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/craft [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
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
#include "../games/lightkeep/lightkeep.h"
#include "../games/lightkeep/kit.h"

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
        for (int u = 0; u < 8; u++) { uint16_t c = TEXC(b, f, v, u); sr += R8(c); sg += G8(c); sb += B8(c); }
    *r = sr / 64; *g = sg / 64; *bl = sb / 64;
}
static int face_lum(int b, int f) { int r, g, bl; face_mean(b, f, &r, &g, &bl); return (r * 54 + g * 183 + bl * 18) / 255; }

/* texels whose luminance is more than 24 from all four neighbours' (wrapping): lone specks */
static int lone_texels(int b, int f)
{
    int n = 0;
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            int l = lum(TEXC(b, f, v, u)), lone = 1;
            int nb[4] = {lum(TEXC(b, f, v, (u + 1) & 7)), lum(TEXC(b, f, v, (u + 7) & 7)), lum(TEXC(b, f, (v + 1) & 7, u)), lum(TEXC(b, f, (v + 7) & 7, u))};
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
    while (moon_light() || moon_phase() < 200 || moon_phase() > 320) svc_day++;   /* a half moon's night: the moon neither lights nor darkens it (build/moon) */
    S.nights = NIGHTS_NONE;
    toast_clear();
    M.tod = LK_DAY_LEN / 4;
    stand(M.sx, 56, M.sz);
    P.pitch = 0; P.yaw = -PI_F / 2;                         /* level, looking -z: the sun is behind */
    hover(3); toast_clear(); idle(2);
    shot("01-day-sky");
    int zen = lum(render_sky_at(VY + 2)), hor = lum(render_sky_at(VY + LK_VIEW_H / 2 - 2));
    CHECK(zen < hor - 20, "by day the zenith (%d) is deeper than the horizon (%d)", zen, hor);
    uint16_t h = render_sky_at(VY + LK_VIEW_H / 2 - 2);
    CHECK(B8(h) > R8(h), "the day's horizon is blue (%d %d %d)", R8(h), G8(h), B8(h));
    /* noon: the sun 56 degrees up toward +z */
    M.tod = (uint32_t)(night_start() / 2);
    climate_hold(0, 0);                                     /* (a clear sky: the sun's own look, the clouds are build/whole's and build/climate's) */
    P.pitch = 0.95f; P.yaw = PI_F / 2;
    hover(3); toast_clear(); idle(2);
    shot("02-noon-sun");
    int mid = sky_marks(VX + LK_VIEW_W / 2 - 40, VX + LK_VIEW_W / 2 + 40, VY + TOAST_H + 8, VY + LK_VIEW_H / 2 - 8);
    int all = sky_marks(VX, VX + LK_VIEW_W, VY + TOAST_H + 8, VY + LK_VIEW_H / 2 - 8);
    CHECK(sky_on && mid >= 20 && mid <= 400, "the sun at noon, straight ahead looking +z and up (%d marks)", mid);
    CHECK(all - mid <= 4, "and nothing else in the day sky (%d marks elsewhere)", all - mid);
    uint16_t sun = 0;
    for (int y = VY + TOAST_H + 8; y < VY + LK_VIEW_H / 2 - 8 && !sun; y++)
        for (int x = VX + LK_VIEW_W / 2 - 40; x < VX + LK_VIEW_W / 2 + 40; x++)
            if (lcd[y * SCREEN_W + x] != render_sky_at(y)) { sun = lcd[y * SCREEN_W + x]; break; }
    CHECK(lum(sun) > lum(render_sky_at(VY + 40)) + 30, "the sun is bright against the sky (%d vs %d)", lum(sun), lum(render_sky_at(VY + 40)));
    climate_hold(-1, -1);
    /* dusk: the horizon warm under a cooler sky */
    M.tod = (uint32_t)(night_start() + LK_DAY_LEN / 25 / 2);
    P.pitch = 0;
    hover(3); toast_clear(); idle(2);
    shot("03-dusk");
    h = render_sky_at(VY + LK_VIEW_H / 2 - 2);
    uint16_t z = render_sky_at(VY + 2);
    CHECK(R8(h) > B8(h) + 40, "the dusk horizon is orange (%d %d %d)", R8(h), G8(h), B8(h));
    CHECK(R8(z) - B8(z) < R8(h) - B8(h), "and the zenith cooler than it (%d %d %d)", R8(z), G8(z), B8(z));
    /* night: a deep blue zenith over a lighter horizon */
    M.tod = (uint32_t)(night_start() + (LK_DAY_LEN - night_start() + LK_DAY_LEN / 25) / 2);
    hover(3); toast_clear(); idle(2);
    shot("04-night-sky");
    zen = lum(render_sky_at(VY + 2)); hor = lum(render_sky_at(VY + LK_VIEW_H / 2 - 2));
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
    uint16_t gp = lcd[(VY + LK_VIEW_H / 2 + 12) * SCREEN_W + VX + LK_VIEW_W / 2 + 12];
    CHECK((B8(gp) > R8(gp) || (col_look(gx, gz) & 3) == LOOK_DRY) && lum(gp) >= 8 && lum(gp) <= 70, "grass at midnight is blue and seen (%d %d %d)", R8(gp), G8(gp), B8(gp));   /* (a dry land's straw stays warm: it only has to be seen) */
    /* ---------- a torch's light is warm: night stone is blue by the moon, orange beside a torch ---------- */
    {
        int av[2][3];
        set_block(gx, gy - 1, gz, STONE);
        for (int lit = 0; lit < 2; lit++) {
            if (lit) set_block(gx, gy, gz - 9, TORCH);           /* nine blocks off: its dim edge (level 3), where the moon's blue add was largest */
            hover(1); idle(3);
            shot(lit ? "05-night-torch" : "05-night-stone");
            int r = 0, g = 0, bl = 0;
            for (int dy = -8; dy <= 8; dy++)
                for (int dx = -8; dx <= 8; dx++) { uint16_t c = lcd[(VY + LK_VIEW_H / 2 + 12 + dy) * SCREEN_W + VX + LK_VIEW_W / 2 + 12 + dx]; r += R8(c); g += G8(c); bl += B8(c); }
            av[lit][0] = r / 289; av[lit][1] = g / 289; av[lit][2] = bl / 289;
        }
        CHECK(av[0][2] - av[0][0] >= av[1][2] - av[1][0] + 8, "moonlit stone (%d %d %d) leans bluer than torchlit (%d %d %d)", av[0][0], av[0][1], av[0][2], av[1][0], av[1][1], av[1][2]);
        CHECK(av[1][0] > av[1][2] && lum(RGB565(av[1][0], av[1][1], av[1][2])) > lum(RGB565(av[0][0], av[0][1], av[0][2])),
              "torchlit stone at midnight is warm and brighter (%d %d %d)", av[1][0], av[1][1], av[1][2]);
        set_block(gx, gy, gz - 9, AIR); set_block(gx, gy - 1, gz, GRASS);
        slot_t keep = P.inv[P.sel];                           /* the land at night with a torch in the hand (to look at: build/craft DIR) */
        P.inv[P.sel] = (slot_t){TORCH, 1, 0}; P.pitch = -0.3f;
        hover(1); idle(3);
        shot("05-night-held");
        P.inv[P.sel] = keep; P.pitch = -1.4f;
    }
    /* ---------- no light, no tint: a closed stone room at midnight is dark, not navy (open land 3 blocks off its walls) ---------- */
    {
        int rx = gx + 12, rz = gz, ry = colh_at(rx, rz);
        for (int x = rx - 3; x <= rx + 3; x++) for (int z = rz - 4; z <= rz + 4; z++) for (int y = ry - 1; y <= ry + 4; y++)
            set_block(x, y, z, (x == rx - 3 || x == rx + 3 || z == rz - 4 || z == rz + 4 || y == ry - 1 || y == ry + 4) ? STONE : AIR);
        slot_t keep = P.inv[P.sel]; P.inv[P.sel] = (slot_t){0, 0, 0};
        float yaw0 = P.yaw;
        stand((float)rx + 0.5f, (float)ry, (float)rz + 0.5f); P.pitch = 0;
        int wr = 0, wb = 0, n = 0;
        for (int q = 0; q < 4; q++) {                          /* the four walls, a 33x33 patch off the crosshair */
            P.yaw = (float)q * 1.5708f; hover(1); idle(3);
            if (!q) shot("05-night-room");
            for (int dy = -16; dy <= 16; dy++)
                for (int dx = -16; dx <= 16; dx++) { if (dx > -3 && dx < 3) continue; uint16_t c = lcd[(VY + LK_VIEW_H / 2 + dy) * SCREEN_W + VX + LK_VIEW_W / 2 + dx]; wr += R8(c); wb += B8(c); n++; }
        }
        wr /= n; wb /= n;
        CHECK(wb - wr <= 6, "a closed room's walls at midnight are dark, not blue (r %d b %d)", wr, wb);
        P.inv[P.sel] = keep; P.yaw = yaw0;
        stand((float)gx + 0.5f, (float)gy, (float)gz + 0.5f); P.pitch = -1.4f;
    }
    M.tod = LK_DAY_LEN / 4;
    hover(1); idle(3);
    uint16_t gd = lcd[(VY + LK_VIEW_H / 2 + 12) * SCREEN_W + VX + LK_VIEW_W / 2 + 12];
    int ar = 0, ag = 0, ab = 0;                             /* (the ground round that pixel: a texel alone may be a straw one, laid by the world) */
    for (int dy = -8; dy <= 8; dy++)
        for (int dx = -8; dx <= 8; dx++) { uint16_t c = lcd[(VY + LK_VIEW_H / 2 + 12 + dy) * SCREEN_W + VX + LK_VIEW_W / 2 + 12 + dx]; ar += R8(c); ag += G8(c); ab += B8(c); }
    ar /= 289; ag /= 289; ab /= 289;
    CHECK((ag > ar && ag > ab || (col_look(gx, gz) & 3) == LOOK_DRY) && lum(gd) > lum(gp) * 2, "and green by day (%d %d %d, look %d)", ar, ag, ab, col_look(gx, gz) & 3);

    /* ---------- the hand: the held item or the empty hand, bottom right; it swings; CALM holds it ---------- */
    M.tod = LK_DAY_LEN / 4;
    stand((float)gx + 0.5f, (float)gy, (float)gz + 0.5f);
    P.pitch = 0; P.yaw = 0;
    for (int i = 0; i < 9; i++) P.inv[i].n = 0;
    P.sel = 0; P.swing_t = 0;
    hover(1); idle(3);
    shot("06-hand");
    const uint16_t skin = RGB565(235, 190, 150);
    int hx0 = SCREEN_W, skin_n = 0;
    for (int y = VY + LK_VIEW_H - 48; y < VY + LK_VIEW_H; y++)
        for (int x = VX + LK_VIEW_W - 48; x < VX + LK_VIEW_W; x++)
            if (lcd[y * SCREEN_W + x] == skin) { skin_n++; if (x < hx0) hx0 = x; }
    CHECK(skin_n >= 60, "the empty hand shows bottom right (%d skin pixels)", skin_n);
    P.swing_t = 6; idle(1);                                /* mid-swing: down and in */
    shot("07-hand-swing");
    int hx1 = SCREEN_W, skin_n1 = 0;
    for (int y = VY + LK_VIEW_H - 48; y < VY + LK_VIEW_H; y++)
        for (int x = VX + LK_VIEW_W - 48; x < VX + LK_VIEW_W; x++)
            if (lcd[y * SCREEN_W + x] == skin) { skin_n1++; if (x < hx1) hx1 = x; }
    CHECK(hx1 < hx0 - 4, "the swing brings the hand in (%d -> %d)", hx0, hx1);
    idle(8);
    P.inv[0].id = LOG; P.inv[0].n = 3; P.sel = 0;
    idle(2);
    shot("08-hand-log");
    int bark = 0, skin2 = 0;
    for (int y = VY + LK_VIEW_H - 48; y < VY + LK_VIEW_H; y++)
        for (int x = VX + LK_VIEW_W - 48; x < VX + LK_VIEW_W; x++) {
            uint16_t c = lcd[y * SCREEN_W + x];
            if (c == skin) skin2++;
            for (int v = 0; v < 8 && c; v++) for (int u = 0; u < 8; u++) if (TEXC(LOG, 0, v, u) == c) { bark++; c = 0; break; }
        }
    CHECK(bark >= 400 && skin2 < 10, "a held log shows instead of the hand (%d bark pixels, %d skin)", bark, skin2);
    /* the step: the hand sways with it, and VIEW MOTION: CALM holds it */
    for (int dz = -8; dz <= 8; dz++)                      /* flat open ground to walk on, whatever the land */
        for (int dx = -8; dx <= 8; dx++) {
            set_block(gx + dx, gy - 1, gz + dz, GRASS);
            for (int y = gy; y < gy + 4; y++) set_block(gx + dx, y, gz + dz, AIR);
        }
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
    for (int y = VY + LK_VIEW_H - 48; y < VY + LK_VIEW_H; y++)
        for (int x = VX + LK_VIEW_W - 48; x < VX + LK_VIEW_W; x++) skin3 += lcd[y * SCREEN_W + x] == skin;
    CHECK(skin3 == 0, "no hand in the camera's picture (%d)", skin3);
    menu_pop();
    idle(2);

    /* ---------- the dark's glint: a full trap's pale bits and a tame creature's gold rise from the cell and go out ---------- */
    {
        int gx = ffloor(P.x + fcos(P.yaw) * 3), gz = ffloor(P.z + fsin(P.yaw) * 3), gy = ffloor(P.y + 1);
        int gold0 = 0, gold1 = 0;
        idle(4);
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { uint16_t c = lcd[i]; gold0 += (c >> 11) >= 26 && ((c >> 5) & 63) >= 40 && ((c >> 5) & 63) <= 56 && (c & 31) <= 12; }
        fx_glint(gx, gy, gz, 1);
        uint32_t s0 = fx_sig();
        idle(4);
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { uint16_t c = lcd[i]; gold1 += (c >> 11) >= 26 && ((c >> 5) & 63) >= 40 && ((c >> 5) & 63) <= 56 && (c & 31) <= 12; }
        CHECK(s0 && fx_sig() != s0 && gold1 > gold0, "a tame glint: gold bits in view, moving (%d px, was %d)", gold1, gold0);
        idle(30);
        CHECK(fx_sig() == 0, "and gone in a second");
    }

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
    tap(BTN_START);                                        /* the pause menu: its first frame dim (its middle: it unfolds from there), settled by the fourth */
    int f0 = menu_fade();
    rect_t mr = menu_rect();
    int l0 = lum(lcd[(mr.y + mr.h / 2) * SCREEN_W + mr.x + mr.w / 2]);
    idle(1); int f1 = menu_fade();
    idle(3);
    int l1 = lum(lcd[(mr.y + mr.h / 2) * SCREEN_W + mr.x + mr.w / 2]);
    CHECK(f0 < f1 && f1 < 32 && menu_fade() == 32, "the panel comes up over frames (%d, %d, %d)", f0, f1, menu_fade());
    CHECK(l0 < l1, "its first frame darker than its settled one (%d < %d)", l0, l1);
    tap(BTN_B); idle(2);
    CHECK(scr == SC_PLAY, "back in play (scr %d)", scr);

    /* ---------- sound: no voice starts with a click; the mix has a limiter, never the rails ---------- */
    {
        static int16_t buf[AUDIO_HZ];
        static const int ids[] = {SFX_HURT, SFX_CLICK, SFX_DIG_STONE, SFX_BELL, SFX_PICKUP};
        S.sound = 1;
        for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++) {
            audio_init(); sfx(ids[i]);
            game_audio(buf, 2048);
            int first = 0, peak = 0;
            for (int k = 0; k < 3; k++) if (abs(buf[k]) > first) first = abs(buf[k]);
            for (int k = 0; k < 2048; k++) if (abs(buf[k]) > peak) peak = abs(buf[k]);
            CHECK(peak > 200 && first <= peak / 4, "sound %d starts with a ramp, not a click (%d of %d)", ids[i], first, peak);
        }
        audio_init(); audio_test_chord(12000);
        int rails = 0, peak = 0;
        for (int off = 0; off < AUDIO_HZ / 2; off += 1024) {
            game_audio(buf, 1024);
            for (int k = 0; k < 1024; k++) { if (abs(buf[k]) >= 32700) rails++; if (abs(buf[k]) > peak) peak = abs(buf[k]); }
        }
        CHECK(rails == 0 && peak > 25000 && peak <= 29300, "six voices at 12000 meet the limiter, never the rails (peak %d, %d at the rails)", peak, rails);
        audio_init();
    }

    /* ---------- the ambience: birds by day near leaves, crickets at night, the cave's mood; never in a menu ---------- */
    climate_hold(0, -1);                                       /* clear skies: a front's rain would stand in for them */
    M.tod = LK_DAY_LEN / 4;
    stand((float)gx + 0.5f, (float)gy, (float)gz + 0.5f);
    for (int dy = 1; dy <= 2; dy++) set_block(gx + 2, gy + dy, gz, LEAVES);
    ambience_reset(); toast_clear();
    idle(40 * TARGET_FPS);
    CHECK(ambience_played(AMB_BIRD) >= 1, "birds by day near leaves within 40 s (%d)", ambience_played(AMB_BIRD));
    CHECK(ambience_played(AMB_CRICKET) == 0, "no crickets by day");
    for (int dy = 1; dy <= 2; dy++) set_block(gx + 2, gy + dy, gz, AIR);
    M.tod = (uint32_t)(night_start() + (LK_DAY_LEN - night_start() + LK_DAY_LEN / 25) / 2);
    ambience_reset(); idle(2); toast_clear();
    idle(40 * TARGET_FPS);
    int night_t = climate_temp_now(gx, gz);                    /* crickets only on a night of 13 C or more (build/walk finds a warm one) */
    if (night_t >= T_FREEZE + 13 * DEG) CHECK(ambience_played(AMB_CRICKET) >= 1, "crickets on a warm night under the sky within 40 s (%d)", ambience_played(AMB_CRICKET));
    else CHECK(ambience_played(AMB_CRICKET) == 0, "no crickets on a night under 13 C (%.1f C, %d)", (night_t - T_FREEZE) / (float)DEG, ambience_played(AMB_CRICKET));
    CHECK(ambience_played(AMB_BIRD) == 0, "no birds at night");
    /* water: a pool set in the ground is still (a wave laps, no stream); a spring on the open ground runs (the stream's bed, no lap) */
    M.tod = LK_DAY_LEN / 4;
    uint8_t was[9];
    for (int dz = -1; dz <= 1; dz++) for (int dx = 3; dx <= 5; dx++) { was[(dz + 1) * 3 + dx - 3] = (uint8_t)get(gx + dx, gy - 1, gz + dz); set_block(gx + dx, gy - 1, gz + dz, WATER); }
    ambience_reset(); idle(2); toast_clear();
    idle(60 * TARGET_FPS);
    CHECK(ambience_played(AMB_LAP) >= 1 && ambience_played(AMB_STREAM) == 0, "a still pool laps (%d), no stream (%d)", ambience_played(AMB_LAP), ambience_played(AMB_STREAM));
    for (int dz = -1; dz <= 1; dz++) for (int dx = 3; dx <= 5; dx++) set_block(gx + dx, gy - 1, gz + dz, was[(dz + 1) * 3 + dx - 3]);
    set_block(gx + 4, gy, gz, WATER);
    ambience_reset(); idle(2); toast_clear();
    idle(20 * TARGET_FPS);
    int runs = 0;
    for (int dz = -4; dz <= 4; dz++) for (int dx = 0; dx <= 8; dx++) runs += get(gx + dx, gy, gz + dz) == WATER && water_level(gx + dx, gy, gz + dz) > 0;
    CHECK(runs > 0 && ambience_played(AMB_STREAM) >= 10 && ambience_played(AMB_LAP) == 0, "a spring runs (%d cells): the stream's bed held (%d in 20 s), no lap (%d)", runs, ambience_played(AMB_STREAM), ambience_played(AMB_LAP));
    set_block(gx + 4, gy, gz, AIR);
    idle(10 * TARGET_FPS);
    /* a cell in the stone, deep and dark: the mood builds, then the breath */
    M.tod = LK_DAY_LEN / 4;
    for (int y = 8; y <= 10; y++) set_block(gx, y, gz, y == 8 ? STONE : AIR);
    for (int d = -1; d <= 1; d += 2) { set_block(gx + d, 9, gz, STONE); set_block(gx + d, 10, gz, STONE); set_block(gx, 9, gz + d, STONE); set_block(gx, 10, gz + d, STONE); }
    set_block(gx, 11, gz, STONE);
    stand((float)gx + 0.5f, 9, (float)gz + 0.5f);
    ambience_reset(); idle(3);
    CHECK(light_at(gx, 10, gz) <= 2 && sky_at(gx, 10, gz) != 0, "deep and dark (light %d)", light_at(gx, 10, gz));
    idle(50 * TARGET_FPS);
    CHECK(ambience_played(AMB_MOOD) >= 1, "the cave's breath after a minute and a half in the dark (%d, mood %d)", ambience_played(AMB_MOOD), ambience_mood());
    /* a menu: nothing */
    tap(BTN_START);
    ambience_reset();
    idle(40 * TARGET_FPS);
    int any = 0;
    for (int k = 0; k < NAMB; k++) any += ambience_played(k);
    CHECK(any == 0 && scr == SC_PAUSE, "no ambience in a menu (%d, scr %d)", any, scr);
    tap(BTN_B); idle(2);

    /* ---------- colour: the roles tell apart by value under simulated deuteranopia (Machado et al. 2009, severity 1) ---------- */
    {
        static const tone_t roles[4] = {K_GOOD, K_BAD, K_INFO, K_TITLE};
        static const char *const names[4] = {"GOOD", "BAD", "INFO", "TITLE"};
        int l[4];
        for (int i = 0; i < 4; i++) {
            uint16_t c = kit_tone_rgb(roles[i]);
            float r = (float)R8(c), g = (float)G8(c), b = (float)B8(c);
            float sr = 0.367322f * r + 0.860646f * g - 0.227968f * b;
            float sg = 0.280085f * r + 0.672501f * g + 0.047413f * b;
            float sb = -0.011820f * r + 0.042940f * g + 0.968881f * b;
            if (sr > 255) sr = 255;
            if (sg > 255) sg = 255;
            if (sb > 255) sb = 255;
            l[i] = (int)((sr * 54 + sg * 183 + sb * 18) / 255);
        }
        printf("deuteranopia: GOOD %d BAD %d INFO %d TITLE %d\n", l[0], l[1], l[2], l[3]);
        for (int i = 0; i < 4; i++)
            for (int j = i + 1; j < 4; j++)
                CHECK(abs(l[i] - l[j]) >= 20, "%s (%d) and %s (%d) differ in value for a deuteranope", names[i], l[i], names[j], l[j]);
        /* and keep 4.5:1 on the panel for everyone (WCAG AA) */
        for (int i = 0; i < 4; i++) {
            uint16_t c = kit_tone_rgb(roles[i]);
            float lin[3] = {(float)R8(c) / 255, (float)G8(c) / 255, (float)B8(c) / 255}, Y = 0;
            static const float w[3] = {0.2126f, 0.7152f, 0.0722f};
            for (int k = 0; k < 3; k++) { float v = lin[k] <= 0.04045f ? lin[k] / 12.92f : powf((lin[k] + 0.055f) / 1.055f, 2.4f); Y += w[k] * v; }
            float Yp = 0.2126f * 0.0103f + 0.7152f * 0.0103f + 0.0722f * 0.0185f;   /* the panel (26, 26, 38), linear */
            CHECK((Y + 0.05f) / (Yp + 0.05f) >= 4.5f, "%s reads on the panel at %.1f:1", names[i], (Y + 0.05f) / (Yp + 0.05f));
        }
    }

    printf("craft: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
