/*
 * raft.c - the raft (PLAN 13c): five planks laid on deep water. One a world: a position and a turn in RAM and the save.
 * It floats only where the cells 1.3 blocks round it are all water two deep (so no land within 1.3 blocks, more than a bite reaches), and it
 * moves only there: a rider cannot reach land by it. Riding takes P's position and the stick's push (lightkeep.c calls
 * raft_ride instead of walking or swimming): RAFT_K times the walk (2). The use key gets out (it floats on), aimed at it
 * gets in; the break key aimed at it takes it back into the bag. A hunter's bite does not land on a rider (the first
 * ring of a lake's shore is more than a bite from the raft; a hunter that swims out to it is bitten by nothing).
 * The sign is the sprite on the water (render.c add_raft) and the item's picture.
 */
/* raft_loaded() throws a broken record out by r.x == r.x, which -ffast-math would delete (pico/CMakeLists.txt). */
#if defined(__arm__) && !defined(__clang__)
#pragma GCC optimize ("no-fast-math")
#endif
#include <math.h>
#include "lightkeep.h"

#define RAFT_REACH 5.0f                    /* as lightkeep.c's REACH */
raft_t raft;
static float trip;                         /* blocks ridden since getting in (the trail's TK_TRAVEL at getting out) */

void raft_clear(void) { memset(&raft, 0, sizeof raft); trip = 0; }

static int top_water(int x, int z, int y0)   /* the row of the top water cell near y0, -1 if none */
{
    for (int y = y0 + 2; y >= y0 - 3 && y > 1; y--)
        if (get(x, y, z) == WATER && get(x, y + 1, z) != WATER) return y;
    return -1;
}

bool raft_fits(float x, float z, int wy)
{
    static const float o[3] = {-1.3f, 0.0f, 1.3f};             /* 1.3 blocks to every side: more than a bite's 1.1 from the shore */
    for (int dz = 0; dz < 3; dz++) for (int dx = 0; dx < 3; dx++) {
        int a = ffloor(x + o[dx]), b = ffloor(z + o[dz]);
        if (get(a, wy, b) != WATER || get(a, wy - 1, b) != WATER || get(a, wy + 1, b) != AIR) return false;
    }
    return true;
}

static float face(int x, int wy, int z) { return (float)wy + (float)water_h16(x, wy, z) / 16.0f; }

bool raft_place(int cx, int cz, int y0)
{
    int wy = top_water(cx, cz, y0);
    if (wy < 0 || !raft_fits((float)cx + 0.5f, (float)cz + 0.5f, wy)) return false;
    raft.on = RAFT_AFLOAT; raft.x = (float)cx + 0.5f; raft.z = (float)cz + 0.5f; raft.y = face(cx, wy, cz); raft.yaw = P.yaw;
    return true;
}

void raft_use(void)                        /* the raft item held, the use key pressed */
{
    if (raft.on == RAFT_RIDING) return;
    hit_t w;
    pick_wet(RAFT_REACH, &w);
    if (w.b != WATER) return;
    int had = raft.on;
    if (!raft_place(w.x, w.z, w.y)) { sfx_block(PLANKS, 0, 1); return; }   /* (no deep water there: the boards knock and do not go) */
    slot_t *s = &P.inv[P.sel];
    if (!CREATIVE() && s->id == I_RAFT && !had) { if (--s->n == 0) s->id = 0; }   /* (one already afloat: it is moved, not made) */
    sfx(SFX_PLACE); fx_splash(raft.x, raft.y, raft.z);
}

static bool aimed(float dx, float dy, float dz)   /* the cross is on the raft, within reach */
{
    float ex = raft.x - P.x, ey = raft.y + 0.15f - (P.y + 1.6f + P.bob_y), ez = raft.z - P.z;
    float t = ex * dx + ey * dy + ez * dz;
    if (t < 0 || t > RAFT_REACH + 0.5f) return false;
    float px = ex - dx * t, py = ey - dy * t, pz = ez - dz * t;
    return px * px + py * py + pz * pz < 1.0f;
}

void raft_leave(void)
{
    if (raft.on != RAFT_RIDING) return;
    raft.on = RAFT_AFLOAT;
    int n = (int)trip;
    trail(TK_TRAVEL, n > 255 ? 255 : n);
    trip = 0;
    P.vx = P.vz = 0;
}

