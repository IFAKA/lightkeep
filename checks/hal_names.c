/*
 * hal_names.c - test host for names in the LIGHTKEEP game (words.c, the letter
 * entry and the ideas in menus.c): the word lists, a pet's ideas, the grey
 * letter an empty slot starts at, completing a word (R takes it, L shows
 * another, the shown word kept while it fits), erasing, leaving, a world's
 * name, a mark's, and a keyboard typing in every entry (codes too). Driven
 * through the real input path; every frame is also checked like the selftest
 * (dirty-rect LCD == full render). Prints what a name costs in presses on a
 * pad, before (rolling from A every slot) and now.
 *
 * usage: build/names [shot dir]   (exit status 1 on a failure; with a dir, PPM screenshots)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "svc_mem.h"
#include "../games/lightkeep/lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails, presses;
static const char *dir;
static bool kbm;                           /* as if from the keyboard: hints name its keys */

uint32_t hal_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u);
}

void hal_present_rect(const uint16_t *fb, rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(&lcd[y * SCREEN_W + r.x], &fb[y * SCREEN_W + r.x], (size_t)r.w * 2);
}

void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }

static void shot(const char *name)
{
    if (!dir) return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint16_t c = lcd[i];
        unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                (unsigned char)((c & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step(uint16_t held, char text)
{
    input_t in = {0};
    in.held = held;
    in.kbm = kbm;
    in.text = text;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}

static void idle(int n) { while (n--) step(0, 0); }
static void tap(uint16_t b) { step(b, 0); step(0, 0); presses++; }
static void downs(int n) { while (n--) tap(BTN_DOWN); }
/* A named pet opens its wardrobe (a hat for the new friend): leave it before the next name. */
static void names_open_(int kind, int arg) { for (int i = 0; i < 3 && scr == SC_WARDROBE; i++) tap(BTN_B); names_open(kind, arg); }
#define names_open names_open_
#define IN_PLAY (scr == SC_PLAY || scr == SC_WARDROBE)   /* (a named pet's wardrobe is still the world) */
static void type(const char *s) { for (; *s; s++) { step(0, *s); step(0, 0); } }

static void pet_now(char *nm) { pet_name(&M.pets[0], nm); }

/* ---------- a player on a pad, spelling w: a model of the entry built only from words.c ---------- */

static const char letters[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";

static int roll_dist(char from, char to)   /* presses up (+) or down (-) on the wheel */
{
    int a = (int)(strchr(letters, from) - letters), b = (int)(strchr(letters, to) - letters), n = 27;
    int d = ((b - a) % n + n) % n;
    return d <= n / 2 ? d : d - n;
}

static void roll(char from, char to)
{
    int d = roll_dist(from, to);
    for (; d > 0; d--) tap(BTN_UP);
    for (; d < 0; d++) tap(BTN_DOWN);
}

/* In the entry, empty: few presses to w, ending with START. R as soon as w is among the
   first 4 grey words (L to it). */
static void spell(int kind, const char *w)
{
    int len = (int)strlen(w), a = 0, cnt = 0;
    char typed[9] = {0}, ghost[9];
    for (int n = 0; n < len; n++) {
        words_complete(kind, typed, n, 0, ghost, &cnt);
        for (a = 0; a < cnt && a < 4; a++) if (words_complete(kind, typed, n, a, ghost, NULL) && !strcmp(ghost, w)) break;
        if (a < cnt && a < 4) { while (a--) tap(BTN_L); tap(BTN_R); break; }
        int g = words_complete(kind, typed, n, 0, ghost, NULL);
        char p = g ? ghost[n] : words_next(n ? typed[n - 1] : ' ');
        typed[n] = w[n];
        if (p == w[n]) {                   /* A takes the grey letter (on the last slot: done) */
            tap(BTN_A);
            if (n == 7) return;
            continue;
        }
        roll(p, w[n]);                     /* rolling an empty slot gives it a letter */
        if (n < len - 1) tap(BTN_A);       /* (on to the next slot) */
    }
    tap(BTN_START);
}

static int old_cost(const char *w)         /* before: every slot started at A (blank), A between, START at the end */
{
    int c = 0, n = (int)strlen(w);
    for (int i = 0; i < n; i++) { int d = roll_dist(' ', w[i]); c += d < 0 ? -d : d; }
    return c + n;
}

/* A new pet through the real path (two treats), its ideas on screen. */
static void tame(int slot)
{
    mobs_clear();
    mobs[0] = (mob_t){.type = MOB_BUNNY, .hp = 10, .mx = 1};
    mobs[0].x = P.x + fcos(P.yaw) * 2.6f; mobs[0].z = P.z + fsin(P.yaw) * 2.6f;
    mobs[0].y = (float)colh_at(ffloor(mobs[0].x), ffloor(mobs[0].z));
    P.inv[P.sel] = (slot_t){I_SEEDS, 5, 0};
    memset(&M.pets[slot], 0, sizeof M.pets[slot]);
    mob_use(0, I_SEEDS);
    mob_use(0, I_SEEDS);
    idle(2);
}

static bool in_list(int list, const char *w)
{
    for (int i = 0; i < words_n(list); i++) if (!strcmp(words_at(list, i), w)) return true;
    return false;
}

int main(int argc, char **argv)
{
    if (argc > 1) { dir = argv[1]; mkdir(dir, 0755); }
    char nm[16], g[9], g2[9];
    int cnt;

    /* ---------- the lists: short, plain letters, no repeats; the next-letter table matches them ---------- */
    int counts[27][26] = {{0}};
    for (int l = 0; l < NWL; l++) {
        CHECK(words_n(l) > 0, "list %d has words", l);
        for (int i = 0; i < words_n(l); i++) {
            const char *w = words_at(l, i);
            int n = (int)strlen(w);
            bool ok = n >= 2 && n <= 8 && w[0] != ' ' && w[n - 1] != ' ';
            for (int k = 0; k < n; k++) ok &= (w[k] >= 'A' && w[k] <= 'Z') || (w[k] == ' ' && l >= WL_PLACES);
            CHECK(ok, "list %d: \"%s\" is 2-8 letters", l, w);
            for (int j = 0; j < i; j++) CHECK(strcmp(words_at(l, j), w), "list %d: \"%s\" twice", l, w);
            for (int k = 0; k < n; k++)
                if (w[k] != ' ') counts[k && w[k - 1] != ' ' ? w[k - 1] - 'A' + 1 : 0][w[k] - 'A']++;
        }
    }
    for (int p = 0; p < 27; p++) {
        int best = 0;
        for (int c = 1; c < 26; c++) if (counts[p][c] > counts[p][best]) best = c;
        char prev = p ? (char)('A' + p - 1) : ' ', want = counts[p][best] ? (char)('A' + best) : 'A';
        CHECK(words_next(prev) == want, "after '%c' the likeliest letter is %c (table: %c)", prev, want, words_next(prev));
    }
    CHECK(words_complete(E_PET_NAME, "MA", 2, 0, g, &cnt) == 3 && !strcmp(g, "MAX") && cnt > 1, "MA: MAX first (%s, %d)", g, cnt);
    CHECK(words_complete(E_PET_NAME, "MAX", 3, 0, g, &cnt) == 0 && cnt == 0, "MAX: nothing longer");
    CHECK(words_complete(E_PET_NAME, "Q", 0, 0, g, &cnt) == 0, "nothing typed: no word yet");
    CHECK(words_complete(E_MARK_NAME, "TRE", 3, 0, g, NULL) && !strcmp(g, "TREASURE"), "marks: TRE is TREASURE (%s)", g);
    CHECK(words_complete(E_PIN_NEW, "1", 1, 0, g, NULL) == 0, "a PIN completes nothing");
    words_complete(E_PET_NAME, "B", 1, 2, g, NULL);
    CHECK(words_rank(E_PET_NAME, "B", 1, g) == 2 && words_rank(E_PET_NAME, "B", 1, "ZEUS") == -1 &&
          words_rank(E_PET_NAME, "BI", 2, g) == words_rank(E_PET_NAME, "BI", 2, g), "a word's rank among the completions");
    for (int a = 0; words_complete(E_WORLD_NAME, "S", 1, 0, g, &cnt), a < cnt; a++) {   /* every word once */
        words_complete(E_WORLD_NAME, "S", 1, a, g, NULL);
        for (int b = 0; b < a; b++) { words_complete(E_WORLD_NAME, "S", 1, b, g2, NULL); CHECK(strcmp(g, g2), "S: %s shown twice", g); }
    }

    /* ---------- a world to tame pets in ---------- */
    runner_init();
    idle(3);
    chosen_seed = 4343;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(20);
    P.pitch = -0.5f;

    /* ---------- a new pet: its ideas; START keeps the name it got ---------- */
    tame(0);
    CHECK(scr == SC_NAMES && M.pets[0].type == MOB_BUNNY, "a new pet: its name ideas (scr %d)", scr);
    CHECK(!game_wants_text(), "the ideas are a list, not a text field");
    pet_now(nm);
    char given[16];
    strcpy(given, nm);
    CHECK(in_list(WL_PET_IDEAS, nm), "it came with a name from the ideas (%s)", nm);
    shot("01-pet-ideas");
    tap(BTN_START);
    pet_now(nm);
    CHECK(IN_PLAY && !strcmp(nm, given), "START: it keeps %s (%s)", given, nm);

    /* ---------- an idea from the list; R shows others ---------- */
    names_open(E_PET_NAME, 0);
    downs(2); tap(BTN_A);                                  /* the first idea */
    pet_now(nm);
    CHECK(IN_PLAY && in_list(WL_PET_IDEAS, nm) && strcmp(nm, given), "an idea taken: %s", nm);
    names_open(E_PET_NAME, 0);
    tap(BTN_R);
    shot("02-pet-new-ideas");
    tap(BTN_A);
    pet_now(nm);
    CHECK(IN_PLAY && in_list(WL_PET_IDEAS, nm), "R, then A: another idea (%s)", nm);

    /* ---------- TYPE A NAME: the empty slot starts at the likeliest letter (grey); A takes it ---------- */
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    CHECK(scr == SC_ENTRY && game_wants_text(), "TYPE A NAME: the letters, a text field (scr %d)", scr);
    shot("03-entry-empty");
    tap(BTN_A); tap(BTN_START);
    pet_now(nm);
    char one[2] = {words_next(' '), 0};
    CHECK(IN_PLAY && !strcmp(nm, one), "A took the grey letter: %s (%s)", one, nm);

    /* ---------- the grey word: R takes it; L shows another; B erases; SELECT and an empty B leave ---------- */
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    roll(words_next(' '), 'B');                            /* B */
    words_complete(E_PET_NAME, "B", 1, 0, g, &cnt);
    CHECK(cnt > 2, "B: several words (%d)", cnt);
    shot("04-entry-ghost");
    tap(BTN_L);
    words_complete(E_PET_NAME, "B", 1, 1, g2, NULL);
    shot("05-entry-another");
    tap(BTN_R); tap(BTN_START);
    pet_now(nm);
    CHECK(IN_PLAY && !strcmp(nm, g2), "L, then R: the second B word, %s (%s)", g2, nm);

    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    roll(words_next(' '), 'B');
    tap(BTN_L);                                            /* the second B word... */
    tap(BTN_A);                                            /* ...its next letter taken: still that word */
    tap(BTN_R); tap(BTN_START);
    pet_now(nm);
    CHECK(!strcmp(nm, g2), "a letter of the shown word keeps it shown: %s (%s)", g2, nm);

    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    tap(BTN_A); tap(BTN_A); tap(BTN_A);                    /* three letters */
    tap(BTN_B); tap(BTN_B);                                /* two erased */
    tap(BTN_START);
    pet_now(nm);
    CHECK(strlen(nm) == 1 && nm[0] == words_next(' '), "B erased the last two (%s)", nm);

    strcpy(given, nm);
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    tap(BTN_A);
    tap(BTN_SELECT);
    CHECK(scr == SC_NAMES, "SELECT leaves the letters: the ideas again (scr %d)", scr);
    tap(BTN_A);                                            /* (still on TYPE A NAME) */
    tap(BTN_B);
    CHECK(scr == SC_NAMES, "B with nothing typed: the ideas again (scr %d)", scr);
    tap(BTN_B);
    pet_now(nm);
    CHECK(IN_PLAY && !strcmp(nm, given), "B on the ideas: the name stays (%s)", nm);

    /* ---------- what a name costs on a pad ---------- */
    static const char *const tries[] = {"BISCUIT", "MAX", "LUNA", "CHARLIE", "OREO", "SNOWBALL", "PEANUT", "EMMA", "SANTI",
                                        "ZORBLAX", "QUIBBLE", "FROGMAN", "TIMMY"};   /* (the last four are in no list) */
    int sum_old[2] = {0}, sum_new[2] = {0}, ntry[2] = {0};
    for (int i = 0; i < (int)(sizeof tries / sizeof *tries); i++) {
        names_open(E_PET_NAME, 0);
        downs(1); tap(BTN_A);
        presses = 0;
        spell(E_PET_NAME, tries[i]);
        pet_now(nm);
        CHECK(IN_PLAY && !strcmp(nm, tries[i]), "spelled on a pad: %s (%s)", tries[i], nm);
        int listed = in_list(WL_PETS, tries[i]) || in_list(WL_PET_IDEAS, tries[i]);
        printf("  %-9s %2d presses (before: %2d)%s\n", tries[i], presses, old_cost(tries[i]), listed ? "" : "  (in no list)");
        sum_old[listed] += old_cost(tries[i]); sum_new[listed] += presses; ntry[listed]++;
    }
    for (int l = 1; l >= 0; l--)
        printf("  %s: %.1f presses on average, before %.1f (%d%% fewer)\n", l ? "a listed name" : "any other", (double)sum_new[l] / ntry[l],
               (double)sum_old[l] / ntry[l], 100 - 100 * sum_new[l] / sum_old[l]);
    CHECK(sum_new[1] * 2 < sum_old[1], "a listed name: at least half the presses saved (%d vs %d)", sum_new[1], sum_old[1]);
    CHECK(sum_new[0] <= sum_old[0] * 11 / 10, "any other: not more than before (%d vs %d)", sum_new[0], sum_old[0]);

    /* ---------- a keyboard: types straight in; Tab (R) takes the word; Backspace (B) erases ---------- */
    kbm = true;
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    type("B");
    shot("06-entry-keys-more");                            /* several words: Shift+Tab shows another */
    type("IS");
    shot("06-entry-keys");
    tap(BTN_KEY_R); tap(BTN_START);
    pet_now(nm);
    CHECK(!strcmp(nm, "BISCUIT"), "typed BIS, Tab: BISCUIT (%s)", nm);
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    type("maxz");                                          /* (the host sends capitals; anything else is not a letter here) */
    type("MAXZ");
    tap(BTN_B);
    tap(BTN_START);
    pet_now(nm);
    CHECK(!strcmp(nm, "MAX"), "typed MAXZ, Backspace: MAX (%s)", nm);
    names_open(E_PET_NAME, 0);
    downs(1); tap(BTN_A);
    type("ABCDEFGHIJ");                                    /* more than fits: the last slot takes the rest */
    tap(BTN_START);
    pet_now(nm);
    CHECK(!strcmp(nm, "ABCDEFGJ"), "8 letters at most (%s)", nm);
    kbm = false;

    /* ---------- a mark: its names first; TYPE A NAME completes places ---------- */
    CHECK(scr == SC_WARDROBE, "a pet named in the world opens its wardrobe (scr %d)", scr);
    while (scr == SC_WARDROBE) tap(BTN_B);
    tap(BTN_START); downs(2); tap(BTN_A);                  /* PLACES */
    CHECK(scr == SC_PLACES, "PLACES (scr %d)", scr);
    tap(BTN_A); downs(1); tap(BTN_A);                      /* MARK THIS SPOT, TYPE A NAME */
    type("TRE");
    tap(BTN_KEY_R); tap(BTN_START);
    places_name(SP_MARK, 1, nm, sizeof nm);
    CHECK(scr == SC_PLACES && !strcmp(nm, "TREASURE"), "a mark typed TRE + Tab: %s", nm);
    while (scr != SC_PLAY) tap(BTN_B);

    /* ---------- codes and PINs: typed too, only what each slot takes ---------- */
    entry_open(E_WORLD_CODE, 0);
    char code[8];
    code_text(123456, 6, code);
    type(code);
    tap(BTN_START);
    CHECK(chosen_seed == 123456, "a world code typed: %s (seed %u)", code, (unsigned)chosen_seed);
    entry_open(E_PIN_NEW, 0);
    type("4X21");                                          /* (X is no digit: skipped) */
    type("9");
    tap(BTN_START);
    CHECK(S.pin == 4219 + 1, "a PIN typed: 4219 (stored %u)", S.pin);
    entry_open(E_PIN_NEW, 0);
    tap(BTN_SELECT);
    CHECK(IN_PLAY && S.pin == 4220, "SELECT leaves a PIN as it was");
    S.pin = 0;

    /* ---------- a new world's name: ideas, AS IT IS, or typed (letters and numbers) ---------- */
    save_world(1);
    quit_to_title();
    idle(3);
    menu_push(SC_MODE, 2);
    downs(1); tap(BTN_A);                                  /* NAME (after START) */
    CHECK(scr == SC_NAMES, "a world's name: its ideas (scr %d)", scr);
    shot("07-world-ideas");
    tap(BTN_A);                                            /* AS IT IS */
    CHECK(scr == SC_MODE, "AS IT IS: back to the new world (scr %d)", scr);
    tap(BTN_A);
    downs(2); tap(BTN_A);                                  /* the first idea */
    CHECK(scr == SC_MODE, "an idea: back to the new world (scr %d)", scr);
    tap(BTN_A);
    downs(1); tap(BTN_A);                                  /* TYPE A NAME */
    kbm = true;
    type("CAS");
    tap(BTN_KEY_R);
    type(" 2");
    shot("08-world-typed");
    tap(BTN_START);
    kbm = false;
    CHECK(scr == SC_MODE, "typed: back to the new world (scr %d)", scr);
    tap(BTN_UP); tap(BTN_A);                               /* NAME, START */
    idle(8);                                               /* (the title fades out first, 6 frames) */
    CHECK(in_world && !memcmp(S.wname[2], "CASTLE 2", 8), "the world is called %.8s", S.wname[2]);

    printf("names: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
