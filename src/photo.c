/*
 * photo.c - the camera and the photo wall.
 *
 * The camera (pause > CAMERA) is one free camera: a ghost that flies as in
 * creative (left stick or WASD, A up, B down, the right stick or the mouse turn
 * it, X / Y zoom from the normal view to 3x), through blocks, up to FREE_R from
 * the player. It starts in the player's eyes, looking where the player looks,
 * so the first picture is the player's view; fly away for any other side. The
 * player is drawn once the camera is off their head, so a step back shows them
 * and the pets. A click (L / R) takes the photo.
 *
 * A photo is not pixels (150 KB): it is what it takes to draw it again. Its record (the camera, the time of day, the player and the
 * creatures in it with their hats: 144 bytes) and its shell are on flash. The shell (shell.c) is the cells, columns and edits its picture
 * reads, recorded when the photo is taken: the picture is drawn once off the click, a few rows a frame, with the reads noted, and the packed
 * shell is stored. Opening a photo scatters the shell into an otherwise-air window and lays its edits over the table: nothing to make, nothing
 * to wait for, and the picture is the one that was taken. There is no other way to open a photo.
 *
 * The record is written last, after the shell: a photo exists when its shell does. So that this cannot fail by being too big or too late:
 * a shell is at most SHELL_CAP bytes whatever the picture read (shell.c stops at its limits), a place is one flash sector (SLOT) of the
 * shells' blob, the place is known at the click, a camera left is never left before the photo is stored (START waits), and the shutter
 * is not ready (the camera says so) while a photo is being stored or a world is arriving, so there is never a second photo to queue
 * or a window being made under the picture. A write the flash refuses is tried again the next frame.
 *
 * The album is a table of MAX_PHOTOS places; a photo can be in any of them, with its number in its record (numbers are never reused).
 * Deleting frees its place at once; when every place is taken the oldest photo's is used. Only the photo on screen and the order of the
 * photos (2 bytes each) are in RAM.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

#define EYE_H 1.6f                         /* the player's eyes, above the feet: where the camera starts */
#define TH    0.70f                        /* the normal lens: tan of half the view's width */
#define ZOOMS 5                            /* lenses: TH / 1, 1.5, 2, 2.5, 3 */
#define MAP_DEEP 6                         /* the map's cut goes this far under its lowest ground */
#define HEAD_R   0.7f                      /* the camera is "in the eyes" (the player not drawn) within this of the head */
#define FREE_BIT 0x20                      /* ... a view off the head: the lens in bits 1-3, the player drawn in it */
#define FREE_R   20.0f                     /* the free camera goes this far from the player (the RAM window is 48 across) */
#define FREE_V   0.36f                     /* ... this fast, blocks a frame: creative flight (lightkeep.c) */
#define DELETED 0x80                       /* in a record's eyes byte: the place is free */
#define PHOTO_MAGIC 0x35544850u            /* "PHT5": the album on flash (an older one is dropped when its world loads) */

typedef struct { uint8_t type, hat, love, hurt; float x, y, z, mx, mz; } pmob_t;
typedef struct {
    float    x, y, z, yaw, pitch;          /* the camera */
    float    px, py, pz;                   /* the player */
    uint32_t tod, day;                     /* (on flash day's top byte is 1 + the season: a photo keeps its own; tod's top half the real day) */
    uint16_t rday;                         /* the real day it was taken (0: no clock, or an older photo) */
    uint8_t  hat, eyes;                    /* the player's hat; bit 0: from the eyes, bits 1-3: the lens */
    int8_t   season;
    int16_t  pyaw;                         /* the player's facing, 1/10000 radian */
    pmob_t   mob[MAX_MOBS];                /* type 0 = none */
} photo_t;                                 /* a photo as the game uses it */

/* On flash a creature is 12 bytes: where it stood relative to the player (1/512 block), which way it faced. */
typedef struct { uint8_t type, hat, love, hurt; int16_t dx, dz; uint16_t y; int8_t mx, mz; } smob_t;
typedef struct {
    uint32_t serial;                       /* the photo's number */
    uint8_t  hat, eyes;                    /* DELETED: free place */
    int16_t  pyaw;
    float    x, y, z, yaw, pitch, px, py, pz;
    uint32_t tod, day;
    smob_t   mob[MAX_MOBS];
} prec_t;
typedef struct { uint32_t magic, cap, next, used; } phdr_t;   /* next: the number of the next photo; used: places ever filled */

_Static_assert(LK_DAY_LEN <= 0x10000, "a photo's tod keeps its real day in its top half");
_Static_assert(sizeof(prec_t) == 144 && MAX_PHOTOS < 65536, "the album's records are fixed size");

static phdr_t  hd;                         /* the album's header, as on flash */
static union {
    uint32_t serial[MAX_PHOTOS];           /* while an album loads: the number of the photo in each place */
    struct {                               /* a shell photo on screen: the live edits' hash heads, then (while it opens) its bytes */
        uint16_t save[EDIT_BUCKETS_N];
        uint8_t  blob[SHELL_CAP];
    } s;
    uint16_t sink[8 * SCREEN_W];           /* while a shell is recorded: eight rows of the picture (nothing reads them); then the shell's bytes, its pack's state past them */
} sc;
#define PK_AT 4096                                        /* (the shell pack's state: past the bytes it writes, in the eight rows nothing reads by then) */
_Static_assert(PK_AT + sizeof(shell_pk_t) <= sizeof sc.sink && PK_AT >= SHELL_CAP, "the pack's state fits the scratch");
static bool shell_up;                                      /* the photo on screen is drawn from its shell: its edits are over the table */
static void air_back(void);
static int      lfeel[3];                                  /* the live wet, snow and fog, and mood, while a photo's air is on */
static uint8_t  lmood_cave, lmood_tense;
static uint8_t  lwx_on, lwx_snow;                          /* the live weather, while a photo's is held */
static uint16_t lwx_t;

static photo_t cur;                        /* the photo on screen (in the camera: the photo being recorded) */
static uint32_t cur_serial;                /* its number */
static int     shown = -1;                 /* its place in the wall (0 = oldest), -1 = none */
static uint16_t order[MAX_PHOTOS];         /* the places of the photos, oldest first */
static uint8_t  taken[(MAX_PHOTOS + 7) / 8];   /* places with a photo in them */
static int     nlive;                      /* how many photos: what the wall shows */
static bool    confirm_del;                /* the wall asks whether to delete the photo on screen */
#define NPH nlive

static struct { float yaw, pitch; int flash, saved, zoom; bool replaced;
                float fx, fy, fz; } C;   /* the camera (f...: where it is) */
static bool     caption = true;
static mob_t    live_mobs[MAX_MOBS];
static uint32_t live_tod;
static bool     cl_due;                    /* a shell photo is up and its clouds are not yet made (the frame after the open: one frame's work split in two) */
static uint32_t live_day;                      /* (its day too: the sky, the clouds and the fog are of the day a photo was taken)*/
static bool     live_saved;                /* the live world's mobs and time are in live_mobs / live_tod (a photo's world is up or coming) */
static bool     returning;                 /* ... the live world is coming back the same way */

#define JRB(s)  ((s) * 2 + 1)              /* (an older album's journal: erased when the world goes) */
#define PHB(s)  (2 * SVC_SLOTS + (s))
#define THB(s)  (2 * (s))                  /* the newest photo's picture, for the title's PHOTOS grid (the even blobs were free) */
#define THW 86                             /* the tile's picture */
#define THH 70
static bool thumb_due;                     /* a photo was just taken: grab the view once the flash is over */
static uint32_t thumb_serial;              /* ... of this photo */
static bool thumb_gave_up;                 /* a tile's grab failed: not again until the next photo */

/* The grid inside an album: a small picture of each of the newest SMALLS photos, in a blob of its own (TGB),
 * a ring by the photo's number. An entry is its number + 1 (written last: 0 = nothing) and the pixels. A photo
 * without one (taken before this, or older than the ring) gets it the first time the grid has it in view: the
 * wall shows it for one frame behind the grid, which grabs it. */
#define TGB(s)  (3 * SVC_SLOTS + (s))
#define SW 48
#define SH 40
#ifndef SMALLS
#define SMALLS 64                          /* 246 KB a world: fits a host's blob (256 KB) */
#endif
#define SENT    (4 + SW * SH * 2)
#define SOFF(n) ((size_t)((n) % SMALLS) * SENT)
/* The shells: photo n's shell is in place at (the place of its record) of a blob of its own (SHB), one flash sector a place: its number
 * + 1 (written after the shell) and the shell's bytes (SHELL_CAP at most). MAX_PHOTOS places are 240 KB, 64 sectors, in a blob (limit 276 KB).
 * The blob ids are slot 0's photo blobs that nothing uses (there is no album in slot 0): 0, 1 and 12 for the slots 1, 2, 3. */
#define SHB(s)  ((s) == 3 ? 12 : (s) - 1)
#define SLOT    3840
#define SOFS(at) ((size_t)(at) * SLOT)
_Static_assert(SHELL_CAP + 4 == SLOT && (size_t)MAX_PHOTOS * SLOT <= 72u * 3840u, "a place is one flash sector, the album fits a blob of the flash store");
#define G_COLS 5
#define G_ROWS 3
#define G_PER  (G_COLS * G_ROWS)
#define G_R    ((rect_t){12, 20, 296, 200})
static bool    grid;                       /* the album's grid is on screen (no photo) */
static int     gsel;                       /* the cursor, 0 = the newest photo */
static uint8_t small_bad[(SMALLS + 7) / 8];    /* the grab failed: not again */
static unsigned small_ver;                 /* counts the pictures grabbed (the grid redraws) */
#define PREC(n)  (sizeof(phdr_t) + (size_t)(n) * sizeof(prec_t))
#define JENT(i) (sizeof(jhdr_t) + (size_t)((i) % JCAP) * sizeof(jent_t))

#define BAR_H 24

