/*
 * title.c - the moving picture behind the title menus.
 *
 * The title shows the world played last, not a stock one: what the player
 * made and kept is the most "theirs" there is (as in Zelda: A Link Between
 * Worlds or Rune Factory 5, whose title screens show the latest save). It is
 * filmed as a few shots, each a slow turn round one subject:
 *
 *   their newest photos   the player chose those views: the strongest hint
 *   their home            the blocks round the home bed, else the thickest
 *                         cluster of blocks they placed (a house)
 *   them and their pets   standing where they left, the pets around them
 *   a wide view           a world with no save: the stock title world
 *
 * A shot lasts SHOT_S seconds, turns slower than you would think (about 3
 * degrees a second, a photo only a few degrees either side of where it was
 * taken) and comes a little nearer as it goes; shots change through black,
 * when the RAM window moves to the next subject unseen. The subject sits low,
 * under the menu panel, the sky behind the title. Each shot's path is checked
 * before it starts (a few points of it must be in the open with a clear line
 * to the subject): else it starts from another side, higher or nearer.
 *
 * The time of day is the save's own (a photo's: its own), but a night save is
 * filmed at sunset. Nothing moves while the title is up: no clock, no mobs.
 * SETTINGS > TITLE VIEW: STILL holds one picture (and saves the battery).
 */
#include "lightkeep.h"

#define SHOT_S   16                        /* seconds per shot */
#define SHOT_LEN (SHOT_S * TARGET_FPS)
#ifdef LK_TITLE_BANDS
/* On a slow board (pico-play, the Pico: LK_TITLE_BANDS) the turn is drawn a band of rows a frame, so no frame is
 * over budget (a whole view is ~30 M insns, 0.44 s on the Pico model) and a menu key is answered at once. A fade
 * would need the whole view redrawn at each step: a shot change is a wipe, the new shot's bands drawn over the old. */
#define BAND_H   8                         /* rows a frame (a band is ~1 M insns, 30 ms on the Pico model) */
#define BANDS    (LK_VIEW_H / BAND_H)      /* so the whole picture is renewed in a second */
#else
#define FADE_IN  (TARGET_FPS * 2 / 3)      /* frames up from black */
#define FADE_OUT (TARGET_FPS / 2)          /* frames down to black at the end */
#endif
#define SPIN     0.05f                     /* radians a second round the subject */
#define NUDGE    0.24f                     /* a photo turns this much in all (radians) */
#define PUSH     0.06f                     /* the camera ends this much nearer */
#define LOW      0.62f                     /* the subject this far down the lower half of the view: under the panel */
#define CHEST    0.95f                     /* the player's shot looks at this point above the feet (as photo.c) */
#define NSHOT    5                         /* the newest photo, the build, the player, two more photos */

enum { SH_PHOTO, SH_HOME, SH_ME, SH_VISTA };

typedef struct {
    uint8_t  kind, hat;
    bool     me;                           /* the player is in the picture */
    float    tx, ty, tz, slack;            /* what it circles; how short of it a view of it may stop */
    float    ang, el, d, arc;              /* where the camera starts round it, how far it turns (signed) */
    float    mx, my, mz, myaw, th;
    uint32_t tod;
} shot_t;

static shot_t sh[NSHOT];
static int    nsh, at = -1, t, round_n;
#ifdef LK_TITLE_BANDS
static int    band;                        /* the band of view rows drawn this frame */
#endif

static float fsqrt(float v)
{
    if (v <= 0) return 0;
    float r = v > 1 ? v : 1;
    for (int i = 0; i < 12; i++) r = 0.5f * (r + v / r);
    return r;
}

static float fatan2(float y, float x)
{
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax + ay < 1e-6f) return 0;
    float a = ax > ay ? ay / ax : ax / ay, s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = PI_F / 2 - r;
    if (x < 0) r = PI_F - r;
    return y < 0 ? -r : r;
}

static float wrap(float a)
{
    while (a > PI_F) a -= 2 * PI_F;
    while (a < -PI_F) a += 2 * PI_F;
    return a;
}

