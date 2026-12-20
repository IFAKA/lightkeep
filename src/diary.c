/*
 * diary.c - the play diary: what each visit to a world was, kept on flash for
 * build/report, so the design is judged on how the game is played, not on models.
 *
 * A visit is from opening a world to leaving it. Each second in it counts as one
 * kind of play, the first that fits: IDLE (nothing touched for 20 s), PHOTO (the
 * camera or the photos), MENU (any other screen), FIGHT (hurt, or a hunter
 * defeated), BUILD (a block placed), DIG (a block mined or being mined), MOVE (a
 * block and a half or more from a second ago), STILL (the rest: looking around,
 * waiting). After dark and underground are counted beside it. The record also has
 * what the goodbye card lists, the last thing that happened before the end and
 * how long before, and how it ended: the menu, the parents' time limit, the
 * window closed, or nothing (the power went: its last write stays).
 *
 * The records sit in one blob, DIARY_N of 64 bytes, the oldest overwritten. The
 * open one is written 5 s in, then once a minute (half a minute after the
 * profile's own write, so two writes never stall one frame) and at the end.
 * The newest is the one with the highest number: no header to keep in step.
 */
#include "lightkeep.h"

#define IDLE_F  (20 * TARGET_FPS)         /* untouched this long: idle */

static diary_t  R;                         /* the visit being kept (and the last one, once over) */
static bool     open_;
static uint32_t next_seq = 1;
static int      count_;
static uint32_t idle_f;                    /* frames since anything was touched */
static uint16_t last_at;                   /* R.secs when R.last happened */
static float    px, py, pz;
static int      prev_hp = -1;
static uint16_t prev[DV_LIT + 1];          /* the session's counts a second ago */

static uint8_t  pend;                      /* the stores a periodic record still waits for, one a frame (diary_flush): bit 0 the diary, 1 the tally, 2 the trail */
static uint32_t store_wait;                // frames the next store has waited for an erased sector
static uint32_t pend_hold, pend_f;         /* no store before this call of diary_flush (a call a frame) */

static void put_diary(void)
{
    size_t off = (size_t)((R.seq - 1) % DIARY_N) * sizeof R;
    if (off > svc_blob_size(DIARY_BLOB)) return;           /* (a gap: never, unless the blob was cut) */
    if (svc_blob_write(DIARY_BLOB, off, &R, sizeof R) && svc_blob_sync(DIARY_BLOB) && R.seq > (uint32_t)count_)
        count_ = R.seq < DIARY_N ? (int)R.seq : DIARY_N;
}

/* Each store is a flash sector written, and with no erased sector ready it first erases one (about 40 ms on the board): the three
   of a record in one frame made an update of 190 ms (board runs 1 and 4: 4 erases + a frame). So one store a frame: the 3 stores are 3 frames, each with at most the 1 erase of its own (TRIED.md). */
#define STORE_GAP_F 1
#define STORE_WAIT_F (120 * TARGET_FPS)          /* the most a store waits for an erased sector (svc_flash_ready); then it erases one itself */
void diary_flush(bool all)
{
    pend_f++;
    while (pend) {
        if (!all && pend_f < pend_hold) return;
        if (!all && svc_flash_busy()) return;               /* (sectors are still being programmed, 2 pages a frame: a store writes one sector and finishes none) */
        if (!all && svc_flash_ready() < FLASH_NEED && ++store_wait < STORE_WAIT_F) return;
        store_wait = 0;
        if (pend & 1) { put_diary(); pend &= (uint8_t)~1u; }
        else if (pend & 2) { if (all) tally_put(R.seq); else if (!tally_put_step(R.seq)) { pend_hold = pend_f + STORE_GAP_F; return; } pend &= (uint8_t)~2u; }
        else if (all) { trail_flush(); pend &= (uint8_t)~4u; }
        else if (trail_flush_step()) pend &= (uint8_t)~4u;
        pend_hold = pend_f + STORE_GAP_F;
        if (!all) return;
    }
}

