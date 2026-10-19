/*
 * photo.c - the selfie camera and the photo wall.
 *
 * The camera (pause > CAMERA) starts in front of the player, as far out as it
 * goes, looking back. Left / right take it all the way around, up / down from
 * a little below to high above; X / Y (the mouse wheel) zoom; A takes a photo.
 * The player is drawn from the front, the back or the side, by where the
 * camera is. A wall behind the camera pulls it in. SELECT puts the camera in
 * the player's eyes: the arrows look around (the player does not turn) and
 * X / Y change the lens, from the normal view to 3x. SELECT again: the map, a
 * square piece of world around the player cut out and seen isometrically from
 * high up on a corner (render.c); left / right turn it a quarter, up / down
 * tilt it, X / Y make the piece bigger or smaller. SELECT: the free view, a
 * ghost: it flies as in creative (left stick or WASD, A up, B down, the right
 * stick or the mouse turn it, X / Y zoom), through blocks, up to FREE_R from the
 * player. SELECT: back to the selfie. In all of them a click (L / R) takes the photo.
 *
 * A photo is not pixels (150 KB): it is what it takes to draw it again, the
 * camera, the time of day, the player and the creatures in it with their hats
 * (140 bytes, on flash). The world in it is the live world except where blocks
 * changed since. Those changes go to a journal shared by all photos: the first
 * time a block near a photo changes after a photo was taken, its old value is
 * appended with the number of photos taken so far (its epoch). A photo needs
 * the first entry of every block with a later epoch. Showing a photo swaps
 * those old values into the edit table (a changed block always has an edit,
 * and edits are never removed), regenerates the RAM window around the camera
 * and puts the photo's clock and creatures in; leaving swaps them back. Torch
 * light comes out right too, since it is computed from the edit table.
 *
 * Both live on flash in blobs of the world's own. The album is a table of
 * MAX_PHOTOS places; a photo can be in any of them, with its number in its
 * record (numbers are never reused, so the journal does not care where a
 * photo is). Deleting frees its place at once; when every place is taken the
 * oldest photo's is used. Only the photo on screen, the order of the photos
 * (2 bytes each) and the newest journal entries are in RAM. The journal is a
 * ring: when it is full the oldest entries go (the oldest photos then show
 * later changes of those blocks).
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

#define PR    23                           /* "near" a photo: within this of its camera in x and z */
#define CHEST 0.95f                        /* the camera circles this point, above the player's feet */
#define EL_LO -0.3f                        /* camera height: a little below ... */
#define EL_HI 1.1f                         /* ... to high above (radians) */
#define FAR   6.0f                         /* zoomed out: where it starts */
#define NEAR  1.5f
#define TH    0.70f                        /* the normal lens: tan of half the view's width */
#define ZOOMS 5                            /* lenses for the eyes: TH / 1, 1.5, 2, 2.5, 3 */
#define MAPS  4                            /* map sizes: 2 * map_half[k] blocks across */
#define MAP_EL  0.5236f                    /* the map's tilt at first: 30 degrees, 2:1 pixel stairs */
#define MAP_DEEP 6                         /* the map's cut goes this far under its lowest ground */
#define MAP_BIT  0x10                      /* in a photo's eyes byte: a map, its size in bits 1-3 */
#define FREE_BIT 0x20                      /* ... a free view: the lens in bits 1-3, the player drawn in it */
#define FREE_R   20.0f                     /* the free camera goes this far from the player (the RAM window is 48 across) */
#define FREE_V   0.36f                     /* ... this fast, blocks a frame: creative flight (lightkeep.c) */
#ifndef JCAP
#define JCAP  16384                        /* journal entries kept per world (192 KB of flash at most) */
#endif
#define TAIL  64                           /* journal entries held in RAM before they are written */
#define APPLY 1024                         /* blocks one photo can swap at a time */
#define DELETED 0x80                       /* in a record's eyes byte: the place is free */
#define NEAR_BITS 4096                     /* 16 x 16 block chunks near some photo (a hash: false alarms only cost journal space) */
#define PHOTO_MAGIC 0x34544850u            /* "PHT4": the album on flash */
#define JRN_MAGIC   0x334e524au            /* "JRN3" */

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
typedef struct { uint32_t magic, cap, next, used; uint8_t near[NEAR_BITS / 8]; } phdr_t;   /* next: the number of the next photo; used: places ever filled */
typedef struct { uint32_t magic, cap, total; } jhdr_t;                                     /* entries ever appended */
typedef struct { uint32_t e; int16_t x, z; uint8_t y, b; uint16_t pad; } jent_t;          /* block (x, y, z) was b while photos 0 .. e-1 existed */

