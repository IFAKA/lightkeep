/*
 * fish.c - fish and fishing (ALIVE.md step 10): fish live in the water from its own conditions, and catching one is a
 * skill. No fixed kinds: a fish is a size (gene 0..255, 20 g .. 10 kg), bigger in deeper water (Heincke's law). How
 * many bite at a spot, per 256 of a usual spot's (deep, open water, the warmth's best, by day: one bite in FISH_BASE_S):
 *
 *   depth     one block a quarter, two 0.7 (the small and few live in the shallows)
 *   cover     a tree's crown over the water or a log in it 1.9 (woody cover held 1.9 times the trout: Fausch 1995),
 *             a bank's edge 1.3
 *   warmth    the water's (0.7 of the air's swing round its year: Mohseni 1998): best within 4 C of the place's own best (its year's mean + 6 C,
 *             14..26 C), a quarter 12 C colder, a fifth 10 C warmer (trout feed most at 10-18 C, sluggish under, stressed over)
 *   the hour  dawn and dusk a sixth more (walleye anglers did 10-15% better then: the Escanaba creel)
 *   fished    a spot fished out at half till the next day; one scared at a quarter for 40 s
 *
 * Rises show where fish are before any text: rings on the water as many as the spot holds, four times the day's at
 * dusk (the evening rise: insects hatch most then), twice at dawn; none in rain or under 8 C. A big one jumps. Not
 * pressure (no clear effect), nor the moon (a small one next to the light: Shaw et al. 2021).
 *
 * The line: a cast flies where you aim (up to FISH_CAST); a fish nibbles 0 to 3 times (the bob dips), then takes (the
 * bob goes under, a plunk): strike then, in half a second to a second; too soon scares it off, too late it is gone.
 * Hooked, the fish runs and rests by its body: a run's pull grows with its mass^2/3, its speed with its length, its
 * runs last as long as its stamina (fish burst at ~10 lengths a second for under 20 s: Videler & Wardle 1991). Reel
 * while it rests; reeling against a run snaps the line, slack line lets it throw the hook; a turn of your view to the
 * side away from its run tires it faster (side pressure). Brought to your feet tired, it is yours.
 */
#include <math.h>
#include <string.h>
#include "lightkeep.h"

static int iab(int v) { return v < 0 ? -v : v; }   /* (the board links no libc abs) */

#define RING_T   48                        /* frames a ring is seen */
#define REEL     0.12f                     /* blocks of line a frame reeling */
#define DRAG     0.55f                     /* the line's pull while it pays out (of what breaks it) */
#define COVER_K  486
#define BANK_K   333

typedef struct { float x, z; uint8_t y, t, big, pad; } ring_t;
static ring_t ring[FISH_RINGS];
static struct {
    float bx, by, bz, ox, oy, oz;          /* the bob; a cast's start */
    float fx, fz, head, line, ten, stam;   /* the fish on; its heading; line out; its tension; stamina 0..1 */
    uint16_t t, n, next, phase;            /* frames in the state; a cast's flight; to the next nibble; left of a run or rest */
    uint8_t st, gene, nib, dip, take, run, over, slack, jump, top, reel, lean;
} F;
static struct { int16_t x, z; uint16_t day; } fished[4];   /* day: the game day + 1 (0 none) */
static int16_t spook_x, spook_z;
static uint16_t spook_t;
static uint32_t now;
static uint8_t told;                       /* the answers given this visit */
int fish_caught, fish_lost;
uint16_t fish_best_g, fish_count;

size_t fish_ram(void) { return sizeof ring + sizeof F + sizeof fished + sizeof spook_x * 2 + sizeof spook_t + sizeof now + sizeof told + sizeof fish_caught * 2 + sizeof fish_best_g * 2; }
static void calm(void) { memset(ring, 0, sizeof ring); memset(&F, 0, sizeof F); memset(fished, 0, sizeof fished); spook_t = 0; told = 0; }
void fish_clear(void) { calm(); fish_best_g = fish_count = 0; }
size_t fish_size(void) { return 4; }
bool fish_save(void) { uint16_t t[2] = {fish_best_g, fish_count}; return svc_save_write(t, sizeof t); }
void fish_load(bool there)
{
    uint16_t t[2] = {0, 0};
    calm();
    if (!there || !svc_load_read(t, sizeof t)) t[0] = t[1] = 0;
    fish_best_g = t[0]; fish_count = t[1];
}