static bool small_has(uint32_t n)
{
    uint32_t m;
    return cur_slot > 0 && svc_blob_read(TGB(cur_slot), SOFF(n), &m, 4) && m == n + 1;
}

static bool small_ok(uint32_t n)                           /* worth grabbing: in the ring, newer than what it would overwrite, not failed */
{
    return cur_slot > 0 && hd.next - n <= SMALLS && !(small_bad[n % SMALLS >> 3] >> (n % SMALLS & 7) & 1) && !small_has(n);
}

static uint16_t avg4(uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    int r = ((a >> 11) + (b >> 11) + (c >> 11) + (d >> 11) + 2) >> 2;
    int g = (((a >> 5) & 63) + ((b >> 5) & 63) + ((c >> 5) & 63) + ((d >> 5) & 63) + 2) >> 2;
    int bl = ((a & 31) + (b & 31) + (c & 31) + (d & 31) + 2) >> 2;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

/* Rows j0 .. j1 - 1 of a picture h tall at y that fall inside the clip: only those rows exist in a strip. */
static void clip_rows(int y, int h, int *j0, int *j1)
{
    rect_t c = ui_get_clip();
    *j0 = c.y > y ? c.y - y : 0;
    *j1 = c.y + c.h < y + h ? c.y + c.h - y : h;
}

static bool small_draw(uint32_t n, uint16_t *fb, int x, int y)
{
    if (!small_has(n)) return false;
    int j0, j1;
    clip_rows(y, SH, &j0, &j1);
    for (int j = j0; j < j1; j++)
        if (!svc_blob_read(TGB(cur_slot), SOFF(n) + 4 + (size_t)j * SW * 2, fb + (y + j) * SCREEN_W + x, SW * 2)) return false;
    return true;
}

int photos_count(void) { return NPH; }
int photo_season(void) { return shown >= 0 ? cur.season : -1; }

static bool pload(unsigned at, photo_t *p, uint32_t *serial);

/* The k-th photo (0 = the oldest): where its camera stood and looked, its season; false: none. */
bool photo_pose(int k, float pose[5], int *season)
{
    photo_t p;
    uint32_t serial;
    if (k < 0 || k >= NPH || !pload(order[k], &p, &serial)) return false;
    pose[0] = p.x; pose[1] = p.y; pose[2] = p.z; pose[3] = p.yaw; pose[4] = p.pitch;
    *season = p.season;
    return true;
}

bool photo_thumb(int slot, uint16_t *fb, int x, int y)    /* the newest photo's picture, row by row from flash */
{
    if (svc_blob_size(THB(slot)) != (size_t)THW * THH * 2) return false;
    int j0, j1;
    clip_rows(y, THH, &j0, &j1);
    for (int j = j0; j < j1; j++)
        if (!svc_blob_read(THB(slot), (size_t)j * THW * 2, fb + (y + j) * SCREEN_W + x, THW * 2)) return false;
    return true;
}

int photos_in(int slot)
{
    struct { uint32_t magic, cap, next, used; } h;         /* phdr_t's start */
    size_t size = svc_blob_size(PHB(slot));
    if (size < sizeof(phdr_t) || !svc_blob_read(PHB(slot), 0, &h, sizeof h) || h.magic != PHOTO_MAGIC || h.cap != MAX_PHOTOS ||
        h.used > MAX_PHOTOS || size < PREC(h.used)) return 0;
    int n = 0;
    for (unsigned at = 0; at < h.used; at++) {
        uint8_t eyes;
        if (!svc_blob_read(PHB(slot), PREC(at) + offsetof(prec_t, eyes), &eyes, 1)) break;
        n += !(eyes & DELETED);
    }
    return n;
}

static bool is_taken(unsigned p) { return taken[p >> 3] >> (p & 7) & 1; }

static void set_taken(unsigned p, bool on)
{
    if (on) taken[p >> 3] |= (uint8_t)(1u << (p & 7)); else taken[p >> 3] &= (uint8_t)~(1u << (p & 7));
}

static int free_place(void)                                /* where the next photo goes: a freed place, a new one, the oldest's */
{
    for (unsigned p = 0; p < hd.used; p++) if (!is_taken(p)) return (int)p;
    return hd.used < MAX_PHOTOS ? (int)hd.used : order[0];
}

static float lens(int zoom) { return TH / (1.0f + 0.5f * (float)zoom); }

static int16_t yaw16(float a)              /* -pi..pi in 1/10000 radian */
{
    while (a > PI_F) a -= 2 * PI_F;
    while (a < -PI_F) a += 2 * PI_F;
    return (int16_t)(a * 10000.0f);
}

/* The map: the cells within half of cx, cz (in the RAM window), from MAP_DEEP under their lowest
 * ground to the top of what stands on them, framed so that it fits the picture whichever way it turns. */
void map_eye(eye_t *e, float cx, float cz, int half, float yaw, float el)
{
    static struct { int x0, z0, x1, z1, y0, y1; uint32_t ver; } k = {0, 0, 0, 0, 0, 0, 0xFFFFFFFFu};   /* the last box's heights */
    int x = ffloor(cx), z = ffloor(cz);
    int x0 = x - half, x1 = x + half, z0 = z - half, z1 = z + half;
    if (x0 < ox) x0 = ox;
    if (z0 < oz) z0 = oz;
    if (x1 > ox + WIN) x1 = ox + WIN;
    if (z1 > oz + WIN) z1 = oz + WIN;
    if (k.ver != world_ver || k.x0 != x0 || k.z0 != z0 || k.x1 != x1 || k.z1 != z1) {
        int lo = WH, hi = 1;
        for (int i = x0; i < x1; i++)
            for (int j = z0; j < z1; j++) {
                const uint8_t *c = &vox[col_of(i, j) * WH];
                int y = top;
                while (y > hi && (c[y - 1] & BM) == AIR) y--;      /* the highest block + 1 (glass, torches too) */
                if (y > hi) hi = y;
                if (colh[col_of(i, j)] < lo) lo = colh[col_of(i, j)];
            }
        lo -= MAP_DEEP + 1;
        k.x0 = x0; k.z0 = z0; k.x1 = x1; k.z1 = z1; k.ver = world_ver;
        k.y0 = lo < 0 ? 0 : lo; k.y1 = hi;
    }
    e->map = true;
    e->box[0] = (int16_t)x0; e->box[1] = (int16_t)k.y0; e->box[2] = (int16_t)z0;
    e->box[3] = (int16_t)x1; e->box[4] = (int16_t)k.y1; e->box[5] = (int16_t)z1;
    e->x = (float)(x0 + x1) * 0.5f; e->y = (float)(k.y0 + k.y1) * 0.5f; e->z = (float)(z0 + z1) * 0.5f;
    e->yaw = yaw; e->pitch = -el;
    float hw = (float)(x1 - x0 > z1 - z0 ? x1 - x0 : z1 - z0) * 0.5f * 1.4142f, hh = (float)(k.y1 - k.y0) * 0.5f;
    float w = hw, h = hw * fsin(el) + hh * fcos(el);       /* the box's half width and height in the picture, at worst */
    const float up = (float)(2 * BAR_H - 6) / LK_VIEW_H;   /* the bars cover the bottom: fit it above them */
    if (h * (float)RW / ((float)RH * (1 - up)) > w) w = h * (float)RW / ((float)RH * (1 - up));
    e->th = w * 1.05f;
    float lift = e->th * (float)RH / (float)RW * up, se = fsin(el);
    e->x -= fcos(yaw) * se * lift; e->y -= fcos(el) * lift; e->z -= fsin(yaw) * se * lift;
}

static void photo_eye(const photo_t *p, eye_t *e)         /* (e cleared, the normal lens) */
{
    e->x = p->x; e->y = p->y; e->z = p->z; e->yaw = p->yaw; e->pitch = p->pitch;
    e->me = true; e->mx = p->px; e->my = p->py; e->mz = p->pz; e->hat = p->hat;
    e->myaw = (float)p->pyaw * (1.0f / 10000);
    if (p->eyes & 1) { e->me = false; e->th = lens(p->eyes >> 1 & 7); }
    else if (p->eyes & FREE_BIT) e->th = lens(p->eyes >> 1 & 7);
}

static bool at_head(void)                                  /* the camera is in the player's eyes (it starts there) */
{
    float dx = C.fx - P.x, dy = C.fy - (P.y + EYE_H), dz = C.fz - P.z;
    return dx * dx + dy * dy + dz * dz < HEAD_R * HEAD_R;
}

void view_eye(eye_t *e)
{
    memset(e, 0, sizeof *e);
    e->th = TH;
    if (title_eye(e)) return;                              /* behind the title menus (title.c) */
    if (shown >= 0) {
        photo_eye(&cur, e);
    } else if (scr == SC_CAMERA) {
        e->x = C.fx; e->y = C.fy; e->z = C.fz; e->yaw = C.yaw; e->pitch = C.pitch; e->th = lens(C.zoom);
        if (!at_head()) {                                  /* off the head: the player is in the picture */
            e->me = true; e->mx = P.x; e->my = P.y; e->mz = P.z; e->hat = S.hat;
            e->myaw = (float)yaw16(P.yaw) * (1.0f / 10000);
        }
    } else {
        e->x = P.x; e->y = P.y + 1.6f + P.bob_y; e->z = P.z; e->yaw = P.yaw; e->pitch = P.pitch;
        e->th = TH * view_widen;
    }
}

/* ---------- the camera ---------- */

static void free_start(void)                               /* the camera starts in the player's eyes, looking where they look */
{
    C.zoom = 0;
    C.fx = P.x; C.fy = P.y + EYE_H; C.fz = P.z;
    C.yaw = P.yaw; C.pitch = P.pitch;
}

void camera_open(void)
{
    photos_live();                                         /* (the grid's background photo is not the camera's world) */
    C.flash = C.saved = 0; C.replaced = false;
    free_start();
    tgt_y = -1; crack_stage = 0;                           /* no block outline in photos */
    if (scr == SC_PLAY) menu_open(SC_CAMERA, 0);           /* D-pad up in play: back to play when it closes */
    else menu_push(SC_CAMERA, 0);
}

/* ---------- the album on flash ---------- */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int q512(float v) { v *= 512.0f; return (int)(v < 0 ? v - 0.5f : v + 0.5f); }

static void pack(const photo_t *p, uint32_t serial, prec_t *r)
{
    memset(r, 0, sizeof *r);
    r->serial = serial;
    r->x = p->x; r->y = p->y; r->z = p->z; r->yaw = p->yaw; r->pitch = p->pitch;
    r->px = p->px; r->py = p->py; r->pz = p->pz;
    r->tod = (p->tod & 0xFFFFu) | (uint32_t)p->rday << 16; r->day = (p->day & 0xFFFFFFu) | (uint32_t)(p->season + 1) << 24; r->hat = p->hat; r->eyes = p->eyes; r->pyaw = p->pyaw;
    for (int i = 0; i < MAX_MOBS; i++) {
        const pmob_t *q = &p->mob[i];
        smob_t *m = &r->mob[i];
        if (!q->type) continue;
        m->type = q->type; m->hat = q->hat; m->love = q->love; m->hurt = q->hurt;
        m->dx = (int16_t)clampi(q512(q->x - p->px), -32767, 32767);
        m->dz = (int16_t)clampi(q512(q->z - p->pz), -32767, 32767);
        m->y = (uint16_t)clampi(q512(q->y), 0, 65535);
        float a = q->mx < 0 ? -q->mx : q->mx, b = q->mz < 0 ? -q->mz : q->mz, big = a > b ? a : b;
        if (big > 0) {                                     /* only the way it faces matters */
            float fx = q->mx / big * 127.0f, fz = q->mz / big * 127.0f;
            m->mx = (int8_t)(fx < 0 ? fx - 0.5f : fx + 0.5f);
            m->mz = (int8_t)(fz < 0 ? fz - 0.5f : fz + 0.5f);
        }
    }
}

static void unpack(const prec_t *r, photo_t *p)   /* (the number is r->serial) */
{
    memset(p, 0, sizeof *p);
    p->x = r->x; p->y = r->y; p->z = r->z; p->yaw = r->yaw; p->pitch = r->pitch;
    p->px = r->px; p->py = r->py; p->pz = r->pz;
    p->tod = r->tod & 0xFFFFu; p->rday = (uint16_t)(r->tod >> 16); p->day = r->day & 0xFFFFFFu; p->season = (int8_t)((r->day >> 24) - 1); p->hat = r->hat; p->eyes = r->eyes & ~DELETED; p->pyaw = r->pyaw;
    if (p->season < 0 || p->season > WINTER) p->season = SUMMER;
    for (int i = 0; i < MAX_MOBS; i++) {
        const smob_t *m = &r->mob[i];
        pmob_t *q = &p->mob[i];
        if (!m->type || m->type >= NMOB) continue;
        q->type = m->type; q->hat = m->hat; q->love = m->love; q->hurt = m->hurt;
        q->x = r->px + (float)m->dx * (1.0f / 512); q->z = r->pz + (float)m->dz * (1.0f / 512);
        q->y = (float)m->y * (1.0f / 512);
        q->mx = (float)m->mx * (1.0f / 127); q->mz = (float)m->mz * (1.0f / 127);
    }
}

static bool pload(unsigned at, photo_t *p, uint32_t *serial)   /* the photo in place at */
{
    prec_t r;
    if (cur_slot < 1 || !svc_blob_read(PHB(cur_slot), PREC(at), &r, sizeof r) || (r.eyes & DELETED)) return false;
    unpack(&r, p);
    *serial = r.serial;
    return true;
}

bool photo_title(int k, eye_t *e, uint32_t *tod)
{
    for (int i = nlive - 1; i >= 0; i--) {
        photo_t p;
        uint32_t serial;
        if (!pload(order[i], &p, &serial) || k-- > 0) continue;
        memset(e, 0, sizeof *e);
        e->th = TH;
        photo_eye(&p, e);
        *tod = p.tod;
        return true;
    }
    return false;
}

static void rec_reset(void);
static void album_reset(void)
{
    memset(&hd, 0, sizeof hd);
    hd.magic = PHOTO_MAGIC; hd.cap = MAX_PHOTOS;
    memset(taken, 0, sizeof taken);
    nlive = 0;
    shown = -1;
    confirm_del = false;
    grid = false;
    returning = live_saved = false;               /* (a world start made its own world) */
    if (shell_up) { shell_up = false; render_hold(false, lwx_on, lwx_snow, lwx_t, 0, 0, 0); air_back(); }
    render_photo(false, false);
    rec_reset();                                            /* (a photo being stored goes with the world it was taken in: nothing of it was committed) */
    memset(small_bad, 0, sizeof small_bad);
}

static void snap(photo_t *p, uint8_t eyes)                 /* what view_eye sees now */
{
    memset(p, 0, sizeof *p);
    eye_t e;
    view_eye(&e);
    p->x = e.x; p->y = e.y; p->z = e.z; p->yaw = e.yaw; p->pitch = e.pitch;
    p->px = P.x; p->py = P.y; p->pz = P.z; p->hat = S.hat; p->pyaw = yaw16(P.yaw);
    p->eyes = eyes;
    p->tod = M.tod; p->rday = (uint16_t)svc_today(); p->day = M.day; p->season = (int8_t)season_shown();
    int n = 0;
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;                   /* a photo would bring it back standing */
        pmob_t *q = &p->mob[n++];
        q->type = m->type; q->hat = m->pet ? M.pets[m->pet - 1].hat : m->hat; q->love = m->love; q->hurt = m->hurt;
        q->x = m->x; q->y = m->y; q->z = m->z; q->mx = m->mx; q->mz = m->mz;
    }
}


