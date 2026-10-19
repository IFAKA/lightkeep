/*
 * requests.c - what the pets ask for, and what they bring.
 *
 * Ideas: each pet has at most one, a photo it would like ("ME AT SUNSET", "ALL OF
 * US", "THIS VIEW IN ANOTHER SEASON"). A new one comes with the morning for a pet
 * without one; a new pet's first is a photo together. A photo is a recipe (the
 * camera, the time, the creatures), so the game can tell whether a photo shows
 * what was asked: the asking pet inside the frame and not behind a wall, at sunset,
 * in the snow... Only ideas the world can give are asked (snow once a peak was
 * stood on, a wonder once one was seen). An idea never expires and nothing is lost
 * for leaving it.
 *
 * The answer is the pet's: hearts, a happy sound, LOVES IT. No prize is promised:
 * taking photos is a pleasure of its own, and an expected prize for it would make
 * it less of one (Deci, Koestner & Ryan 1999: expected rewards lower free-choice play,
 * feedback raises it). Prizes are found elsewhere (chests), unasked.
 *
 * Back the same day, each pet runs in to say hello (hearts, a boop), with nothing to give.
 * Finds: back after real days away, each pet brings what it found meanwhile, one
 * thing a day for up to three days: away longer loses nothing, it only does not
 * add up. A boar finds apples and saplings, a bunny flowers and seeds, the owl
 * coal, iron and once in a while a sky gem.
 */
#include "lightkeep.h"

static float fabsf_(float v) { return v < 0 ? -v : v; }


static const char *const text[NT] = {
    "A PHOTO OF US TOGETHER", "ME IN A HAT", "ME AT SUNSET", "ME AT NIGHT", "ME WITH FLOWERS", "ME SWIMMING",
    "ME UP HIGH", "ME IN THE SNOW", "ME IN THE DESERT", "ME IN A CAVE", "ME AT A WONDER", "ALL OF US", "A NEW FRIEND",
    "A GLOOM (FROM FAR AWAY!)", "OUR HOME", "A LIGHT IN THE SKY", "A MAP OF OUR LAND", "THE WORLD FROM THE SKY",
    "THIS VIEW IN ANOTHER SEASON",
};
static const char *const help[NT] = {
    "CAMERA: YOU AND YOUR PET IN IT", "GIVE IT A HAT: PAUSE > WARDROBE", "WHEN THE SKY TURNS ORANGE",
    "AFTER DARK, UNDER THE OPEN SKY", "NEXT TO FLOWERS", "IN THE WATER", "ON A HILL, HIGH UP",
    "ON A SNOWY PEAK", "ON DESERT SAND", "UNDER GROUND, NO SKY ABOVE", "NEAR AN OLD LIGHT",
    "TWO PETS OR MORE IN ONE PHOTO", "A WILD BOAR OR BUNNY", "AT NIGHT, NOT TOO CLOSE", "NEAR YOUR HOME BED",
    "A PILLAR OF LIGHT IN THE PICTURE", "THE CAMERA'S MAP VIEW", "THE CAMERA HIGH ABOVE THE LAND",
    "STAND WHERE THAT PHOTO WAS TAKEN",
};

static bool pet_has(int p) { return p >= 0 && p < MAX_PETS && M.pets[p].type; }
static int  npets(void) { int n = 0; for (int p = 0; p < MAX_PETS; p++) n += M.pets[p].type != 0; return n; }

static bool album_place(int id)
{
    for (int k = 0; k < nalbum; k++) if (album[k].kind == AL_PLACE && album[k].id == id) return album_has(k);
    return false;
}