static float surf(float x, int top, float z) { return (float)top + (float)water_h16(ffloor(x), top, ffloor(z)) / 16; }   /* the water's face */
static float fsurf(void) { return surf(F.fx, F.top, F.fz); }
static uint32_t roll(int salt) { return hash4((int)now, salt, F.gene, 991); }
float fish_kg(int gene) { return 0.02f * powf(10, 2.7f * (float)gene / 255); }
int fish_gene(int d, uint32_t h)          /* a fish at depth d: 40 + 25 a block (to 6) give or take 60 */
{
    int g = 40 + 25 * (d < 6 ? d : 6) + (int)(h % 121) - 60;
    return g < 0 ? 0 : g > 255 ? 255 : g;
}
static float len_m(float kg) { return cbrtf(kg * 100000) * 0.01f; }   /* a fish's length: W = 0.01 L^3 (g, cm) */

/* ---------- the water ---------- */

int fish_depth(int x, int z, int *top)
{
    if (!in_window(x, z)) return 0;
    int y = colh_at(x, z), b = get(x, y, z);
    if (b == WATER) while (y < WH - 2 && get(x, y + 1, z) == WATER) y++;   /* the bed is the top opaque block */
    else {                                 /* a crown or a log over the water: down through them */
        for (y--; y > 0; y--) {
            b = get(x, y, z);
            if (b == WATER || b == ICE) break;
            if (b != AIR && b != LEAVES && b != LOG && b != LOG_X && b != LOG_Z) return 0;
        }
        if (y <= 0 || b != WATER) return 0;
    }
    if (get(x, y + 1, z) == ICE) return 0;
    int d = 0;
    while (d < 8 && y - d > 0 && get(x, y - d, z) == WATER) d++;
    *top = y;
    return d;
}

static bool cover_b(int b) { return b == LEAVES || b == LOG || b == LOG_X || b == LOG_Z; }
static int cover_k(int x, int y, int z)
{
    bool bank = false;
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            for (int h = 0; h <= 4; h++) if (cover_b(get(x + dx, y + h, z + dz))) return COVER_K;
            int b = get(x + dx, y, z + dz);
            if (b != WATER && (bflag[b] & F_SOLID)) bank = true;
        }
    return bank ? BANK_K : 256;
}

static int water_t(int x, int z)           /* water swings 0.7 of the air's year round the year's mean, not under 0 C
                                              (streams follow the air at a slope of about 0.7: Mohseni 1998) */
{
    int m = climate_at(x, z).t, t = m + (season_temp(x, z) - m) * 7 / 10;
    return t < T_FREEZE ? T_FREEZE : t;
}

static int temp_k(int x, int z)            /* how lively the water's warmth makes them, per 256 */
{
    int t = water_t(x, z), opt = climate_at(x, z).t + 6 * DEG;
    if (opt < T_FREEZE + 14 * DEG) opt = T_FREEZE + 14 * DEG;
    if (opt > T_FREEZE + 26 * DEG) opt = T_FREEZE + 26 * DEG;
    int d = t - opt;
    if (iab(d) <= 4 * DEG) return 256;
    if (d > 0) return d >= 10 * DEG ? 51 : 256 - 205 * (d - 4 * DEG) / (6 * DEG);
    if (d >= -12 * DEG) return 64 + 192 * (d + 12 * DEG) / (8 * DEG);
    int c = t - (T_FREEZE + DEG), span = opt - 12 * DEG - (T_FREEZE + DEG);   /* toward near nothing at 1 C */
    return c <= 0 || span <= 0 ? 13 : 13 + 51 * c / span;
}

static int bite_hour(void)                 /* dawn and dusk, an hour and a half either side: a sixth more */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    return t < h * 3 / 2 || (t >= set - h * 3 / 2 && t < set + h * 3 / 2) || t >= LK_DAY_LEN - h * 3 / 2 ? 294 : 256;
}

