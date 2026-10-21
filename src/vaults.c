/*
 * vaults.c - the minutes layer (milestone 10, KEEPER): a vault's rooms, their Glooms and chests.
 *
 * world.c carves the rooms (vault_in_cell); this file runs them. At each door the HUD shows what is
 * inside: the Glooms left (the count after kills and calm), how many the torches inside calm, and the
 * chest. The answers are the player's: go in, light torches first (each calms one, at most half the
 * room), eat first, or leave. A room wakes when the player steps into it (its walls and doorway too)
 * or touches its chest; its Glooms come all at once, or as fast as there is room for them. Nothing
 * respawns: each kill is kept in the save, so a bag dropped in a room is guarded by the ones left.
 *
 * The numbers are build/balance --vaults' fitted curve: a room's count is Poisson(0.9 + 1.2 d + 0.4 d^2
 * + distance / 160), its chest 0.8 (d + 1) x (3..9) minutes, the last room's 2.5x. Distance is from the
 * nearest hub (spawn or a light the player lit), so lighting lights near a vault lowers its count.
 */
#include "lightkeep.h"

#define HUB_MAX  320                       /* blocks: the distance term stops growing here */
#define IRON_MIN 0.5f                      /* minutes of gathering an iron ingot saves (build/mine: 0.3-0.5 in a tunnel, hal_frontier the same) */
#define GEM_MIN  10                        /* and a sky gem */

typedef struct {
    int16_t cx, cz;
    uint8_t killed[VROOMS], on;
} vrec_t;

static struct {
    uint32_t magic;
    vrec_t   r[MAX_VAULTS];
} VR;
#define VAULTS_MAGIC 0x564C5431u           /* "VLT1" */

/* The kit (milestone 11, gap K: skill over stock): KIT torches and meals a vault a day, split at its door
 * (DOWN cycles the split, the last one is the default) and committed by the first room woken or the first
 * one used. Past it, a torch or a meal in its rooms is refused, so a chest by the door restocks nothing.
 * Leaving shows the trade (what came out for what it took); emptying a vault with fewer is the record. */
#define KIT 6
static struct {
    uint32_t magic;
    struct { uint16_t day; uint8_t t, f, ut, uf, on, pad; } k[MAX_VAULTS];   /* by VR.r's index */
    uint8_t last_t, best, pad[2];          /* the last split's torches; fewest used to empty a vault, + 1 (0 none) */
} VK;
#define KIT_MAGIC 0x564B4954u              /* "VKIT" */

static vault_t cur;                        /* the vault the player is in or at (cur_on) */
static bool cur_on;
static int  hud_room = -1, hud_left, hud_calm, hud_max, hud_chest;   /* what the HUD shows */
static uint32_t hud_s;

static int hdist(float dx, float dz)       /* the straight line, within 8% */
{
    float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
}

static float unit(uint32_t h) { return (float)(h >> 8) * (1.0f / 16777216.0f); }

static float exp_neg(float l)              /* e^-l for l in 0..16: (1 - l/64)^64 */
{
    float x = 1.0f - l / 64.0f;
    if (x <= 0) return 0;
    for (int i = 0; i < 6; i++) x *= x;
    return x;
}

/* Blocks from the nearest hub: spawn, or a light the player lit. */

int vault_count(const vault_t *v, int k)
{
    float l = 0.9f + 1.2f * (float)k + 0.4f * (float)(k * k) + (float)hub_dist((float)(v->x0 + 9), (float)(v->z0 + 6)) / 160.0f;
    float u = unit(hash4(v->cx, k, v->cz, 70)), p = exp_neg(l), f = p;   /* the inverse CDF: one draw, more as l grows */
    int n = 0;
    while (u > f && n < 20) { n++; p *= l / (float)n; f += p; }
    return n;
}

