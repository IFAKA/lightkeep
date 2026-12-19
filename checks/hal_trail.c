/*
 * hal_trail.c - test host for the trail (trail.c): a visit through the real input
 * path, its events on flash in the order they happened (a block mined, the inventory,
 * a craft, back to play, a fall, the hotbar, a setting, going idle, the pause, the
 * end), the seconds only going up, the next visit after a restart, the ring across
 * its end, a header that does not add up. Every frame is checked like the selftest.
 *
 * usage: build/trail [out.bin]   (exit status 1 on a failure; out.bin: the trail's blob, for build/report --trail)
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

static trail_ev_t ev_at(uint32_t i)                       /* event i (ever) from the blob */
{
    trail_ev_t e = {0};
    svc_blob_read(TRAIL_BLOB, sizeof(trail_hdr_t) + (size_t)(i % TRAIL_CAP) * sizeof e, &e, sizeof e);
    return e;
}
static uint32_t written(void) { trail_hdr_t h = {0}; svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h); return h.next; }
static int find(uint32_t from, uint32_t to, int kind, int arg)   /* the first such event in [from, to), -1 none */
{
    for (uint32_t i = from; i < to; i++) { trail_ev_t e = ev_at(i); if (e.kind == kind && (arg < 0 || e.arg == arg)) return (int)i; }
    return -1;
}

static void begin(int slot, int mode)
{
    start_world(slot, mode);
    S.nights = NIGHTS_NONE;
    M.tod = LK_DAY_LEN / 4;
    toast_clear();
}

static void quit_card(void)                              /* pause, SAVE AND QUIT, OK on the card */
{
    tap(BTN_START); idle(2);
    tap(BTN_UP); tap(BTN_A); idle(2);
    tap(BTN_A); idle(10);                                    /* (the fade out first) */
    tap(BTN_A);                                              /* (SEE YOU SOON) */
}

