/*
 * siege.c - the storyteller (milestone 11, gap R: an opponent you can read).
 *
 * Each dawn, once a keep stands, the night's siege is announced: which keep, which kind, how many, and
 * the two kinds after it. The kinds come from a cycle of eight (Clash Royale's: each played goes out
 * until all eight have come, then a new order), so the rest of the round can be counted. A siege
 * comes at the keep with the fullest store outside any WATCH's light; a WATCH's keeps are never
 * besieged and never pay one (the trade is the player's). Beaten there, before dawn, it pays three
 * days of that keep's yield into its store. Not fought, it passes: nothing is lost, ever.
 *
 * Torches within SIEGE_CALM blocks of the keep's beacon calm one each, at most half (the vault rule),
 * so a swarm is cheap to calm and a king is not. The kinds differ only in numbers shown on the HUD.
 */
#include "lightkeep.h"

#define SIEGE_R    32                      /* blocks from the beacon: the siege comes while the player is this near */
#define SIEGE_CALM 6
#define SIEGE_PAY  3                       /* days of the keep's yield */

const siege_kind_t siege_kinds[NSIEGE] = {
    /* name      hp  speed dmg count (x the base) */
    {"GLOOM",    20, 10, 1, 2, 2},
    {"HULK",     40,  7, 1, 2, 2},
    {"DART",     10, 15, 1, 2, 2},
    {"SWARM",    10, 10, 1, 4, 2},
    {"BRUTE",    20, 10, 2, 2, 2},
    {"WISP",      5, 13, 1, 6, 2},
    {"WARDEN",   30,  9, 2, 1, 2},
    {"KING",     80,  8, 2, 1, 3},
};

static struct {
    uint32_t magic;
    uint8_t  order[NSIEGE], pos, round;    /* the cycle: this round's order, the next to come */
    uint8_t  on, keep, kind, n;            /* tonight's siege */
    uint8_t  killed, beaten, pad[2];       /* its kills; sieges beaten in all */
    uint32_t day;                          /* the day whose night it comes */
} SG;
#define SIEGE_MAGIC 0x53494731u            /* "SIG1" */

static bool here;                          /* last tick: the player was at the siege */
static int  calm_n;                        /* its Glooms calmed by torches (counted when it comes) */
static uint32_t hud_h;

static void shuffle(void)                  /* a new round: the eight in a new order (the world's seed, the round) */
{
    for (int i = 0; i < NSIEGE; i++) SG.order[i] = (uint8_t)i;
    for (int i = NSIEGE - 1; i > 0; i--) {
        int j = (int)(hash4((int)M.seed, SG.round, i, 97) % (uint32_t)(i + 1));
        uint8_t t = SG.order[i]; SG.order[i] = SG.order[j]; SG.order[j] = t;
    }
    SG.pos = 0;
    SG.round++;
}

int siege_next(int k) { return SG.order[(SG.pos + k) % NSIEGE]; }   /* (past the round's end: a guess the HUD does not show) */
int siege_left_in_round(void) { return NSIEGE - SG.pos; }

static int target(void)                    /* the fullest store outside a WATCH's light */
{
    int best = -1, bs = -1;
    for (int i = 0; i < MAX_KEEPS; i++) {
        const keep_t *k = keep_get(i);
        if (!k || keep_watched((float)k->x, (float)k->z)) continue;
        int s = 0;
        for (int r = 0; r < NKR; r++) s += k->store[r];
        if (s > bs) { bs = s; best = i; }
    }
    return best;
}

static int torches_by(const keep_t *k)
{
    int n = 0;
    for (int y = k->y - 3; y <= k->y + 3; y++)
        for (int z = k->z - SIEGE_CALM; z <= k->z + SIEGE_CALM; z++)
            for (int x = k->x - SIEGE_CALM; x <= k->x + SIEGE_CALM; x++) n += get(x, y, z) == TORCH;
    return n;
}

