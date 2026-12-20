/*
 * graves.c - a death leaves a grave where it happened, holding what was carried (the grave section of
 * lightkeep.h says the rules); the death screen's line, and the way back to the newest grave.
 */
#include "lightkeep.h"

grave_t graves[MAX_GRAVES];
enum { D_KEEP, D_RACE, D_NOTHING, D_GRAVE, D_MERGED, D_NO_ROOM };
static int  death_how;                                     /* what the death screen says */
static bool death_spill;                                   /* merged: some of the oldest grave's things stayed on you */

int grave_count(void) { int n = 0; while (n < MAX_GRAVES && graves[n].on) n++; return n; }

static int grave_at(int x, int y, int z)
{
    for (int i = 0; i < grave_count(); i++) if (graves[i].x == x && graves[i].y == y && graves[i].z == z) return i;
    return -1;
}

const char *death_line(int i)
{
    static char b[40];
    int n = grave_count();
    switch (death_how) {
    case D_KEEP: return i == 0 ? "YOU KEEP YOUR ITEMS" : "";
    case D_RACE: return i == 0 ? "YOU KEEP YOUR ITEMS" : i == 1 ? "THE RACE CLOCK KEEPS GOING" : "";
    case D_NOTHING: return i == 0 ? "YOU HAD NOTHING TO LOSE" : "";
    case D_NO_ROOM: return i == 0 ? "NO ROOM FOR A GRAVE THERE" : i == 1 ? "YOU KEEP YOUR ITEMS" : "";
    }
    if (i == 0) return "YOUR THINGS ARE IN A GRAVE";
    if (i == 2) return death_how == D_MERGED && death_spill ? "SOME DID NOT FIT: YOU KEEP THEM" : "";
    if (death_how == D_MERGED) return "WITH YOUR OLDEST GRAVE'S THINGS";
    if (n < 2) return "WHERE YOU FELL: GO GET THEM";
    ui_fmt(b, sizeof b, "YOU HAVE %d GRAVES TO VISIT", n);
    return b;
}

bool grave_new(int *x, int *y, int *z)             /* the grave this death made (the newest one) */
{
    int n = grave_count();
    if ((death_how != D_GRAVE && death_how != D_MERGED) || !n) return false;
    *x = graves[n - 1].x; *y = graves[n - 1].y; *z = graves[n - 1].z;
    return true;
}

bool grave_where(char *a, char *b, int n)
{
    int ng = grave_count(), best = -1, bd = 0, bh = 0, bv = 0;
    if (!ng) return false;
    for (int i = 0; i < ng; i++) {                         /* the nearest, counting up and down too */
        float dx = (float)graves[i].x + 0.5f - P.x, dz = (float)graves[i].z + 0.5f - P.z;
        float ax = dx < 0 ? -dx : dx, az = dz < 0 ? -dz : dz;
        int h = (int)((ax > az ? ax + az * 0.4f : az + ax * 0.4f) + 0.5f);   /* the straight line, within 8% */
        int v = graves[i].y - ffloor(P.y + 0.1f), d = h + (v < 0 ? -v : v);
        if (best < 0 || d < bd) { best = i; bd = d; bh = h; bv = v; }
    }
    const grave_t *g = &graves[best];
    char pre[24];
    if (ng > 1) ui_fmt(pre, sizeof pre, "NEAREST OF %d GRAVES", ng);
    else ui_fmt(pre, sizeof pre, "YOUR GRAVE");
    int av = bv < 0 ? -bv : bv;
    if (bh < 2 && av < 3) { ui_fmt(a, n, "%s IS RIGHT HERE", pre); b[0] = 0; return true; }
    ui_fmt(a, n, "%s: %d BLOCKS", pre, bh < 2 ? av : bh);
    const char *way = "STRAIGHT";
    if (bh >= 2) {
        float dx = (float)g->x + 0.5f - P.x, dz = (float)g->z + 0.5f - P.z, fx = fcos(P.yaw), fz = fsin(P.yaw);
        float f = dx * fx + dz * fz, r = dz * fx - dx * fz;     /* ahead, and to the right (the left stick's x) */
        float af = f < 0 ? -f : f, ar = r < 0 ? -r : r;
        static const char *const ways[3][3] = {{"BEHIND, LEFT", "BEHIND", "BEHIND, RIGHT"}, {"TO YOUR LEFT", "", "TO YOUR RIGHT"},
                                               {"AHEAD, LEFT", "AHEAD", "AHEAD, RIGHT"}};
        way = ways[af < ar * 0.41f ? 1 : f > 0 ? 2 : 0][ar < af * 0.41f ? 1 : r > 0 ? 2 : 0];
    }
    if (av < 3) ui_fmt(b, n, "%s", way);
    else if (bh < 2) ui_fmt(b, n, "%s %s", way, bv < 0 ? "DOWN" : "UP");
    else ui_fmt(b, n, "%s, %d %s", way, av, bv < 0 ? "DOWN" : "UP");
    return true;
}