static shot_t *add(int kind, float x, float y, float z, uint32_t tod)
{
    if (nsh >= NSHOT) return 0;
    shot_t *s = &sh[nsh++];
    memset(s, 0, sizeof *s);
    s->kind = (uint8_t)kind; s->tx = x; s->ty = y; s->tz = z; s->tod = tod;
    s->th = 0.70f; s->slack = 0.5f;
    return s;
}

static void add_me(uint32_t tod)
{
    shot_t *s = add(SH_ME, P.x, P.y + 0.8f, P.z, tod);
    if (!s) return;
    s->d = 6; s->el = 0.2f; s->ang = wrap(P.yaw);          /* in front, looking back, as the photo camera's free view starts */
    s->me = true; s->mx = P.x; s->my = P.y; s->mz = P.z; s->myaw = wrap(P.yaw); s->hat = S.hat;
}

static void add_photo(const eye_t *e, uint32_t tod)
{
    float cp = fcos(e->pitch), fx = fcos(e->yaw) * cp, fy = fsin(e->pitch), fz = fsin(e->yaw) * cp;
    float x, y, z;
    if (e->me) { x = e->mx; y = e->my + CHEST; z = e->mz; }   /* the player in the shot */
    else {                                                     /* from the eyes: what it looked at */
        float h = ray_free(e->x, e->y, e->z, fx, fy, fz, 12.0f);
        if (h >= 12.0f) h = 8.0f;
        if (h < 3.0f) h = 3.0f;
        x = e->x + fx * h; y = e->y + fy * h; z = e->z + fz * h;
    }
    shot_t *s = add(SH_PHOTO, x, y, z, tod);
    if (!s) return;
    float dx = e->x - x, dy = e->y - y, dz = e->z - z, hz = fsqrt(dx * dx + dz * dz);
    s->d = fsqrt(dx * dx + dy * dy + dz * dz);
    if (s->d < 1.0f) s->d = 1.0f;
    s->ang = fatan2(dz, dx); s->el = fatan2(dy, hz);
    s->slack = e->me ? 0.5f : 1.0f;
    s->th = e->th; s->me = e->me; s->hat = e->hat;
    s->mx = e->mx; s->my = e->my; s->mz = e->mz; s->myaw = e->myaw;
}

static bool built(int b)                   /* an edit that placed something (not dug, not water, not grown leaves) */
{
    int id = edit_block(b);
    return id != AIR && id != WATER && id != LEAVES && id != GRAVE && id != BEDROCK;
}

/* Home: the blocks placed round the home bed, if there is one. Else the thickest cluster of placed
 * blocks: some of them are tried as centres, the one with the most others within 6 blocks wins; a
 * shot of it needs 16 at least. */
static void add_home(uint32_t tod)
{
    int cx, cy, cz;
    if (!guide_home(&cx, &cy, &cz)) {
        int nb = 0;
        for (int i = 0; i < nedits; i++) if (built(edits[i].b)) nb++;
        if (nb < 16) return;
        int step = nb / 128 + 1, best = -1, most = 0;
        for (int i = 0, k = 0; i < nedits; i++) {
            if (!built(edits[i].b) || k++ % step) continue;
            int n = 0;
            for (int j = 0; j < nedits; j++) {
                int dx = edit_x(&edits[j]) - edit_x(&edits[i]), dz = edit_z(&edits[j]) - edit_z(&edits[i]), dy = edits[j].y - edits[i].y;
                if (dx >= -6 && dx <= 6 && dz >= -6 && dz <= 6 && dy >= -8 && dy <= 8 && built(edits[j].b)) n++;
            }
            if (n > most) { most = n; best = i; }
        }
        if (most < 16) return;
        cx = edit_x(&edits[best]); cy = edits[best].y; cz = edit_z(&edits[best]);
    }
    float sx = (float)cx + 0.5f, sz = (float)cz + 0.5f;    /* (the bed alone, if nothing was built round it) */
    int n = 1, x0 = cx, x1 = cx, z0 = cz, z1 = cz, y0 = cy;
    for (int j = 0; j < nedits; j++) {
        const edit_t *e = &edits[j];
        int dx = edit_x(e) - cx, dz = edit_z(e) - cz, dy = e->y - cy;
        if (dx < -6 || dx > 6 || dz < -6 || dz > 6 || dy < -8 || dy > 8 || !built(e->b)) continue;
        sx += (float)edit_x(e) + 0.5f; sz += (float)edit_z(e) + 0.5f; n++;
        if (e->y < y0) y0 = e->y;
        if (edit_x(e) < x0) x0 = edit_x(e);
        if (edit_x(e) > x1) x1 = edit_x(e);
        if (edit_z(e) < z0) z0 = edit_z(e);
        if (edit_z(e) > z1) z1 = edit_z(e);
    }
    float r = (float)((x1 - x0 > z1 - z0 ? x1 - x0 : z1 - z0) + 1) * 0.5f;
    shot_t *s = add(SH_HOME, sx / (float)n, (float)y0 + 1.2f, sz / (float)n, tod);   /* at the door: the roof goes up behind the panel */
    if (!s) return;
    s->d = 6.0f + r * 1.5f;
    if (s->d > 12.0f) s->d = 12.0f;        /* nearer than the fog */
    s->el = 0.25f;
    float px = P.x - s->tx, pz = P.z - s->tz;                 /* from where the player left it: likely its front */
    s->ang = px * px + pz * pz > 4.0f ? fatan2(pz, px) : 0.0f;
}

