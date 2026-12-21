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
 *           Where each frame's time goes (the host's marks, measure.h MP_*): update, plan, draw, SPI queue and wait, wait for core 1, audio,
 *           sticks, other, the flash tick before the frame, core 1's work. The lines "M part NAME over_p50 .. ; all_p50 .. ; over_frames_where_
 *           most_above_median N" say which part grows in the frames over 33.3 ms; "M timer_overhead_us_per_frame_x100" what the marks cost.
 *           The governor's trace: "M gov_all / gov_over" (mean level x100, mean est and bud, frames with est over bud, the held update+plan and SPI wait it
 *           subtracts) and "M gov_level L all N over M" (the frames and the over frames at each level): which level the frames over 33.3 ms were drawn at.
 *           Every over frame (the first NOVER) is dumped whole at the end: "M over i=.. total=.. upd=.. [laps] cols=.. rgn=.. flash=.. save=.. plan=.. draw=..
 *           spi=.. est=.. bud=.. lvl=..": the update split by laps inside game_update (measure.h ML_*; a lap is one clock read; parts of 0 are left out; rest =
 *           the host's update time not in a lap), what happened in it (columns applied, regions read, flash reads, a save) and the governor. "M lap all|over ..":
 *           the same laps as means over all night frames and over the over frames.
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
#ifndef OVER_US
#define OVER_US 33333                      /* a frame over the 30 fps budget (a test may lower it with -DOVER_US=2000 to see the over lines on the Mac) */
#endif
#define NSAVES  5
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

static uint16_t ft[256];                   /* the frames' times in 250 us steps (a count each; 63.75 ms and over in the last): the percentiles to 0.25 ms in 512 B, not 4 KB of times to sort (the board's RAM is full: the measuring image did not link) */
static uint32_t nf, worst, over, sum;
static uint32_t prev_us;
static int save_k, save_state;             /* saves done; 0 none pending, 1 in this frame, 2 waiting for the next frame */
static uint32_t save_stall, save_prev, save_cur;
static bool save_ok;
static int hunters_max;
static float hunter_near = 1e9f;

bool measure_finished(void) { return finished; }

/* ---- the update's laps (MLAP in game_update and the ticks it calls): one clock read each, only in the night's frames ---- */
uint32_t (*measure_clock)(void) = measure_us;
static const char *const lname[ML_N] = { "stream", "japply", "ar", "light", "fog", "player", "mobs", "wtick", "clim", "redo", "wthr", "small", "signs", "dens", "fish",
                                         "other", "flush", "clock", "audio", "warm" };
static uint32_t lap_t, lap_cur[ML_N], note_cur[MN_N], lap_n_cur, lap_n_sum, lap_ns;
static uint32_t lsum[2][ML_N], lnote[2][MN_N];       /* [0] all night frames, [1] over frames */

void measure_lap_begin(void) { if (phase == PH_NIGHT) lap_t = measure_clock(); }
void measure_lap(int k)
{
    if (phase != PH_NIGHT) return;
    uint32_t t = measure_clock();
    lap_cur[k] += t - lap_t;
    lap_t = t;
    lap_n_cur++;
}
void measure_note(int k, uint32_t n) { if (phase == PH_NIGHT) note_cur[k] += n; }

/* every over frame whole, the first NOVER (the frames' times are in us, capped at 65 ms; est and bud in thousands of instructions) */
#define NOVER 48
typedef struct { uint32_t i; uint16_t total, upd, plan, draw, spi, est, bud; uint16_t lap[ML_N]; uint8_t level, cols, rgn, flash, save; } over_t;
static over_t ov[NOVER];
static uint32_t nov;
static uint16_t cap16(uint32_t v) { return (uint16_t)(v > 65535 ? 65535 : v); }
static uint8_t cap8(uint32_t v) { return (uint8_t)(v > 255 ? 255 : v); }

