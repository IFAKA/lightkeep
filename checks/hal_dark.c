/*
 * hal_dark.c - the hunters' night at a town (LIFE.md 14), as a model: siege.c's own dark_* rules (no world), over
 * towns drawn as the world makes them, so the bands are the game's code.
 *
 * A town: its cell's pack (life_pack of 64..256 hunters, 128 the usual), its boldness (the gene of its land, 56..119,
 * plus what it has learned of your food, 0..120), its hunger (0..1), the share of its hunters big enough to break a
 * wall (0..40%), and which of its eight ways run through wet land (a hunter born there swims; a quarter of them).
 * The ways rank by darkness; a hunter picks one by rank (half the darkest), is tested at the mouth, and if held goes
 * round to the darkest it has not tried, up to 3; held at all, it comes once more, later. Through: a bite.
 *
 *   rules    each answer as a physical test; going round; a big one breaks the wall it passes
 *   ways     with no answers the bites are at the darkest ways
 *   light    a light at the darkest way moves losses to the next ways, not to zero
 *   wall     a wall at every way: only the big get in; an iron one holds them too
 *   water    water at every way: only the swimmers (born on wet land) get in, by the wet ways
 *   bold     a bolder cell crosses light; a shy one does not; a dog holds more of a fed one than light
 *   trap     a trap at the darkest way takes one of the night, not the night
 *   book     luck and your choices add up to the bites less what the cell's best answer would have let in
 *   bands    with 4 answers a night, a reader of the ways and the cell (the NIGHTS tab: darkest ways, the pack, how
 *            bold) holds 70-85% of nights at DK_HELD bites or fewer (74% at 2); a gut player (the same dark ways, any answer)
 *            10-30% (16%), none under 5%: reading the cell is the night's skill (--scan: 3 bites would give 85% / 31%)
 *   --lands  a region's land takes one answer (dark_land): a reader holds 40% or more there, no more than at home
 *            (ASH, no water, is the hardest: 48%)
 *
 * usage: build/dark                 the checks (exit 1 on a failure; last line PASS)
 *        build/dark --lands         the region lands' checks (last line PASS)
 *        build/dark --held H --acts A --nights N   one line: held % by policy (none, gut, reader)
 *        build/dark --scan          held % by DK_HELD 0..5 with 4 answers (how DK_HELD was chosen)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { int pack, bold; float hunger, big; uint8_t wet[DK_WAYS]; } town_t;   /* ways by rank: 0 the darkest */
static const uint8_t ORDER[DK_WAYS] = { 0, 1, 2, 3, 4, 5, 6, 7 };

static town_t draw_town(uint32_t *s)
{
    town_t t;
    t.pack = life_pack(64 + (int)(dark_unit(s) * 193));
    t.bold = 56 + (int)(dark_unit(s) * 64) + 8 * (int)(dark_unit(s) * 16);
    t.hunger = dark_unit(s);
    t.big = 0.4f * dark_unit(s);
    for (int w = 0; w < DK_WAYS; w++) t.wet[w] = dark_unit(s) < 0.25f;
    return t;
}

/* one night: each hunter of the pack, by its rank and its luck; at[w]: bites by way, big_in[big]: bites by size (may be
   NULL); trap: the first to come by that rank falls in (-1 none); returns the bites */
static int night(const town_t *t, const int defs0[DK_WAYS], int lb, uint32_t *s, int at[DK_WAYS], int big_in[2], int trap)
{
    int defs[DK_WAYS], bites = 0;
    memcpy(defs, defs0, sizeof defs);
    for (int i = 0; i < t->pack; i++) {
        int b = dark_bold(t->bold, t->hunger, i, t->pack);
        bool big = dark_unit(s) < t->big;
        if (!dark_comes(b, 1)) continue;
        int rank = dark_pick(DK_WAYS, s);
        dark_raider_t r = { big ? 60.0f : 20.0f, (uint8_t)b, t->wet[rank] };
        if (trap == rank) { trap = -1; continue; }
        int w = dark_try(&r, rank, ORDER, defs, lb);
        if (w < 0) { rank = dark_pick(DK_WAYS, s); w = dark_try(&r, rank, ORDER, defs, lb); }   /* once more, later */
        if (w < 0) continue;
        bites++;
        if (at) at[w]++;
        if (big_in) big_in[big]++;
    }
    return bites;
}

