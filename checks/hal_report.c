/*
 * hal_report.c - what the play diary says (games/lightkeep/diary.c): how often the player
 * comes back, how long a visit is, how it ends and why, where the time goes, and
 * how all of it moves week by week (a driver that decays shows here first).
 *
 * usage: build/report [file]         the diary's blob (default saves/blob16.bin, the Mac's)
 *        build/report --hex [file]   the Pico's: what "blob 16" printed over USB, saved to a file
 *        build/report --csv [...]    one line per visit instead
 *        build/report --tally [file] what the visits did, counted (games/lightkeep/tally.c; default
 *                                saves/blob17.bin, also shown after the diary when it is there)
 *
 *        build/report --trail [file] what the visits did in order (games/lightkeep/trail.c, hal_report_trail.c;
 *                                default saves/blob8.bin; --hex before it for the Pico's "blob 8")
 *
 * Linked with items.c for the items' names; what it reaches for in the game is stubbed below.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stddef.h>
#include "../games/lightkeep/lightkeep.h"

int trail_report(const char *path, bool hex);   /* hal_report_trail.c */

static diary_t V[DIARY_N];
static int nv;
static tally_t TV[TALLY_N];
static int nt;

/* items.c's reach into the game: never called by the report */
meta_t M; player_t P; settings_t S;
void album_find(int kind, int id) { (void)kind; (void)id; }
uint32_t hash4(int x, int y, int z, uint32_t salt) { return (uint32_t)(x ^ y ^ z) ^ salt; }
int  season_now(void) { return SUMMER; }
void settings_save(void) {}
void slot_gained(int i) { (void)i; }
bool wonder_at(int x, int z, wonder_t *w) { (void)x; (void)z; (void)w; return false; }
void tally_crafted(int id) { (void)id; }
void tally_got(int id, int n, int left) { (void)id; (void)n; (void)left; }
void tally_spent(int id, int n) { (void)id; (void)n; }
void trail(int kind, int arg) { (void)kind; (void)arg; }
bool vault_chest(int x, int y, int z, vault_t *v, int *k) { (void)x; (void)y; (void)z; (void)v; (void)k; return false; }
int  vault_loot(const vault_t *v, int k, loot_t *out, bool *rare) { (void)v; (void)k; (void)out; (void)rare; return 0; }
bool ruin_chest(int x, int y, int z, loot_t *out, int *n) { (void)x; (void)y; (void)z; (void)out; (void)n; return false; }

static const char *const act_name[NDA] = {"move", "dig", "build", "fight", "photo", "menu", "still", "idle"};
static const char *const end_name[] = {"switched off", "goodbye card", "time limit", "title", "window closed"};
static const char *const why_name[NDW] = {"no answer", "it's late", "did what I wanted", "nothing new", "too hard", "didn't know what to do"};
static const char *const ev_name[NDV] = {"nothing", "mined", "placed", "hunter defeated", "photo", "find", "goal", "pet tamed",
                                         "pet's photo", "light lit", "hurt", "died"};

static int cmp_seq(const void *a, const void *b)
{
    uint32_t x = ((const diary_t *)a)->seq, y = ((const diary_t *)b)->seq;
    return x < y ? -1 : x > y;
}
int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }

static void date(uint32_t days, char *b)                 /* days since 2000-01-01 -> YYYY-MM-DD (Hinnant) */
{
    int32_t z = (int32_t)days + 10957 + 719468, era = z / 146097, doe = z - era * 146097;
    int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400;
    int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    sprintf(b, "%04d-%02d-%02d", (int)(y + (m <= 2)), m, d);
}

int pct(unsigned a, unsigned b) { return b ? (int)((a * 100u + b / 2) / b) : 0; }

static unsigned engaged(const diary_t *r)                /* what a visit took up, a bit per arm (as alloc_engaged) */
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

size_t read_blob(const char *path, bool hex, uint8_t *buf, size_t cap)   /* bytes read, (size_t)-1: no file */
{
    FILE *f = fopen(path, hex ? "r" : "rb");
    if (!f) return (size_t)-1;
    size_t n = 0;
    if (!hex) n = fread(buf, 1, cap, f);
    else {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            size_t k = strcspn(line, "\r\n");
            line[k] = 0;
            bool all = k > 0 && k % 2 == 0;
            for (size_t i = 0; i < k; i++) all &= isxdigit((unsigned char)line[i]) != 0;
            if (!all) continue;                                 /* "blob 16: ...", "end", anything else */
            for (size_t i = 0; i < k && n < cap; i += 2) { unsigned v; sscanf(line + i, "%2x", &v); buf[n++] = (uint8_t)v; }
        }
    }
    fclose(f);
    return n;
}

