/*
 * alloc.c - the allocator: which driver a visit leads with.
 *
 * The game has several reasons to come back (the arms): the next light, a
 * pet's photo idea, something growing, the player's build, the deep, today's
 * race, a fallen star. The goodbye card's gold line and the welcome's line
 * used to follow one fixed order; now the end of each visit picks the one to
 * lead with, among those that have something to offer, by discounted UCB
 * (Garivier & Moulines 2011): score = mean + c sqrt(ln N / n), the counts
 * discounted by 0.95 a visit (a window of ~20 visits), so a driver that stops
 * paying for this player is led with less, and one not led with for a while
 * is tried again (its count fades, its bonus grows): never all on one, never
 * none. Priors from the research as pseudo-counts, so day 1 is the old order.
 *
 * The reward of the arm led with is settled at the end of the next visit: 1
 * if the player took that driver up (a light lit or the arrow followed; a
 * pet's photo or any photo; a harvest or planting; blocks placed; time under
 * ground or ore; a race run; the star found) and the visit did not end on
 * NOTHING NEW TO DO or IT WAS TOO HARD; else 0. Visit length never enters it:
 * the reward is endorsement, not time (the Regret test on the allocator).
 * The pets' morning ideas take their dose from the PETS arm's mean.
 *
 * The player's plan, when set, leads outside all this: their own word first.
 * State: the arms' counts and the lead, in the profile (settings_t).
 */
#include "lightkeep.h"

#define UNIT    256                        /* one observation */
static int   GAMMA = 243;                  /* of 256: the discount a visit (./alloc tunes and reports; the game uses this) */
static float EXPLORE = 0.15f;              /* c in mean + c sqrt(ln N / n): the backtest's grid (c 0.5 explored too much: a dominant arm led 45%) */
void alloc_tune(float c, int gamma256) { EXPLORE = c; GAMMA = gamma256; }   /* (the backtest's grid) */
#define N_MIN   0.05f                      /* a faded count never divides by less */

static const uint8_t prior_a[NARM] = {3, 3, 2, 2, 2, 1, 2}, prior_b[NARM] = {1, 1, 1, 2, 2, 3, 1};
static const char *const arm_name[NARM] = {"LIGHTS", "PETS", "GROW", "BUILD", "DEEP", "RACE", "STAR"};

static int settled_arm = -1, settled_r;    /* the last settle: the card's answer may move it */
static int built_n;                        /* blocks the player built in this world, counted at the card */
static int card_crops, card_saplings;      /* what waits to grow, as the card was opened */
static int card_land = -1;                 /* the nearest land with more blooms tomorrow (its kind) */

const char *alloc_arm_name(int k) { return k >= 0 && k < NARM ? arm_name[k] : "?"; }

static float flog(float x)                 /* ln x, x >= 1: x = y 2^k, y in [1, 2) */
{
    int k = 0;
    while (x >= 2) { x *= 0.5f; k++; }
    float s = (x - 1) / (x + 1), s2 = s * s;
    return 2 * s * (1 + s2 / 3 + s2 * s2 / 5 + s2 * s2 * s2 / 7) + (float)k * 0.69314718f;
}

static float fsqrt(float v)
{
    if (v <= 0) return 0;
    float r = v > 1 ? v : 1;
    for (int i = 0; i < 12; i++) r = 0.5f * (r + v / r);
    return r;
}

void alloc_reset(void)
{
    for (int k = 0; k < NARM; k++) { S.arm_a[k] = (uint16_t)(prior_a[k] * UNIT); S.arm_b[k] = (uint16_t)(prior_b[k] * UNIT); }
    S.lead = 0; S.lead_on = 0; S.visits = 0;
    settled_arm = -1;
}

void alloc_init(void)                      /* after settings_load: a profile without counts gets the priors */
{
    int sum = 0;
    for (int k = 0; k < NARM; k++) sum += S.arm_a[k] + S.arm_b[k];
    if (!sum) alloc_reset();
    settled_arm = -1;
}

float alloc_mean(int k) { int n = S.arm_a[k] + S.arm_b[k]; return n ? (float)S.arm_a[k] / (float)n : 0.5f; }