_Static_assert(LK_DAY_LEN <= 0x10000, "a photo's tod keeps its real day in its top half");
_Static_assert(sizeof(prec_t) == 144 && sizeof(jent_t) == 12 && MAX_PHOTOS < 65536, "the album's records are fixed size");

static phdr_t  hd;                         /* the album's header, as on flash */
static jhdr_t  jh;
static jent_t  tail[TAIL];                 /* appended since the last write; the newest epoch only */
static int     ntail;
static union {
    struct {                               /* the photo on screen: the edits swapped for it, and what they held */
        uint16_t i[APPLY];
        uint8_t  b[APPLY];
        uint8_t  applied[(LK_EDIT_CAP + 7) / 8];
    } r;
    uint32_t serial[MAX_PHOTOS];           /* while an album loads: the number of the photo in each place */
} sc;
static int      nrest;

static photo_t cur;                        /* the photo on screen */
static uint32_t cur_serial;                /* its number */
static int     shown = -1;                 /* its place in the wall (0 = oldest), -1 = none */
static uint16_t order[MAX_PHOTOS];         /* the places of the photos, oldest first */
static uint8_t  taken[(MAX_PHOTOS + 7) / 8];   /* places with a photo in them */
static int     nlive;                      /* how many photos: what the wall shows */
static bool    confirm_del;                /* the wall asks whether to delete the photo on screen */
#define NPH nlive

static struct { float ang, el, dist, d, yaw, pitch; int flash, saved, failed, zoom; bool replaced, eyes;
                float myaw, mel, mx, mz; int msize; bool map;
                bool ghost; float fx, fy, fz; } C;   /* the camera (m...: the map; f...: the free view) */
static const int8_t map_half[MAPS] = {8, 12, 16, 20};
static bool     caption = true;
static mob_t    live_mobs[MAX_MOBS];
static uint32_t live_tod;

#define JRB(s)  ((s) * 2 + 1)              /* a world's blobs: the journal, the album */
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

/* The k-th photo (0 = the oldest): where its camera stood and looked, its season; false: none, or a map. */
bool photo_pose(int k, float pose[5], int *season)
{
    photo_t p;
    uint32_t serial;
    if (k < 0 || k >= NPH || !pload(order[k], &p, &serial) || (p.eyes & MAP_BIT)) return false;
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
    else if (p->eyes & MAP_BIT) map_eye(e, p->x, p->z, map_half[(p->eyes >> 1 & 7) % MAPS], p->yaw, -p->pitch);
    else if (p->eyes & FREE_BIT) e->th = lens(p->eyes >> 1 & 7);
}

void view_eye(eye_t *e)
{
    memset(e, 0, sizeof *e);
    e->th = TH;
    if (title_eye(e)) return;                              /* behind the title menus (title.c) */
    if (shown >= 0) {
        photo_eye(&cur, e);
    } else if (scr == SC_CAMERA && C.map) {
        map_eye(e, C.mx, C.mz, map_half[C.msize], C.myaw, C.mel);
        e->me = true; e->mx = P.x; e->my = P.y; e->mz = P.z; e->hat = S.hat;
        e->myaw = (float)yaw16(P.yaw) * (1.0f / 10000);
    } else if (scr == SC_CAMERA && C.ghost) {
        e->x = C.fx; e->y = C.fy; e->z = C.fz; e->yaw = C.yaw; e->pitch = C.pitch; e->th = lens(C.zoom);
        e->me = true; e->mx = P.x; e->my = P.y; e->mz = P.z; e->hat = S.hat;
        e->myaw = (float)yaw16(P.yaw) * (1.0f / 10000);
    } else if (scr == SC_CAMERA && C.eyes) {
        e->x = P.x; e->y = P.y + 1.6f; e->z = P.z; e->yaw = C.yaw; e->pitch = C.pitch; e->th = lens(C.zoom);
    } else if (scr == SC_CAMERA) {
        float dir = P.yaw + C.ang, ce = fcos(C.el);
        e->x = P.x + fcos(dir) * ce * C.d; e->y = P.y + CHEST + fsin(C.el) * C.d; e->z = P.z + fsin(dir) * ce * C.d;
        e->yaw = dir + PI_F; e->pitch = -C.el;             /* looking at the point it circles */
        e->me = true; e->mx = P.x; e->my = P.y; e->mz = P.z; e->hat = S.hat;
        e->myaw = (float)yaw16(P.yaw) * (1.0f / 10000);  /* as a photo stores it */
    } else {
        e->x = P.x; e->y = P.y + 1.6f + P.bob_y; e->z = P.z; e->yaw = P.yaw; e->pitch = P.pitch;
        e->th = TH * view_widen;
    }
}