static void put(void)                                  /* now, all three (a visit's end, a menu's answer) */
{
    if (!R.seq) R.seq = next_seq++;
    pend = 7;
    diary_flush(true);
}

void diary_init(void)
{
    size_t n = svc_blob_size(DIARY_BLOB);
    next_seq = 1; count_ = 0; open_ = false;
    trail_init();
    memset(&R, 0, sizeof R);
    if (n % sizeof R || n > DIARY_N * sizeof R) { svc_blob_erase(DIARY_BLOB); return; }
    uint32_t top = 0;
    for (size_t off = 0; off < n; off += sizeof R) {
        uint32_t s;
        if (!svc_blob_read(DIARY_BLOB, off, &s, 4)) break;
        if (s) count_++;
        if (s > top) top = s;
    }
    if (top && (top - 1) % DIARY_N * sizeof R >= n) { svc_blob_erase(DIARY_BLOB); count_ = 0; return; }   /* does not add up */
    next_seq = top + 1;
}

void diary_begin(void)
{
    memset(&R, 0, sizeof R);
    R.start = svc_minutes(); R.ver = 1;
    open_ = true;
    idle_f = 0; last_at = 0; prev_hp = -1;
    memset(prev, 0, sizeof prev);
    tally_begin();
    trail_begin(next_seq, M.mode);
}

void diary_input(const input_t *in)
{
    bool touched = in->held || in->mx || in->my || in->text ||
                   in->lx > 20 || in->lx < -20 || in->ly > 20 || in->ly < -20 ||
                   in->rx > 20 || in->rx < -20 || in->ry > 20 || in->ry < -20;
    idle_f = touched ? 0 : idle_f + 1;
    if (open_) { tally_frame(in); trail_frame(in); }
}

static uint8_t sat8(unsigned v) { return (uint8_t)(v > 255 ? 255 : v); }

static void fill(void)
{
    R.mined = SES.mined; R.placed = (uint16_t)(SES.placed + SES.seeds + SES.saplings);
    R.finds = sat8(SES.finds); R.goals = sat8(SES.goals); R.kills = sat8(SES.kills);
    R.lit = R.asked = 0;
    R.slot = (uint8_t)(cur_slot > 0 ? cur_slot : 0); R.mode = M.mode; R.season = (uint8_t)season_now();
    if (!R.wday) R.wday = (uint16_t)(M.day > 65535 ? 65535 : M.day);
    R.lit_all = 0; R.gifts = 0;
    int np = 0;
    for (int p = 0; p < MAX_PETS; p++) np += M.pets[p].type != 0;
    R.pets = (uint8_t)np;
    R.last_ago = (uint16_t)(R.secs - last_at);
    R.idle_end = sat8(idle_f / TARGET_FPS);
    R.plans = SES.plans; R.plans_done = SES.plans_done;
    R.flags = (uint8_t)((SES.harvest ? DF_HARVEST : 0) | (SES.ores ? DF_ORES : 0) |
                        (SES.star_found + SES.gift_found ? DF_STAR : 0) | (SES.seeds + SES.saplings ? DF_PLANTED : 0));
}

static void happened(int what) { if (what >= R.last || last_at != R.secs) { R.last = (uint8_t)what; last_at = R.secs; } }

