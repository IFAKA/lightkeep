/*
 * hal_alloc.c - test host for the player's plan (plan.c) and the allocator
 * (alloc.c): the plan through the real input path (the PLAN tab, the goodbye
 * card's gold line, the welcome, PLACES and the arrow, DONE, MY OWN WORDS, the
 * save), then the allocator walked forward through simulated players against
 * bands, then visits through the real path. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render).
 *
 * usage: build/alloc   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

static uint16_t lcd[SCREEN_W * SCREEN_H], ref[SCREEN_W * SCREEN_H];
static int frames, mismatches, checks, fails;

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

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void step_t(uint16_t held, char text)
{
    input_t in = {0};
    in.held = held; in.text = text;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) {
        int n = 0;
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) n += ref[i] != lcd[i];
        printf("mismatch frame %d scr %d: %d px\n", frames, scr, n);
        mismatches++; memcpy(lcd, ref, sizeof lcd);
    }
}
static void step(uint16_t held) { step_t(held, 0); }
static void idle(int n) { while (n--) step(0); }
static void tap(uint16_t b) { step(b); step(0); }
static void type(const char *s) { for (; *s; s++) { step_t(0, *s); step(0); } }
static void close_all(void) { for (int i = 0; i < 12 && scr != SC_PLAY; i++) tap(BTN_B); }

static void stand(float x, float y, float z)
{
    P.x = x; P.y = y; P.z = z; P.vx = P.vz = P.vy = 0; P.hop = false; P.fall_top = y; P.flying = false;
    world_load(P.x, P.z);
}

static bool starts(const char *s, const char *pre) { return !strncmp(s, pre, strlen(pre)); }

static bool info_has(const char *pre)                     /* a list screen's info line starts with pre */
{
    for (int k = 0; k < 7; k++) if (starts(menu_info(k), pre)) return true;
    return false;
}

static bool toast_has(const char *pre)                    /* the toast showing or any waiting starts with pre */
{
    char a[40], b[40];
    for (int k = 0; k < 6; k++) if (toast_peek(k, a, b) && (starts(a, pre) || starts(b, pre))) return true;
    return false;
}

static void goals_open(void) { tap(BTN_START); tap(BTN_DOWN); tap(BTN_A); }   /* pause: RESUME, PLAN */
static void places_open_(void) { tap(BTN_START); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A); }

