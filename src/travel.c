/*
 * travel.c - travel by light: using a light the player has lit (or one of their
 * own beacons) lists the other lit lights and beacons, nearest first; the
 * screen fades to black and the player wakes beside the one chosen, pets along.
 *
 * Why: once the seven gifts are had, lighting more lights was only a count.
 * Now every lit light is a hub of the player's own network (Breath of the
 * Wild's shrines) and a beacon they build is one too: a purpose for building.
 * It needs two hubs, so the first trip to any light is still on foot (the walk
 * is where the world's encounters happen); there is no travel from anywhere and
 * no toll. The hubs come from the edit table (LIT and BEACON blocks): nothing
 * new is stored.
 */
#include "lightkeep.h"

#define NHUB     8                         /* listed at most: the nearest */
#define HUB_NEAR 4                         /* standing this near a hub: it is the one you are at */

typedef struct { int16_t x, z; uint8_t y, beacon; } hub_t;
static hub_t hubs[NHUB];
static int  nhubs;
static int  travel_t;                      /* frames of the fade left, 0 = none */
static int  go_x, go_y, go_z;              /* where the fade ends */
static char go_name[24];

static int hd(float dx, float dz)          /* the straight line, within 8% */
{
    float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
}

static void hub_name(int k, char *b, int n)
{
    wonder_t w;
    if (hubs[k].beacon) ui_fmt(b, n, "YOUR BEACON");
    else if (wonder_at(hubs[k].x, hubs[k].z, &w)) ui_fmt(b, n, w.gold ? "GOLDEN %s" : "%s", wonder_name[w.kind]);
    else ui_fmt(b, n, "A WONDER");
}

/* The hubs other than the one at (x, z), nearest first. */
static void gather(int x, int z)
{
    int far[NHUB];
    nhubs = 0;
    for (int i = 0; i < nedits; i++) {
        const edit_t *e = &edits[i];
        if (e->b != LIT && e->b != BEACON) continue;
        if (hd((float)(edit_x(e) - x), (float)(edit_z(e) - z)) <= HUB_NEAR) continue;
        int d = hd((float)edit_x(e) + 0.5f - P.x, (float)edit_z(e) + 0.5f - P.z), k;
        if (nhubs < NHUB) k = nhubs++;
        else {
            k = 0;
            for (int j = 1; j < nhubs; j++) if (far[j] > far[k]) k = j;
            if (d >= far[k]) continue;
        }
        hubs[k].x = edit_x(e); hubs[k].z = edit_z(e); hubs[k].y = e->y; hubs[k].beacon = e->b == BEACON;
        far[k] = d;
    }
    for (int i = 1; i < nhubs; i++) {                      /* nearest first */
        int k = i, d = far[i];
        hub_t h = hubs[i];
        while (k > 0 && far[k - 1] > d) { hubs[k] = hubs[k - 1]; far[k] = far[k - 1]; k--; }
        hubs[k] = h; far[k] = d;
    }
}

/* Use on a lit light or a beacon: the list, or why there is none yet. */
static int at_keep = -1;
int travel_keep(void) { return at_keep; }

void travel_open(int x, int y, int z)
{
    (void)y;
    if (travel_t) return;
    gather(x, z);
    at_keep = get(x, y, z) == BEACON ? keep_at(x, y, z) : -1;
    if (!nhubs && at_keep >= 0) { sfx(SFX_OK); menu_open(SC_GOALS, at_keep + 1); return; }   /* a town's beacon and nowhere to go: its job */
    if (!nhubs) {
        bool beacon = get(x, y, z) == BEACON;
        toast_now(beacon ? "YOUR BEACON SHINES" : "THIS WONDER IS LIT",
                  beacon ? "LIGHT A WONDER: THEN TRAVEL BETWEEN THEM" : "LIGHT ANOTHER: THEN TRAVEL BETWEEN THEM");
        return;
    }
    sfx(SFX_OK);
    menu_open(SC_TRAVEL, 0);
}

int travel_hubs(void) { return nhubs; }

void travel_hub_text(int k, char *name, char *where, int n)
{
    if (k < 0 || k >= nhubs) { name[0] = where[0] = 0; return; }
    hub_name(k, name, n);
    ui_fmt(where, n, "%d %s", hd((float)hubs[k].x + 0.5f - P.x, (float)hubs[k].z + 0.5f - P.z), way_word(hubs[k].x, hubs[k].z));
}

/* The chosen hub: the fade begins; travel_tick lands the player at its black. */
void travel_go(int k)
{
    if (k < 0 || k >= nhubs || travel_t) return;
    go_x = hubs[k].x; go_y = hubs[k].y; go_z = hubs[k].z;
    hub_name(k, go_name, sizeof go_name);
    travel_t = TRAVEL_FRAMES;
    sfx(SFX_TRAVEL);
}

int travel_fade(void) { return travel_t; }

/* A cell to stand in beside the hub: feet and head open, something under the feet (or water). */
static bool stand_by(int x, int y, int z, float *ox, float *oy, float *oz)
{
    static const int8_t d[9][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}, {0, 0}};
    for (int dy = 1; dy >= -2; dy--)
        for (int k = 0; k < 9; k++) {
            int cx = x + d[k][0], cy = y + dy, cz = z + d[k][1];
            if (k == 8 && dy != 1) continue;               /* on top of it only */
            int a = get(cx, cy, cz), b = get(cx, cy + 1, cz), u = get(cx, cy - 1, cz);
            bool fa = !(bflag[a] & F_SOLID) && a != WATER, fb = !(bflag[b] & F_SOLID);
            if (fa && fb && ((bflag[u] & F_SOLID) || u == WATER)) { *ox = (float)cx + 0.5f; *oy = (float)cy; *oz = (float)cz + 0.5f; return true; }
        }
    return false;
}

/* One frame of the fade: at the black, the player is beside the hub. */
void travel_tick(void)
{
    if (!travel_t) return;
    if (--travel_t != TRAVEL_FRAMES / 2) return;
    float x, y, z;
    world_load((float)go_x, (float)go_z);                  /* the hub's land, so there is ground to stand on */
    if (!stand_by(go_x, go_y, go_z, &x, &y, &z)) { x = (float)go_x + 0.5f; y = (float)go_y + 1; z = (float)go_z + 0.5f; }
    P.x = x; P.y = y; P.z = z;
    P.vx = P.vz = P.vy = P.bob_y = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
    while (box_blocked(P.x, P.y, P.z, 0.3f, 1.75f) && P.y < BUILD_TOP) P.y += 1.0f;
    mobs_clear();
    pets_place_near_player();
    M.travels++; SES.travels++;
    tally_ev(TE_TRAVEL); trail(TK_TRAVEL, 0);
    toast_now("YOU FAST-TRAVELLED", go_name);
}

size_t travel_ram(void) { return sizeof hubs + sizeof nhubs + sizeof travel_t + 3 * sizeof go_x + sizeof go_name; }
