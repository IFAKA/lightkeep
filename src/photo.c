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
#define EYE_H 1.6f                         /* the player's eyes, above the feet: where the camera starts */
#define TH    0.70f                        /* the normal lens: tan of half the view's width */
#define ZOOMS 5                            /* lenses: TH / 1, 1.5, 2, 2.5, 3 */
#define MAP_DEEP 6                         /* the map's cut goes this far under its lowest ground */
#define HEAD_R   0.7f                      /* the camera is "in the eyes" (the player not drawn) within this of the head */
#define FREE_BIT 0x20                      /* ... a view off the head: the lens in bits 1-3, the player drawn in it */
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
    struct {                               /* a shell photo on screen: the live edits' hash heads, then (while it opens) its bytes */
        uint16_t save[EDIT_BUCKETS_N];
        uint8_t  blob[SHELL_CAP];
    } s;
    uint16_t sink[8 * SCREEN_W];           /* while a shell is recorded: eight rows of the picture (nothing reads them) */
} sc;
#define PK_AT 4096                                        /* (the shell pack's state: past the bytes it writes, in the eight rows nothing reads by then) */
_Static_assert(PK_AT + sizeof(shell_pk_t) <= sizeof sc.sink && PK_AT >= sizeof(shell_hd_t) + SHELL_CAP, "the pack's state fits the scratch");
_Static_assert(sizeof sc.s <= sizeof sc.r, "a shell open fits the scratch");
static bool shell_up;                                      /* the photo on screen is drawn from its shell: its edits are over the table */
static void air_back(void);
static int      lfeel[3];                                  /* the live wet, snow and fog, and mood, while a photo's air is on */
static uint8_t  lmood_cave, lmood_tense;
static uint8_t  lwx_on, lwx_snow;                          /* the live weather, while a photo's is held */
static uint16_t lwx_t;
static int      nrest;

static photo_t cur;                        /* the photo on screen */
static uint32_t cur_serial;                /* its number */
static int     shown = -1;                 /* its place in the wall (0 = oldest), -1 = none */
static uint16_t order[MAX_PHOTOS];         /* the places of the photos, oldest first */
static uint8_t  taken[(MAX_PHOTOS + 7) / 8];   /* places with a photo in them */
static int     nlive;                      /* how many photos: what the wall shows */
static bool    confirm_del;                /* the wall asks whether to delete the photo on screen */
#define NPH nlive

static struct { float yaw, pitch; int flash, saved, failed, zoom; bool replaced;
                float fx, fy, fz; } C;   /* the camera (f...: where it is) */
static bool     caption = true;
static mob_t    live_mobs[MAX_MOBS];
static uint32_t live_tod;
static bool     cl_due;                    /* a shell photo is up and its clouds are not yet made (the frame after the open: one frame's work split in two) */
static uint32_t live_day;                      /* (its day too: the sky, the clouds and the fog are of the day a photo was taken)*/
static bool     live_saved;                /* the live world's mobs and time are in live_mobs / live_tod (a photo's world is up or coming) */
static bool     pending;                   /* the world of the photo on screen is still being made (a job, world_load_begin) */
static bool     returning;                 /* ... the live world is coming back the same way */
static bool     leaving;                   /* the wall closes when the live world is back */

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
/* The medium picture: half the view (160 x 120) of each of the newest MEDS photos, taken once with the photo (never rewritten
 * as a cache), in a blob of its own (MDB), a ring by the photo's number like the small ones. Each 4 x 4 block is 8 bytes (two
 * 565 colours and 2 bits a pixel between them: the colour block of S3TC, 4 bits a pixel), so an entry is a fixed 9,604 B (its
 * number + 1, written last, and 30 rows of 320 B) and 16 of them are 150 KB, 40 sectors, in a blob (limit 276 KB): the first
 * sixteen photos fill it in order, then each new one takes the place of the oldest (no gap to fill, whatever the numbers are). Opening a
 * photo shows it at once (doubled across and down) while the world is made for the exact picture. A photo without one (taken
 * before this, or older than the ring) opens as before, on its small picture. The blob ids are slot 0's photo blobs that nothing
 * uses (there is no album in slot 0): 0, 1 and 12 for the slots 1, 2, 3. */
#define MDB(s)  ((s) == 3 ? 12 : (s) - 1)
#define MW 160
#define MH 120
#define MBW (MW / 4)
#define MBH (MH / 4)
#define MROW (MBW * 8)                     /* a row of blocks: 4 picture rows */
#define MENT (4 + MBH * MROW)
#ifndef MEDS
#define MEDS 16
#endif
#define MOFF(i) ((size_t)(i) * MENT)
#define SHELL_FLAG 0x80000000u             /* in an entry's head: the entry is a photo's shell (shell.c), not a picture; the rest of the head is the same number + 1 */
_Static_assert(LK_VIEW_W == 2 * MW && LK_VIEW_H == 2 * MH && VX == 0, "the medium picture is half the view");
_Static_assert((size_t)MEDS * MENT <= 72u * 3840u, "a blob of the flash store holds the ring");
#define G_COLS 5
#define G_ROWS 3
#define G_PER  (G_COLS * G_ROWS)
#define G_R    ((rect_t){12, 20, 296, 200})
static bool    grid;                       /* the album's grid is on screen (no photo) */
static int     gsel;                       /* the cursor, 0 = the newest photo */
static uint8_t small_bad[(SMALLS + 7) / 8];    /* the grab failed: not again */
static unsigned small_ver;                 /* counts the pictures grabbed (the grid redraws) */
static bool    med_due;                    /* a photo was just taken: its medium picture is grabbed the frame after the small ones (one blob at a time: the flash store holds one sector) */
static uint32_t med_serial;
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

