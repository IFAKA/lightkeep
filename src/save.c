/*
 * save.c - world slots 1..3 and the player profile (slot 0: settings, found items,
 * parents' limit), through the host's storage service (files on the Mac,
 * littlefs on the board's flash). A world save is a header (meta with the
 * pets, player, inventory), the edit table, the graves, then the places and
 * the way back (guide.c; older saves end before either): the terrain itself
 * is regenerated from the seed.
 */
#include <stddef.h>
#include "lightkeep.h"

#define SAVE_MAGIC  0x35485856u            /* "VXH5": the changes are on flash in regions (world.c); no edit log */
#define SAVE_MAGIC4 0x34485856u            /* "VXH4": the edits in the world's log; no dungeon, ruin or kit records (still read: imported into regions) */
#define SAVE_MAGIC3 0x33485856u            /* "VXH3": the same, with the dungeon (164 B), kit (136 B) and ruin (132 B) records (still read, skipped) */
#define SAVE_MAGIC2 0x32485856u            /* "VXH2": the edits inside (still read) */
#define SET_MAGIC   0x32545356u            /* "VST2": album, parents */

/* A world's changes are on flash in regions (world.c: each 32 x 32 columns, written whole, all or nothing). Older saves (VXH2-4) kept them in one
 * of two logs (blobs), read here and written into regions at the first load; the log goes after the first save in the new layout. */
#define FRIENDS_BLOB(s) (s)              /* 0 .. SVC_SLOTS-1: each world's friends and their items (coop.c) */
#define ELB(s, k) (4 * SVC_SLOTS + 2 * (s) + (k))
#define OLD_EDIT_CAP 16384                  /* the old table's size: an old save holds up to this many */
typedef struct { int16_t x, z; uint8_t y, b; } erec_t;    /* an edit in an old log */
typedef struct { uint16_t i; erec_t e; } echg_t;          /* a change: edit i is now e */
typedef struct { int16_t x, z; uint8_t y, b; uint16_t next; } edit2_t;   /* an edit in a VXH2 slot (the old table, as it was in RAM) */
_Static_assert(sizeof(erec_t) == 6 && sizeof(echg_t) == 8 && 6 * SVC_SLOTS <= SVC_BLOBS, "the logs' records");

typedef struct {
    uint32_t magic, size, nedits;
    meta_t   m;
    float    x, y, z, yaw, pitch;
    int16_t  hp, food;
    slot_t   inv[INV_N];
} save_hdr2_t;                             /* VXH2: the edits follow it */
typedef struct {
    save_hdr2_t h;
    uint32_t    log, snap, len;            /* VXH3: log 0/1, its first snap edits, its length in bytes */
} save_hdr_t;

static bool old_logs = true;                /* the slot may hold an old log to erase after the next save in the new layout */

void save_forget(void) { old_logs = true; }    /* another world */

void save_erase(int slot)
{
    svc_erase(slot);
    svc_blob_erase(ELB(slot, 0));
    svc_blob_erase(ELB(slot, 1));
#ifdef LK_COOP
    svc_blob_erase(FRIENDS_BLOB(slot));
#endif
    svc_region_erase(slot);
}

/* Edits 0..snap-1 from the snapshot, then the changes up to len, into t. */
/* A block of a feature that is cut (the wonders' old lights, the beacon, PLAN 19.5) in an older save: the lights were solid stone, the
 * beacon is air. Every other id is as saved. */
static int kept_block(int b)
{
    return b == RETIRED_LIGHT || b == RETIRED_GOLDLIGHT || b == RETIRED_LIT ? STONE : b == RETIRED_BEACON ? AIR : b;
}

static bool read_log(int slot, uint32_t log, uint32_t snap, uint32_t len, edit_t *t)
{
    int b = ELB(slot, log);
    if (log > 1 || snap > OLD_EDIT_CAP || len > svc_blob_size(b) || len < snap * sizeof(erec_t) ||
        (len - snap * sizeof(erec_t)) % sizeof(echg_t)) return false;
    erec_t r[64];
    for (uint32_t i = 0; i < snap; i += 64) {
        uint32_t k = snap - i < 64 ? snap - i : 64;
        if (!svc_blob_read(b, i * sizeof(erec_t), r, k * sizeof(erec_t))) return false;
        for (uint32_t j = 0; j < k; j++) if (!edit_pack(&t[i + j], r[j].x, r[j].y, r[j].z, kept_block(r[j].b))) return false;
    }
    echg_t c[64];
    for (size_t off = snap * sizeof(erec_t); off < len; ) {
        size_t k = (len - off) / sizeof(echg_t) < 64 ? (len - off) / sizeof(echg_t) : 64;
        if (!svc_blob_read(b, off, c, k * sizeof(echg_t))) return false;
        for (size_t j = 0; j < k; j++)
            if (c[j].i < OLD_EDIT_CAP && !edit_pack(&t[c[j].i], c[j].e.x, c[j].e.y, c[j].e.z, kept_block(c[j].e.b))) return false;
        off += k * sizeof(echg_t);
    }
    return true;
}