static vrec_t *rec(const vault_t *v, bool make)
{
    for (int i = 0; i < MAX_VAULTS; i++) if (VR.r[i].on && VR.r[i].cx == v->cx && VR.r[i].cz == v->cz) return &VR.r[i];
    if (!make) return NULL;
    int best = -1, bd = -1;
    for (int i = 0; i < MAX_VAULTS; i++) {                 /* a free one, else the farthest from the player */
        if (!VR.r[i].on) { best = i; break; }
        int d = hdist((float)(VR.r[i].cx * DCELL) - P.x, (float)(VR.r[i].cz * DCELL) - P.z);
        if (d > bd) { bd = d; best = i; }
    }
    memset(&VR.r[best], 0, sizeof VR.r[best]);
    memset(&VK.k[best], 0, sizeof VK.k[best]);
    VR.r[best].on = 1; VR.r[best].cx = v->cx; VR.r[best].cz = v->cz;
    return &VR.r[best];
}

int vault_kills(int cx, int cz, int k)
{
    for (int i = 0; i < MAX_VAULTS; i++) if (VR.r[i].on && VR.r[i].cx == cx && VR.r[i].cz == cz) return VR.r[i].killed[k];
    return 0;
}

static int torches_in(const vault_t *v, int k)
{
    int n = 0;
    for (int y = v->y0 + 1; y <= v->y0 + 3; y++)
        for (int z = v->rz[k] + 1; z <= v->rz[k] + 5; z++)
            for (int x = v->rx[k] + 1; x <= v->rx[k] + 5; x++) n += get(x, y, z) == TORCH;
    return n;
}

void vault_state(const vault_t *v, int k, int *left, int *calm, int *calm_max)
{
    const vrec_t *r = rec(v, false);
    int c = vault_count(v, k), dead = r ? r->killed[k] : 0;
    *calm_max = c / 2;
    *calm = torches_in(v, k);
    if (*calm > *calm_max) *calm = *calm_max;
    *left = c - dead - *calm;
    if (*left < 0) *left = 0;
}

/* The chest: iron and gems worth its minutes, coal for torches; one in 16 a rare one (+3 gems). */
int vault_loot(const vault_t *v, int k, loot_t *out, bool *rare)
{
    uint32_t h = hash4(v->cx, k, v->cz, 71);
    float m = 0.8f * (float)(k + 1) * (3.0f + 6.0f * unit(h)) * (k == v->n - 1 ? 2.5f : 1.0f);
    int gems = (int)(m / GEM_MIN), iron = (int)((m - (float)(gems * GEM_MIN)) / IRON_MIN + 0.5f), n = 0;
    *rare = (h & 15) == 0;
    if (*rare) gems += 3;
    if (iron > 0) out[n++] = (loot_t){I_IRON, (uint8_t)iron};
    if (gems > 0) out[n++] = (loot_t){I_GEM, (uint8_t)gems};
    out[n++] = (loot_t){I_COAL, (uint8_t)(2 + (h >> 4) % 4)};
    return n;
}

bool vault_chest(int x, int y, int z, vault_t *v, int *k)
{
    if (!vault_at(x, z, v) || y != v->y0 + 1) return false;
    for (int i = 0; i < v->n; i++) if (x == v->kx[i] && z == v->kz[i]) { *k = i; return true; }
    return false;
}

int vault_room_in(int x, int y, int z)
{
    vault_t v;
    bool wall, door;
    if (!vault_at(x, z, &v) || y < v.y0 || y > v.y0 + 4) return -1;
    return vault_room_col(&v, x, z, &wall, &door);
}

static int woke = -1;                      /* the room awake in cur (-1 none) */
static bool tripped;                       /* this trip into cur is counted (the tally) */

static int door_t = -1;                   /* the split picked at the door, not yet committed (-1: the last) */
static int trip_ut, trip_uf;               /* the kit used when this trip began */
static uint8_t trip_chests;                /* the chests there when it began */

static int kit_i(void) { return (int)(rec(&cur, true) - VR.r); }
static int kit_find(void) { const vrec_t *r = rec(&cur, false); return r ? (int)(r - VR.r) : -1; }   /* looking makes no record */
static bool kit_today(void) { int i = kit_find(); return i >= 0 && VK.k[i].on && VK.k[i].day == (uint16_t)M.day; }
static int kit_split(void) { return door_t >= 0 ? door_t : VK.last_t; }