static int ring_find(uint32_t n, bool shell)             /* the place of photo n's medium picture, or its shell (complete: its head is written last), -1 none */
{
    int b = MDB(cur_slot);
    if (cur_slot < 1) return -1;
    size_t size = svc_blob_size(b);
    for (int i = 0; i < MEDS && MOFF(i) + (shell ? 4 + sizeof(shell_hd_t) : MENT) <= size; i++) {
        uint32_t m;
        if (svc_blob_read(b, MOFF(i), &m, 4) && m == (n + 1 | (shell ? SHELL_FLAG : 0))) return i;
    }
    return -1;
}
static int med_find(uint32_t n) { return ring_find(n, false); }

static int med_pick(void)                                  /* where the next one goes: a place with nothing (or cut short), else the next, else the oldest's */
{
    int b = MDB(cur_slot), n = (int)((svc_blob_size(b) + MENT - 1) / MENT), old = 0;
    uint32_t low = 0xffffffffu;
    for (int i = 0; i < n; i++) {
        uint32_t m = 0;
        if (!svc_blob_read(b, MOFF(i), &m, 4) || m == 0) return i;
        m &= ~SHELL_FLAG;
        if (m < low) { low = m; old = i; }
    }
    return n < MEDS ? n : old;
}

/* The four colours of a block: its two ends and the two a third and two thirds between (the encoder and the picture agree). */
static void bc_pal(uint16_t c0, uint16_t c1, uint16_t p[4])
{
    int r0 = c0 >> 11, g0 = c0 >> 5 & 63, b0 = c0 & 31, r1 = c1 >> 11, g1 = c1 >> 5 & 63, b1 = c1 & 31;
    p[0] = c0;
    p[1] = (uint16_t)(((2 * r0 + r1 + 1) / 3) << 11 | ((2 * g0 + g1 + 1) / 3) << 5 | (2 * b0 + b1 + 1) / 3);
    p[2] = (uint16_t)(((r0 + 2 * r1 + 1) / 3) << 11 | ((g0 + 2 * g1 + 1) / 3) << 5 | (b0 + 2 * b1 + 1) / 3);
    p[3] = c1;
}

static int bc_luma(uint16_t c) { return 5 * (c >> 11) + 5 * (c >> 5 & 63) + 2 * (c & 31); }

static int bc_dist(uint16_t a, uint16_t b)            /* squared, in 8-bit steps, weighted for the eye */
{
    int dr = ((a >> 11) - (b >> 11)) * 8, dg = ((a >> 5 & 63) - (b >> 5 & 63)) * 4, db = ((a & 31) - (b & 31)) * 8;
    return 3 * dr * dr + 5 * dg * dg + db * db;
}

static uint32_t bc_assign(const uint16_t px[16], const uint16_t pal[4], int *err)   /* each pixel's nearest of the four: 2 bits each */
{
    uint32_t ix = 0;
    int e = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0, bd = bc_dist(px[i], pal[0]);
        for (int k = 1; k < 4; k++) {
            int d = bc_dist(px[i], pal[k]);
            if (d < bd) { bd = d; best = k; }
        }
        ix |= (uint32_t)best << (2 * i);
        e += bd;
    }
    *err = e;
    return ix;
}

/* 16 pixels (row by row) into 8 bytes: the darkest and the lightest are the first ends, each pixel takes the nearest of the four; then
 * one least-squares step moves the ends to where those picks fit best (kept only if it is nearer: +2.5 dB over the plain ends). */
