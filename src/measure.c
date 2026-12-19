/*
 * measure.c - the measuring build (LK_MEASURE; measure.h): what the real board takes, with nobody at the buttons.
 * Developer-only like dev.c: it measures the game, it is not played, so it has no tally hook or trail kind. Compiled to nothing otherwise.
 *
 * One run, two boots (the second only if the first had to make the world):
 *   boot 1  (no world of ours in the slots) makes a survival world of seed MSEED in a free slot (never over one of yours), saves it
 *           and resets the board. It also remembers in the host's 4 scratch words which world you played last.
 *   boot 2  the game lands in that world by itself (PLAN 19 step 5): the clock from main() to the first play frame is printed.
 *           Then 2 s of settling, then the night: day 3 at dusk (two hunters come, mobs.c night_spawn), the player stands still at full
 *           health for MSECS s. Frame times (the frame until its last pixel left) give p50, p99, worst, and the frames over 33.3 ms.
 *           Five saves are forced through the autosave's own path (lightkeep.c autosave_tick): the stall of each, and the frame before,
 *           the frame holding it and the frame after.
 *   Then your last world is put back as the one played last, the lines go out together (the host's output may not be open before:
 *   they wait until it is) and the last line is MEASURE DONE. The game keeps running.
 * Writes: only the slot's own sectors (and the settings sector). Nothing else of the flash.
 */
#include "lightkeep.h"

#ifdef LK_MEASURE
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

#define MSEED   0x2A5EEDu                  /* the world's code (30 bits): a slot holding it is ours, to be remade */
#define MAGIC   0x4D454153u                /* scratch word 0: boot 1 has run */
#ifndef MEASURE_SECS
#define MEASURE_SECS 60
#endif
#define NSAVES  5
#define MAXF    2400                       /* frames kept (60 s at 30 fps is 1800) */
#define MAKE_F  90                         /* frames a new world runs before it is saved (its window grows over frames) */
#define SETTLE_F 60

enum { PH_FIRST, PH_MAKE, PH_SETTLE, PH_NIGHT, PH_PRINT, PH_RUN };
static int phase, mf, settle;
static bool saved_path, can_reboot = true, finished;
static int mslot, orig_slot = -1;          /* the slot made / used; the world played last before (-1 unknown) */
static uint8_t nights_orig;
static uint32_t t_main, t_init, t_night, make_save_us;
static char out[6144];
static int out_n;

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (out_n < (int)sizeof out - 1) out_n += vsnprintf(out + out_n, sizeof out - (size_t)out_n, fmt, ap);
    va_end(ap);
    if (out_n < (int)sizeof out - 1) out[out_n++] = '\n';
    if (out_n > (int)sizeof out - 1) out_n = (int)sizeof out - 1;
    out[out_n] = 0;
}

static uint16_t ft[MAXF];                  /* frame times in 4 us steps (65 ms ... 262 ms: saturates) */
static uint32_t nf, worst, over, sum;
static uint32_t prev_us;
static int save_k, save_state;             /* saves done; 0 none pending, 1 in this frame, 2 waiting for the next frame */
static uint32_t save_stall, save_prev, save_cur;
static bool save_ok;
static int hunters_max;
static float hunter_near = 1e9f;

bool measure_finished(void) { return finished; }

/* the slot for our world: a free one (highest first), else one that holds ours, else none (the world then stays unsaved) */
static int pick_slot(void)
{
    meta_t m;
    for (int s = SVC_SLOTS - 1; s >= 1; s--) if (!slot_info(s, &m)) return s;
    for (int s = SVC_SLOTS - 1; s >= 1; s--) if (slot_info(s, &m) && m.seed == MSEED) return s;
    return -1;
}

void measure_boot(uint32_t t_main_us)
{
    t_main = t_main_us;
    t_init = measure_us();
    bool again = measure_scratch_get(0) == MAGIC;
    say("M build LK_MEASURE secs %d saves %d", MEASURE_SECS, NSAVES);
    say("M boot_timer_at_main_us %u", t_main);                /* the clock when main() began: what the chip spent before it, if the timer began at reset */
    say("M boot_game_init_us %u", t_init - t_main);
    nights_orig = S.nights;
    if (in_world && cur_slot > 0 && M.seed == MSEED) {         /* the game came up in our world by itself: the saved path */
        saved_path = true;
        mslot = cur_slot;
        if (again) { orig_slot = (int)measure_scratch_get(1) - 1; make_save_us = measure_scratch_get(2); }
        say("M boot_path saved_world_slot %d", mslot);
        say("M boot_first_boot_world_save_us %u", make_save_us);
        phase = PH_FIRST;
        return;
    }
    if (again) { can_reboot = false; say("M ERROR the second boot did not come up in our world: measuring the made world as it is"); }
    orig_slot = S.last_slot;
    mf = 0;
    phase = PH_MAKE;
}