void diary_tick(void)
{
    if (!open_) return;
    if (R.secs == 65535) return;
    if (prev_hp < 0) { prev_hp = P.hp; px = P.x; py = P.y; pz = P.z; }
    /* what happened this second (the most telling wins within it) */
    const uint16_t now[DV_LIT + 1] = {0, SES.mined, (uint16_t)(SES.placed + SES.seeds + SES.saplings), SES.kills, 0,
                                      SES.finds, SES.goals, 0, 0, 0};
    bool ev[NDV] = {0};
    for (int k = DV_MINED; k <= DV_LIT; k++) if (k != DV_TAMED && now[k] != prev[k]) ev[k] = true;
    if (SES.tamed >= 0 && SES.tamed != (int8_t)prev[DV_TAMED] - 1) { ev[DV_TAMED] = true; R.tamed = sat8(R.tamed + 1u); }
    memcpy(prev, now, sizeof prev);
    prev[DV_TAMED] = (uint16_t)(SES.tamed + 1);
    if (P.hp < prev_hp) { ev[DV_HURT] = true; R.hurts = sat8(R.hurts + 1u); }
    if (P.hp <= 0 && prev_hp > 0) { ev[DV_DIED] = true; R.deaths = sat8(R.deaths + 1u); }
    prev_hp = P.hp;
    R.secs++;
    for (int k = DV_MINED; k < NDV; k++) if (ev[k]) happened(k);

    /* the kind of play */
    float dx = P.x - px, dy = P.y - py, dz = P.z - pz;
    px = P.x; py = P.y; pz = P.z;
    int a;
    if (idle_f >= IDLE_F) a = DA_IDLE;
    else if (scr != SC_PLAY) a = DA_MENU;
    else if (ev[DV_HURT] || ev[DV_KILL]) a = DA_FIGHT;
    else if (ev[DV_PLACED]) a = DA_BUILD;
    else if (ev[DV_MINED] || crack_stage) a = DA_DIG;
    else if (dx * dx + dy * dy + dz * dz >= 1.5f * 1.5f) a = DA_MOVE;
    else a = DA_STILL;
    R.act[a]++;
    if (mood.night) R.night++;
    if (P.y + 3 < (float)height_at(ffloor(P.x), ffloor(P.z))) R.under++;

    tally_tick();
    trail_tick();

    if (R.secs == 5 || R.secs % 60 == 30) { fill(); if (!R.seq) R.seq = next_seq++; pend = 7; }   /* (stored by diary_flush, a frame each) */
}

void diary_end(int how)
{
    if (!open_) return;
    open_ = false;
    R.end = (uint8_t)how;
    trail_end(how);
    fill();
    put();
}

void diary_why(int why)
{
    if (open_ || !R.seq || why <= DW_NONE || why >= NDW) return;
    R.why = (uint8_t)why;
    put();
}

bool diary_struggled(void) { return !open_ && R.seq && (R.hurts || R.deaths || R.why == DW_HARD); }

void diary_struggle(int ds)
{
    if (open_ || !R.seq || ds <= DS_NONE) return;
    R.flags |= ds == DS_MINE ? DF_MINE : DF_UNFAIR;
    put();
}

void diary_resume(void)
{
    if (open_ || !R.seq || R.end != DE_REST) return;
    R.end = DE_OPEN;
    open_ = true;
    trail_begin(R.seq, R.mode);
}

int diary_count(void) { return count_; }
uint32_t diary_seq(void) { return R.seq ? R.seq : next_seq; }

bool diary_last(diary_t *r)
{
    uint32_t seq = open_ ? (R.seq ? R.seq - 1 : next_seq - 1) : (R.seq ? R.seq : next_seq - 1);   /* before the open visit; else the last one */
    if (!seq) return false;
    return svc_blob_read(DIARY_BLOB, (size_t)((seq - 1) % DIARY_N) * sizeof *r, r, sizeof *r) && r->seq == seq;
}

bool diary_get(int back, diary_t *r)
{
    if (back < 0) return false;
    if (R.seq && back == 0) { *r = R; return true; }
    uint32_t newest = R.seq ? R.seq : next_seq - 1;
    if ((uint32_t)back >= newest) return false;
    uint32_t seq = newest - (uint32_t)back;                 /* (overwritten by a newer one: its number says so) */
    return svc_blob_read(DIARY_BLOB, (size_t)((seq - 1) % DIARY_N) * sizeof *r, r, sizeof *r) && r->seq == seq;
}

size_t diary_ram(void)
{
    return sizeof R + sizeof open_ + sizeof next_seq + sizeof count_ + sizeof idle_f + sizeof last_at +
           3 * sizeof px + sizeof prev_hp + sizeof prev;
}