/* The arm to lead with among those available (a bit each), -1 if none. */
int alloc_pick(unsigned avail)
{
    float N = 0;
    for (int k = 0; k < NARM; k++) N += (float)(S.arm_a[k] + S.arm_b[k]) / UNIT;
    if (N < 1) N = 1;
    int best = -1;
    float bs = -1;
    for (int k = 0; k < NARM; k++) {
        if (!(avail >> k & 1)) continue;
        float n = (float)(S.arm_a[k] + S.arm_b[k]) / UNIT;
        if (n < N_MIN) n = N_MIN;
        float score = alloc_mean(k) + EXPLORE * fsqrt(flog(N) / n);
        if (score > bs) { bs = score; best = k; }
    }
    return best;
}

/* The arm led with paid (r = 1) or not: every arm fades a little, that one learns. */
void alloc_reward(int k, int r)
{
    for (int i = 0; i < NARM; i++) { S.arm_a[i] = (uint16_t)(S.arm_a[i] * GAMMA / 256); S.arm_b[i] = (uint16_t)(S.arm_b[i] * GAMMA / 256); }
    if (k < 0 || k >= NARM) return;
    if (r) S.arm_a[k] = (uint16_t)(S.arm_a[k] + UNIT); else S.arm_b[k] = (uint16_t)(S.arm_b[k] + UNIT);
    if (S.visits < 65535) S.visits++;
}

/* ---------- the game's side ---------- */

static bool built(int b)
{
    return b == COBBLE || b == PLANKS || b == GLASS || b == LAMP || b == STONEBRICK || b == BRICKS ||
           (b >= PAINT0 && b <= PAINT11) || b == LOG_X || b == LOG_Z || b == DOOR || is_bed(b) || b == BEACON;
}

static bool has_pick2(void)
{
    for (int i = 0; i < INV_N; i++) if (P.inv[i].n && items[P.inv[i].id].kind == K_PICK && items[P.inv[i].id].tier >= 2) return true;
    return false;
}

static int first_request(void)
{
    for (int p = 0; p < MAX_PETS; p++) if (M.req[p].on && M.pets[M.req[p].pet].type) return p;
    return -1;
}

/* What a visit took up, from its diary record (the record carries the flags the counters cannot). */
unsigned alloc_engaged(const diary_t *r)
{
    unsigned m = 0;
    if (r->lit || (r->flags & DF_WENT_LIGHT)) m |= 1u << AR_LIGHTS;
    if (r->asked || r->photos) m |= 1u << AR_PETS;
    if (r->flags & (DF_HARVEST | DF_PLANTED | DF_LAND)) m |= 1u << AR_GROW;
    if (r->placed >= 10) m |= 1u << AR_BUILD;
    if (r->under >= 120 || (r->flags & DF_ORES)) m |= 1u << AR_DEEP;
    if (r->mode == MODE_DAILY) m |= 1u << AR_RACE;
    if (r->flags & DF_STAR) m |= 1u << AR_STAR;
    return m;
}

/* The goodbye card opens: the arms with something to offer, and the one to lead with. */
void alloc_choose(int crops, int saplings)
{
    unsigned avail = 0;
    wonder_t w;
    card_crops = crops; card_saplings = saplings;
    S.lead_on = 0;
    if (M.mode != MODE_SURVIVAL || cur_slot <= 0) return;
    built_n = 0;
    for (int i = 0; i < nedits; i++) built_n += built(edits[i].b);
    if (M.awake && wonders_next(&w)) avail |= 1u << AR_LIGHTS;
    if (first_request() >= 0) avail |= 1u << AR_PETS;
    int growing = lands_growing(&card_land);
    if (crops || saplings || growing) avail |= 1u << AR_GROW;   /* a lit land growing: something growing too */
    if (built_n >= 20) avail |= 1u << AR_BUILD;
    if (has_pick2()) avail |= 1u << AR_DEEP;
    if (M.day >= 3) avail |= 1u << AR_RACE;
    int gx, gy, gz;
    if (M.star_on || sky_gift_where(&gx, &gy, &gz)) avail |= 1u << AR_STAR;   /* a find to go to: a star, or a present by day */
    int k = alloc_pick(avail);
    if (k < 0) return;
    S.lead = (uint8_t)k; S.lead_on = 1;
    diary_lead(k + 1);
}

bool alloc_lead(int *arm) { *arm = S.lead; return S.lead_on; }

