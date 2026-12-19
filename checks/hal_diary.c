/*
 * hal_diary.c - test host for the play diary (diary.c): visits through the real
 * input path, each ended a different way (the goodbye card and its answer, the
 * power going, the parents' limit and more time, the window closed, the race),
 * the seconds of each kind of play, the record on flash before the end, the ring
 * once it is full, a blob that does not add up. Every frame is also checked like
 * the selftest (dirty-rect LCD == full render).
 *
 * usage: build/diary [out.bin]   (exit status 1 on a failure; out.bin: the diary's blob, for build/report)
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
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

static void step_in(uint16_t held, int8_t ly)            /* a button and the left stick */
{
    input_t in = {0};
    in.held = held; in.ly = ly;
    runner_step(in);
    game_render_full(ref);
    frames++;
    if (memcmp(ref, lcd, sizeof lcd) != 0) { mismatches++; memcpy(lcd, ref, sizeof lcd); }
}
static void step(uint16_t held) { step_in(held, 0); }
static void idle(int n) { while (n--) step(0); }
static void secs(int s) { idle(s * TARGET_FPS); }
static void tap(uint16_t b) { step(b); step(0); }
static void touch_secs(int s)                            /* a button held now and then: not idle, not moving */
{
    for (int i = 0; i < s * TARGET_FPS; i++) step(i % TARGET_FPS == 0 ? BTN_SNEAK : 0);
}

static bool on_flash(uint32_t seq, diary_t *r)          /* the record as written, straight from the blob */
{
    return svc_blob_read(DIARY_BLOB, (size_t)((seq - 1) % DIARY_N) * sizeof *r, r, sizeof *r) && r->seq == seq;
}

static void begin(int slot, int mode)
{
    start_world(slot, mode);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
}