/* ---------- each shot's path ---------- */

static bool clear_at(const shot_t *s, float a, float el, float d)
{
    float ce = fcos(el), ux = fcos(a) * ce, uy = fsin(el), uz = fsin(a) * ce;
    float x = s->tx + ux * d, y = s->ty + uy * d, z = s->tz + uz * d;
    if (y < 1.0f || y > (float)WH - 2.0f || get(ffloor(x), ffloor(y), ffloor(z)) != AIR) return false;
    float h = ray_free(x, y, z, -ux, -uy, -uz, d);
    if (h >= d - s->slack) return true;
    if (s->kind != SH_HOME) return false;
    h += 0.05f;                                                /* a build: the first thing seen must be of it */
    const edit_t *e = edit_find(ffloor(x - ux * h), ffloor(y - uy * h), ffloor(z - uz * h));
    return e && built(e->b);
}

/* 49 points along the shot (a slope or a flower between 5 got the camera into them; a hill holed by
   caves between 17) */
static bool path_clear(const shot_t *s, float a, float arc, float el, float d)
{
    for (int i = 0; i <= 48; i++)
        if (!clear_at(s, a + arc * (float)i / 48, el, d * (1.0f - PUSH * (float)i / 48))) return false;
    return true;
}

/* Where the camera goes: the subject's own side first, else turned, higher or nearer. A photo keeps its
 * pose at the middle of the shot and, if even that is blocked now, stands still on it. */
static void plan(shot_t *s, int n)
{
    static const float turn[8] = {0, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f, 3.142f};
    static const float up[3] = {0, 0.25f, 0.5f}, near[3] = {1.0f, 0.75f, 0.55f};
    bool photo = s->kind == SH_PHOTO;
    float arc = photo ? NUDGE : SPIN * SHOT_S, a0 = s->ang;
    if (photo) {
        for (int k = 0; k < 2; k++) {
            float sg = (k + n) & 1 ? -1.0f : 1.0f;
            if (path_clear(s, a0 - sg * arc / 2, sg * arc, s->el, s->d)) { s->ang = a0 - sg * arc / 2; s->arc = sg * arc; return; }
        }
        s->ang = a0; s->arc = 0;
        return;
    }
    for (int di = 0; di < 3; di++)
        for (int ei = 0; ei < 3; ei++)
            for (int half = 0; half < 2; half++)           /* a shorter turn before a higher one */
                for (int ti = 0; ti < 8; ti++)
                    for (int k = 0; k < 2; k++) {
                        float a = a0 + turn[(ti + n) % 8], sg = (k + n) & 1 ? -1.0f : 1.0f, w = half ? arc / 2 : arc;
                        float el = s->el + up[ei], d = s->d * near[di];
                        if (path_clear(s, a, sg * w, el, d)) { s->ang = a; s->arc = sg * w; s->el = el; s->d = d; return; }
                    }
    s->el = 0.9f; s->arc = arc;            /* boxed in: from high above */
}