/* ---------- the camera ---------- */

static void camera_fit(void)                               /* a wall behind it pulls it in */
{
    float dir = P.yaw + C.ang, ce = fcos(C.el), dy = fsin(C.el), lim = C.dist;
    if (dy > 0.01f && ((float)WH - 2.0f - (P.y + CHEST)) / dy < lim) lim = ((float)WH - 2.0f - (P.y + CHEST)) / dy;   /* below the sky's end */
    C.d = ray_free(P.x, P.y + CHEST, P.z, fcos(dir) * ce, dy, fsin(dir) * ce, lim + 0.3f) - 0.3f;
    if (C.d > lim) C.d = lim;
    if (C.d < 0.4f) C.d = 0.4f;
}

void camera_open(void)
{
    C.ang = 0; C.el = 0.15f; C.dist = FAR; C.flash = C.saved = C.zoom = 0; C.replaced = C.eyes = C.map = C.ghost = false;
    C.mx = P.x; C.mz = P.z;
    C.myaw = (float)ffloor(P.yaw / (PI_F / 2)) * (PI_F / 2) + PI_F / 4;   /* the map: from the corner behind the player */
    C.mel = MAP_EL; C.msize = 1;
    camera_fit();
    tgt_y = -1; crack_stage = 0;                           /* no block outline in photos */
    if (scr == SC_PLAY) menu_open(SC_CAMERA, 0);           /* D-pad up in play: back to play when it closes */
    else menu_push(SC_CAMERA, 0);
}

/* ---------- the album on flash ---------- */

static unsigned near_bit(int cx, int cz)
{
    uint32_t h = (uint32_t)cx * 0x9E3779B1u ^ (uint32_t)cz * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 13;
    return h & (NEAR_BITS - 1);
}

static bool near_has(int x, int z)
{
    unsigned b = near_bit(x >> 4, z >> 4);
    return hd.near[b >> 3] >> (b & 7) & 1;
}

static void near_mark(phdr_t *h, float fx, float fz)       /* the chunks a photo from here can show */
{
    int x = ffloor(fx), z = ffloor(fz);
    for (int cx = (x - PR) >> 4; cx <= (x + PR) >> 4; cx++)
        for (int cz = (z - PR) >> 4; cz <= (z + PR) >> 4; cz++) {
            unsigned b = near_bit(cx, cz);
            h->near[b >> 3] |= (uint8_t)(1u << (b & 7));
        }
}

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
        if (!pload(order[i], &p, &serial) || (p.eyes & MAP_BIT) || k-- > 0) continue;
        memset(e, 0, sizeof *e);
        e->th = TH;
        photo_eye(&p, e);
        *tod = p.tod;
        return true;
    }
    return false;
}

static void album_reset(void)
{
    memset(&hd, 0, sizeof hd);
    hd.magic = PHOTO_MAGIC; hd.cap = MAX_PHOTOS;
    memset(&jh, 0, sizeof jh);
    jh.magic = JRN_MAGIC; jh.cap = JCAP;
    memset(taken, 0, sizeof taken);
    nlive = 0;
    ntail = nrest = 0;
    shown = -1;
    confirm_del = false;
    grid = false;
    memset(small_bad, 0, sizeof small_bad);
}

/* The journal: entries ever appended, number i in ring place i % JCAP; the RAM tail follows the written ones. */

static bool jflush(void)
{
    if (!ntail) return true;
    int b = JRB(cur_slot);
    if (svc_blob_size(b) < sizeof jh && !svc_blob_write(b, 0, &jh, sizeof jh)) return false;
    uint32_t i = jh.total, n = (uint32_t)ntail;
    while (n) {                                            /* the ring may wrap in the middle */
        uint32_t run = JCAP - i % JCAP;
        if (run > n) run = n;
        if (!svc_blob_write(b, JENT(i), tail + (i - jh.total), run * sizeof(jent_t))) return false;
        i += run; n -= run;
    }
    jhdr_t h = jh;
    h.total += (uint32_t)ntail;
    if (!svc_blob_write(b, 0, &h, sizeof h) || !svc_blob_sync(b)) return false;   /* the commit */
    jh = h; ntail = 0;
    return true;
}

