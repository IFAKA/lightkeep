/*
 * guide.c - getting home: the places, the arrow that points to one, the way
 * back, and the PLACES screen (pause menu). Built so that no way of playing
 * gets lost: what you never marked still has the start, your bed, your grave
 * and the way back. A mark gets a name: the one that fits the spot is offered
 * first (CAVE, LAKE, HOUSE...), so most take one press; any other can be
 * spelled with the letter entry.
 *
 * Places: the start (the spawn point), a base for every bed slept in (the
 * newest one slept in is home: you wake up there after dying), marks saved
 * from the PLACES screen, and the graves (lightkeep.c). Only bases and marks are kept
 * here: slots 0 .. MAX_BASES-1 are bases, the rest marks, num 0 = free.
 *
 * The arrow: one place at a time, in a chip at the top right below the
 * toasts. It turns with the player (up = straight ahead), counts the blocks
 * and goes away on arrival, or when its place goes (a grave emptied, a mark
 * removed). After dying it points to the new grave by itself.
 *
 * The way back: while playing, a point every STEP blocks (the newest TRAIL_N
 * kept). Coming back near an older point cuts the loop out, so the trail is
 * the shortest way walked. BACK THE WAY I CAME makes the arrow follow it point by point
 * to where it began: where the world was opened or where you woke up.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

#define MAX_BASES 8
#define MAX_MARKS 16
#define MAX_SPOTS (MAX_BASES + MAX_MARKS)
#define TRAIL_N   32
#define STEP      16                       /* blocks between trail points */
#define ARRIVE    3                        /* this near, and less than 4 up or down: there */
#define WAY_MAGIC 0x32595757u              /* "WWY2" */

typedef struct { int16_t x, z; uint8_t y, num; } spot_t;
typedef struct { int16_t x, z; uint8_t y, kind, num, on; } target_t;

static struct {                            /* all of it is saved */
    uint32_t magic;
    uint8_t  home, nt, pad[2];             /* home: 1 + the home base's slot, 0 = the start; nt: trail points */
    spot_t   s[MAX_SPOTS];
    int16_t  t[TRAIL_N][2];                /* the trail, oldest first: x, z */
    target_t g;                            /* what the arrow points to */
    char     name[MAX_MARKS][8];           /* a mark's name, padded with spaces */
} W;

/* ---------- distances ---------- */

static int hdist(float dx, float dz)       /* the straight line, within 8% */
{
    float a = dx < 0 ? -dx : dx, c = dz < 0 ? -dz : dz;
    return (int)((a > c ? a + c * 0.4f : c + a * 0.4f) + 0.5f);
}

static int dist_to(int x, int z) { return hdist((float)x + 0.5f - P.x, (float)z + 0.5f - P.z); }
static int gap(const int16_t *p, int x, int z) { return hdist((float)(p[0] - x), (float)(p[1] - z)); }
static int feet_y(void) { return ffloor(P.y + 0.1f); }

/* Which way, from where the player faces: "AHEAD, LEFT" ... ("" = right here). */
const char *way_word(int x, int z)
{
    float dx = (float)x + 0.5f - P.x, dz = (float)z + 0.5f - P.z, fx = fcos(P.yaw), fz = fsin(P.yaw);
    float f = dx * fx + dz * fz, r = dz * fx - dx * fz, af = f < 0 ? -f : f, ar = r < 0 ? -r : r;
    static const char *const ways[3][3] = {{"BEHIND, LEFT", "BEHIND", "BEHIND, RIGHT"}, {"LEFT", "", "RIGHT"},
                                           {"AHEAD, LEFT", "AHEAD", "AHEAD, RIGHT"}};
    return ways[af < ar * 0.41f ? 1 : f > 0 ? 2 : 0][ar < af * 0.41f ? 1 : r > 0 ? 2 : 0];
}

static int mark_slot(int num)
{
    for (int i = MAX_BASES; i < MAX_SPOTS; i++) if (W.s[i].num == num) return i;
    return -1;
}

/* A mark's name, numbered when marks share it: CAVE, CAVE 2. */
static void mark_label(int i, char *b, int n)
{
    const char *nm = W.name[i - MAX_BASES];
    char t[9];
    int len = 8, k = 1, same = 0;
    while (len && nm[len - 1] == ' ') len--;
    memcpy(t, nm, (size_t)len); t[len] = 0;
    for (int j = MAX_BASES; j < MAX_SPOTS; j++)
        if (W.s[j].num && !memcmp(W.name[j - MAX_BASES], nm, 8)) { same++; k += W.s[j].num < W.s[i].num; }
    if (same > 1) ui_fmt(b, n, "%s %d", t, k); else ui_fmt(b, n, "%s", t);
}

static void name_of(int kind, int num, char *b, int n)
{
    static const char *const nm[] = {"BASE", "MARK", "WORLD START", "GRAVE", "BACK THE WAY I CAME", "PHOTO", "NEXT WONDER", "MY PLAN", "THE FALLEN STAR", "A PRESENT", "A NEW REGION"};
    int i;
    wonder_t w;
    if (kind == SP_LIGHT && wonders_next(&w)) ui_fmt(b, n, "%s", wonder_name[w.kind]);
    else if (kind == SP_PLAN && plan_on()) plan_text(b, n);
    else if (kind == SP_REGION && num) ui_fmt(b, n, "A TOWN TO SET FOR LANTERNS");
    else if (kind == SP_MARK && (i = mark_slot(num)) >= 0) mark_label(i, b, n);
    else if (kind == SP_BASE || kind == SP_MARK) ui_fmt(b, n, "%s %d", nm[kind], num);
    else ui_fmt(b, n, "%s", nm[kind]);
}

