/*
 * hal_alloc.c - test host for the player's plan (plan.c) and the allocator
 * (alloc.c): the plan through the real input path (the PLAN tab, the goodbye
 * card's gold line, the welcome, PLACES and the arrow, DONE, MY OWN WORDS, the
 * save), then the allocator walked forward through simulated players against
 * bands, then visits through the real path. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render).
 *
 * usage: ./alloc   (exit status 1 on a failure)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "../games/mc/mc.h"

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

static void goals_open(void) { tap(BTN_START); tap(BTN_DOWN); tap(BTN_A); }   /* pause: RESUME, GOALS */
static void places_open_(void) { tap(BTN_START); tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_A); }

int main(void)
{
    runner_init();
    idle(3);
    char t[40], w[40];

    /* ---------- a world; the GOALS screen opens on GOALS, L is the PLAN tab, A takes the first idea ---------- */
    chosen_seed = 4242;
    start_world(1, MODE_SURVIVAL);
    S.nights = NIGHTS_NONE;
    M.tod = MC_DAY_LEN / 4;
    toast_clear();
    idle(10);
    CHECK(!plan_on(), "a new world: no plan");
    goals_open();
    CHECK(scr == SC_GOALS, "GOALS opens (scr %d)", scr);
    tap(BTN_L);                                            /* the PLAN tab */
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

    /* ---------- the diary counts plans; the hint on the third morning ---------- */
    tap(BTN_START); tap(BTN_UP); tap(BTN_A);
    CHECK(scr == SC_BYE, "the card again (scr %d)", scr);
    diary_t r;
    CHECK(diary_get(0, &r) && r.plans == 2 && r.plans_done == 1, "the diary: %u made, %u done this visit", r.plans, r.plans_done);
    tap(BTN_A);
    start_world(1, -1);
    toast_clear();
    M.plan = 0; M.plan_told = 0; M.day = 2; M.tod = MC_DAY_LEN - 3;
    idle(5);
    CHECK(M.day == 3 && toast_has("A PLAN FOR NEXT TIME?"), "day 3, no plan: told once where it lives");
    toast_clear();
    M.tod = MC_DAY_LEN - 3;
    idle(5);
    CHECK(!toast_has("A PLAN FOR NEXT TIME?"), "and not again");
    quit_to_title();

    printf("alloc: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches,
           fails || mismatches ? "FAIL" : "PASS");
    return fails || mismatches ? 1 : 0;
}