static bool jfetch(uint32_t i, jent_t *out, uint32_t n)    /* entries i .. i+n-1, all still held */
{
    while (n) {
        if (i >= jh.total) { memcpy(out, &tail[i - jh.total], n * sizeof *out); return true; }
        uint32_t run = n;
        if (run > jh.total - i) run = jh.total - i;
        if (run > JCAP - i % JCAP) run = JCAP - i % JCAP;
        if (!svc_blob_read(JRB(cur_slot), JENT(i), out, run * sizeof *out)) return false;
        i += run; out += run; n -= run;
    }
    return true;
}

static uint32_t jfirst_after(uint32_t s, uint32_t lo, uint32_t hi)   /* the first entry of an epoch after s */
{
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        jent_t t;
        if (!jfetch(mid, &t, 1)) return hi;
        if (t.e > s) hi = mid; else lo = mid + 1;
    }
    return lo;
}

/* A block near a photo is about to change: keep its old value for the photos taken before. */
void photo_note(int x, int y, int z, int old)
{
    if (!NPH || shown >= 0 || !near_has(x, z)) return;
    for (int i = 0; i < ntail; i++)                        /* already noted this epoch: keep the oldest value */
        if (tail[i].x == x && tail[i].z == z && tail[i].y == y) return;
    if (ntail == TAIL && !jflush()) return;                /* no room: later changes show in old photos */
    tail[ntail++] = (jent_t){hd.next, (int16_t)x, (int16_t)z, (uint8_t)y, (uint8_t)old, 0};
}

/* Put photo n's old values into the edit table (the first entry of a block wins), remembering the live ones. */
static void apply_old(uint32_t n)
{
    uint32_t end = jh.total + (uint32_t)ntail, lo = end > JCAP ? end - JCAP : 0;
    memset(sc.r.applied, 0, sizeof sc.r.applied);
    nrest = 0;
    for (uint32_t i = jfirst_after(n, lo, end); i < end;) {
        jent_t buf[16];
        uint32_t c = end - i < 16 ? end - i : 16;
        if (!jfetch(i, buf, c)) break;
        for (uint32_t k = 0; k < c; k++) {
            edit_t *e = edit_find(buf[k].x, buf[k].y, buf[k].z);
            if (!e) continue;
            int at = (int)(e - edits);
            if ((sc.r.applied[at >> 3] >> (at & 7) & 1) || nrest == APPLY) continue;
            sc.r.applied[at >> 3] |= (uint8_t)(1u << (at & 7));
            sc.r.i[nrest] = (uint16_t)at; sc.r.b[nrest++] = e->b;
            e->b = buf[k].b;
        }
        i += c;
    }
}

static void unapply_old(void)
{
    for (int i = 0; i < nrest; i++) edits[sc.r.i[i]].b = sc.r.b[i];
    nrest = 0;
}

/* The photo is written first, then the header that counts it: a cut in between loses the photo, not the album. */
static bool commit_photo(const photo_t *p)
{
    if (cur_slot < 1 || !jflush()) return false;           /* older epochs are on flash before the epoch moves */
    int b = PHB(cur_slot);
    if (svc_blob_size(b) < sizeof hd) {                    /* a new album: no old pictures under its numbers */
        svc_blob_erase(TGB(cur_slot));
        if (!svc_blob_write(b, 0, &hd, sizeof hd)) return false;
    }
    int at = free_place();
    bool lost = is_taken((unsigned)at);                    /* every place is taken: the oldest goes */
    prec_t r;
    pack(p, hd.next, &r);
    phdr_t h = hd;
    near_mark(&h, p->x, p->z);
    h.next++;
    if ((unsigned)at >= h.used) h.used = (uint32_t)at + 1;
    if (!svc_blob_write(b, PREC(at), &r, sizeof r) || !svc_blob_write(b, 0, &h, sizeof h) || !svc_blob_sync(b)) return false;
    hd = h;
    if (lost) { memmove(order, order + 1, (size_t)(nlive - 1) * sizeof *order); nlive--; }
    order[nlive++] = (uint16_t)at;                         /* the newest photo has the biggest number */
    set_taken((unsigned)at, true);
    return true;
}