void places_name(int kind, int num, char *b, int n) { name_of(kind, num, b, n); }

/* ---------- places ---------- */

static int spot_kind(int i) { return i < MAX_BASES ? SP_BASE : SP_MARK; }

static int spot_find(int kind, int x, int y, int z)
{
    int lo = kind == SP_BASE ? 0 : MAX_BASES, hi = kind == SP_BASE ? MAX_BASES : MAX_SPOTS;
    for (int i = lo; i < hi; i++)
        if (W.s[i].num && W.s[i].x == x && W.s[i].y == y && W.s[i].z == z) return i;
    return -1;
}

static int spot_new(int kind, int x, int y, int z)          /* a free slot filled in, -1 = full */
{
    int lo = kind == SP_BASE ? 0 : MAX_BASES, hi = kind == SP_BASE ? MAX_BASES : MAX_SPOTS, at = -1, most = 0;
    for (int i = lo; i < hi; i++) {
        if (!W.s[i].num) { if (at < 0) at = i; }
        else if (W.s[i].num > most) most = W.s[i].num;
    }
    if (at < 0) return -1;
    W.s[at] = (spot_t){(int16_t)x, (int16_t)z, (uint8_t)y, (uint8_t)(most < 255 ? most + 1 : 255)};
    return at;
}

static void spot_remove(int i)
{
    if (W.home == i + 1) W.home = 0;
    W.s[i].num = 0;
}

static bool grave_is(int x, int y, int z)
{
    for (int i = 0; i < grave_count(); i++) if (graves[i].x == x && graves[i].y == y && graves[i].z == z) return true;
    return false;
}

int guide_bed(int x, int y, int z)
{
    int i = spot_find(SP_BASE, x, y, z);
    if (i < 0 && (i = spot_new(SP_BASE, x, y, z)) < 0) return 0;
    W.home = (uint8_t)(i + 1);
    return W.s[i].num;
}

void guide_bed_gone(int x, int y, int z)
{
    int i = spot_find(SP_BASE, x, y, z);
    if (i < 0) return;
    if (W.home == i + 1) toast("YOUR HOME BED IS GONE", "YOU WILL WAKE UP AT THE START");
    spot_remove(i);
}

bool guide_home(int *x, int *y, int *z)
{
    if (!W.home) return false;
    const spot_t *s = &W.s[W.home - 1];
    *x = s->x; *y = s->y; *z = s->z;
    return true;
}

void guide_home_lost(void) { if (W.home) spot_remove(W.home - 1); }

/* ---------- the arrow ---------- */

void guide_off(void) { W.g.on = 0; }

bool guide_to(int kind, int num, int x, int y, int z)
{
    if (kind != SP_TRAIL && dist_to(x, z) <= ARRIVE && y - feet_y() < 4 && feet_y() - y < 4) return false;
    W.g = (target_t){(int16_t)x, (int16_t)z, (uint8_t)y, (uint8_t)kind, (uint8_t)num, 1};
    if (kind == SP_LIGHT) SES.went_light = 1;
    trail(TK_ARROW, kind);
    return true;
}

static void say(const char *s);
/* D-pad down in play: the arrow to the next thing (the plan's spot, a fallen star, the next light, home,
   the start), in one press; again: no arrow. */
void guide_next(void)
{
    int kind, x, y, z, n = 0, k[9][5];
    if (guide_on(&kind, &x, &z)) { guide_off(); sfx(SFX_BACK); return; }
    wonder_t w;
    if (plan_on() && plan_spot(&x, &y, &z)) { int c[5] = {SP_PLAN, 0, x, y, z}; memcpy(k[n++], c, sizeof c); }
    if (sky_star_where(&x, &y, &z)) { int c[5] = {SP_STAR, 0, x, y, z}; memcpy(k[n++], c, sizeof c); }
    if (sky_gift_where(&x, &y, &z)) { int c[5] = {SP_GIFT, 0, x, y, z}; memcpy(k[n++], c, sizeof c); }
    { int tw; if (march_goal(&x, &z, &tw)) { int c[5] = {SP_REGION, tw, x, feet_y(), z}; memcpy(k[n++], c, sizeof c); } }
    if (wonders_next(&w)) { int c[5] = {SP_LIGHT, 0, w.x, w.y, w.z}; memcpy(k[n++], c, sizeof c); }
    {   /* the nearest spot the player marked: PLACES keeps them, the arrow finds them */
        int best = -1;
        for (int i = MAX_BASES; i < MAX_SPOTS; i++)
            if (W.s[i].num && (best < 0 || dist_to(W.s[i].x, W.s[i].z) < dist_to(W.s[best].x, W.s[best].z))) best = i;
        if (best >= 0) { const spot_t *s = &W.s[best]; int c[5] = {SP_MARK, s->num, s->x, s->y, s->z}; memcpy(k[n++], c, sizeof c); }
    }
    if (W.home) { const spot_t *s = &W.s[W.home - 1]; int c[5] = {SP_BASE, s->num, s->x, s->y, s->z}; memcpy(k[n++], c, sizeof c); }
    { int c[5] = {SP_START, 0, ffloor(M.sx), ffloor(M.sy), ffloor(M.sz)}; memcpy(k[n++], c, sizeof c); }
    for (int i = 0; i < n; i++) {
        if (!guide_to(k[i][0], k[i][1], k[i][2], k[i][3], k[i][4])) continue;
        char b[40];
        name_of(k[i][0], k[i][1], b, sizeof b);
        sfx(SFX_OK);
        toast_now("FOLLOW THE ARROW TO", b);   /* answer */
        return;
    }
    sfx(SFX_NO);
    toast_now("YOU ARE ALREADY THERE", "");
}