static void lap_frame(uint32_t i, uint32_t us, const uint32_t *p)
{
    const bool o = us > OVER_US;
    for (int k = 0; k < ML_N; k++) { lsum[0][k] += lap_cur[k]; if (o) lsum[1][k] += lap_cur[k]; }
    for (int k = 0; k < MN_N; k++) { lnote[0][k] += note_cur[k]; if (o) lnote[1][k] += note_cur[k]; }
    lap_n_sum += lap_n_cur;
    if (o && nov < NOVER) {
        over_t *v = &ov[nov++];
        int l; uint32_t e, b;
        render_gov_info(&l, &e, &b);
        v->i = i; v->total = cap16(us); v->upd = cap16(p[MP_UPDATE]); v->plan = cap16(p[MP_PLAN]); v->draw = cap16(p[MP_DRAW]); v->spi = cap16(p[MP_SPI]);
        v->est = cap16(e / 1024); v->bud = cap16(b / 1024); v->level = (uint8_t)l;
        for (int k = 0; k < ML_N; k++) v->lap[k] = cap16(lap_cur[k]);
        v->cols = cap8(note_cur[MN_COLS]); v->rgn = cap8(note_cur[MN_RGN]); v->flash = cap8(note_cur[MN_FLASH]); v->save = cap8(note_cur[MN_SAVE]);
    }
    memset(lap_cur, 0, sizeof lap_cur); memset(note_cur, 0, sizeof note_cur); lap_n_cur = 0;
}

static void lap_report(uint32_t nall, uint32_t nover)
{
    for (int k = 0; k < 2; k++) {
        const uint32_t n = k ? nover : nall;
        if (!n) continue;
        char b[420];
        int m = snprintf(b, sizeof b, "M lap %s frames %u us_x10", k ? "over" : "all", (unsigned)n);
        for (int j = 0; j < ML_N && m < (int)sizeof b - 24; j++) m += snprintf(b + m, sizeof b - (size_t)m, " %s=%u", lname[j], (unsigned)(lsum[k][j] * 10u / n));
        say("%s", b);
        say("M lap_%s_events_x10 cols=%u rgn=%u flash=%u save=%u", k ? "over" : "all", lnote[k][MN_COLS] * 10u / n, lnote[k][MN_RGN] * 10u / n, lnote[k][MN_FLASH] * 10u / n, lnote[k][MN_SAVE] * 10u / n);
    }
    say("M laps_per_frame_x10 %u clock_ns %u overhead_us_per_frame_x100 %u", lap_n_sum * 10u / (nall ? nall : 1), lap_ns, (uint32_t)((uint64_t)lap_n_sum * lap_ns / (nall ? nall : 1) / 10));
}

static void over_print(void)                           /* one line at a time to the host (it is not kept: the RAM is full) */
{
    char b[560];
    for (uint32_t n = 0; n < nov; n++) {
        const over_t *v = &ov[n];
        uint32_t s = 0;
        int m = snprintf(b, sizeof b, "M over i=%u total=%u upd=%u [", (unsigned)v->i, v->total, v->upd);
        for (int k = 0; k < ML_N; k++) {
            s += v->lap[k];
            if (v->lap[k] && m < (int)sizeof b - 24) m += snprintf(b + m, sizeof b - (size_t)m, "%s=%u ", lname[k], v->lap[k]);
        }
        m += snprintf(b + m, sizeof b - (size_t)m, "rest=%d cols=%u rgn=%u flash=%u save=%u] plan=%u draw=%u spi=%u est=%u bud=%u lvl=%u\n", (int)v->upd - (int)s, v->cols, v->rgn, v->flash, v->save, v->plan, v->draw, v->spi, v->est, v->bud, v->level);
        fputs(b, stdout);
    }
}

/* ---- where the frame's time goes (MP_*, measure.h): fixed-size counters, no per-frame log ----
   The board's RAM is full to within 5 KB, so this is small: per part a histogram of all night frames (8 steps an octave above 16 us, so a
   value is known within 6%; up to 65 ms), the exact sums of all frames and of the over frames (the means), and the parts of the first
   NKEEP over frames as one-byte histogram steps. From those: p50 and p99 of all frames and of the over frames, and, once the medians of
   all frames are known (at the end), for each kept over frame the part that is the most above its own median. */