static void trip_begin(void)               /* the first room woken or the first kit item used: the kit is set */
{
    if (tripped) return;
    tripped = true;
    tally_vault(TV_TRIP);
    int i = kit_i();
    if (!kit_today()) {
        VK.k[i].on = 1; VK.k[i].day = (uint16_t)M.day;
        VK.k[i].t = (uint8_t)kit_split(); VK.k[i].f = (uint8_t)(KIT - VK.k[i].t); VK.k[i].ut = VK.k[i].uf = 0;
        VK.last_t = VK.k[i].t;
    }
    door_t = -1;
    trip_ut = VK.k[i].ut; trip_uf = VK.k[i].uf;
    trip_chests = 0;
    for (int k = 0; k < cur.n; k++) if (get(cur.kx[k], cur.y0 + 1, cur.kz[k]) == CHEST) trip_chests |= (uint8_t)(1u << k);
}

bool vault_kit_next(void)
{
    if (!cur_on || hud_room < 0 || tripped || kit_today()) return false;
    door_t = (kit_split() + 1) % (KIT + 1);
    sfx(SFX_OK);
    return true;
}

bool vault_kit_take(int meal)
{
    if (!cur_on || M.mode == MODE_CREATIVE) return true;
    trip_begin();
    int i = kit_i();
    uint8_t *u = meal ? &VK.k[i].uf : &VK.k[i].ut, n = meal ? VK.k[i].f : VK.k[i].t;
    if (*u >= n) {
        toast_now(meal ? "NO MEALS LEFT" : "NO TORCHES LEFT", "6 A DAY FOR EACH DUNGEON");
        sfx(SFX_NO);
        return false;
    }
    (*u)++;
    return true;
}

static void trip_end(void)                 /* the player left cur: the trade, and the record if it is empty */
{
    int i = kit_i(), ut = VK.k[i].ut - trip_ut, uf = VK.k[i].uf - trip_uf, iron = 0, gems = 0, left_all = 0;
    for (int k = 0; k < cur.n; k++) {
        int left, calm, cm;
        vault_state(&cur, k, &left, &calm, &cm);
        left_all += left;
        if (!(trip_chests >> k & 1) || get(cur.kx[k], cur.y0 + 1, cur.kz[k]) == CHEST) continue;
        loot_t lo[3];
        bool rare;
        int n = vault_loot(&cur, k, lo, &rare);
        for (int j = 0; j < n; j++) { if (lo[j].id == I_IRON) iron += lo[j].n; if (lo[j].id == I_GEM) gems += lo[j].n; }
    }
    char a[48], b[48];
    ui_fmt(a, sizeof a, "%s %d IRON %d GEM%s", left_all ? "DUNGEON:" : "DUNGEON EMPTIED:", iron, gems, gems == 1 ? "" : "S");
    ui_fmt(b, sizeof b, "FOR %d TORCH%s %d MEAL%s", ut, ut == 1 ? "" : "ES", uf, uf == 1 ? "" : "S");
    if (!left_all) {                       /* the record: the whole day's kit used on it */
        int used = VK.k[i].ut + VK.k[i].uf, len = (int)strlen(b);
        if (!VK.best || used + 1 < VK.best) { VK.best = (uint8_t)(used + 1); ui_fmt(b + len, (int)sizeof b - len, ", A NEW BEST"); }
        else ui_fmt(b + len, (int)sizeof b - len, ", BEST %d", VK.best - 1);
    }
    if (iron || gems || ut || uf || !left_all) toast(a, b);
}

static void wake(int k)
{
    if (woke == k) return;
    woke = k;
    trip_begin();
    tally_vault(TV_ROOM);
    int left, calm, cm;
    vault_state(&cur, k, &left, &calm, &cm);
    if (left) sfx_at(SFX_GROWL, (float)cur.rx[k] + 3.5f, (float)cur.y0 + 2, (float)cur.rz[k] + 3.5f);
}

/* Another vault is now the one played. The last one's Glooms still out go back to their rooms: they were
 * not killed, so they are still its count (left as ordinary Glooms, a room woken again sent them twice). */
static void vault_switch(const vault_t *v)
{
    if (cur_on && tripped) trip_end();
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].room && !mobs[i].dying) mobs[i].type = 0;
    cur = *v; cur_on = true; woke = -1; tripped = false; door_t = -1;
}