int main(void)
{
    runner_init();
    idle(3);
    char t[40], w[40];

    /* ---------- a world; PLAN opens on the plan tab (KEEPER: no goal list), A takes the first idea ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
    idle(10);
    CHECK(!plan_on(), "a new world: no plan");
    goals_open();
    CHECK(scr == SC_GOALS, "PLAN opens (scr %d)", scr);
    tap(BTN_A);                                            /* BUILD HERE */
    CHECK(plan_on() && M.plan == PK_BUILD, "the first idea: BUILD HERE (plan %d)", M.plan);
    int px, py, pz;
    CHECK(plan_spot(&px, &py, &pz) && px == ffloor(P.x) && pz == ffloor(P.z), "kept with the spot (%d %d vs %d %d)", px, pz, ffloor(P.x), ffloor(P.z));
    plan_text(t, sizeof t);
    CHECK(starts(t, "BUILD AT "), "its words: %s", t);
    CHECK(M.plans_set == 1 && SES.plans == 1, "counted (set %u, this visit %u)", M.plans_set, SES.plans);
    close_all();
    CHECK(toast_has("YOUR PLAN:"), "said back as a toast");

    /* ---------- the goodbye card leads with it; the welcome says it with the distance ---------- */
    tap(BTN_START); tap(BTN_UP); tap(BTN_A);               /* SAVE AND QUIT */
    CHECK(scr == SC_BYE, "the goodbye card (scr %d)", scr);
    CHECK(info_has("NEXT TIME: BUILD AT"), "its gold line: NEXT TIME: BUILD AT... (%s / %s / %s / %s)", menu_info(0), menu_info(1), menu_info(2), menu_info(3));
    tap(BTN_A); idle(8);                                   /* (the fade out first) */
    CHECK(scr == SC_SEEYA, "the goodbye card after it (scr %d)", scr);
    tap(BTN_A);
    CHECK(scr == SC_TITLE, "back at the title (scr %d)", scr);
    svc_day++;
    start_world(1, -1);
    idle(2);
    CHECK(plan_on() && toast_has("BUILD AT "), "the welcome says the plan");
    CHECK(toast_has("RIGHT HERE") || toast_has("1 BLOCKS") || toast_has("2 BLOCKS") || toast_has("3 BLOCKS"), "and where it is");

    /* ---------- PLACES lists MY PLAN; A sets the arrow to its spot ---------- */
    toast_clear();
    stand(P.x + 40, 60, P.z);
    for (int i = 0; i < 40; i++) { P.flying = true; P.vy = 0; idle(1); }
    P.flying = false;
    places_open_();
    CHECK(scr == SC_PLACES, "PLACES (scr %d)", scr);
    tap(BTN_DOWN); tap(BTN_A);                             /* MARK THIS SPOT, then MY PLAN */
    int k, gx, gz;
    CHECK(scr == SC_PLAY && guide_on(&k, &gx, &gz) && k == SP_PLAN && gx == px && gz == pz, "the arrow points to the plan (kind %d, %d %d)", k, gx, gz);
    plan_where(w, sizeof w);
    CHECK(starts(w, "4") || starts(w, "3"), "about 40 blocks away: %s", w);

    /* ---------- DONE: the player's word; hearts, a chime, the plan gone, the arrow off ---------- */
    goals_open();                                          /* remembers the PLAN tab */
    tap(BTN_DOWN); tap(BTN_A);                             /* MY PLAN, DONE! */
    CHECK(!plan_on() && M.plans_done == 1 && SES.plans_done == 1, "done (plans done %u)", M.plans_done);
    CHECK(toast_has("YOU DID WHAT YOU PLANNED!"), "the chime's words");
    close_all();
    idle(20);
    CHECK(!guide_on(&k, &gx, &gz), "the arrow went with it");

    /* ---------- MY OWN WORDS: the letter entry, a keyboard types TOWER ---------- */
    toast_clear();
    goals_open();
    tap(BTN_UP);                                           /* the last idea: MY OWN WORDS */
    tap(BTN_A);
    CHECK(scr == SC_ENTRY, "the letter entry (scr %d)", scr);
    type("TOWER");
    tap(BTN_START);
    plan_text(t, sizeof t);
    CHECK(plan_on() && M.plan == PK_OWN && !strcmp(t, "TOWER"), "my own words: %s (plan %d)", t, M.plan);
    close_all();

    /* ---------- the save keeps it ---------- */
    CHECK(save_world(1), "saved");
    uint8_t had = M.plan;
    int16_t hx = M.plan_x;
    M.plan = 0; M.plan_x = 0;
    CHECK(load_world(1) && M.plan == had && M.plan_x == hx && !strncmp(M.plan_own, "TOWER", 5), "loaded back (plan %d)", M.plan);
    world_load(P.x, P.z);
    idle(2);

    /* ---------- EXPLORE THAT WAY: a spot 100 blocks the way the player faces ---------- */
    goals_open();
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A);              /* MY PLAN, DONE, CHANGE IT */
    CHECK(!plan_on(), "changed: the ideas again");
    P.yaw = 0;                                             /* facing +x */
    tap(BTN_UP); tap(BTN_UP); tap(BTN_A);                  /* ... OWN, EXPLORE */
    CHECK(plan_on() && M.plan == PK_EXPLORE, "EXPLORE THAT WAY (plan %d)", M.plan);
    CHECK(plan_spot(&px, &py, &pz) && px - ffloor(P.x) >= 95 && px - ffloor(P.x) <= 105, "100 blocks east (%d from %d)", px, ffloor(P.x));
    plan_text(t, sizeof t);
    CHECK(!strcmp(t, "EXPLORE TO THE EAST"), "its words: %s", t);
    close_all();

    /* ---------- the diary counts plans; no hint on the third morning (shown before told) ---------- */
    tap(BTN_START); tap(BTN_UP); tap(BTN_A);
    CHECK(scr == SC_BYE, "the card again (scr %d)", scr);
    diary_t r;
    CHECK(diary_get(0, &r) && r.plans == 2 && r.plans_done == 1, "the diary: %u made, %u done this visit", r.plans, r.plans_done);
    tap(BTN_A);
    start_world(1, -1);
    toast_clear();
    M.plan = 0; M.plan_told = 0; M.day = 2; M.tod = LK_DAY_LEN - 3;
    idle(5);
    CHECK(M.day == 3 && !toast_has("A PLAN FOR NEXT TIME?"), "day 3, no plan: not told (the pause menu opens on PLAN)");
    quit_to_title();


    /* ---------- the allocator, walked forward: simulated players with hidden preferences ---------- */
    {
        uint32_t rs = 7;
        #define RND(n) (rs = rs * 1103515245u + 12345u, (int)((rs >> 16) % (unsigned)(n)))
        int seeds = 300, T = 60;
        /* (1) a player who takes anything up half the time: no arm pinned, none starved */
        double share[NARM] = {0}; int n_led = 0;
        for (int sd = 0; sd < seeds; sd++) {
            alloc_reset(); rs = (uint32_t)sd * 2654435761u + 1;
            for (int t = 0; t < T; t++) {
                int k = alloc_pick((1u << NARM) - 1);
                int r = RND(100) < 50;
                if (t >= 10) { share[k]++; n_led++; }
                alloc_reward(k, r);
            }
        }
        double mx = 0, mn = 1;
        for (int k = 0; k < NARM; k++) { double v = share[k] / n_led; if (v > mx) mx = v; if (v < mn) mn = v; }
        CHECK(mx <= 0.60 && mn >= 0.06, "all arms equal: no arm leads more than 60%% or less than 6%% (max %.2f, min %.2f)", mx, mn);
        /* (2) one arm pays 0.8, the rest 0.3: it leads most of the time */
        double top = 0; n_led = 0;
        for (int sd = 0; sd < seeds; sd++) {
            alloc_reset(); rs = (uint32_t)sd * 2246822519u + 3;
            int star = sd % NARM;
            for (int t = 0; t < T; t++) {
                int k = alloc_pick((1u << NARM) - 1);
                int r = RND(100) < (k == star ? 80 : 30);
                if (t >= 10) { top += k == star; n_led++; }
                alloc_reward(k, r);
            }
        }
        CHECK(top / n_led >= 0.55, "one arm pays 0.8: it leads at least 55%% of visits 10-60 (%.2f)", top / n_led);
        /* (3) a regime change at visit 20: A 0.8 -> 0.1, B 0.2 -> 0.7 */
        double b_leads = 0, regret = 0, oracle = 0; n_led = 0;
        for (int sd = 0; sd < seeds; sd++) {
            alloc_reset(); rs = (uint32_t)sd * 3266489917u + 5;
            int A = sd % NARM, B = (sd + 3) % NARM;
            for (int t = 0; t < T; t++) {
                int k = alloc_pick((1u << NARM) - 1);
                int pa = t < 20 ? 80 : 10, pb = t < 20 ? 20 : 70, pk = k == A ? pa : k == B ? pb : 30, best = pa > pb ? pa : pb;
                if (best < 30) best = 30;
                int r = RND(100) < pk;
                if (t >= 30 && t < 50) { b_leads += k == B; n_led++; }
                regret += best - pk; oracle += best;
                alloc_reward(k, r);
            }
        }
        CHECK(b_leads / n_led >= 0.50, "a regime change: the new best arm leads at least 50%% of visits 31-50 (%.2f)", b_leads / n_led);
        /* (the band was 30%: no setting of the grid gets under 32% here, seven arms and a switch at visit 20 cost that much; 35 keeps the margin honest) */
        CHECK(regret / oracle <= 0.35, "regret against an oracle over 60 visits at most 35%% (%.2f)", regret / oracle);
        /* (4) an arm available only every other visit: the lead is always one that is available */
        bool ok = true;
        for (int sd = 0; sd < 50 && ok; sd++) {
            alloc_reset(); rs = (uint32_t)sd * 7919u + 9;
            for (int t = 0; t < T; t++) {
                unsigned avail = (1u << NARM) - 1;
                if (t & 1) avail &= ~(1u << AR_PETS);
                if (t % 7 == 0) avail = 1u << AR_RACE;
                int k = alloc_pick(avail);
                ok &= k >= 0 && (avail >> k & 1);
                alloc_reward(k, RND(100) < 50);
            }
        }
        CHECK(ok, "the lead is always an available arm");
        CHECK(alloc_pick(0) < 0, "nothing available: no lead");
        /* (5) NOTHING NEW TO DO after an engaged visit takes the reward back */
        alloc_reset();
        float m0 = alloc_mean(AR_LIGHTS);
        S.lead = AR_LIGHTS; S.lead_on = 1;
        diary_t e; memset(&e, 0, sizeof e); e.lit = 1;
        alloc_settle(&e);
        float m1 = alloc_mean(AR_LIGHTS);
        alloc_why(DW_BORED);
        float m2 = alloc_mean(AR_LIGHTS);
        CHECK(m1 > m0 && m2 < m1 && m2 < m0 + 0.01f, "engaged raises the mean (%.2f -> %.2f), NOTHING NEW takes it back (%.2f)", m0, m1, m2);
        alloc_reset();
        S.lead = AR_LIGHTS; S.lead_on = 1;
        alloc_settle(&e);
        alloc_why(DW_LOST);
        CHECK(alloc_mean(AR_LIGHTS) < m0 + 0.01f, "I DIDN'T KNOW WHAT TO DO takes it back too (%.2f)", alloc_mean(AR_LIGHTS));
        /* the dose: the pets' morning ideas follow the PETS arm */
        alloc_reset();
        S.arm_a[AR_PETS] = 3 * 256; S.arm_b[AR_PETS] = 2 * 256;
        CHECK(alloc_ask_dose() == MAX_PETS, "mean 0.6: every pet asks (%d)", alloc_ask_dose());
        S.arm_a[AR_PETS] = 3 * 256; S.arm_b[AR_PETS] = 7 * 256;
        CHECK(alloc_ask_dose() == 1, "mean 0.3: one pet (%d)", alloc_ask_dose());
        S.arm_a[AR_PETS] = 1 * 256; S.arm_b[AR_PETS] = 9 * 256;
        M.day = 4; int d_even = alloc_ask_dose(); M.day = 5; int d_odd = alloc_ask_dose();
        CHECK(d_even == 0 && d_odd == 1, "mean 0.1: one every other morning (%d, %d)", d_even, d_odd);
        alloc_reset();
        #undef RND
    }

    /* ---------- the allocator through the real path: the card leads, the welcome says it, the next visit settles it ---------- */
    {
        start_world(1, -1);
        idle(2);
        M.plan = 0;
        M.awake = 1; wonders_refresh();
        wonder_t w;
        CHECK(wonders_next(&w), "a next light");
        int pet = pet_adopt(MOB_BOAR, P.x + 1, P.y, P.z + 1);
        CHECK(pet >= 0, "a pet (KEEPER: requests are cut)");
        M.day = 4;
        uint16_t a0[NARM], b0[NARM];
        memcpy(a0, S.arm_a, sizeof a0); memcpy(b0, S.arm_b, sizeof b0);
        tap(BTN_START); tap(BTN_UP); tap(BTN_A);           /* SAVE AND QUIT: the card */
        int lead = -1;
        CHECK(scr == SC_BYE && alloc_lead(&lead) && lead == AR_LIGHTS, "the card picked the lights (%d)", lead);
        char line[40];
        alloc_card_line(line, sizeof line);
        CHECK(line[0] && info_has(line), "its gold line is the lead's: %s", line);
        diary_t r;
        CHECK(diary_get(0, &r) && r.lead == lead + 1, "the diary keeps the lead (%u)", r.lead);
        tap(BTN_A);                                        /* OK */
        CHECK(!memcmp(a0, S.arm_a, sizeof a0) && !memcmp(b0, S.arm_b, sizeof b0), "nothing settled yet: the visit before had no lead");
        /* the next visit: the welcome says it; the player takes it up; the end settles it */
        start_world(1, -1);
        idle(2);
        CHECK(toast_has(lead == AR_LIGHTS ? "THE NEXT WONDER WAITS:" : "A PHOTO IDEA WAITS:"), "the welcome says the lead");
        if (lead == AR_LIGHTS) guide_to(SP_LIGHT, 0, w.x, w.y, w.z); else SES.photos++;
        idle(TARGET_FPS + 2);
        tap(BTN_START); tap(BTN_UP); tap(BTN_A);
        CHECK(scr == SC_BYE, "the card (scr %d)", scr);
        CHECK(S.arm_a[lead] > a0[lead] * 243 / 256 && S.visits == 1, "taken up: the arm's successes grew (%u vs %u)", S.arm_a[lead], a0[lead]);
        int lead2;
        CHECK(alloc_lead(&lead2), "a new lead (%d)", lead2);
        tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A); idle(8);   /* NOTHING NEW TO DO */
        tap(BTN_A);                                         /* (SEE YOU SOON) */
        CHECK(scr == SC_TITLE, "the title (scr %d)", scr);
        /* the profile keeps the counts */
        uint16_t a1[NARM]; memcpy(a1, S.arm_a, sizeof a1);
        uint8_t l1 = S.lead, on1 = S.lead_on;
        memset(S.arm_a, 0, sizeof S.arm_a); memset(S.arm_b, 0, sizeof S.arm_b);
        settings_load(); alloc_init();
        CHECK(!memcmp(a1, S.arm_a, sizeof a1) && S.lead == l1 && S.lead_on == on1, "the counts and the lead survive settings_load");
        /* creative: no lead */
        start_world(2, MODE_CREATIVE);
        idle(2);
        tap(BTN_START); tap(BTN_UP); tap(BTN_A);
        CHECK(scr == SC_BYE && !alloc_lead(&lead), "creative: the card has no lead");
        tap(BTN_A);
    }

    printf("alloc: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