/* ---------- a photo's visible shell, recorded when it is taken ----------
 * The drawing's second copy (render_rec.c) draws the photo once, a few rows a frame after the click, and shell.c notes every cell, column and
 * edit it reads. Then the shell is stored in its place (SHB), a piece a frame, and the record last: that commits the photo. Nothing here
 * has a way out: the click is taken only when the shutter is ready (nothing is being stored, no world is arriving, the album has its
 * header), the camera is not left before the photo is stored, the shell fits its place whatever it read (shell.c's limits), and a write
 * the flash refuses is tried again the next frame. DESIGN.md, Photos; HISTORY.md, milestone 17. */
#define REC_ROWS 8                                         /* view rows a chunk (a grid row of the coarse picture) */
#ifndef REC_STILL
#define REC_STILL 1250000                                  /* the update's instructions by the end of a recording frame with the camera held still (1.9 M is a frame at 250 MHz; a last slice may be dearer than guessed) */
#endif
#ifndef REC_MOVE
#define REC_MOVE 800000                                    /* ... and with the camera moving (the view is drawn again by the cores meanwhile) */
#endif
#define REC_HOLD 250000                                    /* ... and the first frames, when the held view is drawn (7 M instructions) */
#define REC_CHUNK 300000                                   /* the most one call of a slice is given: the clock is read between calls */
#define REC_PACK 6000                                     /* probes of the shell's pack a frame (about 30 instructions each) */
#define REC_BASE 100000                                    /* what the update takes of its own, at a walk */
#define REC_DRY 40000                                     /* a dry cell of 8 x 8 view pixels, as first guessed (learnt on) */
#define REC_DRYMIN 30000                                  /* no dry cell is learnt cheaper (a sky cell is 7 k, a ground one 50 k, and the estimate must not fall behind the ground) */
#define REC_WET 900000                                     /* a cell with water */
__attribute__((weak)) uint32_t svc_update_insns(void) { return 0; }
__attribute__((weak)) uint32_t svc_update_so_far(void) { return 0; }   /* (hosts that count the update's instructions have it) */
enum { R_OFF, R_DRAW, R_PACK, R_WRITE };
enum { W_FREE, W_BODY, W_HEAD, W_RECORD };                  /* the write's steps: the oldest photo's place freed (a full album), the shell, its number, the record */
static struct { uint32_t serial, cw; int16_t at;   /* (the photo's number and place) */ uint16_t cd, acut, wlen, wx_t; uint16_t lastn, lastw; uint8_t row, col, age, st, ws, wx_on, wx_snow, fog, cave, tense, wetn, snown, asalt; bool pred : 1, feed : 1, leave : 1; } rec;   /* (leave: the camera is left when the photo is stored) */
static void place_mobs_of(const photo_t *p);
static void rec_feed_begin(void);
static void rec_feed_rows(const uint16_t *fb, int y0, int y1);
static void rec_feed_end(void);
#ifdef LK_DEV
#define PHOTO_RETRY() photo_retries++
#else
#define PHOTO_RETRY() ((void)0)
#endif
#ifdef LK_DEV
int photo_retries, photo_refused, photo_shows, photo_shell_opens;   /* tests: writes the flash refused (tried again), clicks the shutter was not ready for, photos shown, ... of them opened from a shell */
#endif

static void rec_reset(void) { rec.st = R_OFF; rec.leave = rec.feed = false; }

static void rec_begin(void)                                /* cur is the photo (as its record will hold it), rec.serial and rec.at are its number and place */
{
    rec.st = R_DRAW; rec.row = 0; rec.col = 0; rec.age = 0; rec.pred = 0; rec.lastn = rec.lastw = 0; rec.cd = REC_DRY / 8; rec.cw = REC_WET / 8; rec.ws = W_FREE;
    int w, sn, t;
    render_hold_get(&w, &sn, &t);
    rec.wx_on = (uint8_t)w; rec.wx_snow = (uint8_t)sn; rec.wx_t = (uint16_t)t;
    { int a, b, c; climate_feel(&a, &b, &c); rec.wetn = (uint8_t)a; rec.snown = (uint8_t)b; rec.fog = (uint8_t)c; }
    rec.cave = mood.cave; rec.tense = mood.tense;
    apple_get(&rec.acut, &rec.asalt);
}