/* Can the world give this now? (and for T_SEASON: a photo to match, chosen into r) */
static bool can_ask(int t, request_t *r)
{
    int hx, hy, hz;
    switch (t) {
    case T_SNOW:    return album_place(PL_PEAK);
    case T_DESERT:  return album_place(PL_DESERT);
    case T_WONDER:  return M.seen != 0;
    case T_FRIENDS: return npets() >= 2;
    case T_GLOOM:   return S.nights != NIGHTS_NONE;
    case T_HOME:    return guide_home(&hx, &hy, &hz);
    case T_PILLAR:  return M.awake;
    case T_SKY:     return M.day >= 3;
    case T_SEASON: {
        int n = photos_count(), season;
        if (S.seasons == SEASONS_OFF || n < 1) return false;
        int k = (int)(hash4((int)M.req_done, (int)M.day, 5, 401) % (uint32_t)n);
        if (!photo_pose(k, r->pose, &season)) return false;
        r->season = (uint8_t)season;
        return true;
    }
    default:        return true;
    }
}

/* A new idea for pet p: not one another pet has, not the last few; easy ones first. */
static void ask(int p, bool first)
{
    request_t *r = &M.req[p];
    memset(r, 0, sizeof *r);
    int t = T_SELFIE;
    if (!first) {
        int tier = 6 + M.req_done * 2;                    /* the first ideas are the easy ones (the list's order) */
        if (tier > NT) tier = NT;
        for (int tries = 0; tries < 40; tries++) {
            t = (int)(hash4((int)M.req_done * 7 + tries, p, (int)M.day, 402) % (uint32_t)tier);
            bool taken = false;
            for (int q = 0; q < MAX_PETS; q++) taken |= q != p && M.req[q].on && M.req[q].tpl == t;
            if (!taken && t != T_SELFIE && can_ask(t, r)) break;
            t = -1;
        }
        if (t < 0) return;
    }
    r->on = 1; r->tpl = (uint8_t)t; r->pet = (uint8_t)p;
    M.req_day = (uint16_t)M.day;
}

void requests_new_pet(int p) { if (pet_has(p) && M.mode != MODE_CREATIVE) ask(p, true); }

void requests_dawn(void)
{
    if (M.mode == MODE_CREATIVE) return;
    char nm[9], b[40];
    int told = 0, dose = alloc_ask_dose();                 /* how many may ask this morning (the allocator's dose) */
    for (int p = 0; p < MAX_PETS; p++) {
        if (!pet_has(p) || M.req[p].on) continue;
        if (dose-- <= 0) break;
        ask(p, false);
        if (!M.req[p].on || told++) continue;
        pet_name(&M.pets[p], nm);
        ui_fmt(b, sizeof b, "%s WANTS A PHOTO:", nm);     /* a wish, not a mission: said as one, and where to see them all */
        toast(b, text[M.req[p].tpl]);
        toast(HINT("D-PAD UP: THE CAMERA", "F: THE CAMERA"), "ALL ASKS: PAUSE > GOALS > PETS");
    }
}

int requests_open(void) { int n = 0; for (int p = 0; p < MAX_PETS; p++) n += M.req[p].on && pet_has(p); return n; }

void request_text(int i, char *b, int n)
{
    char nm[9];
    pet_name(&M.pets[M.req[i].pet], nm);
    if (M.req[i].tpl == T_SEASON) ui_fmt(b, n, "%s: THIS VIEW, NOT IN %s", nm, season_name[M.req[i].season]);
    else ui_fmt(b, n, "%s: %s", nm, text[M.req[i].tpl]);
}

const char *request_help(int i) { return help[M.req[i].tpl]; }

bool request_spot(int i, int *x, int *y, int *z)
{
    if (!M.req[i].on || M.req[i].tpl != T_SEASON) return false;
    *x = ffloor(M.req[i].pose[0]); *y = ffloor(M.req[i].pose[1] - 1.6f); *z = ffloor(M.req[i].pose[2]);
    return true;
}

/* ---------- is it in the photo? ---------- */

typedef struct { float x, y, z, yaw, pitch, f[3], r[3], u[3], th, tv; bool map; int16_t box[6]; } shot_t;
static shot_t sh;

