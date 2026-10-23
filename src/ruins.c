/*
 * ruins.c - the frontier (milestone 10's phase 2, milestone 11): a decision on the way, every ~50 blocks.
 *
 * A ruin stands on the land one a region of 8x8 cells (192 blocks, as Minecraft spreads its temples; where the land allows). Its hall forks to one chest chamber:
 *   the ROOM   a roofed room the land's hunters den in (LIFE.md 15: the pack of the cell, vaults.c's
 *              den_member), counted at the door (and a small chest of its own): fight;
 *   the PIT    a pit crossed on one-block pillars, its fall shown in damage: jump (a fall costs the
 *              hearts and a climb out; there are no stairs: pillar up or dig, as in Minecraft).
 *   the GATE   a straight way, its price in iron shown: pay it at the gate (use it) and walk through.
 * The chamber's chest may be trapped, its damage shown: open it and take the hit, or open it with a
 * pickaxe in hand, safe, and the trap breaks the richer half (what a trapped chest holds over a plain one). The ruin's shell (walls, floor, roof, the gate) holds against
 * picks and the pit takes no blocks, so the fork can't be dug or bridged around: its three ways are the
 * call (a fall into the pit is dug out of through its side, under the floor). Every number is on the HUD in the ruin and at its door;
 * nothing respawns or expires (kills and the trap are kept in the save), and walking past costs nothing.
 *
 * The layout, local (lx 0..14 along the hall to the chamber, lz 0..10), reflected and turned by the hash:
 *   x = 0, 4, 10, 14 and z = 0, 10 are walls (and z = 4, 6 for lx 5..9); the way in is (0, 5);
 *   the hall lx 1..3; the room lx 5..9, lz 1..3, doors (4, 2) and (10, 2); the corridor lx 5..9, lz 5, its
 *   gate (4, 5) and door (10, 5); the pit lx 5..9, lz 7..9, doors (4, prow) and (10, prow); the chamber
 *   lx 11..13, its chest at (13, 5); the room's chest (7, 1).
 */
#include "lightkeep.h"

#define RUIN_W 15
#define RUIN_D 11
#define MAX_RUINS 16

static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

static struct {
    uint32_t magic;
    struct { int16_t cx, cz; uint8_t on, killed, sprung, pad; } r[MAX_RUINS];
} RR;
#define RUINS_MAGIC 0x52554E31u            /* "RUN1" */

/* Where ruins stand, as Minecraft places its temples ("random spread"): the land is cut into regions of RUIN_SPACING
   cells a side, one try a region, in a cell picked within its first RUIN_SPACING - RUIN_SEP cells (a vault's cell
   passed for the next one), so two ruins are RUIN_SEP cells apart at least: rare enough to be a find. */
static bool ruin_cell(int cx, int cz, uint32_t *h)
{
    int rx = fdiv(cx, RUIN_SPACING), rz = fdiv(cz, RUIN_SPACING), win = RUIN_SPACING - RUIN_SEP;
    uint32_t k = hash4(rx, 0, rz, 63);
    int ox = (int)(k % (unsigned)win), oz = (int)((k >> 8) % (unsigned)win);
    for (int i = 0; i < win; i++) {                        /* the first cell from the pick with no vault under it */
        int x = rx * RUIN_SPACING + (ox + i) % win, z = rz * RUIN_SPACING + oz;
        if (hash4(x, 0, z, 61) % 3 == 0) continue;         /* vault_in_cell's own test: a vault's cell */
        if (x != cx || z != cz) return false;
        *h = hash4(cx, 0, cz, 63);
        return true;
    }
    return false;
}