static void follow(int kind, int num, int x, int y, int z)   /* from the PLACES screen: back to the game */
{
    char b[24];
    if (!guide_to(kind, num, x, y, z)) { say("YOU ARE ALREADY THERE"); return; }
    name_of(kind, num, b, sizeof b);
    menu_open(SC_PLAY, 0);
    if (kind == SP_TRAIL) toast_now("FOLLOW THE ARROW", "BACK THE WAY YOU CAME");   /* answer */
    else toast_now("FOLLOW THE ARROW TO", b);   /* answer */
}

static void arrived(void)
{
    char b[24];
    name_of(W.g.kind, W.g.num, b, sizeof b);
    W.g.on = 0;
    sfx(SFX_OK);
    if (W.g.kind == SP_TRAIL) toast_now("YOU ARE BACK!", "WHERE YOUR WALK BEGAN");
    else toast_now("YOU ARRIVED!", b);
}

/* A point every STEP blocks; near an older one, the loop since then is cut out. */
static void trail_note(void)
{
    int x = ffloor(P.x), z = ffloor(P.z);
    if (W.nt) {
        if (gap(W.t[W.nt - 1], x, z) < STEP) return;
        for (int i = 0; i < W.nt - 1; i++)
            if (gap(W.t[i], x, z) < STEP / 2) { W.nt = (uint8_t)(i + 1); return; }
        if (W.nt == TRAIL_N) { memmove(W.t, W.t + 1, (TRAIL_N - 1) * sizeof W.t[0]); W.nt--; }
    }
    W.t[W.nt][0] = (int16_t)x; W.t[W.nt][1] = (int16_t)z;
    W.nt++;
}

static int trail_left(void)                /* blocks along the way back */
{
    if (!W.nt) return 0;
    int d = dist_to(W.t[W.nt - 1][0], W.t[W.nt - 1][1]);
    for (int i = W.nt - 1; i > 0; i--) d += gap(W.t[i], W.t[i - 1][0], W.t[i - 1][1]);
    return d;
}

static bool trail_ready(void) { return W.nt && trail_left() >= STEP; }   /* far enough for a way back */

void guide_respawned(void)
{
    W.nt = 0;
    if (W.g.kind == SP_TRAIL) W.g.on = 0;
}

void guide_clear(void)
{
    memset(&W, 0, sizeof W);
    W.magic = WAY_MAGIC;
}

void guide_tick(void)
{
    if (P.hp <= 0) return;
    target_t *g = &W.g;
    if (!(g->on && g->kind == SP_TRAIL)) trail_note();      /* not while following it back */
    if (!g->on) return;
    if (g->kind == SP_TRAIL) {
        while (W.nt && gap(W.t[W.nt - 1], ffloor(P.x), ffloor(P.z)) <= ARRIVE + 2) W.nt--;
        if (!W.nt) { arrived(); return; }
        g->x = W.t[W.nt - 1][0]; g->z = W.t[W.nt - 1][1]; g->y = (uint8_t)feet_y();
        return;
    }
    if ((g->kind == SP_BASE || g->kind == SP_MARK) && spot_find(g->kind, g->x, g->y, g->z) < 0) { g->on = 0; return; }
    if (g->kind == SP_GRAVE && !grave_is(g->x, g->y, g->z)) { g->on = 0; return; }
    if (g->kind == SP_PLAN && !plan_on()) { g->on = 0; return; }
    if (g->kind == SP_STAR && !M.star_on) { g->on = 0; return; }
    { int x, y, z; if (g->kind == SP_GIFT && !sky_gift_where(&x, &y, &z)) { g->on = 0; return; } }
    if (g->kind == SP_REGION) { if (dist_to(g->x, g->z) <= (g->num ? 6 : 60)) arrived(); return; }   /* the ground there is unknown: no height test */
    int dy = g->y - feet_y();
    if (dist_to(g->x, g->z) <= ARRIVE && dy < 4 && dy > -4) arrived();
}

/* ---------- icons: 8 x 8 at 2 px, like the items ---------- */