static void snap(photo_t *p, uint8_t eyes)                 /* what view_eye sees now */
{
    memset(p, 0, sizeof *p);
    eye_t e;
    view_eye(&e);
    p->x = e.x; p->y = e.y; p->z = e.z; p->yaw = e.yaw; p->pitch = e.pitch;
    p->px = P.x; p->py = P.y; p->pz = P.z; p->hat = S.hat; p->pyaw = yaw16(P.yaw);
    p->eyes = eyes;
    p->tod = M.tod; p->rday = (uint16_t)svc_today(); p->day = M.day; p->season = (int8_t)season_now();
    int n = 0;
    for (int i = 0; i < MAX_MOBS; i++) {
        const mob_t *m = &mobs[i];
        if (!m->type || m->dying) continue;                   /* a photo would bring it back standing */
        pmob_t *q = &p->mob[n++];
        q->type = m->type; q->hat = m->pet ? M.pets[m->pet - 1].hat : m->hat; q->love = m->love; q->hurt = m->hurt;
        q->x = m->x; q->y = m->y; q->z = m->z; q->mx = m->mx; q->mz = m->mz;
    }
}

static void take_photo(void)
{
    photo_t p;
    snap(&p, (uint8_t)(C.eyes ? 1 | C.zoom << 1 : C.map ? MAP_BIT | C.msize << 1 : C.ghost ? FREE_BIT | C.zoom << 1 : 0));
    if (C.map) { p.x = C.mx; p.z = C.mz; }                 /* a map is the piece around its centre */
    C.replaced = is_taken((unsigned)free_place());          /* a photo goes */
    if (!commit_photo(&p)) { C.failed = 2 * TARGET_FPS; C.saved = 0; sfx(SFX_NO); return; }
    C.flash = 3; C.saved = 2 * TARGET_FPS; C.failed = 0;
    thumb_due = true; thumb_serial = hd.next - 1; thumb_gave_up = false;
    sfx(SFX_SHUTTER);
    SES.photos++;
    requests_photo();                                      /* a pet asked for one like it? */
    save_world(cur_slot);
}

/* ---------- the photo wall ---------- */

static bool show(int k)
{
    photo_t p;
    uint32_t serial;
    if (!pload(order[k], &p, &serial)) return false;
    if (shown < 0) { memcpy(live_mobs, mobs, sizeof mobs); live_tod = M.tod; }
    else unapply_old();
    held_light(0, 0, 0, 0);                                    /* the player's torch is not in the photo */
    shown = k;
    cur = p; cur_serial = serial;
    apply_old(serial);
    M.tod = p.tod;
    update_sky();
    lands_asof(true, p.rday, p.day);                       /* its lands as they were that day */
    world_load(p.x, p.z);
    mobs_clear();
    for (int i = 0; i < MAX_MOBS; i++) {
        const pmob_t *q = &p.mob[i];
        mob_t *m = &mobs[i];
        if (!q->type) continue;
        m->type = q->type; m->hat = q->hat; m->love = q->love; m->hurt = q->hurt;
        m->x = q->x; m->y = q->y; m->z = q->z; m->mx = q->mx; m->mz = q->mz;
    }
    tgt_y = -1; crack_stage = 0;
    return true;
}

static void leave(void)                                    /* B, or no photo left */
{
    photos_live();
    confirm_del = false;
    menu_pop();
    if (!in_world) title_back();                           /* the title's PHOTOS: the title's own world again */
}

/* The record gets a flag and its place is free for the next photo; the journal keeps what other photos need. */
static void delete_shown(void)
{
    unsigned at = order[shown];
    uint8_t e = cur.eyes | DELETED;
    int b = PHB(cur_slot);
    if (!svc_blob_write(b, PREC(at) + offsetof(prec_t, eyes), &e, 1) || !svc_blob_sync(b)) { toast("COULD NOT DELETE", "TRY AGAIN"); return; }
    memmove(&order[shown], &order[shown + 1], (size_t)(nlive - shown - 1) * sizeof *order);
    nlive--;
    set_taken(at, false);
    int k = shown;
    if (!nlive) { leave(); return; }
    if (k > nlive - 1) k = nlive - 1;                      /* the next one, or the newest if it was the last */
    if (!show(k)) leave();
}

void photos_live(void)
{
    if (shown < 0) return;
    unapply_old();
    shown = -1;
    M.tod = live_tod;
    update_sky();
    lands_asof(false, 0, 0);
    world_load(P.x, P.z);
    memcpy(mobs, live_mobs, sizeof mobs);
}

