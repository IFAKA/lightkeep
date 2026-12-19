/*
 * hal_measure.c - the measuring build (src/measure.c, LK_MEASURE) on the Mac: the board's whole run with the Mac's clock, so the state
 * machine, the lines and MEASURE DONE are tested before a board is touched. Paced at 30 fps like the board's loop; the "reset" of the
 * first boot is game_init again over the same RAM saves. The numbers are the Mac's (frames take ~1 ms here): the board's differ.
 *   build/measure [secs]      (default 60: the run takes about that long; MEASURE_SECS is the build's)
 * Exits 1 unless every line the board's reader waits for came out, in order.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "hal.h"
#include "runner.h"
#include "svc_mem.h"
#include "lightkeep.h"

uint32_t hal_time_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000000u + ts.tv_nsec / 1000u); }
void hal_present_rect(const uint16_t *fb, rect_t r) { (void)fb; (void)r; }
void hal_audio(const int16_t *s, int n) { (void)s; (void)n; }
int hal_audio_want(void) { return 0; }

static uint32_t scratch[4];
uint32_t measure_us(void) { return hal_time_us(); }
uint32_t measure_scratch_get(int i) { return scratch[i]; }
void measure_scratch_set(int i, uint32_t v) { scratch[i] = v; }
bool measure_connected(void) { return true; }
void measure_reboot(void) { printf("(test host: reset)\n"); game_init(); measure_boot(measure_us()); }

int main(void)
{
    runner_init();                                         /* game_init */
    measure_boot(measure_us());
    uint32_t next = measure_us();
    for (int f = 0; !measure_finished() && f < 20000; f++) {
        input_t in;
        measure_input(&in);
        uint32_t t0 = measure_us();
        runner_step(in);
        measure_frame_done(measure_us() - t0);
        next += FRAME_BUDGET_US;
        int32_t wait = (int32_t)(next - measure_us());
        if (wait > 0) usleep((useconds_t)wait); else if (wait < -(int32_t)FRAME_BUDGET_US) next = measure_us();
    }
    if (!measure_finished()) { fprintf(stderr, "FAIL: no MEASURE DONE\n"); return 1; }
    return 0;
}