/* Air on something solid or on water, not the spawn point (you would come back on top
   of it), inside the border, no creature in it, and an edit for it: when the table is
   full, only a cell that has one already (one you dug out) will do. */
static bool grave_fits(int x, int y, int z)
{
    if (y < 1 || y >= BUILD_TOP || !in_window(x, z) || get(x, y, z) != AIR) return false;
    if (x <= -BORDER_XZ || x >= BORDER_XZ || z <= -BORDER_XZ || z >= BORDER_XZ) return false;
    if (x == ffloor(M.sx) && z == ffloor(M.sz) && (y == ffloor(M.sy) || y == ffloor(M.sy) + 1)) return false;
    int below = get(x, y - 1, z);
    if (!(bflag[below] & F_SOLID) && below != WATER) return false;
    if (nedits >= LK_EDIT_CAP && !edits_have(x, y, z)) return false;   /* scan: none */
    for (int i = 0; i < grave_count(); i++) if (graves[i].x == x && graves[i].y == y && graves[i].z == z) return false;
    return !mobs_in_box((float)x, (float)y, (float)z, (float)x + 1, (float)y + 1, (float)z + 1);
}

/* Where you fell, or the nearest cell that fits and that you can get to from there
   through open cells (air, water, torches, plants, doors): never behind a wall.
   Drowned, the search starts at the top of the water; in the air, on the ground. */
#define GR 4                                               /* how far it looks */
#define GN (2 * GR + 1)
#define GBITS ((GN * GN * GN + 7) / 8)
static bool grave_spot(int *gx, int *gy, int *gz)
{
    int x = ffloor(P.x), y = ffloor(P.y + 0.1f), z = ffloor(P.z);
    while (y < WH - 2 && get(x, y, z) == WATER && get(x, y + 1, z) == WATER) y++;
    while (y > 1 && get(x, y, z) == AIR && get(x, y - 1, z) == AIR) y--;
    if (grave_fits(x, y, z)) { *gx = x; *gy = y; *gz = z; return true; }
    uint8_t seen[GBITS], front[GBITS], next[GBITS];
    memset(seen, 0, sizeof seen); memset(front, 0, sizeof front);
    int c0 = (GR * GN + GR) * GN + GR;                     /* index (dy * GN + dz) * GN + dx, all + GR */
    seen[c0 >> 3] |= (uint8_t)(1 << (c0 & 7)); front[c0 >> 3] |= (uint8_t)(1 << (c0 & 7));
    static const int8_t nb[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int step = 0; step < 3 * 2 * GR; step++) {        /* one ring of open cells further each time */
        memset(next, 0, sizeof next);
        int best = -1, bdy = 99;
        for (int c = 0; c < GN * GN * GN; c++) {
            if (!(front[c >> 3] >> (c & 7) & 1)) continue;
            int cx = c % GN, cz = c / GN % GN, cy = c / (GN * GN);
            for (int k = 0; k < 6; k++) {
                int nx = cx + nb[k][0], ny = cy + nb[k][1], nz = cz + nb[k][2];
                if (nx < 0 || nx >= GN || ny < 0 || ny >= GN || nz < 0 || nz >= GN) continue;
                int j = (ny * GN + nz) * GN + nx, wx = x + nx - GR, wy = y + ny - GR, wz = z + nz - GR;
                if (seen[j >> 3] >> (j & 7) & 1) continue;
                seen[j >> 3] |= (uint8_t)(1 << (j & 7));
                if (wy < 1 || wy >= WH || (bflag[get(wx, wy, wz)] & F_SOLID)) continue;   /* a wall: no way through */
                next[j >> 3] |= (uint8_t)(1 << (j & 7));
                int ady = ny - GR < 0 ? GR - ny : ny - GR;
                if (ady < bdy && grave_fits(wx, wy, wz)) { best = j; bdy = ady; }   /* this ring: the most level */
            }
        }
        if (best >= 0) { *gx = x + best % GN - GR; *gy = y + best / (GN * GN) - GR; *gz = z + best / GN % GN - GR; return true; }
        memcpy(front, next, sizeof front);
    }
    return false;
}