#define HB      112
#define NKEEP   128
static uint16_t hist[MP_N][HB];            /* all night frames */
static uint32_t psum[2][MP_N];             /* [0] all frames, [1] over frames */
static uint8_t  keep[NKEEP][MP_N];         /* the histogram step of each part, for the first NKEEP over frames */
static uint32_t nkeep, over_lost, sum_err_x100, sum_err_worst_x100, probe_ns, marks_sum, marks_max;
static const char *const pname[MP_N] = { "update_us", "plan_us", "draw_us", "queue_us", "spi_wait_us", "core1_wait_us", "audio_us", "sticks_us", "other_us",
                                         "flash_tick_us", "core1_job_us", "core1_draw_us", "core1_spi_wait_us" };

static int hbin(uint32_t v)
{
    if (v < 16) return (int)v;
    int e = 31 - __builtin_clz(v);
    if (e >= 16) return HB - 1;
    return 16 + (e - 4) * 8 + (int)((v >> (e - 3)) & 7);
}
static uint32_t hval(int b)                /* the middle of the step */
{
    if (b < 16) return (uint32_t)b;
    int e = (b - 16) / 8 + 4, sub = (b - 16) % 8;
    return ((uint32_t)(8 + sub) << (e - 3)) + (1u << (e - 3)) / 2;
}
static uint32_t hpct(const uint16_t *h, uint32_t n, uint32_t num, uint32_t den)   /* the value below which num/den of the n frames lie */
{
    uint32_t rank = (n * num + den - 1) / den, c = 0;
    if (rank < 1) rank = 1;
    for (int b = 0; b < HB; b++) { c += h[b]; if (c >= rank) return hval(b); }
    return hval(HB - 1);
}
static uint32_t kpct(int part, uint32_t num, uint32_t den)   /* the same for the kept over frames */
{
    uint8_t c[NKEEP];
    uint32_t n = nkeep;
    for (uint32_t k = 0; k < n; k++) c[k] = keep[k][part];
    for (uint32_t i = 1; i < n; i++) { uint8_t v = c[i]; uint32_t j = i; for (; j && c[j - 1] > v; j--) c[j] = c[j - 1]; c[j] = v; }
    uint32_t rank = (n * num + den - 1) / den;
    return n ? hval(c[(rank < 1 ? 1 : rank) - 1]) : 0;
}

void measure_probe(uint32_t mark_ns) { probe_ns = mark_ns; }

/* plan and draw split by whether core 1's job ran that frame (more than 500 us): [0] no job, [1] job. A plan that is slow only with the job is the two
   cores fighting over the flash cache or a bus (the model does not see that). */
static uint16_t pj_hist[2][HB];
static uint32_t pj_n[2], pj_plan[2], pj_draw[2], pj_tot[2];
static void parts_frame(uint32_t us, const uint32_t *p, uint32_t marks)
{
    uint32_t sum = 0;
    { int j = p[MP_C1JOB] > 500; pj_hist[j][hbin(p[MP_PLAN])]++; pj_n[j]++; pj_plan[j] += p[MP_PLAN]; pj_draw[j] += p[MP_DRAW]; pj_tot[j] += us; }
    for (int i = 0; i < MP_N; i++) {
        if (i < MP_SUM) sum += p[i];
        hist[i][hbin(p[i])]++; psum[0][i] += p[i];
    }
    uint32_t e = (sum > us ? sum - us : us - sum) * 10000u / (us ? us : 1);
    sum_err_x100 += e;
    if (e > sum_err_worst_x100) sum_err_worst_x100 = e;
    marks_sum += marks;
    if (marks > marks_max) marks_max = marks;
    if (us > OVER_US) {
        for (int i = 0; i < MP_N; i++) psum[1][i] += p[i];
        if (nkeep < NKEEP) {
            for (int i = 0; i < MP_N; i++) keep[nkeep][i] = (uint8_t)hbin(p[i]);
            nkeep++;
        } else over_lost++;
    }
}

