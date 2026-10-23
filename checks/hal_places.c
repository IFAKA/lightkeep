/*
 * hal_places.c - test host for getting home in the LIGHTKEEP game (guide.c): the
 * PLACES screen, marks with their photos, the arrow and arriving, the way
 * back (and the loops it cuts out), beds as homes, sleeping, waking up on
 * the bed after dying with the arrow on the new grave, a bed that is gone,
 * full lists, saves and older saves. Driven through the real input path
 * where a player would press buttons; every frame is also checked like the
 * selftest (dirty-rect LCD == full render).
 *
 * usage: build/places [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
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

static bool kbm;                           /* as if from the keyboard: hints name its keys */

static void step(uint16_t held)
{
    input_t in = {0};
    in.held = held;
    in.kbm = kbm;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }
static void downs(int n) { while (n--) tap(BTN_DOWN); }
static void ups(int n) { while (n--) tap(BTN_UP); }

static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; }

/* Half a block a frame (no fall, no stick): the trail sees a point every few blocks. */
static void walk_to(int x, int z)
{
    float fx = P.x, fz = P.z, tx = (float)x + 0.5f, tz = (float)z + 0.5f;
    float d = fabsf(tx - fx) > fabsf(tz - fz) ? fabsf(tx - fx) : fabsf(tz - fz);
    int n = (int)d + 1;
    for (int i = 1; i <= n; i++) {
        float px = fx + (tx - fx) * (float)i / (float)n, pz = fz + (tz - fz) * (float)i / (float)n;
        stand(px, (float)colh_at(ffloor(px), ffloor(pz)), pz);
        idle(2);
    }
    idle(16);                                              /* the guide looks a few times a second */
}

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static int hd(int x, int z) { float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z; return (int)sqrtf(dx * dx + dz * dz); }

static void open_places(void) { tap(BTN_START); downs(2); tap(BTN_A); }   /* RESUME, PLAN, PLACES */
static void close_all(void) { while (scr != SC_PLAY) tap(scr == SC_CAMERA ? BTN_START : BTN_B); }   /* (B flies down in the camera) */

#define PIN_RING RGB565(240, 200, 60)                        /* the marker's plate ring (kit.c kit_pin) */
static bool chip_shown(void)                                  /* the marker's plate is drawn where guide_marker says */
{
    marker_t m;
    int d;
    return guide_marker(&m, &d) && lcd[m.y * SCREEN_W + m.x - 10] == PIN_RING && lcd[m.y * SCREEN_W + m.x + 9] == PIN_RING;
}

static bool die(void)                                      /* through the real path: hurt, death screen, RESPAWN */
{
    P.hurt_t = 0;
    player_hurt(99, 0, 0, HC_OTHER);
    if (scr != SC_DEAD) return false;
    idle(2);
    tap(BTN_A);
    idle(2);
    return scr == SC_PLAY;
}

/* A bed placed with L on a stone floor made next to the player (the ground is not flat). */
static bool bed_here(int *bx, int *by, int *bz)
{
    int x = ffloor(P.x) + 1, z = ffloor(P.z), y = ffloor(P.y + 0.1f);
    set_block(x, y - 1, z, STONE);
    set_block(x, y, z, AIR);
    set_block(x, y + 1, z, AIR);
    idle(1);
    P.inv[P.sel] = (slot_t){BED, 1, 0};
    aim_at((float)x + 0.5f, (float)y - 0.02f, (float)z + 0.5f);
    tap(BTN_L);
    *bx = x; *by = y; *bz = z;
    return is_bed(get(x, y, z));
}