static const char *const icon_art[NSP][8] = {
    {"...rr...", "..rrrr..", ".rrrrrr.", "rrrrrrrr", ".wwwwww.", ".wwddww.", ".wwddww.", ".wwddww."},   /* base: a house */
    {".pffff..", ".pfffff.", ".pffff..", ".p......", ".p......", ".p......", ".p......", "ppp....."},   /* mark: a flag */
    {"...ss...", "...ss...", "ssssssss", ".ssssss.", "..ssss..", ".ssssss.", ".ss..ss.", "s......s"},   /* start: a star */
    {"..gggg..", ".gggggg.", ".ggwwgg.", ".gwwwwg.", ".ggwwgg.", ".ggwwgg.", ".gggggg.", "mmmmmmmm"},   /* grave */
    {"....ww..", "....ww..", ".....w..", ".ww.....", ".ww.....", "..w.ww..", "....ww..", ".....w.."},   /* way back: steps */
    {"........", "..kk....", "kkkkkkkk", "kkwwwkkk", "kwwbwwkk", "kkwwwkkk", "kkkkkkkk", "........"},   /* photo: a camera */
    {"...ss...", "..ssss..", "...ss...", "...ww...", "...ww...", "...ww...", "..gwwg..", ".gggggg."},   /* a light: its pillar */
    {".wwwwww.", ".w....w.", ".w.ss.w.", ".w.ss.w.", ".w....w.", ".w.ss.w.", ".w....w.", ".wwwwww."},   /* the plan: a note */
    {"......w.", ".....w..", "s...w...", ".s.w....", "..ss....", ".ssss...", "..ss....", ".s..s..."},   /* a fallen star */
    {"..w..w..", "...ww...", "rrrwwrrr", "rrrwwrrr", "wwwwwwww", "rrrwwrrr", "rrrwwrrr", "rrrwwrrr"},   /* a present */
    {"..wwww..", ".w....w.", "w..ss..w", "w.ssss.w", "w..ss..w", ".w....w.", "..wwww..", "........"},   /* a region: its edge round a beacon */
};

static void icon(uint16_t *fb, int x, int y, int kind) { kit_pixmap(fb, x, y, icon_art[kind]); }

static int arrow_way(float sx, float sy)              /* 0 = up, clockwise in 16ths */
{
    int best = 0;
    float most = -2.0f;
    for (int k = 0; k < 16; k++) {
        float a = (float)k * (PI_F / 8.0f), dot = fsin(a) * sx - fcos(a) * sy;
        if (dot > most) { most = dot; best = k; }
    }
    return best;
}

/* What the chip shows; false: no chip. */
static bool chip(int *d, int *dy, float *sx, float *sy)
{
    const target_t *g = &W.g;
    if (!g->on || !in_world) return false;
    float dx = (float)g->x + 0.5f - P.x, dz = (float)g->z + 0.5f - P.z, fx = fcos(P.yaw), fz = fsin(P.yaw);
    float f = dx * fx + dz * fz, r = dz * fx - dx * fz, a = (f < 0 ? -f : f) + (r < 0 ? -r : r);
    float len = a * 0.75f;                                 /* a rough length, made exact below */
    if (len < 0.01f) { *sx = 0; *sy = -1; }
    else {
        for (int k = 0; k < 3; k++) len = 0.5f * (len + (f * f + r * r) / len);   /* Newton: sqrt */
        *sx = r / len; *sy = -f / len;
    }
    *d = g->kind == SP_TRAIL ? trail_left() : dist_to(g->x, g->z);
    *dy = g->kind == SP_TRAIL ? 0 : g->y - feet_y();
    return true;
}

void guide_hud(uint16_t *fb)
{
    int d, dy;
    float sx, sy;
    if (!chip(&d, &dy, &sx, &sy)) return;
    char t[8];
    ui_fmt(t, sizeof t, "%d", d);
    bool vert = dy >= 4 || dy <= -4;
    int tw = kit_width(t), w = 4 + 16 + 4 + 18 + 5 + tw + (vert ? 14 : 0) + 6;
    int x = VX + LK_VIEW_W - w - 4, y = GUIDE_Y;
    kit_label(fb, x, y, w, GUIDE_H);
    icon(fb, x + 4, y + 3, W.g.kind);
    kit_compass(fb, x + 24, y + 2, arrow_way(sx, sy), K_TITLE);
    kit_text(fb, x + 47, y + 4, t, K_TEXT);
    if (vert) kit_more(fb, x + 47 + tw + 4, y + 8, dy > 0, K_TITLE);
}

