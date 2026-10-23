/*
 * hal_grave.c - test host for the LIGHTKEEP game's graves: dies in a walled stone yard
 * and around it (on the ground, in the air, drowned, on a torch, next to a
 * creature, sealed in, behind a wall, at the spawn point, at the world's edge,
 * far away, with a full edit table) and gets things back through the real
 * input path, checking the rules: nothing is ever lost (the items on you and
 * in graves always add up), each thing goes back to its own slot, tools keep
 * their wear, what does not fit waits in the grave, up to three graves and a
 * fourth folds the oldest in, a grave is always where you can walk to and
 * never keeps an edit, saves (old ones too) load, KEEP ITEMS, the race and
 * creative keep everything. Every frame is also checked like the selftest
 * (dirty-rect LCD == full render).
 *
 * usage: build/grave [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <stdlib.h>
#include <math.h>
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

static void step(uint16_t held, int8_t lx, int8_t ly)
{
    input_t in = {held, 0, lx, ly, 0, 0, 0, 0, false};
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0, 0, 0); }
static void press(uint16_t b) { step(b, 0, 0); step(0, 0, 0); }

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; }

static int aimed(int *x, int *y, int *z)
{
    hit_t h;
    pick(5.0f, &h);
    *x = h.x; *y = h.y; *z = h.z;
    return h.b;
}

static int items_in(const slot_t *s) { int n = 0; for (int i = 0; i < INV_N; i++) n += s[i].n; return n; }
static bool same_inv(const slot_t *a, const slot_t *b)
{
    for (int i = 0; i < INV_N; i++)
        if (a[i].n != b[i].n || (a[i].n && (a[i].id != b[i].id || a[i].dur != b[i].dur))) return false;
    return true;
}

static void kill(void) { P.hurt_t = 0; player_hurt(100, 0, 0, HC_OTHER); }

/* A kit spread over the hotbar and the bag, with a worn pickaxe in it. */
static void give_kit(void)
{
    memset(P.inv, 0, sizeof P.inv);
    P.inv[0] = (slot_t){I_PICK2, 1, 37};
    P.inv[3] = (slot_t){COBBLE, 40, 0};
    P.inv[8] = (slot_t){TORCH, 5, 0};
    P.inv[20] = (slot_t){I_IRON, 3, 0};
    P.inv[35] = (slot_t){I_SWORD1, 1, 12};
}

static grave_t *newest(void) { int n = grave_count(); return n ? &graves[n - 1] : &graves[0]; }
static int all_items(void) { int n = items_in(P.inv); for (int i = 0; i < grave_count(); i++) n += items_in(graves[i].inv); return n; }
static void no_graves(void)                               /* a clean slate between cases (not through the game) */
{
    for (int i = 0; i < grave_count(); i++) cell_clear(graves[i].x, graves[i].y, graves[i].z, graves[i].edit);
    memset(graves, 0, sizeof graves);
}
static char wa[40], wb[40];
static bool where(void) { wa[0] = wb[0] = 0; return grave_where(wa, wb, 40); }