int main(int argc, char **argv)
{
    runner_init();
    idle(3);
    CHECK(diary_count() == 0, "a new console: an empty diary (%d)", diary_count());
    diary_t r;

    /* ---------- a first visit: each kind of play, then the goodbye card and its answer ---------- */
    chosen_seed = 4242;
    begin(1, MODE_SURVIVAL);
    uint32_t t0 = svc_minutes();
    int f0 = frames;
    for (int i = 0; i < 6 * TARGET_FPS; i++) step_in(0, 127);            /* walk */
    CHECK(diary_count() == 1 && on_flash(1, &r) && r.end == DE_OPEN && r.secs == 5 && r.act[DA_MOVE] >= 3, "on flash 5 s in, open (count %d, secs %u)", diary_count(), r.secs);
    P.pitch = -1.55f;                                                     /* dig down */
    for (int i = 0; i < 4 * TARGET_FPS; i++) step(BTN_R);
    step(0);
    P.inv[9] = (slot_t){LOG, 2, 0};                                       /* the tally: planks crafted in the inventory */
    tap(BTN_SELECT); idle(8);
    CHECK(scr == SC_INV, "the inventory (%d)", scr);
    tap(BTN_A); idle(2);
    tap(BTN_B); idle(4);
    CHECK(scr == SC_PLAY, "back in play (%d)", scr);
    P.hurt_t = 0; player_hurt(3, 0, 0, HC_FALL); idle(TARGET_FPS);        /* a fall */
    SES.placed++; idle(TARGET_FPS);                                       /* a block placed (counted like build_at's) */
    int lit_at = (frames - f0) / TARGET_FPS;
    tally_lit(); idle(2 * TARGET_FPS); tally_lit();                       /* a light lit (wonder_claim's), then another: the first stands */
    mobs_clear();                                                         /* (no creature wanders by to be found: the script's events only) */
    touch_secs(10);                                                       /* still: looking around */
    secs(25);                                                             /* untouched: idle after 20 s */
    tap(BTN_START);
    CHECK(scr == SC_PAUSE, "the pause menu (%d)", scr);
    secs(3);
    tap(BTN_UP);                                                          /* the last row: SAVE AND QUIT */
    tap(BTN_A);
    CHECK(scr == SC_BYE, "the goodbye card (%d)", scr);
    CHECK(on_flash(1, &r) && r.end == DE_QUIT && r.why == DW_NONE, "quit is on flash before the answer (end %d why %d)", r.end, r.why);
    int lived = (frames - f0) / TARGET_FPS;
    CHECK(r.secs >= lived - 2 && r.secs <= lived + 1, "seconds: %u, about %d", r.secs, lived);
    unsigned sum = 0;
    for (int a = 0; a < NDA; a++) sum += r.act[a];
    CHECK(sum == r.secs, "every second is one kind (%u of %u)", sum, r.secs);
    CHECK(r.act[DA_MOVE] >= 2, "walking: MOVE %u", r.act[DA_MOVE]);
    CHECK(r.act[DA_DIG] >= 2 && r.mined >= 1, "digging: DIG %u, mined %u", r.act[DA_DIG], r.mined);
    CHECK(r.act[DA_BUILD] == 1 && r.placed == 1, "a block placed: BUILD %u, placed %u", r.act[DA_BUILD], r.placed);
    CHECK(r.act[DA_STILL] >= 25, "looking around and the first 20 s untouched: STILL %u", r.act[DA_STILL]);
    CHECK(r.act[DA_IDLE] >= 4 && r.act[DA_IDLE] <= 6, "untouched past 20 s: IDLE %u", r.act[DA_IDLE]);
    CHECK(r.act[DA_MENU] >= 3, "the pause menu: MENU %u", r.act[DA_MENU]);
    CHECK(r.start == t0 && r.slot == 1 && r.mode == MODE_SURVIVAL && r.wday == 1 && r.ver == 1, "when and where (start %u slot %u mode %u day %u)", r.start, r.slot, r.mode, r.wday);
    tally_t t;
    CHECK(tally_get(1, &t) && t.seq == 1 && t.ver == 2, "the tally beside it (seq %u)", t.seq);
    int mined = 0;
    for (int i = 0; i < TY_ID; i++) mined += t.mined[i];
    CHECK(mined == r.mined && mined >= 1, "the tally's blocks mined: %d, the diary's %u", mined, r.mined);
    CHECK(t.crafted[PLANKS] == 1 && t.spent[LOG] == 1 && t.got[PLANKS] == 4 && t.ev[TE_CRAFT] == 1 && t.first_craft > 6,
          "a craft: planks %u, log spent %u, got %u, crafts %u, first at %u s", t.crafted[PLANKS], t.spent[LOG], t.got[PLANKS], t.ev[TE_CRAFT], t.first_craft);
    CHECK(t.first_lit >= lit_at && t.first_lit <= lit_at + 2,
          "the first light lit at %u s, about %d (the second one did not move it)", t.first_lit, lit_at + 1);
    CHECK(t.scr_open[SC_INV] == 1 && t.scr_open[SC_PAUSE] == 1 && t.scr_press[SC_INV] >= 2 && t.scr_press[SC_PAUSE] >= 2 && t.first_menu > 6,
          "screens: inventory %u (presses %u), pause %u (presses %u), first at %u s", t.scr_open[SC_INV], t.scr_press[SC_INV], t.scr_open[SC_PAUSE], t.scr_press[SC_PAUSE], t.first_menu);
    CHECK(t.scr_secs[SC_PAUSE] >= 3 && t.scr_secs[SC_PLAY] + t.scr_secs[SC_INV] + t.scr_secs[SC_PAUSE] + t.scr_secs[SC_BYE] == r.secs,
          "every second on one screen (play %u, pause %u, of %u)", t.scr_secs[SC_PLAY], t.scr_secs[SC_PAUSE], r.secs);
    CHECK(t.btn[10] == 0 && t.btn[11] >= 1 && t.btn[7] == 1, "buttons in play: R (dig) %u, SELECT %u", t.btn[11], t.btn[7]);
    CHECK(t.hurt_by[HC_FALL] == 1 && t.hp_by[HC_FALL] == 3 && !t.died_by[HC_FALL], "a fall: %u, %u hp", t.hurt_by[HC_FALL], t.hp_by[HC_FALL]);
    CHECK(t.walked >= 5 && t.hb_secs[P.sel] >= 20, "walked %u blocks, the hotbar slot held %u s", t.walked, t.hb_secs[P.sel]);
    CHECK(r.last == DV_PLACED && r.last_ago >= 35, "the last thing: the block placed (%u, %u s before)", r.last, r.last_ago);
    tap(BTN_DOWN); tap(BTN_DOWN); tap(BTN_DOWN);                         /* NOTHING NEW TO DO */
    tap(BTN_A);
    CHECK(scr == SC_BYE, "a fall hurt: the second question (%d)", scr);   /* KEEPER: whose fault, asked after a hit */
    tap(BTN_DOWN);                                                       /* MY CHOICES */
    tap(BTN_A); idle(8);                                                 /* (the fade out first) */
    tap(BTN_A);                                                          /* (SEE YOU SOON) */
    CHECK(scr == SC_TITLE && !in_world, "back at the title (%d)", scr);
    CHECK(on_flash(1, &r) && r.why == DW_BORED && r.end == DE_QUIT, "the answer is kept (why %d)", r.why);
    CHECK((r.flags & (DF_MINE | DF_UNFAIR)) == DF_MINE, "the second answer is kept (flags %u)", r.flags);

    /* ---------- the next day at 20:00: the power goes in the middle ---------- */
    svc_day++; svc_min = 20 * 60;
    begin(1, -1);
    touch_secs(70);
    CHECK(diary_count() == 2 && on_flash(2, &r), "a second record (count %d)", diary_count());
    CHECK(r.end == DE_OPEN && r.secs == 30 && r.start == svc_day * 1440u + 20 * 60 && r.wday >= 1, "the last minute's write: open, 30 s (secs %u end %u)", r.secs, r.end);
    diary_init();                                                         /* the board starts again */
    CHECK(diary_count() == 2 && diary_get(0, &r) && r.seq == 2 && r.end == DE_OPEN, "after a restart: still there, ended by the power (seq %u)", r.seq);
    CHECK(diary_get(1, &r) && r.seq == 1 && r.why == DW_BORED && !diary_get(2, &r), "and the one before");

    /* ---------- the parents' limit, then more time, then the title ---------- */
    menu_open(SC_TITLE, 0);
    begin(1, -1);
    S.limit_min = 1; S.play_day = svc_today(); S.play_secs = 50; S.bonus_secs = 0;
    secs(12);
    CHECK(scr == SC_REST && on_flash(3, &r) && r.end == DE_REST, "time to rest: on flash (scr %d end %d)", scr, r.end);
    diary_resume();                                                       /* (the PIN entry's success calls it) */
    S.limit_min = 0;
    scr = SC_PLAY;                                                        /* (as the PIN entry closes the screen) */
    secs(6);
    quit_to_title();
    CHECK(on_flash(3, &r) && r.end == DE_TITLE && r.secs >= 15, "more time: the same visit, ended at the title (end %d secs %u)", r.end, r.secs);

    /* ---------- the window closed; today's race ---------- */
    begin(1, -1);
    secs(6);
    game_suspend();
    CHECK(on_flash(4, &r) && r.end == DE_CLOSED, "the window closed (end %d)", r.end);
    menu_open(SC_TITLE, 0);
    begin(-1, MODE_DAILY);
    secs(6);
    quit_to_title();
    CHECK(on_flash(5, &r) && r.end == DE_TITLE && r.mode == MODE_DAILY && r.slot == 0, "the race (end %d mode %d slot %d)", r.end, r.mode, r.slot);
    if (argc > 1) {                                                       /* for build/report */
        FILE *f = fopen(argv[1], "wb");
        if (f) { fwrite(svc_blob_mem[DIARY_BLOB], 1, svc_blob_len[DIARY_BLOB], f); fclose(f); }
        if (argc > 2 && (f = fopen(argv[2], "wb"))) { fwrite(svc_blob_mem[TALLY_BLOB], 1, svc_blob_len[TALLY_BLOB], f); fclose(f); }   /* and the tally's */
    }

    /* ---------- the ring: full, the oldest overwritten ---------- */
    svc_blob_erase(DIARY_BLOB);
    for (uint32_t s = 1; s <= DIARY_N; s++) {
        diary_t w = {0};
        w.seq = s; w.secs = (uint16_t)s; w.ver = 1;
        svc_blob_write(DIARY_BLOB, (s - 1) * sizeof w, &w, sizeof w);
    }
    diary_init();
    CHECK(diary_count() == DIARY_N, "a full diary (%d)", diary_count());
    begin(1, -1);
    secs(6);
    quit_to_title();
    CHECK(svc_blob_size(DIARY_BLOB) == DIARY_N * sizeof r, "it does not grow (%zu)", svc_blob_size(DIARY_BLOB));
    CHECK(on_flash(DIARY_N + 1, &r) && !on_flash(1, &r), "the newest took the oldest's place");
    CHECK(diary_get(0, &r) && r.seq == DIARY_N + 1 && diary_get(1, &r) && r.seq == DIARY_N &&
          diary_get(DIARY_N - 1, &r) && r.seq == 2 && !diary_get(DIARY_N, &r), "newest to oldest");
    diary_init();
    CHECK(diary_count() == DIARY_N && diary_get(0, &r) && r.seq == DIARY_N + 1, "after a restart too");
    CHECK(tally_get(DIARY_N + 1, &t) && svc_blob_size(TALLY_BLOB) <= TALLY_N * sizeof t, "the tally's ring too (%zu B)", svc_blob_size(TALLY_BLOB));
    svc_blob_erase(TALLY_BLOB);                                           /* a diary older than the tally: empty tallies before */
    begin(1, -1);
    secs(6);
    quit_to_title();
    CHECK(diary_get(0, &r) && tally_get(r.seq, &t) && svc_blob_size(TALLY_BLOB) == (size_t)((r.seq - 1) % TALLY_N + 1) * sizeof t &&
          !tally_get(r.seq - 1, &t), "a tally that begins late (seq %u, %zu B)", r.seq, svc_blob_size(TALLY_BLOB));

    /* ---------- a blob that does not add up: started again ---------- */
    svc_blob_erase(DIARY_BLOB);
    svc_blob_write(DIARY_BLOB, 0, "garbage!!", 10);
    diary_init();
    CHECK(diary_count() == 0 && svc_blob_size(DIARY_BLOB) == 0, "a broken diary starts again");
    begin(1, -1);
    secs(6);
    CHECK(on_flash(1, &r), "and keeps the next visit");

    CHECK(diary_ram() <= 128, "RAM: %zu B", diary_ram());
    CHECK(tally_ram() <= 1088, "the tally's RAM: %zu B", tally_ram());
    CHECK(mismatches == 0, "every frame: dirty rects == full render (%d mismatches)", mismatches);
    printf("diary: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
