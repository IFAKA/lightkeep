/*
 * hal_measure.c - the measuring build (src/measure.c, LK_MEASURE) on the Mac: the board's whole run with the Mac's clock, so the state
 * machine, the lines and MEASURE DONE are tested before a board is touched. Paced at 30 fps like the board's loop; the "reset" of the
 * first boot is game_init again over the same RAM saves. The numbers are the Mac's (frames take ~1 ms here): the board's differ.
 *   build/measure [secs]      (default 60: the run takes about that long; MEASURE_SECS is the build's)
 * Exits 1 unless every line the board's reader waits for came out, in order.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "hal.h"
#include "runner.h"
#include "game.h"
#include "gfx.h"
#include <execinfo.h>
#define fs_hw_erase_step fs_hw_erase_step_sim
#include "svc_mem.h"
#undef fs_hw_erase_step
bool fs_hw_erase_step_sim(uint32_t s, uint32_t budget_us);
static int lk_frames_seen;
bool fs_hw_erase_step(uint32_t s, uint32_t budget_us)
{
    if (budget_us == 1000000u && getenv("BT")) { void *b[12]; int n = backtrace(b, 12); fprintf(stderr, "INLINE ERASE sector %u at frame %d\n", s, lk_frames_seen); backtrace_symbols_fd(b, n, 2); }
    return fs_hw_erase_step_sim(s, budget_us);
}
#include "lightkeep.h"
#include "flashstore.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
int hal_audio_want(void) { return 0; }

static uint32_t scratch[4];
static uint32_t vclock;
uint32_t measure_us(void) { return vclock; }
uint32_t measure_scratch_get(int i) { return scratch[i]; }
void measure_scratch_set(int i, uint32_t v) { scratch[i] = v; }
bool measure_connected(void) { return true; }
void measure_reboot(void) { printf("(test host: reset)\n"); game_init(); measure_boot(measure_us()); }

/* Where the frame's time goes (measure.h MP_*): the board's marks (hal_pico.c mp_to) on the game_* calls runner_step makes. Each stretch is
   charged to the part named when it began, so the parts add up to the frame by construction; checked against the frame's own clock. */
void svc_flash_tick(uint32_t budget_us);
static uint32_t mp[MP_N], mp_t, mp_marks;
static int mp_cur;
static void mp_to(int b) { uint32_t n = hal_time_us(); mp[mp_cur] += n - mp_t; mp_t = n; mp_cur = b; mp_marks++; }

static uint32_t inl_frames, inl_worst;                       /* frames whose update erased a sector itself (the pool was empty), the most in one */
static uint16_t strip[SCREEN_W * STRIP_H];

static uint32_t frame(input_t in, uint32_t flash_prev)
{
    in.pressed = 0;
    g_gfx.px = 0; g_gfx.cubes = 0; g_gfx.steps = 0;
    memset(mp, 0, sizeof mp);
    mp_marks = 0;
    mp_t = hal_time_us();
    uint32_t t0 = mp_t;
    mp_cur = MP_UPDATE;
    uint32_t ie0 = fs_stats().inline_erases;                // (a save the measuring itself makes before the frame is not the update's)
    game_update(&in);
    lk_frames_seen++;
    { fs_stats_t st = fs_stats(); uint32_t d = st.inline_erases - ie0;
      if (d) { inl_frames++; if (d > inl_worst) inl_worst = d; fprintf(stderr, "INLINE_ERASE frame %d: %u erases inside the update (~%u ms on the board, 40 ms each)\n", lk_frames_seen, d, d * 40); } }
    mp_to(MP_PLAN);
    dirty_t d;
    d.n = 0;
    game_plan(&d);
    uint32_t tj = hal_time_us();
    game_job();                                            /* on the board core 1 does it, beside the drawing; here it runs in the plan's place */
    mp[MP_C1JOB] = hal_time_us() - tj;
    mp_to(MP_DRAW);
    for (int i = 0; i < d.n; i++) {
        rect_t r = rect_clip(d.r[i], (rect_t){0, 0, SCREEN_W, SCREEN_H});
        if (rect_empty(r)) continue;
        for (int s = r.y / STRIP_H * STRIP_H; s < r.y + r.h; s += STRIP_H) {
            rect_t part = rect_clip(r, (rect_t){0, (int16_t)s, SCREEN_W, STRIP_H});
            if (!rect_empty(part)) game_draw((uint16_t *)((uintptr_t)strip - (uintptr_t)s * SCREEN_W * 2), part);
        }
    }
    mp_to(MP_OTHER);
    game_drawn();
    mp_to(MP_AUDIO);
    int16_t snd[AUDIO_MAX_PER_FRAME];
    game_audio(snd, AUDIO_PER_FRAME);                      /* the board makes this in the ring's top-up */
    mp_to(MP_OTHER);                                       /* closes the audio stretch */
    uint32_t us = hal_time_us() - t0;
    mp[MP_FLASH] = flash_prev;
    measure_frame_done(us, mp, mp_marks);
    return us;
}

/* what one mp_to costs: the time of 20000 of them */
static uint32_t probe_mark_ns(void)
{
    uint32_t t = measure_us();
    mp_cur = MP_OTHER;
    for (int i = 0; i < 20000; i++) mp_to(MP_OTHER);
    return (measure_us() - t) * 1000u / 20000u;
}

int main(void)
{
    fsim_slice = getenv("SLICE") ? (uint32_t)atoi(getenv("SLICE")) : 100;   /* steps an erase takes: 40 ms in slices of ~0.4 ms of spare time */
    measure_clock = hal_time_us;                           /* the laps read the real clock (measure_us is the virtual 30 fps one here) */
    runner_init();                                         /* game_init */
    if (!getenv("FRESH")) {                                /* the board's store has no blank sector left (PLAN 10b): write blobs till none is, as hal_flash.c pool_drain */
        static uint8_t p[4 * FS_DATA];
        for (int i = 0; i < 400 && fs_stats().blank > 0; i++) { memset(p, i, sizeof p); svc_blob_write(5, 0, p, sizeof p); }
        fprintf(stderr, "store aged: blank %u clean %u\n", fs_stats().blank, fs_stats().clean);
    }
    measure_boot(measure_us());
    measure_probe(probe_mark_ns());
    uint32_t next = measure_us(), flash_prev = 0;
    for (int f = 0; !measure_finished() && f < 20000; f++) {
        input_t in;
        measure_input(&in);
        frame(in, flash_prev);
        uint32_t tf = hal_time_us();
        svc_flash_tick(1500);
        flash_prev = hal_time_us() - tf;
        vclock += FRAME_BUDGET_US; (void)next;
        if (getenv("POOLLOG") && f % 30 == 29) { fs_stats_t q = fs_stats(); fprintf(stderr, "POOL t=%ds live %u stale %u blank %u clean %u writes %u erases %u bg %u inline %u\n", (f + 1) / 30, q.live, q.stale, q.blank, q.clean, q.writes, q.erases, q.bg_erases, q.inline_erases); }
    }
    fprintf(stderr, "update_frames_with_erase %u worst_erases_in_one_update %u (x 40 ms on the board)\n", inl_frames, inl_worst);
    if (!measure_finished()) { fprintf(stderr, "FAIL: no MEASURE DONE\n"); return 1; }
    return 0;
}