/* Die standing at x, y, z (feet) with what is in P.inv, then respawn. */
static void die_at(float x, float y, float z, bool respawn_too)
{
    stand(x, y, z);
    idle(2);
    stand(x, y, z);
    kill();
    if (respawn_too) press(BTN_A);
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);
    chosen_seed = 4243;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;                 /* no Glooms around (one is put in by hand) */
    S.keep_items = 0;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(5);

    /* ---------- the parents' setting fits where the padding was: old profiles still load ---------- */
    CHECK(offsetof(settings_t, wname) == offsetof(settings_t, still_title) + 1, "the settings before the world names did not grow (%zu)", offsetof(settings_t, wname));
    CHECK(cell_id(cell_of(GRAVE)) == GRAVE && bflag[GRAVE] == (F_SOLID | F_OPAQUE), "the grave block survives a cell");
    CHECK(items[GRAVE].kind == K_NONE, "the grave is not an item (no creative palette, no placing)");

    /* ---------- the yard: stone floor at fy - 1, open above, a stone ring around; spawn in its corner ---------- */
    int px = ffloor(P.x), pz = ffloor(P.z), fy = ffloor(P.y) + 1;
    for (int x = px - 4; x <= px + 9; x++)
        for (int z = pz - 6; z <= pz + 6; z++) {
            bool ring = x == px - 4 || x == px + 9 || z == pz - 6 || z == pz + 6;
            set_block(x, fy - 2, z, STONE);
            set_block(x, fy - 1, z, STONE);
            for (int y = fy; y <= fy + 6; y++) set_block(x, y, z, ring && y <= fy + 2 ? STONE : AIR);
        }
    M.sx = (float)px + 0.5f; M.sy = (float)fy; M.sz = (float)pz + 0.5f;
    mobs_clear();
    int Gx = px + 4, Gz = pz;                              /* where the first death happens */
    stand((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f);
    idle(5);
    CHECK(P.on_ground && fabsf(P.y - (float)fy) < 1e-3f, "standing on the yard (y %.3f, want %d)", P.y, fy);

    /* ---------- dying with things: a grave where you stood, everything in it ---------- */
    give_kit();
    slot_t kit[INV_N];
    memcpy(kit, P.inv, sizeof kit);
    int edits0 = nedits;
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, false);
    grave_t *g = newest();
    CHECK(scr == SC_DEAD, "the death screen");
    CHECK(grave_count() == 1 && get(Gx, fy, Gz) == GRAVE && g->x == Gx && g->y == fy && g->z == Gz, "a grave where you fell (%d %d %d)", g->x, g->y, g->z);
    CHECK(items_in(P.inv) == 0 && same_inv(g->inv, kit), "everything went into it, slot for slot");
    CHECK(strcmp(death_line(0), "YOUR THINGS ARE IN A GRAVE") == 0 && strstr(death_line(1), "WHERE YOU FELL"), "the death screen says so (%s / %s)", death_line(0), death_line(1));
    CHECK(nedits == edits0, "the yard cell had an edit: none added (%d, was %d)", nedits, edits0);
    idle(2); shot("death-screen");

    /* ---------- respawn: at the spawn point, the grave stays; which way it is ---------- */
    press(BTN_A);
    CHECK(scr == SC_PLAY && fabsf(P.x - M.sx) < 0.01f && fabsf(P.z - M.sz) < 0.01f && P.hp == 20, "respawned at spawn with full health");
    CHECK(get(Gx, fy, Gz) == GRAVE && grave_count() == 1, "the grave is still there");
    P.yaw = 0;                                             /* facing +x: the grave is 4 blocks ahead */
    CHECK(where() && !strcmp(wa, "YOUR GRAVE: 4 BLOCKS") && !strcmp(wb, "AHEAD"), "which way: %s / %s", wa, wb);
    P.yaw = PI_F / 2;                                      /* facing +z: it is on the left */
    CHECK(where() && !strcmp(wb, "TO YOUR LEFT"), "which way: %s", wb);
    P.yaw = PI_F;
    CHECK(where() && !strcmp(wb, "BEHIND"), "which way: %s", wb);
    P.yaw = -PI_F / 4;                                     /* facing between +x and -z: +x is ahead, to the right */
    CHECK(where() && !strcmp(wb, "AHEAD, RIGHT"), "which way: %s", wb);
    press(BTN_START);
    CHECK(scr == SC_PAUSE, "paused (the grave's way shows there)");
    idle(2); shot("pause-grave");
    press(BTN_A);                                          /* RESUME */
    CHECK(scr == SC_PLAY, "resumed");

    /* ---------- the grave seen from near, by day and by night ---------- */
    stand((float)Gx - 2.5f, (float)fy, (float)Gz + 0.5f);
    idle(1);
    aim_at((float)Gx + 0.5f, (float)fy + 0.5f, (float)Gz + 0.5f);
    idle(2); shot("grave-day");
    M.tod = LK_DAY_LEN * 7 / 10; idle(2); shot("grave-night");
    M.tod = LK_DAY_LEN / 4; idle(1);

    /* ---------- breaking it: one press, no digging, no wear, all back in its own slots ---------- */
    P.inv[1] = (slot_t){I_PICK1, 1, 20};                   /* picked up on the way: in a slot the kit does not use */
    P.sel = 1;
    int bx, by, bz;
    aim_at((float)Gx + 0.5f, (float)fy + 0.5f, (float)Gz + 0.5f);
    CHECK(aimed(&bx, &by, &bz) == GRAVE && bx == Gx && by == fy && bz == Gz, "aiming at the grave");
    step(BTN_R, 0, 0);
    CHECK(get(Gx, fy, Gz) == AIR && grave_count() == 0, "opened on the first frame of the press");
    step(0, 0, 0);
    CHECK(P.inv[1].id == I_PICK1 && P.inv[1].dur == 20, "the tool in hand did not wear (%d)", P.inv[1].dur);
    P.inv[1] = (slot_t){0, 0, 0};
    CHECK(same_inv(P.inv, kit), "each thing in its own slot, the pickaxe still worn (dur %d)", P.inv[0].dur);
    CHECK(nedits == edits0, "the cell kept its old edit, nothing more (%d, was %d)", nedits, edits0);

    /* ---------- on ground nobody changed: the grave takes an edit and gives it back ---------- */
    int ux = 0, uy = 0, uz = 0;
    for (int x = ox + 3; x < ox + WIN - 3 && !uy; x++)
        for (int z = oz + 3; z < oz + WIN - 3 && !uy; z++) {
            if (x >= px - 6 && x <= px + 11 && z >= pz - 8 && z <= pz + 8) continue;
            int y = colh_at(x, z);
            if (y > SEA && y + 3 < BUILD_TOP && get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID) &&
                !edit_find(x, y, z)) { ux = x; uy = y; uz = z; }
        }
    CHECK(uy > 0, "found untouched ground");
    edits0 = nedits;
    give_kit();
    die_at((float)ux + 0.5f, (float)uy, (float)uz + 0.5f, true);
    CHECK(get(ux, uy, uz) == GRAVE && nedits == edits0 + 1 && !newest()->edit, "a grave on untouched ground: one edit (%d, was %d)", nedits, edits0);
    stand((float)ux - 1.5f, (float)uy, (float)uz + 0.5f);
    idle(1);
    aim_at((float)ux + 0.5f, (float)uy + 0.5f, (float)uz + 0.5f);
    press(BTN_L);                                          /* the use button opens it too */
    CHECK(get(ux, uy, uz) == AIR && grave_count() == 0 && nedits == edits0, "opened with use: the edit is gone again (%d, was %d)", nedits, edits0);
    CHECK(same_inv(P.inv, kit), "all back");

    /* ---------- it does not fit: what fits comes back, the rest waits; held break does not repeat ---------- */
    give_kit();
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, true);
    g = newest();
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){DIRT, 64, 0};   /* came back with a full bag */
    P.inv[3] = (slot_t){COBBLE, 60, 0};                    /* room for 4 cobblestone on a stack */
    stand((float)Gx - 1.5f, (float)fy, (float)Gz + 0.5f);
    idle(1);
    aim_at((float)Gx + 0.5f, (float)fy + 0.5f, (float)Gz + 0.5f);
    step(BTN_R, 0, 0);
    CHECK(get(Gx, fy, Gz) == GRAVE && grave_count() == 1, "full bag: the grave stays");
    CHECK(P.inv[3].n == 64 && g->inv[3].n == 36, "the 4 that fit came out (stack %d, left %d)", P.inv[3].n, g->inv[3].n);
    CHECK(items_in(g->inv) == 36 + 1 + 5 + 3 + 1, "nothing else moved or vanished (%d)", items_in(g->inv));
    P.inv[10] = (slot_t){0, 0, 0}; P.inv[0] = (slot_t){0, 0, 0};   /* trashed two stacks, break still held */
    hotbar_forget(0);                                      /* (trashed in the inventory: slot 0 stays empty, no refill) */
    for (int i = 0; i < 20; i++) step(BTN_R, 0, 0);
    CHECK(g->inv[0].n == 1 && g->inv[8].n == 5, "held break does not open it again (no toast spam)");
    step(0, 0, 0);
    step(BTN_R, 0, 0); step(0, 0, 0);
    CHECK(P.inv[0].id == I_PICK2 && P.inv[0].dur == 37, "pressed again: the pickaxe to its own slot 0, still worn");
    CHECK(grave_count() == 1 && g->inv[0].n == 0 && items_in(g->inv) == 5 + 3 + 1 && P.inv[10].id == COBBLE && P.inv[10].n == 36,
          "the cobblestone into the other free slot (left %d)", items_in(g->inv));
    for (int i = 0; i < INV_N; i++) if (P.inv[i].id == DIRT) P.inv[i] = (slot_t){0, 0, 0};
    press(BTN_R);
    CHECK(grave_count() == 0 && get(Gx, fy, Gz) == AIR, "room made: the grave is gone");
    CHECK(inv_count(COBBLE) == 40 + 60 && inv_count(TORCH) == 5 && inv_count(I_IRON) == 3 && inv_count(I_SWORD1) == 1 && inv_count(I_PICK2) == 1,
          "every last thing came back (cobble %d)", inv_count(COBBLE));

    /* ---------- dying again and again: graves are kept, up to three ---------- */
    memset(P.inv, 0, sizeof P.inv);
    P.inv[0] = (slot_t){SAND, 7, 0};
    die_at((float)px + 2.5f, (float)fy, (float)pz + 3.5f, false);
    CHECK(grave_count() == 1, "grave 1");
    press(BTN_A);
    die_at((float)px + 2.5f, (float)fy, (float)pz - 2.5f, false);   /* nothing on you: no grave */
    CHECK(grave_count() == 1 && strstr(death_line(0), "NOTHING"), "empty-handed: no new grave (%s)", death_line(0));
    press(BTN_A);
    P.inv[1] = (slot_t){GLASS, 2, 0};
    die_at((float)px + 2.5f, (float)fy, (float)pz - 2.5f, false);
    CHECK(grave_count() == 2 && get(px + 2, fy, pz + 3) == GRAVE && get(px + 2, fy, pz - 3) == GRAVE, "grave 2, grave 1 kept");
    CHECK(!strcmp(death_line(1), "YOU HAVE 2 GRAVES TO VISIT"), "says how many (%s)", death_line(1));
    press(BTN_A);
    P.inv[2] = (slot_t){BRICKS, 3, 0};
    die_at((float)px + 6.5f, (float)fy, (float)pz + 0.5f, true);
    CHECK(grave_count() == 3 && graves[0].inv[0].id == SAND && graves[1].inv[1].id == GLASS && graves[2].inv[2].id == BRICKS, "three graves, oldest first");
    P.yaw = 0;
    CHECK(where() && !strcmp(wa, "NEAREST OF 3 GRAVES: 4 BLOCKS") && !strcmp(wb, "AHEAD, RIGHT"), "the hint names the nearest: %s / %s", wa, wb);
    toast_clear(); toast("NEAREST OF 3 GRAVES: 30000 BLOCKS", "BEHIND, RIGHT, 50 DOWN");   /* the longest a hint gets */
    idle(2); shot("hint-longest");
    toast_clear();

    /* open the middle one: the others stay, oldest first */
    stand((float)px + 2.5f, (float)fy, (float)pz - 0.5f);
    idle(1);
    aim_at((float)px + 2.5f, (float)fy + 0.5f, (float)pz - 2.5f);
    press(BTN_R);
    CHECK(grave_count() == 2 && graves[0].inv[0].id == SAND && graves[1].inv[2].id == BRICKS && inv_count(GLASS) == 2, "opened the middle grave");
    no_graves();

    /* a fourth: the oldest one's things move into the new grave, nothing lost */
    for (int k = 0; k < 3; k++) {
        memset(P.inv, 0, sizeof P.inv);
        P.inv[k] = (slot_t){(uint8_t)(PAINT0 + k), (uint8_t)(10 + k), 0};
        die_at((float)px + 1.5f + 2 * k, (float)fy, (float)pz + 4.5f, true);
    }
    int o0x = graves[0].x, o0y = graves[0].y, o0z = graves[0].z, total = all_items();
    memset(P.inv, 0, sizeof P.inv);
    P.inv[5] = (slot_t){I_COAL, 4, 0};
    total += 4;
    die_at((float)px + 1.5f, (float)fy, (float)pz - 4.5f, false);
    g = newest();
    CHECK(grave_count() == 3 && get(o0x, o0y, o0z) == AIR, "still three graves, the oldest is gone");
    CHECK(g->inv[5].id == I_COAL && g->inv[0].id == PAINT0 && g->inv[0].n == 10, "the new grave holds yours and the oldest one's things");
    CHECK(all_items() == total, "nothing lost (%d, want %d)", all_items(), total);
    CHECK(strstr(death_line(1), "OLDEST") && !death_line(2)[0], "and says so (%s)", death_line(1));
    press(BTN_A);
    no_graves();

    /* a fourth that does not fit in one grave: what is left stays on you */
    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){(uint8_t)(I_PICK1 + i % 3), 1, (uint16_t)(5 + i)};   /* 36 tools: no stacking */
        die_at((float)px + 1.5f + 2 * k, (float)fy, (float)pz + 4.5f, true);
    }
    total = all_items() + 36;
    for (int i = 0; i < INV_N; i++) P.inv[i] = (slot_t){I_SWORD1, 1, 9};
    die_at((float)px + 1.5f, (float)fy, (float)pz - 4.5f, false);
    CHECK(grave_count() == 3 && all_items() == total && items_in(P.inv) == 36, "full graves: the oldest one's 36 stay on you (%d on you)", items_in(P.inv));
    CHECK(strstr(death_line(2), "DID NOT FIT"), "and says so (%s)", death_line(2));
    press(BTN_A);
    no_graves();
    memset(P.inv, 0, sizeof P.inv);

    /* ---------- in the air: it lands on the ground ---------- */
    P.inv[4] = (slot_t){BRICKS, 3, 0};
    die_at((float)Gx + 0.5f, (float)fy + 3.4f, (float)Gz - 2.5f, true);
    CHECK(get(Gx, fy, Gz - 3) == GRAVE && newest()->y == fy, "died mid-jump: the grave is on the floor (y %d, floor %d)", newest()->y, fy);
    no_graves();

    /* ---------- drowned, 3 and 8 deep: it floats up to the surface ---------- */
    int wx = px + 7, wz = pz + 3;                          /* a well by the wall */
    for (int y = fy - 8; y < fy; y++) set_block(wx, y, wz, WATER);
    set_block(wx, fy - 9, wz, STONE);
    for (int depth = 3; depth <= 8; depth += 5) {
        P.inv[6] = (slot_t){I_COAL, 9, 0};
        die_at((float)wx + 0.5f, (float)(fy - depth), (float)wz + 0.5f, false);
        g = newest();
        CHECK(grave_count() == 1 && g->x == wx && g->z == wz && g->y == fy && get(wx, fy - 1, wz) == WATER,
              "drowned %d deep: the grave is on the water (y %d, surface %d)", depth, g->y, fy);
        press(BTN_A);
        no_graves();
    }

    /* ---------- a torch where you stand: never destroyed, the grave goes beside it ---------- */
    int tx = px + 6, tz = pz - 3;
    set_block(tx, fy, tz, TORCH);
    P.inv[7] = (slot_t){I_APPLE, 2, 0};
    die_at((float)tx + 0.5f, (float)fy, (float)tz + 0.5f, true);
    g = newest();
    CHECK(get(tx, fy, tz) == TORCH && grave_count() == 1 && g->y == fy && abs(g->x - tx) + abs(g->z - tz) == 1, "the torch stays, the grave is next to it (%d %d)", g->x - tx, g->z - tz);
    set_block(tx, fy, tz, AIR);
    no_graves();

    /* ---------- a creature in the way: the grave does not shut it in ---------- */
    mobs_clear();
    mobs[0] = (mob_t){.type = MOB_BUNNY, .hp = 10};
    mobs[0].x = (float)px + 2.5f; mobs[0].y = (float)fy; mobs[0].z = (float)pz - 3.5f;
    P.inv[7] = (slot_t){I_APPLE, 1, 0};
    stand((float)px + 2.5f, (float)fy, (float)pz - 3.5f);
    kill();
    CHECK(grave_count() == 1 && !(newest()->x == px + 2 && newest()->z == pz - 4 && newest()->y == fy), "not in the bunny's cell");
    CHECK(!box_blocked(mobs[0].x, mobs[0].y, mobs[0].z, 0.3f, 0.6f), "the bunny is free");
    press(BTN_A);
    mobs_clear();
    no_graves();

    /* ---------- a torch on the grave falls when it opens ---------- */
    P.inv[7] = (slot_t){I_APPLE, 1, 0};
    die_at((float)px + 2.5f, (float)fy, (float)pz + 1.5f, true);   /* open ground: no wall for the torch to hang on */
    int hx = newest()->x, hy = newest()->y, hz = newest()->z;
    CHECK(grave_count() == 1 && hx == px + 2 && hz == pz + 1, "a grave in the open");
    set_block(hx, hy + 1, hz, TORCH);
    stand((float)hx - 1.5f, (float)fy, (float)hz + 0.5f);
    idle(1);
    aim_at((float)hx + 0.5f, (float)hy + 0.5f, (float)hz + 0.5f);
    press(BTN_R);
    CHECK(grave_count() == 0 && get(hx, hy, hz) == AIR && get(hx, hy + 1, hz) == AIR && inv_count(TORCH) == 1 && inv_count(I_APPLE) == 1,
          "the torch fell with it (torches %d)", inv_count(TORCH));
    memset(P.inv, 0, sizeof P.inv);

    /* ---------- water flows around a grave ---------- */
    P.inv[0] = (slot_t){I_STICK, 4, 0};
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, true);
    set_block(Gx + 1, fy, Gz, WATER);
    idle(300);
    CHECK(get(Gx, fy, Gz) == GRAVE && grave_count() == 1 && get(Gx, fy, Gz + 1) == WATER, "the water went around the grave");
    set_block(Gx + 1, fy, Gz, AIR);
    idle(300);

    /* ---------- dying at the spawn point: the grave goes beside it, you come back on your feet ---------- */
    no_graves();
    give_kit();
    die_at(M.sx, M.sy, M.sz, false);
    g = newest();
    CHECK(grave_count() == 1 && !(g->x == ffloor(M.sx) && g->z == ffloor(M.sz)) && abs(g->x - ffloor(M.sx)) + abs(g->z - ffloor(M.sz)) == 1,
          "the grave is next to the spawn point, not on it (%d %d)", g->x - ffloor(M.sx), g->z - ffloor(M.sz));
    press(BTN_A);
    CHECK(fabsf(P.y - M.sy) < 1e-3f && !box_blocked(P.x, P.y, P.z, 0.3f, 1.75f), "respawned standing at spawn (y %.2f)", P.y);
    CHECK(where() && !strcmp(wa, "YOUR GRAVE IS RIGHT HERE") && !wb[0], "right here: %s", wa);
    idle(5);

    /* ---------- sealed in, a room behind the wall: never through the wall; a way round: there ---------- */
    no_graves();
    int cx = px - 12, cy = fy + 8, cz = pz - 12;
    for (int x = cx - 5; x <= cx + 5; x++)
        for (int z = cz - 5; z <= cz + 5; z++)
            for (int y = cy - 5; y <= cy + 5; y++) set_block(x, y, z, STONE);
    set_block(cx, cy, cz, TORCH); set_block(cx, cy + 1, cz, AIR);       /* the pocket you are in: a torch at your feet */
    set_block(cx + 2, cy, cz, AIR); set_block(cx + 2, cy + 1, cz, AIR); /* a room behind one block of stone */
    give_kit();
    die_at((float)cx + 0.5f, (float)cy, (float)cz + 0.5f, false);
    CHECK(grave_count() == 0 && get(cx + 2, cy, cz) == AIR && same_inv(P.inv, kit) && strstr(death_line(0), "NO ROOM"),
          "sealed in: no grave behind the wall, you keep it all (%s)", death_line(0));
    press(BTN_A);
    set_block(cx, cy, cz + 1, TORCH); set_block(cx + 1, cy, cz + 1, TORCH);   /* a way round, lit, no room on it */
    set_block(cx + 2, cy, cz + 1, AIR);
    die_at((float)cx + 0.5f, (float)cy, (float)cz + 0.5f, false);
    g = newest();
    CHECK(grave_count() == 1 && g->x == cx + 2 && g->y == cy, "the grave went round to the room (%d %d %d)", g->x - cx, g->y - cy, g->z - cz);
    press(BTN_A);
    no_graves();

    /* ---------- boxed in: the old graves stay as they are ---------- */
    memset(P.inv, 0, sizeof P.inv);
    P.inv[3] = (slot_t){LAMP, 2, 0};
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, true);
    slot_t og[INV_N];
    memcpy(og, graves[0].inv, sizeof og);
    set_block(cx + 2, cy, cz + 1, STONE);                  /* sealed again */
    give_kit();
    die_at((float)cx + 0.5f, (float)cy, (float)cz + 0.5f, false);
    CHECK(same_inv(P.inv, kit) && grave_count() == 1 && same_inv(graves[0].inv, og), "no room: you keep it all, the old grave is untouched");
    press(BTN_A);

    /* ---------- the world's edge: never past the border ---------- */
    no_graves();
    {
        int ex = BORDER_XZ - 1, ez = 0;
        stand((float)ex + 0.5f, 40.0f, 0.5f);
        world_load(P.x, P.z);
        for (int x = ex - 3; x <= ex + 3; x++)
            for (int z = ez - 3; z <= ez + 3; z++) {
                set_block(x, 39, z, STONE);
                for (int y = 40; y <= 43; y++) set_block(x, y, z, AIR);
            }
        set_block(ex, 40, ez, TORCH);
        set_block(ex - 1, 40, ez, STONE); set_block(ex, 40, ez - 1, STONE); set_block(ex, 40, ez + 1, STONE);
        give_kit();
        die_at((float)ex + 0.5f, 40.0f, 0.5f, false);
        CHECK(grave_count() == 0 || newest()->x < BORDER_XZ, "the grave is inside the border (x %d)", newest()->x);
        press(BTN_A);
        no_graves();
    }

    /* ---------- save and load: the graves and what is in them come back ---------- */
    memset(P.inv, 0, sizeof P.inv);
    P.inv[0] = (slot_t){I_BREAD, 2, 0};
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, true);
    P.inv[0] = (slot_t){I_WHEAT, 6, 0};
    die_at((float)px + 6.5f, (float)fy, (float)pz + 0.5f, true);
    grave_t keep[MAX_GRAVES];
    memcpy(keep, graves, sizeof keep);
    CHECK(save_world(1), "saved");
    start_world(1, -1);
    idle(3);
    CHECK(grave_count() == 2 && !memcmp(keep, graves, sizeof keep) && get(keep[0].x, keep[0].y, keep[0].z) == GRAVE &&
          get(keep[1].x, keep[1].y, keep[1].z) == GRAVE, "the graves after a reload");
    CHECK(get(px, fy - 1, pz) == STONE, "the yard after a reload");

    /* an older save (nothing after the edits) still loads, without graves */
    CHECK(save_world(1), "saved again");
    svc_len[1] -= sizeof graves + guide_size() + lands_size() + sky_size() + keeps_size() + siege_size() + marches_size() + dark_size() + guards_size();
    start_world(1, -1);
    idle(3);
    CHECK(scr == SC_PLAY && in_world && grave_count() == 0 && get(px, fy - 1, pz) == STONE, "an older save loads (no graves in it)");
    for (int i = 0; i < 2; i++) set_block(keep[i].x, keep[i].y, keep[i].z, AIR);

    /* saved on the death screen (the play-time limit came then): back alive at the spawn point */
    give_kit();
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, false);
    CHECK(scr == SC_DEAD && save_world(1), "saved while dead");
    start_world(1, -1);
    idle(3);
    CHECK(P.hp == 20 && fabsf(P.x - M.sx) < 0.01f && fabsf(P.z - M.sz) < 0.01f && grave_count() == 1 && same_inv(graves[0].inv, kit),
          "loaded alive at spawn, the grave kept (hp %d)", P.hp);

    /* ---------- far away: a fourth grave clears the oldest outside the window ---------- */
    P.inv[1] = (slot_t){GLASS, 1, 0};
    die_at((float)px + 2.5f, (float)fy, (float)pz + 3.5f, true);
    P.inv[1] = (slot_t){GLASS, 1, 0};
    die_at((float)px + 2.5f, (float)fy, (float)pz - 3.5f, true);
    int fgx = graves[0].x, fgy = graves[0].y, fgz = graves[0].z;
    bool had = graves[0].edit;
    stand((float)px + 300.5f, (float)WH - 10, (float)pz + 0.5f);
    world_load(P.x, P.z);
    stand(P.x, (float)colh_at(px + 300, pz), P.z);
    idle(5);
    CHECK(!in_window(fgx, fgz), "the oldest grave is out of the window");
    total = all_items() + 4;
    P.inv[9] = (slot_t){I_WHEAT, 4, 0};
    die_at(P.x, P.y, P.z, false);
    CHECK(grave_count() == 3 && !(graves[0].x == fgx && graves[0].z == fgz) && all_items() == total, "the far grave took the oldest one's things");
    CHECK(!edit_find(fgx, fgy, fgz) || had, "the oldest grave's edit is gone (it had none before)");
    press(BTN_A);                                          /* back at spawn: the old cell is air */
    CHECK(get(fgx, fgy, fgz) == AIR, "the oldest grave is gone when you get back (%d)", get(fgx, fgy, fgz));
    P.yaw = 0;
    CHECK(where() && strstr(wa, "NEAREST OF 3 GRAVES"), "the hint: %s / %s", wa, wb);

    /* ---------- the parents chose KEEP ITEMS: nothing dropped ---------- */
    no_graves();
    S.keep_items = 1;
    give_kit();
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, false);
    CHECK(same_inv(P.inv, kit) && grave_count() == 0 && strstr(death_line(0), "KEEP"), "KEEP ITEMS: everything stays on you");
    press(BTN_A);
    S.keep_items = 0;
    menu_open(SC_PARENT, 0);                               /* the switch in the parents' screen (as after the PIN) */
    int before = S.keep_items;
    press(BTN_DOWN);                                       /* ON DEATH */
    idle(2); shot("parents");
    press(BTN_A);
    CHECK(S.keep_items == !before, "ON DEATH toggles (%d)", S.keep_items);
    press(BTN_A);
    CHECK(S.keep_items == before, "and back");
    scr = SC_PLAY;
    idle(2);

    /* ---------- the race and creative keep everything ---------- */
    start_world(-1, MODE_DAILY);
    idle(3);
    give_kit();
    kill();
    CHECK(scr == SC_DEAD && same_inv(P.inv, kit) && grave_count() == 0 && strstr(death_line(1), "RACE"), "the race: you keep it all");
    press(BTN_A);
    start_world(2, MODE_CREATIVE);
    idle(3);
    kill();
    CHECK(scr == SC_PLAY && P.hp == 20 && grave_count() == 0, "creative: no death, no grave");

    /* ---------- a full edit table: the grave uses a cell that has an edit, or you keep it all ---------- */
    start_world(1, -1);
    idle(3);
    no_graves();
    stand((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f);
    idle(2);
    for (int y = WH - 1; y > WH - 9; y--)                  /* 8 layers of the window: more cells than the cap */
        for (int x = ox; x < ox + WIN && nedits < (LK_EDIT_CAP - EDIT_SPARE); x++)
            for (int z = oz; z < oz + WIN && nedits < (LK_EDIT_CAP - EDIT_SPARE); z++)
                if (!edit_find(x, y, z)) set_block(x, y, z, AIR);
    CHECK(nedits == (LK_EDIT_CAP - EDIT_SPARE), "edit table full (%d)", nedits);
    give_kit();
    die_at((float)Gx + 0.5f, (float)fy, (float)Gz + 0.5f, false);
    CHECK(nedits == (LK_EDIT_CAP - EDIT_SPARE) && grave_count() == 1 && newest()->edit && get(newest()->x, newest()->y, newest()->z) == GRAVE,
          "full: the grave went into a dug-out cell");
    press(BTN_A);

    printf("grave: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