static bool zero_old(size_t len);

/* The coat worn, the slot's last 3 bytes (PLAN 13): its item id, its bites left (16 bits). Older saves end before it: no coat. */
static bool coat_save(void)
{
    uint8_t b[3] = {P.coat.n ? P.coat.id : 0, (uint8_t)P.coat.dur, (uint8_t)(P.coat.dur >> 8)};
    return svc_save_write(b, sizeof b);
}
static slot_t coat_read(bool there)
{
    uint8_t b[3];
    if (!there || !svc_load_read(b, sizeof b) || b[0] < I_COAT1 || b[0] > I_COAT3) return (slot_t){0, 0, 0};
    uint16_t d = (uint16_t)(b[1] | b[2] << 8);
    return (slot_t){b[0], 1, d > tool_max(b[0]) ? (uint16_t)tool_max(b[0]) : d};
}

static bool raid_save(void) { uint8_t b[4] = {(uint8_t)mobs_raid_held(), (uint8_t)mobs_raid_day(0), (uint8_t)mobs_raid_day(1), (uint8_t)mobs_raid_day(2)}; return svc_save_write(b, 4); }

static bool write_slot(int slot)           /* the slot: header, player, bag, graves, places; the changes are on flash before */
{
    save_hdr_t h;
    memset(&h, 0, sizeof h);
    h.h.magic = SAVE_MAGIC; h.h.size = sizeof h;
    h.h.m = M; h.h.m.last_today = svc_today();
    h.h.x = P.x; h.h.y = P.y; h.h.z = P.z; h.h.yaw = P.yaw; h.h.pitch = P.pitch;
    h.h.hp = (int16_t)P.hp; h.h.food = (int16_t)P.food;
    memcpy(h.h.inv, P.inv, sizeof h.h.inv);
    if (!svc_save_open(slot)) return false;
    if (!svc_save_write(&h, sizeof h) || !svc_save_write(graves, sizeof graves) || !guide_save() || !zero_old(136) || !sky_save() || !zero_old(388 + 28 + 1136 + 280 + 50) || !fish_save() || !eco_save() || !coat_save() || !raft_save() || !raid_save()
        ) {
        svc_save_close();
        return false;
    }
    if (!svc_save_close()) return false;
#ifdef LK_COOP
    if (svc_blob_write(FRIENDS_BLOB(slot), 0, coop_friends, sizeof coop_friends)) svc_blob_sync(FRIENDS_BLOB(slot));   /* (after the slot: items are never ahead of the world) */
#endif
    if (old_logs) { svc_blob_erase(ELB(slot, 0)); svc_blob_erase(ELB(slot, 1)); old_logs = false; }   /* (the slot no longer points at an old log) */
    return true;
}

bool save_world(int slot)                  /* everything: every region with unsaved changes, then the slot */
{
    if (slot < 1 || slot >= SVC_SLOTS) return false;
    edits_bind(slot);
    if (edits_flush(0) < 0) return false;
    bool ok = write_slot(slot);
    svc_flash_drain();                     /* (a save the caller waits for is on the flash when it returns; the board stages a sector and programs it a few pages a frame) */
    return ok;
}

int save_world_step(int slot)              /* one region of the unsaved changes; with the last one (or none left), the slot too. 0 refused, 1 saved, 2 more to come */
{
    if (slot < 1 || slot >= SVC_SLOTS) return 0;
    if (svc_flash_busy()) return 2;        /* a sector is still going out, 2 pages a frame: come back next second, never stall the frame for the rest of it */
    edits_bind(slot);
    bool had = edits_dirty_any();                          /* a region goes out this call: its sector is staged, and the slot's is the next call's (a call that writes two sectors finishes the first, 5-7 ms in a frame: board run 16) */
    int r = edits_flush(1);
    if (r < 0) return 0;
    if (r > 0 || had || svc_flash_busy()) return 2;   /* the slot's sector is the next call's: a call that writes two sectors finishes the first (5-7 ms in a frame: board run 16) */
    return write_slot(slot) ? 1 : 0;
}

/* A VXH2 slot's edits, read in the old layout. */
static bool read_edits2(uint32_t n, edit_t *t)
{
    edit2_t r[64];
    for (uint32_t i = 0; i < n; i += 64) {
        uint32_t k = n - i < 64 ? n - i : 64;
        if (!svc_load_read(r, k * sizeof r[0])) return false;
        for (uint32_t j = 0; j < k; j++) if (!edit_pack(&t[i + j], r[j].x, r[j].y, r[j].z, kept_block(r[j].b))) return false;
    }
    return true;
}