static int cmp_tseq(const void *a, const void *b)
{
    uint32_t x = ((const tally_t *)a)->seq, y = ((const tally_t *)b)->seq;
    return x < y ? -1 : x > y;
}

static uint32_t sg_old[NTS];                               /* version 1 records: the storyteller's sieges */

static bool load_tally(const char *path, bool hex)
{
    static uint8_t buf[TALLY_N * sizeof(tally_t)];
    size_t n = read_blob(path, hex, buf, sizeof buf);
    if (n == (size_t)-1) return false;
    for (size_t off = 0; off + sizeof(tally_t) <= n; off += sizeof(tally_t)) {
        tally_t *t = &TV[nt];
        memcpy(t, buf + off, sizeof(tally_t));
        if (!t->seq) continue;
        if (t->ver == 1) {                                  /* the storyteller's 4 counts and a pad sat where dark[] is: move the tail 4 on */
            uint8_t *b = (uint8_t *)t, *at = b + offsetof(tally_t, dark);
            for (int e = 0; e < NTS; e++) sg_old[e] += at[e];
            memmove(b + offsetof(tally_t, swings), at + NTS + 1, sizeof(tally_t) - offsetof(tally_t, swings));
            memset(at, 0, NTD);
        }
        nt++;
    }
    qsort(TV, (size_t)nt, sizeof TV[0], cmp_tseq);
    return true;
}

static bool load(const char *path, bool hex)
{
    static uint8_t buf[DIARY_N * sizeof(diary_t)];
    size_t n = read_blob(path, hex, buf, sizeof buf);
    if (n == (size_t)-1) { perror(path); return false; }
    for (size_t off = 0; off + sizeof(diary_t) <= n; off += sizeof(diary_t)) {
        diary_t r;
        memcpy(&r, buf + off, sizeof r);
        if (r.seq && r.ver == 1) V[nv++] = r;
    }
    qsort(V, (size_t)nv, sizeof *V, cmp_seq);
    return true;
}

static void csv(void)
{
    printf("seq,date,time,secs,slot,mode,wday,season,end,why,last,last_ago,idle_end");
    for (int a = 0; a < NDA; a++) printf(",%s", act_name[a]);
    printf(",night,under,mined,placed,finds,goals,kills,photos,lit,asked,tamed,hurts,deaths,lit_all,gifts,album,pets,lead,plans,plans_done\n");
    for (int i = 0; i < nv; i++) {
        const diary_t *r = &V[i];
        char d[16] = "";
        if (r->start) date(r->start / 1440, d);
        printf("%u,%s,%02u:%02u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", r->seq, d, r->start % 1440 / 60, r->start % 60, r->secs, r->slot,
               r->mode, r->wday, r->season, r->end, r->why, r->last, r->last_ago, r->idle_end);
        for (int a = 0; a < NDA; a++) printf(",%u", r->act[a]);
        printf(",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", r->night, r->under, r->mined, r->placed, r->finds, r->goals,
               r->kills, r->photos, r->lit, r->asked, r->tamed, r->hurts, r->deaths, r->lit_all, r->gifts, r->album, r->pets,
               r->lead, r->plans, r->plans_done);
    }
}

static void kinds(int from, int to, unsigned out[NDA], unsigned *all)
{
    memset(out, 0, NDA * sizeof *out);
    *all = 0;
    for (int i = from; i < to; i++) for (int a = 0; a < NDA; a++) { out[a] += V[i].act[a]; *all += V[i].act[a]; }
}

const char *const scr_name[] = {"play", "title", "worlds", "new world", "delete", "settings", "pause", "inventory", "goals",
    "dead", "the end", "daily", "race", "album", "wardrobe", "welcome", "parents", "rest", "camera", "photos", "goodbye",
    "places", "gallery", "names", "gift", "travel"};
static const char *const btn_name[16] = {"up", "down", "left", "right", "A", "B", "START", "SELECT", "X", "Y", "L", "R",
                                         "sneak", "key Q", "key R", "wheel"};