static bool in_frame(float x, float y, float z, float far)
{
    if (sh.map) return x >= sh.box[0] && x < sh.box[3] && z >= sh.box[2] && z < sh.box[5] && y >= sh.box[1];
    float v[3] = {x - sh.x, y - sh.y, z - sh.z};
    float d = v[0] * sh.f[0] + v[1] * sh.f[1] + v[2] * sh.f[2];
    if (d < 0.3f || d > far) return false;
    float b = (v[0] * sh.r[0] + v[2] * sh.r[2]) / d, a = (v[0] * sh.u[0] + v[1] * sh.u[1] + v[2] * sh.u[2]) / d;
    if (b < -sh.th || b > sh.th || a < -sh.tv || a > sh.tv) return false;
    float len = 0.75f * (fabsf_(v[0]) + fabsf_(v[1]) + fabsf_(v[2]));   /* rough, then exact (no libm) */
    float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    for (int k = 0; k < 4 && len > 0; k++) len = 0.5f * (len + l2 / len);
    if (len < 0.01f) return true;
    return ray_free(sh.x, sh.y, sh.z, v[0] / len, v[1] / len, v[2] / len, len) >= len - 0.9f;   /* not behind a wall */
}

static const mob_t *pet_mob(int p)
{
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet == p + 1 && !mobs[i].dying) return &mobs[i];
    return 0;
}

static bool pet_seen(int p)
{
    const mob_t *m = pet_mob(p);
    return m && in_frame(m->x, m->y + 0.35f, m->z, (float)LK_MAX_DIST);
}

static bool met(const request_t *r)
{
    int p = r->pet, n = 0;
    const mob_t *m = pet_mob(p);
    float L = (float)LK_DAY_LEN;
    switch (r->tpl) {
    case T_FRIENDS:
        for (int q = 0; q < MAX_PETS; q++) n += pet_has(q) && pet_seen(q);
        return n >= 2;
    case T_WILD:
        for (int i = 0; i < MAX_MOBS; i++)
            if ((mobs[i].type == MOB_BOAR || mobs[i].type == MOB_BUNNY) && !mobs[i].pet && !mobs[i].dying &&
                in_frame(mobs[i].x, mobs[i].y + 0.3f, mobs[i].z, (float)LK_MAX_DIST)) return true;
        return false;
    case T_GLOOM:
        for (int i = 0; i < MAX_MOBS; i++) {
            const mob_t *g = &mobs[i];
            float dx = g->x - sh.x, dz = g->z - sh.z;
            if (g->type == MOB_GLOOM && !g->dying && dx * dx + dz * dz >= 36.0f && in_frame(g->x, g->y + 1.0f, g->z, (float)LK_MAX_DIST)) return true;
        }
        return false;
    case T_HOME: {
        int x, y, z;
        return guide_home(&x, &y, &z) && in_frame((float)x + 0.5f, (float)y + 0.3f, (float)z + 0.5f, 24.0f);
    }
    case T_PILLAR: {
        const pillar_t *pl;
        int np = wonders_pillars(&pl);
        if (sh.map || sh.f[1] < -0.2f) return false;
        for (int i = 0; i < np; i++) {
            float dx = (float)pl[i].x + 0.5f - sh.x, dz = (float)pl[i].z + 0.5f - sh.z;
            float d = dx * sh.f[0] + dz * sh.f[2];
            if (d > 4.0f && (dx * sh.r[0] + dz * sh.r[2]) / d >= -sh.th && (dx * sh.r[0] + dz * sh.r[2]) / d <= sh.th) return true;
        }
        return false;
    }
    case T_MAP: return sh.map;
    case T_SKY: return !sh.map && sh.y >= 50.0f;
    case T_SEASON: {                                       /* the same spot (3 blocks), the same way (25 degrees), another season */
        float dx = sh.x - r->pose[0], dy = sh.y - r->pose[1], dz = sh.z - r->pose[2];
        return !sh.map && season_now() != r->season && dx * dx + dz * dz <= 9.0f && dy * dy <= 9.0f &&
               fcos(sh.yaw - r->pose[3]) > 0.9f && fabsf_(sh.pitch - r->pose[4]) < 0.35f;
    }
    default: break;
    }
    if (!m || !pet_seen(p)) return false;                  /* the rest: the pet that asked, in the photo */
    int mx = ffloor(m->x), my = ffloor(m->y + 0.1f), mz = ffloor(m->z), under = get(mx, my - 1, mz), here = get(mx, my, mz);
    switch (r->tpl) {
    case T_SELFIE: {
        eye_t e;
        view_eye(&e);
        return e.me && in_frame(e.mx, e.my + 1.0f, e.mz, (float)LK_MAX_DIST);
    }
    case T_HAT:     return M.pets[p].hat != HAT_NONE;
    case T_SUNSET:  { float t = (float)M.tod, s = (float)night_start(); return t > s - L / 25 && t < s + L / 20; }
    case T_NIGHT:   return mood.night && sky_at(ffloor(sh.x), ffloor(sh.y), ffloor(sh.z)) == 0;
    case T_FLOWERS:
        for (int dz = -2; dz <= 2; dz++)
            for (int dx = -2; dx <= 2; dx++)
                for (int dy = -1; dy <= 1; dy++) { int b = get(mx + dx, my + dy, mz + dz); if (b >= FLOWER_R && b <= FLOWER_W) return true; }
        return false;
    case T_SWIM:    return here == WATER || get(mx, ffloor(m->y - 0.4f), mz) == WATER;
    case T_HIGH:    return m->y >= 40.0f;
    case T_SNOW:    return under == SNOW;
    case T_DESERT:  return under == SAND && desert_at(mx, mz);
    case T_CAVE:    return sky_at(mx, my + 1, mz) > SKY_R;
    case T_WONDER: {
        wonder_t w;
        if (!wonder_at(mx, mz, &w)) return false;
        float dx = (float)w.x - m->x, dz = (float)w.z - m->z;
        return dx * dx + dz * dz <= 16.0f * 16.0f;
    }
    default: return false;
    }
}