static void rec_draw(bool rec_still)
{
    const photo_t *pp = &cur;
    if (!rec.row && !rec.pred) {                          /* (the first slice) */
        shell_rec_begin();
        rec_feed_begin();
    }
    eye_t e;
    memset(&e, 0, sizeof e);
    e.th = TH;
    photo_eye(pp, &e);
    int w0, s0, t0;
    render_hold_get(&w0, &s0, &t0);
    uint8_t g0 = gov_lvl;
    gfx_stats_t gfx0 = g_gfx;
    memcpy(live_mobs, mobs, sizeof mobs);                  /* (in the camera the live creatures are kept in live_mobs; the photo's stand for the drawing) */
    mobs_clear();
    place_mobs_of(pp);
    uint32_t tod0 = M.tod;
    M.tod = pp->tod;                                       /* (the sky and the sun of the moment it was taken, not of the frames since) */
    update_sky();
    eye_over = &e;
    gov_lvl = 0;
    render_photo(true, false);
    render_hold(true, rec.wx_on, rec.wx_snow, rec.wx_t, pp->px, pp->py, pp->pz);
    shell_rec_hook(true);
    render_rec_frame();
    {   /* A slice of a row of cells a frame, as many cells as the update's room allows: a cell with water costs about 10 dry ones (the water at the finest level),
           and a whole row of water is 15 M instructions, a frame holds 1.5 M. The cost of a cell is learnt from the update's own count (svc_update_insns:
           the last frame's, which had the last slice in it). */
        uint32_t u = svc_update_insns();
        if (rec.lastn + rec.lastw && u) {                             /* (what the last slice took, over what the update takes without it: each kind of cell is learnt from it) */
            uint32_t x = u > REC_BASE ? u - REC_BASE : 0;
            if (rec.lastw) {                               /* (the wet cells take what the dry ones do not) */
                uint32_t dry = rec.cd * 8 * rec.lastn, wet = x > dry ? (x - dry) / rec.lastw / 8 : 0;   /* (costs kept in eights of an instruction) */
                if (wet > 1000000) wet = 1000000;
                rec.cw = (uint32_t)(wet > rec.cw ? wet : rec.cw - (rec.cw - wet) / 16);
            } else {
                uint32_t dry = x / rec.lastn / 8;
                if (dry > 65535) dry = 65535;
                if (dry < REC_DRYMIN / 8) dry = REC_DRYMIN / 8;
                rec.cd = (uint16_t)(dry > rec.cd ? dry : rec.cd - (rec.cd - dry) / 16);   /* (dearer at once, cheaper slowly: a frame over costs more than a frame under) */
            }
        }
        /* The room: what the update may have taken by the end of this frame (svc_update_so_far, measured: a slice dearer than the cells' guess costs one
           slice, not the frame; a host that does not measure counts the guessed costs instead). A camera held still draws nothing else, so it has the frame;
           a moving one redraws the view this frame. */
        if (rec.age < 255) rec.age++;
        const int cap = rec.age <= 6 ? REC_HOLD : rec_still && rec.age > 8 ? REC_STILL : REC_MOVE;   /* (the first frames draw the held view again as well: it arrives with the hold) */
        const bool meas = svc_update_so_far() != 0;
        int est = 0, tn = 0, tw = 0;
        bool did = false;
        for (;;) {
            int left = cap - (meas ? (int)svc_update_so_far() : est);
            if (did && left < (int)rec.cd * 8) break;
            const int chunk = REC_CHUNK + (rec.lastw || tw ? (int)rec.cw * 8 : 0);   /* (a wet cell must fit in a call) */
            if (left > chunk) left = chunk;
            uint16_t *fb = (uint16_t *)((uintptr_t)sc.sink - (uintptr_t)(rec.row + VY) * SCREEN_W * 2 - (uintptr_t)VX * 2);
            int nd, nw;
            int kb = render_rec_slice(fb, VY + rec.row, rec.col, left, (int)rec.cd * 8, (int)rec.cw * 8, &nd, &nw, !did);
            if (kb == rec.col) break;                       /* (the room is too small for the next cell) */
            did = true;
            tn += nd; tw += nw;
            est += nd * (int)rec.cd * 8 + nw * (int)rec.cw * 8;
            rec.col = (uint16_t)kb;
            if (kb >= LK_VIEW_W / REC_ROWS) {
                render_rec_band_end(fb, VY + rec.row, VY + rec.row + REC_ROWS);
                rec_feed_rows(fb, VY + rec.row, VY + rec.row + REC_ROWS);
                rec.row += REC_ROWS; rec.col = 0;
                if (rec.row >= LK_VIEW_H) break;
            }
        }
        rec.pred = 1;
        rec.lastn = (uint16_t)tn; rec.lastw = (uint16_t)tw;
    }
    shell_rec_hook(false);
    render_hold(false, w0, s0, t0, 0, 0, 0);
    render_photo(false, false);
    eye_over = NULL;
    M.tod = tod0;
    update_sky();
    gov_lvl = g0;
    g_gfx = gfx0;
    memcpy(mobs, live_mobs, sizeof mobs);
    if (rec.row < LK_VIEW_H) return;
    rec_feed_end();
    shell_pack_begin((uint8_t *)&sc, SHELL_CAP, rec.wx_on, rec.wx_snow, rec.wx_t, (shell_pk_t *)((uint8_t *)&sc + PK_AT));
    rec.st = R_PACK;
}

static void rec_pack(void)                                 /* the shell's bytes, a few thousand probes a frame */
{
    size_t n = shell_pack_step(REC_PACK, (shell_pk_t *)((uint8_t *)&sc + PK_AT));
    if (n == (size_t)-1) return;
#ifdef LK_DEV
    photo_shell_last = (int)n; photo_shell_cells = shell_rec_cells(); photo_shell_cut = shell_cut;
#endif
    { shell_hd_t *hd = (shell_hd_t *)&sc; hd->fog = rec.fog; hd->cave = rec.cave; hd->tense = rec.tense; hd->wetn = rec.wetn; hd->snown = rec.snown; hd->acut = rec.acut; hd->asalt = rec.asalt; }
    rec.wlen = (uint16_t)n;
    rec.ws = W_FREE;
    rec.st = R_WRITE;
}

static void zero_to(int b, size_t off)                     /* the blob reaches off (the places before it are written in order, so this is only a guard) */
{
    static const uint8_t zero[256];
    size_t size = svc_blob_size(b);
    while (size < off) {
        size_t k = off - size < sizeof zero ? off - size : sizeof zero;
        if (!svc_blob_write(b, size, zero, k)) return;
        size += k;
    }
}

/* One flash step a frame (an erase a frame at most). A step the flash refuses is the same step the next frame. */
static void rec_write(void)
{
    if (C.flash) return;
    int sl = cur_slot, at = rec.at;
    if (rec.ws == W_FREE) {
        if (is_taken((unsigned)at)) {                      /* every place was taken: the oldest photo goes, before its place is written over */
            uint8_t e;
            prec_t r;
            if (!svc_blob_read(PHB(sl), PREC(at), &r, sizeof r)) { PHOTO_RETRY(); return; }
            e = (uint8_t)(r.eyes | DELETED);
            if (!svc_blob_write(PHB(sl), PREC(at) + offsetof(prec_t, eyes), &e, 1) || !svc_blob_sync(PHB(sl))) { PHOTO_RETRY(); return; }
            for (int i = 0; i < nlive; i++) if (order[i] == at) { memmove(order + i, order + i + 1, (size_t)(nlive - i - 1) * sizeof *order); nlive--; break; }
            set_taken((unsigned)at, false);
        }
        rec.ws = W_BODY;
        return;
    }
    int b = SHB(sl);
    if (rec.ws == W_BODY) {
        zero_to(b, SOFS(at) + 4);                          /* (the place reached, its number 0 = empty until the body is in) */
        if (!svc_blob_write(b, SOFS(at) + 4, &sc, rec.wlen)) { PHOTO_RETRY(); return; }
        rec.ws = W_HEAD;
        return;
    }
    if (rec.ws == W_HEAD) {
        uint32_t m = rec.serial + 1;
        if (!svc_blob_write(b, SOFS(at), &m, 4) || !svc_blob_sync(b)) { PHOTO_RETRY(); return; }
        rec.ws = W_RECORD;
        return;
    }
    {                                                      /* the record, then the header that counts it: a cut in between loses the photo, not the album */
        prec_t r;
        pack(&cur, rec.serial, &r);
        phdr_t h = hd;
        if ((unsigned)at >= h.used) h.used = (uint32_t)at + 1;
        int pb = PHB(sl);
        if (!svc_blob_write(pb, PREC(at), &r, sizeof r) || !svc_blob_write(pb, 0, &h, sizeof h) || !svc_blob_sync(pb)) { PHOTO_RETRY(); return; }
        hd = h;
        order[nlive++] = (uint16_t)at;                     /* the newest photo has the biggest number */
        set_taken((unsigned)at, true);
        C.saved = 2 * TARGET_FPS;
        rec.st = R_OFF;
    }
}

static size_t shell_read(unsigned at, uint32_t serial);
static bool album_ready(void);
#ifdef LK_DEV
/* Tests: a copy of the newest photo (its pose and its real shell) with this time of day, stored as a taken photo is: albums of many photos
 * without drawing each (a recording is 290 frames). */
bool photo_dev_clone(uint32_t tod)
{
    if (rec.st || !nlive || !album_ready()) return false;
    unsigned from = order[nlive - 1];
    photo_t p, keep = cur;
    uint32_t sn;
    if (!pload(from, &p, &sn)) return false;
    size_t n = shell_read(from, sn);
    if (!n) return false;
    memmove(&sc, sc.s.blob, n);
    cur = p; cur.tod = tod;
    rec.at = (int16_t)free_place(); rec.serial = hd.next++; rec.wlen = (uint16_t)n; rec.ws = W_FREE; rec.st = R_WRITE; C.flash = 0;
    for (int i = 0; rec.st && i < 64; i++) rec_write();
    cur = keep;
    return !rec.st;
}
#endif