bool ruin_in_cell(int cx, int cz, ruin_t *r)
{
    uint32_t h;
    if (!ruin_cell(cx, cz, &h)) return false;
    r->cx = (int16_t)cx; r->cz = (int16_t)cz; r->h = h;
    r->rot = (uint8_t)((h >> 3) & 3);
    int w = r->rot & 1 ? RUIN_D : RUIN_W, d = r->rot & 1 ? RUIN_W : RUIN_D;
    r->x0 = cx * DCELL + 1 + (int)((h >> 5) % (unsigned)(DCELL - 1 - w));
    r->z0 = cz * DCELL + 1 + (int)((h >> 9) % (unsigned)(DCELL - 1 - d));
    int mx, mz;
    ruin_world(r, 7, 5, &mx, &mz);
    r->y0 = height_at(mx, mz);
    if (r->y0 <= SEA + 1 || r->y0 > BUILD_TOP - 8) return false;
    wonder_t wd;
    if (wonder_at(mx, mz, &wd) && (mx - wd.ax) * (mx - wd.ax) + (mz - wd.az) * (mz - wd.az) < 40 * 40) return false;   /* clear of a wonder and its land */
    r->depth = (uint8_t)(8 + (h >> 13) % 7);               /* the pit: a fall of 8..14, 5..11 damage */
    r->prow = (uint8_t)(7 + ((h >> 16) & 1));
    r->gap = (uint8_t)(1 + ((h >> 17) & 1));               /* one-block gaps (two pillars) or two (one) */
    r->trap = (h >> 18) % 3 != 0 ? (uint8_t)(8 + hash4(cx, 2, cz, 67) % 9) : 0;   /* two in three trapped: 8..16 damage */
    r->den = (uint8_t)den_pack_at(mx, mz);                  /* the land's pack dens in its room */
    int fell = (int)(hash4(cx, 3, cz, 67) % 10);   /* one ruin in 10 each has a way fallen in (never two) */
    r->open = (uint8_t)(fell == 6 ? RW_PIT | RW_GATE : fell == 7 ? RW_ROOM | RW_GATE : fell == 8 ? RW_ROOM | RW_PIT : RW_ROOM | RW_PIT | RW_GATE);
    r->flip = (uint8_t)(hash4(cx, 4, cz, 67) & 1);
    if (!(r->open & RW_ROOM)) r->den = 0;
    r->price = (uint8_t)(1 + hash4(cx, 1, cz, 67) % 3);    /* the gate: 1..3 iron (the chest holds 3..10) */
    /* these numbers are build/balance --ruins's: each way and each answer at the trap a real call */
    return true;
}

bool ruin_at(int x, int z, ruin_t *r) { return ruin_in_cell(fdiv(x, DCELL), fdiv(z, DCELL), r); }

void ruin_world(const ruin_t *r, int lx, int lz, int *x, int *z)
{
    int ux, uz;
    if (r->flip) lz = RUIN_D - 1 - lz;     /* mirrored across the hall: the ways swap sides */
    switch (r->rot) {
    case 0:  ux = lx; uz = lz; break;
    case 1:  ux = lz; uz = lx; break;
    case 2:  ux = RUIN_W - 1 - lx; uz = lz; break;
    default: ux = lz; uz = RUIN_W - 1 - lx; break;
    }
    *x = r->x0 + ux; *z = r->z0 + uz;
}

bool ruin_local(const ruin_t *r, int x, int z, int *lx, int *lz)
{
    int ux = x - r->x0, uz = z - r->z0;
    switch (r->rot) {
    case 0:  *lx = ux; *lz = uz; break;
    case 1:  *lx = uz; *lz = ux; break;
    case 2:  *lx = RUIN_W - 1 - ux; *lz = uz; break;
    default: *lx = RUIN_W - 1 - uz; *lz = ux; break;
    }
    if (r->flip) *lz = RUIN_D - 1 - *lz;
    return *lx >= 0 && *lx < RUIN_W && *lz >= 0 && *lz < RUIN_D;
}

int ruin_part(const ruin_t *r, int lx, int lz)
{
    if (lx >= 4 && lx <= 10) {             /* a way that fell in is solid stone: the others are the fork */
        if (!(r->open & RW_ROOM) && lz >= 1 && lz <= 3) return RP_WALL;
        if (!(r->open & RW_GATE) && lz == 5) return RP_WALL;
        if (!(r->open & RW_PIT) && lz >= 7 && lz <= 9) return RP_WALL;
    }
    if (lx == 0 && lz == 5) return RP_DOOR;
    if (lx == 4 && lz == 5) return RP_GATE;
    if (lx == 4 && (lz == 2 || lz == r->prow)) return RP_DOOR;
    if (lx == 10 && (lz == 2 || lz == 5 || lz == r->prow)) return RP_DOOR;
    if (lx == 0 || lx == 4 || lx == 10 || lx == 14 || lz == 0 || lz == 10) return RP_WALL;
    if (lx >= 5 && lx <= 9 && (lz == 4 || lz == 6)) return RP_WALL;
    if (lx >= 5 && lx <= 9 && lz == 5) return RP_CORR;
    if (lx >= 5 && lx <= 9 && lz < 4) return lx == 7 && lz == 1 ? RP_SMALL : RP_ROOM;
    if (lx >= 5 && lx <= 9) {
        bool pillar = lz == r->prow && (r->gap == 1 ? (lx == 6 || lx == 8) : lx == 7);
        return pillar ? RP_PILLAR : RP_PIT;
    }
    if (lx >= 11 && lx <= 13) return lx == 13 && lz == 5 ? RP_CHEST : RP_HALL;
    return RP_HALL;
}

