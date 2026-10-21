/*
 * tame.c - the dark's tame creatures (milestone 13, stage 3; PLAN.md 9.2): a raider held in a lit trap at dawn is
 * tame and works for its town: a HULK MINES (6 stone and 1 ore a dawn), a SWIMMER CARRIES (a region's road), a
 * SHADE SCOUTS (one nest's ripe eggs, read each day without the trip); a mix does either of its traits' jobs, a
 * GLOOM rests. Any kind GUARDS a mouth (stage 4): a town with all 4 mouths guarded is raided off-screen (siege.c).
 * Tame creatures never fight and never stop a raider (criterion 7). At most 4 a town, 48 a world.
 *
 * Saved in M.tame, the bytes the pets' photo requests had (cut in milestone 13): a magic word tells an old save's
 * request bytes from tame creatures. A creature: its town (keep slot, 6 bits) | job bit 2 << 6, and
 * on | nest << 5 | job bits 0-1 << 3 | kind. A scout's nest and a guard's mouth are the same 2 bits (a side).
 */
#include "lightkeep.h"

#define TAME_MAGIC 0x314D4154u             /* "TAM1" */
#define T_ON 0x80
_Static_assert(sizeof M.tame + sizeof M.tame_magic == (MAX_PETS * 6 + 1) * 4, "the requests' bytes, no more");
const char *const tame_job_name[NTJ] = { "MINES", "CARRIES", "SCOUTS", "RESTS", "GUARDS" };
#define TOWN(i) (M.tame[i][0] & 63)

void tame_fix(void)
{
    if (M.tame_magic != TAME_MAGIC) { memset(M.tame, 0, sizeof M.tame); M.tame_magic = TAME_MAGIC; }
}

static int first_job(int kind) { return kind & TR_HULK ? TJ_MINE : kind & TR_SWIM ? TJ_CARRY : kind & TR_SHADE ? TJ_SCOUT : TJ_REST; }

int tame_of(int town, int idx[TAME_TOWN])
{
    int n = 0;
    for (int i = 0; i < TAME_MAX && n < TAME_TOWN; i++) if ((M.tame[i][1] & T_ON) && TOWN(i) == town) { if (idx) idx[n] = i; n++; }
    return n;
}

bool tame_add(int town, int kind)
{
    int idx[TAME_TOWN];
    if (tame_of(town, idx) >= TAME_TOWN) return false;
    for (int i = 0; i < TAME_MAX; i++)
        if (!(M.tame[i][1] & T_ON)) { M.tame[i][0] = (uint8_t)town; M.tame[i][1] = (uint8_t)(T_ON | first_job(kind) << 3 | kind); return true; }
    return false;
}

int tame_kind(int i) { return M.tame[i][1] & 7; }
int tame_job(int i) { return (M.tame[i][1] >> 3 & 3) | (M.tame[i][0] >> 6 & 1) << 2; }
static void set_job(int i, int j) { M.tame[i][1] = (uint8_t)((M.tame[i][1] & ~0x18) | (j & 3) << 3); M.tame[i][0] = (uint8_t)((M.tame[i][0] & 63) | (j >> 2 & 1) << 6); }
static void set_side(int i, int s) { M.tame[i][1] = (uint8_t)((M.tame[i][1] & ~0x60) | (s & 3) << 5); }
int tame_nest(int i) { return M.tame[i][1] >> 5 & 3; }
int tame_total(void) { int n = 0; for (int i = 0; i < TAME_MAX; i++) n += (M.tame[i][1] & T_ON) != 0; return n; }

/* The next job its kind may do: its traits' (MINE, CARRY, SCOUT), then GUARD (any kind), then REST. A new guard
   takes the first mouth its town has unguarded. */
void tame_next_job(int i)
{
    static const uint8_t order[NTJ] = { TJ_MINE, TJ_CARRY, TJ_SCOUT, TJ_GUARD, TJ_REST };
    int k = tame_kind(i), j = tame_job(i), at = 0;
    while (order[at] != j) at++;
    for (int t = 1; t < NTJ; t++) {
        int q = order[(at + t) % NTJ];
        if (q <= TJ_SCOUT && !(k >> q & 1)) continue;
        int g = tame_guards(TOWN(i)), s = 0;      /* (before it is a guard itself) */
        set_job(i, q);
        if (q == TJ_GUARD) { while (s < 3 && (g >> s & 1)) s++; set_side(i, s); }
        trail(TK_WORK, 8 | q);
        return;
    }
}

void tame_next_nest(int i) { set_side(i, tame_nest(i) + 1); trail(TK_WORK, 16 | tame_nest(i)); }

static int jobs(int town, int job, int *bits)
{
    int idx[TAME_TOWN], n = tame_of(town, idx), c = 0;
    for (int q = 0; q < n; q++) if (tame_job(idx[q]) == job) { c++; if (bits) *bits |= 1 << tame_nest(idx[q]); }
    return c;
}
int tame_scouts(int town) { int b = 0; jobs(town, TJ_SCOUT, &b); return b; }
int tame_carry(int town) { return jobs(town, TJ_CARRY, NULL); }
int tame_guards(int town) { int b = 0; jobs(town, TJ_GUARD, &b); return b; }

void tame_dawn(void)
{
    for (int i = 0; i < TAME_MAX; i++) {
        if (!(M.tame[i][1] & T_ON)) continue;
        int t = TOWN(i);
        if (!keep_get(t)) {                /* its town is gone: to the nearest with room, else it leaves */
            int kind = tame_kind(i);
            M.tame[i][1] = 0;
            for (int q = 0; q < MAX_KEEPS; q++) if (keep_get(q) && tame_add(q, kind)) break;
            continue;
        }
        if (tame_job(i) == TJ_MINE) { keep_store_add(t, KR_STONE, 6); keep_store_add(t, KR_ORE, 1); }
    }
}
