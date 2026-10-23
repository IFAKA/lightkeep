/*
 * tally.c - everything a visit did, counted: the diary (diary.c) says where the time
 * went, this says what with. Per item: mined, placed, crafted, got (picked up, looted,
 * crafted: whatever went into the bag), lost (did not fit), spent (into a recipe,
 * eaten), broken (tools). Per screen: opened, seconds, presses. The buttons in play,
 * the hotbar slot held each second, hurts and deaths by cause, hunters defeated and pets
 * tamed by kind, the blocks walked, the deepest dig, the time under water, and when
 * the first screen opened and the first thing was crafted. build/report --tally reads it.
 *
 * One record of 1 KB per visit, TALLY_N kept, the oldest overwritten; it carries the
 * diary record's seq and is written right after it (5 s in, each minute, at the end),
 * so the two always describe the same visit (a diary older than the tally: empty
 * records first). Counts saturate (255, 65535).
 */
#include <math.h>
#include "lightkeep.h"

static tally_t T;
static bool    on;
static int     prev_scr = -1, prev_sel = -1;
static float   wx, wz;
static bool    was_ground = true;
static uint16_t secs;                      /* seconds in the visit */

static void add8(uint8_t *c, int n) { int v = *c + n; *c = (uint8_t)(v > 255 ? 255 : v); }
static void add16(uint16_t *c, int n) { int v = *c + n; *c = (uint16_t)(v > 65535 ? 65535 : v); }
static bool idok(int id) { return id > 0 && id < TY_ID; }

void tally_begin(void)
{
    memset(&T, 0, sizeof T);
    T.ver = 2;
    on = true;
    prev_scr = scr; prev_sel = P.sel;
    wx = P.x; wz = P.z; was_ground = true; secs = 0;
}

void tally_frame(const input_t *in)
{
    if (!on) return;
    if (scr != prev_scr) {
        if (scr != SC_PLAY && scr < TY_SCR) { add8(&T.scr_open[scr], 1); if (!T.first_menu) T.first_menu = (uint16_t)(secs + 1); }
        prev_scr = scr;
    }
    unsigned p = in->pressed;
    for (int b = 0; b < 16; b++)
        if (p & (1u << b)) {
            if (scr == SC_PLAY) add16(&T.btn[b], 1);
            else if (scr < TY_SCR) add16(&T.scr_press[scr], 1);
        }
    if (scr == SC_PLAY) {
        if (P.sel != prev_sel) { if (prev_sel >= 0) tally_ev(TE_SEL); prev_sel = P.sel; }
        if (was_ground && !P.on_ground && P.vy > 0.25f) tally_ev(TE_JUMP);
        was_ground = P.on_ground;
    }
}

void tally_tick(void)
{
    if (!on) return;
    if (secs < 65535) secs++;
    if (scr < TY_SCR) add16(&T.scr_secs[scr], 1);          /* [SC_PLAY]: the seconds in play */
    if (scr == SC_PLAY && P.sel >= 0 && P.sel < 9) add16(&T.hb_secs[P.sel], 1);
    float dx = P.x - wx, dz = P.z - wz, d = sqrtf(dx * dx + dz * dz);
    if (d < 20.0f) add16(&T.walked, (int)(d + 0.5f));      /* (more in a second: a trip by light, not a walk) */
    wx = P.x; wz = P.z;
    int under = height_at(ffloor(P.x), ffloor(P.z)) - ffloor(P.y);
    if (under > T.deepest) T.deepest = (uint16_t)under;
    if (P.air < 300) add16(&T.wet, 1);
    if (scr == SC_PLAY && M.mode != MODE_CREATIVE && T.scr_secs[SC_PLAY] % 60 == 0) {   /* the food stock, once a minute */
        int f = food_stock();
        add8(&T.food_s[f < 40 ? f / 10 : f <= 45 ? 4 : f < 60 ? 5 : f < 80 ? 6 : 7], 1);
    }
}

