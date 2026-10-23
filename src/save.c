/*
 * save.c - world slots 1..3 and the player profile (slot 0: settings, album,
 * parents' limit), through the host's storage service (files on the Mac,
 * littlefs on the board's flash). A world save is a header (meta with the
 * pets, player, inventory), the edit table, the graves, then the places and
 * the way back (guide.c; older saves end before either): the terrain itself
 * is regenerated from the seed. The photos are not in it: they have blobs of
 * their own (photo.c).
 */
#include "lightkeep.h"

#define SAVE_MAGIC  0x33485856u            /* "VXH3": the edits in the world's log */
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
static bool read_log(int slot, uint32_t log, uint32_t snap, uint32_t len, edit_t *t)
{
    int b = ELB(slot, log);
    if (log > 1 || snap > LK_EDIT_CAP || len > svc_blob_size(b) || len < snap * sizeof(erec_t) ||
        (len - snap * sizeof(erec_t)) % sizeof(echg_t)) return false;
    erec_t r[64];
    for (uint32_t i = 0; i < snap; i += 64) {
        uint32_t k = snap - i < 64 ? snap - i : 64;
        if (!svc_blob_read(b, i * sizeof(erec_t), r, k * sizeof(erec_t))) return false;
        for (uint32_t j = 0; j < k; j++) if (!edit_pack(&t[i + j], r[j].x, r[j].y, r[j].z, r[j].b)) return false;
    }
    echg_t c[64];
    for (size_t off = snap * sizeof(erec_t); off < len; ) {
        size_t k = (len - off) / sizeof(echg_t) < 64 ? (len - off) / sizeof(echg_t) : 64;
        if (!svc_blob_read(b, off, c, k * sizeof(echg_t))) return false;
        for (size_t j = 0; j < k; j++)
            if (c[j].i < LK_EDIT_CAP && !edit_pack(&t[c[j].i], c[j].e.x, c[j].e.y, c[j].e.z, c[j].e.b)) return false;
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
        if (edit_x(&t[i]) != edit_x(&edits[i]) || edit_z(&t[i]) != edit_z(&edits[i]) || t[i].y != edits[i].y || t[i].b != edits[i].b) {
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

bool save_world(int slot)
{
    if (slot < 1 || slot >= SVC_SLOTS) return false;
    photos_live();                         /* never save a photo's blocks as the world's */
    photos_write();                        /* the album's journal first: a cut after this loses no old block */
    save_hdr_t h;
    memset(&h, 0, sizeof h);
    h.h.magic = SAVE_MAGIC; h.h.size = sizeof h; h.h.nedits = (uint32_t)nedits;
    h.h.m = M; h.h.m.last_today = svc_today();
    h.h.x = P.x; h.h.y = P.y; h.h.z = P.z; h.h.yaw = P.yaw; h.h.pitch = P.pitch;
    h.h.hp = (int16_t)P.hp; h.h.food = (int16_t)P.food;
    memcpy(h.h.inv, P.inv, sizeof h.h.inv);
    if (!write_log(slot, &h.log, &h.snap, &h.len)) return false;
    if (!svc_save_open(slot)) return false;
    if (!svc_save_write(&h, sizeof h) || !svc_save_write(graves, sizeof graves) || !guide_save() || !lands_save() || !sky_save() || !vaults_save() || !keeps_save() || !vaults_kit_save() || !siege_save() || !ruins_save() || !marches_save() || !dark_save() || !guards_save() || !fish_save() || !eco_save()) {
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
        for (uint32_t j = 0; j < k; j++) if (!edit_pack(&edits[i + j], r[j].x, r[j].y, r[j].z, r[j].b)) return false;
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
    if (h->h.magic == SAVE_MAGIC && h->h.size == sizeof *h && *n >= sizeof *h &&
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
    lands_load(n >= at + sizeof graves + guide_size() + lands_size());
    sky_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size());
    vaults_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size());
    keeps_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size());
    vaults_kit_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size());
    siege_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size());
    ruins_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size());
    marches_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size() + marches_size());
    dark_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size() + marches_size() + dark_size());
    guards_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size() + marches_size() + dark_size() + guards_size());
    fish_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size() + marches_size() + dark_size() + guards_size() + fish_size());
    eco_clear();                           /* (the living land is not saved: every cell its climate's, but the home cell's boldness) */
    eco_load(n >= at + sizeof graves + guide_size() + lands_size() + sky_size() + vaults_size() + keeps_size() + vaults_kit_size() + siege_size() + ruins_size() + marches_size() + dark_size() + guards_size() + fish_size() + eco_size());
    M = h.m;
    if (!IS_CREATIVE(MODE_CREATIVE) && M.mode == MODE_CREATIVE) M.mode = MODE_SURVIVAL;   /* a creative save in a build without it: played as survival */
    world_reset(M.seed);                   /* clears the edit count, not the array just read */
    nedits = (int)h.nedits;
    edits_rebuild();
    L.log = hh.log; L.snap = hh.snap; L.len = h.magic == SAVE_MAGIC ? hh.len : 0;   /* an old save: a snapshot at its next save */
    photos_read();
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
    if (scr == SC_SETTINGS || scr == SC_PARENT || scr == SC_WARDROBE) trail(TK_SETTING, scr);   /* a choice, not the game's own saves */
    struct { uint32_t magic; settings_t s; } f = {SET_MAGIC, S};
    if (svc_save_open(0)) { svc_save_write(&f, sizeof f); svc_save_close(); }
}