static void use_bed(int x, int y, int z) { aim_at((float)x + 0.5f, (float)y + 0.4f, (float)z + 0.5f); tap(BTN_L); }   /* the bed is half a block high */

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);
    chosen_seed = 4343;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;                                /* no Glooms unless a test puts one there */
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(20);
    int sx = ffloor(M.sx), sz = ffloor(M.sz), k, gx, gz;

    /* ---------- a new world: only the start; the way back begins here ---------- */
    CHECK(!guide_on(&k, &gx, &gz) && !chip_shown(), "no arrow at first");
    CHECK(guide_trail() == 1, "the way back starts where the world was opened (%d points)", guide_trail());
    CHECK(places_count(SP_BASE) == 0 && places_count(SP_MARK) == 0, "no bases or marks yet");

    /* ---------- pause: PLACES is the third row and the panel fits on the screen ---------- */
    tap(BTN_START);
    rect_t r = menu_rect();
    CHECK(scr == SC_PAUSE && r.y >= 0 && r.y + r.h <= SCREEN_H, "the pause panel fits (y %d, h %d)", r.y, r.h);
    shot("01-pause");
    downs(2); tap(BTN_A);
    CHECK(scr == SC_PLACES, "PLACES opens (scr %d)", scr);
    shot("02-places-new");

    CHECK(!guide_way_back(), "no way back yet: its row is not listed");

    /* ---------- MARK THIS SPOT: names first, the best guess on top; the same spot twice is one mark ---------- */
    int ph = photos_count();
    char nm[24];
    tap(BTN_A);
    CHECK(scr == SC_PLACES && places_count(SP_MARK) == 0, "MARK THIS SPOT: the names first, nothing saved yet");
    shot("03-names");
    tap(BTN_A);                                            /* the guess */
    places_name(SP_MARK, 1, nm, sizeof nm);
    CHECK(places_count(SP_MARK) == 1 && photos_count() == ph && nm[0] && strcmp(nm, "MARK 1") != 0,
          "marked with the guessed name \"%s\", no photo", nm);
    shot("03b-marked");
    tap(BTN_A);
    CHECK(places_count(SP_MARK) == 1 && scr == SC_PLACES, "the same spot again: still one mark");
    int mark_y = ffloor(P.y + 0.1f);
    close_all();

    /* ---------- the way back: points as you walk, the loop cut when you come back ---------- */
    walk_to(sx + 60, sz);
    int out = guide_trail();
    CHECK(out >= 4 && out <= 6, "60 blocks out: %d points", out);
    walk_to(sx + 2, sz);
    CHECK(guide_trail() <= 2, "walking back the same way cut the loop out (%d points)", guide_trail());

    /* ---------- the arrow to MARK 1: shown, turns with you, gone on arrival ---------- */
    walk_to(sx + 50, sz);
    P.yaw = 0; P.pitch = 0;                                /* facing +x: the mark is behind */
    open_places();
    shot("04-places-sorted");
    CHECK(guide_way_back(), "50 blocks out: BACK THE WAY I CAME is listed");
    downs(3);                                              /* MARK, BACK, SPAWN, MARK 1 (same spot: spawn first) */
    shot("05-mark-selected");
    tap(BTN_SELECT); tap(BTN_B);                           /* DELETE asked, any key keeps it */
    CHECK(scr == SC_PLACES && places_count(SP_MARK) == 1, "a key other than SELECT keeps the mark, the list stays");
    tap(BTN_A);                                            /* A: guide me, no other menu */
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_MARK && hd(gx, gz) > 40, "the arrow points to MARK 1 (kind %d)", k);
    idle(2);
    CHECK(chip_shown(), "the marker is on the screen");
    marker_t mk;
    int md;
    CHECK(guide_marker(&mk, &md) && !mk.in && mk.edge, "the mark is behind: the marker is pinned to an edge");
    shot("06-marker-behind");
    P.yaw = PI_F; idle(2);
    int rx, ry;
    CHECK(guide_marker(&mk, &md) && mk.in, "facing it: the marker is on the mark");
    CHECK(render_project((float)gx + 0.5f, (float)mark_y + 1.5f, (float)gz + 0.5f, &rx, &ry) && abs(rx - mk.x) <= 2 && abs(ry - mk.y) <= 2,
          "the marker (%d,%d) is where the renderer draws the mark (%d,%d)", mk.x, mk.y, rx, ry);
    CHECK(chip_shown(), "and its plate is drawn there");
    shot("07-marker-ahead");
    P.yaw = PI_F / 2; idle(2);
    CHECK(guide_marker(&mk, &md) && !mk.in && (mk.edge & MK_R), "the mark is off to the right: pinned to the right edge (edge %d)", mk.edge);
    shot("08-marker-right");
    P.yaw = PI_F; P.pitch = -0.6f; idle(2);                 /* the head down: the mark is higher in the view, by the pitch too */
    CHECK(guide_marker(&mk, &md) && render_project((float)gx + 0.5f, (float)mark_y + 1.5f, (float)gz + 0.5f, &rx, &ry) && (!mk.in || (abs(rx - mk.x) <= 2 && abs(ry - mk.y) <= 2)),
          "pitched: the marker still sits on the mark (%d,%d) vs (%d,%d)", mk.x, mk.y, rx, ry);
    P.pitch = 0;
    {   /* the cases of PLAN.md 18 in the real game: a light high over the head, far away, to the left, close by, low */
        int fx = ffloor(P.x), fz = ffloor(P.z), fy = ffloor(P.y + 0.1f);
        P.yaw = 0; P.pitch = 0;
        guide_to(SP_LIGHT, 0, fx + 20, fy + 60, fz); idle(2);
        CHECK(guide_marker(&mk, &md) && !mk.in && mk.edge == MK_U && mk.y == MK_Y0 && chip_shown(), "a light high over the way: pinned to the top edge (edge %d)", mk.edge);
        shot("08c-marker-up");
        guide_to(SP_LIGHT, 0, fx + 250, fy + 2, fz + 20); idle(2);
        CHECK(guide_marker(&mk, &md) && mk.in && md > 200 && chip_shown(), "a light 250 blocks ahead: marked on itself, %d blocks", md);
        shot("08d-marker-far");
        guide_to(SP_LIGHT, 0, fx + 5, fy, fz - 40); idle(2);
        CHECK(guide_marker(&mk, &md) && !mk.in && (mk.edge & MK_L) && mk.x == MK_X0 && chip_shown(), "a light off to the left: pinned to the left edge (edge %d)", mk.edge);
        shot("08b-marker-left");
        guide_to(SP_LIGHT, 0, fx + 6, fy, fz + 1); idle(2);
        CHECK(guide_marker(&mk, &md) && mk.in && md <= 8 && chip_shown(), "a light 6 blocks ahead: marked on itself, %d blocks", md);
        shot("08e-marker-near");
        guide_to(SP_LIGHT, 0, fx + 3, fy - 30, fz); idle(2);
        CHECK(guide_marker(&mk, &md) && !mk.in && (mk.edge & MK_D) && mk.y == MK_Y1 && chip_shown(), "a light far below: pinned to the bottom edge (edge %d)", mk.edge);
        shot("08f-marker-low");
        guide_to(SP_MARK, 1, gx, mark_y, gz); idle(2);
    }
    walk_to(gx, gz);
    CHECK(!guide_on(&k, &gx, &gz), "arrived: the arrow is off");
    idle(2);
    CHECK(!chip_shown(), "and its chip is gone");

    /* ---------- BACK THE WAY I CAME follows the path walked, not a straight line ---------- */
    idle(16);
    int t0 = guide_trail();
    walk_to(sx + 40, sz);
    walk_to(sx + 40, sz + 40);
    open_places();
    downs(1); tap(BTN_A);                                  /* BACK THE WAY I CAME */
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_TRAIL, "following the way back");
    idle(2);
    shot("09-way-back");
    bool corner = false;
    for (int i = 0; i < 40 && guide_on(&k, &gx, &gz); i++) {
        if (gx >= sx + 32 && gz <= sz + 8) corner = true;
        walk_to(gx, gz);
    }
    CHECK(!guide_on(&k, &gx, &gz) && hd(sx, sz) <= 8, "back where the way began (%d blocks from it, %d points at first)", hd(sx, sz), t0);
    CHECK(corner, "by the corner walked, not across");
    CHECK(guide_trail() <= 1, "the way back is used up");

    /* ---------- a bed: L places it, L by day makes it home ---------- */
    int bx, by, bz, d0 = (int)M.day;
    CHECK(bed_here(&bx, &by, &bz), "a bed placed with L");
    use_bed(bx, by, bz);
    int hx, hy, hz;
    CHECK(guide_home(&hx, &hy, &hz) && hx == bx && hy == by && hz == bz && places_count(SP_BASE) == 1, "by day: home set");
    CHECK((int)M.day == d0 && M.tod < (uint32_t)LK_DAY_LEN / 2, "by day: no sleeping");
    shot("10-bed");

    /* ---------- walking into it: a half block is stepped up, no jump ---------- */
    set_block(bx - 1, by - 1, bz, STONE); set_block(bx - 1, by, bz, AIR); set_block(bx - 1, by + 1, bz, AIR); set_block(bx - 1, by + 2, bz, AIR);
    stand((float)bx - 0.4f, (float)by, (float)bz + 0.5f);
    P.yaw = 0; P.pitch = 0;
    idle(10);
    float maxy = P.y;
    for (int i = 0; i < 20; i++) {
        input_t in = {0};
        in.ly = 127;
        in.kbm = kbm;
        runner_step(in);
        game_render_full(ref);
        frames++;
        if (P.y > maxy) maxy = P.y;
        if (P.x > (float)bx + 0.5f) break;                  /* over the bed: stop before the far side */
    }
    CHECK(P.x > (float)bx + 0.3f && P.y >= (float)by + 0.5f - 1e-3f && maxy < (float)by + 0.6f, "stepped onto the bed without a jump (%.2f %.2f, highest %.2f)", P.x, P.y, maxy);

    /* ---------- at night: hungry hunters on you stop sleep; alone, morning comes ---------- */
    M.tod = LK_DAY_LEN * 7 / 10;
    director_hunted(1);
    use_bed(bx, by, bz);
    CHECK((int)M.day == d0 && M.tod >= (uint32_t)LK_DAY_LEN * 7 / 10, "a hunter on you: no sleep (day %u)", M.day);
    director_hunted(0);
    mobs_clear();
    use_bed(bx, by, bz);
    idle(70);                                              /* asleep: the screen fades to black and back */
    CHECK((int)M.day == d0 + 1 && M.tod < (uint32_t)LK_DAY_LEN / 10, "slept: the next morning (day %u, tod %u)", M.day, M.tod);
    shot("11-morning");

    /* ---------- dying: you wake up on the bed and the arrow points to the grave ---------- */
    walk_to(bx + 30, bz + 10);
    P.inv[4] = (slot_t){COBBLE, 9, 0};
    int g0 = grave_count();
    CHECK(die(), "died and respawned");
    CHECK(ffloor(P.x) == bx && ffloor(P.z) == bz && P.y >= (float)by + 0.5f - 1e-3f && P.y < (float)by + 1.0f, "woke up on the bed (%.1f %.1f %.1f)", P.x, P.y, P.z);
    CHECK(grave_count() == g0 + 1, "a grave was left");
    const grave_t *gr = &graves[grave_count() - 1];
    CHECK(guide_on(&k, &gx, &gz) && k == SP_GRAVE && gx == gr->x && gz == gr->z, "the arrow points to the new grave");
    CHECK(guide_trail() <= 1, "a new way back from the bed");
    idle(2);
    shot("12-marker-to-grave");
    walk_to(gr->x + 1, gr->z);
    CHECK(!guide_on(&k, &gx, &gz), "arrived at the grave");

    /* ---------- the home bed broken: its base goes, you wake up at the start ---------- */
    walk_to(bx - 2, bz);
    aim_at((float)bx + 0.5f, (float)by + 0.5f, (float)bz + 0.5f);
    P.inv[P.sel] = (slot_t){0, 0, 0};
    for (int i = 0; i < 120; i++) step(BTN_KEY_R);
    CHECK(is_bed(get(bx, by, bz)), "in play the R key does nothing (the mouse breaks)");
    for (int i = 0; i < 120 && is_bed(get(bx, by, bz)); i++) step(BTN_R);
    step(0);
    CHECK(get(bx, by, bz) == AIR && !guide_home(&hx, &hy, &hz) && places_count(SP_BASE) == 0, "bed broken: no home, no base");
    CHECK(die() && fabsf(P.x - M.sx) < 0.01f && fabsf(P.z - M.sz) < 0.01f, "woke up at the start");

    /* ---------- a home bed gone some other way: noticed on waking, the start instead ---------- */
    CHECK(bed_here(&bx, &by, &bz), "another bed");
    use_bed(bx, by, bz);
    CHECK(guide_home(&hx, &hy, &hz), "home again");
    set_block(bx, by, bz, AIR);
    walk_to(bx + 12, bz);
    CHECK(die() && fabsf(P.x - M.sx) < 0.01f && fabsf(P.z - M.sz) < 0.01f, "the bed was gone: woke up at the start");
    CHECK(!guide_home(&hx, &hy, &hz) && places_count(SP_BASE) == 0, "and its base is gone");
    for (int i = 0; i < grave_count(); i++) set_block(graves[i].x, graves[i].y, graves[i].z, AIR);
    memset(graves, 0, sizeof graves);                      /* (out of the way of the lists below) */
    guide_respawned();

    /* ---------- a name of your own (letter entry), then DELETE: asked once, done the second time ---------- */
    walk_to(sx - 30, sz + 30);
    open_places();
    tap(BTN_A); downs(1); tap(BTN_A);                      /* MARK THIS SPOT, TYPE A NAME */
    CHECK(scr == SC_ENTRY, "TYPE A NAME: the letters (scr %d)", scr);
    tap(BTN_START);                                        /* done with nothing typed */
    CHECK(scr == SC_PLACES && places_count(SP_MARK) == 1, "nothing typed: back to the names, no mark");
    tap(BTN_A);
    char grey = words_next(' '), word[9];                  /* an empty slot starts at a grey letter */
    ups((27 + 2 - (grey == ' ' ? 0 : grey - '@')) % 27);   /* rolled up to B */
    tap(BTN_A);
    grey = words_complete(E_MARK_NAME, "B", 1, 0, word, NULL) ? word[1] : words_next('B');
    if (grey == 'A') tap(BTN_A);                           /* A takes the grey letter... */
    else ups((27 + 1 - (grey - '@')) % 27);                /* ...or it is rolled to A */
    shot("13-type-name");
    tap(BTN_START);
    places_name(SP_MARK, 2, nm, sizeof nm);
    CHECK(scr == SC_PLACES && places_count(SP_MARK) == 2 && !strcmp(nm, "BA"), "typed \"BA\": saved as %s", nm);
    wonder_t nl;
    downs((guide_way_back() ? 2 : 1) + (wonders_next(&nl) ? 1 : 0));   /* the nearest place: BA (after NEXT LIGHT, once the lights are awake) */
    kbm = true; idle(100);                                 /* "SAVED: BA" gone */
    shot("14-mark-keys");                                  /* the hint with the keyboard's keys */
    kbm = false;
    tap(BTN_SELECT);                                       /* DELETE: asks */
    CHECK(places_count(SP_MARK) == 2, "DELETE asks first");
    shot("15-delete-ask");
    tap(BTN_SELECT);
    CHECK(places_count(SP_MARK) == 1, "then deletes");
    tap(BTN_SELECT); tap(BTN_SELECT);                      /* now on SPAWN (as near as MARK 1, listed first): not deletable */
    CHECK(scr == SC_PLACES && places_count(SP_MARK) == 1, "SELECT on the spawn does nothing");
    close_all();

    /* ---------- the photo wall: R points the arrow to where a photo was taken ---------- */
    tap(BTN_UP);                                           /* the camera: D-pad up in play */
    idle(2);
    tap(BTN_R);                                            /* a photo, here */
    idle(10);
    close_all();
    CHECK(photos_count() == ph + 1, "a photo taken with the camera");
    walk_to(sx - 30, sz);
    tap(BTN_START); downs(3); tap(BTN_A); tap(BTN_A);      /* PHOTOS: the grid, then the newest (KEEPER: no collection or wardrobe rows) */
    CHECK(scr == SC_PHOTOS, "the photo wall");
    shot("16-photo-wall-guide");
    tap(BTN_KEY_R);                                        /* the keyboard's R */
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_PHOTO && hd(gx, gz) > 20 && gz - (sz + 30) <= 1 && sz + 30 - gz <= 1,
          "the R key: the arrow points to the photo's spot");

    /* ---------- saves keep it all; older saves have none of it ---------- */
    int nb = places_count(SP_BASE), nmk = places_count(SP_MARK), nt = guide_trail();
    CHECK(save_world(1), "saved");
    start_world(1, -1);
    idle(2);
    int k2, x2, z2;
    CHECK(places_count(SP_BASE) == nb && places_count(SP_MARK) == nmk && guide_trail() == nt, "reloaded: places and the way back");
    CHECK(guide_on(&k2, &x2, &z2) && k2 == SP_PHOTO && x2 == gx && z2 == gz, "reloaded: the arrow");
    CHECK(save_world(1), "saved again");
    svc_len[1] -= guide_size() + lands_size() + sky_size() + keeps_size() + siege_size() + marches_size() + dark_size() + guards_size();   /* as a save from before the places (and all after) */
    start_world(1, -1);
    idle(2);
    CHECK(places_count(SP_MARK) == 0 && guide_trail() <= 1 && !guide_on(&k2, &x2, &z2), "an older save: only the start");

    /* ---------- full lists: 16 marks, 8 bases ---------- */
    for (int i = 0; i < 17; i++) {
        walk_to(ffloor(P.x) + 6, ffloor(P.z));
        open_places();
        tap(BTN_A); tap(BTN_A);                            /* MARK THIS SPOT, the guess */
        close_all();
    }
    CHECK(places_count(SP_MARK) == 16, "16 marks at most (%d)", places_count(SP_MARK));
    int b8[8][3], placed = 0;
    for (int i = 0; i < 9; i++) {
        walk_to(ffloor(P.x) + 5, ffloor(P.z));
        int x, y, z;
        if (!bed_here(&x, &y, &z)) continue;
        use_bed(x, y, z);
        if (placed < 8) { b8[placed][0] = x; b8[placed][1] = y; b8[placed][2] = z; }
        placed++;
    }
    CHECK(placed == 9 && places_count(SP_BASE) == 8, "8 bases at most (%d of %d beds)", places_count(SP_BASE), placed);
    CHECK(guide_home(&hx, &hy, &hz) && hx == b8[7][0] && hz == b8[7][2], "the 9th bed did not take the home");
    open_places();
    for (int i = 0; i < 30; i++) tap(BTN_DOWN);           /* the list scrolls */
    shot("17-places-full");
    close_all();

    /* ---------- the title: no arrow ---------- */
    guide_to(SP_START, 0, sx, ffloor(M.sy), sz);
    walk_to(ffloor(P.x) + 30, ffloor(P.z));
    CHECK(guide_on(&k, &gx, &gz), "an arrow before quitting");
    quit_to_title();
    idle(3);
    CHECK(!chip_shown(), "no arrow on the title");

    printf("places: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