uint32_t guide_sig(void)
{
    int d = 0, dy = 0;
    float sx = 0, sy = 0;
    bool on = chip(&d, &dy, &sx, &sy);
    int v[7] = {on, W.g.kind, d, dy >= 4 ? 1 : dy <= -4 ? -1 : 0, on ? arrow_way(sx, sy) : 0, 0, ui_kbm};
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)v;
    for (size_t i = 0; i < sizeof v; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

/* ---------- saves ---------- */

bool guide_save(void) { W.magic = WAY_MAGIC; return svc_save_write(&W, sizeof W); }

void guide_load(bool there)
{
    if (!there || !svc_load_read(&W, sizeof W) || W.magic != WAY_MAGIC || W.nt > TRAIL_N || W.home > MAX_BASES ||
        (W.home && !W.s[W.home - 1].num)) { guide_clear(); return; }
    for (int i = 0; i < MAX_SPOTS; i++) if (W.s[i].y >= WH) W.s[i].num = 0;
    if (W.g.kind >= NSP) W.g.on = 0;
}

size_t guide_size(void) { return sizeof W; }

static int guess_name(int x, int y, int z);
static const char *const look_words[] = {"MY SPOT", "THE CAVE", "THE LAKE", "THE BEACH", "THE FOREST", "THE HILLTOP", "THE HOUSE"};
const char *guide_look(int x, int y, int z) { return look_words[guess_name(x, y, z)]; }

/* ---------- the PLACES screen ---------- */

#define PL_R  ((rect_t){8, 8, 304, 224})
#define VIS   8                            /* rows shown */
enum { R_GRAVE0 = 100, R_STOP = 200, R_MARK, R_TRAIL, R_START, R_LIGHT, R_PLAN, R_STAR, R_GIFT };   /* rows: 0.. spots, then these */

static uint8_t rows[8 + MAX_SPOTS + MAX_GRAVES];            /* stop, mark, the plan, way back, next light, start, then the spots and graves */
static int nrows, sel, view_top;
static bool sure;                            /* DELETE was pressed once: again deletes */
static bool naming;                          /* MARK THIS SPOT: choosing its name */
static int8_t name_sel, name_top, guess;         /* the name row chosen, the first shown, the name offered first */
static int16_t pend[3];                      /* where the mark goes */
static char msg[32];                         /* what just happened (toasts hide under the panel) */
static int  msg_t;

typedef struct { int kind, num, x, y, z; } place_t;

static bool place_of(int row, place_t *p)
{
    if (row < MAX_SPOTS) {
        const spot_t *s = &W.s[row];
        *p = (place_t){spot_kind(row), s->num, s->x, s->y, s->z};
    } else if (row >= R_GRAVE0 && row < R_GRAVE0 + MAX_GRAVES) {
        const grave_t *g = &graves[row - R_GRAVE0];
        *p = (place_t){SP_GRAVE, 0, g->x, g->y, g->z};
    } else if (row == R_START) *p = (place_t){SP_START, 0, ffloor(M.sx), ffloor(M.sy), ffloor(M.sz)};
    else return false;
    return true;
}

static void build_rows(void)
{
    nrows = 0;
    int px, py, pz;
    if (W.g.on) rows[nrows++] = R_STOP;
    rows[nrows++] = R_MARK;
    if (plan_spot(&px, &py, &pz)) rows[nrows++] = R_PLAN;
    if (sky_star_where(&px, &py, &pz)) rows[nrows++] = R_STAR;
    if (sky_gift_where(&px, &py, &pz)) rows[nrows++] = R_GIFT;
    if (trail_ready()) rows[nrows++] = R_TRAIL;
    wonder_t w;
    if (wonders_next(&w)) rows[nrows++] = R_LIGHT;
    int first = nrows;
    rows[nrows++] = R_START;
    for (int i = 0; i < MAX_SPOTS; i++) if (W.s[i].num) rows[nrows++] = (uint8_t)i;
    for (int i = 0; i < grave_count(); i++) rows[nrows++] = (uint8_t)(R_GRAVE0 + i);
    for (int i = first + 1; i < nrows; i++) {              /* nearest first */
        place_t a, b;
        int k = i;
        uint8_t r = rows[i];
        place_of(r, &a);
        while (k > first && (place_of(rows[k - 1], &b), dist_to(b.x, b.z) > dist_to(a.x, a.z))) { rows[k] = rows[k - 1]; k--; }
        rows[k] = r;
    }
    if (sel >= nrows) sel = nrows - 1;
}

static void say(const char *s) { ui_fmt(msg, sizeof msg, "%s", s); msg_t = 3 * TARGET_FPS; }

void places_open(void)
{
    sel = view_top = 0; sure = naming = false; msg_t = 0;
    build_rows();
    menu_push(SC_PLACES, 0);
}

static int marks(void) { int n = 0; for (int i = MAX_BASES; i < MAX_SPOTS; i++) n += W.s[i].num != 0; return n; }

/* Names offered for a mark; the one that fits the spot comes first. */
enum { N_SPOT, N_CAVE, N_LAKE, N_BEACH, N_FOREST, N_HILLTOP, N_HOUSE, NNAMES = 14 };
static const char *const names[NNAMES] = {"MY SPOT", "CAVE", "LAKE", "BEACH", "FOREST", "HILLTOP", "HOUSE",
                                          "FARM", "MINE", "DIAMONDS", "TOWER", "BRIDGE", "TREASURE", "VIEW"};
#define NPICK (NNAMES + 1)                 /* the guess, TYPE A NAME, the rest */

static int pick_name(int k)                /* the name on picker row k, -1 = TYPE A NAME */
{
    if (k == 0) return guess;
    if (k == 1) return -1;
    return k - 2 < guess ? k - 2 : k - 1;
}

static bool built(int b)
{
    return b == COBBLE || b == PLANKS || b == GLASS || b == LAMP || b == STONEBRICK || b == BRICKS ||
           (b >= PAINT0 && b <= PAINT11) || b == LOG_X || b == LOG_Z || b == DOOR;
}

/* What the spot looks like: under a roof, by water, on sand, among trees, up high. */
static int guess_name(int x, int y, int z)
{
    for (int v = y + 2; v < WH && v < y + 40; v++) {
        int b = edit_block(get(x, v, z));
        if (b == AIR || b == WATER || b == TORCH || (b >= CROP0 && b <= SAPLING) || (b >= FLOWER_R && b <= FLOWER_W) || b == BLOOM) continue;
        return b == LEAVES || b == LOG ? N_FOREST : built(b) ? N_HOUSE : N_CAVE;
    }
    int water = 0, sand = 0, wood = 0;
    for (int dz = -4; dz <= 4; dz++)
        for (int dx = -4; dx <= 4; dx++)
            for (int dy = -1; dy <= 3; dy++) {
                int b = edit_block(get(x + dx, y + dy, z + dz));
                water += b == WATER && dy <= 0;
                sand += b == SAND && dy < 0;
                wood += b == LOG || b == LEAVES;
            }
    if (water >= 3) return N_LAKE;
    if (sand >= 4) return N_BEACH;
    if (wood >= 6) return N_FOREST;
    if (y > SEA + 14) return N_HILLTOP;
    return N_SPOT;
}

static void mark_here(void)
{
    int x = ffloor(P.x), y = feet_y(), z = ffloor(P.z);
    for (int i = MAX_BASES; i < MAX_SPOTS; i++)
        if (W.s[i].num && dist_to(W.s[i].x, W.s[i].z) <= ARRIVE && W.s[i].y - y < 4 && y - W.s[i].y < 4) {
            char b[32], nm[16];
            mark_label(i, nm, sizeof nm);
            ui_fmt(b, sizeof b, "ALREADY MARKED: %s", nm);
            say(b);
            return;
        }
    if (marks() == MAX_MARKS) { say("MARKS FULL: DELETE ONE FIRST"); sfx(SFX_NO); return; }
    pend[0] = (int16_t)x; pend[1] = (int16_t)y; pend[2] = (int16_t)z;
    guess = (int8_t)guess_name(x, y, z);
    naming = true; name_sel = name_top = 0;
}

static void mark_save(const char *nm8)
{
    int i = spot_new(SP_MARK, pend[0], pend[1], pend[2]);
    naming = false;
    if (i < 0) return;
    memcpy(W.name[i - MAX_BASES], nm8, 8);
    if (cur_slot > 0) save_world(cur_slot);
    char b[32], nm[16];
    mark_label(i, nm, sizeof nm);
    ui_fmt(b, sizeof b, "SAVED: %s", nm);
    say(b);
    sfx(SFX_OK);
    build_rows();
}

void guide_mark_named(const char *nm8)     /* from the letter entry; all spaces: back to the names */
{
    for (int i = 0; i < 8; i++) if (nm8[i] != ' ') { mark_save(nm8); return; }
}

static void naming_update(const input_t *in, int dy)
{
    name_sel = (int8_t)((name_sel + dy + NPICK) % NPICK);
    if (name_sel < name_top) name_top = name_sel;
    if (name_sel >= name_top + VIS) name_top = (int8_t)(name_sel - VIS + 1);
    if (dy) return;
    if (in->pressed & BTN_A) {
        int k = pick_name(name_sel);
        sfx(SFX_OK);
        if (k < 0) { entry_open(E_MARK_NAME, 0); return; }
        char b[8];
        memset(b, ' ', 8);
        memcpy(b, names[k], strlen(names[k]));
        mark_save(b);
    } else if (in->pressed & (BTN_B | BTN_START)) naming = false;
}

static bool deletable(const place_t *p) { return p->kind == SP_BASE || p->kind == SP_MARK; }

static void choose(int row)
{
    place_t p;
    if (row == R_STOP) { W.g.on = 0; say("THE ARROW IS OFF"); sel = 0; build_rows(); return; }
    if (row == R_MARK) { mark_here(); return; }
    if (row == R_TRAIL) {
        follow(SP_TRAIL, 0, W.t[W.nt - 1][0], feet_y(), W.t[W.nt - 1][1]);
        return;
    }
    wonder_t w;
    int px, py, pz;
    if (row == R_LIGHT && wonders_next(&w)) { follow(SP_LIGHT, 0, w.x, w.y, w.z); return; }
    if (row == R_PLAN && plan_spot(&px, &py, &pz)) { follow(SP_PLAN, 0, px, py, pz); return; }
    if (row == R_STAR && sky_star_where(&px, &py, &pz)) { follow(SP_STAR, 0, px, py, pz); return; }
    if (row == R_GIFT && sky_gift_where(&px, &py, &pz)) { follow(SP_GIFT, 0, px, py, pz); return; }
    if (place_of(row, &p)) follow(p.kind, p.num, p.x, p.y, p.z);
}

static void delete_row(int row)
{
    place_t p;
    char b[40], nm[24];
    if (!place_of(row, &p)) return;
    name_of(p.kind, p.num, nm, sizeof nm);
    spot_remove(row);
    if ((W.g.kind == SP_BASE || W.g.kind == SP_MARK) && spot_find(W.g.kind, W.g.x, W.g.y, W.g.z) < 0) W.g.on = 0;
    ui_fmt(b, sizeof b, "%s DELETED", nm);
    say(b);
    build_rows();
}

void places_update(const input_t *in, int dx, int dy)
{
    (void)dx;
    if (msg_t) msg_t--;
    if (naming) { naming_update(in, dy); return; }
    int row = rows[sel];
    place_t p;
    bool place = place_of(row, &p);
    if (sure) {                                            /* DELETE MARK 1?  SELECT: yes, anything else: keep it */
        if (in->pressed & BTN_SELECT) { sfx(SFX_OK); delete_row(row); }
        if (dy || in->pressed) sure = false;
        return;
    }
    sel += dy;
    if (sel < 0) sel = nrows - 1;
    if (sel >= nrows) sel = 0;
    if (sel < view_top) view_top = sel;
    if (sel >= view_top + VIS) view_top = sel - VIS + 1;
    if (dy) return;
    if (in->pressed & BTN_A) { sfx(SFX_OK); choose(row); }
    else if ((in->pressed & BTN_SELECT) && place && deletable(&p)) { sure = true; msg_t = 0; sfx(SFX_CLICK); }
    else if (in->pressed & (BTN_B | BTN_START)) menu_pop();
}

rect_t places_rect(void) { return PL_R; }

static void where_text(const place_t *p, char *b, int n)
{
    int d = dist_to(p->x, p->z);
    if (d <= ARRIVE) ui_fmt(b, n, "HERE");
    else ui_fmt(b, n, "%d %s", d, way_word(p->x, p->z));
}

/* What the selected row is, in one line under the list. */
static const char *help_of(int row)
{
    place_t p;
    if (row == R_STOP) return "HIDE THE ARROW";
    if (row == R_MARK) return "SAVE THIS SPOT TO FIND IT AGAIN";
    if (row == R_TRAIL) return "YOUR PATH BACK TO WHERE YOU BEGAN";
    if (row == R_LIGHT) return "A WONDER: FOLLOW ITS BEAM";
    if (row == R_PLAN) return "WHAT YOU PLANNED TO DO NEXT";
    if (row == R_STAR) return "A STAR FELL THERE: GO AND SEE";
    if (row == R_GIFT) return "A PRESENT CAME DOWN THERE";
    if (!place_of(row, &p)) return "";
    switch (p.kind) {
    case SP_BASE:  return W.home == row + 1 ? "YOUR BED: YOU WAKE UP HERE" : "A BED YOU SLEPT IN";
    case SP_MARK:  return "A SPOT YOU MARKED";
    case SP_GRAVE: return "WHERE YOU DIED, WITH YOUR THINGS";
    default:       return "WHERE THIS WORLD FIRST PUT YOU";
    }
}

static void draw_list(uint16_t *fb, rect_t r)
{
    char t[40], nm[24];
    kit_text(fb, r.x + 8, r.y + 6, "PLACES", K_TITLE);
    if (W.g.on) {
        name_of(W.g.kind, W.g.num, nm, sizeof nm);
        ui_fmt(t, sizeof t, "ARROW: %s", nm);
        kit_text_r(fb, r.x + r.w - 8, r.y + 6, t, K_MUTED);
    }
    for (int k = 0; k < VIS && view_top + k < nrows; k++) {
        int i = view_top + k, row = rows[i], y = r.y + 26 + k * 18;
        bool on = i == sel;
        tone_t c = on ? K_TEXT : K_MUTED;
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 17);
        place_t p;
        t[0] = 0;
        if (row == R_STOP) { kit_text(fb, r.x + 32, y, "TURN THE ARROW OFF", c); continue; }
        if (row == R_MARK) {
            icon(fb, r.x + 10, y - 2, SP_MARK);
            kit_text(fb, r.x + 32, y, "MARK THIS SPOT", c);
            ui_fmt(t, sizeof t, "%d/%d", marks(), MAX_MARKS);
        } else if (row == R_TRAIL) {
            icon(fb, r.x + 10, y - 2, SP_TRAIL);
            kit_text(fb, r.x + 32, y, "BACK THE WAY I CAME", c);
            ui_fmt(t, sizeof t, "%d BLOCKS", trail_left());
        } else if (row == R_LIGHT) {
            wonder_t w;
            icon(fb, r.x + 10, y - 2, SP_LIGHT);
            if (wonders_next(&w)) {
                kit_text(fb, r.x + 32, y, wonder_name[w.kind], c);
                ui_fmt(t, sizeof t, "%d %s", wonder_dist(&w), way_word(w.x, w.z));
            }
        } else if (row == R_PLAN) {
            int px, py, pz;
            icon(fb, r.x + 10, y - 2, SP_PLAN);
            plan_text(nm, sizeof nm);
            kit_text(fb, r.x + 32, y, nm, c);
            if (plan_spot(&px, &py, &pz)) { place_t q = {SP_PLAN, 0, px, py, pz}; where_text(&q, t, sizeof t); }
        } else if (row == R_STAR) {
            int px, py, pz;
            icon(fb, r.x + 10, y - 2, SP_STAR);
            kit_text(fb, r.x + 32, y, "THE FALLEN STAR", c);
            if (sky_star_where(&px, &py, &pz)) { place_t q = {SP_STAR, 0, px, py, pz}; where_text(&q, t, sizeof t); }
        } else if (row == R_GIFT) {
            int px, py, pz;
            icon(fb, r.x + 10, y - 2, SP_GIFT);
            kit_text(fb, r.x + 32, y, "A PRESENT", c);
            if (sky_gift_where(&px, &py, &pz)) { place_t q = {SP_GIFT, 0, px, py, pz}; where_text(&q, t, sizeof t); }
        } else if (place_of(row, &p)) {
            icon(fb, r.x + 10, y - 2, p.kind);
            name_of(p.kind, p.num, nm, sizeof nm);
            kit_text(fb, r.x + 32, y, nm, c);
            if (p.kind == SP_BASE && W.home == row + 1) kit_text(fb, r.x + 42 + kit_width(nm), y, "HOME", K_TITLE);
            where_text(&p, t, sizeof t);
        }
        kit_text_r(fb, r.x + r.w - 10, y, t, c);
    }
    if (view_top > 0) kit_more(fb, r.x + r.w / 2 - 5, r.y + 18, true, K_MUTED);
    if (view_top + VIS < nrows) kit_more(fb, r.x + r.w / 2 - 5, r.y + 26 + VIS * 18 - 3, false, K_MUTED);
}