void tally_put(uint32_t seq)
{
    if (!on || !seq) return;
    T.seq = seq;
    size_t off = (size_t)((seq - 1) % TALLY_N) * sizeof T;
    static const tally_t zero;
    for (size_t n = svc_blob_size(TALLY_BLOB); n < off; n += sizeof T)   /* the diary is older than the tally: empty records before */
        if (n % sizeof T || !svc_blob_write(TALLY_BLOB, n, &zero, sizeof T)) return;
    if (svc_blob_write(TALLY_BLOB, off, &T, sizeof T)) svc_blob_sync(TALLY_BLOB);
}

void tally_mined(int id)  { if (on && idok(id)) add8(&T.mined[id], 1); }
void tally_placed(int id) { if (on && idok(id)) add8(&T.placed[id], 1); }
void tally_broke(int id)  { if (on && idok(id)) add8(&T.broke[id], 1); }
void tally_ev(int e)      { if (on && e >= 0 && e < NTE) add16(&T.ev[e], 1); }
void tally_lit(void)      { if (on && !T.first_lit) T.first_lit = (uint16_t)(secs + 1); }
void tally_kill(int type) { if (on && type >= 0 && type < 8) add8(&T.kills[type], 1); }
void tally_swing(bool full) { if (on) add16(&T.swings[full ? 0 : 1], 1); }
void tally_miss(void) { if (on) add16(&T.swings[2], 1); }
void tally_wild(bool meat) { if (on) add8(&T.wild[meat ? 0 : 1], 1); }
void tally_tamed(int type) { if (on && type >= 0 && type < 8) add8(&T.tamed[type], 1); }
void tally_spent(int id, int n) { if (on && idok(id)) add8(&T.spent[id], n); }

void tally_crafted(int id)
{
    if (!on || !idok(id)) return;
    add8(&T.crafted[id], 1);
    if (!T.first_craft) T.first_craft = (uint16_t)(secs + 1);
}

void tally_got(int id, int n, int left)
{
    if (!on || !idok(id)) return;
    add8(&T.got[id], n - left);
    if (left) { add8(&T.lost[id], left); tally_ev(TE_FULL); }
}

void tally_hurt(int cause, int hp, bool died)
{
    if (!on || cause < 0 || cause >= NHC) return;
    add8(&T.hurt_by[cause], 1);
    add16(&T.hp_by[cause], hp);
    if (died) add8(&T.died_by[cause], 1);
    if (died && vault_room_in(ffloor(P.x), ffloor(P.y), ffloor(P.z)) >= 0) tally_vault(TV_DIED);
    if (died && ruin_in(ffloor(P.x), ffloor(P.y), ffloor(P.z)) >= 0) tally_ruin(TR_DIED);
}

const tally_t *tally_now(void) { return &T; }

void tally_ruin(int e) { if (on && e >= 0 && e < NTR) add8(&T.ruin[e], 1); }
void tally_dark(int e) { if (on && e >= 0 && e < NTD) add8(&T.dark[e], 1); }

static int kit_bin(int n) { return n <= 4 ? n : n <= 6 ? 5 : n <= 9 ? 6 : 7; }

void tally_vault(int e)
{
    if (!on || e < 0 || e >= NTV) return;
    add8(&T.vault[e], 1);
    if (e != TV_TRIP) return;
    int food = 0;
    for (int id = 1; id < NITEM; id++) if (items[id].kind == K_FOOD) food += inv_count(id);
    add8(&T.kit_t[kit_bin(inv_count(TORCH))], 1);
    add8(&T.kit_f[kit_bin(food)], 1);
}

bool tally_get(uint32_t seq, tally_t *t)
{
    if (!seq) return false;
    if (on && T.seq == seq) { *t = T; return true; }
    return svc_blob_read(TALLY_BLOB, (size_t)((seq - 1) % TALLY_N) * sizeof *t, t, sizeof *t) && t->seq == seq;
}

size_t tally_ram(void) { return sizeof T + sizeof on + sizeof prev_scr + sizeof prev_sel + sizeof wx + sizeof wz + sizeof was_ground + sizeof secs; }