void photos_leave(void) { leave(); }                       /* the title's PHOTOS, left without a key */

bool photo_has_thumb(int slot) { return svc_blob_size(THB(slot)) == (size_t)THW * THH * 2; }

void photos_open_newest(void)
{
    if (!NPH) { toast("NO PHOTOS YET", "TAKE ONE WITH THE CAMERA"); return; }
    caption = true; confirm_del = false; grid = false;
    if (!show(NPH - 1)) { toast("CAN'T READ THE PHOTOS", "THE SAVE MAY BE DAMAGED"); return; }   /* the newest first */
    menu_push(SC_PHOTOS, 0);
}

void photos_open(void)                                     /* the album: a grid of its photos */
{
    if (!NPH) { toast("NO PHOTOS YET", "TAKE ONE WITH THE CAMERA"); return; }
    caption = true; confirm_del = false; grid = true; gsel = 0;
    menu_push(SC_PHOTOS, 0);
}


/* ---------- both screens ---------- */

static void circle(int x, int y, int z)                    /* the selfie: around the player */
{
    C.ang -= (float)x * 0.05f;                             /* right: the camera moves to its right, all the way round */
    if (C.ang > PI_F) C.ang -= 2 * PI_F;
    if (C.ang < -PI_F) C.ang += 2 * PI_F;
    C.el += (float)y * 0.03f;                              /* up: higher, looking down */
    if (C.el > EL_HI) C.el = EL_HI;
    if (C.el < EL_LO) C.el = EL_LO;
    C.dist += (float)z * 0.75f;
    if (C.dist < NEAR) C.dist = NEAR;
    if (C.dist > FAR) C.dist = FAR;
    if (x || y || z) camera_fit();
}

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

static void look(const input_t *in, int z)                 /* the eyes: the player does not turn */
{
    aim(in, true, true);
    zoom(z);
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

static void turn_map(const input_t *in, int z)             /* the map: slide over the world, turn and tilt smoothly, size */
{
    float ax = axis(in->rx) * 0.10f + (float)in->mx * LK_MOUSE_SENS + 0.04f * (float)(!!(in->held & BTN_RIGHT) - !!(in->held & BTN_LEFT));
    float ay = axis(in->ry) * 0.075f - (float)in->my * LK_MOUSE_SENS + 0.03f * (float)(!!(in->held & BTN_UP) - !!(in->held & BTN_DOWN));
    C.myaw -= ax;                                          /* right: the piece turns to the left, as the selfie */
    if (C.myaw > PI_F) C.myaw -= 2 * PI_F;
    if (C.myaw < -PI_F) C.myaw += 2 * PI_F;
    C.mel += ay;                                           /* up: higher, looking down */
    if (C.mel > 1.45f) C.mel = 1.45f;
    if (C.mel < 0.2f) C.mel = 0.2f;
    float lx = axis(in->lx), ly = axis(in->ly), fx = fcos(C.myaw), fz = fsin(C.myaw);   /* up on the screen is ahead */
    C.mx += (fx * ly - fz * lx) * FREE_V;
    C.mz += (fz * ly + fx * lx) * FREE_V;
    if (C.mx > P.x + FREE_R) C.mx = P.x + FREE_R;          /* the loaded world is around the player */
    if (C.mx < P.x - FREE_R) C.mx = P.x - FREE_R;
    if (C.mz > P.z + FREE_R) C.mz = P.z + FREE_R;
    if (C.mz < P.z - FREE_R) C.mz = P.z - FREE_R;
    C.msize += z;                                          /* Y (wheel down): bigger */
    if (C.msize < 0) C.msize = 0;
    if (C.msize > MAPS - 1) C.msize = MAPS - 1;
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
    int first = gsel / G_PER * G_PER;                      /* a picture missing on this page: its photo is shown for a frame, the render grabs it */
    for (int p = first; p < first + G_PER && p < NPH; p++) {
        uint32_t id;
        int k = NPH - 1 - p;
        if (!serial_at(k, &id) || !small_ok(id)) continue;
        if (!show(k)) small_bad[id % SMALLS >> 3] |= (uint8_t)(1u << (id % SMALLS & 7));
        return;
    }
    if (shown >= 0) photos_live();                         /* all there: the live world behind the grid again */
}

void photo_update(const input_t *in, int dx, int dy)
{
    if (scr == SC_CAMERA) {
        int x = ((in->held & BTN_RIGHT) || in->lx > 40 || in->rx > 40 || in->mx > 2) - ((in->held & BTN_LEFT) || in->lx < -40 || in->rx < -40 || in->mx < -2);
        int y = ((in->held & BTN_UP) || in->ly > 40 || in->ry > 40 || in->my < -2) - ((in->held & BTN_DOWN) || in->ly < -40 || in->ry < -40 || in->my > 2);
        int z = !!(in->pressed & BTN_Y) - !!(in->pressed & BTN_X);   /* the mouse wheel */
        if (C.flash) C.flash--;
        if (C.saved) C.saved--;
        if (C.failed) C.failed--;
        if (in->pressed & BTN_SELECT) {                    /* the selfie -> the eyes -> the map -> the free view */
            if (C.eyes) { C.eyes = false; C.map = true; C.mx = P.x; C.mz = P.z; }
            else if (C.map) {                              /* it starts in front of the player, looking back */
                C.map = false; C.ghost = true; C.zoom = 0;
                C.fx = P.x + fcos(P.yaw) * 3.0f; C.fz = P.z + fsin(P.yaw) * 3.0f; C.fy = P.y + CHEST + 0.3f;
                C.yaw = P.yaw + PI_F; if (C.yaw > PI_F) C.yaw -= 2 * PI_F;
                C.pitch = -0.1f;
            }
            else if (C.ghost) C.ghost = false;
            else { C.eyes = true; C.yaw = P.yaw; C.pitch = P.pitch; }
            sfx(SFX_CLICK);
        } else if (C.eyes) look(in, z);
        else if (C.ghost) fly(in, z);
        else if (C.map) turn_map(in, z);
        else circle(x, y, z);
        if ((in->pressed & SHOT) || ((in->pressed & BTN_A) && !C.ghost)) take_photo();   /* a click; A flies up in the free view */
        else if ((in->pressed & BTN_START) || ((in->pressed & BTN_B) && !C.ghost)) menu_pop();   /* B flies down there */
        return;
    }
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
            toast_now("FOLLOW THE ARROW TO", "WHERE THE PHOTO WAS");
        }
        return;
    }
    if (in->pressed & BTN_A) caption = !caption;
    if (in->pressed & (BTN_B | BTN_START)) {               /* back to the grid, on this photo */
        grid = true; confirm_del = false;
        gsel = NPH - 1 - shown;
    }
}