int siege_left(void)
{
    if (!SG.on) return 0;
    int l = SG.n - SG.killed - calm_n;
    return l > 0 ? l : 0;
}

void siege_dawn(void)
{
    if (M.mode == MODE_CREATIVE || S.nights == NIGHTS_NONE) { SG.on = 0; return; }
    if (SG.on && !SG.beaten) { toast("THE RAID PASSED", "NOTHING LOST"); tally_siege(TS_PASSED); }
    SG.on = 0; here = false; calm_n = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].pad3) mobs[i].pad3 = 0;
    int t = target();
    if (t < 0) return;
    if (SG.pos >= NSIEGE || !SG.round) shuffle();
    const siege_kind_t *s = &siege_kinds[SG.order[SG.pos]];
    SG.on = 1; SG.keep = (uint8_t)t; SG.kind = SG.order[SG.pos++]; SG.killed = 0; SG.beaten = 0; SG.day = M.day;
    int base = 2 + keeps_n() / 2;
    SG.n = (uint8_t)(s->mul * base / s->div);
    if (SG.n < 1) SG.n = 1;
    char a[48], b[48];
    const keep_t *k = keep_get(t);
    ui_fmt(a, sizeof a, "TONIGHT: %d %s%s AT YOUR %s", SG.n, s->name, SG.n == 1 ? "" : "S", keep_kind_name[k->kind]);
    if (SG.pos < NSIEGE) ui_fmt(b, sizeof b, "BEAT IT: +%d DAYS' WORTH. NEXT: %s", SIEGE_PAY, siege_kinds[siege_next(0)].name);
    else ui_fmt(b, sizeof b, "BEAT IT: +%d DAYS' WORTH. LAST OF THE 8", SIEGE_PAY);
    toast(a, b);
    tally_siege(TS_SET);
}

static bool open_at(int x, int y, int z) { return get(x, y, z) == AIR && get(x, y + 1, z) == AIR && (bflag[get(x, y - 1, z)] & F_SOLID); }

static void spawn_one(const keep_t *k, uint32_t f)
{
    int free_i = -1;
    for (int i = 0; i < MAX_MOBS; i++) if (!mobs[i].type) { free_i = i; break; }
    if (free_i < 0) return;
    for (int t = 0; t < 8; t++) {          /* a ring 10..16 blocks out, on the ground */
        uint32_t r = hash4((int)f, t, SG.kind, 98);
        float a = (float)(r & 1023) * (2 * PI_F / 1024), d = 10.0f + (float)((r >> 10) % 7);
        int x = ffloor((float)k->x + 0.5f + fcos(a) * d), z = ffloor((float)k->z + 0.5f + fsin(a) * d);
        if (!in_window(x, z)) continue;
        int y = colh_at(x, z);
        if (!open_at(x, y, z) || vault_room_in(x, y, z) >= 0) continue;
        const siege_kind_t *s = &siege_kinds[SG.kind];
        mob_t *m = &mobs[free_i];
        memset(m, 0, sizeof *m);
        m->type = MOB_GLOOM; m->hp = s->hp; m->pad2 = (uint8_t)(SG.kind + 1); m->pad3 = 1;
        m->x = (float)x + 0.5f; m->y = (float)y; m->z = (float)z + 0.5f;
        return;
    }
}

void siege_tick(uint32_t f)
{
    if (f % 6 || !SG.on || SG.beaten || M.mode == MODE_CREATIVE) return;
    const keep_t *k = keep_get(SG.keep);
    if (!k) { SG.on = 0; return; }
    float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
    bool at = mood.night && P.hp > 0 && dx * dx + dz * dz < (float)(SIEGE_R * SIEGE_R);
    if (at && !here) {                     /* it comes: the torches by the keep count now */
        calm_n = torches_by(k);
        if (calm_n > SG.n / 2) calm_n = SG.n / 2;
        sfx_at(SFX_GROWL, (float)k->x, (float)k->y + 1, (float)k->z);
        tally_siege(TS_CAME);
    }
    if (!at && here)                       /* gone: its Glooms are ordinary ones now */
        for (int i = 0; i < MAX_MOBS; i++) mobs[i].pad3 = 0;
    here = at;
    if (!at) return;
    int out = 0;
    for (int i = 0; i < MAX_MOBS; i++) out += mobs[i].type == MOB_GLOOM && mobs[i].pad3 && !mobs[i].dying;
    if (out < siege_left()) spawn_one(k, f);
}

