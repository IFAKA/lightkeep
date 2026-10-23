/*
 * render_rec.c - the drawing built a second time, for recording a photo's visible shell (shell.c).
 *
 * render.c is included here with RENDER_REC set and the world.h read hooks (LK_SHELLREC) on, and every function it exports renamed with a _rec suffix
 * (render_rec_names.h, made by render_rec_names.sh). One source, built twice: the copy that draws every frame has no hook in it (no
 * cost), this one reports every cell, column and edit the drawing reads to sh_rd, and is run only once per photo, when it is taken. They
 * share every mutable object (render.c: RSH), so this copy takes no RAM, and it is not in SRAM (it runs once, for a few frames).
 */
#ifndef LK_SHELLREC
#define LK_SHELLREC 1
#endif
#define RENDER_REC 1
#undef LK_HOT_SRAM
#include "render_rec_names.h"
#include "render.c"

void (*sh_rd)(int kind, int a, int b, int c);          /* the recorder's (shell.c); null: nothing is recorded */

/* The shell's picture, a band at a time: what the game draws for a photo's view (lightkeep.c draw_band) with this copy. */
void render_rec_frame(void) { render_frame_rec(true); }
void render_rec_band(uint16_t *fb, int y0, int y1)
{
    cam_setup_rec();
    render_rows_rec(fb, y0, y1);
    view_weather_rec(fb, y0, y1);
}
void render_rec_band_end(uint16_t *fb, int y0, int y1) { view_weather_rec(fb, y0, y1); }