/* a reader's answers: it reads the cell (how many, how bold, how big, which ways are wet) and the ways' darkness, and
   answers the A darkest ways with the pair (one answer at the dry ways, one at the wet, of those the land allows) that
   lets fewest in over nights it plays in its head (its own dice, not tonight's) */
static void reader(const town_t *t, int acts, int allow, int lb, int defs[DK_WAYS])
{
    float best = 1e9f;
    int pick[2] = { 0, 0 };
    for (int dry = DEF_WALL; dry <= DEF_LIGHT; dry <<= 1)
        for (int wet = DEF_WALL; wet <= DEF_LIGHT; wet <<= 1) {
            if (!(allow & dry) || !(allow & wet)) continue;
            int d[DK_WAYS] = { 0 }, b = 0;
            for (int w = 0; w < acts && w < DK_WAYS; w++) d[w] = t->wet[w] ? wet : dry;
            uint32_t s = 0xC0FFEEu;
            for (int q = 0; q < 32; q++) b += night(t, d, lb, &s, NULL, NULL, -1);
            if (b < best) { best = (float)b; pick[0] = dry; pick[1] = wet; }
        }
    memset(defs, 0, sizeof(int) * DK_WAYS);
    for (int w = 0; w < acts && w < DK_WAYS; w++) defs[w] = pick[t->wet[w]];
}
/* a gut player sees the dark ways too (trees are plain to see) but answers without reading the cell: any answer */
static void gut(int acts, int allow, uint32_t *s, int defs[DK_WAYS])
{
    memset(defs, 0, sizeof(int) * DK_WAYS);
    for (int w = 0; w < acts && w < DK_WAYS; w++) {
        int d;
        do d = 1 << (int)(dark_unit(s) * 3); while (!(allow & d));
        defs[w] = d;
    }
}

/* held share of nights by policy (0 none, 1 gut, 2 reader) over n towns, a night each, the same draw for each */
static void bands(int held_at, int acts, int allow, int n, float held[3], float bites[3])
{
    int h[3] = { 0 }, b[3] = { 0 };
    for (int q = 0; q < n; q++) {
        uint32_t s = 0x9E3779B9u * (uint32_t)(q + 1);
        town_t t = draw_town(&s);
        int defs[3][DK_WAYS];
        memset(defs[0], 0, sizeof defs[0]);
        gut(acts, allow, &s, defs[1]);
        reader(&t, acts, allow, DK_LIGHT_BOLD, defs[2]);
        for (int p = 0; p < 3; p++) {
            uint32_t sn = s;
            int x = night(&t, defs[p], DK_LIGHT_BOLD, &sn, NULL, NULL, -1);
            b[p] += x; h[p] += x <= held_at;
        }
    }
    for (int p = 0; p < 3; p++) { held[p] = 100.0f * h[p] / n; bites[p] = (float)b[p] / n; }
}