/* The header (either kind) and how many bytes of the slot come before the graves; 0 = no world. */
static size_t read_hdr(int slot, save_hdr_t *h, size_t *n)
{
    *n = svc_load_open(slot);
    memset(h, 0, sizeof *h);
    if (*n < sizeof h->h || !svc_load_read(&h->h, sizeof h->h) || h->h.nedits > OLD_EDIT_CAP) return 0;
    if (h->h.magic == SAVE_MAGIC2 && h->h.size == sizeof h->h && *n >= sizeof h->h + h->h.nedits * sizeof(edit2_t))
        return sizeof h->h + h->h.nedits * sizeof(edit2_t);
    if ((h->h.magic == SAVE_MAGIC || h->h.magic == SAVE_MAGIC4 || h->h.magic == SAVE_MAGIC3) && h->h.size == sizeof *h && *n >= sizeof *h &&
        svc_load_read(&h->log, sizeof *h - sizeof h->h)) return sizeof *h;
    return 0;
}

bool slot_info(int slot, meta_t *m)
{
    save_hdr_t h;
    size_t n;
    if (!read_hdr(slot, &h, &n)) return false;
    *m = h.h.m;
    return true;
}

/* A removed record's bytes in an old slot: read past (there: the slot holds them); returns their size either way. */
#define OLD_LANDS  136u                    /* the lands' bloom days (cut: towns, wonders, rings) */
#define OLD_KEEPS  388u                    /* the towns */
#define OLD_SIEGE  28u                     /* the raids */
#define OLD_MARCHES 1136u                  /* the regions */
#define OLD_DARK   280u                    /* the nights' log of raids */
#define OLD_GUARDS 50u                     /* the town guards */
#define OLD_VAULTS 164u                    /* the dungeon kills */
#define OLD_KIT    136u                    /* the dungeon kit */
#define OLD_RUINS  132u                    /* the ruins' kills */
static bool zero_old(size_t len)           /* a cut record's place in a new save: zeros, so the layout does not move */
{
    static const uint8_t z[32];
    for (size_t i = 0; i < len; i += sizeof z)
        if (!svc_save_write(z, len - i < sizeof z ? len - i : sizeof z)) return false;
    return true;
}
static size_t skip_old(bool there, size_t len)
{
    uint8_t b[32];
    for (size_t i = 0; there && i < len; i += sizeof b) {
        size_t k = len - i < sizeof b ? len - i : sizeof b;
        if (!svc_load_read(b, k)) break;
    }
    return len;
}