/* The buttons for the selected row. */
static const char *hint_of(int row)
{
    place_t p;
    if (!place_of(row, &p)) return HINT("A: CHOOSE    B: BACK", "SPACE: CHOOSE    ESC: BACK");
    if (deletable(&p)) return HINT("A: GUIDE ME  SELECT: DELETE", "SPACE: GUIDE ME  E: DELETE");
    return HINT("A: GUIDE ME    B: BACK", "SPACE: GUIDE ME    ESC: BACK");
}

/* MARK THIS SPOT: its name, the best guess first. */
static void draw_names(uint16_t *fb, rect_t r)
{
    kit_text(fb, r.x + 8, r.y + 6, "NAME THIS SPOT", K_TITLE);
    for (int k = 0; k < VIS && name_top + k < NPICK; k++) {
        int i = name_top + k, n = pick_name(i), y = r.y + 26 + k * 18;
        bool on = i == name_sel;
        tone_t c = on ? K_TEXT : K_MUTED;
        if (on) kit_row(fb, r.x + 6, y - 3, r.w - 12, 17);
        if (n < 0) { kit_text(fb, r.x + 32, y, "TYPE A NAME", on ? K_TEXT : K_TITLE); continue; }
        icon(fb, r.x + 10, y - 2, SP_MARK);
        kit_text(fb, r.x + 32, y, names[n], c);
        if (i == 0) kit_text_r(fb, r.x + r.w - 10, y, "LOOKS LIKE IT", c);
    }
    if (name_top > 0) kit_more(fb, r.x + r.w / 2 - 5, r.y + 18, true, K_MUTED);
    if (name_top + VIS < NPICK) kit_more(fb, r.x + r.w / 2 - 5, r.y + 26 + VIS * 18 - 3, false, K_MUTED);
}