/* A vault's chest is locked while its room has Glooms left (after kills and calm); trying it wakes the room. */
bool vault_locked(int x, int y, int z)
{
    vault_t v;
    int k, left, calm, cm;
    if (M.mode == MODE_CREATIVE || !vault_chest(x, y, z, &v, &k)) return false;
    vault_touch(x, y, z);
    vault_state(&v, k, &left, &calm, &cm);
    return left > 0;
}

void vault_touch(int x, int y, int z)
{
    vault_t v;
    int k;
    if (M.mode == MODE_CREATIVE || !vault_chest(x, y, z, &v, &k)) return;
    if (!cur_on || cur.cx != v.cx || cur.cz != v.cz) vault_switch(&v);
    wake(k);
}

static bool open_floor(int x, int y, int z)
{
    return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID);
}

/* One more of room k's Glooms, at the free spot farthest from the player. */
static bool spawn_one(int k, uint32_t f)
{
    int free_i = -1;
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) { free_i = i; break; }
    if (free_i < 0) return false;
    int bx = 0, bz = 0, bd = -1, y = cur.y0 + 1;
    uint32_t h = hash4(cur.cx, k, cur.cz, f);
    for (int j = 0; j < 25; j++) {
        int x = cur.rx[k] + 1 + j % 5, z = cur.rz[k] + 1 + j / 5;
        if (!open_floor(x, y, z)) continue;
        bool taken = false;
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && ffloor(mobs[i].x) == x && ffloor(mobs[i].z) == z) taken = true;
        if (taken) continue;
        int d = hdist((float)x + 0.5f - P.x, (float)z + 0.5f - P.z) * 8 + (int)((h >> j) & 7);   /* far, a little varied */
        if (d > bd) { bd = d; bx = x; bz = z; }
    }
    if (bd < 0) return false;
    mob_t *m = &mobs[free_i];
    memset(m, 0, sizeof *m);
    m->type = MOB_GLOOM; m->hp = 20; m->room = (uint8_t)(k + 1);
    m->x = (float)bx + 0.5f; m->y = (float)y; m->z = (float)bz + 0.5f;
    return true;
}

void vault_killed(int tag)
{
    int k = tag - 1;
    if (!cur_on || k < 0 || k >= cur.n) return;
    vrec_t *r = rec(&cur, true);
    if (r->killed[k] < 255) r->killed[k]++;
    int left, calm, cm;
    vault_state(&cur, k, &left, &calm, &cm);
    if (!left) tally_vault(TV_CLEAR);
}

void vault_tick(uint32_t f)
{
    if (f % 6) return;
    int px = ffloor(P.x), py = ffloor(P.y), pz = ffloor(P.z);
    vault_t v;
    bool at = M.mode != MODE_CREATIVE && vault_at(px, pz, &v) && py >= v.y0 - 3 && py <= v.y0 + 6;
    if (cur_on && !at && woke >= 0) {                     /* stepped out: the trip ends, the vault stays this one */
        if (tripped) trip_end();
        woke = -1; tripped = false; door_t = -1;
    }
    if (at && (!cur_on || cur.cx != v.cx || cur.cz != v.cz)) {
        vault_switch(&v);
    }
    hud_room = -1;
    if (!cur_on || P.hp <= 0) return;
    bool wall, door;
    int in = py >= cur.y0 && py <= cur.y0 + 3 ? vault_room_col(&cur, px, pz, &wall, &door) : -1;
    if (in >= 0) wake(in);
    if (woke >= 0) {                                       /* the awake room: as many out as are left */
        int left, calm, cm, out = 0;
        vault_state(&cur, woke, &left, &calm, &cm);
        for (int i = 0; i < MAX_MOBS; i++) out += mobs[i].type == MOB_GLOOM && mobs[i].room == woke + 1 && !mobs[i].dying;
        if (out < left) spawn_one(woke, f);
    }
    /* the HUD: the room the player is in while Glooms are left in it, else the next door's room */
    int show = -1;
    if (in >= 0) {
        int left, calm, cm;
        vault_state(&cur, in, &left, &calm, &cm);
        show = left || in == cur.n - 1 ? in : in + 1;
        if (wall && door && in > 0 && px == cur.dx[in] && pz == cur.dz[in]) show = in;   /* in the doorway: the room ahead */
    } else if (hdist((float)cur.dx[0] + 0.5f - P.x, (float)cur.dz[0] + 0.5f - P.z) <= 4) show = 0;   /* outside, at the way in */
    if (show < 0) return;
    hud_room = show;
    vault_state(&cur, show, &hud_left, &hud_calm, &hud_max);
    int b = get(cur.kx[show], cur.y0 + 1, cur.kz[show]);
    hud_chest = b == CHEST;
}