static void go(int i)
{
    at = i; t = 0;
    shot_t *s = &sh[i];
    float dx = s->tx - (float)(ox + WIN / 2), dz = s->tz - (float)(oz + WIN / 2), d2 = dx * dx + dz * dz;
    if (d2 > (float)(WIN * WIN)) world_load(s->tx, s->tz);    /* the RAM window round the subject */
    else if (d2 > 16.0f) world_stream(s->tx, s->tz);
    mobs_clear();
    pets_show();
    M.tod = s->tod;
    update_sky();
    plan(s, round_n++);
}

/* ---------- the title ---------- */

void title_begin(bool saved)
{
    nsh = 0; at = -1; t = 0; round_n = 0;
    uint32_t tod = M.tod;
    update_sky();
    if (saved && mood.night) tod = (uint32_t)(night_start() + LK_DAY_LEN / 100);   /* a night save: at sunset */
    if (saved) {
        eye_t e[3];
        uint32_t et[3];
        int np = 0;
        while (np < 3 && photo_title(np, &e[np], &et[np])) np++;
        if (np) add_photo(&e[0], et[0]);
        add_home(tod);
        add_me(tod);
        for (int k = 1; k < np; k++) add_photo(&e[k], et[k]);
    } else {
        shot_t *s = add(SH_VISTA, P.x, P.y + 1.5f, P.z, tod);
        s->d = 10; s->el = 0.35f; s->ang = 0.9f - PI_F; s->slack = 1.0f;
    }
    go(0);
}

static bool filming(void) { return !in_world && at >= 0 && scr != SC_PHOTOS; }   /* (the title's PHOTOS: the wall's own view) */

void title_tick(void)
{
    if (!filming() || S.still_title || menu_full()) return;   /* (the turn waits under a full-screen submenu: nothing to redraw) */
    if (++t >= SHOT_LEN) go((at + 1) % nsh);
#ifdef LK_TITLE_BANDS
    if (++band >= BANDS) band = 0;
#endif
}

bool title_band(rect_t *r)
{
#ifdef LK_TITLE_BANDS
    if (!filming() || S.still_title || menu_full()) return false;   /* (a full-screen submenu hides the band) */
    *r = (rect_t){VX, (int16_t)(VY + band * BAND_H), LK_VIEW_W, BAND_H};
    return true;
#else
    (void)r;
    return false;
#endif
}

bool title_eye(eye_t *e)
{
    if (!filming()) return false;
    const shot_t *s = &sh[at];
    float f = S.still_title ? 0.5f : (float)t / SHOT_LEN;
    float a = s->ang + s->arc * f, d = s->d * (1.0f - PUSH * f), ce = fcos(s->el);
    e->x = s->tx + fcos(a) * ce * d; e->y = s->ty + fsin(s->el) * d; e->z = s->tz + fsin(a) * ce * d;
    e->yaw = wrap(a + PI_F);
    e->th = s->th;
    float low = LOW * s->th * (float)RH / (float)RW;           /* tan of the subject's angle under the middle */
    e->pitch = -s->el + low - low * low * low / 3;             /* (atan: it is small) */
    e->me = s->me; e->mx = s->mx; e->my = s->my; e->mz = s->mz; e->myaw = s->myaw; e->hat = s->hat;
    return true;
}

size_t title_ram(void) { return sizeof sh + 16; }

#ifdef LK_TITLE_BANDS
void title_dim(uint16_t *fb, int y0, int y1) { (void)fb; (void)y0; (void)y1; }   /* (no fade: a wipe) */
#else
static int light(void)                     /* 32 = full, 0 = black */
{
    if (!filming() || S.still_title) return 32;
    if (t < FADE_IN) return 32 * t / FADE_IN;
    if (t >= SHOT_LEN - FADE_OUT) return 32 * (SHOT_LEN - 1 - t) / FADE_OUT;   /* the last frame black */
    return 32;
}

void title_dim(uint16_t *fb, int y0, int y1)
{
    int k = light();
    if (k >= 32) return;
    for (int y = y0; y < y1; y++) {
        uint16_t *row = fb + y * SCREEN_W + VX;
        for (int x = 0; x < LK_VIEW_W; x++) row[x] = k ? scale565(row[x], k) : 0;
    }
}
#endif