int fish_rise_k(void)                      /* the evening rise four times the day's, the dawn's twice, the night's 1.5 */
{
    int t = (int)M.tod, set = night_start(), h = set / 13;
    if (t >= set - 2 * h && t < set + h) return 1024;
    if (t < 2 * h || t >= LK_DAY_LEN - h) return 512;
    return t >= set ? 384 : 256;
}

static int spot_k(int x, int z, int *top, int *d)   /* the fish a spot holds, per 256 of a usual one's (not the hour) */
{
    *d = fish_depth(x, z, top);
    if (!*d) return 0;
    int r = *d == 1 ? 64 : *d == 2 ? 179 : 256;
    r = r * cover_k(x, *top, z) >> 8;
    r = r * temp_k(x, z) >> 8;
    for (int k = 0; k < 4; k++)
        if (fished[k].day == (uint16_t)(M.day + 1) && iab(fished[k].x - x) <= 3 && iab(fished[k].z - z) <= 3) r >>= 1;
    if (spook_t && iab(spook_x - x) <= 4 && iab(spook_z - z) <= 4) r >>= 2;
    return r;
}

int fish_rate(int x, int z) { int top, d, r = spot_k(x, z, &top, &d); return r * bite_hour() >> 8; }

/* ---------- what shows ---------- */

static void add_ring(float x, float z, int y, int big)
{
    int k = 0;
    for (int i = 1; i < FISH_RINGS; i++) if (ring[i].t < ring[k].t) k = i;   /* a free one or the oldest */
    ring[k] = (ring_t){x, z, (uint8_t)y, RING_T, (uint8_t)big, 0};
}
void fish_ring_at(float x, float z, int big) { int top; if (fish_depth(ffloor(x), ffloor(z), &top)) add_ring(x, z, top, big); }

static void rises(void)                    /* every 20 frames: a column near you, a ring as often as the spot holds fish */
{
    uint32_t h = roll(1);
    float a = (float)(h & 1023) * (6.2832f / 1024), r = (float)(3 + (h >> 10) % 14);
    int x = ffloor(P.x + fcos(a) * r), z = ffloor(P.z + fsin(a) * r), top, d;
    int k = spot_k(x, z, &top, &d);
    if (!k || water_t(x, z) < T_FREEZE + 8 * DEG || climate_weather_at(x, z)) return;
    float p = (float)k * (float)fish_rise_k() * (0.15f / 65536);
    if ((float)(h >> 16 & 1023) >= p * 1024) return;
    int gene = fish_gene(d, roll(2));
    float fx = (float)x + 0.2f + (float)(h >> 26 & 7) * 0.08f, fz = (float)z + 0.2f + (float)(h >> 29) * 0.08f;
    add_ring(fx, fz, top, gene > 150);
    if (gene > 150) fx_splash(fx, surf(fx, top, fz), fz);
    sfx_at_pitch(SFX_PLIP, gene > 150 ? -7 : 0, fx, (float)top + 1, fz);
    food_sign_at(x, top + 1, z);   /* hungry: the rise glints as food does */
}

bool fish_see(int i, fish_see_t *o)
{
    if (i < FISH_RINGS) {
        const ring_t *g = &ring[i];
        if (!g->t) return false;
        *o = (fish_see_t){g->x, surf(g->x, g->y, g->z) + 0.02f, g->z, (0.3f + (float)(RING_T - g->t) * 0.035f) * (g->big ? 1.6f : 1), FV_RING, g->t};
        return true;
    }
    if (i == FISH_RINGS) {
        if (F.st != FS_FLY && F.st != FS_WAIT && F.st != FS_NIB) return false;
        int look = F.take ? 2 : F.dip ? 1 : 0;
        *o = (fish_see_t){F.bx, F.by - (look == 1 ? 0.08f : 0), F.bz, 0.2f, FV_BOB, (uint8_t)look};
        float ex = F.bx - P.x, ez = F.bz - P.z;
        return look != 2 && ex * ex + ez * ez > 2.5f * 2.5f;   /* (not seen leaving the rod: at the eye it fills the view) */
    }
    if (F.st != FS_HOOK) return false;
    float L = len_m(fish_kg(F.gene)) * 1.6f;
    if (L < 0.35f) L = 0.35f;
    if (F.jump) {
        float s = (float)F.jump * (PI_F / 20);
        *o = (fish_see_t){F.fx, fsurf() + 0.2f + fsin(s) * (0.5f + L * 0.5f), F.fz, L, FV_FISH, F.jump};
    } else *o = (fish_see_t){F.fx, fsurf() + 0.01f, F.fz, L, FV_SHADOW, F.run};
    return true;
}