void siege_killed(void)
{
    if (!SG.on || SG.beaten) return;
    SG.killed++;
    if (siege_left()) return;
    SG.beaten = 1;
    keep_add_days(SG.keep, SIEGE_PAY);
    tally_siege(TS_BEATEN);
    char a[48];
    ui_fmt(a, sizeof a, "RAID BEATEN: +%d DAYS' WORTH STORED", SIEGE_PAY);
    toast_now(a, NULL);
    sfx(SFX_OK);
}

/* Near the besieged keep (all day, and through the night): what comes, what calms it, what it pays. */
bool siege_hud(char l[3][48], int *col)
{
    hud_h = 0;
    if (!SG.on || M.mode == MODE_CREATIVE) return false;
    const keep_t *k = keep_get(SG.keep);
    if (!k) return false;
    float dx = (float)k->x + 0.5f - P.x, dz = (float)k->z + 0.5f - P.z;
    if (dx * dx + dz * dz >= (float)(SIEGE_R * SIEGE_R)) return false;
    const siege_kind_t *s = &siege_kinds[SG.kind];
    int calm = here ? calm_n : torches_by(k), left;
    if (calm > SG.n / 2) calm = SG.n / 2;
    left = SG.n - SG.killed - calm;
    if (left < 0) left = 0;
    if (SG.beaten) ui_fmt(l[0], 48, "RAID BEATEN");
    else ui_fmt(l[0], 48, "RAID %s: %d %s%s, HP %d SPEED %d%% HIT %d", here ? "NOW" : "TONIGHT", left, s->name, left == 1 ? "" : "S",
                s->hp, s->speed * 10, 3 * s->dmg);
    ui_fmt(l[1], 48, "TORCHES BY THE TOWN CALM %d OF %d", calm, SG.n / 2);
    if (SG.pos < NSIEGE) ui_fmt(l[2], 48, "PAYS %d DAYS. NEXT %s, %s (%d LEFT OF 8)", SIEGE_PAY, siege_kinds[siege_next(0)].name,
                                SG.pos + 1 < NSIEGE ? siege_kinds[siege_next(1)].name : "NEW ROUND", siege_left_in_round());
    else ui_fmt(l[2], 48, "PAYS %d DAYS. A NEW ROUND OF 8 NEXT", SIEGE_PAY);
    *col = !SG.beaten;
    hud_h = (uint32_t)left << 8 ^ (uint32_t)calm << 16 ^ (uint32_t)SG.beaten << 24 ^ (uint32_t)here << 25 ^ SG.kind;
    hud_h = hud_h * 2654435761u + 1u;
    return true;
}

uint32_t siege_sig(void) { char l[3][48]; int c; return siege_hud(l, &c) ? hud_h : 0; }
bool siege_on(int *keep, int *kind, int *n) { *keep = SG.keep; *kind = SG.kind; *n = SG.n; return SG.on && !SG.beaten; }

void siege_clear(void) { memset(&SG, 0, sizeof SG); here = false; calm_n = 0; hud_h = 0; }
bool siege_save(void) { SG.magic = SIEGE_MAGIC; return svc_save_write(&SG, sizeof SG); }
size_t siege_size(void) { return sizeof SG; }
void siege_load(bool there)
{
    if (!there || !svc_load_read(&SG, sizeof SG) || SG.magic != SIEGE_MAGIC || SG.kind >= NSIEGE || SG.pos > NSIEGE) memset(&SG, 0, sizeof SG);
    here = false; calm_n = 0; hud_h = 0;
}
size_t siege_ram(void) { return sizeof SG + sizeof here + sizeof calm_n + sizeof hud_h; }