/* The card's gold line for the lead (40 chars); "" when there is none. */
void alloc_card_line(char *b, int n)
{
    wonder_t w;
    int p;
    b[0] = 0;
    if (!S.lead_on) return;
    switch (S.lead) {
    case AR_LIGHTS: if (wonders_next(&w)) ui_fmt(b, n, "THE NEXT LIGHT: A %s", wonder_name[w.kind]); break;
    case AR_PETS:   if ((p = first_request()) >= 0) request_text(p, b, n); break;
    case AR_GROW:
        if (!card_crops && !card_saplings && card_land >= 0) ui_fmt(b, n, "MORE BLOOMS TOMORROW: %s", wonder_name[card_land]);
        else ui_fmt(b, n, card_crops ? "TOMORROW YOUR WHEAT IS RIPE!" : card_saplings > 1 ? "TOMORROW: NEW TREES!" : "TOMORROW: A NEW TREE!");
        break;
    case AR_BUILD:  ui_fmt(b, n, "YOUR BUILD WAITS: %d BLOCKS SO FAR", built_n); break;
    case AR_DEEP:   ui_fmt(b, n, "SKY GEMS WAIT DEEP DOWN"); break;
    case AR_RACE:   ui_fmt(b, n, "TRY TODAY'S RACE: A NEW WORLD A DAY"); break;
    case AR_STAR:   ui_fmt(b, n, "A FALLEN STAR WAITS TO BE FOUND"); break;
    }
}

/* The welcome's line for the lead; false: nothing to say (what grew is already the first line). */
bool alloc_welcome(void)
{
    char a[40], b[40];
    wonder_t w;
    int p, gx, gy, gz;
    if (!S.lead_on) return false;
    switch (S.lead) {
    case AR_LIGHTS:
        if (!wonders_next(&w)) return false;
        ui_fmt(b, sizeof b, "A %s, %d BLOCKS", wonder_name[w.kind], wonder_dist(&w));
        toast("THE NEXT LIGHT WAITS:", b);
        return true;
    case AR_PETS:
        if ((p = first_request()) < 0) return false;
        request_text(p, b, sizeof b);
        toast("A PHOTO IDEA WAITS:", b);
        return true;
    case AR_BUILD:
        ui_fmt(b, sizeof b, "%d BLOCKS SO FAR. ADD SOME?", built_n);
        toast("YOUR BUILD WAITS", b);
        return true;
    case AR_DEEP:  toast("SKY GEMS WAIT DEEP DOWN", "BELOW LEVEL 12, IRON PICKAXE"); return true;
    case AR_RACE:  toast("TODAY'S RACE WAITS", "TITLE > PLAY > TODAY'S RACE"); return true;
    case AR_STAR:
        if (M.star_on) { sky_star_text(a, sizeof a); toast("A FALLEN STAR WAITS:", a); return true; }
        if (!sky_gift_where(&gx, &gy, &gz)) return false;
        sky_gift_text(a, sizeof a);
        toast("A PRESENT WAITS:", a);
        return true;
    default: return false;                                   /* GROW: what grew is the welcome's first line */
    }
}

/* A visit is over: the arm led with last time is settled by what this visit took up. */
void alloc_settle(const diary_t *r)
{
    if (!S.lead_on) { settled_arm = -1; return; }
    int engaged = alloc_engaged(r) >> S.lead & 1;
    alloc_reward(S.lead, engaged);
    settled_arm = S.lead; settled_r = engaged;
    S.lead_on = 0;
}

/* The card's answer: NOTHING NEW TO DO or IT WAS TOO HARD takes the reward back. */
void alloc_why(int why)
{
    if (settled_arm < 0 || !settled_r || (why != DW_BORED && why != DW_HARD)) return;
    int k = settled_arm;
    if (S.arm_a[k] >= UNIT) S.arm_a[k] = (uint16_t)(S.arm_a[k] - UNIT);
    S.arm_b[k] = (uint16_t)(S.arm_b[k] + UNIT);
    settled_r = 0;
}

/* How many pets may get a new idea this morning: all while the ideas pay, one when they pay less,
   one every other morning when they hardly do; never none. */
int alloc_ask_dose(void)
{
    float m = alloc_mean(AR_PETS);
    if (m >= 0.5f) return MAX_PETS;
    if (m >= 0.25f) return 1;
    return M.day & 1 ? 1 : 0;
}

size_t alloc_ram(void) { return sizeof settled_arm + sizeof settled_r + sizeof built_n + sizeof card_crops + sizeof card_saplings; }