bool raft_press(bool use, bool brk, float dx, float dy, float dz)
{
    if (raft.on == RAFT_RIDING) {
        if (!use) return false;
        raft_leave(); sfx(SFX_WADE);
        return true;
    }
    if (raft.on != RAFT_AFLOAT || !(use || brk) || !aimed(dx, dy, dz)) return false;
    if (brk) {                                                 /* take it up */
        if (inv_add(I_RAFT, 1)) return true;                   /* (a full bag: it stays) */
        raft.on = RAFT_NONE; sfx(SFX_PLACE);
        return true;
    }
    raft.on = RAFT_RIDING; trip = 0;                           /* get in: sit on it, as it floats */
    P.x = raft.x; P.z = raft.z; P.y = raft.y; P.vx = P.vz = P.vy = 0; P.on_ground = true; P.hop = false;
    sfx(SFX_WADE);
    return true;
}

void raft_ride(float tx, float tz)
{
    float k = 0.138f;                                          /* the grip of water: it keeps its way a little */
    P.vx += (tx - P.vx) * k; P.vz += (tz - P.vz) * k;
#ifdef LK_AUTO_RAFT                                            /* (scenes: the streaming cost of the raft's speed) glide at a fixed height over any ground */
    P.x += P.vx; P.z += P.vz; raft.x = P.x; raft.z = P.z;
    if (P.vx * P.vx + P.vz * P.vz > 1e-6f) raft.yaw = atan2f(P.vz, P.vx);   /* (the boat turns with the ride, as in play) */
    { int y = WH - 1; while (y > 1 && get(ffloor(P.x), y, ffloor(P.z)) == AIR) y--; float ty = (float)y + 4.0f; raft.y += (ty - raft.y) * 0.3f; }   /* (4 blocks over the ground) */
    P.y = raft.y; P.vy = 0; P.on_ground = true; P.hop = false; P.fall_top = P.y;
    return;
#endif
    int wy = ffloor(raft.y - 0.02f);
    if (wy < 1) wy = 1;
    if (!raft_fits(P.x, P.z, wy)) { wy = top_water(ffloor(P.x), ffloor(P.z), wy); if (wy < 0) { raft_leave(); return; } }
    if (P.vx != 0 && raft_fits(P.x + P.vx, P.z, wy)) P.x += P.vx; else P.vx = 0;
    if (P.vz != 0 && raft_fits(P.x, P.z + P.vz, wy)) P.z += P.vz; else P.vz = 0;
    float d2 = P.vx * P.vx + P.vz * P.vz;
    if (d2 > 1e-6f) { trip += sqrtf(d2); raft.yaw = atan2f(P.vz, P.vx); }
    raft.x = P.x; raft.z = P.z; raft.y = face(ffloor(P.x), wy, ffloor(P.z));
    P.y = raft.y; P.vy = 0; P.on_ground = true; P.hop = false; P.fall_top = P.y;
}

float raft_stroke(void) { return trip; }
bool raft_safe(void) { return raft.on == RAFT_RIDING; }
uint32_t raft_sig(void) { return raft.on ? (uint32_t)(int)(raft.x * 64.0f) * 31u ^ (uint32_t)(int)(raft.z * 64.0f) * 131u ^ (uint32_t)(int)(raft.yaw * 16.0f) * 7u ^ raft.on : 0; }
size_t raft_ram(void) { return sizeof raft + sizeof trip; }
size_t raft_size(void) { return sizeof raft; }
bool raft_save(void) { return svc_save_write(&raft, sizeof raft); }
void raft_load(bool there)
{
    raft_t r;
    raft_clear();
    if (!there || !svc_load_read(&r, sizeof r)) return;
    if (r.on > RAFT_RIDING || !(r.x == r.x) || !(r.z == r.z) || !(r.y == r.y)) return;   /* (a record that cannot be one: none) */
    raft = r;
}
void raft_loaded(bool dead)
{
    if (raft.on != RAFT_RIDING) return;
    if (dead) { raft.on = RAFT_AFLOAT; return; }
    P.x = raft.x; P.z = raft.z; P.y = raft.y;
}