int main(int argc, char **argv)
{
    runner_init();
    idle(3);
    trail_hdr_t h;
    CHECK(svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h) && h.magic == TRAIL_MAGIC && h.cap == TRAIL_CAP && h.next == 0, "a new console: an empty trail");

    /* ---------- a visit: walk, dig, craft in the inventory, a fall, a setting, the pause, the card ---------- */
    chosen_seed = 4242;
    begin(1, MODE_SURVIVAL);
    for (int i = 0; i < 6 * TARGET_FPS; i++) step_in(0, 127);            /* walk */
    CHECK(written() >= 1 && ev_at(0).kind == TK_VISIT && ev_at(0).t == 1 && ev_at(0).arg == MODE_SURVIVAL, "on flash 5 s in: the mark, visit 1 (kind %u t %u)", ev_at(0).kind, ev_at(0).t);
    P.pitch = -1.55f;
    for (int i = 0; i < 4 * TARGET_FPS; i++) step(BTN_R);                /* dig down */
    step(0);
    P.inv[9] = (slot_t){LOG, 2, 0};
    tap(BTN_SELECT); idle(8);
    tap(BTN_A); idle(2);                                                  /* planks */
    tap(BTN_B); idle(4);
    P.hurt_t = 0; player_hurt(3, 0, 0, HC_FALL); idle(TARGET_FPS);
    tap(BTN_X); idle(2);                                                  /* the next hotbar slot */
    scr = SC_SETTINGS; settings_save(); scr = SC_PLAY;                    /* a setting changed (the screen itself: not a frame) */
    settings_save();                                                      /* the game's own save: not one */
    secs(22);                                                             /* untouched: idle */
    quit_card();
    CHECK(scr == SC_TITLE, "back at the title (%d)", scr);
    uint32_t n1 = written();
    int mine = find(1, n1, TK_MINE, -1), inv = find(1, n1, TK_SCREEN, SC_INV), craft = find(1, n1, TK_CRAFT, PLANKS),
        back = find(1, n1, TK_BACK, SC_INV), hurt = find(1, n1, TK_HURT, HC_FALL), sel = find(1, n1, TK_SEL, -1),
        set = find(1, n1, TK_SETTING, SC_SETTINGS), idl = find(1, n1, TK_IDLE, -1), pause = find(1, n1, TK_SCREEN, SC_PAUSE), end = find(1, n1, TK_END, DE_QUIT);
    CHECK(mine > 0 && mine < inv && inv < craft && craft < back && back < hurt && hurt < sel && sel < set && set < idl && idl < pause && pause < end,
          "in order: mine %d, inventory %d, craft %d, back %d, fall %d, hotbar %d, setting %d, idle %d, pause %d, end %d", mine, inv, craft, back, hurt, sel, set, idl, pause, end);
    CHECK(find((uint32_t)set + 1, n1, TK_SETTING, -1) < 0 && find(1, n1, TK_BACK, SC_TITLE) < 0, "no setting from the game's own saves, no back from the title");
    CHECK(end == (int)n1 - 1, "the end is the last (%d of %u)", end, n1);
    bool mono = true;
    for (uint32_t i = 2; i < n1; i++) mono &= ev_at(i).t >= ev_at(i - 1).t;
    CHECK(mono && ev_at((uint32_t)craft).t >= 10 && ev_at((uint32_t)end).t >= 30, "seconds only go up (craft at %u, end at %u)", ev_at((uint32_t)craft).t, ev_at((uint32_t)end).t);
    CHECK(ev_at((uint32_t)sel).arg == P.sel || ev_at((uint32_t)sel).arg < 9, "the hotbar slot (%u)", ev_at((uint32_t)sel).arg);

    /* ---------- a restart: the next visit goes after, its own mark ---------- */
    diary_init();
    begin(1, -1);
    secs(6);
    float y0 = P.y;
    P.hurt_t = 0; P.y -= 12; player_hurt(1, 0, 0, HC_BITE); P.y = y0;       /* a bite, underground by day */
    idle(TARGET_FPS);
    quit_card();
    uint32_t n2 = written();
    CHECK(find(n1, n2, TK_HURT, HC_BITE | TW_UNDER) > 0, "a hurt keeps where: underground, by day");
    CHECK(n2 > n1 && ev_at(n1).kind == TK_VISIT && ev_at(n1).t == 2 && ev_at(n2 - 1).kind == TK_END, "after a restart: visit 2 from %u to %u", n1, n2);

    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        if (f) { fwrite(svc_blob_mem[TRAIL_BLOB], 1, svc_blob_len[TRAIL_BLOB], f); fclose(f); }
    }

    /* ---------- the ring: a visit across its end ---------- */
    svc_blob_erase(TRAIL_BLOB);
    h = (trail_hdr_t){TRAIL_MAGIC, TRAIL_CAP - 3, TRAIL_CAP, 0};
    svc_blob_write(TRAIL_BLOB, 0, &h, sizeof h);
    static trail_ev_t zero[TRAIL_CAP];
    svc_blob_write(TRAIL_BLOB, sizeof h, zero, sizeof zero);
    diary_init();
    begin(1, -1);
    for (int i = 0; i < 10 * TARGET_FPS; i++) step(i % 20 == 0 ? BTN_X : 0);   /* the hotbar, again and again */
    quit_card();
    uint32_t n3 = written();
    bool sel3 = false;                                     /* (a hotbar choice just past the cap: where it lands depends on the frames before) */
    for (uint32_t i = TRAIL_CAP; i < TRAIL_CAP + 40; i++) sel3 = sel3 || ev_at(i).kind == TK_SEL;
    CHECK(n3 > TRAIL_CAP + 5 && ev_at(TRAIL_CAP - 3).kind == TK_VISIT && sel3 && ev_at(n3 - 1).kind == TK_END &&
          svc_blob_size(TRAIL_BLOB) == sizeof h + sizeof zero, "across the end: %u written, the blob %zu B", n3, svc_blob_size(TRAIL_BLOB));

    /* ---------- a header that does not add up: started again ---------- */
    svc_blob_erase(TRAIL_BLOB);
    svc_blob_write(TRAIL_BLOB, 0, "garbage!garbage!", 16);
    diary_init();
    CHECK(svc_blob_read(TRAIL_BLOB, 0, &h, sizeof h) && h.magic == TRAIL_MAGIC && h.next == 0, "a broken trail starts again");
    begin(1, -1);
    secs(6);
    CHECK(written() >= 1 && ev_at(0).kind == TK_VISIT, "and keeps the next visit");

    CHECK(trail_ram() <= 160, "RAM: %zu B", trail_ram());
    CHECK(mismatches == 0, "every frame: dirty rects == full render (%d mismatches)", mismatches);
    printf("trail: %d checks, %d failed, %d frames, mismatches: %d  (%s)\n", checks, fails, frames, mismatches, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