void requests_photo(void)
{
    if (M.mode == MODE_CREATIVE || !requests_open()) return;
    eye_t e;
    view_eye(&e);
    float cy = fcos(e.yaw), sy = fsin(e.yaw), cp = fcos(e.pitch), sp = fsin(e.pitch);
    sh.x = e.x; sh.y = e.y; sh.z = e.z; sh.yaw = e.yaw; sh.pitch = e.pitch; sh.th = e.th; sh.tv = e.th * (float)RH / (float)RW; sh.map = e.map;
    sh.f[0] = cy * cp; sh.f[1] = sp; sh.f[2] = sy * cp;
    sh.r[0] = -sy; sh.r[1] = 0; sh.r[2] = cy;
    sh.u[0] = -cy * sp; sh.u[1] = cp; sh.u[2] = -sy * sp;
    memcpy(sh.box, e.box, sizeof sh.box);
    for (int p = 0; p < MAX_PETS; p++) {
        request_t *r = &M.req[p];
        if (!r->on || !pet_has(r->pet) || !met(r)) continue;
        char nm[9], b[40];
        pet_name(&M.pets[r->pet], nm);
        ui_fmt(b, sizeof b, "%s LOVES IT!", nm);
        toast_now(b, r->tpl == T_SEASON ? "THE SAME VIEW, A NEW SEASON" : "A PHOTO TO KEEP");
        for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pet == r->pet + 1) mobs[i].love = 60;
        sfx(SFX_LOVE);
        r->on = 0;
        M.req_done++; SES.asked++; trail(TK_ASK, 0);
        pet_bond(r->pet, 4);
        break;                                             /* one at a time: each its own moment */
    }
}

