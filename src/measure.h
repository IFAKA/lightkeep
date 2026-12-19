/*
 * measure.h - the measuring build (LK_MEASURE, measure.c): one run on a board with nobody at the buttons. Read by lightkeep.h.
 * The host (pico/hal_pico.c on the board, checks/hal_measure.c on the Mac) calls the first three around its frames and
 * gives the last five. Every number goes out as one line "M name value" over the host's stdout, all together at the end.
 */
#ifndef LK_MEASURE_H
#define LK_MEASURE_H

#ifdef LK_MEASURE
void measure_boot(uint32_t t_main_us);     /* the host: right after game_init (t_main_us: the clock when main() began) */
void measure_input(input_t *in);           /* the host: before each frame; no key is ever pressed */
void measure_frame_done(uint32_t us);      /* the host: after each frame, us = the frame until its last pixel left */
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