#ifdef LK_TAKELOG                                          /* (scenes.sh take scenes: one line a photo, frames in each step of its recording, on the board's model) */
void pp_note(const char *s);
static void take_log(void)
{
    static int f[4];
    f[rec.st]++;
    if (rec.st != R_WRITE || rec.ws != W_RECORD) return;
    char b[64] = "TAKE draw/pack/write frames:";
    int n = 28;
    for (int k = 1; k < 4; k++) { char t[8]; int m = 0, x = f[k]; do { t[m++] = (char)('0' + x % 10); x /= 10; } while (x); b[n++] = ' '; while (m) b[n++] = t[--m]; f[k] = 0; }
    b[n++] = '\n'; b[n] = 0;
    pp_note(b);
}
#else
#define take_log() ((void)0)
#endif

static void rec_step(bool still)
{
    if (rec.st) take_log();
    if (!rec.st) {
        if (rec.leave) { rec.leave = false; menu_pop(); }
        return;
    }
    if (rec.st == R_DRAW) rec_draw(still); else if (rec.st == R_PACK) rec_pack(); else rec_write();
}

/* The shutter: ready when nothing is being stored, no world is arriving under the picture (the click would find an unmade window), and
 * the album has its header (a world with no save slot keeps no photos). The camera shows when it is not. */
static bool album_ready(void)
{
    if (cur_slot < 1) return false;
    if (svc_blob_size(PHB(cur_slot)) >= sizeof hd) return true;
    svc_blob_erase(TGB(cur_slot));                         /* a new album: no old pictures under its numbers */
    svc_blob_erase(SHB(cur_slot));
    return svc_blob_write(PHB(cur_slot), 0, &hd, sizeof hd);
}

static bool shutter_ready(void) { return !rec.st && world_quiet() && album_ready(); }

static void take_photo(void)
{
    if (!shutter_ready()) {
#ifdef LK_DEV
        photo_refused++;
#endif
        sfx(SFX_NO);
        return;
    }
    snap(&cur, (uint8_t)(at_head() ? 1 | C.zoom << 1 : FREE_BIT | C.zoom << 1));
    rec.at = (int16_t)free_place();                        /* (a place nothing else will take: the camera is not left, and no second click is taken, till this photo is stored) */
    C.replaced = is_taken((unsigned)rec.at);              /* a photo goes */
    rec.serial = hd.next++;
    { prec_t r; pack(&cur, rec.serial, &r); unpack(&r, &cur); }   /* (the shell is drawn from the photo as the record will hold it) */
    C.flash = 3; C.saved = 0;
    render_gov_back();   /* (the view is drawn whole again once the flash is over: not at a finer level the governor has only just stepped to) */
    thumb_due = true; thumb_serial = rec.serial; thumb_gave_up = false;
    rec_begin();         /* (drawn by the next frames: the small and title pictures come from its bands) */
    sfx(SFX_SHUTTER);
    SES.photos++;
    save_now(false);
}

/* ---------- the photo wall ---------- */

static void place_mobs_of(const photo_t *p)                /* the photo's creatures, once its world is there */
{
    for (int i = 0; i < MAX_MOBS; i++) {
        const pmob_t *q = &p->mob[i];
        mob_t *m = &mobs[i];
        if (!q->type) continue;
        m->type = q->type; m->hat = q->hat; m->love = q->love; m->hurt = q->hurt;
        m->x = q->x; m->y = q->y; m->z = q->z; m->mx = q->mx; m->mz = q->mz;
    }
}

/* The live world coming back is in: its creatures stand. True on the call that found it done. */
static bool settle(void)
{
    if (cl_due) { cl_due = false; float x0 = P.x, z0 = P.z; P.x = cur.px; P.z = cur.pz; clouds_settle(); P.x = x0; P.z = z0; }
    if (world_load_active() || !returning) return false;
    returning = false;
    return true;
}

static void air_back(void) { cl_due = false; climate_feel_set(lfeel[0], lfeel[1], lfeel[2]); mood.cave = lmood_cave; mood.tense = lmood_tense; apple_hold(false, 0, 0); }

static void undo_shown(void)                               /* the photo on screen goes: the table's edits back */
{
    if (!shell_up) return;
    shell_close(sc.s.save);
    shell_up = false;
    render_hold(false, lwx_on, lwx_snow, lwx_t, 0, 0, 0);
    air_back();
    render_photo(false, false);
}

#ifdef LK_DEV
int photo_shell_last, photo_shell_cells, photo_shell_cut;
int photo_shells(void)                                     /* photos in the album whose shell is stored under their number */
{
    int k = 0;
    for (int i = 0; i < nlive && cur_slot > 0; i++) {
        uint32_t m = 0, n = 0;
        if (svc_blob_read(PHB(cur_slot), PREC(order[i]), &n, 4) && svc_blob_read(SHB(cur_slot), SOFS(order[i]), &m, 4) && m == n + 1) k++;
    }
    return k;
}
bool photo_rec_busy(void) { return rec.st != R_OFF; }
int photo_smalls(void)
{
    int k = 0;
    for (uint32_t n = 0; n < hd.next; n++) k += cur_slot > 0 && hd.next - n <= SMALLS && small_has(n);
    return k;
}
#endif

/* Photo serial's shell, read from its place (false: not there, which only a damaged flash does). */
static size_t shell_read(unsigned at, uint32_t serial)
{
    uint32_t m;
    shell_hd_t h;
    int b = SHB(cur_slot);
    if (!svc_blob_read(b, SOFS(at), &m, 4) || m != serial + 1 || !svc_blob_read(b, SOFS(at) + 4, &h, sizeof h) || sizeof h + h.nbytes > SHELL_CAP) return 0;
    size_t n = sizeof h + h.nbytes;
    return svc_blob_read(b, SOFS(at) + 4, sc.s.blob, n) ? n : 0;
}

/* The one way a photo opens: the shell (in sc.s.blob) put into the window, which holds only it (no world is made), the weather held as it was. */
static bool open_shell(const photo_t *p, size_t n)
{
    shell_hd_t h;
    int w, sn, t;
    render_hold_get(&w, &sn, &t);
    if (!shell_open(sc.s.blob, n, sc.s.save, &h)) return false;
    lwx_on = (uint8_t)w; lwx_snow = (uint8_t)sn; lwx_t = (uint16_t)t;
    climate_feel(&lfeel[0], &lfeel[1], &lfeel[2]); lmood_cave = mood.cave; lmood_tense = mood.tense;
    climate_feel_set(h.wetn, h.snown, h.fog); mood.cave = h.cave; mood.tense = h.tense;   /* (the air it was taken in) */
    apple_hold(true, h.acut, h.asalt);                     /* (and its crop of apples) */
    shell_up = true;
    render_photo(true, true);
    render_hold(true, h.wx_on, h.wx_snow, h.wx_t, p->px, p->py, p->pz);
    return true;
}

static void live_begin(void);

static bool show(int k)
{
    photo_t p;
    uint32_t serial;
    if (!pload(order[k], &p, &serial)) return false;
    size_t n = shell_read(order[k], serial);
    if (!n) return false;                                  /* (nothing has been touched) */
    if (!live_saved) { memcpy(live_mobs, mobs, sizeof mobs); live_tod = M.tod; live_day = M.day; live_saved = true; }
    if (shown >= 0) undo_shown();
    held_light(0, 0, 0, 0);                                    /* the player's torch is not in the photo */
    shown = k;
    cur = p; cur_serial = serial;
    M.tod = p.tod; M.day = p.day;
    update_sky();
    lands_asof(true, p.rday, p.day);                       /* its lands as they were that day */
    mobs_clear();
    tgt_y = -1; crack_stage = 0;
    if (!open_shell(&p, n)) { live_begin(); return false; }   /* (a shell that does not read back: the flash is damaged; the live world comes back) */
    cl_due = true;                                         /* (its clouds are worked out the next frame: the sky of where and when it was taken, not of where and when you stand) */
    place_mobs_of(&p);
    returning = false;
#ifdef LK_DEV
    photo_shows++; photo_shell_opens++;
#endif
    return true;
}

static void live_begin(void)                               /* the live world starts coming back (shown: a photo's is up) */
{
    undo_shown();
    shown = -1;
    if (live_saved) { memcpy(mobs, live_mobs, sizeof mobs); live_saved = false; }   /* (the creatures stand at once, play runs while the window grows, as in a new world) */
    M.tod = live_tod; M.day = live_day;
    update_sky();
    lands_asof(false, 0, 0);
    if (world_progressive) world_arrive(P.x, P.z);         /* a small square at once, the rest ring by ring: the world shows, never a dark panel */
    else world_load_begin(P.x, P.z);
    returning = true;
}

static void leave(void)                                    /* B, or no photo left */
{
    confirm_del = false;
    if (!in_world) {                                       /* the title's world is made again by title_back: only the state goes back */
        if (shown >= 0) { undo_shown(); shown = -1; M.tod = live_tod; M.day = live_day; update_sky(); lands_asof(false, 0, 0); }
        if (live_saved) { memcpy(mobs, live_mobs, sizeof mobs); live_saved = false; }
        returning = false;
        menu_pop();
        title_back();
        return;
    }
    if (shown >= 0) live_begin();
    menu_pop();                                            /* out at once: the menu stands over a dark panel till the live world is in (photos_tick settles it) */
}

void photos_tick(void)                                     /* every update: the live world coming back is settled whichever screen is up */
{
    if (returning && scr != SC_PHOTOS && scr != SC_CAMERA) settle();
}

bool photos_hold(void) { return world_loading() && scr == SC_PLAY; }   /* play waits only while the window holds nothing at all (a test host that makes it whole over frames) */