/* ---------- what they found while you were away ----------
 * Handed over in the world, not only told: the pets with finds wait in front of you, 6-8 blocks
 * out, and one at a time runs in (the follow's own run; the owl flies), hearts, and each find goes
 * into the inventory as it arrives, in order. You keep playing: an action (A, B, X, Y, L, R) hands
 * over the rest at once, and so does a save. A sitting pet, or one with no clear spot in sight,
 * gives at once. The toast that sums it up comes at the end. */

#define FINDS_N (MAX_PETS * 3)
static struct { uint8_t pet, id, n; } fq[FINDS_N];         /* the finds, in the order handed over */
static loot_t fgot[12];                                    /* what went in, for the toast */
static uint8_t fn, fi, fng, fby;                           /* queued, handed over, kinds got, pets that gave (bits) */
static int frt, fgap;                                      /* frames the pet has run; the beat after a hand-over */
static uint8_t fly;                                        /* frames left of the gift in the air (0: none) */

static void find_give(int k)
{
    int id = fq[k].id, n = fq[k].n, left = inv_add(id, n);
    if (left == n) return;                                 /* no room: as before, that one is not had */
    fby |= (uint8_t)(1 << fq[k].pet);
    pet_bond(fq[k].pet, 1);
    int j = 0;
    while (j < fng && fgot[j].id != id) j++;
    if (j == fng) { if (fng == 12) return; fgot[j].id = (uint8_t)id; fgot[j].n = 0; fng++; }
    fgot[j].n = (uint8_t)(fgot[j].n + n - left);
}

/* Where a pet's walk found it: the toast tells a little of its day ("UNDER A TREE, BRAMBLE:"). */
static const char *find_where(int id)
{
    switch (id) {
    case I_APPLE: return "UNDER A TREE";
    case SAPLING: return "BY THE WOODS";
    case I_SEEDS: return "IN TALL GRASS";
    case I_COAL: case I_IRON: return "IN A ROCKY HOLE";
    case I_GEM:   return "ON A HIGH LEDGE";
    default:      return id >= FLOWER_R && id <= FLOWER_W ? "IN A MEADOW" : "ON ITS WALK";
    }
}

static void finds_done(void)
{
    fn = fi = 0;
    if (!fng) return;
    int finders = 0, first = -1;
    for (int p = 0; p < MAX_PETS; p++) if (fby >> p & 1) { finders++; if (first < 0) first = p; }
    char nm[9], a[40], b[40];                              /* one line for all of them: the welcome's budget is four */
    int len = 0;
    b[0] = 0;
    for (int k = 0; k < fng && len < 30; k++) len += ui_fmt(b + len, (int)sizeof b - len, "%s+%d %s", len ? " " : "", fgot[k].n, items[fgot[k].id].name);
    if (finders == 1) { pet_name(&M.pets[first], nm); ui_fmt(a, sizeof a, "%s, %s:", find_where(fgot[0].id), nm); }
    else ui_fmt(a, sizeof a, "YOUR PETS FOUND YOU:");
    toast(a, b);
    fng = fby = 0;
}

