/* lands.c: a lit light wakes its land (milestone 9, HISTORY.md).
 *
 * The grass within LR blocks of a lit wonder's light, in the wonder's own cell,
 * is its land. Over the days after lighting, blooms come up on it, more each
 * day, full by LGROW days; crops and saplings there grow twice as fast, and
 * bunnies and boars come to it. Blooms are not edits: whether a grass column has
 * one is a pure function of the seed, the column and its land's stage, applied
 * when the column is generated (none where the player changed the grass, so a
 * dug column never has one floating; picking one is an ordinary edit). The stage
 * needs the day the light was lit, but a land is full after LGROW days, so only
 * the lights lit since need a date: a table of LDATES, saved after the guide.
 * Days are real days (the clock); with no clock, the game's own days. A photo
 * shows its lands as of the day it was taken (lands_asof). */
#include "lightkeep.h"

#define LR      24                         /* a land's reach from its light */
#define LGROW   7                          /* days from lighting to full bloom */
#define LDENS   10                         /* of 64 grass columns in a full land, this many bloom */
#define LDATES  16
#define LANDS_MAGIC 0x31444e4cu            /* "LND1" */

typedef struct { int16_t cx, cz; uint16_t rday, gday; } ldate_t;   /* the light's cell; lit on (real, game) day */
static struct { uint32_t magic, n; ldate_t d[LDATES]; } LD;
static bool     asof_on;
static uint32_t asof_r, asof_g;            /* a photo's days */
static uint32_t grow_sig;                  /* the stages the loaded columns were made at */
static bool     synced;                    /* grow_sig is theirs (a world just put in: not yet) */

/* The bloom's four looks (render.c's bloom_rgb), by the wonder's kind: island and tower sky, geode and ruin
 * deep, tree and temple sun, the frost shrine frost. */
static const uint8_t look_of[NWK] = {0, 1, 1, 2, 2, 3, 0};
const char *const land_name[NWK] = {"AN ISLAND OF FLOWERS", "A ROCK OF FLOWERS", "A RUIN OF FLOWERS", "A TREE OF FLOWERS",
                                    "A TEMPLE OF FLOWERS", "A PALACE OF FLOWERS", "A TOWER OF FLOWERS"};

static uint32_t rnow(void) { return asof_on ? asof_r : svc_today(); }
static uint32_t gnow(void) { return asof_on ? asof_g : M.day; }

static int age(const ldate_t *d)           /* days since its light was lit */
{
    uint32_t r = rnow();
    int a = r && d->rday ? (int)(r - d->rday) : (int)(gnow() - d->gday);
    return a < 0 ? 0 : a;
}

/* 0 (lit today) .. LGROW (full); -1: not a land (no wonder, not lit). */
static int stage_of(const wonder_t *w)
{
    if (!wonder_lit(w)) return -1;
    for (uint32_t i = 0; i < LD.n; i++)
        if (LD.d[i].cx == w->cx && LD.d[i].cz == w->cz) { int a = age(&LD.d[i]); return a > LGROW ? LGROW : a; }
    return LGROW;
}

static bool in_reach(const wonder_t *w, int x, int z) { int dx = x - w->x, dz = z - w->z; return dx * dx + dz * dz <= LR * LR; }

int land_stage(int x, int z)
{
    wonder_t w;
    if (!wonder_at(x, z, &w) || !in_reach(&w, x, z)) return -1;
    return stage_of(&w);
}

int land_kind(int x, int z) { wonder_t w; return land_stage(x, z) >= 0 && wonder_at(x, z, &w) ? w.kind : -1; }

int lands_look(int x, int z) { wonder_t w; return wonder_at(x, z, &w) ? look_of[w.kind] : 0; }

/* gen_column's last step (the column's cell's wonder): a bloom on this column's grass, if its land has reached its day. */
void lands_column(const wonder_t *w, int x, int z, int h, uint8_t *c)
{
    if (!in_reach(w, x, z)) return;
    if (w->kind == WK_ISLAND && w->lvl + 1 < BUILD_TOP && c[w->lvl] == GRASS) h = w->lvl;   /* the island's own grass */
    int up = c[h + 1];                                    /* the season's flower or young tree gives way: the land is its light's */
    if (h <= SEA || h + 1 >= BUILD_TOP || c[h] != GRASS || (up != AIR && up != SAPLING && (up < FLOWER_R || up > FLOWER_W))) return;
    uint32_t r = hash4(x, 3, z, 97);
    if ((r & 63) >= LDENS) return;
    int s = stage_of(w);
    if (s < 1 || (int)((r >> 6) % LGROW) >= s) return;   /* each bloom its own day, 1..LGROW */
    const edit_t *e = edit_find(x, h, z);                 /* its grass dug or built over: none (an edit back to grass, as a photo's */
    if (e && edit_block(e->b) != GRASS) return;           /* journal makes, keeps it; a picked one's air edit covers it) */
    c[h + 1] = cell_of(BLOOM);
}