void places_render(uint16_t *fb)
{
    rect_t r = PL_R;
    char q[40], nm[24];
    kit_panel(fb, r);
    if (naming) {
        const char *a = pick_name(name_sel) < 0 ? "YOUR OWN NAME, UP TO 8 LETTERS" : "A NAME TO FIND THIS SPOT BY";
        const char *h = HINT("A: CHOOSE    B: CANCEL", "SPACE: CHOOSE    ESC: CANCEL");
        draw_names(fb, r);
        kit_text_c(fb, r, r.y + r.h - 40, a, K_INFO);
        kit_text_c(fb, r, r.y + r.h - 22, h, K_MUTED);
        return;
    }
    draw_list(fb, r);
    place_t p;
    const char *h = msg_t ? msg : hint_of(rows[sel]), *a = help_of(rows[sel]);
    tone_t ac = K_INFO;
    if (sure && place_of(rows[sel], &p)) {
        name_of(p.kind, p.num, nm, sizeof nm);
        ui_fmt(q, sizeof q, "DELETE %s FOR GOOD?", nm);
        a = q; ac = K_BAD;
        h = HINT("SELECT: YES, DELETE   ANY KEY: KEEP IT", "E: YES, DELETE   ANY KEY: KEEP IT");
    }
    kit_text_c(fb, r, r.y + r.h - 40, a, ac);
    kit_text_c(fb, r, r.y + r.h - 22, h, msg_t ? K_TITLE : K_MUTED);
}