/* ---- the governor's trace: per frame its level and est/bud (render_gov_info), kept as counts, no per-frame log ---- */
#define GL 14                              /* levels 0..13 (LK_GOV_MAX) */
static uint16_t gl_all[GL], gl_over[GL];
static uint32_t gl_lsum[2], gl_est[2], gl_bud[2], gl_upd[2], gl_spi[2], gl_est_over_bud[2], gl_n[2];   /* [0] all frames, [1] over frames: sums */

static void gov_frame(bool over)
{
    int l; uint32_t e, b, u, s;
    render_gov_info(&l, &e, &b);
    render_gov_nondraw(&u, &s);
    if (l < 0) l = 0; else if (l >= GL) l = GL - 1;
    for (int k = 0; k <= (over ? 1 : 0); k++) {
        (k ? gl_over : gl_all)[l]++;
        gl_lsum[k] += (uint32_t)l; gl_est[k] += e / 1024; gl_bud[k] += b / 1024; gl_upd[k] += u / 1024; gl_spi[k] += s / 1024;
        if (e > b) gl_est_over_bud[k]++;
        gl_n[k]++;
    }
}

static void gov_report(void)
{
    for (int k = 0; k < 2; k++) {
        const uint32_t n = gl_n[k] ? gl_n[k] : 1;
        say("M gov_%s frames %u mean_level_x100 %u est_k_mean %u bud_k_mean %u est_over_bud_frames %u held_update_k_mean %u held_spi_k_mean %u",
            k ? "over" : "all", gl_n[k], gl_lsum[k] * 100u / n, gl_est[k] / n, gl_bud[k] / n, gl_est_over_bud[k], gl_upd[k] / n, gl_spi[k] / n);
    }
    for (int l = 0; l < GL; l++)
        if (gl_all[l]) say("M gov_level %d all %u over %u over_pct_x10 %u", l, gl_all[l], gl_over[l], gl_over[l] * 1000u / gl_all[l]);
}

static void parts_report(uint32_t nall, uint32_t nover)
{
    uint32_t med[MP_N], top[MP_N + 1] = {0};
    for (int i = 0; i < MP_N; i++) med[i] = hpct(hist[i], nall, 1, 2);
    for (uint32_t k = 0; k < nkeep; k++) {                     /* the part most above its own median (core 0's: not the overlapping core-1 ones) */
        int best = MP_N;
        int32_t bx = 0;
        for (int i = 0; i <= MP_FLASH; i++) {
            int32_t x = (int32_t)hval(keep[k][i]) - (int32_t)med[i];
            if (x > bx) { bx = x; best = i; }
        }
        top[best]++;
    }
    say("M parts_frames all %u over %u over_kept %u over_not_kept %u", nall, nover, nkeep, over_lost);
    for (int i = 0; i < MP_N; i++)
        say("M part %s over_p50 %u over_p99 %u over_mean %u ; all_p50 %u all_p99 %u all_mean %u ; over_frames_where_most_above_median %u",
            pname[i], kpct(i, 1, 2), kpct(i, 99, 100), nover ? psum[1][i] / nover : 0,
            med[i], hpct(hist[i], nall, 99, 100), psum[0][i] / nall, i <= MP_FLASH ? top[i] : 0);
    say("M part_none_above_median %u", top[MP_N]);
    for (int j = 0; j < 2; j++)
        say("M plan_by_job %s frames %u plan_p50 %u plan_p99 %u plan_mean %u draw_mean %u frame_mean %u", j ? "job" : "nojob", pj_n[j], hpct(pj_hist[j], pj_n[j], 1, 2), hpct(pj_hist[j], pj_n[j], 99, 100),
            pj_n[j] ? pj_plan[j] / pj_n[j] : 0, pj_n[j] ? pj_draw[j] / pj_n[j] : 0, pj_n[j] ? pj_tot[j] / pj_n[j] : 0);
    say("M parts_sum_vs_frame_pct_x100 avg_err %u worst_err %u", sum_err_x100 / nall, sum_err_worst_x100);
    say("M timer_mark_ns %u marks_per_frame_avg %u max %u", probe_ns, marks_sum / nall, marks_max);
    say("M timer_overhead_us_per_frame_x100 %u", (uint32_t)((uint64_t)marks_sum * probe_ns / nall / 10));
}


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
    measure_scratch_set(0, 0);                                 /* read once: the words outlive a picotool load, and the next one is a boot 1 */
    say("M build LK_MEASURE secs %d saves %d", MEASURE_SECS, NSAVES);
    say("M boot_timer_at_main_us %u", t_main);                /* the clock when main() began: what the chip spent before it, if the timer began at reset */
    say("M boot_game_init_us %u", t_init - t_main);
    { uint32_t a = measure_clock(), z = a; for (int i = 0; i < 2000; i++) z = measure_clock(); lap_ns = (uint32_t)((uint64_t)(z - a) * 1000u / 2000u); }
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
    return phase == PH_NIGHT && save_k < NSAVES && save_state == 0 && (uint32_t)(measure_us() - t_night) >= (uint32_t)(8 + 10 * save_k) * 1000000u && svc_flash_ready() >= AUTO_NEED_SECTORS;   /* (as the autosave waits for the pool, lightkeep.c) */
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

