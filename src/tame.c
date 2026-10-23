/*
 * tame.c - a town's tame hunters (LIFE.md 14): the wild's own, not a fifth kind. A hunter held in a lit trap at
 * dawn stays (siege.c): a small one (under 8 kg, a hunter that came for the mice) is a CAT and takes the mice at its
 * town's store (eco_mousers counts it: the mice eat less of the food); a middle one (8-60 kg) is a DOG and WARDS a
 * way (all but the boldest hunters turn back there, and its town has its nights while you are away) or CARRIES a
 * region's road. This is how cats and dogs came to people: the cat to the mice at the grain, the wolf to the scraps.
 * At most 4 a town, 48 a world.
 *
 * Saved in M.tame, the bytes the pets' photo requests had (cut in milestone 13): a magic word tells an older save's
 * bytes from tame ones. One: its town (keep slot), and on | way << 4 | job << 2 | kind.
 */
#include "lightkeep.h"

#define TAME_MAGIC 0x324D4154u             /* "TAM2" (TAM1: milestone 13's raiders; read as none) */
#define T_ON 0x80
_Static_assert(sizeof M.tame + sizeof M.tame_magic == (MAX_PETS * 6 + 1) * 4, "the requests' bytes, no more");
_Static_assert(KEEPS_ALL <= 255, "a town in a byte");
const char *const tame_job_name[NTJ] = { "MOUSES", "WARDS", "CARRIES", "RESTS" };
const char *const tame_kind_name[NTA] = { "CAT", "DOG" };
#define TOWN(i) (M.tame[i][0])
#define ON(i) (M.tame[i][1] & T_ON)

void tame_fix(void)
{
    if (M.tame_magic != TAME_MAGIC) { memset(M.tame, 0, sizeof M.tame); M.tame_magic = TAME_MAGIC; }
}

int tame_of(int town, int idx[TAME_TOWN])
{
    int n = 0;
    for (int i = 0; i < TAME_MAX && n < TAME_TOWN; i++) if (ON(i) && TOWN(i) == town) { if (idx) idx[n] = i; n++; }
    return n;
}

int tame_kind(int i) { return M.tame[i][1] & 3; }
int tame_job(int i) { return M.tame[i][1] >> 2 & 3; }
int tame_way(int i) { return M.tame[i][1] >> 4 & 7; }
static void set_job(int i, int j) { M.tame[i][1] = (uint8_t)((M.tame[i][1] & ~0x0C) | (j & 3) << 2); }
static void set_way(int i, int w) { M.tame[i][1] = (uint8_t)((M.tame[i][1] & ~0x70) | (w & 7) << 4); }
int tame_total(void) { int n = 0; for (int i = 0; i < TAME_MAX; i++) n += ON(i) != 0; return n; }

int tame_wards(int town)
{
    int idx[TAME_TOWN], n = tame_of(town, idx), b = 0;
    for (int q = 0; q < n; q++) if (tame_job(idx[q]) == TJ_WARD) b |= 1 << tame_way(idx[q]);
    return b;
}

/* a new ward takes the darkest way its town has not warded (the town's own order in sight; else the first free) */
static void first_way(int i)
{
    int t = TOWN(i), g = tame_wards(t), w = 0;
    const keep_t *k = keep_get(t);
    uint8_t o[DK_WAYS];
    if (k && in_window(k->x, k->z)) { dark_ways(k, o); for (int q = 0; q < DK_WAYS; q++) if (!(g >> o[q] & 1)) { w = o[q]; break; } }
    else while (w < DK_WAYS - 1 && (g >> w & 1)) w++;
    set_way(i, w);
}

bool tame_add(int town, int kind)
{
    if (tame_of(town, NULL) >= TAME_TOWN) return false;
    for (int i = 0; i < TAME_MAX; i++)
        if (!ON(i)) {
            M.tame[i][0] = (uint8_t)town; M.tame[i][1] = (uint8_t)(T_ON | TJ_REST << 2 | kind);
            if (kind == TA_DOG) first_way(i);
            set_job(i, kind == TA_CAT ? TJ_MOUSE : TJ_WARD);
            return true;
        }
    return false;
}

/* A cat mouses or rests; a dog wards, carries or rests. */
void tame_next_job(int i)
{
    int j = tame_job(i);
    j = tame_kind(i) == TA_CAT ? (j == TJ_MOUSE ? TJ_REST : TJ_MOUSE) : j == TJ_WARD ? TJ_CARRY : j == TJ_CARRY ? TJ_REST : TJ_WARD;
    if (j == TJ_WARD) first_way(i);        /* (it rests now: its old way does not count) */
    set_job(i, j);
    trail(TK_WORK, 8 | j);
}

void tame_next_way(int i) { set_way(i, tame_way(i) + 1); trail(TK_WORK, 16 | tame_way(i)); }

int tame_carry(int town)
{
    int idx[TAME_TOWN], n = tame_of(town, idx), c = 0;
    for (int q = 0; q < n; q++) c += tame_job(idx[q]) == TJ_CARRY;
    return c;
}

int tame_cats(int cx, int cz)
{
    int n = 0;
    for (int i = 0; i < TAME_MAX; i++) {
        if (!ON(i) || tame_kind(i) != TA_CAT || tame_job(i) != TJ_MOUSE) continue;
        const keep_t *k = keep_get(TOWN(i));
        n += k && (k->x >> 5) == cx && (k->z >> 5) == cz;
    }
    return n;
}

void tame_dawn(void)                       /* its town is gone: to the first with room, else it goes wild */
{
    for (int i = 0; i < TAME_MAX; i++) {
        if (!ON(i) || keep_get(TOWN(i))) continue;
        int kind = tame_kind(i);
        M.tame[i][1] = 0;
        for (int q = 0; q < KEEPS_ALL; q++) if (keep_get(q) && tame_add(q, kind)) break;
    }
}
