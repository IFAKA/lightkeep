/*
 * trail.c - what a visit did, in order: the tally (tally.c) counts, this keeps the
 * sequence, so build/report can say what follows what (the inventory opened, then what;
 * a craft, then where) and how long between, which counts cannot.
 *
 * Each event is 4 bytes: the second of the visit, the kind (TK_*), an argument (an
 * item, a screen, a cause, a goal...). A visit starts with a VISIT mark carrying the
 * diary's seq, so a trail joins its diary record and tally. All visits share one
 * ring of TRAIL_CAP events after a 16-byte header that says how many were ever
 * written (the next one's place); the oldest are overwritten. Events wait in RAM
 * in a small buffer and go to flash with the diary's writes (5 s in, each minute,
 * at the end) or when the buffer fills.
 */
#include "lightkeep.h"

#define BUF    32
#define IDLE_F (20 * TARGET_FPS)          /* as the diary's */

static trail_ev_t buf[BUF];
static int        nbuf;
static uint32_t   next;                    /* events written ever (in flash or in buf) */
static bool       on, ok;                  /* in a visit; the blob is usable */
static uint16_t   secs;
static uint32_t   seq_;
static int8_t     prev_scr = -1, prev_sel = -1;
static uint32_t   idle_f;

static size_t at(uint32_t i) { return sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof(trail_ev_t); }

void trail_init(void)
{
    trail_hdr_t h;
    nbuf = 0; on = false; next = 0;
    size_t n = svc_blob_size(TRAIL_BLOB);
    ok = n >= sizeof h && svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h) && h.magic == TRAIL_MAGIC && h.cap == TRAIL_CAP &&
         n >= sizeof h + (size_t)(h.next < TRAIL_CAP ? h.next : TRAIL_CAP) * sizeof(trail_ev_t);   /* (more: events whose header did not land) */
    if (ok) { next = h.next; return; }
    svc_blob_erase(TRAIL_BLOB);
    h = (trail_hdr_t){TRAIL_MAGIC, 0, TRAIL_CAP, 0};
    ok = svc_blob_write(TRAIL_BLOB, 0, &h, sizeof h) && svc_blob_sync(TRAIL_BLOB);
}

/* One sector of the events a call, then the header (what makes them count: a cut between leaves events the header does not reach, which
   trail_init allows). Two sectors in one call finish the first (5-7 ms in a frame on the board, run 16), so each call writes one. */
#define BLOB_PIECE 3840                                     /* the bytes of a blob one flash sector holds (svc_blob_*; core/flashstore.c BLOB_PIECE) */
static int kdone;                                           /* events of buf already in flash (the header says how many are ever written) */
bool trail_flush_step(void)                                 /* true: all of buf is in flash with its header (or there is nothing) */
{
    if (!ok || !nbuf) { kdone = 0; return true; }
    uint32_t first = next - (uint32_t)nbuf;
    if (kdone < nbuf) {
        uint32_t i = first + (uint32_t)kdone;
        size_t o = at(i), room = BLOB_PIECE - o % BLOB_PIECE;      /* (to the end of the ring, and of the sector) */
        int run = nbuf - kdone, cap = (int)(TRAIL_CAP - i % TRAIL_CAP), fit = (int)(room / sizeof buf[0]);
        if (run > cap) run = cap;
        if (run > fit) run = fit;
        if (run < 1) run = 1;                               /* (an event never straddles: 4 B in 3840) */
        if (!svc_blob_write(TRAIL_BLOB, o, &buf[kdone], (size_t)run * sizeof buf[0]) || !svc_blob_sync(TRAIL_BLOB)) { ok = false; return true; }
        kdone += run;
        return false;
    }
    trail_hdr_t h = {TRAIL_MAGIC, next, TRAIL_CAP, 0};
    if (!svc_blob_write(TRAIL_BLOB, 0, &h, sizeof h) || !svc_blob_sync(TRAIL_BLOB)) { ok = false; return true; }
    nbuf = 0; kdone = 0;
    return true;
}

void trail_flush(void) { while (!trail_flush_step()) { } }   /* all of it now (a visit's end, a menu's answer) */

static void put(uint16_t t, int kind, int arg)
{
    if (nbuf == BUF && !svc_flash_busy()) trail_flush_step();   /* (one sector; the events' sector is staged, the next call goes on) */
    if (nbuf == BUF) return;                                /* (flash refused: dropped, not blocked) */
    buf[nbuf++] = (trail_ev_t){t, (uint8_t)kind, (uint8_t)(arg < 0 ? 0 : arg > 255 ? 255 : arg)};
    next++;
}

void trail(int kind, int arg)
{
#ifdef LK_DEV
    dev_hint(kind, arg);                                    /* the developer readout (dev.c) */
#endif
    if (on) put(secs, kind, arg);
}

int trail_where(void)
{
    return (P.y + 3 < (float)height_at(ffloor(P.x), ffloor(P.z)) ? TW_UNDER : 0) | (mood.night ? TW_NIGHT : 0);
}

void trail_begin(uint32_t seq, int mode)
{
    if (seq != seq_) secs = 0;                              /* (the same seq: more time given, the visit goes on) */
    seq_ = seq;
    on = true;
    prev_scr = SC_PLAY; prev_sel = (int8_t)P.sel; idle_f = 0;
    put((uint16_t)seq, TK_VISIT, mode);
}

void trail_frame(const input_t *in)
{
    if (!on) return;
    if (scr != prev_scr) {
        if (scr == SC_PLAY) trail(TK_BACK, prev_scr);
        else trail(TK_SCREEN, scr);
        prev_scr = (int8_t)scr;
    }
    if (scr == SC_PLAY && P.sel != prev_sel) { trail(TK_SEL, P.sel); prev_sel = (int8_t)P.sel; }
    bool touched = in->held || in->mx || in->my || in->text ||
                   in->lx > 20 || in->lx < -20 || in->ly > 20 || in->ly < -20 ||
                   in->rx > 20 || in->rx < -20 || in->ry > 20 || in->ry < -20;
    idle_f = touched ? 0 : idle_f + 1;
    if (idle_f == IDLE_F) trail(TK_IDLE, 0);
}

void trail_tick(void) { if (on && secs < 65535) secs++; }

void trail_end(int how)
{
    if (!on) return;
    trail(TK_END, how);
    on = false;
    trail_flush();
}

size_t trail_ram(void)
{
    return sizeof buf + sizeof nbuf + sizeof next + sizeof on + sizeof ok + sizeof secs + sizeof seq_ +
           sizeof prev_scr + sizeof prev_sel + sizeof idle_f;
}