/* ---------- the dark's rules (milestone 13, PLAN.md section 4): pure functions, no world ----------
 * A kind is its trait bits; a defence is the bit of the trait that gets past it. Each trait is beaten by one
 * defence: HULK by WATER, SWIMMER by LIGHT, SHADE by WALL. A raider passes if it has the trait that gets past
 * and none weak to the defence, so a mix takes every weakness of its parts; everyone passes OPEN. */
uint32_t dark_rand(uint32_t *s) { uint32_t x = *s ? *s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
float dark_unit(uint32_t *s) { return (float)(dark_rand(s) >> 8) / 16777216.0f; }

int dark_weak(int def) { return def == DEF_WALL ? TR_SHADE : def == DEF_WATER ? TR_HULK : def == DEF_LIGHT ? TR_SWIM : 0; }

bool dark_pass(int kind, int def) { return def == DEF_OPEN || ((kind & def) && !(kind & dark_weak(def))); }

int dark_eggs(int kind) { return 4 - (((kind & 1) + ((kind >> 1) & 1) + ((kind >> 2) & 1))); }

float dark_leak(const float mix[DK_KINDS], int def)
{
    float p = 0, t = 0;
    for (int k = 0; k < DK_KINDS; k++) { t += mix[k]; if (dark_pass(k, def)) p += mix[k]; }
    return t > 0 ? p / t : 0;
}

int dark_draw(const float nest[DK_KINDS], uint32_t *s)
{
    float t = 0;
    for (int k = 0; k < DK_KINDS; k++) t += nest[k];
    float x = dark_unit(s) * t;
    for (int k = 0; k < DK_KINDS; k++) if ((x -= nest[k]) < 0) return k;
    return DK_KINDS - 1;
}

void dark_lay(int kind, float born[DK_KINDS], uint32_t *s)
{
    for (int e = dark_eggs(kind); e > 0; e--) {
        int c = kind;
        if (dark_unit(s) < 1.0f / 16) c ^= 1 << (dark_rand(s) % 3);
        born[c] += 1;
    }
}

void dark_breed(float nest[DK_KINDS], const float born[DK_KINDS], float cap)
{
    float t = 0;
    for (int k = 0; k < DK_KINDS; k++) t += nest[k] = nest[k] * 1.25f + born[k];
    if (t > 0) for (int k = 0; k < DK_KINDS; k++) nest[k] *= cap / t;
}

void dark_drift(float nests[4][DK_KINDS])
{
    float o[4][DK_KINDS];
    memcpy(o, nests, sizeof o);
    for (int s = 0; s < 4; s++)
        for (int k = 0; k < DK_KINDS; k++) nests[s][k] = 0.95f * o[s][k] + 0.05f * o[(s + 1) & 3][k];
}

/* The dawn book: against the mouths best for what the player had seen (`seen`), luck is what this draw cost
 * those mouths beyond what they expect, choices what the player's own mouths cost beyond those. n raiders,
 * draw[i] the kind, trail[i] its trail; luck + choices = bites - expected. */
void dark_book(const float seen[4][DK_KINDS], const uint8_t *draw, const uint8_t *trail, int n,
               const int *defs, int ndefs, int bites, float *luck, float *choices)
{
    int best[4], per[4] = { 0 };
    float expect = 0;
    for (int i = 0; i < n; i++) per[trail[i] & 3]++;
    for (int s = 0; s < 4; s++) {
        best[s] = defs[0];
        for (int d = 1; d < ndefs; d++) if (dark_leak(seen[s], defs[d]) < dark_leak(seen[s], best[s])) best[s] = defs[d];
        expect += per[s] * dark_leak(seen[s], best[s]);
    }
    int at_best = 0;
    for (int i = 0; i < n; i++) at_best += dark_pass(draw[i], best[trail[i] & 3]);
    *luck = at_best - expect;
    *choices = (float)(bites - at_best);
}
