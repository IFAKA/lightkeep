/*
 * render_int.h - what render.c and render_tex.c share (included only by them).
 */
#ifndef LK_RENDER_INT_H
#define LK_RENDER_INT_H

extern uint16_t tex_n[NBLOCK - 1], tex_end;  /* colours in each palette; the pool used up to tex_end */
extern uint8_t  crackm[8][8];              /* crack stage at which a texel cracks, 1..5 */
extern uint8_t  cutm[NBLOCK][8];           /* plants: bit u of row v set where the picture is solid */
#define LOOK_ROWS 10
extern uint16_t look_po[LOOK_ROWS][4];             /* the palettes of the blocks a column's look changes (LOOK_ROW), by their variant */
extern const int8_t look_row[NBLOCK];        /* 1 + a block's row in look_po, 0: one look everywhere */
void tex_init(void);                       /* render_tex.c: make every block's texture */

#endif /* LK_RENDER_INT_H */