bool load_world(int slot)
{
    save_hdr_t hh;
    size_t n, at = read_hdr(slot, &hh, &n);
    if (!at) return false;
    save_hdr2_t h = hh.h;
    bool old = h.magic != SAVE_MAGIC;
    if (old) {                             /* an older save: its changes are read into the (idle) window's memory, then written into regions */
        _Static_assert(OLD_EDIT_CAP * sizeof(edit_t) <= sizeof vox, "the old table fits the window's memory");
        edit_chunks_free();                /* the edits about to be read take the chunks */
        edit_t *t = (edit_t *)vox;
        if (h.magic == SAVE_MAGIC2 ? !read_edits2(h.nedits, t) : !read_log(slot, hh.log, hh.snap, hh.len, t)) return false;
        int n = (int)h.nedits;             /* (the table's size when it was saved: every index below it is set) */
        if (!edits_import(slot, t, n)) return false;
    }
    memset(graves, 0, sizeof graves);
    if (n >= at + sizeof graves && !svc_load_read(graves, sizeof graves))
        memset(graves, 0, sizeof graves);
    for (int i = 0, k = 0; i < MAX_GRAVES; i++) {          /* keep the used ones packed at the front */
        grave_t g = graves[i];
        memset(&graves[i], 0, sizeof g);
        if (g.on == 1 && g.y < WH) graves[k++] = g;
    }
    guide_load(n >= at + sizeof graves + guide_size());    /* older saves: only the start */
    size_t pos = at + sizeof graves + guide_size();   /* where the next record ends */
    pos += skip_old(n >= pos + OLD_LANDS, OLD_LANDS);
    sky_load(n >= (pos += sky_size()));
    bool old3 = h.magic == SAVE_MAGIC3;    /* VXH3 slots hold the removed dungeon, kit and ruin records between these: read past them */
    if (old3) pos += skip_old(n >= pos + OLD_VAULTS, OLD_VAULTS);
    pos += skip_old(n >= pos + OLD_KEEPS, OLD_KEEPS);
    if (old3) pos += skip_old(n >= pos + OLD_KIT, OLD_KIT);
    pos += skip_old(n >= pos + OLD_SIEGE, OLD_SIEGE);
    if (old3) pos += skip_old(n >= pos + OLD_RUINS, OLD_RUINS);
    pos += skip_old(n >= pos + OLD_MARCHES, OLD_MARCHES);
    pos += skip_old(n >= pos + OLD_DARK, OLD_DARK);
    pos += skip_old(n >= pos + OLD_GUARDS, OLD_GUARDS);
    fish_load(n >= (pos += fish_size()));
    eco_clear();                           /* (the living land is not saved: every cell its climate's, but the home cell's boldness) */
    eco_load(n >= (pos += eco_size()));
    slot_t coat = coat_read(n >= (pos += 3));
    raft_load(n >= (pos += raft_size()));   /* (after the coat tail; older saves end before it: no raft) */
    uint8_t raid[4] = {0};
    if (n >= (pos += 4) && !svc_load_read(raid, 4)) raid[0] = 0;
    mobs_raid_set(raid[0], raid + 1);
#ifdef LK_COOP
    memset(coop_friends, 0, sizeof coop_friends);
    if (svc_blob_size(FRIENDS_BLOB(slot)) != sizeof coop_friends || !svc_blob_read(FRIENDS_BLOB(slot), 0, coop_friends, sizeof coop_friends))
        memset(coop_friends, 0, sizeof coop_friends);
#endif
    M = h.m;
    if (!IS_CREATIVE(MODE_CREATIVE) && M.mode == MODE_CREATIVE) M.mode = MODE_SURVIVAL;   /* a creative save in a build without it: played as survival */
    world_reset(M.seed);                   /* clears the table */
    edits_world(slot);                     /* the regions on flash are this world's changes; a column made reads its own */
    old_logs = old;
    memset(&P, 0, sizeof P);
    P.x = h.x; P.y = h.y; P.z = h.z; P.yaw = h.yaw; P.pitch = h.pitch;
    P.hp = h.hp; P.food = h.food;
    P.air = 300;                                           /* the save keeps no air: full breath */
    memcpy(P.inv, h.inv, sizeof P.inv);
    P.coat = coat;
    if (P.hp <= 0) {                                       /* saved on the death screen: respawned, on the home bed or at the start */
        int x, y, z;
        if (guide_home(&x, &y, &z)) { P.x = (float)x + 0.5f; P.y = (float)y + 1.0f; P.z = (float)z + 0.5f; }
        else { P.x = M.sx; P.y = M.sy; P.z = M.sz; }
        P.hp = P.food = 20;
    }
    raft_loaded(h.hp <= 0);
    autosave_loaded();                                     /* what the slot holds is what is in play: nothing is unsaved yet */
    return true;
}

void settings_load(void)
{
    struct { uint32_t magic; settings_t s; } f;
    memset(&S, 0, sizeof S);
    S.music = S.sound = 1;
    S.nights = NIGHTS_NORMAL;                              /* everything on by default; the settings turn it down */
    S.motion = svc_calm() != 0;                            /* a system set to less motion starts calm */
    memset(&f, 0, sizeof f);
    size_t n = svc_load_open(0);                            /* older files lack last_slot: read what they have */
    if (n >= offsetof(__typeof__(f), s.who) - sizeof f.s.wname - sizeof(uint32_t) && n <= sizeof f && svc_load_read(&f, n) && f.magic == SET_MAGIC) S = f.s;
}

static bool set_due;                                       /* a setting changed in play and its save waits for an erased sector (settings_flush) */
static uint32_t set_wait;
#define SET_NEED 2                                         /* erased sectors it asks for: its piece and the cache's dirty piece */
#define SET_WAIT_F (60 * TARGET_FPS)                       /* the most a settings save waits for one (a power cut meanwhile loses it) */
void settings_save_soon(void) { if (scr == SC_PLAY && in_world) set_due = true; else settings_save(); }
void settings_flush(void)                                  /* every frame */
{
    if (!set_due) return;
    if (scr == SC_PLAY && svc_flash_busy()) return;        /* (sectors are being programmed: a save in play never finishes them) */
    if (svc_flash_ready() >= SET_NEED || ++set_wait >= SET_WAIT_F || scr != SC_PLAY) settings_save();
}

void settings_save(void)
{
    set_due = false; set_wait = 0;
    if (scr == SC_SETTINGS || scr == SC_PARENT) trail(TK_SETTING, scr);   /* a choice, not the game's own saves */
    struct { uint32_t magic; settings_t s; } f = {SET_MAGIC, S};
    if (svc_save_open(0)) { svc_save_write(&f, sizeof f); svc_save_close(); }
}