static const char *const te_name[NTE] = {"crafts", "craft all", "nothing to craft", "bag moves", "sorts", "trashed", "untrashed",
                                         "bag full", "toasts", "hotbar picks", "jumps", "trips by light", "plans", "sleeps"};
const char *const hc_name[NHC] = {"other", "bites", "falls", "drowning", "hunger"};
const char *const kind_name[8] = {"-", "Gloom (old)", "boar", "bunny", "owl", "fox", "?", "?"};

static int med16(const tally_t *t, int n, size_t off)      /* the median of a uint16 field over the visits that have it */
{
    static int v[TALLY_N];
    int k = 0;
    for (int i = 0; i < n; i++) { uint16_t x; memcpy(&x, (const uint8_t *)&t[i] + off, 2); if (x) v[k++] = x; }
    if (!k) return 0;
    qsort(v, (size_t)k, sizeof v[0], cmp_int);
    return v[k / 2];
}

static void tally_report(void)
{
    if (!nt) { printf("\nTALLY: no visits counted yet\n"); return; }
    uint32_t sec[TY_SCR] = {0}, prs[TY_SCR] = {0}, opn[TY_SCR] = {0}, btn[16] = {0}, hb[9] = {0}, ev[NTE] = {0}, hp[NHC] = {0};
    uint32_t it[7][TY_ID] = {{0}}, hu[NHC] = {0}, di[NHC] = {0}, ki[8] = {0}, ta[8] = {0}, walked = 0, wet = 0, deep = 0;
    uint32_t va[NTV] = {0}, kt[8] = {0}, kf[8] = {0}, ru[NTR] = {0}, dk[NTD] = {0}, sw[3] = {0}, fs[8] = {0}, wi[2] = {0};
    for (int i = 0; i < nt; i++) {
        const tally_t *t = &TV[i];
        const uint8_t *a[7] = {t->mined, t->placed, t->crafted, t->got, t->lost, t->spent, t->broke};
        for (int k = 0; k < 7; k++) for (int id = 0; id < TY_ID; id++) it[k][id] += a[k][id];
        for (int c = 0; c < TY_SCR; c++) { sec[c] += t->scr_secs[c]; prs[c] += t->scr_press[c]; opn[c] += t->scr_open[c]; }
        for (int b = 0; b < 16; b++) btn[b] += t->btn[b];
        for (int h = 0; h < 9; h++) hb[h] += t->hb_secs[h];
        for (int e = 0; e < NTE; e++) ev[e] += t->ev[e];
        for (int h = 0; h < NHC; h++) { hu[h] += t->hurt_by[h]; di[h] += t->died_by[h]; hp[h] += t->hp_by[h]; }
        for (int m = 0; m < 8; m++) { ki[m] += t->kills[m]; ta[m] += t->tamed[m]; }
        for (int e = 0; e < NTV; e++) va[e] += t->vault[e];
        for (int e = 0; e < NTR; e++) ru[e] += t->ruin[e];
        for (int e = 0; e < NTD; e++) dk[e] += t->dark[e];
        sw[0] += t->swings[0]; sw[1] += t->swings[1]; sw[2] += t->swings[2];
        for (int b = 0; b < 8; b++) { kt[b] += t->kit_t[b]; kf[b] += t->kit_f[b]; fs[b] += t->food_s[b]; }
        wi[0] += t->wild[0]; wi[1] += t->wild[1];
        walked += t->walked; wet += t->wet;
        if (t->deepest > deep) deep = t->deepest;
    }
    uint32_t all = 0, play = sec[SC_PLAY];
    for (int c = 0; c < TY_SCR; c++) all += sec[c];
    printf("\nTALLY: %d visits counted (visit %u .. %u), %.1f min\n", nt, TV[0].seq, TV[nt - 1].seq, all / 60.0);

    printf("\nITEMS              mined placed crafted    got   lost  spent broke\n");
    int ord[TY_ID], no = 0;
    for (int id = 1; id < TY_ID && id < NITEM; id++) {
        uint32_t tot = 0;
        for (int k = 0; k < 7; k++) tot += it[k][id];
        if (tot) ord[no++] = id;
    }
    for (int i = 1; i < no; i++)                            /* the most handled first */
        for (int j = i; j > 0; j--) {
            uint32_t x = 0, y = 0;
            for (int k = 0; k < 7; k++) { x += it[k][ord[j]]; y += it[k][ord[j - 1]]; }
            if (x <= y) break;
            int w = ord[j]; ord[j] = ord[j - 1]; ord[j - 1] = w;
        }
    for (int i = 0; i < no; i++) {
        int id = ord[i];
        printf("  %-16.16s %5u %6u %7u %6u %6u %6u %5u\n", items[id].name, it[0][id], it[1][id], it[2][id], it[3][id], it[4][id], it[5][id], it[6][id]);
    }
    if (!no) printf("  (nothing yet)\n");

    printf("\nSCREENS            opened    min  share  s/open  presses  /open\n");
    for (int c = 0; c < TY_SCR && c < (int)(sizeof scr_name / sizeof scr_name[0]); c++) {
        if (!sec[c] && !opn[c]) continue;
        uint32_t o = c == SC_PLAY ? 0 : opn[c];
        printf("  %-16s %6u %6.1f %5d%%", scr_name[c], o, sec[c] / 60.0, pct(sec[c], all));
        if (o) printf(" %7.1f %8u %6.1f\n", (double)sec[c] / o, prs[c], (double)prs[c] / o);
        else printf("       - %8s      -\n", c == SC_PLAY ? "(below)" : "-");
    }

    printf("\nBUTTONS IN PLAY    per min\n");
    for (int b = 0; b < 16; b++) if (btn[b]) printf("  %-16s %7.1f  (%u)\n", btn_name[b], play ? btn[b] * 60.0 / play : 0.0, btn[b]);

    printf("\nHOTBAR             ");
    for (int h = 0; h < 9; h++) printf("%4d", h + 1);
    printf("\n  held (%% of play) ");
    for (int h = 0; h < 9; h++) printf("%3d%%", pct(hb[h], play));
    printf("\n  picks per min    %.1f\n", play ? ev[TE_SEL] * 60.0 / play : 0.0);

    printf("\nDONE               all  per visit\n");
    for (int e = 0; e < NTE; e++) if (e != TE_SEL) printf("  %-16s %5u %8.1f\n", te_name[e], ev[e], (double)ev[e] / nt);

    printf("\nHURT               times     hp  deaths\n");
    for (int h = 0; h < NHC; h++) if (hu[h] || di[h]) printf("  %-16s %5u %6u %7u\n", hc_name[h], hu[h], hp[h], di[h]);
    printf("\nCREATURES          defeated  tamed\n");
    for (int m = 1; m < 8; m++) if (ki[m] || ta[m]) printf("  %-16s %8u %6u\n", kind_name[m], ki[m], ta[m]);

    printf("\nRUINS              %u visits; to the chest by the room %u, the pit %u, the gate %u; %u rooms woken, %u cleared\n",
           ru[TR_SEEN], ru[TR_BY_ROOM], ru[TR_BY_PIT], ru[TR_BY_GATE], ru[TR_WOKE], ru[TR_CLEARED]);
    printf("  %u falls, %u gates paid, traps %u taken %u disarmed, %u deaths\n", ru[TR_FELL], ru[TR_PAID], ru[TR_TRAPPED], ru[TR_DISARMED], ru[TR_DIED]);
    if (sg_old[TS_SET] | sg_old[TS_CAME] | sg_old[TS_BEATEN] | sg_old[TS_PASSED])
        printf("SIEGES (OLD)       %u announced, %u met, %u beaten, %u passed\n", sg_old[TS_SET], sg_old[TS_CAME], sg_old[TS_BEATEN], sg_old[TS_PASSED]);
    printf("NIGHTS             %u played, %u held (%d%%), %u bites (%.1f a night)\n", dk[TD_NIGHT], dk[TD_HELD],
           pct(dk[TD_HELD], dk[TD_NIGHT]), dk[TD_BITES], dk[TD_NIGHT] ? (double)dk[TD_BITES] / dk[TD_NIGHT] : 0.0);
    printf("  stopped by a wall %u, water %u, light %u; killed %u; pushed round %u, met at the other mouth %u (mouths, nests: --trail)\n",
           dk[TD_STOP_WALL], dk[TD_STOP_WATER], dk[TD_STOP_LIGHT], dk[TD_KILL], dk[TD_PUSH], dk[TD_PUSH_STOP]);
    printf("ATTACKS            %u at full charge, %u too soon, %u missed\n", sw[0], sw[1], sw[2]);

    printf("\nVAULTS             %u trips, %u rooms woken, %u cleared; inside: %u torches lit, %u meals, %u deaths\n",
           va[TV_TRIP], va[TV_ROOM], va[TV_CLEAR], va[TV_TORCH], va[TV_MEAL], va[TV_DIED]);
    if (va[TV_TRIP]) {                                     /* milestone 11: a kit of 6 at the door, or none? the player's habit decides */
        static const char *const bin[8] = {"0", "1", "2", "3", "4", "5-6", "7-9", "10+"};
        printf("  kit at the start  ");
        for (int b = 0; b < 8; b++) printf("%5s", bin[b]);
        printf("\n  torches carried  ");
        for (int b = 0; b < 8; b++) printf("%4d%%", pct(kt[b], va[TV_TRIP]));
        printf("\n  food carried     ");
        for (int b = 0; b < 8; b++) printf("%4d%%", pct(kf[b], va[TV_TRIP]));
        printf("\n  used a trip      %.1f torches, %.1f meals (a kit of 6 would bind above 6)\n",
               (double)va[TV_TORCH] / va[TV_TRIP], (double)va[TV_MEAL] / va[TV_TRIP]);
    }

    uint32_t fm = 0;
    for (int b = 0; b < 8; b++) fm += fs[b];
    if (fm) {                                              /* wild_food_k steers the stock to 30; the band is 10 .. 45 (build/food) */
        static const char *const bin[8] = {"0-9", "10-19", "20-29", "30-39", "40-45", "46-59", "60-79", "80+"};
        printf("\nFOOD ON HAND       ");
        for (int b = 0; b < 8; b++) printf("%6s", bin[b]);
        printf("\n  minutes          ");
        for (int b = 0; b < 8; b++) printf("%5d%%", pct(fs[b], fm));
        printf("\n  in the band      %d%% of %u minutes (10 .. 45); boars: %u gave meat, %u none\n",
               pct(fs[1] + fs[2] + fs[3] + fs[4], fm), fm, wi[0], wi[1]);
    }

    printf("\nTHE WALK           %u blocks (%.1f a minute in play), deepest %u under, %u s under water\n",
           walked, play ? walked * 60.0 / play : 0.0, deep, wet);
    printf("FIRST              a screen at %d s, a craft at %d s, a light at %d s (medians, 0: never)\n",
           med16(TV, nt, offsetof(tally_t, first_menu)), med16(TV, nt, offsetof(tally_t, first_craft)),
           med16(TV, nt, offsetof(tally_t, first_lit)));
}

