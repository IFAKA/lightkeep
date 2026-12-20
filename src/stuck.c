/* stuck.c - the "if stuck" signs of the first 10 minutes (PLAN 19.8 step 9 part B): a player who does not find the next step gets a sign in the world, never text.
 *   0 wood   90 s in a world with no wood got: the nearest trunk in view lets go of a few leaves (motes fall from its crown)
 *   1 craft  60 s holding wood with nothing crafted (the table not made): the bag slot that holds the wood pulses once (ui.c slot_gained)
 *   2 stone  120 s with a wooden pick and no stone got: up to 3 bare stone faces in view glint once
 *   3 dusk   the dusk of days 1-3 with no torch made or held: the sky turns amber 20 s early (sky.c via update_sky) and one far hunter call
 *            is heard, with its ping (render.c PING_HUNT) where it came from
 *   4 place  60 s holding a crafting table (made, never put down) with no pick yet: the bag slot with the table pulses once and light rises from the
 *            ground 2 blocks ahead, where it would stand (the player's pick and the stone come only after the table is down)
 * Each stops for good once the player has done the thing (the goals in M.goals, which the save keeps: no save bytes of its own) and fires at most
 * SHOWN times a world. Survival only, in play (not paused, not a menu). Each firing is a TK_HINT in the trail (build/stuck proves the times). */
#include "lightkeep.h"

enum { H_WOOD, H_CRAFT, H_STONE, H_DUSK, H_PLACE, NH };
#define SHOWN 3
#define FPS (TARGET_FPS)
#define EARLY (20 * FPS)                                  /* the amber comes this long before sunset */
#define RETRY 8                                           /* frames between looks for a thing to show */

static uint32_t held[NH];                                  /* frames the player has been stuck at each */
static uint8_t  shown[NH];
static uint32_t dusk_day;                                  /* the day the dusk sign last fired */
static uint8_t  shake_t;                                   /* frames of a tree's shaking left */
static int      leaf[3][3];                                /* the crown cells the leaves come from */
static uint8_t  nleaf;

#ifdef LK_DEV
bool stuck_off;                                            /* tests: the player as if no sign were made */
int stuck_shown(int h) { return shown[h]; }
uint32_t stuck_held(int h) { return held[h]; }
#endif
size_t stuck_ram(void) { return sizeof held + sizeof shown + sizeof dusk_day + sizeof shake_t + sizeof leaf + sizeof nleaf; }
void stuck_reset(void) { memset(held, 0, sizeof held); memset(shown, 0, sizeof shown); dusk_day = 0; shake_t = 0; nleaf = 0; }
void stuck_craft(void) { held[H_CRAFT] = 0; }              /* a craft: the 60 s start again */

static bool done(int g) { return (M.goals >> g) & 1; }
static bool live(void) { return !CREATIVE() && M.mode != MODE_DAILY && P.hp > 0; }
static bool wood_item(int id) { return id == LOG || id == PLANKS || id == I_STICK; }
static bool has_torch(void) { return done(G_TORCH) || inv_count(TORCH) > 0; }

/* the eye reaches the cell (its middle) with nothing solid before it */
static bool reaches(int x, int y, int z)
{
    float ex = P.x, ey = P.y + 1.6f, ez = P.z, dx = (float)x + 0.5f - ex, dy = (float)y + 0.5f - ey, dz = (float)z + 0.5f - ez;
    float m = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
    int n = (int)((m > fabsf(dz) ? m : fabsf(dz)) * 4.0f);
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n;
        int cx = ffloor(ex + dx * t), cy = ffloor(ey + dy * t), cz = ffloor(ez + dz * t);
        if (cx == x && cy == y && cz == z) return true;                  /* (it is the cell itself: a solid target is reached) */
        if (bflag[get(cx, cy, cz)] & F_SOLID) return false;
    }
    return true;
}
static bool in_cone(float dx, float dz, float cosmax)    /* in front of the eye, within the view's half-width (the facing is P.yaw) */
{
    float d = sqrtf(dx * dx + dz * dz);
    return d > 0.5f && (dx * fcos(P.yaw) + dz * fsin(P.yaw)) >= cosmax * d;
}
static bool is_log(int b) { return b == LOG || b == LOG_X || b == LOG_Z; }

/* the nearest trunk block at about eye height in view, within 14 blocks; then up to 3 leaf cells of its crown with air under them */
static bool pick_tree(void)
{
    int bx = 0, by = 0, bz = 0, best = 1 << 30, py = ffloor(P.y);
    for (int z = ffloor(P.z) - 14; z <= ffloor(P.z) + 14; z++)
        for (int x = ffloor(P.x) - 14; x <= ffloor(P.x) + 14; x++) {
            int dx = x - ffloor(P.x), dz = z - ffloor(P.z), d2 = dx * dx + dz * dz;
            if (d2 >= best || d2 > 196 || !in_cone((float)dx, (float)dz, 0.86f)) continue;
            for (int y = py + 1; y <= py + 3; y++)
                if (is_log(get(x, y, z)) && reaches(x, y, z)) { best = d2; bx = x; by = y; bz = z; break; }
        }
    if (best == 1 << 30) return false;
    nleaf = 0;
    for (int y = by; y <= by + 10 && nleaf < 3; y++)                 /* the crown above the trunk, nearest the ground first */
        for (int dz = -2; dz <= 2 && nleaf < 3; dz++)
            for (int dx = -2; dx <= 2 && nleaf < 3; dx++)
                if (get(bx + dx, y, bz + dz) == LEAVES && get(bx + dx, y - 1, bz + dz) == AIR) {
                    leaf[nleaf][0] = bx + dx; leaf[nleaf][1] = y; leaf[nleaf][2] = bz + dz; nleaf++;
                }
    if (!nleaf) { leaf[0][0] = bx; leaf[0][1] = by + 1; leaf[0][2] = bz; nleaf = 1; }   /* a bare trunk: the motes fall off its top */
    return true;
}