bool fish_line(float *x, float *y, float *z, float *ten, float *slack)
{
    if (F.st == FS_IDLE) return false;
    if (F.st == FS_HOOK) {
        float ex = F.fx - P.x, ez = F.fz - P.z, d = sqrtf(ex * ex + ez * ez);
        *x = F.fx; *y = fsurf() + 0.02f; *z = F.fz; *ten = F.ten; *slack = F.line - d > 0 ? F.line - d : 0;
    } else { *x = F.bx; *y = F.by; *z = F.bz; *ten = 0; *slack = F.st == FS_FLY ? 0 : 0.6f; }
    return true;
}

void fish_info(fish_info_t *o)
{
    *o = (fish_info_t){F.st, F.gene, F.take, F.dip, F.run, F.nib, F.fx, F.fz, F.line, F.ten, F.stam, fcos(F.head), fsin(F.head)};
}

uint32_t fish_sig(void)
{
    uint32_t h = F.st;
    for (int i = 0; i < FISH_RINGS; i++) if (ring[i].t) { uint32_t b; memcpy(&b, &ring[i].x, 4); h = (h ^ b ^ ring[i].t) * 16777619u; }
    if (F.st) {
        const float v[5] = {F.bx, F.by, F.bz, F.fx, F.fz};
        for (int i = 0; i < 5; i++) { uint32_t b; memcpy(&b, &v[i], 4); h = (h ^ b) * 16777619u; }
        h = (h ^ (uint32_t)(F.dip != 0) ^ (uint32_t)(F.take != 0) << 1 ^ (uint32_t)F.jump << 2 ^ (uint32_t)(int)(F.ten * 16) << 8 ^ (uint32_t)(int)(F.line * 8) << 14) * 16777619u;
    }
    return h;
}

/* ---------- the line ---------- */

static void line_in(int why)               /* the line comes in (why: a trail's, -1 none) */
{
    if (why >= 0) trail(TK_FISH, why | (F.gene >> 5) << 3);
    F.st = FS_IDLE; F.take = F.dip = F.nib = 0; F.ten = 0;
}

static void spook(void)
{
    spook_x = (int16_t)ffloor(F.bx); spook_z = (int16_t)ffloor(F.bz); spook_t = 40 * 30;
    add_ring(F.bx, F.bz, ffloor(F.by), 0);
}

static void answer(int bit, const char *a, const char *b)   /* once a visit */
{
    if (told >> bit & 1) return;
    told |= (uint8_t)(1 << bit);
    toast_now(a, b);
}

static void hook(void)
{
    F.st = FS_HOOK; F.t = 0; F.fx = F.bx; F.fz = F.bz;
    float ex = F.fx - P.x, ez = F.fz - P.z;
    F.line = sqrtf(ex * ex + ez * ez) + 0.5f; F.stam = 1; F.run = 1; F.phase = 30; F.take = F.dip = 0;
    F.head = atan2f(ez, ex); F.over = F.slack = F.jump = 0;
    P.swing_t = 10;
    sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz);
    fx_splash(F.fx, fsurf(), F.fz);
    trail(TK_FISH, 3 | (F.gene >> 5) << 3);
}

void fish_hook_at(float x, float z, int gene)
{
    int top;
    if (!fish_depth(ffloor(x), ffloor(z), &top)) return;
    F.bx = x; F.bz = z; F.by = surf(x, top, z) + 0.04f; F.top = (uint8_t)top; F.gene = (uint8_t)gene;
    hook();
}