static void make_step(void)
{
    mf++;
    if (mf == 1) {
        mslot = pick_slot();
        chosen_seed = MSEED;
        start_world(mslot, MODE_SURVIVAL);                    /* (slot -1: unsaved) */
        say("M boot_path made_world_slot %d", mslot);
    } else if (mf == MAKE_F) {
        uint32_t t0 = measure_us();
        bool ok = mslot > 0 && save_now(false);
        make_save_us = measure_us() - t0;
        settings_save();                                       /* (last_slot is now ours: boot 2 lands in it) */
        meta_t m;
        bool lands = ok && S.last_slot == mslot && slot_info(mslot, &m) && m.seed == MSEED && !play_time_up();
        say("M make_world_save_us %u ok %d", make_save_us, ok);
        if (lands && can_reboot) {
            measure_scratch_set(1, (uint32_t)(orig_slot + 1));
            measure_scratch_set(2, make_save_us);
            measure_scratch_set(0, MAGIC);
            measure_reboot();                                  /* the board does not come back; a test host has started boot 2 */
            return;
        }
        say("M ERROR no second boot (the world cannot be saved or would not load): the saved path is not measured");
        phase = PH_SETTLE;
    }
}

void measure_input(input_t *in)
{
    memset(in, 0, sizeof *in);
    if (phase == PH_MAKE) make_step();
    if (phase == PH_NIGHT || phase == PH_RUN) { P.hp = 20; P.food = 20; }
    if (phase == PH_SETTLE && ++settle == SETTLE_F) {
        S.nights = NIGHTS_NORMAL;                              /* (put back at the end) */
        M.day = 3;                                             /* night 3: two hunters (mobs.c nh_want) */
        M.tod = (uint32_t)night_start();
        P.hp = 20; P.food = 20;
        t_night = measure_us();
        prev_us = 0;
        phase = PH_NIGHT;
    }
}

bool measure_save_due(void)
{
    return phase == PH_NIGHT && save_k < NSAVES && save_state == 0 && (uint32_t)(measure_us() - t_night) >= (uint32_t)(8 + 10 * save_k) * 1000000u;
}

static uint32_t save_t0;
void measure_save_begin(void) { save_t0 = measure_us(); }
void measure_save_end(bool ok)
{
    save_stall = measure_us() - save_t0;
    save_ok = ok;
    save_prev = prev_us;
    save_state = 1;
}

static void sort16(uint16_t *a, uint32_t n)
{
    for (uint32_t gap = n / 2; gap; gap /= 2)
        for (uint32_t i = gap; i < n; i++) { uint16_t v = a[i]; uint32_t j = i; for (; j >= gap && a[j - gap] > v; j -= gap) a[j] = a[j - gap]; a[j] = v; }
}

static void night_frame(uint32_t us)
{
    if (nf < MAXF) ft[nf] = us / 4 > 65535 ? 65535 : (uint16_t)(us / 4);
    nf++; sum += us;
    if (us > worst) worst = us;
    if (us > 33333) over++;
    int h = 0;
    for (int i = 0; i < MAX_MOBS; i++) if (mobs[i].type == MOB_FOX && !mobs[i].pet && mobs[i].hp > 0) {
        float dx = mobs[i].x - P.x, dz = mobs[i].z - P.z, d = sqrtf(dx * dx + dz * dz);
        h++;
        if (d < hunter_near) hunter_near = d;
    }
    if (h > hunters_max) hunters_max = h;
    if (save_state == 2) {                                     /* the frame after a save: the line is whole */
        say("M save %d stall_us %u frame_before_us %u frame_with_us %u frame_after_us %u ok %d", save_k, save_stall, save_prev, save_cur, us, save_ok);
        save_k++; save_state = 0;
    } else if (save_state == 1) { save_cur = us; save_state = 2; }
}

static void finish(void)
{
    uint32_t n = nf < MAXF ? nf : MAXF;
    say("M night_secs %u", (measure_us() - t_night) / 1000000u);
    say("M night_frames %u", nf);
    if (n) {
        sort16(ft, n);
        say("M night_frame_avg_us %u", sum / nf);
        say("M night_frame_p50_us %u", (uint32_t)ft[n / 2] * 4);
        say("M night_frame_p99_us %u", (uint32_t)ft[(n * 99 + 99) / 100 - 1] * 4);
        say("M night_frame_worst_us %u", worst);
    }
    say("M night_frames_over_33_3ms %u", over);
    say("M night_hunters_most_seen %d", hunters_max);
    say("M night_hunter_nearest_blocks_x10 %d", hunters_max ? (int)(hunter_near * 10) : -1);
    say("M saves_forced %d", save_k);
    S.nights = nights_orig;
    if (orig_slot >= 0) S.last_slot = (uint8_t)orig_slot;      /* the world you played last is the one the console boots into again */
    settings_save();
    say("M last_world_put_back %d", orig_slot);
    say("MEASURE DONE");
    phase = PH_PRINT;
}

void measure_frame_done(uint32_t us)
{
    if (phase == PH_FIRST && scr == SC_PLAY && in_world) {
        say("M boot_to_first_play_frame_us %u", measure_us() - t_main);   /* from main() to the first frame on the glass */
        say("M boot_first_frame_us %u", us);
        phase = PH_SETTLE;
    } else if (phase == PH_NIGHT) {
        night_frame(us);
        if (save_state == 0 && (uint32_t)(measure_us() - t_night) >= MEASURE_SECS * 1000000u) finish();
    } else if (phase == PH_PRINT && measure_connected()) {
        fputs(out, stdout);
        fflush(stdout);
        phase = PH_RUN;
        finished = true;
    }
    prev_us = us;
}
#endif
