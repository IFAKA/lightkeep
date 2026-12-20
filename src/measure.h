/*
 * measure.h - the measuring build (LK_MEASURE, measure.c): one run on a board with nobody at the buttons. Read by lightkeep.h.
 * The host (pico/hal_pico.c on the board, checks/hal_measure.c on the Mac) calls the first three around its frames and
 * gives the last five. Every number goes out as one line "M name value" over the host's stdout, all together at the end.
 */
#ifndef LK_MEASURE_H
#define LK_MEASURE_H

#ifdef LK_MEASURE
/* Where a frame's microseconds go (core 0's own timeline, so the first MP_SUM add up to the frame's us; the last ones are not in it).
   The board's hal_pico.c fills them with time marks at the places named; the Mac's checks/hal_measure.c with the game_* calls. Same order both. */
enum {
    MP_UPDATE,      /* game_update (a save inside it counts here) */
    MP_PLAN,        /* game_plan + strips_build: which rectangles, cut into parts */
    MP_DRAW,        /* core 0's own game_draw calls (core 1's overlap with it: MP_C1DRAW) */
    MP_QUEUE,       /* queue_job: the window commands and the start of a strip's DMA (blocking SPI) */
    MP_SPI,         /* core 0 waiting for a free strip buffer, and at the frame's end for the last strip to leave (SPI/DMA link) */
    MP_C1WAIT,      /* core 0 waiting for core 1 to finish its parts */
    MP_AUDIO,       /* audio top-up work (the sound made for the ring), in the waits and the tail */
    MP_STICKS,      /* the analog sticks' I2C work */
    MP_OTHER,       /* the rest of the frame: game_drawn, the split of the parts, the marks themselves */
    MP_FLASH,       /* not in the frame: svc_flash_tick, the time between the last frame and this one */
    MP_C1JOB,       /* not in the frame: core 1's game_job (world columns) */
    MP_C1DRAW,      /* not in the frame: core 1's own game_draw calls */
    MP_C1SPI,       /* not in the frame: core 1 waiting for a free strip buffer */
    MP_N
};
#define MP_SUM MP_FLASH

void measure_boot(uint32_t t_main_us);     /* the host: right after game_init (t_main_us: the clock when main() began) */
void measure_input(input_t *in);           /* the host: before each frame; no key is ever pressed */
void measure_frame_done(uint32_t us, const uint32_t parts[MP_N], uint32_t marks);  /* the host: after each frame, us = the frame until its last pixel left;
                                                                                      parts: where that time went (below); marks: timer reads the host made for it */
void measure_probe(uint32_t mark_ns);      /* the host: once after measure_boot: what one timer read plus its bookkeeping costs, in ns */
bool measure_finished(void);               /* the numbers are out (a test host stops here; the board keeps playing) */
bool measure_save_due(void);               /* lightkeep.c autosave_tick: force a save now */
void measure_save_begin(void);
void measure_save_end(bool ok);
/* given by the host */
uint32_t measure_us(void);                 /* microseconds, wrapping every 71 minutes */
void measure_reboot(void);                 /* the board: reset (no return). A test host: game_init again and measure_boot, then return */
uint32_t measure_scratch_get(int i);       /* 4 words that survive measure_reboot (the board: watchdog scratch 0-3) */
void measure_scratch_set(int i, uint32_t v);
bool measure_connected(void);              /* somebody reads the output (the board: a terminal opened the USB port) */
#endif

#endif /* LK_MEASURE_H */