int main(int argc, char **argv)
{
    bool hex = false, as_csv = false, only_tally = false, named = false;
    const char *path = "saves/blob16.bin";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--hex")) hex = true;
        else if (!strcmp(argv[i], "--csv")) as_csv = true;
        else if (!strcmp(argv[i], "--trail")) return trail_report(i + 1 < argc ? argv[i + 1] : "saves/blob8.bin", hex);
        else if (!strcmp(argv[i], "--tally")) { only_tally = true; if (!named) path = "saves/blob17.bin"; }
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            printf("usage: build/report [--hex] [--csv] [--tally] [file]   (default %s, --tally saves/blob17.bin; --hex: the Pico's \"blob 16\" / \"blob 17\" over USB)\n", path);
            return 0;
        } else { path = argv[i]; named = true; }
    }
    if (only_tally) {
        if (!load_tally(path, hex)) { perror(path); return 1; }
        tally_report();
        return 0;
    }
    if (!load(path, hex)) return 1;
    if (as_csv) { csv(); return 0; }
    if (!nv) { printf("PLAY DIARY: no visits yet (%s)\n", path); return 0; }

    /* the days: from the clock (records without one have start 0) */
    uint32_t first = 0, last = 0;
    int clocked = 0;
    for (int i = 0; i < nv; i++) if (V[i].start) { uint32_t d = V[i].start / 1440; if (!clocked++ || d < first) first = d; if (d > last) last = d; }
    unsigned total = 0;
    for (int i = 0; i < nv; i++) total += V[i].secs;
    char a[16], b[16];
    if (clocked) { date(first, a); date(last, b); }
    printf("PLAY DIARY: %d visits, %u min in all", nv, total / 60);
    if (clocked) printf(", %s .. %s (%u days)", a, b, last - first + 1);
    printf("\n");
    if (V[0].seq > 1) printf("  (the diary keeps the newest %d: %u older visits are gone)\n", DIARY_N, V[0].seq - 1);

    if (clocked) {
        uint32_t span = last - first + 1;
        unsigned *mins = calloc(span, sizeof *mins), *visits = calloc(span, sizeof *visits);
        for (int i = 0; i < nv; i++) if (V[i].start) { uint32_t d = V[i].start / 1440 - first; mins[d] += V[i].secs; visits[d]++; }
        unsigned played = 0, next = 0, could = 0, gaps[4] = {0}, nv_played = 0;
        int *daymin = calloc(span, sizeof *daymin), nd = 0;
        for (uint32_t d = 0; d < span; d++) {
            if (!visits[d]) continue;
            played++; nv_played += visits[d]; daymin[nd++] = (int)(mins[d] / 60);
            if (d + 1 < span) { could++; next += visits[d + 1] != 0; }
            uint32_t e = d + 1;
            while (e < span && !visits[e]) e++;
            if (e < span) gaps[e - d >= 4 ? 3 : e - d]++;
        }
        qsort(daymin, (size_t)nd, sizeof *daymin, cmp_int);
        printf("\nCOMING BACK\n");
        printf("  days played       %u of %u (%d%%)\n", played, span, pct(played, span));
        printf("  the next day too  after %u of %u days played (%d%%)\n", next, could, pct(next, could));
        printf("  back after        1 day: %u   2 days: %u   3+ days: %u\n", gaps[1], gaps[2], gaps[3]);
        printf("  on a day played   %.1f visits, %d min (median)\n", (double)nv_played / played, daymin[nd / 2]);
        free(mins); free(visits); free(daymin);
    }

    /* the visits */
    int *len = malloc((size_t)nv * sizeof *len), longest = 0;
    unsigned ends[5] = {0}, why[NDW] = {0}, idle_end = 0, hour[4] = {0}, just[NDV] = {0}, card = 0;
    unsigned asked = 0, mine = 0, unfair = 0;           /* the second question: asked after a hit, a death or TOO HARD */
    for (int i = 0; i < nv; i++) {
        const diary_t *r = &V[i];
        len[i] = r->secs;
        if (r->secs > longest) longest = r->secs;
        if (r->end < 5) ends[r->end]++;
        if (r->end == DE_QUIT) {
            card++;
            if (r->why < NDW) why[r->why]++;
            if (r->why && (r->hurts || r->deaths || r->why == DW_HARD)) { asked++; mine += !!(r->flags & DF_MINE); unfair += !!(r->flags & DF_UNFAIR); }
        }
        idle_end += r->idle_end >= 60;
        if (r->start) { int h = (int)(r->start % 1440 / 60); hour[h < 12 ? 0 : h < 17 ? 1 : h < 21 ? 2 : 3]++; }
        if (r->last && r->last < NDV && r->last_ago <= 60) just[r->last]++;
    }
    qsort(len, (size_t)nv, sizeof *len, cmp_int);
    printf("\nVISITS\n");
    printf("  length            median %.1f min, mean %.1f, longest %.1f\n", len[nv / 2] / 60.0, total / 60.0 / nv, longest / 60.0);
    if (clocked) printf("  began             morning %u   afternoon %u   evening (17-21h) %u   late (21h+) %u\n", hour[0], hour[1], hour[2], hour[3]);
    printf("  ended by          ");
    for (int e = 1; e < 5; e++) printf("%s %u, ", end_name[e], ends[e]);
    printf("%s %u (the power went or the window shut without the menu)\n", end_name[0], ends[0]);
    if (card) {
        printf("  why (the card)    ");
        for (int w = 1; w < NDW; w++) printf("%s %u, ", why_name[w], why[w]);
        printf("%s %u\n", why_name[0], why[0]);
        printf("  nothing new       %.0f%% of the cards (the player's band: under 10%%)\n", 100.0 * why[DW_BORED] / card);
        printf("  didn't know       %.0f%% of the cards (the game did not show the way)\n", 100.0 * why[DW_LOST] / card);
        if (asked) printf("  struggled from    my choices %u, unfair or random %u, no answer %u (of %u asked: an answer, and a hit, a death or too hard)\n",
                          mine, unfair, asked - mine - unfair, asked);
    }
    printf("  untouched at end  %u visit%s ended after a minute or more without a button\n", idle_end, idle_end == 1 ? "" : "s");
    unsigned pl = 0, pd = 0;
    for (int i = 0; i < nv; i++) { pl += V[i].plans; pd += V[i].plans_done; }
    printf("  plans             %u made, %u done (the player's own \"next I want to\")\n", pl, pd);
    /* the allocator: what each visit's card led with, and whether the next visit took it up (alloc.c's rule, kept here
       so the report stays a standalone tool over the records) */
    static const char *const arm_name[NARM] = {"LIGHTS", "PETS", "GROW", "BUILD", "DEEP", "RACE", "STAR"};
    unsigned led[NARM] = {0}, took[NARM] = {0};
    for (int i = 0; i + 1 < nv; i++)
        if (V[i].lead && V[i].lead <= NARM) { int k = V[i].lead - 1; led[k]++; took[k] += engaged(&V[i + 1]) >> k & 1; }
    printf("  led with          ");
    for (int k = 0; k < NARM; k++) if (led[k]) printf("%s %u (taken up next time %u), ", arm_name[k], led[k], took[k]);
    printf("\n");
    printf("  in its last min   ");
    bool any = false;
    for (int k = NDV - 1; k > 0; k--) if (just[k]) { printf("%s%s %u", any ? ", " : "", ev_name[k], just[k]); any = true; }
    printf("%s\n", any ? "" : "nothing much happened");
    free(len);

    /* the time: each kind, the first half of the diary against the second (drift) */
    unsigned all[NDA], h1[NDA], h2[NDA], t, t1, t2, night = 0, under = 0;
    kinds(0, nv, all, &t); kinds(0, nv / 2, h1, &t1); kinds(nv / 2, nv, h2, &t2);
    for (int i = 0; i < nv; i++) { night += V[i].night; under += V[i].under; }
    printf("\nTIME BY KIND        all   first half -> second half\n");
    for (int k = 0; k < NDA; k++) printf("  %-8s        %3d%%      %3d%% -> %3d%%\n", act_name[k], pct(all[k], t), pct(h1[k], t1), pct(h2[k], t2));
    printf("  (and after dark %d%%, underground %d%%)\n", pct(night, t), pct(under, t));

    /* week by week: the decay of each driver shows as its line falling */
    if (clocked) {
        printf("\nWEEK  days  min  visits | move dig build fight photo menu | lit asks photos finds | lights finds pets\n");
        int wk = -1;
        unsigned d7 = 0, m7 = 0, v7 = 0, k7[NDA] = {0}, lit = 0, ask = 0, ph = 0, fi = 0, la = 0, al = 0, pe = 0, t7 = 0;
        uint32_t lastday = 0;
        for (int i = 0; i <= nv; i++) {
            int w = i < nv && V[i].start ? (int)((V[i].start / 1440 - first) / 7) : -2;
            if (i < nv && !V[i].start) continue;
            if ((w != wk || i == nv) && wk >= 0) {
                printf("%4d  %4u %4u  %6u | %3d%% %3d%% %4d%% %4d%% %4d%% %3d%% | %3u %4u %6u %5u | %6u %5u %4u\n", wk + 1, d7, m7 / 60, v7,
                       pct(k7[DA_MOVE], t7), pct(k7[DA_DIG], t7), pct(k7[DA_BUILD], t7), pct(k7[DA_FIGHT], t7), pct(k7[DA_PHOTO], t7),
                       pct(k7[DA_MENU], t7), lit, ask, ph, fi, la, al, pe);
                d7 = m7 = v7 = t7 = lit = ask = ph = fi = 0;
                memset(k7, 0, sizeof k7);
                lastday = 0;
            }
            if (i == nv) break;
            wk = w;
            const diary_t *r = &V[i];
            uint32_t day = r->start / 1440 + 1;
            if (day != lastday) { d7++; lastday = day; }
            m7 += r->secs; v7++;
            for (int k = 0; k < NDA; k++) { k7[k] += r->act[k]; t7 += r->act[k]; }
            lit += r->lit; ask += r->asked; ph += r->photos; fi += r->finds;
            la = r->lit_all; al = r->album; pe = r->pets;
        }
        printf("(lights, finds, pets: where the newest visit of the week left them)\n");
    }
    if (!named && !as_csv && load_tally("saves/blob17.bin", false)) tally_report();
    return 0;
}