/* The world's column (world.c): stone brick and moss, a cobble footing under, the pit dug down. */
void ruin_column(int x, int z, uint8_t *c)
{
    ruin_t r;
    int lx, lz;
    if (!ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz)) return;
    int y0 = r.y0, h = height_at(x, z), p = ruin_part(&r, lx, lz);
    for (int y = h + 1; y < y0; y++) c[y] = cell_of(COBBLE);                        /* the footing on low ground */
    for (int y = y0 + 6; y <= h + 6 && y < WH; y++) c[y] = cell_of(AIR);           /* cut into a hill, and the trees */
    int z0 = climate_zone0(x, z);                                                   /* built in its own age */
    uint8_t wall = z0 == Z_DESERT ? cell_of(SANDSTONE) : z0 == Z_COLD ? (hash4(x, y0, z, 64) % 3 ? cell_of(STONEBRICK) : cell_of(ICE))
                 : hash4(x, y0, z, 64) % 4 ? cell_of(STONEBRICK) : cell_of(MOSSY);   /* the biome's stone */
    c[y0] = cell_of(STONEBRICK);
    c[y0 + 5] = hash4(x, y0 + 5, z, 65) % 6 == 0 ? cell_of(AIR) : wall;   /* a fallen roof here and there: sky in the room */                      /* four high inside, doors to the roof: room for a jump's head */
    for (int y = y0 + 1; y <= y0 + 4; y++) c[y] = p == RP_WALL || p == RP_GATE ? wall : cell_of(AIR);
    if (p == RP_PIT) for (int y = y0 - r.depth + 1; y <= y0; y++) c[y] = cell_of(AIR);
    if (p == RP_PIT || p == RP_PILLAR) c[y0 - r.depth] = cell_of(STONE);
    if (p == RP_PILLAR) for (int y = y0 - r.depth + 1; y <= y0; y++) c[y] = cell_of(STONEBRICK);
    if (p == RP_SMALL || p == RP_CHEST) c[y0 + 1] = cell_of(CHEST);
}

/* ---------- in play ---------- */

static ruin_t cur;
static bool cur_on, woke, fell, reached;
static int via;                            /* the way this visit took: 0 none yet, 1 + TR_ROOMWAY.. */
static int hud_on;
static uint32_t hud_h;

static int rec_i(const ruin_t *r, bool make)
{
    for (int i = 0; i < MAX_RUINS; i++) if (RR.r[i].on && RR.r[i].cx == r->cx && RR.r[i].cz == r->cz) return i;
    if (!make) return -1;
    int best = 0, bd = -1;
    for (int i = 0; i < MAX_RUINS; i++) {
        if (!RR.r[i].on) { best = i; break; }
        int dx = RR.r[i].cx * DCELL - ffloor(P.x), dz = RR.r[i].cz * DCELL - ffloor(P.z), d = dx * dx + dz * dz;
        if (d > bd) { bd = d; best = i; }
    }
    memset(&RR.r[best], 0, sizeof RR.r[best]);
    RR.r[best].on = 1; RR.r[best].cx = r->cx; RR.r[best].cz = r->cz;
    return best;
}

int ruin_left(const ruin_t *r)
{
    int i = rec_i(r, false), n = r->den - (i >= 0 ? RR.r[i].killed : 0);
    return n > 0 ? n : 0;
}

bool ruin_sprung(const ruin_t *r) { int i = rec_i(r, false); return !r->trap || (i >= 0 && RR.r[i].sprung); }

int ruin_in(int x, int y, int z)          /* the part at a block, -1: not in a ruin */
{
    ruin_t r;
    int lx, lz;
    if (!ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz) || y < r.y0 - r.depth || y > r.y0 + 5) return -1;
    return ruin_part(&r, lx, lz);
}

