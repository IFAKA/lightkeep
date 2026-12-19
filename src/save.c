/*
 * save.c - world slots 1..3 and the player profile (slot 0: settings, found items,
 * parents' limit), through the host's storage service (files on the Mac,
 * littlefs on the board's flash). A world save is a header (meta with the
 * pets, player, inventory), the edit table, the graves, then the places and
 * the way back (guide.c; older saves end before either): the terrain itself
 * is regenerated from the seed.
 */
#include "lightkeep.h"

#define SAVE_MAGIC  0x34485856u            /* "VXH4": the edits in the world's log; no dungeon, ruin or kit records */
#define SAVE_MAGIC3 0x33485856u            /* "VXH3": the same, with the dungeon (164 B), kit (136 B) and ruin (132 B) records (still read, skipped) */
#define SAVE_MAGIC2 0x32485856u            /* "VXH2": the edits inside (still read) */
#define SET_MAGIC   0x32545356u            /* "VST2": album, parents */

/* A world's edits live in one of its two logs (blobs), which take turns: a snapshot of the whole
 * table, then the changes of each later save appended after it. A save writes only what changed
 * since the last one (a few hundred bytes, not the table: erasing flash stops the game); the
 * header in the slot file, replaced last, says where the log ends, so a cut leaves the last save.
 * When the changes outgrow the snapshot, a save writes a new snapshot into the other log. */
#define ELB(s, k) (4 * SVC_SLOTS + 2 * (s) + (k))
typedef struct { int16_t x, z; uint8_t y, b; } erec_t;    /* an edit on flash */
typedef struct { uint16_t i; erec_t e; } echg_t;          /* a change: edit i is now e */
typedef struct { int16_t x, z; uint8_t y, b; uint16_t next; } edit2_t;   /* an edit in a VXH2 slot (the old table, as it was in RAM) */
_Static_assert(sizeof(erec_t) == 6 && sizeof(echg_t) == 8 && 6 * SVC_SLOTS <= SVC_BLOBS, "the logs' records");
#define LOG_CAP (192 * 1024)                /* a log never grows past this: a new snapshot first */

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

static struct { uint32_t log, snap, len; } L;   /* the open world's log as last saved; len 0 = none yet */

void save_forget(void) { memset(&L, 0, sizeof L); }    /* another world: its first save writes a snapshot */

void save_erase(int slot)
{
    svc_erase(slot);
    svc_blob_erase(ELB(slot, 0));
    svc_blob_erase(ELB(slot, 1));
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
    if (log > 1 || snap > LK_EDIT_CAP || len > svc_blob_size(b) || len < snap * sizeof(erec_t) ||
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
            if (c[j].i < LK_EDIT_CAP && !edit_pack(&t[c[j].i], c[j].e.x, c[j].e.y, c[j].e.z, kept_block(c[j].e.b))) return false;
        off += k * sizeof(echg_t);
    }
    return true;
}

#ifdef SAVE_VERIFY                          /* test builds: what was saved reads back as the table */
#include <stdio.h>
#include <stdlib.h>
static void verify(int slot)
{
    static edit_t t[LK_EDIT_CAP];
    if (!read_log(slot, L.log, L.snap, L.len, t)) { fprintf(stderr, "save verify: the log does not read\n"); abort(); }
    for (int i = 0; i < nedits; i++)
        if (edit_x(&t[i]) != edit_x(&edits[i]) || edit_z(&t[i]) != edit_z(&edits[i]) || t[i].y != edits[i].y || t[i].b != kept_block(edits[i].b)) {
            fprintf(stderr, "save verify: edit %d of %d saved wrong (a change not marked?)\n", i, nedits);
            abort();
        }
    edits_rebuild();                       /* t held the chunks too: count them again */
}
#endif

/* Write the changes (or a new snapshot) to the log, sync it; the slot is not touched yet. */
static bool write_log(int slot, uint32_t *log, uint32_t *snap, uint32_t *len)
{
    size_t ndirty = 0;
    for (int i = 0; i < nedits; i++) ndirty += edit_dirty(i);
    size_t add = ndirty * sizeof(echg_t), snap_bytes = L.snap * sizeof(erec_t);
    bool fresh = L.len == 0;
    if (fresh || L.len + add > LOG_CAP || L.len - snap_bytes + add > snap_bytes + 16384) {   /* a new snapshot */
        *log = fresh ? 0 : L.log ^ 1;
        int b = ELB(slot, *log);
        svc_blob_erase(b);
        if (fresh) svc_blob_erase(ELB(slot, 1));
        erec_t r[64];
        for (int i = 0; i < nedits; i += 64) {
            int k = nedits - i < 64 ? nedits - i : 64;
            for (int j = 0; j < k; j++) r[j] = (erec_t){edit_x(&edits[i + j]), edit_z(&edits[i + j]), edits[i + j].y, edits[i + j].b};
            if (!svc_blob_write(b, (size_t)i * sizeof(erec_t), r, (size_t)k * sizeof(erec_t))) return false;
        }
        *snap = (uint32_t)nedits;
        *len = (uint32_t)(nedits * sizeof(erec_t));
        return svc_blob_sync(b);
    }
    *log = L.log; *snap = L.snap; *len = L.len;               /* append the changes */
    int b = ELB(slot, *log);
    echg_t c[64];
    int k = 0;
    for (int i = 0; i <= nedits; i++) {
        if (i < nedits && edit_dirty(i)) c[k++] = (echg_t){(uint16_t)i, {edit_x(&edits[i]), edit_z(&edits[i]), edits[i].y, edits[i].b}};
        if (k == 64 || (i == nedits && k)) {
            if (!svc_blob_write(b, *len, c, (size_t)k * sizeof(echg_t))) return false;
            *len += (uint32_t)(k * sizeof(echg_t));
            k = 0;
        }
    }
    return svc_blob_sync(b);
}