static void grave_remove(int i)
{
    grave_t g = graves[i];
    memmove(&graves[i], &graves[i + 1], (size_t)(MAX_GRAVES - 1 - i) * sizeof graves[0]);
    memset(&graves[MAX_GRAVES - 1], 0, sizeof graves[0]);
    cell_clear(g.x, g.y, g.z, g.edit);
    if (!in_window(g.x, g.z)) return;
    drop_unheld(g.x, g.y + 1, g.z);                        /* a torch on it falls, as with any block */
    drop_unheld(g.x + 1, g.y, g.z); drop_unheld(g.x - 1, g.y, g.z);
    drop_unheld(g.x, g.y, g.z + 1); drop_unheld(g.x, g.y, g.z - 1);
}

void grave_make(void)
{
    death_how = M.mode == MODE_DAILY ? D_RACE : D_KEEP;
    death_spill = false;
    if (M.mode != MODE_SURVIVAL || S.keep_items) return;
    bool any = false;
    for (int i = 0; i < INV_N; i++) any |= P.inv[i].n != 0;
    int x, y, z;
    death_how = !any ? D_NOTHING : D_NO_ROOM;              /* nothing on you: no grave */
    if (!any || !grave_spot(&x, &y, &z)) return;           /* no room: you keep it all */
    slot_t old[INV_N];
    bool merge = grave_count() == MAX_GRAVES;
    if (merge) {                                           /* the oldest one's things come to the new grave */
        memcpy(old, graves[0].inv, sizeof old);
        grave_remove(0);
        if (!grave_spot(&x, &y, &z)) x = -BORDER_XZ - 1;   /* (it only frees cells: cannot happen) */
    }
    int n = grave_count();
    bool had = x >= -BORDER_XZ && edits_have(x, y, z);
    if (x < -BORDER_XZ || !set_block(x, y, z, GRAVE)) {    /* cannot happen either: then it all stays on you */
        if (merge) for (int i = 0; i < INV_N; i++) if (old[i].n) inv_put(P.inv, &old[i]);
        return;
    }
    grave_t *g = &graves[n];
    g->x = (int16_t)x; g->y = (uint8_t)y; g->z = (int16_t)z; g->on = 1; g->edit = had;
    memcpy(g->inv, P.inv, sizeof g->inv);                  /* torches off the oldest grave came along */
    memset(P.inv, 0, sizeof P.inv);
    if (merge) {
        for (int i = 0; i < INV_N; i++)
            if (old[i].n && inv_put(g->inv, &old[i])) { P.inv[i] = old[i]; death_spill = true; }   /* stays on you */
    }
    death_how = merge ? D_MERGED : D_GRAVE;
}

/* Break or use: each thing back to its own slot if that is free, then anywhere; the rest waits. */
void grave_open(int x, int y, int z)
{
    int gi = grave_at(x, y, z);
    if (gi < 0) { set_block(x, y, z, AIR); return; }       /* not on record (cannot happen): just clear it */
    grave_t *g = &graves[gi];
    int left = 0;
    bool got = false;
    for (int i = 0; i < INV_N; i++)
        if (g->inv[i].n && !P.inv[i].n) { P.inv[i] = g->inv[i]; g->inv[i] = (slot_t){0, 0, 0}; slot_gained(i); got = true; }
    for (int i = 0; i < INV_N; i++) {
        if (!g->inv[i].n) continue;
        int n = g->inv[i].n;
        left += inv_put(P.inv, &g->inv[i]);
        got |= g->inv[i].n != n;
    }
    if (!left) {
        grave_remove(gi);
        sfx(SFX_CHEST);
        int more = grave_count();
        char b[40] = "";
        if (more) ui_fmt(b, sizeof b, more > 1 ? "%d MORE GRAVES TO VISIT" : "ONE MORE GRAVE TO VISIT", more);
        toast_now("YOU GOT YOUR THINGS BACK!", b);
        return;
    }
    char b[40];
    ui_fmt(b, sizeof b, "%d STILL IN THE GRAVE", left);
    toast_now(b, "MAKE ROOM, THEN BREAK IT AGAIN");   /* answer */
    sfx(got ? SFX_PICKUP : SFX_NO);
}