/* The record gets a flag and its place is free for the next photo. */
static void delete_shown(void)
{
    unsigned at = order[shown];
    uint8_t e = cur.eyes | DELETED;
    int b = PHB(cur_slot);
    if (!svc_blob_write(b, PREC(at) + offsetof(prec_t, eyes), &e, 1) || !svc_blob_sync(b)) { toast("COULD NOT DELETE", "TRY AGAIN"); return; }   /* answer */
    memmove(&order[shown], &order[shown + 1], (size_t)(nlive - shown - 1) * sizeof *order);
    nlive--;
    set_taken(at, false);
    int k = shown;
    if (!nlive) { leave(); return; }
    if (k > nlive - 1) k = nlive - 1;                      /* the next one, or the newest if it was the last */
    if (!show(k)) leave();
}

void photos_live(void)                                     /* now, all of it (a save, a guide arrow) */
{
    if (shown >= 0) live_begin();
    if (!returning) return;
    world_load_finish();
    settle();
}

void photos_settle(void) { world_load_finish(); settle(); }   /* a photo's world, now (tests) */

bool photo_coming_back(void) { return returning && !grid && scr == SC_PHOTOS; }   /* read only: the screen's draw asks it (photos_loading settles, which only the update may do); the grid stays up while the world comes back, so no black for it */

bool photos_loading(void)                                  /* the live world is coming back; true also on the frame it came in (the picture of it is not drawn yet) */
{
    if (!returning) return false;
    settle();
    return true;
}

void photos_leave(void) { leave(); }                       /* the title's PHOTOS, left without a key */

bool photo_has_thumb(int slot) { return svc_blob_size(THB(slot)) == (size_t)THW * THH * 2; }

void photos_open_newest(void)
{
    if (!NPH) { toast("NO PHOTOS YET", "TAKE ONE WITH THE CAMERA"); return; }   /* answer */
    caption = true; confirm_del = false; grid = false;
    if (!show(NPH - 1)) { toast("CAN'T READ THE PHOTOS", "THE SAVE MAY BE DAMAGED"); return; }   /* the newest first */
    menu_push(SC_PHOTOS, 0);
}

void photos_open(void)                                     /* the album: a grid of its photos */
{
    if (!NPH) { toast("NO PHOTOS YET", "TAKE ONE WITH THE CAMERA"); return; }   /* answer */
    caption = true; confirm_del = false; grid = true; gsel = 0;
    menu_push(SC_PHOTOS, 0);
}


/* ---------- both screens ---------- */

#define SHOT (BTN_L | BTN_R | BTN_KEY_L | BTN_KEY_R)       /* a mouse click, or L / R: the photo */

static float axis(int8_t v)                               /* a stick: a dead zone, then gently at first (lightkeep.c's stick) */
{
    float f = (float)v * (1.0f / 127), a = f < 0 ? -f : f;
    if (a < 0.12f) return 0;
    a = (a - 0.12f) * (1.0f / 0.88f);
    a = a * (0.35f + 0.65f * a);
    return f < 0 ? -a : a;
}

static void aim(const input_t *in, bool left_too, bool pad)   /* turn: the right stick or the mouse as in play, the D-pad (the eyes) */
{
    float turn = lens(C.zoom) / TH;                        /* zoomed in: turns slower */
    float ax = axis(in->rx) * 0.10f + (float)in->mx * LK_MOUSE_SENS;
    float ay = axis(in->ry) * 0.075f - (float)in->my * LK_MOUSE_SENS;
    if (left_too) { ax += axis(in->lx) * 0.10f; ay += axis(in->ly) * 0.075f; }
    if (pad) {
        ax += 0.04f * (float)(!!(in->held & BTN_RIGHT) - !!(in->held & BTN_LEFT));
        ay += 0.03f * (float)(!!(in->held & BTN_UP) - !!(in->held & BTN_DOWN));
    }
    C.yaw += ax * turn;                                    /* right: looks right */
    if (C.yaw > PI_F) C.yaw -= 2 * PI_F;
    if (C.yaw < -PI_F) C.yaw += 2 * PI_F;
    C.pitch += ay * turn;
    if (C.pitch > 1.45f) C.pitch = 1.45f;
    if (C.pitch < -1.45f) C.pitch = -1.45f;
}

static void zoom(int z)                                    /* X (wheel up): in */
{
    C.zoom -= z;
    if (C.zoom < 0) C.zoom = 0;
    if (C.zoom > ZOOMS - 1) C.zoom = ZOOMS - 1;
}

static void fly(const input_t *in, int z)                  /* the free view: creative flight, through everything */
{
    aim(in, false, false);                                 /* (W is also the D-pad's up: only the stick and the mouse turn it) */
    float lx = axis(in->lx), ly = axis(in->ly), fx = fcos(C.yaw), fz = fsin(C.yaw);
    C.fx += (fx * ly - fz * lx) * FREE_V;
    C.fz += (fz * ly + fx * lx) * FREE_V;
    C.fy += (in->held & BTN_A) ? 0.2f : (in->held & (BTN_B | BTN_SNEAK)) ? -0.2f : 0;
    if (C.fx > P.x + FREE_R) C.fx = P.x + FREE_R;          /* the loaded world is around the player */
    if (C.fx < P.x - FREE_R) C.fx = P.x - FREE_R;
    if (C.fz > P.z + FREE_R) C.fz = P.z + FREE_R;
    if (C.fz < P.z - FREE_R) C.fz = P.z - FREE_R;
    if (C.fy < 0.5f) C.fy = 0.5f;
    if (C.fy > (float)WH - 2.0f) C.fy = (float)WH - 2.0f;
    zoom(z);
}

static bool serial_at(int k, uint32_t *n)                  /* the number of the k-th photo, oldest first */
{
    return svc_blob_read(PHB(cur_slot), PREC(order[k]), n, 4);
}

static void grid_update(const input_t *in, int dx, int dy)
{
    int n = dx + G_COLS * dy;
    if (in->pressed & BTN_R) n += G_PER;
    if (in->pressed & BTN_L) n -= G_PER;
    if (n) {
        gsel += n;
        if (gsel < 0) gsel = 0;
        if (gsel > NPH - 1) gsel = NPH - 1;
    }
    if (in->pressed & BTN_A) {
        if (show(NPH - 1 - gsel)) { grid = false; caption = true; sfx(SFX_OK); }
        else toast("CAN'T READ THAT PHOTO", "THE SAVE MAY BE DAMAGED");
        return;
    }
    if (in_world && (in->pressed & BTN_Y)) { sfx(SFX_OK); camera_open(); return; }   /* a new photo: the pause menu has one row for both */
    if (in->pressed & (BTN_B | BTN_START | BTN_SELECT)) { leave(); return; }
    if (shown >= 0 && small_ok(cur_serial)) return;        /* it is in: this frame's render grabs its picture */
    int first = gsel / G_PER * G_PER;                      /* a picture missing on this page: its photo is made in the background, the render grabs it */
    for (int p = first; p < first + G_PER && p < NPH; p++) {
        uint32_t id;
        int k = NPH - 1 - p;
        if (!serial_at(k, &id) || !small_ok(id)) continue;
        if (!show(k)) small_bad[id % SMALLS >> 3] |= (uint8_t)(1u << (id % SMALLS & 7));
        return;
    }
    if (shown >= 0) live_begin();   /* the live world is made behind the grid, a batch a frame at the normal pace (a long frame is what freezes), so B out finds it coming */
}

void photo_update(const input_t *in, int dx, int dy)
{
    if (scr == SC_CAMERA) {
        int z = !!(in->pressed & BTN_Y) - !!(in->pressed & BTN_X);   /* the mouse wheel */
        if (C.flash) C.flash--;
        if (C.saved) C.saved--;
        const float eye0[5] = {C.fx, C.fy, C.fz, C.yaw, C.pitch};
        const int zoom0 = C.zoom;
        fly(in, z);
        rec_step(!memcmp(eye0, (float[5]){C.fx, C.fy, C.fz, C.yaw, C.pitch}, sizeof eye0) && zoom0 == C.zoom);   /* (a held camera draws no view: the recording has the frame) */
        if (in->pressed & SHOT) take_photo();              /* a click; A flies up */
        else if (in->pressed & BTN_START) { if (rec.st) rec.leave = true; else menu_pop(); }   /* (a photo still being stored is finished first) */   /* B flies down */
        return;
    }
    settle();
    if (grid) { grid_update(in, dx, dy); return; }
    if (shown < 0) { leave(); return; }                    /* a save put the live world back */
    if (confirm_del) {                                     /* SELECT again deletes; anything else keeps it */
        if (in->pressed & BTN_SELECT) { confirm_del = false; delete_shown(); }
        else if (in->pressed || dx) confirm_del = false;
        return;
    }
    if (in->pressed & BTN_SELECT) { confirm_del = caption = true; sfx(SFX_CLICK); return; }
    int step = dx + 10 * (!!(in->pressed & BTN_UP) - !!(in->pressed & BTN_DOWN));   /* UP / DOWN: ten at a time */
    if (step && NPH > 1) {
        int k = (shown + step) % NPH;
        if (k < 0) k += NPH;
        if (k != shown && show(k)) sfx(SFX_CLICK);
    }
    if (in_world && (in->pressed & BTN_R)) {               /* the arrow, to where the player stood in it */
        if (guide_to(SP_PHOTO, 0, ffloor(cur.px), ffloor(cur.py + 0.1f), ffloor(cur.pz))) {
            photos_live(); confirm_del = false; menu_open(SC_PLAY, 0);
            toast_now("FOLLOW THE MARKER TO", "WHERE THE PHOTO WAS");   /* answer */
        }
        return;
    }
    if (in->pressed & BTN_A) caption = !caption;
    if (in->pressed & (BTN_B | BTN_START)) {               /* back to the grid, on this photo */
        grid = true; confirm_del = false;
        gsel = NPH - 1 - shown;
    }
}

static int film_made(void);