rect_t photo_rect(void)
{
    if (scr == SC_CAMERA && C.flash) return (rect_t){VX, VY, LK_VIEW_W, LK_VIEW_H};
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
static struct {
    bool     small, thumb;                 /* grabbing into these this frame */
    bool     ok, tok;                      /* no write failed */
    uint32_t n;                            /* the photo whose small picture it is */
    int      sj, tj;                       /* the next row of each */
    bool     upper;                        /* small: row sj's upper pixels are in pa, pb */
    uint16_t pa[SW], pb[SW];
} gr;

#define GRAB_VH (LK_VIEW_H - (2 * BAR_H - 6) - 12) /* a little off the top and the bar; the middle of it, the picture's shape */

bool photo_grab_begin(void)
{
    gr.small = gr.thumb = false;
    if (cur_slot <= 0 || (scr != SC_CAMERA && scr != SC_PHOTOS) || (scr == SC_CAMERA && C.flash)) return false;
    if (thumb_due && scr == SC_CAMERA && small_ok(thumb_serial)) { gr.small = true; gr.n = thumb_serial; }
    else if (scr == SC_PHOTOS && shown >= 0 && small_ok(cur_serial)) { gr.small = true; gr.n = cur_serial; }   /* a photo seen without its small picture */
    gr.thumb = (thumb_due && scr == SC_CAMERA) ||          /* a photo just taken; or an older world's newest, seen on its wall */
               (scr == SC_PHOTOS && shown == NPH - 1 && !photo_has_thumb(cur_slot) && !thumb_gave_up);
    if (gr.thumb) thumb_due = false;
    gr.ok = gr.tok = true;
    gr.sj = gr.tj = 0;
    gr.upper = false;
    if (gr.small) {                                        /* the entry: zeros up to it, then a 0 head (nothing yet) */
        int b = TGB(cur_slot);
        size_t off = SOFF(gr.n), size = svc_blob_size(b);
        static const uint8_t zero[256];
        while (gr.ok && size < off) {
            size_t k = off - size < sizeof zero ? off - size : sizeof zero;
            gr.ok = svc_blob_write(b, size, zero, k);
            size += k;
        }
        uint32_t m = 0;
        gr.ok = gr.ok && svc_blob_write(b, off, &m, 4);
    }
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
        kit_badge(fb, (rect_t){x, y, tw, th}, t, got ? K_TEXT : K_MUTED, 1);
    }
    const char *h = !in_world ? (pages > 1 ? HINT("A: OPEN  L/R: PAGE  B: BACK", "SPACE: OPEN  Q/R: PAGE  ESC: BACK") :
                                             HINT("A: OPEN   B: BACK", "SPACE: OPEN   ESC: BACK")) :
                    pages > 1 ? HINT("A: OPEN  L/R: PAGE  Y: NEW  B: BACK", "SPACE: OPEN  Q/R: PAGE  C: NEW  ESC") :
                                HINT("A: OPEN   Y: NEW PHOTO   B: BACK", "SPACE: OPEN   C: NEW PHOTO   ESC: BACK");
    kit_text_c(fb, r, r.y + r.h - 20, h, K_MUTED);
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
        if (C.failed) ui_fmt(t, sizeof t, "NOT SAVED: NO SPACE?");
        else if (C.saved) ui_fmt(t, sizeof t, C.replaced ? "SAVED! (OLDEST ONE REMOVED)" : "PHOTO SAVED!  %d/%d", NPH, MAX_PHOTOS);
        else if (C.ghost) ui_fmt(t, sizeof t, HINT("R: PHOTO  START: BACK  SELECT: SELFIE", "CLICK: PHOTO  ENTER: BACK  E: SELFIE"));
        else ui_fmt(t, sizeof t, HINT("R: PHOTO  B: BACK  SELECT: %s", "CLICK: PHOTO  ESC: BACK  E: %s"), C.eyes ? "MAP" : C.map ? "FREE" : "EYES");
        kit_text_c(fb, r, r.y + 6, t, C.failed ? K_BAD : C.saved ? K_TITLE : K_TEXT);
        const char *h = C.ghost ? HINT("STICKS: FLY, LOOK  A/B: UP, DOWN", "WASD, MOUSE  SPACE/SHIFT: UP, DOWN") :
                        C.eyes ? HINT("STICK, MOUSE: LOOK    X/Y: ZOOM", "MOUSE: LOOK    Z/C: ZOOM") :
                        C.map ? HINT("STICKS: MOVE, TURN  X/Y: SIZE", "WASD, MOUSE: MOVE, TURN  Z/C: SIZE") :
                        HINT("ARROWS: MOVE    X/Y: ZOOM", "ARROWS: MOVE    Z/C: ZOOM");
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
    int v[14] = {NPH, shown, caption, C.saved != 0, C.flash != 0, C.replaced, scr == SC_PHOTOS && shown >= 0 ? (int)cur.day : 0, C.eyes, C.failed != 0 || confirm_del, C.map,
                 grid, gsel, (int)small_ver, C.ghost};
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
    svc_blob_erase(JRB(slot));
    svc_blob_erase(THB(slot));
    svc_blob_erase(TGB(slot));
    if (slot == cur_slot) album_reset();
}

bool photos_write(void)                                    /* before the world's save commits */
{
    return cur_slot < 1 || jflush();
}

void photos_read(void)
{
    photos_clear();
    int slot = cur_slot;
    if (slot < 1) return;
    phdr_t h;
    size_t size = svc_blob_size(PHB(slot));
    if (size >= sizeof h && svc_blob_read(PHB(slot), 0, &h, sizeof h) && h.magic == PHOTO_MAGIC && h.cap == MAX_PHOTOS &&
        h.used <= MAX_PHOTOS && size >= PREC(h.used))
        hd = h;
    jhdr_t j;
    size = svc_blob_size(JRB(slot));
    if (size >= sizeof j && svc_blob_read(JRB(slot), 0, &j, sizeof j) && j.magic == JRN_MAGIC && j.cap == JCAP &&
        size >= sizeof j + (j.total < JCAP ? j.total : JCAP) * sizeof(jent_t))
        jh = j;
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
    return sizeof hd + sizeof jh + sizeof tail + sizeof sc + sizeof order + sizeof taken + sizeof cur + sizeof C + sizeof live_mobs + 16;
}