uint32_t places_sig(void)
{
    int v[10] = {nrows, sel, view_top, sure, msg_t ? 1 : 0, scr == SC_PLACES, ui_kbm, naming, name_sel, name_top};
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)v;
    for (size_t i = 0; i < sizeof v; i++) h = (h ^ b[i]) * 16777619u;
    b = (const uint8_t *)&W;
    for (size_t i = 0; i < sizeof W; i++) h = (h ^ b[i]) * 16777619u;
    for (size_t i = 0; msg_t && msg[i]; i++) h = (h ^ (uint8_t)msg[i]) * 16777619u;
    return h;
}

int places_count(int kind)
{
    int n = 0;
    for (int i = 0; i < MAX_SPOTS; i++) n += W.s[i].num && spot_kind(i) == kind;
    return n;
}

bool guide_on(int *kind, int *x, int *z)
{
    *kind = W.g.kind; *x = W.g.x; *z = W.g.z;
    return W.g.on;
}

int guide_trail(void) { return W.nt; }
bool guide_way_back(void) { return trail_ready(); }

size_t guide_ram(void)
{
    return sizeof W + sizeof rows + sizeof nrows * 3 + sizeof sure + sizeof msg + sizeof msg_t +
           sizeof naming + sizeof name_sel * 3 + sizeof pend;
}