/* The chamber's or the room's chest: its loot (the chamber's worth more when trapped). */
bool ruin_chest(int x, int y, int z, loot_t *out, int *n)
{
    ruin_t r;
    int lx, lz;
    if (!ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz) || y != r.y0 + 1) return false;
    int p = ruin_part(&r, lx, lz);
    if (p != RP_CHEST && p != RP_SMALL) return false;
    uint32_t h = hash4(r.cx, p, r.cz, 65);
    *n = 0;
    if (p == RP_SMALL) {
        out[(*n)++] = (loot_t){I_IRON, (uint8_t)(1 + h % 3)};
        out[(*n)++] = (loot_t){I_COAL, (uint8_t)(2 + (h >> 4) % 3)};
        return true;
    }
    int i = rec_i(&r, false), rich = r.trap && !(i >= 0 && RR.r[i].sprung == 2);   /* disarmed: the richer half broke */
    int iron = 3 + (int)(h % 5) + (rich ? 3 : 0), gems = (int)((h >> 4) % 2) + rich;
    out[(*n)++] = (loot_t){I_IRON, (uint8_t)iron};
    if (gems) out[(*n)++] = (loot_t){I_GEM, (uint8_t)gems};
    out[(*n)++] = (loot_t){I_COAL, (uint8_t)(2 + (h >> 8) % 3)};
    return true;
}

void ruin_touch(int x, int y, int z, bool pick)
{
    ruin_t r;
    int lx, lz;
    if (!ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz) || y != r.y0 + 1) return;
    if (ruin_part(&r, lx, lz) != RP_CHEST || ruin_sprung(&r)) return;
    RR.r[rec_i(&r, true)].sprung = (uint8_t)(pick ? 2 : 1);
    if (pick) { toast_now("TRAP BROKEN", "HALF THE TREASURE BROKE"); tally_ruin(TR_DISARMED); return; }
    toast_now("THE TRAP WENT OFF", NULL);
    tally_ruin(TR_TRAPPED);
    player_hurt(r.trap, 0, 0, HC_OTHER);
}

static bool open_floor(int x, int y, int z) { return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID); }

static void spawn_one(int q, uint32_t f)   /* the room's q-th (the boldest alive first) */
{
    int bx = 0, bz = 0, bd = -1;
    for (int j = 0; j < 15; j++) {         /* the free spot farthest from the player */
        int x, z;
        ruin_world(&cur, 5 + j % 5, 1 + j / 5, &x, &z);
        if (!open_floor(x, cur.y0 + 1, z)) continue;
        int d = (x - ffloor(P.x)) * (x - ffloor(P.x)) + (z - ffloor(P.z)) * (z - ffloor(P.z)) + (int)(hash4(x, (int)f, z, 66) & 3);
        if (d > bd) { bd = d; bx = x; bz = z; }
    }
    if (bd < 0) return;
    int free_i = mob_slot(MN_PET);                         /* a guard takes a free slot, or a grazer's (never a pet's or a hunter's), by need (mobs.h) */
    if (free_i < 0) return;
    int mx, mz, gene, bold;
    ruin_world(&cur, 7, 2, &mx, &mz);
    den_member(mx, mz, q, cur.den, &gene, &bold);
    mob_t *m = &mobs[free_i];
    memset(m, 0, sizeof *m);
    m->type = MOB_FOX; m->gene = (uint8_t)gene; m->hp = (int16_t)kind_hp(MOB_FOX, gene); m->home = (uint8_t)kind_home(mx, mz);
    m->body = (uint8_t)(1 + kind_trait_in(MOB_FOX, m->gene, m->home, eco_body(mx, mz, 2)));   /* one of its cell's kinds */
    m->pad4 = 1;
    m->x = (float)bx + 0.5f; m->y = (float)(cur.y0 + 1); m->z = (float)bz + 0.5f;
}