/* The rows of the film the camera shows now (SH when whole). */
int photo_film_rows(void)
{
    return rec.st == R_DRAW ? film_made() : small_has(rec.serial) ? SH : 0;
}

/* How far the photo has come, 0 .. 100, from the click to the shell stored: the draw is 0 .. 95 (film_made rows of SH), the pack 95, the write 96 .. 99
   (its steps); 100 as it is stored (the camera shows that till C.saved ends), 0 when none. It never goes back. */
int photo_develop_pct(void)
{
    if (rec.st == R_DRAW) { int v = film_made() * 95 / SH; return v ? v : rec.row > 0; }   /* (1 once a band is drawn: the panel is up from then, as the bar's first step is a few bands in) */
    if (rec.st == R_PACK) return 95;
    if (rec.st == R_WRITE) return 96 + rec.ws;
    return scr == SC_CAMERA && C.saved ? 100 : 0;
}

#define DEV_H 70                                           /* the camera's panel while a photo develops: words, the bar, the film, the controls */

rect_t photo_rect(void)
{
    if (scr == SC_CAMERA && C.flash) return (rect_t){VX, VY, LK_VIEW_W, LK_VIEW_H};
    if (scr == SC_CAMERA && photo_develop_pct()) return (rect_t){VX, (int16_t)(VY + LK_VIEW_H - DEV_H), LK_VIEW_W, DEV_H};
    if (scr == SC_PHOTOS && grid) return G_R;
    if (scr == SC_PHOTOS && !caption) return (rect_t){0, 0, 0, 0};
    int h = 2 * BAR_H - 6;                                 /* two lines */
    return (rect_t){VX, (int16_t)(VY + LK_VIEW_H - h), LK_VIEW_W, (int16_t)h};
}

/* ---------- the view into the small pictures, a strip at a time ----------
 * A photo just taken (once the flash is over), or one on the wall without its small picture, is
 * grabbed from the frame's view: the frame redraws all of it (photo_grab_begin says so) and each
 * strip hands over its rows (photo_grab_rows, top to bottom, before the bars go over them). The
 * grid's picture is the average of 4 pixels; the title's tile is 1 pixel in every few. */
typedef struct {
    bool     small : 1, thumb : 1;             /* grabbing into these this frame */
    bool     ok : 1, tok : 1;                  /* no write failed */
    uint32_t n;                            /* the photo whose small picture it is */
    int16_t  sj, tj;                       /* the next row of each */
    bool     upper : 1;                     /* small: row sj's upper pixels are in pa, pb */
    uint16_t pa[SW], pb[SW];
} grab_t;
static grab_t gr;

/* The film's rows made so far in the draw: the share of the view's rows the recorder has drawn, of the small picture's SH, and no more than its bands have handed over
   (the first few bands hand over none yet). The bar is these rows, so the film and the bar say the same thing; both are whole as the last band is drawn. */
static int film_made(void)
{
    int n = rec.row * SH / LK_VIEW_H;
    return rec.feed && gr.sj < n ? gr.sj : n;
}

#define GRAB_VH (LK_VIEW_H - (2 * BAR_H - 6) - 12) /* a little off the top and the bar; the middle of it, the picture's shape */

/* The entry of a ring in its blob: zeros up to it, then a 0 head (nothing yet). */
static bool ring_open(int b, size_t off)
{
    static const uint8_t zero[256];
    size_t size = svc_blob_size(b);
    bool ok = true;
    while (ok && size < off) {
        size_t k = off - size < sizeof zero ? off - size : sizeof zero;
        ok = svc_blob_write(b, size, zero, k);
        size += k;
    }
    uint32_t m = 0;
    return ok && svc_blob_write(b, off, &m, 4);
}

bool photo_grab_begin(void)
{
    if (rec.feed && scr == SC_CAMERA) return false;        /* (the recorder's bands are filling the small pictures: gr is theirs) */
    gr.small = gr.thumb = false;
    if (world_loading()) return false;                     /* no picture yet: the view is the placeholder */
    if (cur_slot <= 0 || (scr != SC_CAMERA && scr != SC_PHOTOS) || (scr == SC_CAMERA && C.flash)) return false;
    if (thumb_due && scr == SC_CAMERA && small_ok(thumb_serial)) { gr.small = true; gr.n = thumb_serial; }
    else if (scr == SC_PHOTOS && shown >= 0 && small_ok(cur_serial)) { gr.small = true; gr.n = cur_serial; }   /* a photo seen without its small picture */
    gr.thumb = (thumb_due && scr == SC_CAMERA) ||          /* a photo just taken; or an older world's newest, seen on its wall */
               (scr == SC_PHOTOS && shown == NPH - 1 && !photo_has_thumb(cur_slot) && !thumb_gave_up);
    if (gr.thumb) thumb_due = false;
    gr.ok = gr.tok = true;
    gr.sj = gr.tj = 0;
    gr.upper = false;
    if (gr.small) gr.ok = ring_open(TGB(cur_slot), SOFF(gr.n));
    return gr.small || gr.thumb;
}

void photo_grab_rows(const uint16_t *fb, int y0, int y1)
{
    (void)y0;                                              /* strips come top to bottom: rows above it were handed over */
    if (gr.small) {
        int vw = GRAB_VH * SW / SH, vx = VX + (LK_VIEW_W - vw) / 2;
        while (gr.sj < SH && gr.ok) {
            int j = gr.sj, ya = VY + 6 + j * GRAB_VH / SH, yb = VY + 6 + (2 * j + 1) * GRAB_VH / (2 * SH);
            if (!gr.upper) {
                if (ya >= y1) break;
                for (int i = 0; i < SW; i++) {
                    gr.pa[i] = fb[ya * SCREEN_W + vx + i * vw / SW];
                    gr.pb[i] = fb[ya * SCREEN_W + vx + (2 * i + 1) * vw / (2 * SW)];
                }
                gr.upper = true;
            }
            if (yb >= y1) break;                           /* in the next strip */
            uint16_t row[SW];
            for (int i = 0; i < SW; i++)
                row[i] = avg4(gr.pa[i], gr.pb[i], fb[yb * SCREEN_W + vx + i * vw / SW], fb[yb * SCREEN_W + vx + (2 * i + 1) * vw / (2 * SW)]);
            gr.ok = svc_blob_write(TGB(cur_slot), SOFF(gr.n) + 4 + (size_t)j * sizeof row, row, sizeof row);
            gr.upper = false;
            gr.sj++;
        }
    }
    if (gr.thumb) {
        int vw = GRAB_VH * THW / THH, vx = VX + (LK_VIEW_W - vw) / 2;
        for (; gr.tj < THH && gr.tok; gr.tj++) {
            int y = VY + 6 + gr.tj * GRAB_VH / THH;
            if (y >= y1) break;
            uint16_t row[THW];
            for (int i = 0; i < THW; i++) row[i] = fb[y * SCREEN_W + vx + i * vw / THW];
            gr.tok = svc_blob_write(THB(cur_slot), (size_t)gr.tj * sizeof row, row, sizeof row);
        }
    }
}

void photo_grab_end(void)
{
    if (gr.small) {
        uint32_t m = gr.n + 1;                             /* its head last: complete */
        bool ok = gr.ok && gr.sj == SH && svc_blob_write(TGB(cur_slot), SOFF(gr.n), &m, 4) && svc_blob_sync(TGB(cur_slot));
        if (ok) small_ver++; else small_bad[gr.n % SMALLS >> 3] |= (uint8_t)(1u << (gr.n % SMALLS & 7));
    }
    if (gr.thumb && (!gr.tok || gr.tj < THH || !svc_blob_sync(THB(cur_slot)))) {
        svc_blob_erase(THB(cur_slot));
        thumb_gave_up = true;
    }
    gr.small = gr.thumb = false;
}

/* The recorder's bands hand the small and the title pictures over (the same hooks as the live strips, in the grab's own state, which the live
   photo_grab_begin leaves alone meanwhile). They are the photo's own picture, drawn at the full level, so the live view needs no grab after
   the flash (a whole view drawn again in one frame, on water 60 ms on the board). */
static void rec_feed_begin(void)
{
    memset(&gr, 0, sizeof gr);
    if (small_ok(rec.serial)) { gr.small = true; gr.n = rec.serial; }
    gr.thumb = thumb_due;
    if (gr.thumb) thumb_due = false;
    gr.ok = gr.tok = true;
    if (gr.small) gr.ok = ring_open(TGB(cur_slot), SOFF(gr.n));
    rec.feed = gr.small || gr.thumb;
}

static void rec_feed_rows(const uint16_t *fb, int y0, int y1)
{
    if (rec.feed) photo_grab_rows(fb, y0, y1);
}

static void rec_feed_end(void)
{
    if (!rec.feed) return;
    rec.feed = false;
    photo_grab_end();
    gr.small = gr.thumb = false;
}