static uint32_t sig(void)                  /* the stages of the dated lands */
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < LD.n; i++) { int a = age(&LD.d[i]); h = (h ^ (uint32_t)(a > LGROW ? LGROW : a)) * 16777619u; }
    return h;
}

/* A wonder's light was just lit: its land starts today. */
void lands_light(const wonder_t *w)
{
    bool due = !synced || sig() != grow_sig, early = false;   /* a new day already waiting: still due */
    uint32_t k = 0;
    for (uint32_t i = 0; i < LD.n; i++) if (age(&LD.d[i]) < LGROW) LD.d[k++] = LD.d[i];   /* the full ones need no date */
    LD.n = k;
    if (LD.n == LDATES) {                                  /* sixteen lit within a week: the oldest is full early */
        memmove(&LD.d[0], &LD.d[1], (LDATES - 1) * sizeof LD.d[0]);
        LD.n--;
        early = true;
    }
    LD.d[LD.n++] = (ldate_t){w->cx, w->cz, (uint16_t)svc_today(), (uint16_t)M.day};
    if (!due && !early) grow_sig = sig();                  /* lit today: nothing blooms yet, nothing to make again */
    else if (early) grow_sig = 0;
}

/* Once a second: a new day for a growing land near: its columns again (the blooms of the day). */
void lands_tick(uint32_t frame)
{
    if (frame % TARGET_FPS || asof_on) return;
    uint32_t s = sig();
    if (!synced) { grow_sig = s; synced = true; return; }  /* the world was made just now, at these stages */
    if (s == grow_sig) return;
    grow_sig = s;
    for (uint32_t i = 0; i < LD.n; i++) {
        wonder_t w;
        if (!wonder_in_cell(LD.d[i].cx, LD.d[i].cz, &w)) continue;
        world_regen(w.x - LR, w.z - LR, w.x + LR, w.z + LR);   /* (outside the window: nothing) */
    }
}

/* Walking in a land in bloom: a find, and the allocator's GROW taken up. */
void lands_find(void)
{
    int k = land_kind(ffloor(P.x), ffloor(P.z));
    if (k < 0 || land_stage(ffloor(P.x), ffloor(P.z)) < 1) return;
    album_find(AL_PLACE, PL_LAND0 + k);
    if (!SES.land) trail(TK_LAND, k);
    SES.land = 1;
}

/* Back on a later real day: the lands with more blooms than on day since (the nearest one's kind, -1
 * none; full: it is full now). */
int lands_bloomed(uint32_t since, int *kind, bool *full)
{
    uint32_t now = svc_today();
    int n = 0, best = 0x7FFFFFFF;
    *kind = -1; *full = false;
    if (!now || !since || since >= now) return 0;
    for (uint32_t i = 0; i < LD.n; i++) {
        const ldate_t *d = &LD.d[i];
        wonder_t w;
        if (!d->rday || since - d->rday >= LGROW || !wonder_in_cell(d->cx, d->cz, &w) || !wonder_lit(&w)) continue;
        n++;
        int dist = wonder_dist(&w);
        if (dist < best) { best = dist; *kind = w.kind; *full = now - d->rday >= LGROW; }
    }
    return n;
}

/* The lands that will have more blooms tomorrow (by the clock: a true promise): how many, and the
 * nearest one's kind (-1 none). */
int lands_growing(int *kind)
{
    int n = 0, best = 0x7FFFFFFF;
    *kind = -1;
    if (!svc_today()) return 0;
    for (uint32_t i = 0; i < LD.n; i++) {
        wonder_t w;
        if (!LD.d[i].rday || age(&LD.d[i]) >= LGROW || !wonder_in_cell(LD.d[i].cx, LD.d[i].cz, &w) || !wonder_lit(&w)) continue;
        n++;
        int d = wonder_dist(&w);
        if (d < best) { best = d; *kind = w.kind; }
    }
    return n;
}

void lands_asof(bool on, uint32_t rday, uint32_t gday) { asof_on = on; asof_r = rday; asof_g = gday; synced = false; }
void lands_clear(void) { memset(&LD, 0, sizeof LD); asof_on = false; synced = false; }
bool lands_save(void) { LD.magic = LANDS_MAGIC; return svc_save_write(&LD, sizeof LD); }
size_t lands_size(void) { return sizeof LD; }
size_t lands_ram(void) { return sizeof LD + sizeof asof_on + sizeof asof_r + sizeof asof_g + sizeof grow_sig + sizeof synced; }

void lands_load(bool there)
{
    if (!there || !svc_load_read(&LD, sizeof LD) || LD.magic != LANDS_MAGIC || LD.n > LDATES) memset(&LD, 0, sizeof LD);
    asof_on = false;
    synced = false;
}