void ruin_tick(uint32_t f)
{
    if (f % 6) return;
    int px = ffloor(P.x), py = ffloor(P.y), pz = ffloor(P.z), lx = 0, lz = 0;
    ruin_t r;
    bool at = ruin_at(px, pz, &r) && py >= r.y0 - r.depth - 2 && py <= r.y0 + 6;
    bool near = at && ruin_local(&r, px, pz, &lx, &lz);
    if (at && !near) {                     /* outside: only by the way in */
        int dx, dz;
        ruin_world(&r, 0, 5, &dx, &dz);
        near = (px - dx) * (px - dx) + (pz - dz) * (pz - dz) <= 16;
        lx = lz = -1;
    }
    if (!near || !cur_on || cur.cx != r.cx || cur.cz != r.cz) {
        if (cur_on) for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pad4 && mobs[i].type == MOB_FOX && !mobs[i].pet) mobs[i].type = 0;   /* left: its hunters go back in */
        cur_on = near; woke = fell = reached = false; via = 0;
        if (near) { cur = r; tally_ruin(TR_SEEN); }
    }
    hud_on = cur_on;
    if (!cur_on || P.hp <= 0) return;
    int part = lx >= 0 ? ruin_part(&cur, lx, lz) : -1;
    if (part == RP_ROOM && py >= cur.y0 && py <= cur.y0 + 3 && !woke) {
        woke = true;
        if (ruin_left(&cur)) { sfx_at(SFX_GROWL, P.x, P.y + 1, P.z); tally_ruin(TR_WOKE); }
    }
    if (!reached) {                        /* which way it went: the last part of a way before the chamber */
        if (part == RP_ROOM) via = 1 + TR_BY_ROOM;
        else if ((part == RP_PIT || part == RP_PILLAR) && py > cur.y0) via = 1 + TR_BY_PIT;
        else if (part == RP_CORR) via = 1 + TR_BY_GATE;
        if (lx >= 11 && lx <= 13 && py > cur.y0 && py <= cur.y0 + 4) { reached = true; if (via) tally_ruin(via - 1); }
    }
    if (part == RP_PIT && P.y < (float)cur.y0 - 0.5f && !fell) { fell = true; tally_ruin(TR_FELL); }
    if (woke) {
        int out = 0;
        for (int i = 0; i < MAX_MOBS; i++) out += mobs[i].type == MOB_FOX && mobs[i].pad4 && !mobs[i].pet && !mobs[i].dying;
        if (out < ruin_left(&cur)) spawn_one(ruin_left(&cur) - 1 - out, f);
    }
}

/* The shell holds: a ruin's walls, floor, roof and closed gate can't be dug (its ways are the call). */
bool ruin_holds(int x, int y, int z)
{
    ruin_t r;
    int lx, lz;
    if (M.mode == MODE_CREATIVE || !ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz) || y < r.y0 || y > r.y0 + 5) return false;
    int p = ruin_part(&r, lx, lz);
    if (y == r.y0 + 5 || p == RP_WALL || p == RP_GATE) return true;
    return y == r.y0 && p != RP_PIT;
}

/* The pit takes no blocks: its jumps are the way (bridged, it would be the hall). */
bool ruin_no_place(int x, int y, int z)
{
    ruin_t r;
    int lx, lz;
    if (M.mode == MODE_CREATIVE || !ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz)) return false;
    if (ruin_part(&r, lx, lz) != RP_PIT || y <= r.y0 - r.depth || y > r.y0 + 4) return false;
    toast_now("THE PIT TAKES NO BLOCKS", "OUT: DIG THROUGH ITS SIDE");   /* answer */
    return true;
}

/* The gate, used: its price in iron paid, it opens (for good: the world keeps the edit). */
bool ruin_gate_use(int x, int y, int z)
{
    ruin_t r;
    int lx, lz;
    if (M.mode == MODE_CREATIVE || !ruin_at(x, z, &r) || !ruin_local(&r, x, z, &lx, &lz) || ruin_part(&r, lx, lz) != RP_GATE
        || y <= r.y0 || y > r.y0 + 4) return false;
    char a[40], b[40];
    int have = inv_count(I_IRON);
    if (have < r.price) {
        ui_fmt(a, sizeof a, "THE GATE: %d IRON", r.price);
        ui_fmt(b, sizeof b, "YOU HAVE %d", have);
        toast_now(a, b);
        return true;
    }
    inv_take(I_IRON, r.price);
    tally_spent(I_IRON, r.price);
    for (int yy = r.y0 + 1; yy <= r.y0 + 4; yy++) set_block(x, yy, z, AIR);
    ui_fmt(a, sizeof a, "THE GATE OPENS: %d IRON", r.price);
    toast_now(a, NULL);
    sfx(SFX_OK);
    tally_ruin(TR_PAID);
    return true;
}