bool fish_hooked(void) { return F.st == FS_HOOK; }
bool fish_waiting(void) { return F.st == FS_WAIT || F.st == FS_NIB; }

bool fish_use(bool pressed, bool held, bool usable)
{
    switch (F.st) {
    case FS_IDLE: {
        if (!pressed) return false;
        hit_t h;
        pick_wet((float)FISH_CAST, &h);
        int top;
        if (h.b != WATER || !fish_depth(h.x, h.z, &top)) {
            if (!usable) answer(0, "NO WATER IN REACH", NULL);   /* answer */
            return false;
        }
        F.ox = P.x + fcos(P.yaw) * 0.6f; F.oy = P.y + 1.6f; F.oz = P.z + fsin(P.yaw) * 0.6f;
        F.fx = (float)h.x + 0.5f; F.fz = (float)h.z + 0.5f; F.top = (uint8_t)top;
        float ex = F.fx - F.ox, ez = F.fz - F.oz;
        F.n = (uint16_t)(8 + (int)(sqrtf(ex * ex + ez * ez) * 0.6f));
        F.bx = F.ox; F.by = F.oy; F.bz = F.oz;
        F.st = FS_FLY; F.t = 0; F.gene = 0;
        P.swing_t = 10;
        sfx(SFX_CAST);
        trail(TK_FISH, 0);
        return true;
    }
    case FS_FLY: return true;
    case FS_WAIT:
        if (pressed) { line_in(-1); sfx_pitch(SFX_REEL, 3); }
        return true;
    case FS_NIB:
        if (!pressed) return true;
        if (F.take) { hook(); return true; }   /* struck on the take: hooked */
        spook();                           /* struck at a nibble: it flees */
        line_in(1);
        answer(1, "TOO SOON", "WAIT TILL IT GOES UNDER");   /* answer */
        return true;
    case FS_HOOK:
        F.reel = held;
        return true;
    }
    return false;
}

int fish_keep(int gene, uint32_t r)       /* 1 + a fish per kg (at most 4), times wild_food_k as a boar's meat */
{
    int n = 1 + (int)fish_kg(gene);
    if (n > 4) n = 4;
    return (n * wild_food_k(food_stock()) + (int)(r & 255)) >> 8;
}

static void landed(void)
{
    float kg = fish_kg(F.gene);
    int g = (int)(kg * 1000), kept = fish_keep(F.gene, roll(9));
    bool best = g > fish_best_g;
    if (best) fish_best_g = (uint16_t)(g > 65535 ? 65535 : g);
    if (fish_count < 65535) fish_count++;
    fish_caught++;
    char a[24], b[24];
    if (g < 1000) ui_fmt(a, sizeof a, "A FISH, %d G", g); else ui_fmt(a, sizeof a, "A FISH, %d.%d KG", g / 1000, g % 1000 / 100);
    if (kept) {
        inv_add(I_RAW_FISH, kept);
        food_got(FS_FISH);
        if (best) ui_fmt(b, sizeof b, "YOUR BEST YET"); else if (fish_best_g >= 1000) ui_fmt(b, sizeof b, "BEST %d.%d KG", fish_best_g / 1000, fish_best_g % 1000 / 100);
        else ui_fmt(b, sizeof b, "BEST %d G", fish_best_g);
        toast(a, b);
        sfx(SFX_PICKUP);
    } else toast(a, "LET GO: FOOD ENOUGH");   /* answer: the wild food rule */
    for (int k = 3; k > 0; k--) fished[k] = fished[k - 1];
    fished[0].x = (int16_t)ffloor(F.fx); fished[0].z = (int16_t)ffloor(F.fz); fished[0].day = (uint16_t)(M.day + 1);
    fx_splash(P.x, P.y + 0.5f, P.z);
    tool_wear(1);
    line_in(6);
}

