/*
 * hal_doors.c - test host for the LIGHTKEEP game's doors: builds a walled stone yard,
 * then places, aims at, walks into, opens, closes, breaks, undermines, pairs,
 * floods, lights, saves and reloads doors through the real input path, and
 * checks the rules that door bugs in other games broke: both halves always
 * together, one drop, no flapping, no closing onto someone, no building into
 * a doorway, a full edit table never leaves half a door. Every frame is also
 * checked like the selftest (dirty-rect LCD == full render).
 *
 * usage: build/doors [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots of the doors)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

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
    input_t in = {held, 0, lx, ly, 0, 0, 0, 0};
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0, 0, 0); }

static void aim_at(float x, float y, float z)
{
    float dx = x - P.x, dz = z - P.z, dy = y - (P.y + 1.6f + P.bob_y);
    P.yaw = atan2f(dz, dx);
    P.pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

static void stand(float x, float y, float z) { P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; }

static int aimed(int *x, int *y, int *z)
{
    hit_t h;
    pick(5.0f, &h);
    *x = h.x; *y = h.y; *z = h.z;
    return h.b;
}

static void hold(slot_t s) { P.inv[P.sel] = s; }
static int doors_held(void) { return inv_count(DOOR); }

static bool both(int x, int y, int z, int s)    /* a whole door, lower half at y, both halves in state s */
{
    return get(x, y, z) == DOOR && get(x, y + 1, z) == DOOR && get(x, y + 2, z) != DOOR && get(x, y - 1, z) != DOOR &&
           door_state(x, y, z) == s && door_state(x, y + 1, z) == s;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    runner_init();
    idle(3);
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;                 /* no Glooms coming to watch */
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(5);

    /* ---------- the block codes: every id survives a cell, light stays where it can live ---------- */
    for (int id = 0; id < NBLOCK; id++) {
        uint8_t c = cell_of(id);
        CHECK(cell_id(c) == id, "cell_id(cell_of(%d)) = %d", id, cell_id(c));
        bool lit = (c & BM) <= DCODE;           /* a direct code (COBBLE and BLOOM swap theirs: lightkeep.h) */
        if (lit && id == LOG) {                 /* solid and opaque: its bits are a wild tree's branch instead */
            CHECK(cell_id(c | 5 << LSH) == LOG && cell_light(c | 5 << LSH) == 0 && branch_r(c | 5 << LSH) == 5, "a log's bits its branch");
            CHECK(code_flags(c) == bflag[id], "id %d raw flags", id);
        } else if (lit) {
            CHECK(cell_id(c | 5 << LSH) == id && cell_light(c | 5 << LSH) == 5, "id %d keeps light", id);
            CHECK(code_flags(c) == bflag[id], "id %d raw flags", id);
        } else {
            CHECK(cell_light(c) == 0, "paged id %d has no light", id);
            /* solid opaque to the cell map; a light or a glow is seen only by id (shading, the edit table's light sources) */
            CHECK((bflag[id] & ~(F_LIGHT | F_GLOW)) == (F_SOLID | F_OPAQUE) && code_flags(c) == (F_SOLID | F_OPAQUE),
                  "paged id %d must be plain solid opaque", id);
        }
    }

    /* ---------- the yard: stone floor at fy - 1, open above, a stone ring around ---------- */
    int px = ffloor(P.x), pz = ffloor(P.z), fy = ffloor(P.y) + 1;
    for (int x = px - 4; x <= px + 7; x++)
        for (int z = pz - 5; z <= pz + 5; z++) {
            bool ring = x == px - 4 || x == px + 7 || z == pz - 5 || z == pz + 5;
            set_block(x, fy - 2, z, STONE);
            set_block(x, fy - 1, z, STONE);
            for (int y = fy; y <= fy + 5; y++) set_block(x, y, z, ring && y <= fy + 2 ? STONE : AIR);
        }
    mobs_clear();
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f);
    idle(5);
    CHECK(P.on_ground && fabsf(P.y - (float)fy) < 1e-3f, "standing on the yard (y %.3f, want %d)", P.y, fy);

    int bx, by, bz, Dx = px + 2, Dz = pz;    /* D: the door's cell */

    /* ---------- placing: two cells, closed toward the player, hinged on the player's left ---------- */
    hold((slot_t){DOOR, 3, 0});
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz + 0.5f);
    CHECK(aimed(&bx, &by, &bz) == STONE && bx == Dx && by == fy - 1 && bz == Dz, "aiming at the floor under D");
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 1 | 1 << 2), "placed: both halves, -x side, hinge -z (state %d/%d)", door_state(Dx, fy, Dz), door_state(Dx, fy + 1, Dz));
    CHECK(doors_held() == 2, "one door used (%d left)", doors_held());
    P.pitch = 0.1f; idle(2); shot("door-closed");

    /* a second door into the same doorway: the floor is behind the door now, so the ray hits the door */
    aim_at((float)Dx + 0.1f, (float)fy + 0.3f, (float)Dz + 0.5f);
    CHECK(aimed(&bx, &by, &bz) == DOOR && bx == Dx && by == fy, "the crosshair hits the lower half");
    int before = nedits;
    P.inv[P.sel] = (slot_t){DOOR, 2, 0};
    step(BTN_L | BTN_SNEAK, 0, 0); step(0, 0, 0);       /* sneak + item: place against it, not open it */
    CHECK(both(Dx, fy, Dz, 5) && doors_held() == 2 && nedits == before, "nothing goes against or into a door");
    hold((slot_t){COBBLE, 5, 0});
    step(BTN_L | BTN_SNEAK, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5) && inv_count(COBBLE) == 5 && get(Dx - 1, fy, Dz) == AIR, "no block in front of the door from its face");
    hold((slot_t){DOOR, 2, 0});

    /* ---------- aiming: rays stop on the slab, not on the cell ---------- */
    aim_at((float)Dx + 0.05f, (float)fy + 1.5f, (float)Dz + 0.5f);
    CHECK(aimed(&bx, &by, &bz) == DOOR && bx == Dx && by == fy + 1, "the crosshair hits the upper half");
    hit_t h;
    pick(5.0f, &h);
    CHECK(h.side == 0 && fabsf((float)h.t / ONE * fcos(P.pitch) - ((float)Dx - P.x)) < 0.02f, "hit on the slab's face at x = D");

    /* ---------- walking into it: stopped by the slab, no auto-jump onto a 2-high door ---------- */
    P.pitch = 0; P.yaw = 0;
    for (int i = 0; i < 60; i++) step(0, 0, 127);
    CHECK(P.x > (float)Dx - 0.4f && P.x <= (float)Dx - 0.3f + 1e-3f, "stopped flush at the closed door (x %.3f, door %d)", P.x, Dx);
    CHECK(fabsf(P.y - (float)fy) < 1e-3f, "no jump onto the door (y %.3f)", P.y);
    CHECK(box_blocked((float)Dx + 0.1f, (float)fy, (float)Dz + 0.5f, 0.3f, 1.8f), "a Gloom's body is stopped by the closed door");

    /* ---------- opening: once per press, both halves together ---------- */
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f);
    aim_at((float)Dx + 0.05f, (float)fy + 1.0f, (float)Dz + 0.5f);
    for (int i = 0; i < 40; i++) step(BTN_L, 0, 0);    /* held: the use repeat would flap it */
    step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5 | DOOR_OPEN), "opened once while held (state %d)", door_state(Dx, fy, Dz));
    CHECK(doors_held() == 2, "opening used no door");
    P.pitch = 0.1f; idle(2); shot("door-open");

    /* ---------- walking through the open door ---------- */
    P.pitch = 0; P.yaw = 0;
    for (int i = 0; i < 40; i++) step(0, 0, 127);
    CHECK(P.x > (float)Dx + 1.0f, "walked through the open door (x %.3f)", P.x);
    CHECK(!box_blocked((float)Dx + 0.5f, (float)fy, (float)Dz + 0.5f, 0.3f, 1.8f), "a Gloom fits through the open door");
    CHECK(!box_blocked((float)Dx + 0.5f, (float)fy, (float)Dz + 0.59f, 0.4f, 0.8f), "a Boar fits through the open door");

    /* ---------- closing onto the player: refused ---------- */
    stand((float)Dx + 0.1f, (float)fy, (float)Dz + 0.5f);    /* in the doorway, where the closed slab goes */
    idle(1);
    aim_at((float)Dx + 0.5f, (float)fy + 1.0f, (float)Dz + 0.1f);
    CHECK(aimed(&bx, &by, &bz) == DOOR, "from inside, aiming at the open door");
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5 | DOOR_OPEN), "not closed onto the player (state %d)", door_state(Dx, fy, Dz));
    CHECK(!box_blocked(P.x, P.y, P.z, 0.3f, 1.75f), "the player is not inside the door");
    shot("in-doorway");

    /* ---------- closing onto a creature: refused; once it is gone: closed ---------- */
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f);
    idle(1);
    mobs_clear();
    mobs[0] = (mob_t){.type = MOB_BUNNY, .hp = 10};
    mobs[0].x = (float)Dx + 0.1f; mobs[0].y = (float)fy; mobs[0].z = (float)Dz + 0.8f;
    aim_at((float)Dx + 0.9f, (float)fy + 1.0f, (float)Dz + 0.05f);
    CHECK(aimed(&bx, &by, &bz) == DOOR, "aiming at the open door from outside");
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5 | DOOR_OPEN), "not closed onto the bunny");
    mobs_clear();
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5), "closed once the doorway is clear (state %d)", door_state(Dx, fy, Dz));

    /* ---------- closing onto a pet: it steps out, to the player's side, and the door closes ---------- */
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5 | DOOR_OPEN), "open again");
    mobs[0] = (mob_t){.type = MOB_BUNNY, .hp = 10, .pet = 1};
    mobs[0].x = (float)Dx + 0.1f; mobs[0].y = (float)fy; mobs[0].z = (float)Dz + 0.5f;
    float b5[4];
    door_box(5, b5);
    CHECK(mobs_in_box((float)Dx + b5[0], (float)fy, (float)Dz + b5[2], (float)Dx + b5[1], (float)fy + 2, (float)Dz + b5[3]),
          "the pet stands where the closed door goes");
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5), "closed onto the pet anyway (state %d)", door_state(Dx, fy, Dz));
    CHECK(!mobs_in_box((float)Dx + b5[0], (float)fy, (float)Dz + b5[2], (float)Dx + b5[1], (float)fy + 2, (float)Dz + b5[3]),
          "the pet is out of the door");
    float mid = (float)Dx + (b5[0] + b5[1]) * 0.5f;          /* state 5's slab is thin across x */
    CHECK((mobs[0].x < mid) == (P.x < mid), "the pet is on the player's side (pet x %.2f, player x %.2f, door %.2f)", mobs[0].x, P.x, mid);
    mobs_clear();

    /* ---------- breaking the upper half: both go, one door comes back ---------- */
    aim_at((float)Dx + 0.05f, (float)fy + 1.5f, (float)Dz + 0.5f);
    for (int i = 0; i < 400 && get(Dx, fy + 1, Dz) == DOOR; i++) step(BTN_R, 0, 0);
    step(0, 0, 0);
    CHECK(get(Dx, fy, Dz) == AIR && get(Dx, fy + 1, Dz) == AIR, "breaking the upper half took both");
    CHECK(doors_held() == 3, "one door back, not two (%d)", doors_held());

    /* ---------- breaking the lower half ---------- */
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz + 0.5f);
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5) && doors_held() == 2, "placed again");
    aim_at((float)Dx + 0.05f, (float)fy + 0.5f, (float)Dz + 0.5f);
    for (int i = 0; i < 400 && get(Dx, fy, Dz) == DOOR; i++) step(BTN_R, 0, 0);
    step(0, 0, 0);
    CHECK(get(Dx, fy, Dz) == AIR && get(Dx, fy + 1, Dz) == AIR && doors_held() == 3, "breaking the lower half: both, one door (%d)", doors_held());

    /* ---------- the floor under it breaks: the door comes off whole, once ---------- */
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz + 0.5f);
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5), "placed for the floor test");
    set_block(Dx - 1, fy - 1, Dz, AIR);                    /* a pit: the floor block's side shows */
    hold((slot_t){I_PICK2, 1, (uint16_t)tool_max(I_PICK2)});   /* in place of the doors */
    int had = doors_held();
    aim_at((float)Dx + 0.01f, (float)fy - 0.5f, (float)Dz + 0.5f);
    CHECK(aimed(&bx, &by, &bz) == STONE && bx == Dx && by == fy - 1, "aiming at the floor block under the door");
    for (int i = 0; i < 400 && get(Dx, fy - 1, Dz) == STONE; i++) step(BTN_R, 0, 0);
    step(0, 0, 0);
    CHECK(get(Dx, fy - 1, Dz) == AIR, "the floor block broke");
    CHECK(get(Dx, fy, Dz) == AIR && get(Dx, fy + 1, Dz) == AIR, "the door came off with its floor");
    CHECK(doors_held() == had + 1, "one door from it (%d, had %d)", doors_held(), had);
    set_block(Dx, fy - 1, Dz, STONE); set_block(Dx - 1, fy - 1, Dz, STONE);

    /* ---------- double doors: one placed on the free side of another hinges the other way ---------- */
    hold((slot_t){DOOR, 3, 0});
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz + 0.5f);
    step(BTN_L, 0, 0); step(0, 0, 0);
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz + 1.5f);
    step(BTN_L, 0, 0); step(0, 0, 0);
    CHECK(both(Dx, fy, Dz, 5) && both(Dx, fy, Dz + 1, 1), "a pair: hinges on the outer sides (states %d, %d)",
          door_state(Dx, fy, Dz), door_state(Dx, fy, Dz + 1));
    CHECK(door_side(5 | DOOR_OPEN) == 3 && door_side(1 | DOOR_OPEN) == 2, "they open apart");
    stand((float)px - 1.5f, (float)fy, (float)pz + 1.0f); P.yaw = 0; P.pitch = 0.05f; idle(2); shot("double-closed");
    door_set_state(Dx, fy, Dz, 5 | DOOR_OPEN); door_set_state(Dx, fy, Dz + 1, 1 | DOOR_OPEN); idle(2); shot("double-open");
    M.tod = LK_DAY_LEN * 7 / 10; set_block(Dx + 2, fy + 1, Dz, LAMP); idle(2); shot("double-open-night");
    set_block(Dx + 2, fy + 1, Dz, AIR); M.tod = LK_DAY_LEN / 4;
    door_set_state(Dx, fy, Dz, 5); door_set_state(Dx, fy, Dz + 1, 1);
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f); idle(2);

    /* ---------- light passes a door; water does not get in ---------- */
    set_block(Dx + 1, fy, Dz, TORCH);
    world_stream_flush();                                  /* (light is made a few thousand cells a frame: all of it now) */
    int l = cell_light(vox_at(col_of(Dx, Dz), fy)), l2 = cell_light(vox_at(col_of(Dx - 1, Dz), fy));
    CHECK(l == 7 && l2 == 6, "torch light through the door (%d in it, %d past it)", l, l2);
    set_block(Dx + 1, fy, Dz, AIR);
    set_block(Dx + 1, fy, Dz + 2, WATER);                  /* a source next to the second door */
    idle(400);
    CHECK(both(Dx, fy, Dz, 5) && both(Dx, fy, Dz + 1, 1), "water flowed around the doors, not into them");
    CHECK(get(Dx + 1, fy, Dz) == WATER, "the water did spread (test sanity)");
    set_block(Dx + 1, fy, Dz + 2, AIR);
    idle(400);

    /* ---------- save and load: the doors and their states come back ---------- */
    door_set_state(Dx, fy, Dz, 5 | DOOR_OPEN);
    CHECK(save_world(1), "saved");
    start_world(1, -1);
    idle(3);
    CHECK(both(Dx, fy, Dz, 5 | DOOR_OPEN) && both(Dx, fy, Dz + 1, 1), "doors after a reload (states %d, %d)",
          door_state(Dx, fy, Dz), door_state(Dx, fy, Dz + 1));
    CHECK(get(px, 0, pz) == BEDROCK && get(Dx, fy - 1, Dz) == STONE, "paged blocks after a reload");

    /* ---------- a full edit table: no half door, nothing used ---------- */
    toast_clear();
    set_block(Dx, fy, Dz - 2, AIR); set_block(Dx, fy + 1, Dz - 2, AIR);   /* the yard spot keeps its edits (drying water drops some) */
    bool refused = false;                                  /* the store has no room (the test's pool fills): changes pile up unsaved to their limit, then set_block says no */
    for (int y = WH - 1; y > 0 && !refused; y--)
        for (int x = ox; x < ox + WIN && !refused; x++)
            for (int z = oz; z < oz + WIN && !refused; z++)
                if (!edit_find(x, y, z) && !set_block(x, y, z, AIR)) refused = true;
    CHECK(refused, "the store refuses changes in the end (%d edits)", nedits);
    int ne0 = nedits;
    int gx = 0, gy = 0, gz = 0;                            /* open ground nobody changed: a door there needs two new edits */
    for (int x = ox + 2; x < ox + WIN - 2 && !gy; x++)
        for (int z = oz + 2; z < oz + WIN - 2 && !gy; z++) {
            if (x >= px - 4 && x <= px + 7 && z >= pz - 5 && z <= pz + 5) continue;
            int y = colh_at(x, z);
            if (y > 1 && y + 1 < BUILD_TOP && get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID) &&
                !edit_find(x, y, z) && !edit_find(x, y + 1, z)) { gx = x; gy = y; gz = z; }
        }
    CHECK(gy > 0, "found open ground");
    CHECK(!set_door(gx, gy, gz, 1) && get(gx, gy, gz) == AIR && get(gx, gy + 1, gz) == AIR && nedits == ne0,
          "store full: no door and no half door");
    /* in the yard every cell has its edit already: a door still goes in, using none */
    stand((float)px + 0.5f, (float)fy, (float)pz + 0.5f);
    idle(1);
    hold((slot_t){DOOR, 3, 0});
    int n0 = doors_held();
    aim_at((float)Dx + 0.5f, (float)fy, (float)Dz - 1.5f);
    CHECK(aimed(&bx, &by, &bz) == STONE && bz == Dz - 2 && get(Dx, fy, Dz - 2) == AIR && get(Dx, fy + 1, Dz - 2) == AIR,
          "aiming at an open spot in the yard");
    step(BTN_L, 0, 0); step(0, 0, 0);
    /* (the yard's plain edits may be on the flash only now, if the region is a big one: then it is both halves or none, like the open ground) */
    bool d0 = get(Dx, fy, Dz - 2) == DOOR, d1 = get(Dx, fy + 1, Dz - 2) == DOOR;
    CHECK(d0 == d1 && (d0 ? doors_held() == n0 - 1 : doors_held() == n0),
          "a door in the yard, memory full: both halves or none (held %d of %d, edits %d)", doors_held(), n0, nedits);
    /* (saves between may have freed some room: the store is full for as long as the changes pile up again to their limit) */
    for (int again = 0; again < 3; again++) {
        bool full2 = false;
        for (int y = WH - 1; y > 0 && !full2; y--)
            for (int x = ox; x < ox + WIN && !full2; x++)
                for (int z = oz; z < oz + WIN && !full2; z++)
                    if (x != gx && z != gz && !edit_find(x, y, z) && !set_block(x, y, z, AIR)) full2 = true;
        if (full2) break;
    }
    { bool a = !set_block(gx, gy, gz, STONE), b = !set_door(gx, gy + 1, gz, 1), c = get(gx, gy + 1, gz) == AIR; CHECK(a && b && c, "full: still no half door (%d %d %d, nostore %d, edits %d)", a, b, c, edits_nostore, nedits); }

    /* the attack's charge bar fills under the cross while nothing else moves (it was drawn, then never redrawn) */
    idle(30);
    int m0 = mismatches, bar0;
    step(BTN_RIGHT, 0, 0);                                 /* a new hand starts its charge over */
    bar0 = charge_bar();
    idle(40);
    CHECK(bar0 > 0 && charge_bar() == 0 && mismatches == m0,
          "the charge bar fills and goes, every frame redrawn (bar %d then %d, %d mismatches)", bar0, charge_bar(), mismatches - m0);
    /* a swing at nothing is a miss you can see: the hand swings and the charge starts over */
    P.pitch = 1.5f;                                        /* straight up, at the sky */
    idle(1);
    int ax, ay, az;
    CHECK(aimed(&ax, &ay, &az) == AIR, "aiming at nothing (at %d)", aimed(&ax, &ay, &az));
    m0 = mismatches;
    step(BTN_R, 0, 0);
    bar0 = charge_bar();
    CHECK(bar0 > 0 && P.swing_t > 0, "a miss: the bar starts over (%d) and the hand swings (%d)", bar0, P.swing_t);
    idle(40);
    CHECK(charge_bar() == 0 && mismatches == m0, "after the miss the bar fills and goes (%d mismatches)", mismatches - m0);

    printf("doors: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