static int lands(int nights)
{
    static const struct { const char *name; int rule; } L[] = { { "HOME", -1 }, { "ASH", MR_ASH }, { "BARE", MR_BARE }, { "DARK", MR_DARK } };
    float home = 0;
    for (int i = 0; i < 4; i++) {
        dark_land_t l;
        dark_land(L[i].rule < 0 ? 0 : 1 << L[i].rule, &l);
        float held[3], bites[3];
        bands(DK_HELD, 4, l.defs, nights, held, bites);
        printf("%-4s (answers %s%s%s): none %.0f%%, gut %.0f%%, reader %.0f%% (%.2f bites)\n", L[i].name, l.defs & DEF_WALL ? "WALL " : "",
               l.defs & DEF_WATER ? "WATER " : "", l.defs & DEF_LIGHT ? "LIGHT" : "", (double)held[0], (double)held[1], (double)held[2], (double)bites[2]);
        if (i == 0) { home = held[2]; continue; }
        CHECK(held[2] <= home + 1 && held[2] >= 40, "%s: a land that takes an answer holds no more nights than home, 40%% or more with a reader (%.0f of %.0f)", L[i].name, (double)held[2], (double)home);
        CHECK(held[2] - held[1] >= 10, "%s: reading still pays (%.0f vs %.0f)", L[i].name, (double)held[2], (double)held[1]);
    }
    dark_land_t a;
    dark_land(1 << MR_ASH | 1 << MR_FLOOD, &a);
    CHECK(!a.flood && !(a.defs & DEF_WATER), "ASH dries a FLOOD land's water");
    printf("%d checks, %d failed\n%s\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
    int held_at = DK_HELD, acts = 4, nights = 20000;
    bool scan = false, line = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--held") && i + 1 < argc) { held_at = atoi(argv[++i]); line = true; }
        else if (!strcmp(argv[i], "--acts") && i + 1 < argc) { acts = atoi(argv[++i]); line = true; }
        else if (!strcmp(argv[i], "--nights") && i + 1 < argc) { nights = atoi(argv[++i]); line = true; }
        else if (!strcmp(argv[i], "--scan")) scan = true;
        else if (!strcmp(argv[i], "--lands")) return lands(nights);
    }
    if (scan || line) {
        for (int h = scan ? 0 : held_at; h <= (scan ? 5 : held_at); h++) {
            float held[3], bites[3];
            bands(h, acts, DEF_WALL | DEF_WATER | DEF_LIGHT, nights, held, bites);
            printf("held at %d bites, %d answers: none %.0f%% (%.2f bites), gut %.0f%% (%.2f), reader %.0f%% (%.2f)\n", h, acts, (double)held[0], (double)bites[0],
                   (double)held[1], (double)bites[1], (double)held[2], (double)bites[2]);
        }
        return 0;
    }

    /* ---------- the rules, one hunter ---------- */
    dark_raider_t small = { 20, 150, 0 }, bigr = { 60, 150, 0 }, swim = { 20, 150, 1 }, shy = { 20, 90, 0 }, boldest = { 20, 200, 0 };
    CHECK(!dark_pass(&small, DEF_WALL, DK_LIGHT_BOLD) && dark_pass(&bigr, DEF_WALL, DK_LIGHT_BOLD) && !dark_pass(&bigr, DEF_WALL | DEF_IRON, DK_LIGHT_BOLD),
          "a wall holds the small; the big breaks it; iron holds it too");
    CHECK(!dark_pass(&small, DEF_WATER, DK_LIGHT_BOLD) && dark_pass(&swim, DEF_WATER, DK_LIGHT_BOLD), "water holds what does not swim");
    CHECK(!dark_pass(&shy, DEF_LIGHT, DK_LIGHT_BOLD) && dark_pass(&small, DEF_LIGHT, DK_LIGHT_BOLD) && !dark_pass(&small, DEF_LIGHT, DK_DOG_BOLD),
          "light holds the shy; a GUARD town's light bolder ones");
    CHECK(!dark_pass(&small, DEF_DOG, DK_LIGHT_BOLD) && dark_pass(&boldest, DEF_DOG, DK_LIGHT_BOLD), "a dog holds all but the boldest");
    CHECK(dark_stopper(&bigr, DEF_WALL | DEF_WATER, DK_LIGHT_BOLD) == DEF_WATER && dark_stopper(&swim, DEF_WALL | DEF_WATER, DK_LIGHT_BOLD) == DEF_WALL,
          "every answer at a mouth counts");
    CHECK(!dark_comes(DK_COME_BOLD - 1, 1) && dark_comes(DK_COME_BOLD, 1) && !dark_comes(200, 0), "a hunter comes if bold enough and there is food");
    {
        int defs[DK_WAYS] = { DEF_WALL, DEF_WALL, DEF_OPEN, 0, 0, 0, 0, 0 };
        CHECK(dark_try(&small, 0, ORDER, defs, DK_LIGHT_BOLD) == 2, "held, it goes round to the darkest way it has not tried");
        defs[2] = DEF_WALL;
        CHECK(dark_try(&small, 0, ORDER, defs, DK_LIGHT_BOLD) == -1, "held at 3 ways: it goes home");
        CHECK(dark_try(&bigr, 1, ORDER, defs, DK_LIGHT_BOLD) == 1 && defs[1] == DEF_OPEN, "a big one breaks the wall it passes: open for the rest");
        defs[0] = DEF_WALL | DEF_IRON;
        CHECK(dark_try(&bigr, 0, ORDER, defs, DK_LIGHT_BOLD) == 1 && defs[0] == (DEF_WALL | DEF_IRON), "iron does not break");
    }
    {
        uint32_t s = 7; int n[DK_WAYS] = { 0 };
        for (int i = 0; i < 100000; i++) n[dark_pick(DK_WAYS, &s)]++;
        CHECK(n[0] > 48000 && n[0] < 52000 && n[1] > 23000 && n[1] < 27000, "a hunter picks the darkest way half the time, the next a quarter (%d, %d)", n[0], n[1]);
    }

    /* ---------- the ways, the answers ---------- */
    const int N = 20000;
    town_t usual = { 5, 120, 0.3f, 0.2f, { 0 } };
    usual.wet[5] = usual.wet[6] = 1;
    int none[DK_WAYS] = { 0 }, lit[DK_WAYS] = { DEF_LIGHT }, at0[DK_WAYS] = { 0 }, at1[DK_WAYS] = { 0 }, b0 = 0, b1 = 0;
    {
        uint32_t s = 11, s1 = 11;
        for (int i = 0; i < N; i++) { b0 += night(&usual, none, DK_LIGHT_BOLD, &s, at0, NULL, -1); b1 += night(&usual, lit, DK_LIGHT_BOLD, &s1, at1, NULL, -1); }
        printf("no answers: %.2f bites a night, by rank %d %d %d %d ...; a light at the darkest: %.2f, by rank %d %d %d\n", (double)b0 / N, at0[0], at0[1], at0[2],
               at0[3], (double)b1 / N, at1[0], at1[1], at1[2]);
        CHECK(at0[0] > at0[1] && at0[1] > at0[2] && at0[2] > at0[3] && at0[0] * 10 > b0 * 4, "with no answers the bites are at the darkest ways (%d of %d)", at0[0], b0);
        CHECK(at1[0] < at0[0] && at1[1] > at0[1] && b1 * 20 > b0 * 19, "one light at the darkest moves the bites to the next way, not away (%.2f of %.2f; next way %d from %d)",
              (double)b1 / N, (double)b0 / N, at1[1], at0[1]);
    }
    {
        int walls[DK_WAYS], water[DK_WAYS], iron[DK_WAYS], big_in[2] = { 0 }, wb = 0, ib = 0, wt = 0, ws = 0, wat[DK_WAYS] = { 0 };
        town_t small_only = usual;
        small_only.big = 0;
        for (int w = 0; w < DK_WAYS; w++) { walls[w] = DEF_WALL; water[w] = DEF_WATER; iron[w] = DEF_WALL | DEF_IRON; }
        uint32_t s = 12;
        for (int i = 0; i < N; i++) {
            wb += night(&usual, walls, DK_LIGHT_BOLD, &s, NULL, big_in, -1);
            ws += night(&small_only, walls, DK_LIGHT_BOLD, &s, NULL, NULL, -1);
            ib += night(&usual, iron, DK_LIGHT_BOLD, &s, NULL, NULL, -1);
            wt += night(&usual, water, DK_LIGHT_BOLD, &s, wat, NULL, -1);
        }
        printf("a wall at every way: %.2f bites (%d small, %d big); iron %d; water at every way %.2f (%d of %d by the wet ways)\n", (double)wb / N, big_in[0], big_in[1],
               ib, (double)wt / N, wat[5] + wat[6], wt);
        CHECK(ws == 0 && big_in[1] > 0 && big_in[0] > 0 && ib == 0, "a ring of walls: none of a pack with no big one (%d); a big one breaks in and the rest follow (%d, %d); iron holds all (%d)",
              ws, big_in[1], big_in[0], ib);
        CHECK(wt > 0 && wat[5] + wat[6] == wt, "a ring of water: only the swimmers, by the wet ways (%d of %d)", wat[5] + wat[6], wt);
    }
    {
        int lights[DK_WAYS], dogs[DK_WAYS], bs = 0, bb = 0, bd = 0;
        for (int w = 0; w < DK_WAYS; w++) { lights[w] = DEF_LIGHT; dogs[w] = DEF_DOG; }
        town_t sh = usual, fed = usual;
        sh.bold = 70; fed.bold = 140;
        uint32_t s = 13;
        for (int i = 0; i < N; i++) {
            bs += night(&sh, lights, DK_LIGHT_BOLD, &s, NULL, NULL, -1);
            bb += night(&fed, lights, DK_LIGHT_BOLD, &s, NULL, NULL, -1);
            bd += night(&fed, dogs, DK_LIGHT_BOLD, &s, NULL, NULL, -1);
        }
        printf("lights at every way: a shy cell %.2f bites, a fed one %.2f; dogs against the fed %.2f\n", (double)bs / N, (double)bb / N, (double)bd / N);
        CHECK(bb >= 3 * bs && bs > 0, "a bolder cell crosses light; a shy one does not (%.2f, %.2f)", (double)bb / N, (double)bs / N);
        CHECK(bd * 2 <= bb, "a dog holds more of a bold cell than light (%.2f, %.2f)", (double)bd / N, (double)bb / N);
    }
    {
        int bt = 0, bn = 0;
        uint32_t a = 14, c = 14;
        for (int i = 0; i < N; i++) { bn += night(&usual, none, DK_LIGHT_BOLD, &a, NULL, NULL, -1); bt += night(&usual, none, DK_LIGHT_BOLD, &c, NULL, NULL, 0); }
        printf("a trap at the darkest way: %.2f bites (%.2f without)\n", (double)bt / N, (double)bn / N);
        CHECK(bt < bn && bt * 10 > bn * 6, "a trap takes one of the night, not the night (%.2f of %.2f)", (double)bt / N, (double)bn / N);
    }
    {
        dark_raider_t r[3] = { { 20, 150, 0 }, { 60, 150, 0 }, { 20, 90, 1 } };
        int defs[3] = { DEF_WALL, DEF_WATER, DEF_LIGHT };
        float ex[3] = { 1.0f, 1.2f, 0.8f }, luck, ch;
        dark_book(r, 3, defs, ex, 3, 3, DK_LIGHT_BOLD, &luck, &ch);
        CHECK(luck + ch > 3 - 0.8f - 0.01f && luck + ch < 3 - 0.8f + 0.01f && luck > 1.19f && luck < 1.21f, "luck + choices = bites - the best answer's expected (%.2f + %.2f)",
              (double)luck, (double)ch);
    }

    {   /* what a raider takes by its mass and hunger (life.h life_intake: Kleiber 1932, Nagy 1987; a 5 kg fox fed takes the old 2) */
        int fox = life_intake(5.0f, 0), wolf = life_intake(40.0f, 0), bear = life_intake(300.0f, 0), fox_h = life_intake(5.0f, 1), wolf_h = life_intake(40.0f, 1);
        printf("a night's food from the store: fox 5 kg %d (starved %d), wolf 40 kg %d (starved %d), bear 300 kg %d\n", fox, fox_h, wolf, wolf_h, bear);
        CHECK(fox == 2 && wolf > fox && bear > wolf && fox_h > fox && wolf_h > wolf, "a bigger or hungrier raider takes more, a fed fox the old 2");
        CHECK(wolf >= 8 && wolf <= 11 && bear >= 40 && bear <= 47, "intake goes as mass^0.75 (wolf %d of 9, bear %d of 43)", wolf, bear);
    }

    /* ---------- the bands: DK_HELD from the model ---------- */
    float held[3], bites[3];
    bands(DK_HELD, 4, DEF_WALL | DEF_WATER | DEF_LIGHT, nights, held, bites);
    printf("over %d towns, 4 answers, held at %d bites or fewer: none %.0f%% (%.2f bites), gut %.0f%% (%.2f), reader %.0f%% (%.2f)\n", nights, DK_HELD,
           (double)held[0], (double)bites[0], (double)held[1], (double)bites[1], (double)held[2], (double)bites[2]);
    CHECK(held[2] >= 70 && held[2] <= 85, "a reader holds 70-85%% (%.0f)", (double)held[2]);
    CHECK(held[1] >= 10 && held[1] <= 30, "a gut player 10-30%% (%.0f)", (double)held[1]);
    CHECK(held[2] - held[1] >= 40 && held[0] < 5, "reading the cell is worth 40 points; doing nothing holds under 5%% (%.0f)", (double)held[0]);

    printf("%d checks, %d failed\n%s\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