bool vault_hud(char l[3][48], int *col)
{
    if (hud_room < 0 || !cur_on) return false;
    if (hud_left) ui_fmt(l[0], 48, "ROOM %d OF %d: %d GLOOM%s", hud_room + 1, cur.n, hud_left, hud_left == 1 ? "" : "S");
    else ui_fmt(l[0], 48, "ROOM %d OF %d: CLEAR", hud_room + 1, cur.n);
    if (hud_max) ui_fmt(l[1], 48, "TORCHES CALM %d OF %d,", hud_calm, hud_max);
    else ui_fmt(l[1], 48, "TOO FEW TO CALM,");
    int i = kit_find(), len = (int)strlen(l[1]);
    if (i >= 0 && (tripped || kit_today())) ui_fmt(l[1] + len, 48 - len, " LEFT: %d TORCH %d MEAL", VK.k[i].t - VK.k[i].ut, VK.k[i].f - VK.k[i].uf);
    else ui_fmt(l[1] + len, 48 - len, " TAKE %d TORCH %d MEAL (DOWN)", kit_split(), KIT - kit_split());
    if (!hud_chest) ui_fmt(l[2], 48, "CHEST: TAKEN");
    else {
        loot_t lo[3];
        bool rare;
        int n = vault_loot(&cur, hud_room, lo, &rare), len;
        ui_fmt(l[2], 48, "%s%sCHEST:", hud_left ? "LOCKED " : "", rare ? "RARE " : "");
        for (int i = 0; i < n; i++) {
            len = (int)strlen(l[2]);
            ui_fmt(l[2] + len, 48 - len, " %d %s", lo[i].n, lo[i].id == I_IRON ? "IRON" : lo[i].id == I_GEM ? "GEM" : "COAL");
        }
    }
    *col = hud_left > 0;
    return true;
}

uint32_t vault_sig(void)
{
    if (hud_room < 0 || !cur_on) return 0;
    hud_s = (uint32_t)(hud_room + 1) | (uint32_t)hud_left << 4 | (uint32_t)hud_calm << 10 | (uint32_t)hud_max << 15 |
            (uint32_t)hud_chest << 20 | (uint32_t)cur.n << 21;
    int i = kit_find();
    if (i >= 0) hud_s ^= (uint32_t)VK.k[i].ut << 27 ^ (uint32_t)VK.k[i].uf << 29;
    hud_s ^= (uint32_t)(kit_split() + 1) << 24 ^ (uint32_t)tripped << 31;
    return hud_s * 2654435761u + 1u;
}

void vaults_clear(void) { memset(&VR, 0, sizeof VR); memset(&VK, 0, sizeof VK); VK.last_t = KIT / 2; cur_on = false; woke = -1; hud_room = -1; door_t = -1; }
bool vaults_kit_save(void) { VK.magic = KIT_MAGIC; return svc_save_write(&VK, sizeof VK); }
size_t vaults_kit_size(void) { return sizeof VK; }
void vaults_kit_load(bool there)
{
    if (!there || !svc_load_read(&VK, sizeof VK) || VK.magic != KIT_MAGIC || VK.last_t > KIT) { memset(&VK, 0, sizeof VK); VK.last_t = KIT / 2; }
}
bool vaults_save(void) { VR.magic = VAULTS_MAGIC; return svc_save_write(&VR, sizeof VR); }
size_t vaults_size(void) { return sizeof VR; }
void vaults_load(bool there)
{
    if (!there || !svc_load_read(&VR, sizeof VR) || VR.magic != VAULTS_MAGIC) memset(&VR, 0, sizeof VR);
    cur_on = false; woke = -1; hud_room = -1; door_t = -1;
}
size_t vaults_ram(void) { return sizeof VR + sizeof VK + 4 * sizeof(int) + sizeof cur + sizeof cur_on + sizeof woke + 6 * sizeof(int) + sizeof hud_s; }