/* up to 3 open cells beside bare stone in view, nearest first, 3-24 blocks off */
static int pick_stone(int c[3][3])
{
    static const int8_t nb[5][3] = {{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    int n = 0;
    for (int d = 3; d <= 24 && n < 3; d++)
        for (int a = -12; a <= 12 && n < 3; a++) {
            float ang = P.yaw + (float)a * 0.05f;
            int x = ffloor(P.x + fcos(ang) * (float)d), z = ffloor(P.z + fsin(ang) * (float)d), top = colh_at(x, z);
            if (top >= WH) continue;
            for (int y = top; y > top - 10 && y > 0 && n < 3; y--) {
                if (get(x, y, z) != STONE) continue;
                for (int k = 0; k < 5; k++) {
                    int gx = x + nb[k][0], gy = y + nb[k][1], gz = z + nb[k][2];
                    if (get(gx, gy, gz) == AIR && reaches(gx, gy, gz)) { c[n][0] = gx; c[n][1] = gy; c[n][2] = gz; n++; break; }
                }
            }
        }
    return n;
}

static void fired(int h) { shown[h]++; held[h] = 0; trail(TK_HINT, (h == H_PLACE ? 0 : h | (shown[h] << 2)) | (int)(M.frames / (60 * FPS) > 31 ? 31 : M.frames / (60 * FPS)) << 4); }   /* (place: bits 0-3 are 0; the others' shown count, 1-3, is never 0) */

/* The sky's early amber (sky.c via update_sky): 0..5 in the 20 s before sunset and through it, only for the dusk sign's player. */
int stuck_amber(void)
{
    int t = (int)M.tod, set0 = night_start();
#ifdef LK_DEV
    if (stuck_off) return 0;
#endif
    if (!live() || M.day > 3 || has_torch() || t < set0 - EARLY || t >= set0 + LK_DAY_LEN / 25) return 0;
    return t >= set0 ? 5 : 5 * (t - (set0 - EARLY)) / EARLY;
}

void stuck_tick(void)
{
    if (!live()) return;
#ifdef LK_DEV
    if (stuck_off) return;
#endif
    int t = (int)M.tod;
    if (shake_t) {                                                   /* a tree's leaves, one let go every 5 frames */
        shake_t--;
        if (shake_t % 5 == 0) { int *c = leaf[(shake_t / 5) % nleaf]; fx_glint(c[0], c[1] - 1, c[2], 3); }
    }
    held[H_WOOD] += !done(G_LOG);
    if (!done(G_LOG) && held[H_WOOD] >= 90 * FPS && shown[H_WOOD] < SHOWN && (held[H_WOOD] - 90 * FPS) % RETRY == 0 && pick_tree()) {
        shake_t = 16; fired(H_WOOD);
    }
    int ws = -1;
    for (int i = 0; i < INV_N && ws < 0; i++) if (P.inv[i].n && wood_item(P.inv[i].id) && P.inv[i].id != I_STICK) ws = i;
    if (ws < 0) for (int i = 0; i < INV_N && ws < 0; i++) if (P.inv[i].n && P.inv[i].id == I_STICK) ws = i;
    if (ws >= 0 && !done(G_TABLE) && inv_count(TABLE) == 0) {
        if (++held[H_CRAFT] >= 60 * FPS && shown[H_CRAFT] < SHOWN) { slot_gained(ws); fired(H_CRAFT); }
    } else held[H_CRAFT] = 0;
    int ts = -1;
    for (int i = 0; i < INV_N && ts < 0; i++) if (P.inv[i].n && P.inv[i].id == TABLE) ts = i;
    if (ts >= 0 && !done(G_PICK1)) {                                 /* a table in the bag, still not put down */
        if (++held[H_PLACE] >= 60 * FPS && shown[H_PLACE] < SHOWN) {
            int x = ffloor(P.x + fcos(P.yaw) * 2.0f), z = ffloor(P.z + fsin(P.yaw) * 2.0f);
            for (int y = ffloor(P.y) + 1; y >= ffloor(P.y) - 3; y--)
                if (get(x, y, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID)) { fx_glint(x, y, z, 3); break; }
            slot_gained(ts); fired(H_PLACE);
        }
    } else held[H_PLACE] = 0;
    if (done(G_PICK1) && !done(G_STONE)) {
        held[H_STONE]++;
        int c[3][3], n;
        if (held[H_STONE] >= 120 * FPS && shown[H_STONE] < SHOWN && (held[H_STONE] - 120 * FPS) % RETRY == 0 && (n = pick_stone(c)) > 0) {
            for (int i = 0; i < n; i++) fx_glint(c[i][0], c[i][1], c[i][2], 4);
            fired(H_STONE);
        }
    } else held[H_STONE] = 0;
    int set0 = night_start();
    if (!has_torch() && M.day <= 3 && dusk_day != M.day && t >= set0 - EARLY && t < set0 && mood.space == 0) {   /* the call: once a day, as the amber begins */
        float a = P.yaw + 0.25f, x = P.x + fcos(a) * 13.0f, z = P.z + fsin(a) * 13.0f;
        int top = colh_at(ffloor(x), ffloor(z));
        if (top < WH) {
            dusk_day = M.day;
            sfx_at(SFX_GROWL, x, (float)top + 0.5f, z);
            ping_at(PING_HUNT, x, (float)top + 1.5f, z);
            fired(H_DUSK);
        }
    }
}