static void draw_grid(uint16_t *fb)
{
    rect_t r = G_R;
    kit_panel(fb, r);
    char t[24];
    int pages = (NPH + G_PER - 1) / G_PER, first = gsel / G_PER * G_PER;
    ui_fmt(t, sizeof t, "PHOTOS  %d", NPH);
    kit_text(fb, r.x + 10, r.y + 8, t, K_TITLE);
    if (pages > 1) {
        ui_fmt(t, sizeof t, "PAGE %d/%d", first / G_PER + 1, pages);
        kit_text_r(fb, r.x + r.w - 10, r.y + 8, t, K_MUTED);
    }
    const int tw = SW + 6, th = SH + 6, gap = 4;
    int x0 = r.x + (r.w - (G_COLS * tw + (G_COLS - 1) * gap)) / 2, y0 = r.y + 28;
    for (int i = 0; i < G_PER && first + i < NPH; i++) {
        int p = first + i, k = NPH - 1 - p;
        int x = x0 + i % G_COLS * (tw + gap), y = y0 + i / G_COLS * (th + gap);
        bool on = p == gsel;
        kit_tile(fb, (rect_t){x, y, tw, th}, on ? KT_ON : KT_IDLE);
        uint32_t id;
        bool got = serial_at(k, &id) && small_draw(id, fb, x + 3, y + 3);
        if (!got) kit_blank(fb, x + 3, y + 3, SW, SH);
        ui_fmt(t, sizeof t, "%d", k + 1);
        kit_badge(fb, (rect_t){x, y, tw, th}, t, got ? K_TEXT : K_MUTED, 2);
    }
    const char *h = !in_world ? (pages > 1 ? HINT("A: OPEN  L/R: PAGE  B: BACK", "SPACE: OPEN  Q/R: PAGE  ESC: BACK") :
                                             HINT("A: OPEN   B: BACK", "SPACE: OPEN   ESC: BACK")) :
                    pages > 1 ? HINT("A: OPEN  L/R: PAGE  Y: NEW  B: BACK", "SPACE: OPEN  Q/R: PAGE  C: NEW  ESC") :
                                HINT("A: OPEN   Y: NEW PHOTO   B: BACK", "SPACE: OPEN   C: NEW PHOTO   ESC: BACK");
    kit_text_c(fb, r, r.y + r.h - 20, h, K_MUTED);
}

/* While the live world is coming back (after the wall, or at a start) the view is a dark panel: nothing is drawn of the cells made so far. */
bool photo_pending_view(uint16_t *fb, int y0, int y1)
{
    if (!world_loading()) return false;
    kit_blank(fb, VX, y0, LK_VIEW_W, y1 - y0);
    return true;
}

bool photo_wall(void) { return scr == SC_PHOTOS && grid; }   /* the album's grid stands on a flat wall, whatever the window holds (a photo's cells, the live world half made): the same from the menu, from a photo and back */

uint32_t photo_pending_sig(void) { return (world_loading() ? 0xffffffu * 2654435761u : 0) + (photo_wall() ? 0x9e3779b9u : 0); }

/* The film: the small picture as far as the recorder's bands have made it, top to bottom (rows not yet made are dark). */
#define SAVED_FLASH 4                                      /* frames the film's frame flashes as the photo is stored */
static uint32_t film_n;
static int film_rows;
static void film_row(int j, uint16_t *out)
{
    if (j < film_rows && svc_blob_read(TGB(cur_slot), SOFF(film_n) + 4 + (size_t)j * SW * 2, out, SW * 2)) return;
    for (int i = 0; i < SW; i++) out[i] = 0;
}

void photo_render(uint16_t *fb)
{
    rect_t r = photo_rect();
    if (scr == SC_CAMERA && C.flash) { kit_flash(fb, r); return; }
    if (!r.w) return;
    if (scr == SC_PHOTOS && grid) { draw_grid(fb); return; }
    kit_bar(fb, r);
    char t[40];
    if (scr == SC_CAMERA) {
        if (photo_develop_pct()) {                         /* developing: words and the bar, the film growing, the controls under */
            int pct = photo_develop_pct();
            if (rec.st == R_DRAW) ui_fmt(t, sizeof t, "DEVELOPING THE PHOTO  %d%%", pct);
            else if (rec.st) ui_fmt(t, sizeof t, "SAVING THE PHOTO  %d%%", pct);
            else ui_fmt(t, sizeof t, C.replaced ? "SAVED! (OLDEST ONE REMOVED)" : "PHOTO SAVED!  %d/%d", NPH, MAX_PHOTOS);
            kit_text(fb, r.x + 8, r.y + 8, t, K_TITLE);
            const int fw = SW + 6, fh = SH + 6, fx = r.x + r.w - 8 - fw;
            rect_t track = {r.x + 8, r.y + 22, fx - 12 - (r.x + 8), 12};
            kit_tile(fb, track, KT_IDLE);
            kit_progress(fb, (rect_t){track.x + 2, track.y + 2, track.w - 4, track.h - 4}, pct);
            if (!world_quiet()) kit_text(fb, r.x + 8, r.y + 38, "WAIT: THE WORLD IS COMING IN", K_MUTED);
            if (C.saved > 2 * TARGET_FPS - SAVED_FLASH) kit_flash(fb, (rect_t){fx, r.y + 6, fw, fh});   /* (stored: the film's frame flashes) */
            else kit_tile(fb, (rect_t){fx, r.y + 6, fw, fh}, KT_IDLE);
            film_n = rec.serial; film_rows = photo_film_rows();
            kit_picture(fb, (rect_t){fx + 3, r.y + 9, SW, SH}, SW, SH, film_row);
            kit_text_c(fb, r, r.y + DEV_H - 14, HINT("STICKS: FLY, LOOK  A/B: UP, DOWN", "WASD, MOUSE  SPACE/SHIFT: UP, DOWN"), K_MUTED);
            return;
        }
        if (cur_slot < 1) ui_fmt(t, sizeof t, "NO PHOTOS IN THIS WORLD");
        else if (!world_quiet()) ui_fmt(t, sizeof t, "WAIT: THE WORLD IS COMING IN");
        else ui_fmt(t, sizeof t, HINT("R: PHOTO  START: BACK", "CLICK: PHOTO  ENTER: BACK"));
        kit_text_c(fb, r, r.y + 6, t, cur_slot < 1 || !world_quiet() ? K_MUTED : K_TEXT);
        const char *h = HINT("STICKS: FLY, LOOK  A/B: UP, DOWN", "WASD, MOUSE  SPACE/SHIFT: UP, DOWN");
        kit_text_c(fb, r, r.y + 23, h, K_MUTED);
        return;
    }
    if (shown < 0) return;
    if (confirm_del) {
        const char *q = "DELETE THIS PHOTO FOR GOOD?", *k = HINT("SELECT: YES, DELETE   ANY KEY: KEEP IT", "E: YES, DELETE   ANY KEY: KEEP IT");
        kit_text_c(fb, r, r.y + 6, q, K_BAD);
        kit_text_c(fb, r, r.y + 23, k, K_TEXT);
        return;
    }
    ui_fmt(t, sizeof t, "%d/%d  DAY %u", shown + 1, NPH, cur.day);
    kit_text(fb, r.x + 8, r.y + 6, t, K_TITLE);
    const char *d = !in_world ? HINT("SELECT: DELETE", "E: DELETE") :          /* the title's: no one to guide */
                    HINT("R: GUIDE  SELECT: DELETE", "R: GUIDE  E: DELETE");
    kit_text_r(fb, r.x + r.w - 8, r.y + 6, d, K_MUTED);
    const char *h = NPH > 10 ? HINT("< >  UP DOWN: 10  A: HIDE  B: BACK", "< >  UP DN: 10  SPACE: HIDE  ESC: BACK") :
                    NPH > 1 ? HINT("< >   A: HIDE   B: BACK", "< >   SPACE: HIDE   ESC: BACK") :
                    HINT("A: HIDE   B: BACK", "SPACE: HIDE   ESC: BACK");
    kit_text_c(fb, r, r.y + 23, h, K_MUTED);
}

uint32_t photo_sig(void)
{
    int v[14] = {NPH, shown, caption, (C.saved != 0) | (C.saved > 2 * TARGET_FPS - SAVED_FLASH) << 1, C.flash != 0, C.replaced, scr == SC_PHOTOS && shown >= 0 ? (int)cur.day : 0, at_head(), confirm_del,
                 grid, gsel, (int)small_ver, returning << 1 | (rec.st ? 1 + rec.row / 8 + rec.st * 64 + rec.ws * 256 : 0) << 3 | (scr == SC_CAMERA && !world_quiet()) << 20, photo_develop_pct() << 8 | gr.sj};
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)v;
    for (size_t i = 0; i < sizeof v; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

/* ---------- saves ---------- */

void photos_clear(void) { album_reset(); }

void photos_erase(int slot)                                /* the world in this slot is gone */
{
    svc_blob_erase(PHB(slot));
    svc_blob_erase(JRB(slot));                             /* (an older album's journal) */
    svc_blob_erase(THB(slot));
    svc_blob_erase(TGB(slot));
    if (slot > 0) svc_blob_erase(SHB(slot));
    if (slot == cur_slot) album_reset();
}

void photos_read(void)
{
    photos_clear();
    int slot = cur_slot;
    if (slot < 1) return;
    phdr_t h;
    size_t size = svc_blob_size(PHB(slot));
    if (!size) return;
    if (size >= sizeof h && svc_blob_read(PHB(slot), 0, &h, sizeof h) && h.magic == PHOTO_MAGIC && h.cap == MAX_PHOTOS &&
        h.used <= MAX_PHOTOS && size >= PREC(h.used))
        hd = h;
    else {                                                 /* an album of an older format (photos without shells, or a longer one): dropped, with its pictures */
        svc_blob_erase(PHB(slot)); svc_blob_erase(JRB(slot)); svc_blob_erase(THB(slot)); svc_blob_erase(TGB(slot)); svc_blob_erase(SHB(slot));
        return;
    }
    for (unsigned at = 0; at < hd.used; at++) {            /* which places hold photos, and in what order */
        struct { uint32_t serial; uint8_t hat, eyes; } id;
        if (!svc_blob_read(PHB(slot), PREC(at), &id, sizeof id)) { album_reset(); return; }
        if (id.eyes & DELETED) continue;
        sc.serial[at] = id.serial;
        set_taken(at, true);
        if (id.serial >= hd.next) hd.next = id.serial + 1;
        int i = nlive++;
        while (i > 0 && sc.serial[order[i - 1]] > id.serial) { order[i] = order[i - 1]; i--; }     /* insertion sort */
        order[i] = (uint16_t)at;
    }
}

size_t photos_ram(void)
{
    return sizeof hd + sizeof sc + sizeof order + sizeof taken + sizeof cur + sizeof C + sizeof live_mobs + sizeof live_tod + sizeof live_day + sizeof lfeel + sizeof cl_due + 2 + 8 + 16 + 16 + sizeof rec + 8 + shell_ram();
}