void requests_away(uint32_t days)
{
    finds_forget();
    if (M.mode == MODE_CREATIVE) return;
    if (!days) {                                           /* back the same day: nothing found, but each comes to say hello */
        int shown = 0;
        for (int p = 0; p < MAX_PETS; p++)
            if (pet_has(p) && !M.pets[p].sit && pet_place_ahead(p, shown)) { fq[fn].pet = (uint8_t)p; fq[fn].id = 0; fq[fn].n = 0; fn++; shown++; }
        frt = fgap = 0;
        return;
    }
    if (days > 3) days = 3;
    static const uint8_t boar[] = {I_APPLE, I_APPLE, SAPLING, I_SEEDS}, bunny[] = {FLOWER_R, FLOWER_Y, FLOWER_B, FLOWER_W, I_SEEDS},
                         owl[] = {I_COAL, I_COAL, I_IRON, I_IRON};
    int shown = 0;
    for (int p = 0; p < MAX_PETS; p++) {
        if (!pet_has(p)) continue;
        int first = fn;
        for (uint32_t d = 0; d < days; d++) {
            uint32_t h = hash4(p, (int)(M.last_today + d), (int)M.seed, 403);
            int t = M.pets[p].type, id = t == MOB_BOAR ? boar[h % 4] : t == MOB_BUNNY ? bunny[h % 5] : owl[h % 4];
            if (t == MOB_OWL && h % 12 == 0) id = I_GEM;
            if (season_now() == AUTUMN && t == MOB_BOAR && h % 3 == 0) id = I_APPLE;
            fq[fn].pet = (uint8_t)p; fq[fn].id = (uint8_t)id; fq[fn].n = (uint8_t)(id == I_GEM ? 1 : 1 + (int)((h >> 8) % 2));
            fn++;
        }
        if (!M.pets[p].sit && pet_place_ahead(p, shown)) { shown++; continue; }
        for (int k = first; k < fn; k++) find_give(k);    /* not to be seen coming: given now */
        fn = (uint8_t)first;
    }
    frt = fgap = 0;
    if (!fn) finds_done();
}

/* A frame of play: the pet whose turn it is runs in; near you, it hands over. */
void finds_step(uint16_t pressed)
{
    if (fi >= fn) return;
    if (pressed & (BTN_A | BTN_B | BTN_X | BTN_Y | BTN_L | BTN_R)) { finds_flush(); return; }
    if (fgap) { fgap--; return; }
    if (fly) {                                             /* the bits are in the air: it is yours when they get to you */
        if (--fly) return;
        sfx(SFX_PICKUP);
        find_give(fi++);
        fgap = fi < fn && fq[fi].pet == fq[fi - 1].pet ? TARGET_FPS * 2 / 5 : TARGET_FPS / 2;
        if (fi >= fn) finds_done();
        return;
    }
    int p = fq[fi].pet;
    mob_t *m = NULL;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type && mobs[i].pet == p + 1 && !mobs[i].dying) m = &mobs[i];
    if (m) {
        float dx = P.x - m->x, dz = P.z - m->z;
        if (dx * dx + dz * dz > 2.6f * 2.6f && ++frt < 6 * TARGET_FPS) { m->flee = 1; return; }   /* on its way, however near it waited (6 s at most) */
        m->love = 60;
        if (fi == 0 || fq[fi - 1].pet != p) sfx(SFX_LOVE);   /* hello, then what it brought */
        if (!fq[fi].n) {                                   /* only hello: a hop and a boop */
            m->vy = 0.2f; sfx_at(SFX_BOOP, m->x, m->y + 0.5f, m->z);
            fi++; fgap = TARGET_FPS / 2;
            if (fi >= fn) finds_done();
            frt = 0;
            return;
        }
        fx_gift(m->x, m->y + 0.6f, m->z, item_color(fq[fi].id));
        fly = 14;
    } else {
        if (fq[fi].n) sfx(SFX_PICKUP);
        find_give(fi++);
        fgap = fi < fn && fq[fi].pet == p ? TARGET_FPS * 2 / 5 : TARGET_FPS / 2;
        if (fi >= fn) finds_done();
    }
    frt = 0;
}

void finds_flush(void) { fly = 0; while (fi < fn) find_give(fi++); if (fn) finds_done(); }
void finds_forget(void) { fn = fi = fng = fby = fly = 0; }
int  finds_left(void) { return fn - fi; }
size_t requests_ram(void) { return sizeof fq + sizeof fgot + 4 + sizeof frt + sizeof fgap + sizeof fly; }
bool pet_waits(int p)                                      /* a pet with finds still to come, not its turn yet */
{
    if (fi >= fn || fq[fi].pet == p) return false;
    for (int k = fi; k < fn; k++) if (fq[k].pet == p) return true;
    return false;
}