static bool zero_old(size_t len);

bool save_world(int slot)
{
    if (slot < 1 || slot >= SVC_SLOTS) return false;
    save_hdr_t h;
    memset(&h, 0, sizeof h);
    h.h.magic = SAVE_MAGIC; h.h.size = sizeof h; h.h.nedits = (uint32_t)nedits;
    h.h.m = M; h.h.m.last_today = svc_today();
    h.h.x = P.x; h.h.y = P.y; h.h.z = P.z; h.h.yaw = P.yaw; h.h.pitch = P.pitch;
    h.h.hp = (int16_t)P.hp; h.h.food = (int16_t)P.food;
    memcpy(h.h.inv, P.inv, sizeof h.h.inv);
    if (!write_log(slot, &h.log, &h.snap, &h.len)) return false;
    if (!svc_save_open(slot)) return false;
    if (!svc_save_write(&h, sizeof h) || !svc_save_write(graves, sizeof graves) || !guide_save() || !zero_old(136) || !sky_save() || !zero_old(388 + 28 + 1136 + 280 + 50) || !fish_save() || !eco_save()) {
        svc_save_close();
        return false;
    }
    if (!svc_save_close()) return false;
    if (h.log != L.log && L.len) svc_blob_erase(ELB(slot, L.log));   /* the old log, now that the slot points past it */
    L.log = h.log; L.snap = h.snap; L.len = h.len;
    edits_saved();
#ifdef SAVE_VERIFY
    verify(slot);
#endif
    return true;
}

/* A VXH2 slot's edits, read in the old layout. */
static bool read_edits2(uint32_t n)
{
    edit2_t r[64];
    for (uint32_t i = 0; i < n; i += 64) {
        uint32_t k = n - i < 64 ? n - i : 64;
        if (!svc_load_read(r, k * sizeof r[0])) return false;
        for (uint32_t j = 0; j < k; j++) if (!edit_pack(&edits[i + j], r[j].x, r[j].y, r[j].z, kept_block(r[j].b))) return false;
    }
    return true;
}

/* The header (either kind) and how many bytes of the slot come before the graves; 0 = no world. */
static size_t read_hdr(int slot, save_hdr_t *h, size_t *n)
{
    *n = svc_load_open(slot);
    memset(h, 0, sizeof *h);
    if (*n < sizeof h->h || !svc_load_read(&h->h, sizeof h->h) || h->h.nedits > LK_EDIT_CAP) return 0;
    if (h->h.magic == SAVE_MAGIC2 && h->h.size == sizeof h->h && *n >= sizeof h->h + h->h.nedits * sizeof(edit2_t))
        return sizeof h->h + h->h.nedits * sizeof(edit2_t);
    if ((h->h.magic == SAVE_MAGIC || h->h.magic == SAVE_MAGIC3) && h->h.size == sizeof *h && *n >= sizeof *h &&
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
    edit_chunks_free();                    /* the edits about to be read take the chunks */
    if (h.magic == SAVE_MAGIC2 ? !read_edits2(h.nedits) : !read_log(slot, hh.log, hh.snap, hh.len, edits)) return false;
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
    M = h.m;
    if (!IS_CREATIVE(MODE_CREATIVE) && M.mode == MODE_CREATIVE) M.mode = MODE_SURVIVAL;   /* a creative save in a build without it: played as survival */
    world_reset(M.seed);                   /* clears the edit count, not the array just read */
    nedits = (int)h.nedits;
    edits_rebuild();
    L.log = hh.log; L.snap = hh.snap; L.len = h.magic != SAVE_MAGIC2 ? hh.len : 0;   /* an old save: a snapshot at its next save */
    memset(&P, 0, sizeof P);
    P.x = h.x; P.y = h.y; P.z = h.z; P.yaw = h.yaw; P.pitch = h.pitch;
    P.hp = h.hp; P.food = h.food;
    P.air = 300;                                           /* the save keeps no air: full breath */
    memcpy(P.inv, h.inv, sizeof P.inv);
    if (P.hp <= 0) {                                       /* saved on the death screen: respawned, on the home bed or at the start */
        int x, y, z;
        if (guide_home(&x, &y, &z)) { P.x = (float)x + 0.5f; P.y = (float)y + 1.0f; P.z = (float)z + 0.5f; }
        else { P.x = M.sx; P.y = M.sy; P.z = M.sz; }
        P.hp = P.food = 20;
    }
    autosave_loaded();                                     /* what the slot holds is what is in play: nothing is unsaved yet */
    return true;
}

void settings_load(void)
{
    struct { uint32_t magic; settings_t s; } f;
    memset(&S, 0, sizeof S);
    S.music = S.sound = 1;
    S.nights = NIGHTS_NORMAL;                              /* everything on by default; the settings turn it down */
    memset(&f, 0, sizeof f);
    size_t n = svc_load_open(0);                            /* older files lack last_slot: read what they have */
    if (n >= sizeof f - sizeof f.s.wname - sizeof(uint32_t) && n <= sizeof f && svc_load_read(&f, n) && f.magic == SET_MAGIC) S = f.s;
}

void settings_save(void)
{
    if (scr == SC_SETTINGS || scr == SC_PARENT) trail(TK_SETTING, scr);   /* a choice, not the game's own saves */
    struct { uint32_t magic; settings_t s; } f = {SET_MAGIC, S};
    if (svc_save_open(0)) { svc_save_write(&f, sizeof f); svc_save_close(); }
}