void ruin_killed(void)
{
    if (!cur_on) return;
    int i = rec_i(&cur, true);
    if (RR.r[i].killed < 255) RR.r[i].killed++;
    if (!ruin_left(&cur)) tally_ruin(TR_CLEARED);
}

bool ruin_hud(char l[3][48], int *col)
{
    hud_h = 0;
    if (!hud_on || !cur_on) return false;
    int left = ruin_left(&cur), x, z;
    char room[24];
    if (left) ui_fmt(room, sizeof room, "%d HUNTER%s", left, left == 1 ? "" : "S");
    else ui_fmt(room, sizeof room, "CLEAR");
    if (!(cur.open & RW_ROOM)) ui_fmt(l[0], 48, "RUIN: NO ROOM, PIT FALL %d", cur.depth - 3);
    else if (!(cur.open & RW_PIT)) ui_fmt(l[0], 48, "RUIN: ROOM %s, NO PIT", room);
    else ui_fmt(l[0], 48, "RUIN: ROOM %s, OR PIT FALL %d", room, cur.depth - 3);
    int gx, gz;
    ruin_world(&cur, 4, 5, &gx, &gz);
    char pit[24], gate[16];
    if (cur.open & RW_PIT) ui_fmt(pit, sizeof pit, "PIT: %d JUMPS OVER %d", 4 - cur.gap, cur.gap); else ui_fmt(pit, sizeof pit, "NO PIT");
    if (!(cur.open & RW_GATE)) ui_fmt(gate, sizeof gate, "NO GATE");
    else if (get(gx, cur.y0 + 1, gz) == AIR) ui_fmt(gate, sizeof gate, "GATE: OPEN");
    else ui_fmt(gate, sizeof gate, "GATE: %d IRON", cur.price);
    ui_fmt(l[1], 48, "%s. %s", pit, gate);
    ruin_world(&cur, 13, 5, &x, &z);
    if (get(x, cur.y0 + 1, z) != CHEST) ui_fmt(l[2], 48, "CHEST: TAKEN");
    else if (!ruin_sprung(&cur)) ui_fmt(l[2], 48, "CHEST TRAP %d DAMAGE, OR PICK: -3 IRON -1 GEM", cur.trap);
    else {
        loot_t lo[3];
        int n, len;
        ruin_chest(x, cur.y0 + 1, z, lo, &n);
        ui_fmt(l[2], 48, "CHEST:");
        for (int i = 0; i < n; i++) { len = (int)strlen(l[2]); ui_fmt(l[2] + len, 48 - len, " %d %s", lo[i].n, lo[i].id == I_IRON ? "IRON" : lo[i].id == I_GEM ? "GEM" : "COAL"); }
    }
    *col = left > 0 || !ruin_sprung(&cur);
    hud_h = (uint32_t)(get(gx, cur.y0 + 1, gz) == AIR) << 30;
    hud_h ^= ((uint32_t)left | (uint32_t)ruin_sprung(&cur) << 4 | (uint32_t)(get(x, cur.y0 + 1, z) == CHEST) << 5) ^ ((uint32_t)cur.cx << 6) ^ ((uint32_t)cur.cz << 18);
    hud_h = hud_h * 2654435761u + 1u;
    return true;
}

uint32_t ruin_sig(void) { char l[3][48]; int c; return ruin_hud(l, &c) ? hud_h : 0; }

void ruins_clear(void) { memset(&RR, 0, sizeof RR); cur_on = woke = fell = reached = false; via = 0; hud_on = 0; }
bool ruins_save(void) { RR.magic = RUINS_MAGIC; return svc_save_write(&RR, sizeof RR); }
size_t ruins_size(void) { return sizeof RR; }
void ruins_load(bool there)
{
    if (!there || !svc_load_read(&RR, sizeof RR) || RR.magic != RUINS_MAGIC) memset(&RR, 0, sizeof RR);
    cur_on = woke = fell = reached = false; via = 0; hud_on = 0;
}
size_t ruins_ram(void) { return sizeof RR + sizeof cur + sizeof cur_on + sizeof woke + sizeof fell + sizeof reached + sizeof via + sizeof hud_on + sizeof hud_h; }
