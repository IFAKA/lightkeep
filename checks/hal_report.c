/*
 * hal_report.c - what the play diary says (games/lightkeep/diary.c): how often the player
 * comes back, how long a visit is, how it ends and why, where the time goes, and
 * how all of it moves week by week (a driver that decays shows here first).
 *
 * usage: ./report [file]         the diary's blob (default saves/blob16.bin, the Mac's)
 *        ./report --hex [file]   the Pico's: what "blob 16" printed over USB, saved to a file
 *        ./report --csv [...]    one line per visit instead
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../games/lightkeep/lightkeep.h"

static diary_t V[DIARY_N];
static int nv;

static const char *const act_name[NDA] = {"move", "dig", "build", "fight", "photo", "menu", "still", "idle"};
static const char *const end_name[] = {"switched off", "goodbye card", "time limit", "title", "window closed"};
static const char *const why_name[NDW] = {"no answer", "it's late", "did what I wanted", "nothing new", "too hard"};
static const char *const ev_name[NDV] = {"nothing", "mined", "placed", "Gloom defeated", "photo", "find", "goal", "pet tamed",
                                         "pet's photo", "light lit", "hurt", "died"};

static int cmp_seq(const void *a, const void *b)
{
    uint32_t x = ((const diary_t *)a)->seq, y = ((const diary_t *)b)->seq;
    return x < y ? -1 : x > y;
}
static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }

static void date(uint32_t days, char *b)                 /* days since 2000-01-01 -> YYYY-MM-DD (Hinnant) */
{
    int32_t z = (int32_t)days + 10957 + 719468, era = z / 146097, doe = z - era * 146097;
    int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400;
    int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    sprintf(b, "%04d-%02d-%02d", (int)(y + (m <= 2)), m, d);
}

static int pct(unsigned a, unsigned b) { return b ? (int)((a * 100u + b / 2) / b) : 0; }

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

static bool load(const char *path, bool hex)
{
    FILE *f = fopen(path, hex ? "r" : "rb");
    if (!f) { perror(path); return false; }
    static uint8_t buf[DIARY_N * sizeof(diary_t)];
    size_t n = 0;
    if (!hex) n = fread(buf, 1, sizeof buf, f);
    else {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            size_t k = strcspn(line, "\r\n");
            line[k] = 0;
            bool all = k > 0 && k % 2 == 0;
            for (size_t i = 0; i < k; i++) all &= isxdigit((unsigned char)line[i]) != 0;
            if (!all) continue;                                 /* "blob 16: ...", "end", anything else */
            for (size_t i = 0; i < k && n < sizeof buf; i += 2) { unsigned v; sscanf(line + i, "%2x", &v); buf[n++] = (uint8_t)v; }
        }
    }
    fclose(f);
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

int main(int argc, char **argv)
{
    bool hex = false, as_csv = false;
    const char *path = "saves/blob16.bin";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--hex")) hex = true;
        else if (!strcmp(argv[i], "--csv")) as_csv = true;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            printf("usage: ./report [--hex] [--csv] [file]   (default %s; --hex: the Pico's \"blob 16\" over USB)\n", path);
            return 0;
        } else path = argv[i];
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
    for (int i = 0; i < nv; i++) {
        const diary_t *r = &V[i];
        len[i] = r->secs;
        if (r->secs > longest) longest = r->secs;
        if (r->end < 5) ends[r->end]++;
        if (r->end == DE_QUIT) { card++; if (r->why < NDW) why[r->why]++; }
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
    return 0;
}