static void bc_enc(const uint16_t px[16], uint8_t out[8])
{
    int lo = 0, hi = 0;
    for (int i = 1; i < 16; i++) {
        if (bc_luma(px[i]) < bc_luma(px[lo])) lo = i;
        if (bc_luma(px[i]) > bc_luma(px[hi])) hi = i;
    }
    uint16_t c0 = px[hi], c1 = px[lo], pal[4];
    int err;
    bc_pal(c0, c1, pal);
    uint32_t ix = bc_assign(px, pal, &err);
    int A = 0, B = 0, C = 0, ra[3] = {0, 0, 0}, rb[3] = {0, 0, 0};          /* the normal equations of  pixel = a x al/3 + b x (3 - al)/3 */
    for (int i = 0; i < 16; i++) {
        int al = 3 - (int)(ix >> (2 * i) & 3), be = 3 - al, c[3] = {px[i] >> 11, px[i] >> 5 & 63, px[i] & 31};
        A += al * al; B += be * be; C += al * be;
        for (int k = 0; k < 3; k++) { ra[k] += al * c[k]; rb[k] += be * c[k]; }
    }
    int det = A * B - C * C;
    if (det > 0) {
        static const int top[3] = {31, 63, 31};
        int na[3], nb[3];
        for (int k = 0; k < 3; k++) {
            int u = 3 * (ra[k] * B - rb[k] * C), v = 3 * (rb[k] * A - ra[k] * C);
            na[k] = u <= 0 ? 0 : (2 * u + det) / (2 * det);
            nb[k] = v <= 0 ? 0 : (2 * v + det) / (2 * det);
            if (na[k] > top[k]) na[k] = top[k];
            if (nb[k] > top[k]) nb[k] = top[k];
        }
        uint16_t d0 = (uint16_t)(na[0] << 11 | na[1] << 5 | na[2]), d1 = (uint16_t)(nb[0] << 11 | nb[1] << 5 | nb[2]), q[4];
        int e2;
        bc_pal(d0, d1, q);
        uint32_t x2 = bc_assign(px, q, &e2);
        if (e2 < err) { c0 = d0; c1 = d1; ix = x2; }
    }
    out[0] = (uint8_t)c0; out[1] = (uint8_t)(c0 >> 8); out[2] = (uint8_t)c1; out[3] = (uint8_t)(c1 >> 8);
    out[4] = (uint8_t)ix; out[5] = (uint8_t)(ix >> 8); out[6] = (uint8_t)(ix >> 16); out[7] = (uint8_t)(ix >> 24);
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
        if (!pload(order[i], &p, &serial) || k-- > 0) continue;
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
    pending = returning = leaving = live_saved = false;     /* (a world start made its own world) */
    if (shell_up) { shell_up = false; render_hold(false, lwx_on, lwx_snow, lwx_t, 0, 0, 0); air_back(); }
    render_photo(false, false);
    photo_rec_cancel();
    memset(small_bad, 0, sizeof small_bad);
    med_due = false;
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

static unsigned new_at;                                    /* the place the last photo went to */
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
    new_at = (unsigned)at;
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
 * edit it reads. Then the shell is written to a place of the medium ring (a head that has SHELL_FLAG), a piece a frame, the head last. A photo
 * with a shell needs no medium picture, and opens at once with no world to make. Anything in the way (a window being made, a photo on the
 * wall under the camera, a shell over its cap, a camera left before it is written, a failed write) leaves the photo as it was before: the
 * medium picture is grabbed after all, or not (as when the camera is left early) and it opens by making its world. */
#define REC_ROWS 8                                         /* view rows a chunk (a grid row of the coarse picture) */
#ifndef REC_ROOM
#define REC_ROOM 700000                                    /* instructions of a slice a frame (the update's room: 1.9 M is a frame at 250 MHz) */
#endif
#define REC_PACK 6000                                     /* probes of the shell's pack a frame (about 30 instructions each) */
#define REC_BASE 100000                                    /* what the update takes of its own, at a walk */
#define REC_DRY 120000                                     /* a dry cell of 8 x 8 view pixels, as first guessed (learnt on) */
#define REC_WET 450000                                     /* a cell with water */
__attribute__((weak)) uint32_t svc_update_insns(void) { return 0; }   /* (hosts that count the update's instructions have it) */
enum { R_OFF, R_DRAW, R_PACK, R_WRITE };
static struct { uint32_t serial; int16_t at;   /* (a photo's place while it is drawn, then the medium picture's place for the write) */ uint16_t cd, cw, acut, wlen, woff, wx_t; uint8_t row, col, lastn, lastw, st, wx_on, wx_snow, fog, cave, tense, wetn, snown, asalt; bool pred : 1, opened : 1, feed : 1, needmed : 1, leave : 1; uint8_t q : 3; } rec;   /* (q: photos taken while this one was recorded, the newest q, each recorded in turn; leave: the camera is left when the last is stored) */
static bool ring_open(int b, size_t off);
static void place_mobs_of(const photo_t *p);

static bool med_grabbing(void);
static void rec_feed_begin(void);
static void rec_feed_rows(const uint16_t *fb, int y0, int y1);
static void rec_feed_end(bool done);

static void rec_fail(void)                                 /* the shell is not made: the medium picture is grabbed after all (the camera still up) */
{
    rec_feed_end(false);
    if (rec.needmed && scr == SC_CAMERA) med_due = true;
    rec.needmed = false;
    rec.st = R_OFF;
}

#ifdef LK_DEV
bool photo_no_rec;
#define NO_REC photo_no_rec
#else
#define NO_REC false
#endif
static void rec_begin(uint32_t serial, unsigned at)
{
    rec.st = R_OFF;
    if (NO_REC || cur_slot < 1 || shown >= 0 || live_saved || pending || returning || grid || scr != SC_CAMERA) return;
    rec.st = R_DRAW; rec.row = 0; rec.col = 0; rec.pred = 0; rec.lastn = rec.lastw = 0; rec.cd = REC_DRY / 8; rec.cw = REC_WET / 8; rec.serial = serial; rec.at = (int16_t)at;
    int w, sn, t;
    render_hold_get(&w, &sn, &t);
    rec.wx_on = (uint8_t)w; rec.wx_snow = (uint8_t)sn; rec.wx_t = (uint16_t)t;
    { int a, b, c; climate_feel(&a, &b, &c); rec.wetn = (uint8_t)a; rec.snown = (uint8_t)b; rec.fog = (uint8_t)c; }
    rec.cave = mood.cave; rec.tense = mood.tense;
    apple_get(&rec.acut, &rec.asalt);
}

static void rec_write(void);

void photo_rec_cancel(void)                                /* the camera was left, or the album reset */
{
    rec.q = 0; rec.leave = false;
    if (!rec.st) return;
    sh_rd = NULL;
    rec_feed_end(false);
    for (int k = 0; rec.st == R_WRITE && k < 5; k++) rec_write();   /* (what is made is written out now: a head already cleared would lose the medium picture) */
    rec.st = R_OFF;
}

static void rec_draw(void)
{
    photo_t p;
    uint32_t sn;
    if (!pload(rec.at, &p, &sn) || sn != rec.serial) { rec_fail(); return; }
    if (!rec.row && !rec.pred) {                          /* (the first slice) */
        if (!world_quiet()) { rec_fail(); return; }
        shell_rec_begin();
        if (!shell_rec_ok()) { rec_fail(); return; }
        rec_feed_begin();
    }
    eye_t e;
    memset(&e, 0, sizeof e);
    e.th = TH;
    photo_eye(&p, &e);
    int w0, s0, t0;
    render_hold_get(&w0, &s0, &t0);
    uint8_t g0 = gov_lvl;
    gfx_stats_t gfx0 = g_gfx;
    memcpy(live_mobs, mobs, sizeof mobs);                  /* (in the camera the live creatures are kept in live_mobs; the photo's stand for the drawing) */
    mobs_clear();
    place_mobs_of(&p);
    uint32_t tod0 = M.tod;
    M.tod = p.tod;                                         /* (the sky and the sun of the moment it was taken, not of the frames since) */
    update_sky();
    eye_over = &e;
    gov_lvl = 0;
    render_photo(true, false);
    render_hold(true, rec.wx_on, rec.wx_snow, rec.wx_t, p.px, p.py, p.pz);
    shell_rec_hook(true);
    render_rec_frame();
    {   /* A slice of a row of cells a frame, as many cells as the update's room allows: a cell with water costs about 10 dry ones (the water at the finest level),
           and a whole row of water is 15 M instructions, a frame holds 1.5 M. The cost of a cell is learnt from the update's own count (svc_update_insns:
           the last frame's, which had the last slice in it). */
        uint32_t u = svc_update_insns();
        if (rec.lastn + rec.lastw && u) {                             /* (what the last slice took, over what the update takes without it: each kind of cell is learnt from it) */
            uint32_t x = u > REC_BASE ? u - REC_BASE : 0;
            if (rec.lastw) {                               /* (the wet cells take what the dry ones do not) */
                uint32_t dry = rec.cd * 8 * rec.lastn, wet = x > dry ? (x - dry) / rec.lastw / 8 : 0;   /* (costs kept in eights of an instruction: 16 bits) */
                if (wet > 65535) wet = 65535;
                rec.cw = (uint16_t)(wet > rec.cw ? wet : rec.cw - (rec.cw - wet) / 16);
            } else {
                uint32_t dry = x / rec.lastn / 8;
                if (dry > 65535) dry = 65535;
                rec.cd = (uint16_t)(dry > rec.cd ? dry : rec.cd - (rec.cd - dry) / 16);   /* (dearer at once, cheaper slowly: a frame over costs more than a frame under) */
            }
        }
        int budget = rec.leave ? 2 * REC_ROOM : REC_ROOM;   /* (the camera is being left and nothing else is drawn: twice the room) */
        uint16_t *fb = (uint16_t *)((uintptr_t)sc.sink - (uintptr_t)(rec.row + VY) * SCREEN_W * 2 - (uintptr_t)VX * 2);
        int nd, nw;
        int kb = render_rec_slice(fb, VY + rec.row, rec.col, budget, (int)rec.cd * 8, (int)rec.cw * 8, &nd, &nw);
        rec.pred = 1; rec.lastn = (uint16_t)nd; rec.lastw = (uint16_t)nw;
        rec.col = (uint16_t)kb;
        if (kb >= LK_VIEW_W / REC_ROWS) {
            render_rec_band_end(fb, VY + rec.row, VY + rec.row + REC_ROWS);
            rec_feed_rows(fb, VY + rec.row, VY + rec.row + REC_ROWS);
            rec.row += REC_ROWS; rec.col = 0;
        }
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
    rec_feed_end(true);
    shell_pack_begin((uint8_t *)&sc, SHELL_CAP, rec.wx_on, rec.wx_snow, rec.wx_t, (shell_pk_t *)((uint8_t *)&sc + PK_AT));
    rec.st = R_PACK;
}

static void rec_pack(void)                                 /* the shell's bytes, a few thousand probes a frame */
{
    size_t n = shell_pack_step(REC_PACK, (shell_pk_t *)((uint8_t *)&sc + PK_AT));
    if (n == (size_t)-1) return;
#ifdef LK_DEV
    photo_shell_last = (int)n; photo_shell_cells = shell_rec_cells();
#endif
    if (!n || !shell_rec_ok()) { rec_fail(); return; }
    { shell_hd_t *hd = (shell_hd_t *)&sc; hd->fog = rec.fog; hd->cave = rec.cave; hd->tense = rec.tense; hd->wetn = rec.wetn; hd->snown = rec.snown; hd->acut = rec.acut; hd->asalt = rec.asalt; }
    rec.wlen = (uint16_t)n; rec.woff = 0;
    rec.at = med_find(rec.serial);                         /* (the medium picture's place: the shell goes over it) */
    if (rec.at < 0) rec.at = med_pick();
    rec.opened = false;
    rec.st = R_WRITE;
}

static void rec_write(void)                                /* a piece a frame, none across a flash sector's end: one erase a frame */
{
    if (thumb_due || small_ok(rec.serial) || C.flash || med_due || med_grabbing()) return;   /* (the small pictures first: one blob at a time) */
    int b = MDB(cur_slot);
    if (!rec.opened) {                                     /* (its place cleared only now: till then the medium picture there stands) */
        if (!ring_open(b, MOFF(rec.at))) { rec_fail(); return; }
        rec.opened = true;
        return;
    }
    size_t at = MOFF(rec.at) + 4 + rec.woff, end = (at / 3840 + 1) * 3840, n = rec.wlen - rec.woff;
    if (n > end - at) n = end - at;
    if (!svc_blob_write(b, at, (uint8_t *)&sc + rec.woff, n)) { rec_fail(); return; }
    rec.woff = (uint16_t)(rec.woff + n);
    if (rec.woff < rec.wlen) return;
    uint32_t m = (rec.serial + 1) | SHELL_FLAG;
    if (svc_blob_write(b, MOFF(rec.at), &m, 4) && svc_blob_sync(b)) rec.st = R_OFF;
    else rec_fail();
}

static void rec_step(void)
{
    if (scr != SC_CAMERA) { photo_rec_cancel(); return; }
    if (!rec.st && rec.q) {                                /* the next photo taken meanwhile: the newest q are waiting, oldest first */
        uint32_t sn = hd.next - rec.q;
        unsigned at = order[nlive - rec.q];
        rec.q--;
        thumb_serial = med_serial = sn; thumb_due = sn == hd.next - 1; thumb_gave_up = false;
        rec_begin(sn, at);
        rec.needmed = false;                               /* (its camera view is gone: a failed shell opens by making its world, as an old photo does) */
    }
    if (!rec.st) {
        if (rec.leave) { rec.leave = false; menu_pop(); }
        return;
    }
    if (rec.st == R_DRAW) rec_draw(); else if (rec.st == R_PACK) rec_pack(); else rec_write();
}

static void take_photo(void)
{
    photo_t p;
    bool busy = rec.st != R_OFF;                           /* (a click while the last photo's shell is being made: never lost, it waits its turn) */
    if (busy && rec.q == 7) { sfx(SFX_NO); return; }       /* (seven wait already) */
    rec.leave = false;
    snap(&p, (uint8_t)(at_head() ? 1 | C.zoom << 1 : FREE_BIT | C.zoom << 1));
    C.replaced = is_taken((unsigned)free_place());          /* a photo goes */
    if (!commit_photo(&p)) { C.failed = 2 * TARGET_FPS; C.saved = 0; sfx(SFX_NO); return; }
    C.flash = 3; C.saved = 2 * TARGET_FPS; C.failed = 0;
    if (busy) { render_gov_back(); rec.q++; sfx(SFX_SHUTTER); SES.photos++; save_now(false); return; }
    render_gov_back();   /* (the view is drawn whole again once the flash is over: not at a finer level the governor has only just stepped to) */
    thumb_due = true; thumb_serial = hd.next - 1; thumb_gave_up = false;
    med_due = true; med_serial = hd.next - 1;
    rec_begin(med_serial, new_at);   /* (the shell, if it can be made, is drawn by the next frames: the small, title and medium pictures come from its bands, and it goes over the medium picture's place) */
    rec.needmed = rec.st == R_DRAW;
    if (rec.needmed) med_due = false;   /* (grabbed after all only if the shell fails) */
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

static void place_mobs(void) { place_mobs_of(&cur); }

/* The world being made is in: its creatures stand. True on the call that found it done. */
static bool settle(void)
{
    if (cl_due) { cl_due = false; float x0 = P.x, z0 = P.z; P.x = cur.px; P.z = cur.pz; clouds_settle(); P.x = x0; P.z = z0; }
    if (world_loading() || !(pending || returning)) return false;
    if (pending) place_mobs();
    else { memcpy(mobs, live_mobs, sizeof mobs); live_saved = false; }
    pending = returning = false;
    return true;
}

static void air_back(void) { cl_due = false; climate_feel_set(lfeel[0], lfeel[1], lfeel[2]); mood.cave = lmood_cave; mood.tense = lmood_tense; apple_hold(false, 0, 0); }

static void undo_shown(void)                               /* the photo on screen goes: its edits (or the table's) back */
{
    if (shell_up) {
        shell_close(sc.s.save);
        shell_up = false;
        render_hold(false, lwx_on, lwx_snow, lwx_t, 0, 0, 0);
        air_back();
        render_photo(false, false);
    } else {
        unapply_old();
        render_photo(false, false);
    }
}

/* Photo p's shell, if it has one that opens: the window holds only it (no world is made), the weather is held as it was. */
#ifdef LK_DEV
bool photo_noshell;
int photo_shell_last, photo_shell_cells;
int photo_shells(void)
{
    int k = 0;
    for (int i = 0; i < MEDS && cur_slot > 0; i++) {
        uint32_t m = 0;
        if (MOFF(i) + 4 <= svc_blob_size(MDB(cur_slot)) && svc_blob_read(MDB(cur_slot), MOFF(i), &m, 4) && (m & SHELL_FLAG)) k++;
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

static bool open_shell(const photo_t *p, uint32_t serial)
{
#ifdef LK_DEV
    if (photo_noshell) return false;
#endif
    int at = ring_find(serial, true);
    if (at < 0) return false;
    shell_hd_t h;
    int b = MDB(cur_slot);
    if (!svc_blob_read(b, MOFF(at) + 4, &h, sizeof h) || sizeof h + h.nbytes > SHELL_CAP) return false;
    size_t n = sizeof h + h.nbytes;
    if (!svc_blob_read(b, MOFF(at) + 4, sc.s.blob, n)) return false;
    world_load_cancel();
    int w, sn, t;
    render_hold_get(&w, &sn, &t);
    if (!shell_open(sc.s.blob, n, sc.s.save, &h)) return false;   /* (the window is then air: the caller makes the world) */
    lwx_on = (uint8_t)w; lwx_snow = (uint8_t)sn; lwx_t = (uint16_t)t;
    climate_feel(&lfeel[0], &lfeel[1], &lfeel[2]); lmood_cave = mood.cave; lmood_tense = mood.tense;
    climate_feel_set(h.wetn, h.snown, h.fog); mood.cave = h.cave; mood.tense = h.tense;   /* (the air it was taken in) */
    apple_hold(true, h.acut, h.asalt);                     /* (and its crop of apples) */
    shell_up = true;
    render_photo(true, true);
    render_hold(true, h.wx_on, h.wx_snow, h.wx_t, p->px, p->py, p->pz);
    return true;
}

static bool show(int k)
{
    photo_t p;
    uint32_t serial;
    if (!pload(order[k], &p, &serial)) return false;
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
    if (open_shell(&p, serial)) {                          /* at once: nothing to make */
        cl_due = true;                                     /* (its clouds are worked out the next frame: the sky of where and when it was taken, not of where and when you stand) */
        place_mobs_of(&p);
        pending = returning = false;
        return true;
    }
    render_photo(false, false);
    apply_old(serial);
    world_load_begin(p.x, p.z);                            /* made over the next frames; the view shows its small picture meanwhile */
    pending = true; returning = false;
    return true;
}

static void live_begin(void)                               /* the live world starts coming back (shown: a photo's is up) */
{
    undo_shown();
    shown = -1;
    M.tod = live_tod; M.day = live_day;
    update_sky();
    lands_asof(false, 0, 0);
    world_load_begin(P.x, P.z);
    pending = false; returning = true;
}

static void leave(void)                                    /* B, or no photo left */
{
    confirm_del = false;
    if (!in_world) {                                       /* the title's world is made again by title_back: only the state goes back */
        if (shown >= 0) { undo_shown(); shown = -1; M.tod = live_tod; M.day = live_day; update_sky(); lands_asof(false, 0, 0); }
        if (live_saved) { memcpy(mobs, live_mobs, sizeof mobs); live_saved = false; }
        pending = returning = leaving = false;
        menu_pop();
        title_back();
        return;
    }
    if (shown >= 0) live_begin();
    if (!returning) { leaving = false; menu_pop(); return; }   /* the live world was never left, or is in */
    leaving = true;                                        /* the wall stays up, keys live, till the world is back (photo_update) */
}

/* The record gets a flag and its place is free for the next photo; the journal keeps what other photos need. */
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
    if (!returning && !pending) return;
    world_load_finish();
    settle();
}

void photos_settle(void) { world_load_finish(); settle(); }   /* a photo's world, now (tests) */

bool photos_loading(void)                                  /* a world is being made; true also on the frame it came in (the picture of it is not drawn yet) */
{
    if (!(pending || returning)) return false;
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
    if (pending) return;                                   /* a photo's world is coming for a picture: keys stay live, it is not restarted */
    if (shown >= 0 && small_ok(cur_serial)) return;        /* it is in: this frame's render grabs its picture */
    int first = gsel / G_PER * G_PER;                      /* a picture missing on this page: its photo is made in the background, the render grabs it */
    for (int p = first; p < first + G_PER && p < NPH; p++) {
        uint32_t id;
        int k = NPH - 1 - p;
        if (!serial_at(k, &id) || !small_ok(id)) continue;
        if (!show(k)) small_bad[id % SMALLS >> 3] |= (uint8_t)(1u << (id % SMALLS & 7));
        return;
    }
    if (shown >= 0) live_begin();                          /* all there: the live world behind the grid again (made in the background too) */
}

void photo_update(const input_t *in, int dx, int dy)
{
    if (scr == SC_CAMERA) {
        rec_step();
        int z = !!(in->pressed & BTN_Y) - !!(in->pressed & BTN_X);   /* the mouse wheel */
        if (C.flash) C.flash--;
        if (C.saved) C.saved--;
        if (C.failed) C.failed--;
        fly(in, z);
        if (in->pressed & SHOT) take_photo();              /* a click; A flies up */
        else if (in->pressed & BTN_START) { if (rec.st || rec.q) rec.leave = true; else menu_pop(); }   /* (a shell still being made is finished first) */   /* B flies down */
        return;
    }
    settle();
    if (leaving) { if (!returning) { leaving = false; menu_pop(); } return; }   /* waiting for the live world: the picture stays */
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
typedef struct {
    bool     small : 1, thumb : 1, med : 1;    /* grabbing into these this frame */
    bool     ok : 1, tok : 1, mok : 1;         /* no write failed */
    uint32_t n;                            /* the photo whose small picture it is (the medium's: med_serial, in place mat) */
    int16_t  mat;
    int16_t  sj, tj, mj;                   /* the next row of each (the medium's: of blocks) */
    bool     upper : 1;                     /* small: row sj's upper pixels are in pa, pb */
    uint16_t pa[SW], pb[SW];
} grab_t;
static grab_t gr;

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

static bool med_grabbing(void) { return gr.med; }

bool photo_grab_begin(void)
{
    if (rec.feed && scr == SC_CAMERA) return false;        /* (the recorder's bands are filling the small pictures: gr is theirs) */
    gr.small = gr.thumb = gr.med = false;
    if (scr != SC_CAMERA) { med_due = false; photo_rec_cancel(); }   /* (a camera left: the view is no longer the photo's) */
    if (world_loading()) return false;                     /* no picture yet: the view is the placeholder */
    if (cur_slot <= 0 || (scr != SC_CAMERA && scr != SC_PHOTOS) || (scr == SC_CAMERA && C.flash)) return false;
    if (thumb_due && scr == SC_CAMERA && small_ok(thumb_serial)) { gr.small = true; gr.n = thumb_serial; }
    else if (scr == SC_PHOTOS && shown >= 0 && small_ok(cur_serial)) { gr.small = true; gr.n = cur_serial; }   /* a photo seen without its small picture */
    gr.thumb = (thumb_due && scr == SC_CAMERA) ||          /* a photo just taken; or an older world's newest, seen on its wall */
               (scr == SC_PHOTOS && shown == NPH - 1 && !photo_has_thumb(cur_slot) && !thumb_gave_up);
    if (gr.thumb) thumb_due = false;
    if (med_due && scr == SC_CAMERA && !gr.small && !gr.thumb) {   /* the frame after the small ones */
        med_due = false;
        gr.med = cur_slot > 0 && med_find(med_serial) < 0;
        if (gr.med) gr.mat = med_pick();
    }
    gr.ok = gr.tok = gr.mok = true;
    gr.sj = gr.tj = gr.mj = 0;
    gr.upper = false;
    if (gr.small) gr.ok = ring_open(TGB(cur_slot), SOFF(gr.n));
    if (gr.med) gr.mok = ring_open(MDB(cur_slot), MOFF(gr.mat));
    return gr.small || gr.thumb || gr.med;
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
    if (gr.med) {                                          /* 8 view rows (2 x 2 pixels averaged, 4 picture rows) a row of blocks */
        while (gr.mj < MBH && gr.mok) {
            int ys = VY + gr.mj * 8;
            if (ys + 8 > y1) break;                        /* in the next strip */
            if (ys < y0) { gr.mok = false; break; }        /* (a strip that does not start on 8 rows: its rows are gone) */
            uint8_t row[MROW];
            for (int b = 0; b < MBW; b++) {
                uint16_t px[16];
                for (int r = 0; r < 4; r++)
                    for (int i = 0; i < 4; i++) {
                        const uint16_t *q = fb + (ys + 2 * r) * SCREEN_W + VX + (b * 4 + i) * 2;
                        px[r * 4 + i] = avg4(q[0], q[1], q[SCREEN_W], q[SCREEN_W + 1]);
                    }
                bc_enc(px, row + b * 8);
            }
            gr.mok = svc_blob_write(MDB(cur_slot), MOFF(gr.mat) + 4 + (size_t)gr.mj * MROW, row, MROW);
            gr.mj++;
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
    if (gr.med) {
        uint32_t m = med_serial + 1;
        if (gr.mok && gr.mj == MBH && svc_blob_write(MDB(cur_slot), MOFF(gr.mat), &m, 4)) svc_blob_sync(MDB(cur_slot));
    }
    if (gr.thumb && (!gr.tok || gr.tj < THH || !svc_blob_sync(THB(cur_slot)))) {
        svc_blob_erase(THB(cur_slot));
        thumb_gave_up = true;
    }
    gr.small = gr.thumb = gr.med = false;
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
    gr.med = med_find(med_serial) < 0;
    if (gr.med) gr.mat = med_pick();
    gr.ok = gr.tok = gr.mok = true;
    if (gr.small) gr.ok = ring_open(TGB(cur_slot), SOFF(gr.n));
    if (gr.med) gr.mok = ring_open(MDB(cur_slot), MOFF(gr.mat));
    rec.feed = gr.small || gr.thumb || gr.med;
}

static void rec_feed_rows(const uint16_t *fb, int y0, int y1)
{
    if (rec.feed) photo_grab_rows(fb, y0, y1);
}

static void rec_feed_end(bool done)                        /* not done: what is half made is dropped, and the wall regrabs it when the photo is seen */
{
    if (!rec.feed) return;
    rec.feed = false;
    if (done) { photo_grab_end(); rec.needmed = false; }
    else if (gr.thumb) svc_blob_erase(THB(cur_slot));
    gr.small = gr.thumb = gr.med = false;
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

/* While a photo's world is being made the view is its small picture, stretched, or a dark panel with its number; no world is drawn
 * (the cells are the last window's). The picture is what the wall's grab took of the finished view, so the switch is the same
 * view sharpening. */
/* Picture row m of the medium picture across a view row, each pixel twice, the pixels between them the mean of their two sides. */
static bool med_line(int at, int m, uint16_t *d)
{
    uint8_t blk[MROW];
    if (!svc_blob_read(MDB(cur_slot), MOFF(at) + 4 + (size_t)(m >> 2) * MROW, blk, MROW)) return false;
    int sh = (m & 3) * 8;
    for (int b = 0; b < MBW; b++) {
        const uint8_t *q = blk + b * 8;
        uint16_t pal[4];
        bc_pal((uint16_t)(q[0] | q[1] << 8), (uint16_t)(q[2] | q[3] << 8), pal);
        uint32_t ix = (q[4] | q[5] << 8 | (uint32_t)q[6] << 16 | (uint32_t)q[7] << 24) >> sh;
        for (int i = 0; i < 4; i++) d[(b * 4 + i) * 2] = pal[ix >> (2 * i) & 3];
    }
    for (int x = 1; x < LK_VIEW_W - 1; x += 2) d[x] = (uint16_t)(((d[x - 1] & 0xF7DE) >> 1) + ((d[x + 1] & 0xF7DE) >> 1));
    d[LK_VIEW_W - 1] = d[LK_VIEW_W - 2];
    return true;
}

static void small_row(int j, uint16_t *out)
{
    if (!svc_blob_read(TGB(cur_slot), SOFF(cur_serial) + 4 + (size_t)j * SW * 2, out, SW * 2)) memset(out, 0, SW * 2);
}

bool photo_pending_view(uint16_t *fb, int y0, int y1)
{
    if (!world_loading()) return false;
    /* The live world coming back (the wall still up after its photo): the last photo's medium picture stays behind the
       wall, with no text, so the view is never a blank panel. A live frame would need 153 KB of RAM: not kept. */
    bool back = returning && !pending && shown < 0;        /* (the album's grid may be up over it: its margins show it) */
    int at = (pending && !grid && shown >= 0) || back ? med_find(cur_serial) : -1;
    bool med = at >= 0;
    if (!med) kit_blank(fb, VX, y0, LK_VIEW_W, y1 - y0);
    if (back) {
        if (med) for (int y = y0; y < y1; y++) {
            uint16_t *d = fb + y * SCREEN_W + VX;
            if ((y - VY) & 1 && y > y0) memcpy(d, d - SCREEN_W, LK_VIEW_W * 2);
            else if (!med_line(at, (y - VY) >> 1, d)) memset(d, 0, LK_VIEW_W * 2);
        }
        return true;
    }
    if (!pending || grid || shown < 0) return true;        /* (the grid fills the screen; the live world coming back has no picture) */
    int vw = GRAB_VH * SW / SH;
    rect_t r = {(int16_t)(VX + (LK_VIEW_W - vw) / 2), VY + 6, (int16_t)vw, GRAB_VH};
    int pct = world_loading_done();
    if (med) {                                             /* the medium picture over the whole view, as the exact one will fill it */
        for (int y = y0; y < y1; y++) {
            uint16_t *d = fb + y * SCREEN_W + VX;
            if ((y - VY) & 1 && y > y0) memcpy(d, d - SCREEN_W, LK_VIEW_W * 2);
            else if (!med_line(at, (y - VY) >> 1, d)) memset(d, 0, LK_VIEW_W * 2);
        }
        char s[24];
        rect_t m = {VX, VY, LK_VIEW_W, (int16_t)(LK_VIEW_H - (2 * BAR_H - 6))};   /* (above the caption bar) */
        ui_fmt(s, sizeof s, "SHARPENING %d%%", pct);
        kit_progress(fb, (rect_t){m.x, (int16_t)(m.y + m.h - 5), m.w, 5}, pct);
        kit_badge(fb, (rect_t){m.x, m.y, m.w, (int16_t)(m.h - 5)}, s, K_TITLE, 1);
        return true;
    }
    if (small_has(cur_serial)) {
        kit_picture(fb, r, SW, SH, small_row);
        char s[24];
        ui_fmt(s, sizeof s, "SHARPENING %d%%", pct);
        kit_progress(fb, (rect_t){r.x, (int16_t)(r.y + r.h - 5), r.w, 5}, pct);
        kit_badge(fb, (rect_t){r.x, r.y, r.w, (int16_t)(r.h - 5)}, s, K_TITLE, 1);   /* how far, in words: the blurry picture is the stand-in */
        return true;
    }
    char t[24];
    ui_fmt(t, sizeof t, "PHOTO %d", shown + 1);
    kit_text_c(fb, r, r.y + r.h / 2 - 8, t, K_TITLE);
    kit_progress(fb, (rect_t){(int16_t)(r.x + r.w / 4), (int16_t)(r.y + r.h / 2 + 12), (int16_t)(r.w / 2), 8}, pct);
    ui_fmt(t, sizeof t, "OPENING %d%%", pct);
    kit_text_c(fb, r, r.y + r.h / 2 + 26, t, K_MUTED);
    return true;
}

uint32_t photo_pending_sig(void) { return world_loading() ? (pending ? cur_serial + 1 : 0xffffffu) * 2654435761u + (uint32_t)grid + (uint32_t)world_loading_done() * 40503u : 0; }

void photo_render(uint16_t *fb)
{
    rect_t r = photo_rect();
    if (scr == SC_CAMERA && C.flash) { kit_flash(fb, r); return; }
    if (!r.w) return;
    if (scr == SC_PHOTOS && grid) { draw_grid(fb); return; }
    kit_bar(fb, r);
    char t[40];
    if (scr == SC_CAMERA) {
        if (rec.leave) ui_fmt(t, sizeof t, "FINISHING THE PHOTO %d%%", rec.st == R_DRAW ? rec.row * 90 / LK_VIEW_H : 95);
        else if (C.failed) ui_fmt(t, sizeof t, "NOT SAVED: NO SPACE?");
        else if (C.saved) ui_fmt(t, sizeof t, C.replaced ? "SAVED! (OLDEST ONE REMOVED)" : "PHOTO SAVED!  %d/%d", NPH, MAX_PHOTOS);
        else ui_fmt(t, sizeof t, HINT("R: PHOTO  START: BACK", "CLICK: PHOTO  ENTER: BACK"));
        kit_text_c(fb, r, r.y + 6, t, C.failed ? K_BAD : C.saved || rec.leave ? K_TITLE : K_TEXT);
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
    int v[13] = {NPH, shown, caption, C.saved != 0, C.flash != 0, C.replaced, scr == SC_PHOTOS && shown >= 0 ? (int)cur.day : 0, at_head(), C.failed != 0 || confirm_del,
                 grid, gsel, (int)small_ver, pending | returning << 1 | leaving << 2 | (rec.leave ? 1 + rec.row / 8 + rec.st * 64 : 0) << 3};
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
    if (slot > 0) svc_blob_erase(MDB(slot));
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
    return sizeof hd + sizeof jh + sizeof tail + sizeof sc + sizeof order + sizeof taken + sizeof cur + sizeof C + sizeof live_mobs + sizeof live_tod + sizeof live_day + sizeof lfeel + sizeof cl_due + 2 + 8 + 16 + 16 + sizeof rec + 8 + shell_ram();
}