static uint32_t ftpct(uint32_t n, uint32_t num, uint32_t den)   /* the frame time (us, the middle of its step) below which num/den of the n frames lie */
{
    uint32_t rank = (n * num + den - 1) / den, c = 0;
    if (rank < 1) rank = 1;
    for (int i = 0; i < 256; i++) { c += ft[i]; if (c >= rank) return (uint32_t)i * 250 + 125; }
    return 255 * 250 + 125;
}

static void night_frame(uint32_t us, const uint32_t *parts, uint32_t marks)
{
    parts_frame(us, parts, marks);
    gov_frame(us > OVER_US);
    lap_frame(nf, us, parts);
    ft[us / 250 > 255 ? 255 : us / 250]++;
    nf++; sum += us;
    if (us > worst) worst = us;
    if (us > OVER_US) over++;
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
    const uint32_t n = nf;
    say("M night_secs %u", (measure_us() - t_night) / 1000000u);
    say("M night_frames %u", nf);
    if (n) {
        say("M night_frame_avg_us %u", sum / nf);
        say("M night_frame_p50_us %u", ftpct(n, 1, 2));
        say("M night_frame_p99_us %u", ftpct(n, 99, 100));
        say("M night_frame_worst_us %u", worst);
    }
    say("M night_frames_over_33_3ms %u", over);
    say("M night_hunters_most_seen %d", hunters_max);
    say("M night_hunter_nearest_blocks_x10 %d", hunters_max ? (int)(hunter_near * 10) : -1);
    say("M saves_forced %d", save_k);
    if (nf) parts_report(nf, over);
    if (nf) gov_report();
    if (nf) lap_report(nf, over);
    say("M overs_dumped %u of %u", nov, over);
    S.nights = nights_orig;
    if (orig_slot >= 0) S.last_slot = (uint8_t)orig_slot;      /* the world you played last is the one the console boots into again */
    settings_save();
    say("M last_world_put_back %d", orig_slot);
    phase = PH_PRINT;
}

void measure_frame_done(uint32_t us, const uint32_t parts[MP_N], uint32_t marks)
{
    if (phase == PH_FIRST && scr == SC_PLAY && in_world) {
        say("M boot_to_first_play_frame_us %u", measure_us() - t_main);   /* from main() to the first frame on the glass */
        say("M boot_first_frame_us %u", us);
        phase = PH_SETTLE;
    } else if (phase == PH_NIGHT) {
        night_frame(us, parts, marks);
        if (save_state == 0 && (uint32_t)(measure_us() - t_night) >= MEASURE_SECS * 1000000u) finish();
    } else if (phase == PH_PRINT && measure_connected()) {
        fputs(out, stdout);
        over_print();
        fputs("MEASURE DONE\n", stdout);
        fflush(stdout);
        phase = PH_RUN;
        finished = true;
    }
    prev_us = us;
}
#endif