static void lost(int why)                  /* 4 snapped, 5 the hook thrown */
{
    fish_lost++;
    spook_x = (int16_t)ffloor(F.fx); spook_z = (int16_t)ffloor(F.fz); spook_t = 40 * 30;
    if (why == 4) { sfx(SFX_SNAP); tool_wear(4); }
    else sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz);
    fx_splash(F.fx, fsurf(), F.fz);
    line_in(why);
}

static void new_phase(float ux, float uz)  /* a run or a rest: by its stamina */
{
    uint32_t h = roll(5);
    float kg = fish_kg(F.gene);
    if (F.run || F.stam < 0.08f) { F.run = 0; F.phase = (uint16_t)(30 + h % 45); return; }
    F.run = 1; F.phase = (uint16_t)(45 + (h >> 8) % 75); F.t = 0;
    float out = atan2f(uz, ux), sw = ((float)(h >> 16 & 255) / 255 - 0.5f);
    F.head = h >> 24 & 7 ? out + sw * 3.5f : out + PI_F + sw * 1.4f;   /* most away or across, one in five toward you */
    if (kg < 1.5f && !(h >> 27 & 3)) { F.jump = 20; fx_splash(F.fx, fsurf(), F.fz); sfx_at(SFX_SPLASH, F.fx, fsurf(), F.fz); }
}

static void fight(void)
{
    const float dt = 1.0f / 30;
    float kg = fish_kg(F.gene), L = len_m(kg);
    float ex = F.fx - P.x, ez = F.fz - P.z, d = sqrtf(ex * ex + ez * ez) + 1e-4f, ux = ex / d, uz = ez / d;
    if (F.phase) F.phase--; else new_phase(ux, uz);
    F.t++;
    if (F.jump) F.jump--;
    float ramp = F.run ? (F.t < 8 ? (float)F.t / 8 : 1) : 0.1f;
    float pow_ = 0.572f * powf(kg, 0.6667f) * (0.4f + 0.6f * F.stam);
    float hx = fcos(F.head), hz = fsin(F.head);
    float sp = F.run ? fminf(6 * L, 3.5f) * (0.4f + 0.6f * F.stam) * ramp : 0.2f;
    /* side pressure: your view turned away from the run's side */
    float lat = hx * -uz + hz * ux, off = P.yaw - atan2f(uz, ux);
    while (off > PI_F) off -= 2 * PI_F;
    while (off < -PI_F) off += 2 * PI_F;
    F.lean = F.run && fabsf(lat) > 0.3f && lat * off < 0 && fabsf(off) > 0.21f && fabsf(off) < 1.05f;
    if (F.lean) { F.head -= (lat > 0 ? 1 : -1) * 0.03f; if (F.phase) F.phase--; }   /* turned, the run ends sooner */
    float nx = F.fx + hx * sp * dt, nz = F.fz + hz * sp * dt;
    int top;
    if (fish_depth(ffloor(nx), ffloor(nz), &top) && top == F.top) { F.fx = nx; F.fz = nz; }
    else if (F.run) F.head += 1.6f;                     /* the bank: it turns along it */
    ex = F.fx - P.x; ez = F.fz - P.z; d = sqrtf(ex * ex + ez * ez) + 1e-4f;
    float oc = (hx * ex + hz * ez) / d, pull = pow_ * ramp * (oc > 0 ? oc : 0), T = 0;
    if (F.reel) {
        F.line -= REEL * (1 - fminf(pull / 1.2f, 0.9f));
        if (F.line < 0.5f) F.line = 0.5f;
        if (d > F.line) T = pull + 0.35f;
    } else if (d > F.line) {
        if (pull > DRAG) { F.line = d; T = DRAG; if (!(F.t & 3)) sfx_pitch(SFX_REEL, -2); }
        else T = pull > 0.05f ? pull : 0.05f;
    }
    if (d > F.line) { F.fx = P.x + ex / d * F.line; F.fz = P.z + ez / d * F.line; }   /* held on the line, or towed in */
    if (F.lean) T *= 0.85f;
    F.ten = T;
    float E = 4 + 8 * cbrtf(kg);           /* seconds of runs in it */
    if (F.run) F.stam -= dt / E * (1 + T) * (F.lean ? 1.8f : 1);
    else F.stam += dt * (F.reel && T > 0 ? -0.2f / E : 0.01f);
    if (F.stam < 0) F.stam = 0;
    if (F.stam > 1) F.stam = 1;
    if (F.reel && T > 0 && !(F.t & 3)) sfx_pitch(SFX_REEL, (int)(T * 12) - 4);
    if (T >= 1) { if (++F.over >= 6) { lost(4); return; } } else F.over = 0;
    if (F.line > FISH_LINE) { lost(4); return; }
    if (d < F.line - 0.5f && T < 0.03f) { if (++F.slack > 40 && F.stam > 0.15f) { lost(5); return; } } else F.slack = 0;
    if (F.line <= 1.6f) {
        if (F.stam < 0.35f || kg < 0.25f) { landed(); return; }
        F.line = 2.5f; F.run = 1; F.t = 0; F.phase = (uint16_t)(45 + roll(8) % 45);   /* fresh at your feet: off again, away */
        F.head = atan2f(uz, ux);
    }
}

void fish_tick(uint32_t frame, bool rod)
{
    (void)frame;
    now++;
    if (spook_t) spook_t--;
    for (int i = 0; i < FISH_RINGS; i++) if (ring[i].t) ring[i].t--;
    if (now % 20 == 0) rises();
    if (F.st == FS_IDLE) return;
    if (!rod) { if (F.st == FS_HOOK) lost(5); else line_in(-1); return; }
    float ex = F.bx - P.x, ez = F.bz - P.z;
    switch (F.st) {
    case FS_FLY: {
        F.t++;
        float s = (float)F.t / F.n, tx = F.fx, tz = F.fz, ty = fsurf() + 0.04f;
        F.bx = F.ox + (tx - F.ox) * s; F.bz = F.oz + (tz - F.oz) * s;
        F.by = F.oy + (ty - F.oy) * s + 4 * s * (1 - s) * (float)F.n * 0.08f;
        if (F.t >= F.n) {
            F.bx = tx; F.by = ty; F.bz = tz; F.st = FS_WAIT; F.t = 0;
            add_ring(tx, tz, F.top, 0);
            sfx_at_pitch(SFX_PLIP, -5, tx, ty, tz);
        }
        break;
    }
    case FS_WAIT:
        if (ex * ex + ez * ez > (FISH_CAST + 6) * (FISH_CAST + 6)) { line_in(-1); break; }
        if (now % 30) break;
        {
            int r = fish_rate(ffloor(F.bx), ffloor(F.bz)), top, d = fish_depth(ffloor(F.bx), ffloor(F.bz), &top);
            uint32_t h = roll(3);
            if ((float)(h & 65535) >= (float)r * (65536.0f / 256 / FISH_BASE_S)) break;
            F.gene = (uint8_t)fish_gene(d, h >> 16);
            F.nib = (uint8_t)(roll(4) % 4); F.next = (uint16_t)(20 + roll(6) % 30);
            F.st = FS_NIB; F.take = F.dip = 0;
        }
        break;
    case FS_NIB:
        if (F.dip) F.dip--;
        if (F.take) {
            if (--F.take == 0) {                         /* too late: it let go */
                fish_lost++;
                line_in(2); F.st = FS_WAIT;
                answer(2, "TOO LATE", "STRIKE AS IT GOES UNDER");   /* answer */
            }
            break;
        }
        if (--F.next) break;
        if (F.nib) {                                     /* a nibble: the bob dips */
            F.nib--; F.dip = 6; F.next = (uint16_t)(25 + roll(7) % 26);
            add_ring(F.bx, F.bz, F.top, 0);
            sfx_at_pitch(SFX_PLIP, 4, F.bx, F.by, F.bz);
        } else {                                         /* the take: under */
            F.take = F.dip = (uint8_t)(15 + F.gene / 16);
            add_ring(F.bx, F.bz, F.top, 1);
            sfx_at(SFX_PLUNK, F.bx, F.by, F.bz);
        }
        break;
    case FS_HOOK:
        fight();
        F.reel = 0;
        break;
    }
}
